/** UDP 端口配对、系统调用失败与 fd 释放回归测试。 */
#include "net/udp_socket.h"
#include "test_support.h"

#include <arpa/inet.h>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
unsigned candidates = 0;
unsigned conflicts = 0;
bool reject_pairs = false;
bool fail_name = false;
int connect_failure = 0;
unsigned connects = 0;

std::size_t OpenFds()
{
    DIR *dir = ::opendir("/proc/self/fd");
    RTSP_CHECK(dir != nullptr);
    if (dir == nullptr)
        return 0;
    std::size_t count = 0;
    while (const dirent *entry = ::readdir(dir))
    {
        if (entry->d_name[0] != '.')
            ++count;
    }
    ::closedir(dir);
    return count;
}

struct Pair
{
    int rtp = -1;
    int rtcp = -1;
    std::uint16_t rtp_port = 0;
    std::uint16_t rtcp_port = 0;
    ~Pair()
    {
        if (rtp >= 0)
            ::close(rtp);
        if (rtcp >= 0)
            ::close(rtcp);
    }
    ipc_rtsp::Result Create(std::uint16_t client_rtp = 40000, std::uint16_t client_rtcp = 40001)
    {
        return ipc_rtsp::detail::UdpSocket::CreateConnectedPair("127.0.0.1",
                                                                client_rtp,
                                                                client_rtcp,
                                                                12,
                                                                &rtp,
                                                                &rtcp,
                                                                &rtp_port,
                                                                &rtcp_port);
    }
};

int BindClient(std::uint16_t *port)
{
    const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (fd < 0 || ::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0)
    {
        if (fd >= 0)
            ::close(fd);
        return -1;
    }
    socklen_t size = sizeof addr;
    if (::getsockname(fd, reinterpret_cast<sockaddr *>(&addr), &size) != 0)
    {
        ::close(fd);
        return -1;
    }
    *port = ntohs(addr.sin_port);
    return fd;
}

void ReceiveByte(int fd, char expected)
{
    pollfd event{};
    event.fd = fd;
    event.events = POLLIN;
    RTSP_CHECK_EQ(::poll(&event, 1, 1000), 1);
    char data = 0;
    RTSP_CHECK_EQ(::recv(fd, &data, 1, MSG_DONTWAIT), 1);
    RTSP_CHECK_EQ(data, expected);
}
} // namespace

/* 只在此测试程序注入失败，不向产品接口增加故障开关。 */
extern "C" int __real_bind(int, const sockaddr *, socklen_t);
extern "C" int __wrap_bind(int fd, const sockaddr *addr, socklen_t len)
{
    const std::uint16_t port = ntohs(reinterpret_cast<const sockaddr_in *>(addr)->sin_port);
    if (port == 0)
        ++candidates;
    if (port != 0 && (reject_pairs || conflicts != 0))
    {
        if (conflicts != 0)
            --conflicts;
        errno = EADDRINUSE;
        return -1;
    }
    return __real_bind(fd, addr, len);
}

extern "C" int __real_getsockname(int, sockaddr *, socklen_t *);
extern "C" int __wrap_getsockname(int fd, sockaddr *addr, socklen_t *len)
{
    if (fail_name)
    {
        errno = EIO;
        return -1;
    }
    return __real_getsockname(fd, addr, len);
}

extern "C" int __real_connect(int, const sockaddr *, socklen_t);
extern "C" int __wrap_connect(int fd, const sockaddr *addr, socklen_t len)
{
    ++connects;
    if (connect_failure > 0 && connects == static_cast<unsigned>(connect_failure))
    {
        errno = ENETUNREACH;
        return -1;
    }
    return __real_connect(fd, addr, len);
}

RTSP_TEST_CASE(udp_pair_routes_rtp_and_rtcp_both_directions)
{
    Pair client;
    client.rtp = BindClient(&client.rtp_port);
    client.rtcp = BindClient(&client.rtcp_port);
    RTSP_CHECK(client.rtp >= 0 && client.rtcp >= 0);
    Pair server;
    RTSP_CHECK(server.Create(client.rtp_port, client.rtcp_port).ok());
    RTSP_CHECK(server.rtp_port != 0 && (server.rtp_port & 1u) == 0);
    RTSP_CHECK_EQ(server.rtcp_port, server.rtp_port + 1);
    for (int fd : { server.rtp, server.rtcp })
    {
        RTSP_CHECK((::fcntl(fd, F_GETFL) & O_NONBLOCK) != 0);
        RTSP_CHECK((::fcntl(fd, F_GETFD) & FD_CLOEXEC) != 0);
        int tos = 0;
        socklen_t len = sizeof tos;
        RTSP_CHECK_EQ(::getsockopt(fd, IPPROTO_IP, IP_TOS, &tos, &len), 0);
        RTSP_CHECK_EQ(tos, 12 << 2);
    }
    RTSP_CHECK_EQ(::send(server.rtp, "V", 1, 0), 1);
    ReceiveByte(client.rtp, 'V');
    RTSP_CHECK_EQ(::send(server.rtcp, "S", 1, 0), 1);
    ReceiveByte(client.rtcp, 'S');
    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    dest.sin_port = htons(server.rtp_port + 1);
    RTSP_CHECK_EQ(::sendto(client.rtcp, "R", 1, 0, reinterpret_cast<sockaddr *>(&dest), sizeof dest), 1);
    ReceiveByte(server.rtcp, 'R');
}

RTSP_TEST_CASE(udp_pair_conflicts_retry_and_exhaust_without_leaks)
{
    const std::size_t baseline = OpenFds();
    {
        conflicts = 2;
        candidates = 0;
        Pair pair;
        RTSP_CHECK(pair.Create().ok());
        RTSP_CHECK_EQ(conflicts, 0u);
        RTSP_CHECK(candidates >= 3 && candidates <= 64);
    }
    RTSP_CHECK_EQ(OpenFds(), baseline);
    reject_pairs = true;
    candidates = 0;
    Pair pair;
    const ipc_rtsp::Result result = pair.Create();
    reject_pairs = false;
    RTSP_CHECK(result.code == ipc_rtsp::Status::IoError && result.sys_errno == EADDRINUSE);
    RTSP_CHECK_EQ(candidates, 64u);
    RTSP_CHECK(pair.rtp == -1 && pair.rtcp == -1 && pair.rtp_port == 0 && pair.rtcp_port == 0);
    RTSP_CHECK_EQ(OpenFds(), baseline);
}

RTSP_TEST_CASE(udp_pair_system_errors_release_both_sockets)
{
    const std::size_t baseline = OpenFds();
    for (int failure = 0; failure <= 2; ++failure)
    {
        fail_name = failure == 0;
        connect_failure = failure;
        connects = 0;
        Pair pair;
        const ipc_rtsp::Result result = pair.Create();
        fail_name = false;
        connect_failure = 0;
        RTSP_CHECK(result.code == ipc_rtsp::Status::IoError);
        RTSP_CHECK_EQ(result.sys_errno, failure == 0 ? EIO : ENETUNREACH);
        RTSP_CHECK(pair.rtp == -1 && pair.rtcp == -1);
        RTSP_CHECK_EQ(OpenFds(), baseline);
    }
    Pair invalid;
    RTSP_CHECK(invalid.Create(0, 40001).code == ipc_rtsp::Status::InvalidArgument);
    RTSP_CHECK_EQ(OpenFds(), baseline);
}
