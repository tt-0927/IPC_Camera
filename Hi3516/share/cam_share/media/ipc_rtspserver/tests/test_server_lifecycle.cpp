/**
 * @FilePath     : test_server_lifecycle.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-09-14 14:38:30
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-09-16 09:25:00
 * @Description  : ServerImpl 生命周期与控制面线程归属回归测试
 */

#include "server_impl.h"
#include "test_support.h"

#include "support/md5.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{

using ipc_rtsp::AuthMode;
using ipc_rtsp::Codec;
using ipc_rtsp::Result;
using ipc_rtsp::ServerConfig;
using ipc_rtsp::Status;
using ipc_rtsp::StreamConfig;
using ipc_rtsp::StreamId;
using ipc_rtsp::detail::Md5Hex;
using ipc_rtsp::detail::ServerImpl;

/** 构造主/子两路码流配置。
 *
 * @return 两路码流配置（主 H.264 + 子 H.265）。
 */
std::vector<StreamConfig> MakeStreams()
{
    std::vector<StreamConfig> streams(2);
    streams[0].id = StreamId::Main;
    streams[0].path = "Streaming/Channels/101";
    streams[0].codec = Codec::H264;
    streams[0].max_frame_bytes = 2u * 1024u * 1024u;

    streams[1].id = StreamId::Sub;
    streams[1].path = "Streaming/Channels/102";
    streams[1].codec = Codec::H265;
    streams[1].max_frame_bytes = 512u * 1024u;
    return streams;
}

/** 构造最小可用的服务配置。
 *
 * @return 预填绑定地址与 Digest 鉴权的服务配置；端口 0 由内核分配。
 */
ServerConfig MakeConfig()
{
    ServerConfig config;
    config.port = 0;
    config.bind_address = "127.0.0.1";
    config.advertised_ip = "127.0.0.1";
    config.auth.mode = AuthMode::Digest;
    config.auth.user = "admin";
    config.auth.password = "initial";
    return config;
}

/** 自旋等待条件成立，超时返回 false。
 *
 * @param predicate 轮询谓词。
 * @param timeout_ms 等待上限（毫秒），默认 1000。
 * @return 截止时间内条件成立返回 true，否则返回 false。
 */
template <typename Predicate>
bool WaitFor(Predicate predicate, int timeout_ms = 1000)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (predicate())
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return predicate();
}

/** 阻塞读取一个完整 RTSP 响应（读到空行结束头域），超时或对端关闭返回已收内容。
 *
 * @param fd 已连接的客户端 socket。
 * @return 累计收到的响应文本。
 */
std::string ReadResponse(int fd)
{
    std::string response;
    char buf[512];
    while (response.find("\r\n\r\n") == std::string::npos)
    {
        pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        if (::poll(&pfd, 1, 1000) <= 0)
        {
            break;
        }
        const ssize_t received = ::recv(fd, buf, sizeof buf, MSG_DONTWAIT);
        if (received <= 0)
        {
            break;
        }
        response.append(buf, static_cast<std::size_t>(received));
    }
    return response;
}

/** 建立 TCP 连接并完成两段式 Digest 认证（OPTIONS 握手，不依赖媒体参数集）。
 *
 * @param addr 服务监听地址。
 * @param user/realm/password Digest 凭据三要素。
 * @return 已认证连接的 fd；任一步失败返回 -1（调用方负责 close）。
 */
