# SIP信令消息

<cite>
**本文引用的文件**   
- [gb28181.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.cpp)
- [SipModule.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp)
- [SipClient.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp)
- [SipType.h](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipType.h)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与可靠性](#性能与可靠性)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：消息格式与示例](#附录消息格式与示例)

## 简介
本文件面向 IPC_Camera 项目的 GB28181 SIP 信令实现，聚焦以下目标：
- 说明 INVITE、ACK、BYE、REGISTER、MESSAGE 等核心 SIP 消息的格式与参数定义。
- 解释请求行、消息头、消息体的结构与字段含义。
- 描述设备注册流程中的 REGISTER 处理与用户名密码认证机制（含 401/407 挑战）。
- 记录实时音视频会话建立过程中的 INVITE/ACK 交互序列。
- 提供告警事件上报的 MESSAGE 消息格式示例。
- 说明错误响应码处理与重试机制。
- 说明 SIP 事务状态机与超时处理策略。
- 给出完整的消息解析与构造代码路径参考。

## 项目结构
GB28181 模块由上层业务适配层与底层 SIP 客户端组成：
- 上层适配层：CGB28181 负责配置加载、回调绑定、通道信息更新、媒体回调对接。
- SIP 模块管理：SipModule 统一启动/停止 SIP 服务端与客户端，转发控制面与媒体面能力。
- SIP 客户端：SipClient 基于 eXosip2 实现 REGISTER/INVITE/MEDIA 等流程，包含鉴权、重定向、心跳、订阅与报警上报。

```mermaid
graph TB
App["应用层<br/>CGB28181"] --> Mod["SIP模块管理<br/>SipModule"]
Mod --> Cli["SIP客户端<br/>SipClient(eXosip2)"]
Mod --> Rtp["RTP服务器<br/>CRtpServer"]
Cli --> Dev["本地设备模型<br/>Device/Channel"]
Cli --> Sub["订阅与事件处理<br/>SubscribeDeal/MsgDeal/CallDeal"]
```

图表来源
- [gb28181.cpp:32-88](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.cpp#L32-L88)
- [SipModule.cpp:25-104](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L25-L104)
- [SipClient.cpp:44-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L44-L135)

章节来源
- [gb28181.cpp:32-88](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.cpp#L32-L88)
- [SipModule.cpp:25-104](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L25-L104)
- [SipClient.cpp:44-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L44-L135)

## 核心组件
- CGB28181：负责 GB28181 模块初始化、配置读写、SIP 回调绑定、通道信息同步、媒体回调对接（视频/音频/PTZ/OSD/录像/报警等）。
- SipModule：SIP 模块单例，管理 UDP/TCP 服务端与客户端生命周期，封装 SSRC 前缀、RTP 服务、设备管理与通用控制接口。
- SipClient：基于 eXosip2 的 SIP 客户端，实现注册鉴权、INVITE/ACK/BYE、MESSAGE、订阅、媒体发送、心跳、退避重试等。

章节来源
- [gb28181.cpp:32-88](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.cpp#L32-L88)
- [SipModule.cpp:25-104](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L25-L104)
- [SipClient.cpp:44-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L44-L135)

## 架构总览
SIP 控制面与媒体面分离：
- 控制面：REGISTER/INVITE/ACK/BYE/MESSAGE 通过 eXosip2 收发，SipClient 分发到对应处理器（RegisterDeal/MsgDeal/CallDeal/SubscribeDeal）。
- 媒体面：RTP 流由 CRtpServer 管理，SipClient 根据 CallID/Channel 将媒体数据投递到对应 Session/Channel。

```mermaid
sequenceDiagram
participant App as "应用层"
participant Mod as "SipModule"
participant Cli as "SipClient"
participant Net as "eXosip2/网络栈"
participant RTP as "CRtpServer"
App->>Mod : Init()/StartClient()
Mod->>Cli : Init()/Start()
Cli->>Net : 监听端口/发起REGISTER
Net-->>Cli : 200 OK / 401 Challenge / 302 Redirect
Cli->>Net : 携带Authorization重发REGISTER
Net-->>Cli : 200 OK(Expires)
Cli->>RTP : 准备RTP资源
Note over Cli,RTP : 注册成功，进入在线状态
```

图表来源
- [SipModule.cpp:89-104](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L89-L104)
- [SipClient.cpp:58-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L58-L135)
- [SipClient.cpp:340-420](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L340-L420)

## 详细组件分析

### 设备注册流程（REGISTER）
- 触发时机：SipClient::Start() 后调用 Register()；若未配置对外 IP，自动猜测并更新本地设备地址。
- 鉴权流程：
  - 首次 REGISTER 可能收到 401/407 WWW-Authenticate 挑战。
  - 客户端使用 MD5 Digest 计算 Authorization，并通过 eXosip_add_authentication_info 设置凭据后自动重发。
  - 支持 GB35114 国密扩展（条件编译），在构建二次注册时插入相应授权字段。
- 重定向处理：收到 302 时，解析 Contact URI 并重新构建初始 REGISTER 发送至新地址。
- 成功处理：200 OK 且 Expires > 0 时，启动心跳线程、取消退避重试、更新在线状态，并可回调上层进行系统校时。
- 失败处理：对无响应、认证失败、非挑战类错误进行离线标记与退避重试调度。

```mermaid
flowchart TD
Start(["开始"]) --> Init["初始化eXosip/监听端口"]
Init --> SendReg["发送REGISTER(Initial)"]
SendReg --> Resp{"响应类型?"}
Resp --> |200 OK| Success["注册成功<br/>启动心跳/更新在线"]
Resp --> |401/407| Auth["解析WWW-Authenticate<br/>添加MD5凭据并重发"]
Auth --> SendReg2["发送REGISTER(Authorized)"]
SendReg2 --> Resp2{"响应类型?"}
Resp2 --> |200 OK| Success
Resp2 --> |其他| Retry["退避重试/标记离线"]
Resp --> |302| Redirect["解析Contact URI<br/>重建Initial REGISTER并重发"]
Redirect --> SendReg
Resp --> |无响应| Timeout["超时处理/退避重试"]
```

图表来源
- [SipClient.cpp:58-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L58-L135)
- [SipClient.cpp:340-420](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L340-L420)
- [SipClient.cpp:422-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L422-L725)

章节来源
- [SipClient.cpp:58-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L58-L135)
- [SipClient.cpp:340-420](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L340-L420)
- [SipClient.cpp:422-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L422-L725)

### 实时音视频会话（INVITE/ACK/BYE）
- INVITE：SipClient::on_call_invite 将请求交给 CallDeal 处理，用于建立媒体会话。
- ACK：标准 SIP 流程中，UAC 在收到 200 OK 后发送 ACK；此处由 eXosip2 内部事务处理，上层通过 on_call_answered 感知应答成功。
- BYE：会话结束时，SipClient::on_call_message_new 识别 BYE 并关闭对应 CallID 的会话。
- 媒体发送：SipClient::SendMedia 按 Channel 或 CallID 将媒体帧投递至对应 Session/Channel，最终由 CRtpServer 发送。

```mermaid
sequenceDiagram
participant UAS as "上级平台(UAS)"
participant UAC as "设备(UAC)"
participant Call as "CallDeal"
participant RTP as "CRtpServer"
UAS->>UAC : INVITE (SDP)
UAC->>Call : HandleIncomingRequest(INVITE)
Call-->>UAS : 183/200 OK (SDP协商)
UAC->>UAS : ACK
UAC->>RTP : 建立RTP发送/接收
Note over UAC,UAS : 媒体流传输
UAS->>UAC : BYE
UAC->>Call : CloseCallByCallID()
Call-->>RTP : 释放RTP资源
```

图表来源
- [SipClient.cpp:780-791](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L780-L791)
- [SipClient.cpp:734-778](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L734-L778)
- [SipClient.cpp:194-228](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L194-L228)

章节来源
- [SipClient.cpp:780-791](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L780-L791)
- [SipClient.cpp:734-778](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L734-L778)
- [SipClient.cpp:194-228](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L194-L228)

### 告警事件上报（MESSAGE）
- 入口：SipClient::SendAlarmInfo 检查是否布防（m_bGuard），若已布防则交由 SubscribeDeal.NotifyAlarm 处理。
- 分发：on_message_new/on_call_message_new 中识别 MESSAGE 并路由到 MsgDeal.HandleIncomingRequest。
- 用途：用于向平台上报设备告警、抓拍完成等事件。

```mermaid
flowchart TD
A["上层触发告警"] --> B["SipClient::SendAlarmInfo"]
B --> C{"是否布防?"}
C --> |否| D["丢弃/返回错误"]
C --> |是| E["SubscribeDeal.NotifyAlarm"]
E --> F["构造MESSAGE并发送"]
```

图表来源
- [SipClient.cpp:252-263](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L252-L263)
- [SipClient.cpp:297-338](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L297-L338)
- [SipClient.cpp:734-778](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L734-L778)

章节来源
- [SipClient.cpp:252-263](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L252-L263)
- [SipClient.cpp:297-338](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L297-L338)
- [SipClient.cpp:734-778](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L734-L778)

### 错误响应码与重试机制
- 401/407：解析 WWW-Authenticate，填充 MD5 凭据后自动重发；若为 GB35114 挑战且本地未启用，则进入退避重试。
- 302：解析 Contact URI，重建 Initial REGISTER 并重发。
- 无响应/其他错误：标记离线并调度退避重试，避免注册风暴。
- 退避参数：定义了初始间隔与最大间隔常量，用于控制重试周期。

章节来源
- [SipClient.cpp:31-39](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L31-L39)
- [SipClient.cpp:422-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L422-L725)

### SIP 事务状态机与超时处理
- 注册事务：Start() 后进入 REGISTERING 状态；200 OK 后转 ONLINE；失败或注销后转 OFFLINE。
- 心跳与刷新：注册成功后启动心跳线程，定期刷新注册有效期。
- 注销流程：Stop() 中先清空订阅、发送注销 REGISTER，延时确保注销执行，再清理 RTP 与媒体通道。

章节来源
- [SipClient.cpp:58-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L58-L135)
- [SipClient.cpp:137-192](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L137-L192)
- [SipClient.cpp:340-420](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L340-L420)

## 依赖关系分析
- CGB28181 依赖 SipModule 以启动/停止 SIP 客户端，并通过回调将媒体与控制事件上抛。
- SipModule 聚合 SipClient、CRtpServer、SSRCConfig 等组件，提供统一的控制面与媒体面接口。
- SipClient 依赖 eXosip2 进行 SIP 协议栈操作，依赖 Device/Channel 模型进行媒体会话管理。

```mermaid
classDiagram
class CGB28181 {
+init()
+deinit()
+update_sipChannel()
+initCallBack(stInfo)
}
class SipModule {
+Init(stInfo)
+StartClient(stInfo, bEnableGm)
+StopClient()
+SetClientCodec(device)
+SendAlarmInfo(info)
}
class SipClient {
+Init(stInfo)
+Start()
+Stop()
+Register(bLogin)
+SendMedia(...)
+on_registration_success(e)
+on_registration_failure(e)
}
class CRtpServer {
+rtpServer_init()
+rtpServer_deinit()
}
CGB28181 --> SipModule : "初始化/启停"
SipModule --> SipClient : "管理"
SipModule --> CRtpServer : "管理"
```

图表来源
- [gb28181.cpp:32-88](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.cpp#L32-L88)
- [SipModule.cpp:25-104](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L25-L104)
- [SipClient.cpp:44-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L44-L135)

章节来源
- [gb28181.cpp:32-88](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.cpp#L32-L88)
- [SipModule.cpp:25-104](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L25-L104)
- [SipClient.cpp:44-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L44-L135)

## 性能与可靠性
- 注册退避重试：通过初始间隔与最大间隔限制重试频率，避免注册风暴。
- 异步注销：Stop() 中使用阻塞线程确保注销必达，防止服务器无响应导致状态不一致。
- 媒体发送：按 Channel/CallID 精准投递，减少不必要的会话查找开销。
- 回调解耦：SipModule 将上层回调与底层 SIP 事件解耦，便于扩展与维护。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 注册失败：
  - 检查 401/407 挑战字段是否正确解析，MD5 凭据是否添加成功。
  - 确认 GB35114 国密扩展是否启用，若平台要求但本地未启用，需进入退避重试。
  - 检查 302 重定向的 Contact URI 是否可解析。
- 媒体异常：
  - 确认 INVITE/ACK 流程是否完成，CallID 是否正确。
  - 检查 RTP 资源是否就绪，CRtpServer 状态是否正常。
- 告警不上报：
  - 确认是否已布防（m_bguard），否则 SendAlarmInfo 会直接返回错误。
  - 检查 MESSAGE 路由是否正确（MSG_IS_MESSAGE）。

章节来源
- [SipClient.cpp:422-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L422-L725)
- [SipClient.cpp:252-263](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L252-L263)
- [SipClient.cpp:297-338](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L297-L338)

## 结论
本项目实现了符合 GB28181 规范的 SIP 控制面与媒体面能力，涵盖注册鉴权、会话建立、媒体传输、告警上报与错误重试等关键流程。通过 SipModule 的统一管理与 SipClient 的健壮实现，系统在复杂网络环境下具备较好的稳定性与可扩展性。

[本节为总结性内容，不直接分析具体文件]

## 附录：消息格式与示例

### REGISTER 消息
- 请求行：REGISTER sip:server@domain SIP/2.0
- 关键头：
  - From/To：标识设备与服务器
  - Call-ID/CSeq：事务标识与序号
  - Via：传输信息与分支
  - Contact：设备联系地址
  - Expires：注册有效期
  - WWW-Authenticate：服务器挑战（401/407）
  - Authorization：客户端凭据（MD5/GM）
- 消息体：通常为空

章节来源
- [SipClient.cpp:422-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L422-L725)

### INVITE 消息
- 请求行：INVITE sip:device@domain SIP/2.0
- 关键头：From/To/Call-ID/CSeq/Via/Contact
- 消息体：SDP，包含媒体编码（H264/H265/AAC/G711A 等）与传输地址

章节来源
- [SipClient.cpp:780-791](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L780-L791)
- [SipType.h:88-111](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipType.h#L88-L111)

### ACK 消息
- 请求行：ACK sip:device@domain SIP/2.0
- 关键头：From/To/Call-ID/CSeq/Via/Contact
- 消息体：通常为空

章节来源
- [SipClient.cpp:780-791](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L780-L791)

### BYE 消息
- 请求行：BYE sip:device@domain SIP/2.0
- 关键头：From/To/Call-ID/CSeq/Via/Contact
- 消息体：通常为空

章节来源
- [SipClient.cpp:734-778](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L734-L778)

### MESSAGE 消息（告警上报）
- 请求行：MESSAGE sip:platform@domain SIP/2.0
- 关键头：From/To/Call-ID/CSeq/Via/Contact
- 消息体：XML/JSON 告警负载（具体 schema 由平台约定）

章节来源
- [SipClient.cpp:252-263](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L252-L263)
- [SipClient.cpp:297-338](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L297-L338)

### 媒体编码类型
- 视频：H264/H265/MPEG4/SVAC/3GP
- 音频：G711A/G723/G729/G722/SVAC/AAC

章节来源
- [SipType.h:88-111](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipType.h#L88-L111)