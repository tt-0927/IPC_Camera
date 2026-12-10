/**
 * @FilePath     : test_connection_udp_keepalive.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-12 10:00:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-12 10:00:00
 * @Description  : UDP 拉流 RTCP 保活回归测试
 */

/*
 * 覆盖点（对应任务 11-12-udp-rtcp-keepalive 验收前三项）：
 * - UDP SETUP+PLAY 后只发 RTCP 包：会话超时不断开；停发后超时恢复生效；
 * - TEARDOWN 后 rtcp_fd 已关闭且读事件无悬空注册（占住旧 fd 数值验证
 *   数据不会被旧回调"偷走"）；
 * - 同一 track 重复 SETUP UDP 幂等：旧读事件注销干净，新读事件只挂在新 fd。
 *
 * 构造方式：不走 TCP 监听，直接用 socketpair 扮演 RTSP 控制连接 + 自建
 * EventLoop 驱动 Connection（白盒），配合真实 RTSP 请求文本走完整的
 * Controller 分发路径。
 */

#include "net/connection.h"
#include "rtsp/session.h"
#include "rtsp/url_router.h"
#include "server_impl.h"
#include "support/time.h"
#include "support/md5.h"
#include "support/sha256.h"
#include "support/text.h"
#include "auth/digest.h"
#include "test_support.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{

using ipc_rtsp::AuthMode;
using ipc_rtsp::Codec;
using ipc_rtsp::DisconnectReason;
using ipc_rtsp::ServerConfig;
using ipc_rtsp::StreamConfig;
using ipc_rtsp::StreamId;
using ipc_rtsp::detail::Connection;
using ipc_rtsp::detail::EventLoop;
using ipc_rtsp::detail::ServerImpl;
using ipc_rtsp::detail::TrackRuntime;

/** 自旋等待条件成立，超时返回 false。
 *
 * @param predicate 轮询谓词。
 * @param timeout_ms 等待上限（毫秒），默认 2000。
 * @return 截止时间内条件成立返回 true，否则返回 false。
 */
template <typename Predicate>
bool WaitFor(Predicate predicate, int timeout_ms = 2000)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (predicate())
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return predicate();
}

/** 当前进程打开的 fd 数（含 /proc/self/fd 目录自身，作基线比较用）。 */
std::size_t CountOpenFds()
{
    std::size_t count = 0;
    DIR *dir = ::opendir("/proc/self/fd");
    if (dir == nullptr)
    {
        return 0;
    }
    struct dirent *entry = nullptr;
    while ((entry = ::readdir(dir)) != nullptr)
    {
        if (entry->d_name[0] != '.')
        {
            ++count;
        }
    }
    ::closedir(dir);
    return count;
}

/** fd 是否仍打开（关闭后返回 false）。 */
bool IsFdOpen(int fd)
{
    return ::fcntl(fd, F_GETFD) != -1;
}

/** 用新 UDP socket 占住指定 fd 数值。
 *
 * Linux 从最低空闲 fd 起分配：顺序创建直到命中目标数值；未占住的辅助
 * socket 关闭归还。fd 数值复用检测的前提（悬空注册防御验证）。
 *
 * @param target 要占住的 fd 数值（须已关闭）。
 * @return 占住的 socket fd；64 次未命中返回 -1。
 */
int OccupyFdNumber(int target)
{
    int opened[64];
    int count = 0;
    int hit = -1;
    while (count < 64)
    {
        const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        if (fd < 0)
        {
            break;
        }
        if (fd == target)
        {
            hit = fd;
            break;
        }
        opened[count++] = fd;
    }
    for (int i = 0; i < count; ++i)
    {
        ::close(opened[i]);
    }
    return hit;
}

/** 悬空读事件检测：占住 target 数值的新 socket 必须收到发给自己的数据。
 *
 * 若旧读事件未注销，EventLoop 会在 I/O 线程对该 fd 数值触发旧回调并 recv
 * 排空（Connection 读回调的语义），数据被"偷走"、poll 读不到即悬空注册。
 *
 * @param target 已关闭的 fd 数值。
 * @return 数据留在新 socket（无悬空注册）返回 true。
 */