int ConnectAuthenticated(const sockaddr_in &addr, const std::string &user, const std::string &realm, const std::string &password)
{
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
    {
        return -1;
    }
    if (::connect(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof addr) != 0)
    {
        ::close(fd);
        return -1;
    }

    /* 第一段：匿名 OPTIONS 收 401 挑战，从 WWW-Authenticate 提取 nonce。 */
    const std::string anonymous = "OPTIONS * RTSP/1.0\r\nCSeq: 1\r\n\r\n";
    if (::send(fd, anonymous.data(), anonymous.size(), 0) != static_cast<ssize_t>(anonymous.size()))
    {
        ::close(fd);
        return -1;
    }
    const std::string challenge = ReadResponse(fd);
    const std::size_t nonce_pos = challenge.find("nonce=\"");
    if (challenge.find(" 401 ") == std::string::npos || nonce_pos == std::string::npos)
    {
        ::close(fd);
        return -1;
    }
    const std::size_t nonce_begin = nonce_pos + 7;
    const std::string nonce = challenge.substr(nonce_begin, challenge.find('"', nonce_begin) - nonce_begin);

    /* 第二段：response = MD5(HA1:nonce:HA2)，HA2 的 uri 取 Authorization 头字段值 "*"。 */
    const std::string ha1 = Md5Hex(user + ":" + realm + ":" + password);
    const std::string ha2 = Md5Hex(std::string("OPTIONS:*"));
    const std::string response = Md5Hex(ha1 + ":" + nonce + ":" + ha2);
    const std::string authorized = "OPTIONS * RTSP/1.0\r\nCSeq: 2\r\nAuthorization: Digest username=\"" + user + "\", realm=\"" + realm +
                                   "\", nonce=\"" + nonce + "\", uri=\"*\", response=\"" + response + "\"\r\n\r\n";
    if (::send(fd, authorized.data(), authorized.size(), 0) != static_cast<ssize_t>(authorized.size()))
    {
        ::close(fd);
        return -1;
    }
    const std::string ok = ReadResponse(fd);
    if (ok.find(" 200 ") == std::string::npos)
    {
        ::close(fd);
        return -1;
    }
    return fd;
}

/** 等待连接被服务端关闭（读到 EOF 或错误）。
 *
 * @param fd 客户端 socket。
 * @param timeout_ms 等待上限（毫秒）。
 * @return 期限内关闭返回 true。
 */
bool WaitPeerClosed(int fd, int timeout_ms = 1000)
{
    return WaitFor(
        [fd]()
        {
            char byte = 0;
            const ssize_t received = ::recv(fd, &byte, 1, MSG_DONTWAIT);
            return (received == 0) || (received < 0 && errno != EAGAIN && errno != EWOULDBLOCK);
        },
        timeout_ms);
}

/** 判断连接是否保持存活（无可读数据且无挂断）。
 *
 * @param fd 客户端 socket（调用前应已排空接收缓冲）。
 * @return 无 POLLIN/POLLHUP/POLLERR 事件返回 true。
 */
bool ConnectionAlive(int fd)
{
    pollfd pfd{};
    pfd.fd = fd;
    pfd.events = POLLIN;
    if (::poll(&pfd, 1, 0) < 0)
    {
        return false;
    }
    return (pfd.revents & (POLLIN | POLLHUP | POLLERR)) == 0;
}

/** 从 Server 的自描述 URL 解析实际监听端口（config.port=0 时由内核分配）。 */
int ListenPort(const ServerImpl &server)
{
    const std::string url = server.Url(StreamId::Main, false);
    const std::size_t scheme_end = url.find("rtsp://") + 7;
    const std::size_t colon = url.find(':', scheme_end);
    const std::size_t slash = url.find('/', colon);
    return std::atoi(url.substr(colon + 1, slash - colon - 1).c_str());
}

} // namespace

RTSP_TEST_CASE(server_config_g711_clock_normalized_to_8000)
{
    /* G.711/G.726 的 RTSP 时钟是协议常量 8000：上层误传设备采集采样率
     * （如 16000）时必须归一化，否则 8kHz 数据被播放器按 16kHz 消费，
     * 听感两倍速（板端 G711a 16kHz 加速事故的回归）。AAC 时钟保留传值。 */
    ServerImpl server;
    std::vector<StreamConfig> streams = MakeStreams();
    streams[0].audio_codec = ipc_rtsp::AudioCodec::G711A;
    streams[0].audio_clock_rate = 16000;
    streams[1].audio_codec = ipc_rtsp::AudioCodec::AAC;
    streams[1].audio_clock_rate = 16000;
    RTSP_CHECK(server.Configure(MakeConfig(), streams).ok());

    const ipc_rtsp::StreamConfig &main = server.hub(StreamId::Main)->config();
    RTSP_CHECK_EQ(static_cast<int>(main.audio_codec), static_cast<int>(ipc_rtsp::AudioCodec::G711A));
    RTSP_CHECK_EQ(static_cast<unsigned>(main.audio_clock_rate), 8000u);

    const ipc_rtsp::StreamConfig &sub = server.hub(StreamId::Sub)->config();
    RTSP_CHECK_EQ(static_cast<unsigned>(sub.audio_clock_rate), 16000u); /* AAC 不动 */
}

