# WebSocket接口

<cite>
**本文引用的文件**   
- [WebSocketServer.cpp](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp)
- [WebSocketServer.h](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.h)
- [websocket.cmake（Hi3516）](file://Hi3516/share/ipc_share/network/websocket/websocket.cmake)
- [CommonClient.cpp](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp)
- [CommonServer.cpp](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp)
- [action_code.h](file://Hi3516/share/ipc_share/common/action_code.h)
- [event_define.h](file://Hi3516/share/ipc_share/common/define/event_define.h)
- [WSBase.h（rv1126）](file://rv1126/share/cam_share/communication/network/websocket/WSBase.h)
- [libwebsockets.h（库定义）](file://Hi3516/share/cam_share/data/osa_base/websocket/libwebsockets.h)
- [ws.c（libevent evws 帧解析）](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与优化建议](#性能与优化建议)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：消息与事件规范](#附录消息与事件规范)

## 简介
本文件为 IPC_Camera 项目的 WebSocket 实时通信接口文档，覆盖连接建立、握手协议、认证机制、消息类型与格式、事件订阅、双向通信模式、连接管理 API、调试与测试方法，以及性能优化建议。该实现支持两种后端：基于 libevent 的 evws（目标后端）和基于 libwebsockets 的旧后端，业务层通过统一封装不感知差异。

## 项目结构
WebSocket 相关代码主要分布在以下位置：
- 服务器统一封装：Hi3516/share/ipc_share/network/websocket
- 通用客户端/服务端示例：Hi3516/share/cam_share/communication/network/websocket
- 命令码与事件定义：Hi3516/share/ipc_share/common
- 后端选择与编译配置：Hi3516/share/ipc_share/network/websocket/websocket.cmake
- 底层库与帧处理：libwebsockets 头文件与 libevent evws 帧解析

```mermaid
graph TB
subgraph "应用层"
WS_Server["WebSocketServer<br/>统一封装"]
Common_Client["CCommonClient<br/>通用客户端"]
Common_Server["CCommonServer<br/>通用服务端"]
end
subgraph "后端实现"
Evws["EvwsServer<br/>libevent evws"]
Lws["LibWSServer<br/>libwebsockets"]
end
subgraph "公共定义"
ActionCode["action_code.h<br/>命令码"]
EventDef["event_define.h<br/>事件定义"]
end
subgraph "底层库"
LibLWS["libwebsockets.h"]
LibEventWS["ws.c<br/>evws 帧解析"]
end
WS_Server --> Evws
WS_Server --> Lws
Common_Client --> LibLWS
Common_Server --> LibLWS
WS_Server --> ActionCode
WS_Server --> EventDef
LibEventWS --> Evws
```

图表来源
- [WebSocketServer.cpp:11-36](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L11-L36)
- [websocket.cmake:1-14](file://Hi3516/share/ipc_share/network/websocket/websocket.cmake#L1-L14)
- [CommonClient.cpp:228-244](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L228-L244)
- [CommonServer.cpp:101-121](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L101-L121)
- [action_code.h:114-123](file://Hi3516/share/ipc_share/common/action_code.h#L114-L123)
- [event_define.h:21-56](file://Hi3516/share/ipc_share/common/define/event_define.h#L21-L56)
- [libwebsockets.h:692-719](file://Hi3516/share/cam_share/data/osa_base/websocket/libwebsockets.h#L692-L719)
- [ws.c:246-427](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c#L246-L427)

章节来源
- [WebSocketServer.cpp:11-36](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L11-L36)
- [websocket.cmake:1-14](file://Hi3516/share/ipc_share/network/websocket/websocket.cmake#L1-L14)

## 核心组件
- WebSocketServer：统一服务器封装，负责心跳线程、消息分发、上传路径设置、QoS DSCP 设置等；根据编译选项选择 EvwsServer 或 LibWSServer 实现。
- CCommonClient：通用客户端实现，基于 libwebsockets，提供连接、发送、心跳、状态回调、数据回调等能力。
- CCommonServer：通用服务端实现，基于 libwebsockets，提供监听、连接管理、广播、分片接收、状态回调、数据回调等能力。
- action_code.h：定义所有通讯命令码（如心跳、状态、用户、图像、视频、AI 等）。
- event_define.h：定义事件类别、类型、智能事件枚举及配置结构体。
- websocket.cmake：选择 evws 或 libwebsockets 后端，并注入编译宏。

章节来源
- [WebSocketServer.h:27-69](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.h#L27-L69)
- [WebSocketServer.cpp:24-38](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L24-L38)
- [CommonClient.cpp:70-82](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L70-L82)
- [CommonServer.cpp:16-23](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L16-L23)
- [action_code.h:114-123](file://Hi3516/share/ipc_share/common/action_code.h#L114-L123)
- [event_define.h:21-56](file://Hi3516/share/ipc_share/common/define/event_define.h#L21-L56)
- [websocket.cmake:1-14](file://Hi3516/share/ipc_share/network/websocket/websocket.cmake#L1-L14)

## 架构总览
WebSocket 采用“统一封装 + 多后端”的架构：
- 上层通过 Net::WebSocketServer 调用 send/receive/set_heartbeat/disconnect 等方法，无需关心后端差异。
- 后端在编译期由 IPC_WS_BACKEND 决定：evws（libevent）或 libwebsockets。
- 通用客户端与服务端示例使用 libwebsockets 作为参考实现，展示连接、心跳、收发、状态回调等流程。

```mermaid
sequenceDiagram
participant Client as "客户端(CCommonClient)"
participant Server as "服务器(WebSocketServer)"
participant Backend as "后端(Evws/LibWSServer)"
participant App as "业务回调(动作码路由)"
Client->>Server : 建立WebSocket连接
Server->>Backend : 初始化后端上下文
Backend-->>Server : 连接建立回调
Server->>App : 分发消息(按nActionCode)
App-->>Server : 业务处理结果
Server->>Backend : 发送响应/推送
Backend-->>Client : 文本/二进制消息
```

图表来源
- [WebSocketServer.cpp:24-38](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L24-L38)
- [WebSocketServer.cpp:90-108](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L90-L108)
- [CommonClient.cpp:228-244](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L228-L244)
- [CommonServer.cpp:101-121](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L101-L121)

## 详细组件分析

### 连接建立与握手协议
- 协议名称：客户端与服务端需协商一致的协议名（strProtocolName），由配置传入。
- 握手阶段：
  - 客户端创建 lws_context，注册协议列表，发起连接。
  - 服务端创建 lws_context，注册协议，接受连接。
  - 连接成功后触发 ESTABLISHED/CALLBACK_CLIENT_ESTABLISHED 回调。
- 协议参数：
  - rx_buffer_size：原子帧大小上限，超过则分片回调。
  - tx_packet_size：发送包大小。
  - per_session_data_size：每会话私有数据大小。

```mermaid
flowchart TD
Start(["开始"]) --> InitCtx["初始化上下文(lws_context)"]
InitCtx --> RegProto["注册协议(名称/回调/缓冲)"]
RegProto --> Connect["发起连接/接受连接"]
Connect --> Established{"连接建立?"}
Established --> |是| Callback["触发ESTABLISHED回调"]
Established --> |否| Retry["重试/错误处理"]
Callback --> Ready["进入收发循环"]
Retry --> Connect
```

图表来源
- [CommonClient.cpp:228-244](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L228-L244)
- [CommonServer.cpp:101-121](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L101-L121)
- [libwebsockets.h:692-719](file://Hi3516/share/cam_share/data/osa_base/websocket/libwebsockets.h#L692-L719)

章节来源
- [CommonClient.cpp:228-244](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L228-L244)
- [CommonServer.cpp:101-121](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L101-L121)
- [libwebsockets.h:692-719](file://Hi3516/share/cam_share/data/osa_base/websocket/libwebsockets.h#L692-L719)

### 认证机制
- 当前通用客户端/服务端未内置鉴权逻辑，建议在业务层回调中完成认证：
  - 首次连接后，客户端发送认证请求（例如 AC_LOGIN 命令码），携带用户名、密码或令牌。
  - 服务端校验通过后，返回成功状态；否则断开连接或拒绝后续操作。
- 可结合 HTTP 升级阶段的自定义 Header 进行初步白名单校验（可选）。

章节来源
- [action_code.h:127-138](file://Hi3516/share/ipc_share/common/action_code.h#L127-L138)
- [CommonServer.cpp:440-505](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L440-L505)

### 消息类型与格式
- 传输类型：
  - 文本消息：JSON 字符串，用于控制指令、配置查询、状态上报等。
  - 二进制消息：用于流媒体数据、图片、模型等大体积数据。
- JSON 结构（建议字段）：
  - nActionCode：动作码（整数），对应 action_code.h 中的命令码。
  - payload：对象或数组，承载具体业务数据。
  - seqId：请求序列号，便于请求-响应匹配。
  - timestamp：时间戳（毫秒）。
  - token：鉴权令牌（可选）。
- 二进制消息：
  - 首字节或前若干字节可包含元数据（长度、类型、通道号等），随后为实际负载。
  - 大消息应分片传输，服务端需聚合完整帧后再处理。

章节来源
- [action_code.h:114-123](file://Hi3516/share/ipc_share/common/action_code.h#L114-L123)
- [CommonServer.cpp:440-505](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L440-L505)

### 事件订阅机制
- 事件类别：普通事件、周界事件、智能事件、异常事件等。
- 事件类型：包括移动侦测、越界侦测、人脸抓拍、烟火识别、拥堵识别等。
- 订阅方式：
  - 客户端发送订阅请求（例如 AC_SET_REAL_ALARM_PUSH_INFO），指定事件类型与通道。
  - 服务端推送事件通知（AC_RETURN_IMAGE_ANALYSIS_RESULT、AC_PUSH_FACE_CAPTURE_INFO 等）。

```mermaid
sequenceDiagram
participant Client as "客户端"
participant Server as "服务器"
participant AI as "AI模块"
Client->>Server : 订阅事件(AC_SET_REAL_ALARM_PUSH_INFO)
Server->>AI : 启用相应检测任务
AI-->>Server : 检测结果(人脸/烟火/拥堵等)
Server-->>Client : 推送事件(AC_RETURN_IMAGE_ANALYSIS_RESULT/AC_PUSH_FACE_CAPTURE_INFO)
```

图表来源
- [event_define.h:58-116](file://Hi3516/share/ipc_share/common/define/event_define.h#L58-L116)
- [action_code.h:400-423](file://Hi3516/share/ipc_share/common/action_code.h#L400-L423)

章节来源
- [event_define.h:58-116](file://Hi3516/share/ipc_share/common/define/event_define.h#L58-L116)
- [action_code.h:400-423](file://Hi3516/share/ipc_share/common/action_code.h#L400-L423)

### 双向通信模式
- 客户端请求：
  - 文本消息：设备控制、流媒体控制、AI功能调用。
  - 二进制消息：流媒体数据、抓图、模型下发。
- 服务端响应：
  - 文本消息：配置结果、状态信息、事件通知。
  - 二进制消息：音视频帧、图片、日志等。

章节来源
- [CommonClient.cpp:145-172](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L145-L172)
- [CommonServer.cpp:33-87](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L33-L87)

### 连接管理API
- 连接状态监控：
  - 状态回调：WS_CONNECT、WS_DISCONNECT、WS_CONNECTING、WS_CLOSEING。
- 重连机制：
  - 客户端在连接失败或关闭时自动重试（带退避策略）。
- 断线处理：
  - 服务端清理在线用户句柄，触发断开回调。
- 心跳机制：
  - 服务端周期性发送心跳消息（nHearbeatCode）。
  - 客户端/服务端均可配置心跳间隔与回调。

```mermaid
stateDiagram-v2
[*] --> 空闲
空闲 --> 连接中 : "发起连接"
连接中 --> 已连接 : "连接成功"
连接中 --> 空闲 : "连接失败(重试)"
已连接 --> 关闭中 : "主动关闭/对端关闭"
关闭中 --> 空闲 : "清理资源"
```

图表来源
- [WSBase.h:54-68](file://rv1126/share/cam_share/communication/network/websocket/WSBase.h#L54-L68)
- [CommonClient.cpp:435-473](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L435-L473)
- [CommonServer.cpp:330-386](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L330-L386)
- [WebSocketServer.cpp:111-138](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L111-L138)

章节来源
- [WSBase.h:54-68](file://rv1126/share/cam_share/communication/network/websocket/WSBase.h#L54-L68)
- [CommonClient.cpp:435-473](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L435-L473)
- [CommonServer.cpp:330-386](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L330-L386)
- [WebSocketServer.cpp:111-138](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L111-L138)

### 完整消息示例（场景）
- 设备控制：
  - 请求：文本消息，nActionCode=AC_DEVICE_CONTROL，payload={channel, action, param}。
  - 响应：文本消息，nActionCode=AC_STATUS，payload={retCode, message}。
- 流媒体控制：
  - 请求：文本消息，nActionCode=AC_GET_PREVIEW_INFO/AC_SET_PREVIEW_INFO，payload={streamType, resolution, fps}。
  - 响应：文本消息，nActionCode=AC_STATUS，payload={retCode, streamUrl}。
- AI功能调用：
  - 请求：文本消息，nActionCode=AC_SET_REAL_ALARM_PUSH_INFO，payload={eventType, channel, enable}。
  - 推送：文本消息，nActionCode=AC_RETURN_IMAGE_ANALYSIS_RESULT/AC_PUSH_FACE_CAPTURE_INFO，payload={result, imageBase64/url}。

章节来源
- [action_code.h:634-651](file://Hi3516/share/ipc_share/common/action_code.h#L634-L651)
- [action_code.h:400-423](file://Hi3516/share/ipc_share/common/action_code.h#L400-L423)

## 依赖关系分析
- WebSocketServer 依赖后端实现（EvwsServer 或 LibWSServer），通过编译宏切换。
- 通用客户端/服务端依赖 libwebsockets 库。
- 命令码与事件定义被业务层广泛引用。
- evws 后端依赖 libevent 的 ws.c 帧解析逻辑。

```mermaid
graph LR
WS_Server["WebSocketServer"] --> Evws["EvwsServer"]
WS_Server --> Lws["LibWSServer"]
Common_Client["CCommonClient"] --> LibLWS["libwebsockets"]
Common_Server["CCommonServer"] --> LibLWS
WS_Server --> ActionCode["action_code.h"]
WS_Server --> EventDef["event_define.h"]
Evws --> LibEventWS["ws.c(evws)"]
```

图表来源
- [WebSocketServer.cpp:11-36](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L11-L36)
- [CommonClient.cpp:228-244](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L228-L244)
- [CommonServer.cpp:101-121](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L101-L121)
- [action_code.h:114-123](file://Hi3516/share/ipc_share/common/action_code.h#L114-L123)
- [event_define.h:21-56](file://Hi3516/share/ipc_share/common/define/event_define.h#L21-L56)
- [ws.c:246-427](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/ws.c#L246-L427)

章节来源
- [WebSocketServer.cpp:11-36](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L11-L36)
- [websocket.cmake:1-14](file://Hi3516/share/ipc_share/network/websocket/websocket.cmake#L1-L14)

## 性能与优化建议
- 消息压缩：
  - 对文本消息使用 gzip/deflate 压缩，减少带宽占用。
  - 二进制流建议使用专用编码（如 H.264/H.265）而非 Base64。
- 批量处理：
  - 合并小消息，降低频繁系统调用开销。
  - 服务端使用环形缓冲区（lws_ring）或队列批量写入。
- 连接池管理：
  - 复用连接，避免频繁建连/拆连。
  - 限制单进程最大连接数，防止资源耗尽。
- QoS 与 DSCP：
  - 通过 set_qos_dscp 设置管理通道优先级，保障关键控制消息低延迟。
- 帧大小限制：
  - 合理设置 rx_buffer_size，避免过大内存分配；对超大消息分片传输。

章节来源
- [WebSocketServer.cpp:162-168](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L162-L168)
- [CommonClient.cpp:103-131](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L103-L131)
- [libwebsockets.h:692-719](file://Hi3516/share/cam_share/data/osa_base/websocket/libwebsockets.h#L692-L719)

## 故障排查指南
- 常见问题：
  - 连接失败：检查端口、协议名、SSL 配置。
  - 消息丢失：确认分片聚合逻辑，检查缓冲区大小。
  - 心跳超时：调整心跳间隔，确保客户端/服务端一致。
- 调试工具：
  - 使用浏览器开发者工具或 WebSocket 客户端（如 wscat）抓包分析。
  - 开启 libwebsockets 日志（lws_set_log_level），定位问题。
- 断线重连：
  - 客户端实现指数退避重试，避免雪崩。
  - 服务端清理无效连接，释放资源。

章节来源
- [CommonClient.cpp:435-473](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L435-L473)
- [CommonServer.cpp:330-386](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L330-L386)

## 结论
本项目 WebSocket 实现采用统一封装与多后端设计，具备良好的可扩展性与可维护性。通过明确的命令码与事件定义，实现了设备控制、流媒体管理与 AI 功能调用的完整闭环。建议在生产环境中启用消息压缩、批量处理与连接池管理，以提升性能与稳定性。

## 附录：消息与事件规范
- 命令码范围：
  - 基础：心跳(996)、状态(997)。
  - 用户：登录(1000)、增删改查(1001-1006)等。
  - 图像/视频/AI：大量配置与控制命令（2000-423）。
  - 系统运维：重启、重置、升级等（5000+）。
- 事件类型：
  - 普通事件：移动侦测、遮挡、异常报警等。
  - 周界事件：越界、入侵、进入/离开区域。
  - 智能事件：人脸抓拍、烟火识别、拥堵识别等。
  - 异常事件：硬盘满、网络断开、IP冲突等。

章节来源
- [action_code.h:114-123](file://Hi3516/share/ipc_share/common/action_code.h#L114-L123)
- [action_code.h:127-138](file://Hi3516/share/ipc_share/common/action_code.h#L127-L138)
- [action_code.h:164-185](file://Hi3516/share/ipc_share/common/action_code.h#L164-L185)
- [action_code.h:229-261](file://Hi3516/share/ipc_share/common/action_code.h#L229-L261)
- [action_code.h:269-319](file://Hi3516/share/ipc_share/common/action_code.h#L269-L319)
- [action_code.h:333-423](file://Hi3516/share/ipc_share/common/action_code.h#L333-L423)
- [action_code.h:634-651](file://Hi3516/share/ipc_share/common/action_code.h#L634-L651)
- [action_code.h:716-756](file://Hi3516/share/ipc_share/common/action_code.h#L716-L756)
- [action_code.h:762-800](file://Hi3516/share/ipc_share/common/action_code.h#L762-L800)
- [event_define.h:58-116](file://Hi3516/share/ipc_share/common/define/event_define.h#L58-L116)
- [event_define.h:196-216](file://Hi3516/share/ipc_share/common/define/event_define.h#L196-L216)