# TCP/UDP通信

<cite>
**本文引用的文件**   
- [IOBase.h](file://Hi3516/share/ipc_share/network/IOBase.h)
- [NetDefine.h](file://Hi3516/share/ipc_share/network/NetDefine.h)
- [TCPClient.h](file://Hi3516/share/ipc_share/network/tcp/TCPClient.h)
- [TCPServer.h](file://Hi3516/share/ipc_share/network/tcp/TCPServer.h)
- [TCPClientExample.h](file://Hi3516/share/ipc_share/network/example/TCPClientExample.h)
- [os_network_multicast.c](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c)
- [reach_os.c](file://Hi3516/hi3516_ipc/makepackage/reach_os.c)
</cite>

## 目录
1. [引言](#引言)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能考虑](#性能考虑)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录](#附录)

## 引言
本技术文档聚焦 IPC_Camera 的 TCP/UDP 通信模块，围绕以下目标展开：
- 深入解析 TCP 服务器实现：监听套接字创建、客户端连接管理、多线程处理模型与连接池机制。
- 详细说明 TCP 客户端实现：连接建立、重连策略、超时处理与错误恢复。
- 解释 UDP 通信机制：无连接数据传输、广播/组播支持、丢包检测与重传策略。
- 提供数据包编解码框架：协议格式定义、序列化/反序列化与版本兼容性处理。
- 总结性能优化技术：零拷贝传输、缓冲区管理与并发控制。
- 覆盖网络配置选项：端口绑定、地址族选择与协议参数调优。
- 解决常见网络问题：连接泄漏、内存溢出与性能瓶颈。

## 项目结构
IPC_Camera 的网络能力集中在 share/ipc_share/network 与 cam_share/communication/network 两个位置：
- tcp 子目录提供面向对象的 TCP 客户端与服务端抽象（基于 IOBase）。
- udp 子目录包含底层 UDP 封装与多播/广播能力。
- NetDefine.h 定义了消息头、回调类型与通用参数结构。
- IOBase.h 定义了统一的发送/接收/心跳接口。
- reach_os.c 对系统 socket API 进行轻量封装，便于跨平台调用。

```mermaid
graph TB
subgraph "网络抽象层"
IO["IOBase<br/>统一收发/心跳接口"]
ND["NetDefine<br/>消息头/参数/回调"]
end
subgraph "TCP 层"
TS["TCPServer<br/>服务端"]
TC["TCPClient<br/>客户端"]
EX["TCPClientExample<br/>示例"]
end
subgraph "UDP 层"
UM["os_network_multicast.c<br/>UDP/组播/广播"]
end
subgraph "OS 适配层"
RO["reach_os.c<br/>socket/send/recv 封装"]
end
IO --> TS
IO --> TC
ND --> IO
ND --> TS
ND --> TC
EX --> TC
UM --> RO
```

图示来源
- [IOBase.h:1-37](file://Hi3516/share/ipc_share/network/IOBase.h#L1-L37)
- [NetDefine.h:1-157](file://Hi3516/share/ipc_share/network/NetDefine.h#L1-L157)
- [TCPServer.h:1-154](file://Hi3516/share/ipc_share/network/tcp/TCPServer.h#L1-L154)
- [TCPClient.h:1-50](file://Hi3516/share/ipc_share/network/tcp/TCPClient.h#L1-L50)
- [TCPClientExample.h:1-20](file://Hi3516/share/ipc_share/network/example/TCPClientExample.h#L1-L20)
- [os_network_multicast.c:1-46](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L1-L46)
- [reach_os.c:89-199](file://Hi3516/hi3516_ipc/makepackage/reach_os.c#L89-L199)

章节来源
- [IOBase.h:1-37](file://Hi3516/share/ipc_share/network/IOBase.h#L1-L37)
- [NetDefine.h:1-157](file://Hi3516/share/ipc_share/network/NetDefine.h#L1-L157)
- [TCPClient.h:1-50](file://Hi3516/share/ipc_share/network/tcp/TCPClient.h#L1-L50)
- [TCPServer.h:1-154](file://Hi3516/share/ipc_share/network/tcp/TCPServer.h#L1-L154)
- [TCPClientExample.h:1-20](file://Hi3516/share/ipc_share/network/example/TCPClientExample.h#L1-L20)
- [os_network_multicast.c:1-46](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L1-L46)
- [reach_os.c:89-199](file://Hi3516/hi3516_ipc/makepackage/reach_os.c#L89-L199)

## 核心组件
- IOBase：统一抽象了 send/receive/set_heartbeat，为 TCP/UDP 提供一致接口。
- NetDefine：定义消息头 MessageHead_S、消息体 Message_S、用户参数 UserParam_S、初始化参数 InitParam_S/Param_S、回调函数类型等。
- TCPServer：面向连接的 TCP 服务端，负责监听、接受连接、会话管理、心跳与事件分发。
- TCPClient：面向连接的 TCP 客户端，负责连接建立、接收线程、队列缓冲、心跳与重连。
- os_network_multicast.c：UDP 套接字创建与组播/广播配置。
- reach_os.c：对 socket/bind/listen/connect/send/recv 等系统调用进行封装。

章节来源
- [IOBase.h:1-37](file://Hi3516/share/ipc_share/network/IOBase.h#L1-L37)
- [NetDefine.h:1-157](file://Hi3516/share/ipc_share/network/NetDefine.h#L1-L157)
- [TCPServer.h:1-154](file://Hi3516/share/ipc_share/network/tcp/TCPServer.h#L1-L154)
- [TCPClient.h:1-50](file://Hi3516/share/ipc_share/network/tcp/TCPClient.h#L1-L50)
- [os_network_multicast.c:1-46](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L1-L46)
- [reach_os.c:89-199](file://Hi3516/hi3516_ipc/makepackage/reach_os.c#L89-L199)

## 架构总览
下图展示从应用到 OS 的层次关系与数据流向：

```mermaid
graph TB
App["业务应用<br/>通过 IOBase 调用"]
TSvc["TCPServer<br/>监听/会话/心跳"]
TCl["TCPClient<br/>连接/接收/重连"]
Udp["UDP(组播/广播)<br/>os_network_multicast.c"]
OS["reach_os.c<br/>socket/send/recv 封装"]
App --> TSvc
App --> TCl
App --> Udp
TSvc --> OS
TCl --> OS
Udp --> OS
```

图示来源
- [TCPServer.h:1-154](file://Hi3516/share/ipc_share/network/tcp/TCPServer.h#L1-L154)
- [TCPClient.h:1-50](file://Hi3516/share/ipc_share/network/tcp/TCPClient.h#L1-L50)
- [os_network_multicast.c:1-46](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L1-L46)
- [reach_os.c:89-199](file://Hi3516/hi3516_ipc/makepackage/reach_os.c#L89-L199)

## 详细组件分析

### TCP 服务器（TCPServer）
- 职责
  - 监听套接字创建与端口绑定。
  - 接受新连接并维护会话集合。
  - 为每个会话启动接收线程或复用线程池。
  - 心跳检测与状态上报。
  - 将原始字节流按协议解帧后分发给上层回调。
- 关键设计
  - 继承 IOBase，对外暴露 send/receive/set_heartbeat。
  - 使用 unordered_set 管理活动会话，互斥量保护共享资源。
  - 内部方法 deal_connect/deal_disconnect/deal_error 处理生命周期事件。
  - receive(TcpAdapter*) 针对单会话读取；receive(Message_S&, UserParam_S&) 用于聚合分发。
- 多线程模型
  - 主线程负责 accept 与事件分发。
  - 每连接可分配独立接收线程，或使用线程池/事件循环（由 TcpAdapter 实现决定）。
- 连接池机制
  - 通过 m_sessions 维护活跃连接句柄，结合心跳与超时清理空闲连接。
  - 可扩展为固定大小连接池，限制最大并发会话数。

```mermaid
classDiagram
class IOBase {
+send(stMessage) int
+receive(stMessage) int
+set_heartbeat(pData, nLength) void
}
class TCPServer {
-m_stParam : Param_S
-m_server : shared_ptr<TcpAdapter>
-m_heartbeat : shared_ptr<Heartbeat>
-m_sessions : unordered_set<TcpAdapter*>
-m_nHeartbeatInterval : int
-m_mutex : mutex
-m_bExit : bool
-m_tid : thread
+send(stMessage) int
+receive(stMessage) int
+set_heartbeat(pData, nLength) void
+heartbeat_status(bStatus) void
-receive(pSession) void
-deal_data(pData, nDataLen) void
-deal_connect(pHandle) void
-deal_disconnect(pHandle) void
-deal_error(nError) void
}
IOBase <|-- TCPServer
```

图示来源
- [IOBase.h:1-37](file://Hi3516/share/ipc_share/network/IOBase.h#L1-L37)
- [TCPServer.h:1-154](file://Hi3516/share/ipc_share/network/tcp/TCPServer.h#L1-L154)

章节来源
- [TCPServer.h:1-154](file://Hi3516/share/ipc_share/network/tcp/TCPServer.h#L1-L154)

### TCP 客户端（TCPClient）
- 职责
  - 发起连接，管理连接生命周期。
  - 后台接收线程持续读取数据，入队 SafeQueue。
  - 心跳包定时发送与状态回调。
  - 断线自动重连与退避策略。
- 关键设计
  - 继承 IOBase，封装 TcpAdapter 与 Heartbeat。
  - 使用 std::thread 管理接收线程与重连线程。
  - 使用 SafeQueue<Message_S> 解耦接收与业务消费。
  - 提供 set_heartbeat 与 heartbeat_status 接口。
- 重连策略
  - 在 reconnect() 中实现指数退避或固定间隔重试。
  - 结合心跳失败与网络异常触发重连。
- 超时与错误恢复
  - 接收线程捕获异常与错误码，记录日志并尝试恢复。
  - 通过 throw_status 向上层报告连接状态变化。

```mermaid
sequenceDiagram
participant App as "应用"
participant Client as "TCPClient"
participant Adapter as "TcpAdapter"
participant OS as "reach_os.c"
App->>Client : init()/connect()
Client->>Adapter : 建立连接
Adapter->>OS : connect()/bind()/listen()
OS-->>Adapter : 返回fd/状态
Adapter-->>Client : 连接成功/失败
Client->>Client : 启动接收线程(receive)
loop 持续接收
Client->>Adapter : read()
Adapter->>OS : recv()/recvfrom()
OS-->>Adapter : 数据/EOF/错误
Adapter-->>Client : 解帧后的Message_S
Client->>Client : 入队SafeQueue
Client->>App : 回调/出队处理
end
Client->>Client : 心跳定时发送
Client->>Client : 断线检测 -> reconnect()
```

图示来源
- [TCPClient.h:1-50](file://Hi3516/share/ipc_share/network/tcp/TCPClient.h#L1-L50)
- [TCPClientExample.h:1-20](file://Hi3516/share/ipc_share/network/example/TCPClientExample.h#L1-L20)
- [reach_os.c:89-199](file://Hi3516/hi3516_ipc/makepackage/reach_os.c#L89-L199)

章节来源
- [TCPClient.h:1-50](file://Hi3516/share/ipc_share/network/tcp/TCPClient.h#L1-L50)
- [TCPClientExample.h:1-20](file://Hi3516/share/ipc_share/network/example/TCPClientExample.h#L1-L20)
- [reach_os.c:89-199](file://Hi3516/hi3516_ipc/makepackage/reach_os.c#L89-L199)

### UDP 通信（组播/广播）
- 套接字创建与模式
  - 使用 AF_INET + SOCK_DGRAM 创建 UDP 套接字。
  - 根据 entype 区分单播/组播/广播，设置源 IP、端口与组播地址。
- 组播/广播
  - 通过 setsockopt 加入组播组或启用广播。
  - 支持 INADDR_ANY 自动选择本地网卡。
- 丢包检测与重传
  - UDP 本身不可靠，需在应用层实现序列号、ACK/NACK 与重传逻辑。
  - 建议结合心跳与超时机制，统计丢包率并动态调整重传策略。

```mermaid
flowchart TD
Start(["开始"]) --> CreateSock["创建UDP套接字<br/>AF_INET + SOCK_DGRAM"]
CreateSock --> Mode{"通信模式?"}
Mode --> |单播| BindLocal["绑定本地IP/端口"]
Mode --> |组播| JoinGroup["加入组播组/设置TTL"]
Mode --> |广播| EnableBcast["启用广播选项"]
BindLocal --> SendRecv["发送/接收数据报"]
JoinGroup --> SendRecv
EnableBcast --> SendRecv
SendRecv --> DetectLoss{"丢包检测"}
DetectLoss --> |有丢包| Retransmit["重传/请求补发"]
DetectLoss --> |无丢包| Continue["继续收发"]
Retransmit --> Continue
Continue --> End(["结束"])
```

图示来源
- [os_network_multicast.c:1-46](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L1-L46)

章节来源
- [os_network_multicast.c:1-46](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L1-L46)

### 数据包编解码框架
- 协议头定义
  - 内部协议 MessageHead_S：包含魔数字节、项目代号、数据长度、动作码与校验字段，强制1字节对齐。
- 消息结构
  - Message_S：包含动作码、数据指针、数据长度、通信句柄与对端IP。
  - UserParam_S：用户自定义参数及其长度。
- 序列化/反序列化
  - 发送侧：组装 MessageHead_S + 载荷，按字节序写入缓冲区。
  - 接收侧：先解析头部，再按 nDataLength 读取载荷，最后交给回调处理。
- 版本兼容
  - 通过 nProjectCode 与 nActionCode 区分不同协议版本与业务场景。
  - 建议在扩展时保持向后兼容，新增字段放在尾部，旧客户端忽略未知字段。

```mermaid
classDiagram
class MessageHead_S {
+nCheckCode1[4] : uint8_t
+nProjectCode : int
+nDataLength : int
+nActionCode : int
+nCheckCode2 : int
}
class Message_S {
+nActionCode : ActionCode
+pData : const void*
+nDataLength : int
+pHandle : void*
+ip : string
}
class UserParam_S {
+pData : void*
+nLength : int
+clear() void
}
Message_S --> MessageHead_S : "使用"
```

图示来源
- [NetDefine.h:112-157](file://Hi3516/share/ipc_share/network/NetDefine.h#L112-L157)
- [NetDefine.h:25-51](file://Hi3516/share/ipc_share/network/NetDefine.h#L25-L51)

章节来源
- [NetDefine.h:1-157](file://Hi3516/share/ipc_share/network/NetDefine.h#L1-L157)

## 依赖关系分析
- 组件耦合
  - TCPServer/TCPClient 均依赖 IOBase 抽象与 NetDefine 数据结构。
  - TCPClient 依赖 Heartbeat 与 SafeQueue 实现心跳与缓冲。
  - UDP 模块依赖底层 reach_os.c 提供的 socket/send/recv 封装。
- 外部依赖
  - ZLMediaKit 提供 mk_tcp_client_* API（可选），可用于高性能 TCP 客户端场景。
  - libevent 示例展示了 bufferevent 的事件驱动模型（参考 evdns.c）。

```mermaid
graph LR
IO["IOBase"] --> TS["TCPServer"]
IO --> TC["TCPClient"]
ND["NetDefine"] --> IO
ND --> TS
ND --> TC
UM["UDP(os_network_multicast.c)"] --> RO["reach_os.c"]
ZM["ZLMediaKit(mk_tcp.h)"] -.可选.-> TC
```

图示来源
- [IOBase.h:1-37](file://Hi3516/share/ipc_share/network/IOBase.h#L1-L37)
- [NetDefine.h:1-157](file://Hi3516/share/ipc_share/network/NetDefine.h#L1-L157)
- [TCPServer.h:1-154](file://Hi3516/share/ipc_share/network/tcp/TCPServer.h#L1-L154)
- [TCPClient.h:1-50](file://Hi3516/share/ipc_share/network/tcp/TCPClient.h#L1-L50)
- [os_network_multicast.c:1-46](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L1-L46)
- [reach_os.c:89-199](file://Hi3516/hi3516_ipc/makepackage/reach_os.c#L89-L199)

章节来源
- [IOBase.h:1-37](file://Hi3516/share/ipc_share/network/IOBase.h#L1-L37)
- [NetDefine.h:1-157](file://Hi3516/share/ipc_share/network/NetDefine.h#L1-L157)
- [TCPServer.h:1-154](file://Hi3516/share/ipc_share/network/tcp/TCPServer.h#L1-L154)
- [TCPClient.h:1-50](file://Hi3516/share/ipc_share/network/tcp/TCPClient.h#L1-L50)
- [os_network_multicast.c:1-46](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L1-L46)
- [reach_os.c:89-199](file://Hi3516/hi3516_ipc/makepackage/reach_os.c#L89-L199)

## 性能考虑
- 零拷贝传输
  - 在可能的情况下，使用 sendmsg/recvmsg 与 iovec 减少内存拷贝。
  - 对于视频流，尽量直接转发媒体帧，避免中间拷贝。
- 缓冲区管理
  - 合理设置 Socket 发送/接收缓冲区大小（SO_SNDBUF/SO_RCVBUF）。
  - 使用对象池复用缓冲区，降低频繁分配开销。
- 并发控制
  - 服务端采用线程池或事件循环，限制最大并发连接数。
  - 客户端使用 SafeQueue 解耦读写，避免阻塞。
- 心跳与超时
  - 心跳间隔与超时时间需根据网络质量动态调整。
  - 快速失败与优雅降级，避免雪崩效应。
- 协议优化
  - 合并小包，减少系统调用次数。
  - 使用二进制协议与紧凑编码，降低带宽占用。

## 故障排查指南
- 连接泄漏
  - 检查会话集合是否及时清理，确保断开连接后释放资源。
  - 确认析构路径正确关闭 socket 与线程。
- 内存溢出
  - 监控 SafeQueue 长度与缓冲区大小，防止堆积。
  - 避免在回调中长时间持有大对象引用。
- 性能瓶颈
  - 使用 perf/top 观察 CPU 与上下文切换。
  - 检查锁竞争点（如 m_mutex）与线程数量。
- 常见问题定位
  - 端口冲突：确认 bind 成功且未被占用。
  - 防火墙/路由：检查 iptables 与 NAT 规则。
  - 组播不可达：验证组播路由与 IGMP 配置。

章节来源
- [TCPServer.h:1-154](file://Hi3516/share/ipc_share/network/tcp/TCPServer.h#L1-L154)
- [TCPClient.h:1-50](file://Hi3516/share/ipc_share/network/tcp/TCPClient.h#L1-L50)
- [os_network_multicast.c:1-46](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L1-L46)

## 结论
本模块以 IOBase 为统一抽象，提供了稳定的 TCP/UDP 通信能力。TCP 服务端具备完善的会话管理与心跳机制，客户端实现了可靠的接收线程与重连策略。UDP 层支持组播/广播，适合低延迟广播场景。通过合理的协议设计与性能优化，可在嵌入式平台上实现稳定高效的网络通信。

## 附录
- 网络配置选项
  - 端口绑定：通过 Param_S.stInitParam.nPort 指定监听/连接端口。
  - 地址族：默认 AF_INET，如需 IPv6 可扩展至 AF_INET6。
  - TLS/SSL：InitParam_S.bEnssl 与证书/密钥字段支持加密通道。
  - 队列大小：InitParam_S.nQueueSize 控制消息队列容量。
  - 心跳参数：InitParam_S.nHearbeatCode 与 nHeartbeatInterval 配置心跳行为。
- 回调与事件
  - fnDefaultCallback 与 callbackMap 支持按动作码分发处理。
  - Status_E 枚举用于连接状态上报。

章节来源
- [NetDefine.h:1-157](file://Hi3516/share/ipc_share/network/NetDefine.h#L1-L157)
- [IOBase.h:1-37](file://Hi3516/share/ipc_share/network/IOBase.h#L1-L37)
- [TCPClientExample.h:1-20](file://Hi3516/share/ipc_share/network/example/TCPClientExample.h#L1-L20)