RTSP_TEST_CASE(server_config_g726_and_g711u_clock_normalized)
{
    /* 场景：上层误传 G711U/G726 采集采样率；预期配置期一律归一化到协议常量 8000。 */
    ServerImpl server;
    std::vector<StreamConfig> streams = MakeStreams();
    streams[0].audio_codec = ipc_rtsp::AudioCodec::G711U;
    streams[0].audio_clock_rate = 16000;
    streams[1].audio_codec = ipc_rtsp::AudioCodec::G726_32;
    streams[1].audio_clock_rate = 32000;
    RTSP_CHECK(server.Configure(MakeConfig(), streams).ok());

    RTSP_CHECK_EQ(static_cast<unsigned>(server.hub(StreamId::Main)->config().audio_clock_rate), 8000u);
    RTSP_CHECK_EQ(static_cast<unsigned>(server.hub(StreamId::Sub)->config().audio_clock_rate), 8000u);
}

RTSP_TEST_CASE(server_lifecycle_ready_restart_and_generation)
{
    ServerImpl server;
    RTSP_CHECK(server.Configure(MakeConfig(), MakeStreams()).ok());

    /* 未启动和已关停时 Shutdown 均幂等。 */
    RTSP_CHECK(server.Shutdown(std::chrono::milliseconds(0)).ok());
    std::uint64_t previous_generation = server.instance_generation();

    /* 快速重启回归：Start 返回时 loop 必须 ready，每代严格递增。 */
    constexpr int kIterations = 64;
    for (int i = 0; i < kIterations; ++i)
    {
        RTSP_CHECK(server.Start().ok());
        RTSP_CHECK(server.loop().running());
        RTSP_CHECK(server.instance_generation() > previous_generation);
        previous_generation = server.instance_generation();
        RTSP_CHECK(server.Shutdown(std::chrono::milliseconds(1000)).ok());
        RTSP_CHECK(!server.loop().running());
    }

    RTSP_CHECK(server.Shutdown(std::chrono::milliseconds(0)).ok());
}

