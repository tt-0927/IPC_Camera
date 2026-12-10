/**
 * @FilePath     : udp_socket.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-09-10 18:49:34
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-09-16 09:25:00
 * @Description  : UDP socket 与端口获取
 */

/*
 * RTP/RTCP over UDP 使用两个已 connect 的非阻塞 socket，fd 交由调用方的
 * track/sender 持有并负责 close。RTP 用内核分配的偶数端口，RTCP 绑定下一
 * 奇数端口，兼容只按 RTP+1 发送接收报告的客户端；不维护固定端口池。
 */
#pragma once

#include "ipc_rtsp/result.h"

#include <cstdint>
#include <string>

namespace ipc_rtsp
{
namespace detail
{

/** UDP socket 工具。 */
class UdpSocket
{
public:
    /**
     * @brief 创建非阻塞、CLOEXEC 的 RTP/RTCP socket 对，最多尝试 64 次端口候选。
     *
     * @param ip 对端 IPv4 文本（空视为非法）
     * @param rtp_port 对端 RTP 端口（非零）
     * @param rtcp_port 对端 RTCP 端口（非零，不要求相邻）
     * @param dscp DSCP 标记值（0-63）；-1 表示禁用标记
     * @param[out] rtp_fd 成功时交给调用方关闭
     * @param[out] rtcp_fd 成功时交给调用方关闭
     * @param[out] local_rtp_port 本端偶数端口
     * @param[out] local_rtcp_port 本端 RTP 端口加一
     * @return 失败关闭本轮全部 socket，输出不变；端口冲突耗尽返回 Io(EADDRINUSE)
     */
    static Result CreateConnectedPair(const std::string &ip,
                                      std::uint16_t rtp_port,
                                      std::uint16_t rtcp_port,
                                      int dscp,
                                      int *rtp_fd,
                                      int *rtcp_fd,
                                      std::uint16_t *local_rtp_port,
                                      std::uint16_t *local_rtcp_port);
};

} // namespace detail
} // namespace ipc_rtsp
