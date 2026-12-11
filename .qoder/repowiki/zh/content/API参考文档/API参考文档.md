# API参考文档

<cite>
**本文引用的文件**   
- [NetTVSDKHttpUrl.h](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h)
- [NetTVSDKServerInterface.h](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h)
- [RouteModule.cpp](file://SDK/af_sdk/sdk_server/src/service/server/RouteModule.cpp)
- [SdkHttpServer.cpp](file://SDK/af_sdk/sdk_server/src/service/http/SdkHttpServer.cpp)
- [MediaSdp.h](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h)
- [MediaSdp.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp)
- [WebSocketServerExample.h](file://Hi3516/share/ipc_share/network/example/WebSocketServerExample.h)
- [WebSocketServerExample.cpp](file://Hi3516/share/ipc_share/network/example/WebSocketServerExample.cpp)
- [websocket_client.h](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.h)
- [gat1400_rest.h](file://Hi3516/share/ipc_share/protocols/gat1400/viid/gat1400_rest.h)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细接口说明](#详细接口说明)
6. [依赖关系分析](#依赖关系分析)
7. [性能与稳定性建议](#性能与稳定性建议)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：测试与调试](#附录测试与调试)

## 简介
本API参考文档面向IPC_Camera项目的HTTP RESTful、GB28181协议（SIP/SDP）、WebSocket实时通信以及SDK调用方式，提供端点URL模式、请求参数、响应格式、错误码、消息类型、事件订阅与数据推送格式的完整说明，并给出调用示例、错误处理策略、最佳实践、版本管理与迁移指南，以及curl与Postman的测试方法。

## 项目结构
本项目在SDK层暴露统一的HTTP API路径常量，并在服务端完成路由注册与业务处理；同时包含GB28181的SDP解析与协商实现，以及WebSocket服务示例与客户端封装。

```mermaid
graph TB
subgraph "SDK对外契约"
URL["HTTP URL常量<br/>NetTVSDKHttpUrl.h"]
ServerIF["服务端C接口<br/>NetTVSDKServerInterface.h"]
end
subgraph "服务端实现"
Route["路由注册<br/>RouteModule.cpp"]
Http["HTTP服务器<br/>SdkHttpServer.cpp"]
end
subgraph "媒体协议"
SDP_H["SDP数据结构<br/>MediaSdp.h"]
SDP_CPP["SDP解析/协商<br/>MediaSdp.cpp"]
end
subgraph "实时通信"
WSSrvEx["WebSocket服务示例<br/>WebSocketServerExample.*"]
WSClient["WebSocket客户端封装<br/>websocket_client.h"]
end
URL --> Route
URL --> Http
ServerIF --> Route
SDP_H --> SDP_CPP
WSSrvEx --> WSClient
```

**图表来源**
- [NetTVSDKHttpUrl.h:67-194](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L67-L194)
- [NetTVSDKServerInterface.h:22-38](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L22-L38)
- [RouteModule.cpp:399-412](file://SDK/af_sdk/sdk_server/src/service/server/RouteModule.cpp#L399-L412)
- [SdkHttpServer.cpp:193-211](file://SDK/af_sdk/sdk_server/src/service/http/SdkHttpServer.cpp#L193-L211)
- [MediaSdp.h:15-346](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L15-L346)
- [MediaSdp.cpp:35-349](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L349)
- [WebSocketServerExample.h:14-26](file://Hi3516/share/ipc_share/network/example/WebSocketServerExample.h#L14-L26)
- [websocket_client.h:34-46](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.h#L34-L46)

**章节来源**
- [NetTVSDKHttpUrl.h:67-194](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L67-L194)
- [RouteModule.cpp:399-412](file://SDK/af_sdk/sdk_server/src/service/server/RouteModule.cpp#L399-L412)

## 核心组件
- HTTP URL常量与公共响应码定义：集中管理API根路径、模块前缀、版本、通用参数名、URL生成宏与HTTP状态码常量。
- SDK服务端C接口：提供设备信息、能力集、配置、控制、升级、录像回放、抓图、报警等回调注册与消息推送接口。
- 路由注册器：将URL映射到具体业务类与方法，统一计数与日志。
- HTTP服务器：注册基础登录、注销、保活、事件监听等HTTP端点。
- GB28181 SDP模型：定义会话类型、音视频编码、分辨率、码率、连接信息等结构体，并提供解析与协商函数。
- WebSocket示例与客户端封装：展示心跳、状态、消息分发机制与底层libwebsockets封装。

**章节来源**
- [NetTVSDKHttpUrl.h:29-65](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L29-L65)
- [NetTVSDKServerInterface.h:22-38](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L22-L38)
- [RouteModule.cpp:399-412](file://SDK/af_sdk/sdk_server/src/service/server/RouteModule.cpp#L399-L412)
- [MediaSdp.h:46-346](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L46-L346)
- [WebSocketServerExample.h:14-26](file://Hi3516/share/ipc_share/network/example/WebSocketServerExample.h#L14-L26)

## 架构总览
系统采用“SDK契约 + 服务端实现”的分层设计：
- SDK契约层通过头文件暴露稳定的URL常量与C接口，便于上层应用集成。
- 服务端通过路由模块将URL映射到具体业务处理器，统一维护会话、鉴权与日志。
- 媒体流控制基于GB28181的SIP/SDP，使用eXosip进行SDP解析与协商，支持Play/Playback/Download/Talk会话。
- 实时事件通过WebSocket或HTTP长轮询/事件订阅接口推送。

```mermaid
sequenceDiagram
participant Client as "客户端"
participant HTTP as "HTTP服务器"
participant Route as "路由模块"
participant Biz as "业务处理器"
participant Media as "SDP/媒体"
participant WS as "WebSocket服务"
Client->>HTTP : "POST /TVAPI/V1.0/Basic/Login"
HTTP->>Route : "匹配URL"
Route->>Biz : "调用登录业务"
Biz-->>HTTP : "返回会话ID"
Client->>HTTP : "GET /TVAPI/V1.0/Device/GetInfo?session_id=..."
HTTP->>Route : "匹配URL"
Route->>Biz : "获取设备信息"
Biz-->>HTTP : "返回设备JSON"
Client->>HTTP : "GET /TVAPI/V1.0/Replay/GetUrl?session_id=..."
HTTP->>Route : "匹配URL"
Route->>Biz : "生成回放URL"
Biz-->>HTTP : "返回播放地址"
Client->>Media : "SIP/SDP协商(Play/Playback)"
Media-->>Client : "媒体流(RTP/PS)"
Client->>WS : "建立WebSocket连接"
WS-->>Client : "推送事件/状态"
```

**图表来源**
- [SdkHttpServer.cpp:193-211](file://SDK/af_sdk/sdk_server/src/service/http/SdkHttpServer.cpp#L193-L211)
- [RouteModule.cpp:418-463](file://SDK/af_sdk/sdk_server/src/service/server/RouteModule.cpp#L418-L463)
- [MediaSdp.cpp:35-349](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L349)
- [WebSocketServerExample.cpp:10-27](file://Hi3516/share/ipc_share/network/example/WebSocketServerExample.cpp#L10-L27)

## 详细接口说明

### HTTP RESTful API

#### 基础接口
- 登录
  - URL: `/TVAPI/V1.0/Basic/Login`
  - 方法: POST
  - 请求体: JSON，包含用户名、密码等认证字段（由服务端鉴权逻辑决定）
  - 响应: JSON，包含会话ID、设备名称等
  - 错误码: 401未授权、400参数非法、500内部错误
- 注销
  - URL: `/TVAPI/V1.0/Basic/Logout`
  - 方法: POST
  - 请求体: JSON，包含session_id
  - 响应: JSON，成功无内容或返回确认
  - 错误码: 401、404会话不存在、500
- 保活
  - URL: `/TVAPI/V1.0/Basic/KeepLive`
  - 方法: GET
  - 查询参数: session_id
  - 响应: JSON，返回会话存活状态
  - 错误码: 401、404、500

**章节来源**
- [NetTVSDKHttpUrl.h:71-77](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L71-L77)
- [SdkHttpServer.cpp:193-211](file://SDK/af_sdk/sdk_server/src/service/http/SdkHttpServer.cpp#L193-L211)

#### 设备接口
- 获取设备信息
  - URL: `/TVAPI/V1.0/Device/GetInfo`
  - 方法: GET
  - 查询参数: session_id, channel(可选)
  - 响应: JSON，包含设备型号、序列号、固件、MAC等
  - 错误码: 401、404、500
- 获取设备能力集
  - URL: `/TVAPI/V1.0/Device/Capability`
  - 方法: GET
  - 查询参数: session_id, command(能力命令码), channel(可选)
  - 响应: JSON，包含视频/音频/OSD/系统能力
  - 错误码: 401、400、500
- 获取设备配置
  - URL: `/TVAPI/V1.0/Device/GetDevConfig`
  - 方法: GET
  - 查询参数: session_id, command(配置命令码), channel(可选)
  - 响应: JSON，按command返回对应配置结构
  - 错误码: 401、400、500
- 设置设备配置
  - URL: `/TVAPI/V1.0/Device/SetDevConfig`
  - 方法: POST
  - 请求体: JSON，包含channel、command、配置数据
  - 响应: JSON，返回执行结果
  - 错误码: 401、400、409冲突、500
- 设备硬件控制
  - URL: `/TVAPI/V1.0/DeviceControl`
  - 方法: POST
  - 请求体: JSON，包含控制命令与参数
  - 响应: JSON，返回控制结果
  - 错误码: 401、400、500

**章节来源**
- [NetTVSDKHttpUrl.h:79-86](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L79-L86)
- [RouteModule.cpp:418-463](file://SDK/af_sdk/sdk_server/src/service/server/RouteModule.cpp#L418-L463)

#### 升级与告警音频
- 上传升级包
  - URL: `/TVAPI/V1.0/Upgrade/Upload`
  - 方法: POST
  - 查询参数: filename
  - 请求体: 二进制升级包
  - 响应: JSON，返回上传进度或结果
  - 错误码: 413请求过大、401、500
- 上传声音报警自定义音频
  - URL: `/TVAPI/V1.0/Alarm/AudioUpload`
  - 方法: POST
  - 查询参数: filename
  - 请求体: 音频文件
  - 响应: JSON，返回上传结果
  - 错误码: 413、401、500

**章节来源**
- [NetTVSDKHttpUrl.h:85-86](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L85-L86)

#### 回放与录像
- 获取回放播放地址
  - URL: `/TVAPI/V1.0/Replay/GetUrl`
  - 方法: GET
  - 查询参数: session_id, channel, startTime, endTime
  - 响应: JSON，返回RTSP/HTTP播放URL
  - 错误码: 401、400、404、500
- 控制回放
  - URL: `/TVAPI/V1.0/Replay/Control`
  - 方法: POST
  - 请求体: JSON，包含play/pause/stop/speed等控制指令
  - 响应: JSON，返回控制结果
  - 错误码: 401、400、500
- 获取回放录像时间段
  - URL: `/TVAPI/V1.0/Replay/GetRecordList`
  - 方法: GET
  - 查询参数: session_id, channel, date
  - 响应: JSON，返回时间段列表
  - 错误码: 401、400、500
- 启动录像帧TCP流
  - URL: `/TVAPI/V1.0/RecordFrameStream/Start`
  - 方法: POST
  - 请求体: JSON，包含channel、streamIndex等
  - 响应: JSON，返回流标识或端口
  - 错误码: 401、400、500
- 停止录像帧TCP流
  - URL: `/TVAPI/V1.0/RecordFrameStream/Stop`
  - 方法: POST
  - 请求体: JSON，包含streamId
  - 响应: JSON，返回停止结果
  - 错误码: 401、400、500
- 分页查询真实录像文件
  - URL: `/TVAPI/V1.0/Record/QueryFiles`
  - 方法: GET
  - 查询参数: session_id, channel, page, pageSize
  - 响应: JSON，返回分页文件列表
  - 错误码: 401、400、500

**章节来源**
- [NetTVSDKHttpUrl.h:134-157](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L134-L157)

#### 事件订阅与监听
- 订阅报警事件
  - URL: `/TVAPI/V1.0/Event/Subscribe`
  - 方法: POST
  - 请求体: JSON，包含事件类型、过滤条件
  - 响应: JSON，返回订阅ID
  - 错误码: 401、400、500
- 取消订阅报警事件
  - URL: `/TVAPI/V1.0/Event/UnSubscribe`
  - 方法: POST
  - 请求体: JSON，包含subscriptionId
  - 响应: JSON，返回取消结果
  - 错误码: 401、400、500
- 监听报警事件
  - URL: `/TVAPI/V1.0/Event/AlarmListen`
  - 方法: GET
  - 查询参数: session_id
  - 响应: 长连接推送事件JSON
  - 错误码: 401、404、500

**章节来源**
- [NetTVSDKHttpUrl.h:191-194](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L191-L194)

#### 下载接口（独立HTTP端口）
- 同步下载
  - URL: `/download/replay/?id=&startTime=&endTime=`
  - 端口: 50001
  - 方法: GET
  - 描述: 全局共享管道，并发会互相打断
- SDK异步下载
  - URL: `/download/sdk-replay/?id=&startTime=&endTime=&taskId=`
  - 端口: 50001
  - 方法: GET
  - 描述: 按taskId独立管道，可精确停止且互不干扰

**章节来源**
- [NetTVSDKHttpUrl.h:159-189](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L159-L189)

#### HTTP响应码规范
- 信息响应: 100继续、101切换协议
- 成功响应: 200成功、201创建、204无内容、206部分内容
- 重定向: 301永久、302临时、304未修改、307临时保留方法、308永久保留方法
- 客户端错误: 400参数非法、401未授权、403禁止访问、404资源未找到、405方法不允许、408超时、409冲突、413请求过大、414URI过长、415不支持媒体类型、429限流
- 服务器错误: 500内部错误、501未实现、502网关错误、503服务不可用、504网关超时、505HTTP版本不支持

**章节来源**
- [NetTVSDKHttpUrl.h:29-65](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L29-L65)

### GB28181协议（SIP/SDP）

#### SIP信令与会话类型
- 会话类型枚举：
  - Play：实时点播
  - Playback：历史回放
  - Download：文件下载
  - Talk：语音对讲
- 会话名称用于区分不同场景，解析时根据s字段识别。

**章节来源**
- [MediaSdp.h:46-55](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L46-L55)
- [MediaSdp.cpp:128-151](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L128-L151)

#### SDP媒体描述
- 视频信息：
  - 编码格式：MPEG4/H264/SVAC/3GP/H265
  - 分辨率：QCIF/CIF/4CIF/D1/720P/1080PI/OTHER（自定义宽高）
  - 帧率、码率、码率类型（CBR/VBR）、Payload
- 音频信息：
  - 编码格式：G711/G723/G729/G722/SVAC/AAC
  - 码率、采样率、Payload
- 连接信息：
  - IP、端口、TCP/UDP、IPv6、主动/被动、仅接收/发送
- rtpmap：
  - 视频/音频payload映射到编码器名称与时钟频率

**章节来源**
- [MediaSdp.h:57-244](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L57-L244)
- [MediaSdp.h:246-346](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L246-L346)

#### SDP解析与协商流程
- 解析：
  - 从原始SDP中提取y字段SSRC、f字段音视频参数、s字段会话类型、t字段回放时间、m字段媒体描述、a字段属性（rtpmap/setup/recvonly/sendonly/downloadspeed）。
- 协商：
  - 根据远端SDP选择PS Payload，构造本地SDP，设置sendonly、setup(active/passive)、connection:new、rtpmap、y(SSRC)、f(音视频参数)。

```mermaid
flowchart TD
Start(["开始"]) --> Parse["解析远端SDP<br/>y/f/s/t/m/a字段"]
Parse --> SessionType{"会话类型?"}
SessionType --> |Play| SetPlay["设置为Play"]
SessionType --> |Playback| SetPlayback["设置为Playback"]
SessionType --> |Download| SetDownload["设置为Download"]
SessionType --> |Talk| SetTalk["设置为Talk"]
SetPlay --> Negotiate["协商本地SDP<br/>选择PS Payload"]
SetPlayback --> Negotiate
SetDownload --> Negotiate
SetTalk --> Negotiate
Negotiate --> Build["构建v/o/s/c/t/m/a/y/f字段"]
Build --> Return["返回协商后的SDP字符串"]
Return --> End(["结束"])
```

**图表来源**
- [MediaSdp.cpp:35-349](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L349)
- [MediaSdp.cpp:351-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L351-L519)

**章节来源**
- [MediaSdp.cpp:35-349](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L349)
- [MediaSdp.cpp:351-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L351-L519)

### WebSocket实时通信

#### 连接建立
- 服务端示例初始化：
  - 设置心跳码、状态码、默认消息回调、IP与端口，创建WebSocketServer实例。
- 客户端封装：
  - 提供url、socket、eventLoop、clientInfo、reconnect标志、hostName、serverip、回调函数、网络状态回调、用户参数。

**章节来源**
- [WebSocketServerExample.cpp:10-27](file://Hi3516/share/ipc_share/network/example/WebSocketServerExample.cpp#L10-L27)
- [websocket_client.h:34-46](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.h#L34-L46)

#### 消息类型与事件
- 心跳消息：
  - 服务端设置心跳码，客户端定时发送心跳以维持连接。
- 状态消息：
  - 服务端设置状态码，用于通知连接状态变化。
- 普通消息：
  - 默认回调处理业务消息，支持按命令码分发。

**章节来源**
- [WebSocketServerExample.h:14-26](file://Hi3516/share/ipc_share/network/example/WebSocketServerExample.h#L14-L26)
- [WebSocketServerExample.cpp:10-27](file://Hi3516/share/ipc_share/network/example/WebSocketServerExample.cpp#L10-L27)

#### 数据推送格式
- 文本/二进制帧：
  - 底层libevent WebSocket支持TEXT_FRAME与BINARY_FRAME，自动处理分片与完整性校验。
- 关闭与错误：
  - CLOSING_FRAME与ERROR_FRAME触发断开连接。
- Ping/Pong：
  - 自动回复PONG以保持连接活跃。

**章节来源**
- [websocket_client.h:34-46](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.h#L34-L46)

### SDK接口使用方法

#### 客户端初始化
- 调用服务端初始化接口，传入端口、用户名、密码、设备名称。
- 设置日志级别、路径、文件大小与数量。
- 获取SDK版本信息与在线客户端数量。

**章节来源**
- [NetTVSDKServerInterface.h:22-63](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L22-L63)

#### 设备发现与能力查询
- 注册设备信息获取回调，返回NVR规模信息（设备类型/报警端口数/通道数）。
- 注册设备基本信息回调，返回型号/序列号/固件/MAC等。
- 注册能力集回调，返回视频/音频/OSD/系统能力。

**章节来源**
- [NetTVSDKServerInterface.h:133-149](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L133-L149)
- [NetTVSDKServerInterface.h:210-270](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L210-L270)

#### 流媒体播放与控制
- 注册RTSP URL回调，返回播放地址。
- 注册回放URL回调与控制回调，支持开始/停止/倍速。
- 注册回放录像时间段回调与分页查询回调。

**章节来源**
- [NetTVSDKServerInterface.h:301-334](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L301-L334)

#### 控制命令发送
- 注册设备控制回调，处理硬件控制参数。
- 注册通用配置回调，按命令码分发配置获取与设置。

**章节来源**
- [NetTVSDKServerInterface.h:183-194](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L183-L194)
- [NetTVSDKServerInterface.h:273-299](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L273-L299)

#### 错误处理策略
- 所有回调返回NET_COMMON_ECODE_E，成功为NET_E_SUCCEED，失败返回相应错误码。
- 对于缓冲区不足，应返回NET_E_NOT_ENOUGH_BUFFER以便SDK调整。

**章节来源**
- [NetTVSDKServerInterface.h:337-347](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L337-L347)

### GAT1400 VIID REST接口（补充）
- 提供VIID相关REST路径常量，如System/UnRegister、System/Keepalive、System/Time、Ape/Aps、Tollgates、Lanes、VideoSlices、Images、Files、Persons、Faces、MotorVehicles、NonMotorVehicles、Things、Scenes、Cases、Dispositions、DispositionNotifications、Subscribes等。

**章节来源**
- [gat1400_rest.h:28-65](file://Hi3516/share/ipc_share/protocols/gat1400/viid/gat1400_rest.h#L28-L65)

## 依赖关系分析

```mermaid
graph LR
URL["NetTVSDKHttpUrl.h"] --> Route["RouteModule.cpp"]
URL --> Http["SdkHttpServer.cpp"]
ServerIF["NetTVSDKServerInterface.h"] --> Route
SDP_H["MediaSdp.h"] --> SDP_CPP["MediaSdp.cpp"]
WSSrvEx["WebSocketServerExample.*"] --> WSClient["websocket_client.h"]
```

**图表来源**
- [NetTVSDKHttpUrl.h:67-194](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L67-L194)
- [RouteModule.cpp:399-412](file://SDK/af_sdk/sdk_server/src/service/server/RouteModule.cpp#L399-L412)
- [SdkHttpServer.cpp:193-211](file://SDK/af_sdk/sdk_server/src/service/http/SdkHttpServer.cpp#L193-L211)
- [MediaSdp.h:15-346](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L15-L346)
- [MediaSdp.cpp:35-349](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L349)
- [WebSocketServerExample.h:14-26](file://Hi3516/share/ipc_share/network/example/WebSocketServerExample.h#L14-L26)
- [websocket_client.h:34-46](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.h#L34-L46)

**章节来源**
- [NetTVSDKHttpUrl.h:67-194](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L67-L194)
- [RouteModule.cpp:399-412](file://SDK/af_sdk/sdk_server/src/service/server/RouteModule.cpp#L399-L412)

## 性能与稳定性建议
- HTTP接口：
  - 使用会话机制避免重复鉴权，合理设置保活间隔。
  - 对大文件上传（升级包、音频）启用分块与断点续传，限制请求大小防止内存溢出。
- SDP协商：
  - 优先选择PS Payload以降低解码复杂度，确保TCP/UDP与主动/被动模式正确协商。
  - 对回放场景严格校验t字段时间范围，避免无效流。
- WebSocket：
  - 心跳间隔建议与网络环境匹配，避免频繁重连。
  - 对分片消息进行完整性校验，防止协议违规导致断开。
- 资源管理：
  - 及时释放回调缓冲区，避免内存泄漏。
  - 对高并发下载使用SDK异步下载接口，避免全局管道竞争。

[本节为通用指导，无需特定文件引用]

## 故障排查指南
- HTTP鉴权失败：
  - 检查登录接口是否返回有效session_id，后续请求是否携带该参数。
  - 查看401/403错误码，确认权限与令牌有效性。
- SDP解析异常：
  - 检查y/f/s/t/m/a字段是否符合GB28181规范，特别是f字段的音视频参数顺序。
  - 确认rtpmap中payload与编码器名称匹配，时钟频率正确。
- WebSocket连接不稳定：
  - 检查心跳与状态码配置，确保客户端与服务端一致。
  - 查看libevent WebSocket日志，确认是否存在PROTOCOL_ERR或DATA_TOO_BIG。
- 下载失败：
  - 同步下载可能因并发被打断，建议使用SDK异步下载接口并携带taskId。
  - 校验startTime/endTime格式与通道ID是否正确。

**章节来源**
- [NetTVSDKHttpUrl.h:29-65](file://SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h#L29-L65)
- [MediaSdp.cpp:35-349](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L349)
- [websocket_client.h:34-46](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.h#L34-L46)

## 结论
本项目通过统一的HTTP URL常量与C接口暴露稳定API，结合GB28181的SDP解析与协商实现，以及WebSocket实时通信示例，提供了完整的IPC设备控制、媒体流管理与事件推送能力。开发者可基于本参考文档快速集成设备发现、流媒体播放、控制命令与事件订阅功能，并通过curl与Postman进行验证与调试。

[本节为总结性内容，无需特定文件引用]

## 附录：测试与调试

### curl命令示例
- 登录
  - `curl -X POST http://<device>/TVAPI/V1.0/Basic/Login -H "Content-Type: application/json" -d '{"username":"admin","password":"123456"}'`
- 获取设备信息
  - `curl -X GET "http://<device>/TVAPI/V1.0/Device/GetInfo?session_id=<sid>"`
- 获取回放URL
  - `curl -X GET "http://<device>/TVAPI/V1.0/Replay/GetUrl?session_id=<sid>&channel=1&startTime=20260101_000000&endTime=20260101_010000"`
- 订阅事件
  - `curl -X POST http://<device>/TVAPI/V1.0/Event/Subscribe -H "Content-Type: application/json" -d '{"eventType":"motion","filter":{"channel":1}}'`

### Postman集合建议
- 创建Collection“IPC_Camera_API”，包含以下Requests：
  - Basic/Login（POST，Body JSON）
  - Device/GetInfo（GET，Query session_id）
  - Device/Capability（GET，Query session_id, command, channel）
  - Replay/GetUrl（GET，Query session_id, channel, startTime, endTime）
  - Event/Subscribe（POST，Body JSON）
- 环境变量：
  - base_url: http://<device>
  - session_id: 登录后提取

[本节为操作指导，无需特定文件引用]