RTSP_TEST_CASE(server_lifecycle_shutdown_reports_timeout_and_finishes_safely)
{
    ServerImpl server;
    RTSP_CHECK(server.Configure(MakeConfig(), MakeStreams()).ok());
    RTSP_CHECK(server.Start().ok());

    std::atomic<bool> blocker_entered{ false };
    server.loop().Post(
        [&blocker_entered]()
        {
            blocker_entered.store(true, std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        });
    RTSP_CHECK(WaitFor(
        [&blocker_entered]()
        {
            return blocker_entered.load(std::memory_order_acquire);
        }));

    const Result timed_out = server.Shutdown(std::chrono::milliseconds(1));
    RTSP_CHECK_EQ(timed_out.code, Status::Timeout);

    /* 首次返回 Timeout 后 I/O 线程继续安全收尾，第二次等待负责 join。 */
    RTSP_CHECK(server.Shutdown(std::chrono::milliseconds(1000)).ok());
    RTSP_CHECK(!server.loop().running());
}

RTSP_TEST_CASE(server_control_calls_are_serialized_on_io_thread)
{
    /* 场景：运行中连续发起控制面调用；预期在 I/O 线程串行执行，读回结果立即与最后一次更新一致。 */
    ServerImpl server;
    RTSP_CHECK(server.Configure(MakeConfig(), MakeStreams()).ok());
    RTSP_CHECK(server.Start().ok());

    for (int i = 0; i < 32; ++i)
    {
        const std::string user = "admin" + std::to_string(i);
        const std::string password = "pwd" + std::to_string(i);
        RTSP_CHECK(server.UpdateCredential(user, password).ok());
        RTSP_CHECK(server.Url(StreamId::Main, true).find(user + ":" + password + "@") != std::string::npos);

        std::vector<StreamConfig> streams = MakeStreams();
        streams[0].max_playing_clients = (i % 2) + 1;
        RTSP_CHECK(server.UpdateStreamConfig(streams).ok());
        (void) server.Snapshot();
    }

    RTSP_CHECK(server.Shutdown(std::chrono::milliseconds(1000)).ok());
}

RTSP_TEST_CASE(server_accept_rejects_connections_beyond_per_ip_limit)
{
    /* 回归：总连接配额之外无单 IP 限制，单点可占满全部配额拒绝服务。 */
    ServerImpl server;
    ServerConfig config = MakeConfig();
    config.max_connections_per_ip = 2;
    RTSP_CHECK(server.Configure(config, MakeStreams()).ok());
    RTSP_CHECK(server.Start().ok());

    /* config.port = 0 由内核分配，从 Url 解析实际监听端口。 */
    const std::string url = server.Url(StreamId::Main, false);
    const std::size_t scheme_end = url.find("rtsp://") + 7;
    const std::size_t colon = url.find(':', scheme_end);
    const std::size_t slash = url.find('/', colon);
    const int port = std::atoi(url.substr(colon + 1, slash - colon - 1).c_str());
    RTSP_CHECK(port > 0);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<std::uint16_t>(port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    const auto connect_once = [&addr]()
    {
        const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
        RTSP_CHECK(fd >= 0);
        /* 非阻塞 connect 返回 EINPROGRESS 属预期。 */
        (void) ::connect(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof addr);
        return fd;
    };

    const int first = connect_once();
    const int second = connect_once();
    const int third = connect_once();

    /* 第三个连接超过单 IP 配额：服务端 accept 后立即关闭，客户端读到 EOF/错误。 */
    bool third_closed = false;
    for (int i = 0; i < 1000 && !third_closed; ++i)
    {
        char byte = 0;
        const ssize_t received = ::recv(third, &byte, 1, MSG_DONTWAIT);
        third_closed = (received == 0) || (received < 0 && errno != EAGAIN && errno != EWOULDBLOCK);
        if (!third_closed)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    RTSP_CHECK(third_closed);

    /* 配额内的连接不受影响：对端未主动关闭（无可读数据、无挂断）。 */
    for (int fd : { first, second })
    {
        pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        RTSP_CHECK_EQ(::poll(&pfd, 1, 0), 0);
        RTSP_CHECK_EQ(pfd.revents & (POLLIN | POLLHUP), 0);
    }

    ::close(first);
    ::close(second);
    ::close(third);
    RTSP_CHECK(server.Shutdown(std::chrono::milliseconds(1000)).ok());
}

RTSP_TEST_CASE(server_update_credential_disconnects_authenticated_connections)
{
    /* 场景：凭据实际变化时已认证连接立即断开（NIST SP 800-63B §5.2 会话失效）；
     * 相同凭据重复调用、未认证连接、开关关闭三种情况均不断开。 */
    ServerImpl server;
    ServerConfig config = MakeConfig();
    /* 关闭 OPTIONS 匿名，让 OPTIONS 也走 Digest 认证：握手立即应答，不依赖媒体参数集。 */
    config.auth.allow_anonymous_options = false;
    RTSP_CHECK(server.Configure(config, MakeStreams()).ok());
    RTSP_CHECK(server.Start().ok());

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<std::uint16_t>(ListenPort(server)));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    /* 已认证连接（旧凭据）。 */
    const int authed = ConnectAuthenticated(addr, config.auth.user, config.auth.realm, config.auth.password);
    RTSP_CHECK(authed >= 0);

    /* 未认证连接：只收到过 401，从未通过认证；排空响应避免影响存活判定。 */
    const int plain = ::socket(AF_INET, SOCK_STREAM, 0);
    RTSP_CHECK(plain >= 0);
    RTSP_CHECK(::connect(plain, reinterpret_cast<const sockaddr *>(&addr), sizeof addr) == 0);
    const std::string probe = "OPTIONS * RTSP/1.0\r\nCSeq: 1\r\n\r\n";
    RTSP_CHECK(::send(plain, probe.data(), probe.size(), 0) == static_cast<ssize_t>(probe.size()));
    RTSP_CHECK(ReadResponse(plain).find(" 401 ") != std::string::npos);

    /* 相同凭据重复调用：不应断开（产品层"修改用户"不改密码时也会走到这里）。 */
    const int same_cred = ConnectAuthenticated(addr, config.auth.user, config.auth.realm, config.auth.password);
    RTSP_CHECK(same_cred >= 0);
    RTSP_CHECK(server.UpdateCredential(config.auth.user, config.auth.password).ok());
    RTSP_CHECK(ConnectionAlive(same_cred));
    ::close(same_cred);

    /* 凭据实际变化：已认证连接立即被服务端关闭，未认证连接不受影响。 */
    RTSP_CHECK(server.UpdateCredential(config.auth.user, "changed").ok());
    RTSP_CHECK(WaitPeerClosed(authed));
    RTSP_CHECK(ConnectionAlive(plain));

    /* 开关关闭：凭据变化也不断开（独立实例）。 */
    ServerImpl disabled;
    ServerConfig disabled_config = config;
    disabled_config.auth.disconnect_on_credential_change = false;
    RTSP_CHECK(disabled.Configure(disabled_config, MakeStreams()).ok());
    RTSP_CHECK(disabled.Start().ok());
    sockaddr_in disabled_addr{};
    disabled_addr.sin_family = AF_INET;
    disabled_addr.sin_port = htons(static_cast<std::uint16_t>(ListenPort(disabled)));
    disabled_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const int kept = ConnectAuthenticated(disabled_addr,
                                          disabled_config.auth.user,
                                          disabled_config.auth.realm,
                                          disabled_config.auth.password);
    RTSP_CHECK(kept >= 0);
    RTSP_CHECK(disabled.UpdateCredential(disabled_config.auth.user, "changed").ok());
    RTSP_CHECK(ConnectionAlive(kept));

    ::close(authed);
    ::close(plain);
    ::close(kept);
    RTSP_CHECK(server.Shutdown(std::chrono::milliseconds(1000)).ok());
    RTSP_CHECK(disabled.Shutdown(std::chrono::milliseconds(1000)).ok());
}

RTSP_TEST_CASE(auth_policy_validation_and_runtime_algorithm_change)
{
    using ipc_rtsp::DigestAlgorithm;
    ServerImpl server;
    ServerConfig config = MakeConfig();
    config.auth.mode = static_cast<AuthMode>(99);
    RTSP_CHECK(server.Configure(config, MakeStreams()).code == ipc_rtsp::Status::InvalidArgument);
    config.auth.mode = AuthMode::Digest;
    config.auth.algorithm = static_cast<DigestAlgorithm>(99);
    RTSP_CHECK(server.Configure(config, MakeStreams()).code == ipc_rtsp::Status::InvalidArgument);
    config.auth.algorithm = DigestAlgorithm::Md5;
    config.auth.allow_anonymous_options = false;
    RTSP_CHECK(server.Configure(config, MakeStreams()).ok());
    RTSP_CHECK(server.Start().ok());
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<std::uint16_t>(ListenPort(server)));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const int fd = ConnectAuthenticated(addr, config.auth.user, config.auth.realm, config.auth.password);
    RTSP_CHECK(fd >= 0);
    RTSP_CHECK(server.UpdateDigestAlgorithm(DigestAlgorithm::Md5).ok());
    RTSP_CHECK(ConnectionAlive(fd));
    RTSP_CHECK(server.UpdateDigestAlgorithm(static_cast<DigestAlgorithm>(99)).code == ipc_rtsp::Status::InvalidArgument);
    RTSP_CHECK(ConnectionAlive(fd));
    RTSP_CHECK(server.UpdateDigestAlgorithm(DigestAlgorithm::Sha256).ok());
    RTSP_CHECK(WaitPeerClosed(fd));
    ::close(fd);
    const int md5 = ConnectAuthenticated(addr, config.auth.user, config.auth.realm, config.auth.password);
    RTSP_CHECK(md5 < 0);
    if (md5 >= 0)
        ::close(md5);
    RTSP_CHECK(server.UpdateDigestAlgorithm(DigestAlgorithm::Md5Sha256).ok());
    const int mixed = ConnectAuthenticated(addr, config.auth.user, config.auth.realm, config.auth.password);
    RTSP_CHECK(mixed >= 0);
    ::close(mixed);
    RTSP_CHECK(server.Shutdown(std::chrono::milliseconds(1000)).ok());
}