bool NoStaleReadWatch(int target)
{
    const int occupied = OccupyFdNumber(target);
    if (occupied < 0)
    {
        return false;
    }

    sockaddr_in self{};
    self.sin_family = AF_INET;
    self.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::bind(occupied, reinterpret_cast<sockaddr *>(&self), sizeof self) != 0)
    {
        ::close(occupied);
        return false;
    }
    sockaddr_in bound{};
    socklen_t bound_len = sizeof bound;
    if (::getsockname(occupied, reinterpret_cast<sockaddr *>(&bound), &bound_len) != 0)
    {
        ::close(occupied);
        return false;
    }

    const int sender = ::socket(AF_INET, SOCK_DGRAM, 0);
    const char probe = 'K';
    const bool sent = sender >= 0 && ::sendto(sender, &probe, 1, 0, reinterpret_cast<const sockaddr *>(&bound), sizeof bound) == 1;
    if (sender >= 0)
    {
        ::close(sender);
    }
    if (!sent)
    {
        ::close(occupied);
        return false;
    }

    /* 留 300 毫秒给 I/O 线程：若有悬空注册，此刻已被旧回调排空。 */
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    pollfd pfd{};
    pfd.fd = occupied;
    pfd.events = POLLIN;
    const int readable = ::poll(&pfd, 1, 500);
    ::close(occupied);
    return readable == 1;
}

std::string ChallengeNonce(const std::string &response)
{
    const std::size_t begin = response.find("Digest realm=");
    if (begin == std::string::npos)
        return "";
    const std::string challenge = response.substr(begin, response.find("\r\n", begin) - begin);
    const ipc_rtsp::detail::StringView nonce = ipc_rtsp::detail::DigestField(challenge, "nonce");
    return nonce.empty() ? "" : std::string(nonce.data(), nonce.size());
}

/** UDP RTCP 保活测试夹具：自建 EventLoop + socketpair 控制连接 + 客户端 UDP 双 socket。 */
struct UdpKeepaliveEnv
{
    ~UdpKeepaliveEnv()
    {
        Stop();
    }
    struct State
    {
        bool closing = false;
        DisconnectReason reason = DisconnectReason::ConnectionClosed;
        std::uint64_t rtcp_packets = 0;
        bool video_setup = false;
        int rtcp_fd = -1;
        std::uint32_t auth_failures = 0;
        bool playing = false;
    };

    /* 服务实现（不 Start：只取配置/hub/计数器，连接由本夹具自管）。 */
    ServerImpl server;
    /* 驱动 Connection 的独立事件循环。 */
    EventLoop loop;
    std::thread loop_thread;
    /* 被测连接（白盒构造，非 accept 路径）。 */
    std::unique_ptr<Connection> conn;
    /* socketpair 测试侧，扮演 RTSP 客户端。 */
    int control_fd = -1;
    /* 客户端 RTP/RTCP socket：SETUP 的 client_port 来源，RTCP 保活包从 rtcp 口发出。 */
    int client_rtp_fd = -1;
    int client_rtcp_fd = -1;
    std::uint16_t client_rtp_port = 0;
    std::uint16_t client_rtcp_port = 0;
    int next_cseq = 1;
    std::string auth_nonce;
    bool basic_auth = false;
    bool vlc_aggregate_digest = false;
    ipc_rtsp::DigestAlgorithm client_algorithm = ipc_rtsp::DigestAlgorithm::Md5;
    std::string auth_password = "nonce-test-secret";

    /** 连接状态只由 I/O 线程访问，future 将结果同步回测试线程。 */
    template <typename T>
    T OnLoop(std::function<T()> action)
    {
        std::shared_ptr<std::promise<T>> result(new std::promise<T>());
        std::future<T> future = result->get_future();
        loop.Post(
            [result, action]()
            {
                result->set_value(action());
            });
        if (future.wait_for(std::chrono::seconds(2)) != std::future_status::ready)
        {
            rtsp_test::Fail(__FILE__, __LINE__, "I/O 线程未及时返回测试结果");
            std::abort();
        }
        return future.get();
    }

    State ReadState()
    {
        return OnLoop<State>(
            [this]()
            {
                State state;
                state.closing = conn->closing();
                state.reason = conn->disconnect_reason();
                state.rtcp_packets = conn->stats().rtcp_packets;
                state.auth_failures = conn->auth_state().failures;
                state.playing = conn->session().any_playing();
                const TrackRuntime *track = conn->session().Find(StreamId::Main, ipc_rtsp::detail::kTrackVideo);
                if (track != nullptr)
                {
                    state.video_setup = track->setup;
                    state.rtcp_fd = track->rtcp_fd;
                }
                return state;
            });
    }

