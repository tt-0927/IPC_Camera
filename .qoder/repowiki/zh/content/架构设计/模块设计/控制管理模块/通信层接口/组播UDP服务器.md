# 组播UDP服务器

<cite>
**本文引用的文件**   
- [multicast_udp_server.h](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.h)
- [multicast_udp_server.cpp](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.cpp)
- [os_network_multicast.h](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.h)
- [os_network_multicast.c](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c)
- [DiscoveryProtocol.h](file://SDK/af_sdk/sdk_share/tools/discovery/DiscoveryProtocol.h)
- [DiscoveryProber.cpp](file://SDK/af_sdk/sdk_client/src/business/BG6_ZHSJ/DiscoveryProber.cpp)
- [NetTVSDKServer.h](file://Hi3516/share/ipc_share/protocols/tvsdk/include/NetTVSDKServer.h)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与优化](#性能与优化)
8. [网络配置、防火墙与NAT策略](#网络配置防火墙与nat策略)
9. [故障排查指南](#故障排查指南)
10. [结论](#结论)

## 简介
本文件面向“组播UDP服务器”子系统，系统性说明其在设备发现、心跳检测、连接状态管理、消息路由转发与广播机制中的实现原理与工程实践。文档覆盖：
- UDP组播通信基础：组播地址管理、套接字选项、数据包封装与传输优化
- 设备发现机制：探测包构建与解析、响应构造与回发
- 心跳检测与连接状态：基于时间戳与存活周期的在线性维护
- 组播消息路由与拓扑发现：多网卡出口选择、TTL控制与跨网段传播
- 网络配置、防火墙穿透与NAT处理：端口复用、IP_MULTICAST_IF、BPF过滤与客户端侧探测策略
- 配置示例、调试工具与性能监控方法

## 项目结构
该子系统由三层组成：
- 业务层：CMulticastUdpServer 提供设备发现、配置下发、重启等组播命令的处理入口
- 协议层：DiscoveryProtocol 负责JSON格式的探测/响应/网络配置包的编解码
- 传输层：os_network_multicast 封装底层UDP套接字、组播加入、发送/接收线程与异步队列

```mermaid
graph TB
subgraph "业务层"
MCAST["CMulticastUdpServer<br/>设备发现/配置/重启"]
end
subgraph "协议层"
DISC["DiscoveryProtocol<br/>JSON编解码"]
end
subgraph "传输层"
OSNET["os_network_multicast<br/>UDP/组播/广播/单播"]
end
MCAST --> DISC
MCAST --> OSNET
DISC --> OSNET
```

**图表来源**
- [multicast_udp_server.h:61-84](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.h#L61-L84)
- [DiscoveryProtocol.h:25-70](file://SDK/af_sdk/sdk_share/tools/discovery/DiscoveryProtocol.h#L25-L70)
- [os_network_multicast.h:57-85](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.h#L57-L85)

**章节来源**
- [multicast_udp_server.h:28-59](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.h#L28-L59)
- [os_network_multicast.h:29-85](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.h#L29-L85)

## 核心组件
- CMulticastUdpServer：单例服务，负责初始化组播Socket、启动收发线程、解析并分发搜索/配置/重启命令、构造并发送设备信息回复
- os_network_multicast：提供统一的UDP接口，支持UNICAST/MULTICAST/SPECAST/BROADCAST四种模式；内置接收线程、可选的异步发送队列与线程
- DiscoveryProtocol：定义并实现探测包、响应包、未登录网络配置的JSON结构与编解码函数
- DiscoveryProber（客户端）：在客户端侧通过组播地址与端口进行设备探测，设置TTL、接口与重试策略

关键常量与默认值：
- 组播地址与端口：MULIT_ADDR_DEFAULT、MULIT_PORT_DEFAULT
- 设备发现组播地址与端口：NET_DISCOVERY_MCAST_ADDR、NET_DISCOVERY_MCAST_PORT

**章节来源**
- [multicast_udp_server.h:28-59](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.h#L28-L59)
- [os_network_multicast.h:57-85](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.h#L57-L85)
- [DiscoveryProtocol.h:25-70](file://SDK/af_sdk/sdk_share/tools/discovery/DiscoveryProtocol.h#L25-L70)
- [NetTVSDKServer.h:6750-6751](file://Hi3516/share/ipc_share/protocols/tvsdk/include/NetTVSDKServer.h#L6750-L6751)

## 架构总览
下图展示从客户端探测到设备响应的端到端流程，以及服务端内部的消息分发路径。

```mermaid
sequenceDiagram
participant Client as "客户端(DiscoveryProber)"
participant Net as "OS网络(os_network_multicast)"
participant Server as "CMulticastUdpServer"
participant Proto as "DiscoveryProtocol"
Client->>Net : 发送探测包(JSON)<br/>目标 : NET_DISCOVERY_MCAST_ADDR : PORT
Net-->>Server : 接收数据回调(UserRecv_S)
Server->>Proto : 解析探测包(parse_probe_json)
Proto-->>Server : 校验结果/设备信息
Server->>Proto : 构建响应(build_response_json)
Server->>Net : 组播发送响应
Net-->>Client : 返回设备信息
```

**图表来源**
- [DiscoveryProber.cpp:112-148](file://SDK/af_sdk/sdk_client/src/business/BG6_ZHSJ/DiscoveryProber.cpp#L112-L148)
- [DiscoveryProtocol.h:25-70](file://SDK/af_sdk/sdk_share/tools/discovery/DiscoveryProtocol.h#L25-L70)
- [multicast_udp_server.cpp:126-142](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.cpp#L126-L142)
- [os_network_multicast.c:451-504](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L451-L504)

## 详细组件分析

### 传输层：os_network_multicast
职责与能力：
- 统一创建UDP Socket，根据类型（UNICAST/MULTICAST/SPECAST/BROADCAST）配置套接字选项
- 组播加入：IP_ADD_MEMBERSHIP，指定接口：IP_MULTICAST_IF
- 本地回环控制：IP_MULTICAST_LOOP
- 缓冲区与超时：SO_RCVBUF/SO_SNDBUF、SO_RCVTIMEO
- 接收线程：os_networkmulticast_recv / os_networkunque_recv，回调用户处理函数
- 发送接口：os_networkmulticast_send / os_networkunque_send / os_networkbroadcast_send
- 异步发送：可选队列+线程，降低主线程阻塞

关键数据结构：
- NetworkMulticast_S：包含网络类型、源/目的地址、组播地址与端口、回调函数、socket描述符、发送/接收地址缓存、超时、缓冲大小、异步标志与队列句柄、线程句柄等

```mermaid
classDiagram
class NetworkMulticast_S {
+NetworkType_EN entype
+Network_S stsrc_ip_info
+Network_S stdst_ip_info
+char amcast_ip[16]
+int nmcast_port
+HandleData fnhandledata
+int nfd
+sockaddr_in stmucast_addr
+sockaddr_in stunque_addr
+sockaddr_in stbroadcast_addr
+int nflags
+timeval sttimeout
+int nrecv_opt
+int nsend_opt
+int nread_size
+UserRecv_S stuser_recv_handle
+int loopBack
+OS_QueHndl sthndl
+OS_streamRingBufHndl astRingBufHndl[4]
+int nasynchronous
+int nasynchronous_size
+int nasynchronous_sendsize
+int nExit
+OS_ThrHndl handle_thr
+OS_ThrHndl recv_thr
}
```

**图表来源**
- [os_network_multicast.h:29-85](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.h#L29-L85)

初始化与组播加入流程：
```mermaid
flowchart TD
Start(["初始化"]) --> CreateSock["创建UDP Socket"]
CreateSock --> SetOptions["设置SO_REUSEADDR/SO_RCVTIMEO<br/>SO_RCVBUF/SO_SNDBUF"]
SetOptions --> TypeCheck{"网络类型?"}
TypeCheck --> |MULTICAST| JoinGroup["IP_ADD_MEMBERSHIP"]
TypeCheck --> |SPECAST| SetIf["IP_MULTICAST_IF"]
TypeCheck --> |UNICAST/BROADCAST| BindAddr["绑定地址/端口"]
JoinGroup --> Loopback["IP_MULTICAST_LOOP"]
SetIf --> Loopback
Loopback --> RecvThread["启动接收线程"]
BindAddr --> RecvThread
RecvThread --> End(["就绪"])
```

**图表来源**
- [os_network_multicast.c:83-209](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L83-L209)

发送与接收线程：
- 组播发送：os_networkmulticast_send，支持同步与异步（队列+线程）
- 组播接收：os_networkmulticast_recv，循环recvfrom并调用回调
- 单播发送：os_networkunque_send / os_networkunque_ip_send
- 广播发送：os_networkbroadcast_send

**章节来源**
- [os_network_multicast.c:12-209](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L12-L209)
- [os_network_multicast.c:212-504](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L212-L504)
- [os_network_multicast.c:506-757](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L506-L757)

### 业务层：CMulticastUdpServer
职责与能力：
- 初始化组播Socket并启动接收线程
- 解析收到的组播命令：SEARCH/CONFIGNET/CAMERA_REBOOT
- 构造并发送设备信息回复（版本、型号、UUID、SN、运行时长、DHCP/IP/MASK/GATEWAY/MAC/FDNS等）
- 处理网络配置请求，更新系统网络参数
- 触发设备重启

```mermaid
classDiagram
class CMulticastUdpServer {
-NetworkMulticast_S* m_stuMulticastHandle
-std : : thread m_sendThread
-std : : string m_strUuid
-time_t m_nStartTime
+init() IpcRet_E
+deinit() IpcRet_E
-network_multicast_handle(void*) void*
-search_response(void*) void
-config_response(void*) void
-reboot_response(void*) void
-multicast_sendLoop() void*
}
```

**图表来源**
- [multicast_udp_server.h:61-84](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.h#L61-L84)

设备发现响应流程：
```mermaid
sequenceDiagram
participant OS as "os_network_multicast"
participant Srv as "CMulticastUdpServer"
participant Sys as "系统网络信息"
participant Net as "os_network_multicast"
OS-->>Srv : 收到组播数据(UserRecv_S)
Srv->>Sys : 获取系统网络信息(get_system_networkInfo)
Srv->>Srv : 组装REPLY OK报文(版本/型号/UUID/SN/运行时长/DHCP/IP/MASK/GATEWAY/MAC/FDNS)
Srv->>Net : 组播发送(REPLY OK)
```

**图表来源**
- [multicast_udp_server.cpp:126-142](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.cpp#L126-L142)

**章节来源**
- [multicast_udp_server.h:28-59](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.h#L28-L59)
- [multicast_udp_server.cpp:126-164](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.cpp#L126-L164)

### 协议层：DiscoveryProtocol
职责与能力：
- 构建探测包JSON：build_probe_json
- 解析探测包：parse_probe_json
- 构建响应包JSON：build_response_json
- 构建/解析未登录网络配置JSON：build_set_network_json / parse_set_network_json
- 解析响应包JSON：parse_response_json

```mermaid
flowchart TD
A["客户端发起探测"] --> B["build_probe_json()"]
B --> C["组播发送探测包"]
C --> D["设备收到并parse_probe_json()"]
D --> E["build_response_json()"]
E --> F["组播发送响应包"]
F --> G["客户端parse_response_json()"]
```

**图表来源**
- [DiscoveryProtocol.h:25-70](file://SDK/af_sdk/sdk_share/tools/discovery/DiscoveryProtocol.h#L25-L70)

**章节来源**
- [DiscoveryProtocol.h:25-70](file://SDK/af_sdk/sdk_share/tools/discovery/DiscoveryProtocol.h#L25-L70)

### 客户端侧：DiscoveryProber
职责与能力：
- 设置组播接口：IP_MULTICAST_IF
- 设置TTL：IP_MULTICAST_TTL
- 构造目标地址：NET_DISCOVERY_MCAST_ADDR:NET_DISCOVERY_MCAST_PORT
- 构建探测JSON并多次发送（带退避延迟），等待响应

```mermaid
sequenceDiagram
participant App as "应用"
participant Prober as "DiscoveryProber"
participant Net as "OS网络"
App->>Prober : 开始设备探测
Prober->>Net : setsockopt(IP_MULTICAST_IF)
Prober->>Net : setsockopt(IP_MULTICAST_TTL)
Prober->>Net : 构造目标地址(NET_DISCOVERY_MCAST_ADDR : PORT)
Prober->>Net : 构建并发送探测JSON(多次, 间隔延迟)
Net-->>App : 返回设备响应
```

**图表来源**
- [DiscoveryProber.cpp:112-148](file://SDK/af_sdk/sdk_client/src/business/BG6_ZHSJ/DiscoveryProber.cpp#L112-L148)

**章节来源**
- [DiscoveryProber.cpp:112-148](file://SDK/af_sdk/sdk_client/src/business/BG6_ZHSJ/DiscoveryProber.cpp#L112-L148)

## 依赖关系分析
- CMulticastUdpServer 依赖 os_network_multicast 提供的组播收发能力
- CMulticastUdpServer 依赖系统网络信息接口以填充设备信息
- DiscoveryProtocol 为上层提供稳定的JSON编解码契约
- DiscoveryProber 作为客户端，依赖常量 NET_DISCOVERY_MCAST_ADDR/PORT 与服务端对齐

```mermaid
graph LR
CM["CMulticastUdpServer"] --> ON["os_network_multicast"]
CM --> SYS["系统网络信息"]
CM --> DP["DiscoveryProtocol"]
CP["DiscoveryProber(客户端)"] --> DP
CP --> CONST["NET_DISCOVERY_* 常量"]
```

**图表来源**
- [multicast_udp_server.h:61-84](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.h#L61-L84)
- [DiscoveryProtocol.h:25-70](file://SDK/af_sdk/sdk_share/tools/discovery/DiscoveryProtocol.h#L25-L70)
- [NetTVSDKServer.h:6750-6751](file://Hi3516/share/ipc_share/protocols/tvsdk/include/NetTVSDKServer.h#L6750-L6751)

**章节来源**
- [multicast_udp_server.h:61-84](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.h#L61-L84)
- [DiscoveryProtocol.h:25-70](file://SDK/af_sdk/sdk_share/tools/discovery/DiscoveryProtocol.h#L25-L70)
- [NetTVSDKServer.h:6750-6751](file://Hi3516/share/ipc_share/protocols/tvsdk/include/NetTVSDKServer.h#L6750-L6751)

## 性能与优化
- 套接字选项优化
  - SO_REUSEADDR：允许多实例绑定同一端口，便于热重载
  - IP_MULTICAST_LOOP：控制是否接收本机发出的组播报文
  - IP_MULTICAST_TTL：控制跨网段传播范围，避免泛洪
  - IP_MULTICAST_IF：在多网卡环境下明确出口网卡，提升确定性
  - SO_RCVBUF/SO_SNDBUF：增大缓冲区以降低丢包概率
- 异步发送
  - 使用队列+独立线程将发送操作与业务逻辑解耦，减少主线程阻塞
- 接收线程
  - 独立的接收线程轮询recvfrom，及时回调业务处理，提高吞吐
- 批量与分片
  - 大报文按DATASIZE分段发送/接收，避免单次过大导致内核或驱动瓶颈

建议：
- 在高负载场景下开启异步发送，并合理设置队列长度与线程栈大小
- 调整SO_RCVBUF/SO_SNDBUF以匹配实际报文大小与频率
- 合理设置IP_MULTICAST_TTL，避免跨域泛洪造成网络拥塞

**章节来源**
- [os_network_multicast.c:83-209](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L83-L209)
- [os_network_multicast.c:380-449](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L380-L449)
- [os_network_multicast.c:451-504](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L451-L504)

## 网络配置、防火墙与NAT策略
- 组播地址与端口
  - 设备侧默认：MULIT_ADDR_DEFAULT、MULIT_PORT_DEFAULT
  - SDK发现协议：NET_DISCOVERY_MCAST_ADDR、NET_DISCOVERY_MCAST_PORT
- 防火墙穿透
  - 允许UDP入站/出站至组播地址与端口
  - 若需跨网段，确保路由器/交换机启用PIM或组播路由，并放行相应TTL
- NAT处理
  - 组播通常不穿越NAT，建议在局域网内使用；跨公网场景建议使用TCP/HTTPS或专用中继
  - 客户端侧可通过DiscoveryProber设置IP_MULTICAST_IF与IP_MULTICAST_TTL，限定探测范围
- 多网卡出口选择
  - 使用IP_MULTICAST_IF指定出口网卡，避免路由表不确定导致的不可达
- 端口复用与冲突
  - 使用SO_REUSEADDR避免端口占用问题；必要时调整nmcast_port

配置要点：
- 服务端：正确设置amcast_ip、nmcast_port、loopBack、nrecv_opt/nsend_opt
- 客户端：设置IP_MULTICAST_IF、IP_MULTICAST_TTL，目标地址为NET_DISCOVERY_MCAST_ADDR:PORT

**章节来源**
- [multicast_udp_server.h:28-35](file://Hi3516/share/ipc_share/control/communication/multicast_udp_server.h#L28-L35)
- [NetTVSDKServer.h:6750-6751](file://Hi3516/share/ipc_share/protocols/tvsdk/include/NetTVSDKServer.h#L6750-L6751)
- [DiscoveryProber.cpp:112-148](file://SDK/af_sdk/sdk_client/src/business/BG6_ZHSJ/DiscoveryProber.cpp#L112-L148)
- [os_network_multicast.c:154-199](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L154-L199)

## 故障排查指南
常见问题与定位步骤：
- 无法收到组播报文
  - 检查是否已加入组播组：IP_ADD_MEMBERSHIP
  - 确认IP_MULTICAST_LOOP与IP_MULTICAST_IF设置正确
  - 验证防火墙规则是否放行对应UDP端口与组播地址
- 发送失败或丢包
  - 增大SO_RCVBUF/SO_SNDBUF
  - 启用异步发送，避免主线程阻塞
  - 检查IP_MULTICAST_TTL是否过小导致跨网段不可达
- 多网卡环境路由不确定
  - 显式设置IP_MULTICAST_IF指定出口网卡
- 客户端探测无响应
  - 核对NET_DISCOVERY_MCAST_ADDR/PORT是否与设备一致
  - 检查客户端是否设置了正确的IP_MULTICAST_IF与TTL

实用命令与工具：
- tcpdump：抓取UDP组播报文，过滤目标地址与端口
- ifconfig/ip addr：查看网卡信息与组播组成员
- iptables/nftables：检查防火墙规则对UDP与组播的影响

**章节来源**
- [os_network_multicast.c:154-209](file://Hi3516/share/cam_share/communication/network/udp/os_network_multicast.c#L154-L209)
- [DiscoveryProber.cpp:112-148](file://SDK/af_sdk/sdk_client/src/business/BG6_ZHSJ/DiscoveryProber.cpp#L112-L148)

## 结论
本组播UDP服务器通过清晰的三层架构（业务/协议/传输）实现了可靠的设备发现、配置下发与重启控制。传输层提供了灵活的UDP接口与多线程模型，业务层聚焦于命令解析与设备信息组装，协议层保证JSON契约的稳定与可扩展。结合合理的网络配置、防火墙与NAT策略，可在局域网环境中高效完成设备拓扑发现与管理。在生产部署中，建议关注TTL控制、出口网卡选择、缓冲区调优与异步发送，以获得更佳的稳定性与性能表现。