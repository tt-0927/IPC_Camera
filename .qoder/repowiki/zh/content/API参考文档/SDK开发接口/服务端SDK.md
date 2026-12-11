# 服务端SDK

<cite>
**本文引用的文件**   
- [NetTVSDKServerInterface.h](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h)
- [NetTVSDKServerInterface.cpp](file://SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerInterface.cpp)
- [NetTVSDKCommon.h](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h)
- [NetTVSDKTransport.h](file://SDK/af_sdk/sdk_share/include/NetTVSDKTransport.h)
- [SessionManager.h（服务端）](file://SDK/af_sdk/sdk_server/src/service/session/SessionManager.h)
- [ServerSession.h](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h)
- [tvsdk_server.cpp（Hi3516）](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp)
- [tvsdk_server.cpp（rv1126）](file://rv1126/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp)
- [server.h（RTSP服务接口）](file://Hi3516/ipc_platform/lib/rtsp_smol/include/ipc_rtsp/server.h)
- [test_api_contract.cpp（RTSP测试）](file://Hi3516/share/cam_share/media/ipc_rtspserver/tests/test_api_contract.cpp)
- [sdk_net_base.c（通用网络服务器初始化）](file://Hi3516/share/cam_share/communication/network/sdk_net_base/sdk_net_base.c)
- [sdk_network.c（TCP服务器线程创建）](file://Hi3516/share/ipc_share/network/tcp/bl/sdk_network.c)
- [socket_server.h（IPC Socket服务器）](file://rv1126/rk_pipeline/include/rk_aiq/ipc_server/socket_server.h)
- [网络设备SDK服务端开发手册.md](file://SDK/af_sdk/sdk_server/doc/网络设备SDK服务端开发手册.md)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与资源优化](#性能与资源优化)
8. [部署指南](#部署指南)
9. [故障排查](#故障排查)
10. [结论](#结论)

## 简介
本文件为 IPC_Camera 项目的服务端SDK文档，面向需要在设备侧或网关侧集成“设备接入、会话管理、流媒体转发、协议转换、设备控制转发”等能力的开发者。文档基于仓库中的服务端SDK头文件、实现入口、会话管理、传输抽象以及RTSP服务接口进行系统化说明，帮助读者快速完成服务端SDK的初始化、配置、使用与排障。

## 项目结构
服务端SDK相关代码主要分布在以下位置：
- SDK对外C接口定义与实现：SDK/af_sdk/sdk_server/include 与 SDK/af_sdk/sdk_server/src/interface
- 公共类型与传输抽象：SDK/af_sdk/sdk_share/include
- 服务端会话管理：SDK/af_sdk/sdk_server/src/service/session
- 平台协议适配层：Hi3516/share/ipc_share/protocols/tvsdk 与 rv1126/share/ipc_share/protocols/tvsdk
- RTSP流媒体服务接口：Hi3516/ipc_platform/lib/rtsp_smol/include/ipc_rtsp/server.h
- 通用网络服务器初始化与线程模型：Hi3516/share/cam_share/communication/network/sdk_net_base/sdk_net_base.c 与 Hi3516/share/ipc_share/network/tcp/bl/sdk_network.c
- 其他辅助Socket服务器示例：rv1126/rk_pipeline/include/rk_aiq/ipc_server/socket_server.h

```mermaid
graph TB
A["应用进程<br/>调用C接口"] --> B["NET_serverInit / NET_serverCleanup<br/>接口封装层"]
B --> C["CNetTVSDKServerImpl<br/>内部实现PIMPL"]
C --> D["会话管理 SessionManager<br/>登录/心跳/清理"]
C --> E["传输抽象 Transport<br/>HTTP/WebSocket/MQTT/CUSTOM"]
C --> F["协议回调注册表<br/>配置/控制/能力/报警"]
C --> G["RTSP服务 Server<br/>流地址/推流/指标"]
H["平台适配 tvsdk_server.cpp<br/>Hi3516/rv1126"] --> B
I["通用网络服务器 sdk_net_base.c<br/>线程/列表/锁"] --> G
```

图表来源
- [NetTVSDKServerInterface.cpp:23-49](file://SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerInterface.cpp#L23-L49)
- [SessionManager.h（服务端）:31-84](file://SDK/af_sdk/sdk_server/src/service/session/SessionManager.h#L31-L84)
- [NetTVSDKTransport.h:28-90](file://SDK/af_sdk/sdk_share/include/NetTVSDKTransport.h#L28-L90)
- [server.h（RTSP服务接口）:48-73](file://Hi3516/ipc_platform/lib/rtsp_smol/include/ipc_rtsp/server.h#L48-L73)
- [tvsdk_server.cpp（Hi3516）:378-381](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)
- [sdk_net_base.c:2130-2159](file://Hi3516/share/cam_share/communication/network/sdk_net_base/sdk_net_base.c#L2130-L2159)

章节来源
- [NetTVSDKServerInterface.h:22-57](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L22-L57)
- [NetTVSDKServerInterface.cpp:23-49](file://SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerInterface.cpp#L23-L49)
- [SessionManager.h（服务端）:31-84](file://SDK/af_sdk/sdk_server/src/service/session/SessionManager.h#L31-L84)
- [NetTVSDKTransport.h:28-90](file://SDK/af_sdk/sdk_share/include/NetTVSDKTransport.h#L28-L90)
- [server.h（RTSP服务接口）:48-73](file://Hi3516/ipc_platform/lib/rtsp_smol/include/ipc_rtsp/server.h#L48-L73)
- [tvsdk_server.cpp（Hi3516）:378-381](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)
- [sdk_net_base.c:2130-2159](file://Hi3516/share/cam_share/communication/network/sdk_net_base/sdk_net_base.c#L2130-L2159)

## 核心组件
- 服务端C接口层
  - 提供 NET_serverInit、NET_serverCleanup、NET_serverSetLogToFile、NET_serverGetSdkVersion、NET_serverGetClientCount、NET_serverSetUserPassword 等基础API。
  - 提供告警推送、通道状态推送、人脸/行人/机动车/非机动车抓拍信息推送等能力。
  - 提供大量按命令码注册的配置回调接口，用于设备基本信息、存储、音视频编码能力、OSD、系统能力、网络、回放、录像、抓图、报警、云台、透明通道、串口、智能事件等。
- 会话管理与连接监控
  - SessionManager 维护会话集合，支持登录、登出、心跳保活、超时清理、并发限制、诊断信息输出。
  - ServerSession 表示单个客户端会话，管理鉴权状态、连接状态、推送开关、AlarmListen长连接序号、活跃度、心跳发送、消息队列与条件变量唤醒。
- 传输抽象
  - TransportType_EN 枚举定义 HTTP、WebSocket、MQTT、CUSTOM 四种传输类型。
  - RpcRequest_S/RpcResponse_S 定义协议无关的请求/响应对象。
  - RouteDescriptor_S 定义路由描述，供HTTP/WebSocket/MQTT适配器统一分发。
  - CClientTransport/CServerTransport/CEventChannel 定义客户端与服务端传输通道及事件通道抽象。
- RTSP流媒体服务
  - ipc_rtsp::Server 提供流媒体服务的创建、启动、URL生成、推视频/音频、凭据热更新、广告IP更新、流配置热更新、IDR请求回调、优雅关停等能力。
- 平台适配层
  - tvsdk_server.cpp 在Hi3516与rv1126平台上调用 NET_serverInit 与 NET_serverCleanup，作为产品侧对SDK的集成入口。
- 通用网络服务器
  - sdk_net_base.c 展示服务器初始化流程：参数校验、内存分配、互斥量初始化、客户端列表创建、线程创建。
  - sdk_network.c 展示线程创建与错误处理。
  - socket_server.h 展示Socket服务器类与收发回调机制。

章节来源
- [NetTVSDKServerInterface.h:22-57](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L22-L57)
- [NetTVSDKServerInterface.h:73-131](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L73-L131)
- [NetTVSDKServerInterface.h:133-194](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L133-L194)
- [NetTVSDKServerInterface.h:210-270](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L210-L270)
- [NetTVSDKServerInterface.h:273-380](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L273-L380)
- [NetTVSDKServerInterface.h:389-414](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L389-L414)
- [NetTVSDKServerInterface.h:419-465](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L419-L465)
- [NetTVSDKServerInterface.h:470-617](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L470-L617)
- [NetTVSDKServerInterface.h:620-751](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L620-L751)
- [NetTVSDKServerInterface.h:755-800](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L755-L800)
- [SessionManager.h（服务端）:31-84](file://SDK/af_sdk/sdk_server/src/service/session/SessionManager.h#L31-L84)
- [ServerSession.h:34-164](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h#L34-L164)
- [NetTVSDKTransport.h:28-90](file://SDK/af_sdk/sdk_share/include/NetTVSDKTransport.h#L28-L90)
- [server.h（RTSP服务接口）:48-73](file://Hi3516/ipc_platform/lib/rtsp_smol/include/ipc_rtsp/server.h#L48-L73)
- [tvsdk_server.cpp（Hi3516）:378-381](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)
- [sdk_net_base.c:2130-2159](file://Hi3516/share/cam_share/communication/network/sdk_net_base/sdk_net_base.c#L2130-L2159)
- [sdk_network.c:2068-2081](file://Hi3516/share/ipc_share/network/tcp/bl/sdk_network.c#L2068-L2081)
- [socket_server.h:66-84](file://rv1126/rk_pipeline/include/rk_aiq/ipc_server/socket_server.h#L66-L84)

## 架构总览
服务端SDK采用“C接口层 + PIMPL内部实现 + 会话管理 + 传输抽象 + 协议回调 + RTSP服务”的分层架构。应用通过C接口初始化并注册回调；内部实现负责会话生命周期、协议适配与流媒体转发；平台适配层将SDK集成到具体SoC平台。

```mermaid
sequenceDiagram
participant App as "应用进程"
participant TVSDK as "tvsdk_server.cpp"
participant SDK as "NET_serverInit/DoInit"
participant Impl as "CNetTVSDKServerImpl"
participant SessMgr as "SessionManager"
participant RTSP as "ipc_rtsp : : Server"
App->>TVSDK : 启动平台适配层
TVSDK->>SDK : NET_serverInit(port, user, pass, deviceName)
SDK->>Impl : DoInit(...)
Impl->>SessMgr : 初始化会话管理/监听端口
Impl->>RTSP : Create/Start(流配置)
Note over SessMgr,RTSP : 会话与会话级推送/心跳/清理
```

图表来源
- [tvsdk_server.cpp（Hi3516）:378-381](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)
- [NetTVSDKServerInterface.cpp:23-29](file://SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerInterface.cpp#L23-L29)
- [SessionManager.h（服务端）:31-84](file://SDK/af_sdk/sdk_server/src/service/session/SessionManager.h#L31-L84)
- [server.h（RTSP服务接口）:48-73](file://Hi3516/ipc_platform/lib/rtsp_smol/include/ipc_rtsp/server.h#L48-L73)

## 详细组件分析

### 服务端初始化与端口配置
- 初始化流程
  - 应用调用 NET_serverInit，传入端口、用户名、密码、设备名称。
  - 接口层创建全局单例 CNetTVSDKServerImpl，并调用 DoInit 完成内部初始化。
  - 平台适配层（tvsdk_server.cpp）在Hi3516与rv1126上调用该接口，作为产品集成点。
- 日志与版本
  - NET_serverSetLogToFile 设置日志等级、路径、文件大小与数量。
  - NET_serverGetSdkVersion 返回SDK版本号。
- 清理与退出
  - NET_serverCleanup 释放内部资源并重置全局单例。

```mermaid
flowchart TD
Start(["应用调用 NET_serverInit"]) --> CheckImpl["检查全局Impl是否已创建"]
CheckImpl --> |否| CreateImpl["创建 CNetTVSDKServerImpl"]
CheckImpl --> |是| CallDoInit["调用 DoInit(uPort, user, pass, deviceName)"]
CreateImpl --> CallDoInit
CallDoInit --> InitDone["初始化完成"]
InitDone --> LogCfg["可选：NET_serverSetLogToFile"]
LogCfg --> Version["可选：NET_serverGetSdkVersion"]
Version --> Cleanup["可选：NET_serverCleanup"]
```

图表来源
- [NetTVSDKServerInterface.cpp:23-49](file://SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerInterface.cpp#L23-L49)
- [tvsdk_server.cpp（Hi3516）:378-381](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)
- [tvsdk_server.cpp（rv1126）:378-381](file://rv1126/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)

章节来源
- [NetTVSDKServerInterface.h:22-57](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L22-L57)
- [NetTVSDKServerInterface.cpp:23-49](file://SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerInterface.cpp#L23-L49)
- [tvsdk_server.cpp（Hi3516）:378-381](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)
- [tvsdk_server.cpp（rv1126）:378-381](file://rv1126/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)

### 设备接入管理接口
- 设备注册与发现
  - 通过 NET_serverRegisterGetDiscoveryDeviceInfoCb 注册设备发现回调，由SDK在发现设备时调用宿主回调填充设备信息。
  - NET_serverStartDiscovery 与 NET_serverStopDiscovery 控制发现流程。
- 会话管理与连接状态监控
  - SessionManager 提供 EnablePush、CleanTimeoutSessions、MarkDisconnected、PushToAll、GetSessionCount、GetSession、GetSessionDiagnosticInfo 等方法。
  - ServerSession 提供 IsLogined、IsConnected、IsPushEnabled、BeginAlarmListen、UpdateLastActive、ShouldSendHeartbeat、EnqueueMessage 等能力。
- 在线客户端数量
  - NET_serverGetClientCount 返回当前活跃会话数。

```mermaid
classDiagram
class CSessionManager {
+EnablePush(SessionId) bool
+CleanTimeoutSessions() void
+MarkDisconnected(SessionId) void
+PushToAll(json, attachments) size_t
+GetSessionCount() size_t
+GetSession(SessionId) shared_ptr<CServerSession>
+GetSessionDiagnosticInfo() string
+HttpCommandLogin(req,res) void
+HttpCommandLout(req,res) void
+HttpCommandKeepAlive(req,res) void
+HttpCommandAlarmListen(req,res) void
}
class CServerSession {
+GetSessionId() string
+GetClientIP() string
+IsLogined() bool
+IsConnected() bool
+IsPushEnabled() bool
+BeginAlarmListen() uint64_t
+UpdateLastActive() void
+ShouldSendHeartbeat(intervalSec) bool
+EnqueueMessage(data) bool
+DequeueMessage(outMsg) bool
+HasMessages() bool
+ClearMessageQueue() void
+WaitForData(timeoutMs, listenSeq) void
}
CSessionManager --> CServerSession : "管理多个会话"
```

图表来源
- [SessionManager.h（服务端）:31-84](file://SDK/af_sdk/sdk_server/src/service/session/SessionManager.h#L31-L84)
- [ServerSession.h:34-164](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h#L34-L164)

章节来源
- [NetTVSDKServerInterface.cpp:165-190](file://SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerInterface.cpp#L165-L190)
- [SessionManager.h（服务端）:31-84](file://SDK/af_sdk/sdk_server/src/service/session/SessionManager.h#L31-L84)
- [ServerSession.h:34-164](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h#L34-L164)

### 流媒体转发功能
- RTSP流转发
  - 通过 ipc_rtsp::Server 创建并启动RTSP服务，配置Main/Sub两路码流，生成标准RTSP URL。
  - 支持 PushVideo/PushAudio 推流，无订阅者时零拷贝丢弃，并提供 MetricsSnapshot 指标快照。
  - 支持 UpdateCredential、UpdateAdvertisedIp、UpdateStreamConfig 热更新，SetIdrRequestCallback 回调触发关键帧请求。
- HTTP API服务
  - 通过 NetTVSDKTransport 的 RouteDescriptor_S 与 RpcHandler_FN 注册HTTP路由，业务逻辑以函数形式处理请求。
- WebSocket通信支持
  - TransportType_EN 包含 WEBSOCKET，结合 RpcRequest_S/RpcResponse_S 可构建WebSocket消息体映射。
  - CEventChannel 提供 Subscribe/Unsubscribe/Publish 事件通道，适用于告警、状态变化、语音等推送场景。

```mermaid
sequenceDiagram
participant Client as "RTSP客户端"
participant RTSP as "ipc_rtsp : : Server"
participant Media as "媒体源"
participant Trans as "Transport适配器(HTTP/WebSocket)"
participant Handler as "业务处理器(RpcHandler_FN)"
Client->>RTSP : GET rtsp : //host/Streaming/Channels/101
RTSP->>Media : 拉取视频帧
Media-->>RTSP : 视频帧数据
RTSP-->>Client : 流媒体数据
Trans->>Handler : 路由分发 RpcRequest_S
Handler-->>Trans : RpcResponse_S
```

图表来源
- [server.h（RTSP服务接口）:48-73](file://Hi3516/ipc_platform/lib/rtsp_smol/include/ipc_rtsp/server.h#L48-L73)
- [test_api_contract.cpp（RTSP测试）:120-176](file://Hi3516/share/cam_share/media/ipc_rtspserver/tests/test_api_contract.cpp#L120-L176)
- [NetTVSDKTransport.h:28-90](file://SDK/af_sdk/sdk_share/include/NetTVSDKTransport.h#L28-L90)

章节来源
- [server.h（RTSP服务接口）:48-73](file://Hi3516/ipc_platform/lib/rtsp_smol/include/ipc_rtsp/server.h#L48-L73)
- [test_api_contract.cpp（RTSP测试）:120-176](file://Hi3516/share/cam_share/media/ipc_rtspserver/tests/test_api_contract.cpp#L120-L176)
- [NetTVSDKTransport.h:28-90](file://SDK/af_sdk/sdk_share/include/NetTVSDKTransport.h#L28-L90)

### 协议转换能力
- GB28181协议解析
  - 仓库未直接暴露GB28181解析实现；如需集成，可在平台适配层（tvsdk_server.cpp）扩展协议解析模块，并通过回调机制对接设备配置与控制接口。
- ONVIF协议支持
  - 仓库包含ONVIF第三方库（lib/onvif），可用于设备发现、能力查询、PTZ控制等；建议在平台适配层封装ONVIF客户端，并将结果映射到SDK的配置回调。
- 自定义协议适配
  - 使用 TransportType_EN::CUSTOM 与 RouteDescriptor_S 注册自定义协议路由，将自定义报文转换为 RpcRequest_S 后交由业务处理器。

章节来源
- [tvsdk_server.cpp（Hi3516）:378-381](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)
- [NetTVSDKTransport.h:28-90](file://SDK/af_sdk/sdk_share/include/NetTVSDKTransport.h#L28-L90)

### 设备控制转发接口
- 命令透传
  - 通过 NET_serverRegisterDeviceControlCb 注册设备控制回调，SDK将控制参数传递给宿主实现。
  - 透明通道相关接口（OpenTransparentChannel/CloseTransparentChannel/SendTransparentData）支持二进制数据透传。
- 状态同步
  - NET_serverPushChannelStatusInfo 推送通道上下线状态。
  - SessionManager 的 MarkDisconnected 与 CleanTimeoutSessions 负责连接状态同步与清理。
- 事件上报机制
  - NET_serverPushAlarmInfo 推送通用告警信息。
  - 人脸/行人/机动车/非机动车抓拍信息通过专用推送接口上报。
  - 大量按命令码注册的配置回调用于设备状态与智能事件上报。

```mermaid
flowchart TD
CtrlReq["设备控制请求"] --> Dispatch["命令分发"]
Dispatch --> DeviceCtrlCb["NET_serverRegisterDeviceControlCb"]
Dispatch --> TransparentCh["透明通道接口"]
DeviceCtrlCb --> HostApp["宿主应用执行控制"]
TransparentCh --> HostApp
StatusEvt["通道状态变化"] --> PushStatus["NET_serverPushChannelStatusInfo"]
AlarmEvt["告警/抓拍事件"] --> PushAlarm["NET_serverPushAlarmInfo/专用推送"]
```

图表来源
- [NetTVSDKServerInterface.h:183-194](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L183-L194)
- [NetTVSDKServerInterface.h:662-672](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L662-L672)
- [NetTVSDKServerInterface.h:73-91](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L73-L91)
- [NetTVSDKServerInterface.h:93-131](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L93-L131)

章节来源
- [NetTVSDKServerInterface.h:183-194](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L183-L194)
- [NetTVSDKServerInterface.h:662-672](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L662-L672)
- [NetTVSDKServerInterface.h:73-91](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L73-L91)
- [NetTVSDKServerInterface.h:93-131](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L93-L131)

## 依赖关系分析
- 组件耦合
  - 接口层（NetTVSDKServerInterface.*）依赖内部实现（CNetTVSDKServerImpl），并通过全局单例管理生命周期。
  - 会话管理（SessionManager/ServerSession）与传输抽象（Transport）解耦，便于扩展HTTP/WebSocket/MQTT/CUSTOM。
  - RTSP服务独立于会话管理，通过媒体源推流接口接入。
- 外部依赖
  - 平台适配层（tvsdk_server.cpp）依赖SDK初始化接口。
  - 通用网络服务器（sdk_net_base.c/sdk_network.c）提供线程与列表管理能力。
  - RTSP测试（test_api_contract.cpp）验证服务契约与指标。

```mermaid
graph LR
IF["接口层<br/>NetTVSDKServerInterface.*"] --> IMPL["内部实现<br/>CNetTVSDKServerImpl"]
IMPL --> SESS["会话管理<br/>SessionManager/ServerSession"]
IMPL --> TRANS["传输抽象<br/>Transport"]
IMPL --> RTSP["RTSP服务<br/>ipc_rtsp::Server"]
PLAT["平台适配<br/>tvsdk_server.cpp"] --> IF
NET["通用网络<br/>sdk_net_base.c/sdk_network.c"] --> RTSP
TEST["RTSP测试<br/>test_api_contract.cpp"] --> RTSP
```

图表来源
- [NetTVSDKServerInterface.cpp:23-49](file://SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerInterface.cpp#L23-L49)
- [SessionManager.h（服务端）:31-84](file://SDK/af_sdk/sdk_server/src/service/session/SessionManager.h#L31-L84)
- [NetTVSDKTransport.h:28-90](file://SDK/af_sdk/sdk_share/include/NetTVSDKTransport.h#L28-L90)
- [server.h（RTSP服务接口）:48-73](file://Hi3516/ipc_platform/lib/rtsp_smol/include/ipc_rtsp/server.h#L48-L73)
- [tvsdk_server.cpp（Hi3516）:378-381](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)
- [sdk_net_base.c:2130-2159](file://Hi3516/share/cam_share/communication/network/sdk_net_base/sdk_net_base.c#L2130-L2159)
- [test_api_contract.cpp（RTSP测试）:120-176](file://Hi3516/share/cam_share/media/ipc_rtspserver/tests/test_api_contract.cpp#L120-L176)

章节来源
- [NetTVSDKServerInterface.cpp:23-49](file://SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerInterface.cpp#L23-L49)
- [SessionManager.h（服务端）:31-84](file://SDK/af_sdk/sdk_server/src/service/session/SessionManager.h#L31-L84)
- [NetTVSDKTransport.h:28-90](file://SDK/af_sdk/sdk_share/include/NetTVSDKTransport.h#L28-L90)
- [server.h（RTSP服务接口）:48-73](file://Hi3516/ipc_platform/lib/rtsp_smol/include/ipc_rtsp/server.h#L48-L73)
- [tvsdk_server.cpp（Hi3516）:378-381](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)
- [sdk_net_base.c:2130-2159](file://Hi3516/share/cam_share/communication/network/sdk_net_base/sdk_net_base.c#L2130-L2159)
- [test_api_contract.cpp（RTSP测试）:120-176](file://Hi3516/share/cam_share/media/ipc_rtspserver/tests/test_api_contract.cpp#L120-L176)

## 性能与资源优化
- 并发连接数限制
  - SessionManager 定义 MAX_SESSIONS=64 与 MAX_SESSIONS_PER_IP=1，限制总并发与会话/IP并发。
  - 可通过 GetSessionCount 与 GetSessionDiagnosticInfo 监控实际并发与诊断信息。
- 内存管理
  - ServerSession 的消息队列限制最大队列条目数（kMaxQueuedAlarmCount=4）、最大字节数（kMaxQueuedAlarmBytes=8MB）与最大年龄（kMaxQueuedAlarmAgeSeconds=5）。
  - 超过预算时丢弃旧消息，避免内存膨胀。
- 资源调度策略
  - 心跳发送间隔由 ShouldSendHeartbeat 控制，避免频繁心跳。
  - CleanTimeoutSessions 定期清理超时会话，防止僵尸连接占用资源。
  - RTSP服务支持无订阅者时零拷贝丢弃，降低无效推流开销。

章节来源
- [SessionManager.h（服务端）:77-84](file://SDK/af_sdk/sdk_server/src/service/session/SessionManager.h#L77-L84)
- [ServerSession.h:159-161](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h#L159-L161)
- [ServerSession.h:76-90](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h#L76-L90)
- [test_api_contract.cpp（RTSP测试）:130-134](file://Hi3516/share/cam_share/media/ipc_rtspserver/tests/test_api_contract.cpp#L130-L134)

## 部署指南
- 初始化步骤
  - 在平台适配层（tvsdk_server.cpp）调用 NET_serverInit 传入端口、用户名、密码、设备名称。
  - 可选调用 NET_serverSetLogToFile 配置日志。
  - 可选调用 NET_serverGetSdkVersion 获取版本信息。
- 端口配置与网络监听
  - 通过 NET_serverInit 的 uPort 参数指定监听端口。
  - 通用网络服务器初始化流程参考 sdk_net_base.c：参数校验、内存分配、互斥量初始化、客户端列表创建、线程创建。
- 配置示例
  - 注册设备发现回调：NET_serverRegisterGetDiscoveryDeviceInfoCb。
  - 启动/停止发现：NET_serverStartDiscovery / NET_serverStopDiscovery。
  - 注册设备控制回调：NET_serverRegisterDeviceControlCb。
  - 注册配置回调（按命令码）：如 NET_serverRegisterGetNetworkConfigCb、NET_serverRegisterSetNetworkConfigCb 等。
- 流媒体服务
  - 使用 ipc_rtsp::Server::Create 创建实例，配置Main/Sub码流，调用 Start 启动服务。
  - 通过 Url(StreamId::Main, auth) 生成带认证信息的RTSP URL。
  - 使用 PushVideo/PushAudio 推流，必要时设置 SetIdrRequestCallback 回调。

章节来源
- [tvsdk_server.cpp（Hi3516）:378-381](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L378-L381)
- [NetTVSDKServerInterface.cpp:23-49](file://SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerInterface.cpp#L23-L49)
- [sdk_net_base.c:2130-2159](file://Hi3516/share/cam_share/communication/network/sdk_net_base/sdk_net_base.c#L2130-L2159)
- [server.h（RTSP服务接口）:48-73](file://Hi3516/ipc_platform/lib/rtsp_smol/include/ipc_rtsp/server.h#L48-L73)
- [test_api_contract.cpp（RTSP测试）:120-176](file://Hi3516/share/cam_share/media/ipc_rtspserver/tests/test_api_contract.cpp#L120-L176)

## 故障排查
- 常见问题
  - 初始化失败：检查端口是否被占用、用户名/密码长度是否符合规范、设备名称是否为空。
  - 会话过多：查看 GetSessionCount 与 GetSessionDiagnosticInfo，确认是否达到 MAX_SESSIONS 或 MAX_SESSIONS_PER_IP。
  - 消息堆积：检查 ServerSession 的队列大小与字节限制，必要时调整业务处理速度或清理过期消息。
  - RTSP推流异常：确认码流配置是否覆盖Main/Sub，编码器是否受支持，URL路径是否符合约定。
- 诊断方法
  - 启用详细日志：NET_serverSetLogToFile 设置较低阈值（如TRACE/DEBUG）。
  - 会话诊断：GetSessionDiagnosticInfo 输出每个客户端的IP、登录/连接/订阅状态。
  - RTSP指标：通过 Snapshot 获取 connections_active、pushed_frames 等指标。
- 通用网络服务器问题
  - 线程创建失败：检查 sdk_pthread_create 返回值与日志输出。
  - 内存分配失败：检查 manag_malloc 返回值与日志。

章节来源
- [SessionManager.h（服务端）:54-57](file://SDK/af_sdk/sdk_server/src/service/session/SessionManager.h#L54-L57)
- [ServerSession.h:159-161](file://SDK/af_sdk/sdk_server/src/service/session/ServerSession.h#L159-L161)
- [test_api_contract.cpp（RTSP测试）:130-134](file://Hi3516/share/cam_share/media/ipc_rtspserver/tests/test_api_contract.cpp#L130-L134)
- [sdk_net_base.c:2130-2159](file://Hi3516/share/cam_share/communication/network/sdk_net_base/sdk_net_base.c#L2130-L2159)

## 结论
IPC_Camera 的服务端SDK提供了完整的设备接入、会话管理、流媒体转发与协议转换能力。通过C接口层与内部实现的解耦设计，开发者可以灵活扩展HTTP/WebSocket/MQTT/CUSTOM协议，并结合RTSP服务实现高效流媒体转发。配合完善的回调机制与诊断工具，可满足多平台、多协议的安防设备接入需求。建议在生产环境中合理配置并发限制、日志级别与资源清理策略，确保系统稳定运行。