    /** 配置服务、建连接并起事件循环线程；返回 false 表示夹具不可用。
     *
     * 会话超时压到 1.5 秒、空闲检查周期 1 秒（request_timeout_ms/2），
     * 让保活语义在秒级完成验证。
     */
    bool Start(bool digest = false, AuthMode mode = AuthMode::Digest, ipc_rtsp::DigestAlgorithm algorithm = ipc_rtsp::DigestAlgorithm::Md5)
    {
        ServerConfig config;
        config.port = 0;
        config.bind_address = "127.0.0.1";
        config.advertised_ip = "127.0.0.1";
        config.auth.mode = AuthMode::None;
        if (digest)
        {
            config.auth.mode = mode;
            config.auth.algorithm = algorithm;
            config.auth.password = auth_password;
            config.auth.nonce_ttl_s = 1;
            config.auth.max_failures_per_connection = 3;
            config.auth.allow_anonymous_options = false;
        }
        config.request_timeout_ms = 2000;
        config.session_timeout_ms = 1500;

        std::vector<StreamConfig> streams(2);
        streams[0].id = StreamId::Main;
        streams[0].path = "Streaming/Channels/101";
        streams[0].codec = Codec::H264;
        streams[1].id = StreamId::Sub;
        streams[1].path = "Streaming/Channels/102";
        streams[1].codec = Codec::H265;
        if (!server.Configure(config, streams).ok())
        {
            return false;
        }

        if (!loop.Init().ok())
        {
            return false;
        }

        int pair[2] = { -1, -1 };
        if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, pair) != 0)
        {
            return false;
        }
        control_fd = pair[1];

        /* Connection 的事件/定时器注册须在循环线程启动前完成（Add 非线程安全）。 */
        conn = std::unique_ptr<Connection>(new Connection(&server, &loop, pair[0], "127.0.0.1", 65535));
        if (!conn->Start().ok())
        {
            return false;
        }
        loop_thread = std::thread(
            [this]
            {
                loop.Run();
            });
        if (!WaitFor(
                [this]
                {
                    return loop.running();
                }))
        {
            return false;
        }

        client_rtp_fd = BindLoopbackUdp(&client_rtp_port);
        client_rtcp_fd = BindLoopbackUdp(&client_rtcp_port);
        return client_rtp_fd >= 0 && client_rtcp_fd >= 0;
    }

    /** 关停并释放全部资源；先停循环线程，再关闭/析构连接。
     *
     * Close/析构内部的 loop_->Remove/CancelTimer 按"仅单线程调用"契约设计，
     * 循环线程 join 之后测试线程是唯一执行者，连接收尾才不与 idle check 并发。
     */
    void Stop()
    {
        loop.Stop();
        if (loop_thread.joinable())
        {
            loop_thread.join();
        }
        if (conn && !conn->closing())
        {
            conn->Close(DisconnectReason::ConnectionClosed);
        }
        conn.reset();
        if (control_fd >= 0)
        {
            ::close(control_fd);
            control_fd = -1;
        }
        if (client_rtp_fd >= 0)
        {
            ::close(client_rtp_fd);
            client_rtp_fd = -1;
        }
        if (client_rtcp_fd >= 0)
        {
            ::close(client_rtcp_fd);
            client_rtcp_fd = -1;
        }
    }

    /** 发送 RTSP 请求并读取完整响应（头域以空行结束）。 */
    std::string Request(const std::string &method, const std::string &uri, const std::string &headers)
    {
        std::string authorization;
        if (basic_auth)
        {
            const std::string text = "admin:" + auth_password;
            authorization = "Authorization: Basic " +
                            ipc_rtsp::detail::Base64Encode(reinterpret_cast<const std::uint8_t *>(text.data()), text.size()) + "\r\n";
        }
        else if (!auth_nonce.empty())
        {
            const bool sha256 = client_algorithm == ipc_rtsp::DigestAlgorithm::Sha256;
            const auto hash = [sha256](const std::string &text)
            {
                return sha256 ? ipc_rtsp::detail::Sha256Hex(text) : ipc_rtsp::detail::Md5Hex(text);
            };
            const std::string digest_uri = vlc_aggregate_digest && method == "SETUP" ? uri.substr(0, uri.find("/trackID=")) : uri;
            const std::string ha1 = hash("admin:Itc Streaming Server:" + auth_password);
            const std::string ha2 = hash(method + ":" + digest_uri);
            const std::string response = hash(ha1 + ":" + auth_nonce + (sha256 ? ":00000001:client:auth:" : ":") + ha2);
            authorization = "Authorization: Digest username=\"admin\", realm=\"Itc Streaming Server\", nonce=\"" + auth_nonce +
                            "\", uri=\"" + digest_uri + "\", response=\"" + response + "\"" +
                            (sha256 ? ", algorithm=SHA-256, qop=auth, nc=00000001, cnonce=\"client\"" : "") + "\r\n";
        }
        const std::string request = method + " " + uri + " RTSP/1.0\r\nCSeq: " + std::to_string(next_cseq++) + "\r\n" + headers +
                                    authorization + "\r\n";
        if (::send(control_fd, request.data(), request.size(), 0) != static_cast<ssize_t>(request.size()))
        {
            return std::string();
        }

        std::string response;
        char buf[512];
        while (response.find("\r\n\r\n") == std::string::npos)
        {
            pollfd pfd{};
            pfd.fd = control_fd;
            pfd.events = POLLIN;
            if (::poll(&pfd, 1, 2000) <= 0)
            {
                break;
            }
            const ssize_t received = ::recv(control_fd, buf, sizeof buf, MSG_DONTWAIT);
            if (received <= 0)
            {
                break;
            }
            response.append(buf, static_cast<std::size_t>(received));
        }
        return response;
    }

    /** SETUP 主码流视频轨（UDP）；回填服务端 RTCP 端口与 track 的 rtcp_fd。 */
    bool SetupUdp(std::uint16_t *server_rtcp_port, int *rtcp_fd)
    {
        const std::string headers = "Transport: RTP/AVP;unicast;client_port=" + std::to_string(client_rtp_port) + "-" +
                                    std::to_string(client_rtcp_port) + "\r\n";
        const std::string response = Request("SETUP", "rtsp://127.0.0.1/Streaming/Channels/101/trackID=0", headers);
        if (response.find(" 200 ") == std::string::npos)
        {
            return false;
        }

        /* 模拟 VLC 只使用 A+1；同时检查声明的 B 与它一致。 */
        const std::size_t pos = response.find("server_port=");
        if (pos == std::string::npos)
        {
            return false;
        }
        unsigned rtp_port = 0;
        unsigned rtcp_port = 0;
        if (std::sscanf(response.c_str() + pos + std::strlen("server_port="), "%u-%u", &rtp_port, &rtcp_port) != 2 || rtp_port == 0 ||
            (rtp_port & 1u) != 0u || rtcp_port != rtp_port + 1)
        {
            return false;
        }

        const State state = ReadState();
        if (!state.video_setup || state.rtcp_fd < 0)
        {
            return false;
        }
        *server_rtcp_port = static_cast<std::uint16_t>(rtp_port + 1);
        *rtcp_fd = state.rtcp_fd;
        return true;
    }

    /** PLAY 聚合 URL（HandlePlay 不校验 Session 头，直接激活已 SETUP 的轨）。 */
    bool Play()
    {
        return Request("PLAY", "rtsp://127.0.0.1/Streaming/Channels/101", std::string()).find(" 200 ") != std::string::npos;
    }

    /** TEARDOWN：触发 TeardownTracks（本任务验证的注销路径）。 */
    bool Teardown()
    {
        return Request("TEARDOWN", "rtsp://127.0.0.1/Streaming/Channels/101", std::string()).find(" 200 ") != std::string::npos;
    }

    /** 从客户端 RTCP 口向服务端 RTCP 端口发一个最小 RR 包（服务端不解析内容）。 */
    bool SendRtcp(std::uint16_t server_port)
    {
        const unsigned char packet[8] = { 0x80, 0xc9, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00 };
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(server_port);
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        return ::sendto(client_rtcp_fd, packet, sizeof packet, 0, reinterpret_cast<const sockaddr *>(&addr), sizeof addr) ==
               static_cast<ssize_t>(sizeof packet);
    }

    /** 创建绑定 loopback 临时端口的 UDP socket；失败返回 -1。 */
    static int BindLoopbackUdp(std::uint16_t *port)
    {
        const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        if (fd < 0)
        {
            return -1;
        }
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0)
        {
            ::close(fd);
            return -1;
        }
        sockaddr_in bound{};
        socklen_t bound_len = sizeof bound;
        if (::getsockname(fd, reinterpret_cast<sockaddr *>(&bound), &bound_len) != 0)
        {
            ::close(fd);
            return -1;
        }
        *port = ntohs(bound.sin_port);
        return fd;
    }
};

} // namespace

