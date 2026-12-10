/**
 * @FilePath     : udp_socket.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-09-10 18:49:34
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-09-16 09:25:00
 * @Description  : UDP socket 实现
 */

#include "net/udp_socket.h"

#include "support/log.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace ipc_rtsp
{
namespace detail
{
namespace
{
constexpr const char *kTag = "udp";
constexpr unsigned kPortPairAttempts = 64;

/* 先绑定再 connect，保证端口独占；不能使用 SO_REUSEADDR 隐藏冲突。 */
Result BindSocket(std::uint16_t port, int *fd, std::uint16_t *local_port)
{
    const int sock = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (sock < 0)
    {
        return Result::Io(errno);
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(sock, reinterpret_cast<sockaddr *>(&addr), sizeof addr) < 0)
    {
        const int saved = errno;
        ::close(sock);
        return Result::Io(saved);
    }

    socklen_t local_len = sizeof addr;
    if (::getsockname(sock, reinterpret_cast<sockaddr *>(&addr), &local_len) < 0)
    {
        const int saved = errno;
        ::close(sock);
        return Result::Io(saved);
    }
    *fd = sock;
    *local_port = ntohs(addr.sin_port);
    return Result::Ok();
}

void SetDscp(int sock, int dscp)
{
    if (dscp >= 0)
    {
        /* DSCP 占 ToS 字节高 6 位：左移 2 位写入 IP_TOS，低 2 位 ECN 保留 0。 */
        const int tos = (dscp & 0x3f) << 2;
        if (::setsockopt(sock, IPPROTO_IP, IP_TOS, &tos, sizeof tos) < 0)
        {
            IPC_RTSP_LOGW(kTag, "设置UDP DSCP失败 dscp:%d errno:%d", dscp, errno);
        }
    }
}
} // namespace

Result UdpSocket::CreateConnectedPair(const std::string &ip,
                                      std::uint16_t rtp_port,
                                      std::uint16_t rtcp_port,
                                      int dscp,
                                      int *rtp_fd,
                                      int *rtcp_fd,
                                      std::uint16_t *local_rtp_port,
                                      std::uint16_t *local_rtcp_port)
{
    sockaddr_in peer{};
    peer.sin_family = AF_INET;
    if (rtp_fd == nullptr || rtcp_fd == nullptr || rtp_fd == rtcp_fd || local_rtp_port == nullptr || local_rtcp_port == nullptr ||
        local_rtp_port == local_rtcp_port || rtp_port == 0 || rtcp_port == 0 || ::inet_pton(AF_INET, ip.c_str(), &peer.sin_addr) != 1)
    {
        return Result::Fail(Status::InvalidArgument);
    }

    for (unsigned attempt = 0; attempt < kPortPairAttempts; ++attempt)
    {
        int rtp = -1;
        int rtcp = -1;
        std::uint16_t local_rtp = 0;
        std::uint16_t local_rtcp = 0;
        Result result = BindSocket(0, &rtp, &local_rtp);
        if (!result.ok())
        {
            return result;
        }
        if ((local_rtp & 1u) != 0u)
        {
            ::close(rtp);
            continue;
        }
        result = BindSocket(static_cast<std::uint16_t>(local_rtp + 1), &rtcp, &local_rtcp);
        if (!result.ok())
        {
            ::close(rtp);
            if (result.sys_errno == EADDRINUSE)
            {
                continue;
            }
            return result;
        }

        peer.sin_port = htons(rtp_port);
        const int rtp_connected = ::connect(rtp, reinterpret_cast<sockaddr *>(&peer), sizeof peer);
        peer.sin_port = htons(rtcp_port);
        if (rtp_connected < 0 || ::connect(rtcp, reinterpret_cast<sockaddr *>(&peer), sizeof peer) < 0)
        {
            const int saved = errno;
            ::close(rtp);
            ::close(rtcp);
            return Result::Io(saved);
        }
        SetDscp(rtp, dscp);
        SetDscp(rtcp, dscp);
        *rtp_fd = rtp;
        *rtcp_fd = rtcp;
        *local_rtp_port = local_rtp;
        *local_rtcp_port = local_rtcp;
        return Result::Ok();
    }
    return Result::Io(EADDRINUSE);
}

} // namespace detail
} // namespace ipc_rtsp
