# WebSocket数据结构

<cite>
**本文引用的文件**   
- [CommonServer.h](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.h)
- [WSBase.h](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h)
- [websocket_common.h](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_common.h)
- [websocket_client.h](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.h)
- [ws.c](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c)
- [websockets.cmake](file://Hi3516/ipc_platform/lib/websockets/websockets.cmake)
- [nginx.conf](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf)
- [UpgradeCommunicate.cpp](file://Hi3516/hi3516_ipc/upgrade/communication/upgrade_communicate.cpp)
- [AlarmModule.cpp](file://SDK/af_sdk/sdk_server/src/service/BG6_ZHSJ/BU_SJCL/AlarmModule.cpp)
- [ServerSession.h](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h)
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
本文件面向IPC_Camera项目的WebSocket通信，聚焦于握手阶段的数据交换格式、WebSocket帧结构、实时消息JSON规范、心跳机制、二进制大数据分片传输方案，以及连接建立/维护/关闭的完整流程与错误重连策略。文档以代码仓库中的实际实现为依据，对协议层与业务层进行系统化梳理，帮助开发者快速理解并正确集成WebSocket能力。

## 项目结构
本项目在多个平台路径中实现了WebSocket相关能力：
- 基于libwebsockets的服务端封装（C++）：提供通用服务器、基础抽象、参数与回调定义。
- 基于libevent的WebSocket帧解析（C）：实现RFC6455帧解析、掩码处理与长度字段解析。
- 客户端侧封装（C/C++）：提供连接、发送、重连等能力。
- Nginx反向代理配置：用于将HTTP升级请求转发到后端WebSocket服务。
- SDK服务端示例：展示告警事件通过WebSocket推送的JSON结构与队列机制。

```mermaid
graph TB
subgraph "设备端"
WS_Server["WebSocket服务端<br/>CommonServer / WSBase"]
Frame_Parser["WebSocket帧解析<br/>libevent ws.c"]
Client_Lib["WebSocket客户端封装<br/>websocket_client"]
end
subgraph "网络边缘"
Nginx["Nginx反向代理<br/>WebSocket升级转发"]
end
subgraph "云端/PC端"
SDK_Server["SDK服务端<br/>AlarmModule / ServerSession"]
end
Client_Lib --> Nginx
Nginx --> WS_Server
WS_Server --> Frame_Parser
WS_Server --> SDK_Server
```

图表来源
- [CommonServer.h:23-56](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.h#L23-L56)
- [WSBase.h:138-216](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L138-L216)
- [ws.c:243-316](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c#L243-L316)
- [websocket_client.h:34-61](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.h#L34-L61)
- [nginx.conf:267-273](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf#L267-L273)
- [AlarmModule.cpp:402-423](file://SDK/af_sdk/sdk_server/src/service/BG6_ZHSJ/BU_SJCL/AlarmModule.cpp#L402-L423)
- [ServerSession.h:106-137](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h#L106-L137)

章节来源
- [CommonServer.h:23-56](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.h#L23-L56)
- [WSBase.h:138-216](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L138-L216)
- [websocket_client.h:34-61](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.h#L34-L61)
- [ws.c:243-316](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c#L243-L316)
- [nginx.conf:267-273](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf#L267-L273)
- [AlarmModule.cpp:402-423](file://SDK/af_sdk/sdk_server/src/service/BG6_ZHSJ/BU_SJCL/AlarmModule.cpp#L402-L423)
- [ServerSession.h:106-137](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h#L106-L137)

## 核心组件
- WebSocket服务端封装（CommonServer）
  - 管理lws上下文、虚拟主机、协议、客户端集合与消息队列。
  - 提供send_data接口，支持文本与二进制数据发送。
  - 包含心跳线程与回调入口。
- WebSocket基础抽象（WSBase）
  - 定义关闭状态、句柄、回调参数、日志等级、初始化参数（必需/可选）。
  - 定义发送类型枚举（文本/二进制）、状态回调、心跳回调。
- WebSocket帧解析（libevent ws.c）
  - 实现RFC6455帧解析：操作码、FIN位、掩码位、负载长度（7/16/64位）、掩码密钥、载荷解码。
  - 包含消息大小限制与错误帧处理。
- WebSocket客户端封装（websocket_client）
  - 提供连接、异步发送、重连、状态回调、用户参数等能力。
  - 使用libwebsockets或自定义实现。
- Nginx反向代理
  - 将HTTP Upgrade请求转发至后端WebSocket服务，设置超时与头部透传。
- SDK服务端告警推送
  - 构造告警JSON并通过WebSocket批量推送；维护会话消息队列与内容提供者唤醒机制。

章节来源
- [CommonServer.h:23-145](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.h#L23-L145)
- [WSBase.h:17-216](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L17-L216)
- [ws.c:243-316](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c#L243-L316)
- [websocket_client.h:34-70](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.h#L34-L70)
- [nginx.conf:267-273](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf#L267-L273)
- [AlarmModule.cpp:402-423](file://SDK/af_sdk/sdk_server/src/service/BG6_ZHSJ/BU_SJCL/AlarmModule.cpp#L402-L423)
- [ServerSession.h:106-137](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h#L106-L137)

## 架构总览
WebSocket通信链路包括：
- 客户端发起HTTP GET并携带Upgrade: websocket与Sec-WebSocket-*头。
- Nginx将升级请求转发至后端WebSocket服务（端口9000）。
- 服务端基于libwebsockets完成握手，进入WebSocket帧通道。
- 业务层通过CommonServer/WSBase提供的API收发文本/二进制帧。
- 心跳由服务端定时触发，客户端按约定响应Pong。
- 告警等实时消息以JSON文本帧推送，二进制数据（视频帧/图片）采用分片二进制帧传输。

```mermaid
sequenceDiagram
participant Client as "客户端"
participant Nginx as "Nginx反向代理"
participant Server as "WebSocket服务端"
participant App as "业务逻辑(告警/心跳)"
Client->>Nginx : HTTP GET /ws<br/>Upgrade : websocket<br/>Sec-WebSocket-*
Nginx->>Server : 转发升级请求
Server-->>Nginx : 101 Switching Protocols
Nginx-->>Client : 101 Switching Protocols
Note over Client,Server : WebSocket帧通道建立
loop 心跳
Server->>Client : Ping(文本/二进制)
Client->>Server : Pong
end
App->>Server : 生成告警JSON
Server->>Client : Text Frame(JSON)
App->>Server : 生成视频帧/图片分片
Server->>Client : Binary Frame(分片)
```

图表来源
- [nginx.conf:267-273](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf#L267-L273)
- [CommonServer.h:64-100](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.h#L64-L100)
- [WSBase.h:63-68](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L63-L68)
- [AlarmModule.cpp:402-423](file://SDK/af_sdk/sdk_server/src/service/BG6_ZHSJ/BU_SJCL/AlarmModule.cpp#L402-L423)

## 详细组件分析

### WebSocket握手阶段数据交换
- 客户端请求头关键字段
  - Upgrade: websocket
  - Connection: Upgrade
  - Sec-WebSocket-Key: 随机Base64值
  - Sec-WebSocket-Version: 13
  - Sec-WebSocket-Protocol: 子协议名称（可选，与服务端配置一致）
- 服务端响应头关键字段
  - 状态行: 101 Switching Protocols
  - Upgrade: websocket
  - Connection: Upgrade
  - Sec-WebSocket-Accept: 基于Key计算的校验值
  - Sec-WebSocket-Protocol: 子协议确认（可选）
- 说明
  - 本项目通过Nginx将升级请求转发至后端WebSocket服务，确保关键头部透传与超时配置正确。
  - 子协议名称由WSBase的WebSocketNeedParam_S.strProtocolName指定，需与客户端保持一致。

章节来源
- [nginx.conf:267-273](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf#L267-L273)
- [WSBase.h:138-159](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L138-L159)

### WebSocket帧数据结构
- 帧头字段
  - FIN: 1位，表示是否最后一帧
  - RSV1/RSV2/RSV3: 各1位，通常为0
  - Opcode: 4位，控制帧或数据帧类型
    - 0x0: 延续帧
    - 0x1: 文本帧
    - 0x2: 二进制帧
    - 0x8: 关闭帧
    - 0x9: Ping
    - 0xA: Pong
  - MASK: 1位，客户端帧必须为1
  - Payload Length: 7/16/64位，根据长度字段编码
- 载荷与掩码
  - 若MASK=1，则紧随长度为4字节的掩码密钥，载荷按字节异或解码
- 解析实现
  - libevent ws.c实现RFC6455帧解析，包含长度字段分支、掩码处理、错误帧与超限保护

```mermaid
flowchart TD
Start(["接收原始字节"]) --> CheckLen{"至少2字节?"}
CheckLen --> |否| Incomplete["返回不完整数据"]
CheckLen --> |是| ParseHeader["解析第1字节(FIN/Opcode)<br/>第2字节(MASK/PayloadLength)"]
ParseHeader --> LenField{"PayloadLength <= 125?"}
LenField --> |是| Use7Bit["直接使用7位长度"]
LenField --> |否| Check126{"==126?"}
Check126 --> |是| Read16["读取16位长度"]
Check126 --> |否| Check127{"==127?"}
Check127 --> |是| Read64["读取64位长度(大端)"]
Check127 --> |否| ErrorFrame["错误帧"]
Read16 --> MaskCheck{"MASK=1?"}
Read64 --> MaskCheck
Use7Bit --> MaskCheck
MaskCheck --> |是| ReadMask["读取4字节掩码密钥"]
MaskCheck --> |否| SkipMask["跳过掩码"]
ReadMask --> DecodePayload["按掩码解码载荷"]
SkipMask --> DecodePayload
DecodePayload --> End(["返回Opcode/载荷"])
ErrorFrame --> End
Incomplete --> End
```

图表来源
- [ws.c:243-316](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c#L243-L316)

章节来源
- [ws.c:243-316](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c#L243-L316)

### 实时通信消息JSON格式
- 通用结构
  - Event: 事件类型（如ChannelStatus）
  - Command: 命令码（数值）
  - ChannelInfo: 通道信息对象（具体字段由设备侧转换）
- 推送方式
  - 服务端构造JSON字符串后，通过WebSocket批量推送到在线客户端
- 示例字段
  - Event: "ChannelStatus"
  - Command: NET_NOTIFY_CHANNEL_STATUS
  - ChannelInfo: { ... }

章节来源
- [AlarmModule.cpp:402-423](file://SDK/af_sdk/sdk_server/src/service/BG6_ZHSJ/BU_SJCL/AlarmModule.cpp#L402-L423)

### 心跳检测机制
- 数据包类型
  - Ping/Pong：对应WebSocket控制帧Opcode 0x9/0xA
  - 自定义心跳：可通过文本帧承载心跳标识（例如WCT_PING/WCT_PONG）
- 定时策略
  - 服务端可启动独立心跳线程周期性发送Ping
  - 客户端收到Ping后应回复Pong，保持连接活跃
- 实现要点
  - CommonServer提供sendHeartbeatThread线程
  - WSBase定义HeartbeatCallbackParam_S与HeartbeatCallbackFunc，允许上层定制心跳载荷
  - 升级模块中也存在心跳回调绑定与处理逻辑

章节来源
- [CommonServer.h:83-88](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.h#L83-L88)
- [WSBase.h:93-116](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L93-L116)
- [websocket_common.h:30-40](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_common.h#L30-L40)
- [UpgradeCommunicate.cpp:22-28](file://Hi3516/hi3516_ipc/upgrade/communication/upgrade_communicate.cpp#L22-L28)

### 二进制数据传输与分片方案
- 数据类型
  - 文本帧：用于JSON消息
  - 二进制帧：用于视频帧、图片等大数据量
- 分片传输
  - 首帧使用Opcode 0x2且FIN=0，后续帧使用Opcode 0x0且FIN=0，最后一帧FIN=1
  - 建议在应用层增加序列号、总长度、分片序号等元数据，便于重组与校验
- 实现参考
  - WSBase定义WebSocketWriteProtocol_E（文本/二进制）
  - libevent ws.c实现二进制帧解析与长度处理

章节来源
- [WSBase.h:63-68](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L63-L68)
- [ws.c:243-316](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c#L243-L316)

### 连接建立、维护、关闭流程图
- 建立
  - 客户端发起HTTP升级请求，Nginx转发，服务端返回101
- 维护
  - 心跳Ping/Pong维持连接
  - 业务消息通过Text/Binary帧传输
- 关闭
  - 正常关闭：Opcode 0x8，附带关闭码与原因
  - 异常关闭：策略违规、数据过大等错误码

```mermaid
stateDiagram-v2
[*] --> 等待握手
等待握手 --> 已连接 : "101 Switching Protocols"
已连接 --> 心跳循环 : "Ping/Pong"
心跳循环 --> 已连接 : "收到Pong"
已连接 --> 关闭中 : "发送Close帧/异常"
关闭中 --> [*] : "连接释放"
```

图表来源
- [WSBase.h:17-22](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L17-L22)
- [CommonServer.h:64-100](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.h#L64-L100)

### 错误处理与重连机制
- 错误分类
  - 帧级错误：长度超限、掩码错误、不支持扩展
  - 连接级错误：网络中断、服务端主动关闭
- 重连策略
  - 客户端封装提供reconnect接口，支持自动重连标志isreconnect
  - 建议指数退避重试，避免雪崩
- 队列与缓冲
  - ServerSession维护消息队列，断线时清空过期消息，重连后避免堆积

章节来源
- [websocket_client.h:34-70](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.h#L34-L70)
- [ServerSession.h:106-137](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h#L106-L137)

## 依赖关系分析
- CMake与库链接
  - websockets.cmake定义libwebsockets静态优先链接与包含路径
- 运行时依赖
  - Nginx作为反向代理，负责WebSocket升级转发
  - libevent ws.c提供底层帧解析能力
  - CommonServer/WSBase封装上层API

```mermaid
graph LR
CMake["websockets.cmake"] --> Lib["libwebsockets"]
NginxCfg["nginx.conf"] --> WS["WebSocket服务端"]
WS --> Base["WSBase/CommonServer"]
Base --> Parser["libevent ws.c"]
```

图表来源
- [websockets.cmake:1-26](file://Hi3516/ipc_platform/lib/websockets/websockets.cmake#L1-L26)
- [nginx.conf:267-273](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf#L267-L273)
- [CommonServer.h:23-56](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.h#L23-L56)
- [WSBase.h:138-216](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L138-L216)
- [ws.c:243-316](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c#L243-L316)

章节来源
- [websockets.cmake:1-26](file://Hi3516/ipc_platform/lib/websockets/websockets.cmake#L1-L26)
- [nginx.conf:267-273](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf#L267-L273)
- [CommonServer.h:23-56](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.h#L23-L56)
- [WSBase.h:138-216](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L138-L216)
- [ws.c:243-316](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c#L243-L316)

## 性能考虑
- 帧大小限制
  - 实现中对单帧与单消息长度进行上限保护，防止DoS攻击与内存溢出
- 缓冲区配置
  - WSBase提供Rx/Tx缓冲区大小配置，可按带宽与延迟调优
- 并发与队列
  - 服务端为每个客户端维护消息队列，避免阻塞主循环
- 二进制传输优化
  - 合理分片大小与批量化发送，减少系统调用开销

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 常见问题
  - 握手失败：检查Nginx转发配置与Upgrade头部透传
  - 心跳超时：确认服务端心跳线程运行与客户端Pong响应
  - 消息丢失：检查队列容量与断线清理策略
- 定位方法
  - 启用WSBase日志回调，输出解析与发送细节
  - 抓包验证帧结构与掩码是否正确

章节来源
- [WSBase.h:118-136](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L118-L136)
- [CommonServer.h:83-100](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.h#L83-L100)
- [ServerSession.h:120-137](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h#L120-L137)

## 结论
本项目在设备端与云端均具备完善的WebSocket能力：设备端基于libwebsockets封装提供稳定的服务端API，结合libevent帧解析实现符合RFC6455的帧处理；云端SDK服务端通过JSON文本帧推送告警，二进制帧承载媒体数据。配合Nginx反向代理与心跳机制，形成高可用的实时通信链路。开发时应重点关注握手头部、帧结构、心跳策略与分片传输的完整性与健壮性。

[本节为总结性内容，不直接分析具体文件]

## 附录
- 关键数据结构速查
  - WebSocketNeedParam_S：服务器IP/路径/端口/子协议名
  - WebSocketExParam_S：用户参数、缓冲区、心跳时间、日志级别、回调函数
  - DataCallbackParam_S：数据回调参数（载荷、长度、是否末包、句柄）
  - HeartbeatCallbackParam_S：心跳回调参数（输入/输出长度、用户参数）
  - WebCloseStatus_E：关闭状态码（正常/策略违规）
  - WebSocketWriteProtocol_E：发送类型（文本/二进制）

章节来源
- [WSBase.h:138-216](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L138-L216)
- [WSBase.h:27-91](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L27-L91)
- [WSBase.h:17-22](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L17-L22)
- [WSBase.h:63-68](file://Hi3516/share/cam_share/communication/network/websocket/WSBase.h#L63-L68)