RTSP_TEST_CASE(udp_rtcp_keepalive_prevents_session_timeout)
{
    /* 场景：UDP SETUP+PLAY 后不发任何 RTSP 请求，只向 server_rtcp_port 发 RTCP
     * 包；预期超过 session_timeout_ms 不断开，停发后仍会按会话超时断开。 */
    UdpKeepaliveEnv env;
    RTSP_CHECK(env.Start());

    std::uint16_t server_rtcp_port = 0;
    int rtcp_fd = -1;
    RTSP_CHECK(env.SetupUdp(&server_rtcp_port, &rtcp_fd));
    RTSP_CHECK(env.Play());

    /* 阶段一：RTCP 每 300ms 一发，持续 3.2 秒（会话超时 1.5 秒）仍存活。 */
    const auto phase_end = std::chrono::steady_clock::now() + std::chrono::milliseconds(3200);
    while (std::chrono::steady_clock::now() < phase_end)
    {
        RTSP_CHECK(env.SendRtcp(server_rtcp_port));
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    const UdpKeepaliveEnv::State active = env.ReadState();
    RTSP_CHECK(!active.closing);
    RTSP_CHECK(active.rtcp_packets >= 1);

    /* 阶段二：停发 RTCP，保活来源消失，会话超时恢复生效（双向语义）。 */
    RTSP_CHECK(WaitFor(
        [&env]()
        {
            return env.ReadState().closing;
        },
        6000));
    RTSP_CHECK_EQ(static_cast<int>(env.ReadState().reason), static_cast<int>(DisconnectReason::SessionTimeout));
    /* ReadState 在 I/O 线程执行，返回 closing 时 Close 已完成 fd 回收。 */
    RTSP_CHECK(!IsFdOpen(rtcp_fd));

    env.Stop();
}

RTSP_TEST_CASE(digest_keepalive_retries_across_nonce_expirations)
{
    UdpKeepaliveEnv env;
    RTSP_CHECK(env.Start(true));
    const std::string uri = "rtsp://127.0.0.1/Streaming/Channels/101";
    const std::string initial = env.Request("OPTIONS", uri, "");
    RTSP_CHECK(initial.find(" 401 ") != std::string::npos);
    RTSP_CHECK(initial.find("stale=") == std::string::npos);
    env.auth_nonce = ChallengeNonce(initial);
    RTSP_CHECK(!env.auth_nonce.empty());
    std::uint16_t port = 0;
    int fd = -1;
    RTSP_CHECK(env.SetupUdp(&port, &fd));
    RTSP_CHECK(env.Play());

    for (int cycle = 0; cycle < 3; ++cycle)
    {
        const std::string old = env.auth_nonce;
        const std::int64_t started = ipc_rtsp::detail::NowMonotonicMs();
        /* 让真实请求触发轮换，不在测试线程提前修改 nonce 状态。 */
        RTSP_CHECK(WaitFor(
            [started]()
            {
                return ipc_rtsp::detail::NowMonotonicMs() - started > 1100;
            }));
        if (cycle == 0)
        {
            env.auth_password = "wrong-secret";
            const std::string wrong = env.Request("GET_PARAMETER", uri, "");
            RTSP_CHECK(wrong.find(" 401 ") != std::string::npos);
            RTSP_CHECK(wrong.find("stale=") == std::string::npos);
            RTSP_CHECK_EQ(env.ReadState().auth_failures, 1u);
            env.auth_password = "nonce-test-secret";
        }
        const std::string expired = env.Request("GET_PARAMETER", uri, "");
        RTSP_CHECK(expired.find(" 401 ") != std::string::npos);
        const std::size_t challenge = expired.find("Digest realm=");
        RTSP_CHECK(challenge != std::string::npos);
        char realm[128] = {};
        char nonce[128] = {};
        char stale[16] = {};
        if (challenge != std::string::npos)
        {
            RTSP_CHECK_EQ(std::sscanf(expired.c_str() + challenge,
                                      "Digest realm=\"%127[^\"]\", nonce=\"%127[^\"]\", stale=%15[a-zA-Z]",
                                      realm,
                                      nonce,
                                      stale),
                          3);
        }
        RTSP_CHECK_EQ(std::string(stale), std::string("true"));
        RTSP_CHECK(std::string(nonce) != old);
        RTSP_CHECK_EQ(env.ReadState().auth_failures, cycle == 0 ? 1u : 0u);
        env.auth_nonce = nonce;
        RTSP_CHECK(env.Request("GET_PARAMETER", uri, "").find(" 200 ") != std::string::npos);
        const UdpKeepaliveEnv::State state = env.ReadState();
        RTSP_CHECK(!state.closing && state.playing);
        RTSP_CHECK_EQ(state.auth_failures, 0u);
        RTSP_CHECK(env.SendRtcp(port));
    }
    RTSP_CHECK(WaitFor(
        [&env]()
        {
            return env.ReadState().rtcp_packets == 3;
        }));
    RTSP_CHECK(env.Teardown());
    env.Stop();
}

RTSP_TEST_CASE(digest_foreign_nonce_does_not_bypass_failure_limit)
{
    UdpKeepaliveEnv env;
    UdpKeepaliveEnv other;
    RTSP_CHECK(env.Start(true));
    RTSP_CHECK(other.Start(true));
    const std::string uri = "rtsp://127.0.0.1/Streaming/Channels/101";
    const std::string response = other.Request("OPTIONS", uri, "");
    env.auth_nonce = ChallengeNonce(response);
    for (unsigned count = 1; count <= 3; ++count)
    {
        const std::string rejected = env.Request("GET_PARAMETER", uri, "");
        RTSP_CHECK(rejected.find("stale=") == std::string::npos);
        RTSP_CHECK_EQ(env.ReadState().auth_failures, count);
        if (count < 3)
        {
            RTSP_CHECK(rejected.find(" 401 ") != std::string::npos);
        }
    }
    RTSP_CHECK(env.ReadState().closing);
    RTSP_CHECK(env.ReadState().reason == DisconnectReason::AuthFailures);
    env.Stop();
    other.Stop();
}

RTSP_TEST_CASE(udp_rtcp_teardown_unregisters_watch_and_closes_fd)
{
    /* 场景：TEARDOWN 后 rtcp_fd 关闭、读事件注销；fd 数值被新 socket 复用时
     * 不会命中悬空的旧回调（发给新 socket 的数据不被偷走）。 */
    UdpKeepaliveEnv env;
    RTSP_CHECK(env.Start());
    const std::size_t fd_baseline = CountOpenFds();

    std::uint16_t server_rtcp_port = 0;
    int rtcp_fd = -1;
    RTSP_CHECK(env.SetupUdp(&server_rtcp_port, &rtcp_fd));
    RTSP_CHECK(rtcp_fd >= 0);
    RTSP_CHECK(env.Play());

    /* 读事件在工作：一个 RTCP 包恰好计数一次。 */
    const std::uint64_t before = env.ReadState().rtcp_packets;
    RTSP_CHECK(env.SendRtcp(server_rtcp_port));
    RTSP_CHECK(WaitFor(
        [&env, before]()
        {
            return env.ReadState().rtcp_packets == before + 1;
        }));

    /* TEARDOWN：fd 关闭、fd 总量回到基线（rtp/rtcp 两个 socket 均回收）。 */
    RTSP_CHECK(env.Teardown());
    RTSP_CHECK(!IsFdOpen(rtcp_fd));
    RTSP_CHECK_EQ(CountOpenFds(), fd_baseline);
    /* 占住旧 fd 数值发数据：必须留在新 socket 里（无悬空读注册）。 */
    RTSP_CHECK(NoStaleReadWatch(rtcp_fd));

    /* TEARDOWN 不等于断连：连接本体仍可接受后续请求。 */
    RTSP_CHECK(!env.ReadState().closing);

    env.Stop();
}

RTSP_TEST_CASE(udp_repeated_setup_keeps_single_watch)
{
    /* 场景：同一 track 重复 SETUP UDP（HandleSetup 幂等重置路径）；预期旧
     * rtcp_fd 关闭且旧读事件注销干净，新读事件只挂在新 fd 上。 */
    UdpKeepaliveEnv env;
    RTSP_CHECK(env.Start());
    const std::size_t fd_baseline = CountOpenFds();

    std::uint16_t port1 = 0;
    int fd1 = -1;
    RTSP_CHECK(env.SetupUdp(&port1, &fd1));

    std::uint16_t port2 = 0;
    int fd2 = -1;
    RTSP_CHECK(env.SetupUdp(&port2, &fd2));
    RTSP_CHECK(fd2 >= 0);
    RTSP_CHECK(IsFdOpen(fd2));

    if (fd1 != fd2)
    {
        /* 旧 fd 已被幂等重置关闭；若其读事件未注销，占住数值后数据会被旧回调偷走。 */
        RTSP_CHECK(!IsFdOpen(fd1));
        RTSP_CHECK(NoStaleReadWatch(fd1));
    }

    /* 新读事件恰好一份：发一个 RTCP 包只计数一次（重复注册不重复计数）。 */
    const std::uint64_t before = env.ReadState().rtcp_packets;
    RTSP_CHECK(env.SendRtcp(port2));
    RTSP_CHECK(WaitFor(
        [&env, before]()
        {
            return env.ReadState().rtcp_packets >= before + 1;
        }));
    /* 再等一个事件循环周期，确认没有第二轮回调补计数。 */
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    RTSP_CHECK_EQ(env.ReadState().rtcp_packets, before + 1);

    RTSP_CHECK(env.Teardown());
    RTSP_CHECK_EQ(CountOpenFds(), fd_baseline);

    env.Stop();
}

RTSP_TEST_CASE(udp_rtcp_backlog_yields_to_timer_and_drains_in_batches)
{
    UdpKeepaliveEnv env;
    RTSP_CHECK(env.Start());
    std::uint16_t port = 0;
    int fd = -1;
    RTSP_CHECK(env.SetupUdp(&port, &fd));
    RTSP_CHECK(env.Play());

    // 先在 I/O 线程排入超过两批的数据，避免测试依赖发送线程的调度速度。
    const std::uint64_t packets = 192;
    std::uint64_t previous = 0;
    std::uint64_t largest_batch = 0;
    bool timer_armed = false;
    bool timer_ran_before_drained = false;
    RTSP_CHECK(env.OnLoop<bool>(
        [&]()
        {
            const int receive_bytes = 512 * 1024;
            if (::setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &receive_bytes, sizeof receive_bytes) != 0)
                return false;
            for (std::uint64_t i = 0; i < packets; ++i)
            {
                if (!env.SendRtcp(port))
                    return false;
            }
            env.loop.SetPostDispatchHook(
                [&]()
                {
                    const std::uint64_t received = env.conn->stats().rtcp_packets;
                    const std::uint64_t batch = received - previous;
                    if (batch > largest_batch)
                        largest_batch = batch;
                    previous = received;
                    if (batch != 0 && !timer_armed)
                    {
                        timer_armed = true;
                        env.loop.AddTimer(ipc_rtsp::detail::NowMonotonicMs(),
                                          [&]()
                                          {
                                              timer_ran_before_drained = env.conn->stats().rtcp_packets < packets;
                                          });
                    }
                });
            return true;
        }));

    RTSP_CHECK(WaitFor(
        [&]()
        {
            return env.ReadState().rtcp_packets == packets;
        }));
    env.Stop();
    // join 后才读取回调写入的观察值，断言失败也不会留下运行中的线程。
    RTSP_CHECK(largest_batch > 0 && largest_batch <= 64);
    RTSP_CHECK(timer_ran_before_drained);
}

RTSP_TEST_CASE(auth_policy_matrix_over_udp_and_tcp_with_stale_retry)
{
    using ipc_rtsp::DigestAlgorithm;
    const std::string uri = "rtsp://127.0.0.1/Streaming/Channels/101";
    for (AuthMode mode : { AuthMode::Digest, AuthMode::DigestBasic })
        for (DigestAlgorithm policy : { DigestAlgorithm::Md5, DigestAlgorithm::Sha256, DigestAlgorithm::Md5Sha256 })
            for (DigestAlgorithm client : { DigestAlgorithm::Md5, DigestAlgorithm::Sha256 })
                for (bool tcp : { false, true })
                {
                    UdpKeepaliveEnv env;
                    RTSP_CHECK(env.Start(true, mode, policy));
                    const std::string challenge = env.Request("OPTIONS", uri, "");
                    RTSP_CHECK(challenge.find(" 401 ") != std::string::npos);
                    const std::size_t sha = challenge.find("algorithm=SHA-256");
                    const std::size_t md5 = challenge.find("algorithm=MD5");
                    RTSP_CHECK((sha != std::string::npos) == (policy != DigestAlgorithm::Md5));
                    RTSP_CHECK((md5 != std::string::npos) == (policy != DigestAlgorithm::Sha256));
                    if (policy == DigestAlgorithm::Md5Sha256)
                        RTSP_CHECK(sha < md5);
                    RTSP_CHECK((challenge.find("WWW-Authenticate: Basic") != std::string::npos) == (mode == AuthMode::DigestBasic));
                    env.auth_nonce = ChallengeNonce(challenge);
                    env.client_algorithm = client;
                    env.vlc_aggregate_digest = client == DigestAlgorithm::Md5;
                    if (policy != DigestAlgorithm::Md5Sha256 && policy != client)
                    {
                        RTSP_CHECK(env.Request("OPTIONS", uri, "").find(" 401 ") != std::string::npos);
                        RTSP_CHECK_EQ(env.ReadState().auth_failures, 1u);
                        continue;
                    }
                    RTSP_CHECK(env.Request("OPTIONS", uri, "").find(" 200 ") != std::string::npos);
                    if (tcp)
                    {
                        RTSP_CHECK(
                            env.Request("SETUP", uri + "/trackID=0", "Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\n").find(" 200 ") !=
                            std::string::npos);
                    }
                    else
                    {
                        std::uint16_t port = 0;
                        int fd = -1;
                        RTSP_CHECK(env.SetupUdp(&port, &fd));
                        RTSP_CHECK(env.SendRtcp(port));
                        RTSP_CHECK(WaitFor(
                            [&env]()
                            {
                                return env.ReadState().rtcp_packets == 1;
                            }));
                    }
                    RTSP_CHECK(env.Play());
                    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
                    const std::string expired = env.Request("GET_PARAMETER", uri, "");
                    RTSP_CHECK(expired.find(" 401 ") != std::string::npos);
                    RTSP_CHECK(expired.find("stale=true") != std::string::npos);
                    RTSP_CHECK_EQ(env.ReadState().auth_failures, 0u);
                    env.auth_nonce = ChallengeNonce(expired);
                    RTSP_CHECK(env.Request("GET_PARAMETER", uri, "").find(" 200 ") != std::string::npos);
                    RTSP_CHECK(env.ReadState().playing);
                    RTSP_CHECK(env.Teardown());
                    RTSP_CHECK(!env.ReadState().playing);
                }
}

RTSP_TEST_CASE(basic_policy_matrix_playback_and_wrong_credentials)
{
    using ipc_rtsp::DigestAlgorithm;
    const std::string uri = "rtsp://127.0.0.1/Streaming/Channels/101";
    for (AuthMode mode : { AuthMode::Digest, AuthMode::DigestBasic })
        for (DigestAlgorithm policy : { DigestAlgorithm::Md5, DigestAlgorithm::Sha256, DigestAlgorithm::Md5Sha256 })
            for (bool tcp : { false, true })
            {
                UdpKeepaliveEnv env;
                RTSP_CHECK(env.Start(true, mode, policy));
                env.basic_auth = true;
                const std::string response = env.Request("OPTIONS", uri, "");
                if (mode == AuthMode::Digest)
                {
                    RTSP_CHECK(response.find(" 401 ") != std::string::npos);
                    continue;
                }
                RTSP_CHECK(response.find(" 200 ") != std::string::npos);
                if (tcp)
                    RTSP_CHECK(
                        env.Request("SETUP", uri + "/trackID=0", "Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\n").find(" 200 ") !=
                        std::string::npos);
                else
                {
                    std::uint16_t port = 0;
                    int fd = -1;
                    RTSP_CHECK(env.SetupUdp(&port, &fd));
                }
                RTSP_CHECK(env.Play());
                std::this_thread::sleep_for(std::chrono::milliseconds(1100));
                RTSP_CHECK(env.Request("GET_PARAMETER", uri, "").find(" 200 ") != std::string::npos);
                RTSP_CHECK(env.ReadState().playing);
                env.auth_password = "wrong";
                for (unsigned i = 0; i < 3; ++i)
                {
                    env.Request("GET_PARAMETER", uri, "");
                    RTSP_CHECK_EQ(env.ReadState().auth_failures, i + 1);
                }
                RTSP_CHECK(env.ReadState().closing);
                RTSP_CHECK(env.ReadState().reason == DisconnectReason::AuthFailures);
            }
}
