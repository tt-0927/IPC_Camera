# SIP信令协议栈

<cite>
**本文引用的文件**   
- [SipClient.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp)
- [SipClient.h](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.h)
- [gb28181.hpp](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.hpp)
- [gb28181.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.cpp)
- [sip-uac-register.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-register.c)
- [sip-uac-invite.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-invite.c)
- [sip-uac-ack.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-ack.c)
- [sip-uac-bye.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-bye.c)
- [sip-uac-transaction.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-transaction.c)
- [sip-dialog.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/sip-dialog.c)
- [sip-message.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/include/sip-message.h)
- [sip-message.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/sip-message.c)
- [MediaSdp.h](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h)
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
10. [附录](#附录)

## 简介
本技术文档面向GB28181协议的SIP信令协议栈，聚焦于SIP在GB28181中的具体应用：REGISTER注册流程、INVITE会话建立、ACK确认机制与BYE会话终止。文档从系统架构、组件职责、数据流与控制流、错误恢复与重试策略、网络层抽象与传输选择、以及SDP媒体协商等维度进行系统化说明，帮助读者快速理解并扩展该协议栈。

## 项目结构
本项目将GB28181的SIP实现分为两层：
- 业务侧（GB28181模块）：负责配置加载、回调绑定、状态管理与上层业务对接。
- SIP协议栈侧：基于eXosip/osip2封装，提供SIP事务、对话、消息构建与解析、传输收发等能力；同时包含自研libsip子集用于关键方法的事务与对话管理。

```mermaid
graph TB
subgraph "GB28181业务层"
GB["CGB28181<br/>初始化/回调"]
SC["SipClient<br/>事件分发/注册/会话"]
end
subgraph "SIP协议栈"
EX["eXosip2/osip2<br/>底层SIP栈"]
LS["libsip<br/>UAC事务/对话/消息"]
end
GB --> SC
SC --> EX
SC --> LS
```

图表来源
- [gb28181.cpp:32-42](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.cpp#L32-L42)
- [SipClient.cpp:44-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L44-L135)

章节来源
- [gb28181.cpp:32-42](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.cpp#L32-L42)
- [SipClient.cpp:44-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L44-L135)

## 核心组件
- SipClient：SIP客户端主控制器，负责初始化、监听、注册/注销、心跳、事件分发、媒体发送与编码设置、订阅处理等。
- CGB28181：GB28181模块入口，负责读取配置、初始化SIP回调、与上层系统集成。
- libsip UAC：提供REGISTER/INVITE/ACK/BYE等方法的事务创建、重传、超时、对话匹配与清理。
- eXosip2/osip2：底层SIP栈，负责网络收发、认证、消息序列化/反序列化、事务调度。
- MediaSdp：定义GB28181 SDP媒体参数映射，支撑音视频编解码协商。

章节来源
- [SipClient.h:29-134](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.h#L29-L134)
- [gb28181.hpp:67-111](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.hpp#L67-L111)
- [sip-uac-register.c:6-30](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-register.c#L6-L30)
- [sip-uac-invite.c:6-42](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-invite.c#L6-L42)
- [sip-uac-ack.c:8-84](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-ack.c#L8-L84)
- [sip-uac-bye.c:18-37](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-bye.c#L18-L37)
- [MediaSdp.h:1-46](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L1-L46)

## 架构总览
SIP信令在GB28181中承担设备注册、会话控制与媒体通道建立的控制面职责。整体交互如下：

```mermaid
sequenceDiagram
participant App as "应用层(CGB28181)"
participant Client as "SipClient"
participant Stack as "eXosip2/osip2"
participant Libs as "libsip(UAC)"
participant Server as "GB平台"
App->>Client : 初始化/Start()
Client->>Stack : eXosip_init()/listen_addr()
Client->>Libs : 构建REGISTER(Expires)
Libs->>Stack : 发送REGISTER
Stack-->>Server : REGISTER
Server-->>Stack : 401/WWW-Authenticate
Stack-->>Client : on_registration_failure()
Client->>Libs : 添加认证信息/二次REGISTER
Libs->>Stack : 发送REGISTER(带Authorization)
Stack-->>Server : REGISTER
Server-->>Stack : 200 OK
Stack-->>Client : on_registration_success()
Client->>App : 上线回调/校时/心跳启动
```

图表来源
- [SipClient.cpp:58-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L58-L135)
- [SipClient.cpp:340-420](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L340-L420)
- [SipClient.cpp:422-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L422-L725)
- [sip-uac-register.c:6-30](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-register.c#L6-L30)

## 详细组件分析

### SipClient：SIP客户端控制器
- 生命周期
  - Init：保存客户端信息，构造本地Device对象，设置Agent。
  - Start：初始化eXosip上下文，监听TCP/UDP端口，自动探测对外IP，启动接收线程，进入注册流程。
  - Stop：停止注册重试、清空订阅、执行注销、关闭媒体播放资源、更新离线状态。
- 事件分发
  - on_message_new：根据方法类型分发给Register/Message/Info等处理器。
  - on_call_invite/on_call_answered：转发到Call处理器，完成INVITE应答与后续流程。
  - on_in_subscription_new：订阅事件处理。
- 注册与认证
  - 支持401/407挑战，使用MD5摘要或GB35114国密扩展（条件编译）。
  - 支持302重定向，动态更新Contact URI并重发REGISTER。
  - 退避重试：对不可恢复失败进行指数退避，避免注册风暴。
- 会话与媒体
  - SetCodec：按ChannelID和CallID更新媒体编码信息。
  - SendMedia：通过Channel或Session发送音视频RTP包。
- 心跳与保活
  - 注册成功后启动心跳线程，定期检测平台可达性。

```mermaid
classDiagram
class SipClient {
+Init(stInfo) bool
+Start() bool
+Stop() bool
+SendMedia(device, buf, len, isAudio) int
+SetCodec(device) int
+on_message_new(e) int
+on_registration_success(e) int
+on_registration_failure(e) int
+on_call_invite(e) int
+on_call_answered(e) int
-Register(bLogin) void
-LogoutAction() void
-ScheduleRegisterRetry(reason) void
-CancelRegisterRetry() void
}
```

图表来源
- [SipClient.h:29-294](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.h#L29-L294)
- [SipClient.cpp:44-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L44-L135)
- [SipClient.cpp:297-338](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L297-L338)
- [SipClient.cpp:340-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L340-L725)

章节来源
- [SipClient.h:29-294](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.h#L29-L294)
- [SipClient.cpp:44-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L44-L135)
- [SipClient.cpp:297-338](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L297-L338)
- [SipClient.cpp:340-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L340-L725)

### REGISTER注册流程与认证
- 首次REGISTER：携带Expires字段，由libsip创建事务并发送。
- 401/407挑战：
  - MD5摘要：调用eXosip_add_authentication_info后自动重发。
  - GB35114国密：条件编译下构建Authorization字段，若未启用则进入退避重试。
- 302重定向：解析Contact URI，移除旧注册项，重新构建并发送REGISTER。
- 成功：记录Expires，启动心跳与有效期刷新，更新在线状态。

```mermaid
flowchart TD
A["发起REGISTER"] --> B{"收到响应?"}
B --> |200 OK| C["注册成功<br/>启动心跳/有效期刷新"]
B --> |401/407| D["添加认证信息<br/>MD5或GB35114"]
D --> E["二次REGISTER"]
E --> F{"是否302重定向?"}
F --> |是| G["解析Contact URI<br/>更新目标地址"]
G --> E
F --> |否| H{"是否最终失败?"}
H --> |是| I["退避重试/标记离线"]
H --> |否| J["等待下一次挑战"]
```

图表来源
- [sip-uac-register.c:6-30](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-register.c#L6-L30)
- [SipClient.cpp:422-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L422-L725)
- [SipClient.cpp:340-420](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L340-L420)

章节来源
- [sip-uac-register.c:6-30](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-register.c#L6-L30)
- [SipClient.cpp:422-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L422-L725)
- [SipClient.cpp:340-420](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L340-L420)

### INVITE会话建立与ACK确认
- INVITE请求：由libsip创建事务，设置oninvite回调，携带SDP媒体描述。
- 2xx响应：SIP客户端生成ACK，遵循RFC3261规则：
  - ACK为独立事务（新branch），CSeq方法与序列号与INVITE一致。
  - Via头复用原INVITE的Via。
- 会话状态：通过dialog匹配callid/from.tag/to.tag，维护会话生命周期。

```mermaid
sequenceDiagram
participant UAC as "SipClient"
participant Libs as "libsip(UAC)"
participant Dialog as "Dialog"
participant Server as "GB平台"
UAC->>Libs : sip_uac_invite(to, from)
Libs->>Server : INVITE (SDP)
Server-->>Libs : 100 Trying
Server-->>Libs : 180 Ringing
Server-->>Libs : 200 OK (SDP)
Libs->>UAC : on_call_answered()
UAC->>Libs : sip_uac_ack(dialog, newtransaction=1)
Libs->>Server : ACK (独立事务)
Note over UAC,Server : 媒体通道建立(RTP/RTCP)
```

图表来源
- [sip-uac-invite.c:6-42](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-invite.c#L6-L42)
- [sip-uac-ack.c:8-84](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-ack.c#L8-L84)
- [sip-dialog.c:18-66](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/sip-dialog.c#L18-L66)
- [SipClient.cpp:780-791](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L780-L791)

章节来源
- [sip-uac-invite.c:6-42](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-invite.c#L6-L42)
- [sip-uac-ack.c:8-84](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-ack.c#L8-L84)
- [sip-dialog.c:18-66](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/sip-dialog.c#L18-L66)
- [SipClient.cpp:780-791](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L780-L791)

### BYE会话终止
- BYE请求：在已建立的dialog上发起，服务端返回200后删除dialog。
- 清理逻辑：libsip在2xx响应后调用sip_dialog_remove，释放会话资源。

```mermaid
sequenceDiagram
participant UAC as "SipClient"
participant Libs as "libsip(UAC)"
participant Dialog as "Dialog"
participant Server as "GB平台"
UAC->>Libs : sip_uac_bye(dialog)
Libs->>Server : BYE
Server-->>Libs : 200 OK
Libs->>Dialog : remove(dialog)
```

图表来源
- [sip-uac-bye.c:18-37](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-bye.c#L18-L37)
- [sip-dialog.c:125-131](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/sip-dialog.c#L125-L131)

章节来源
- [sip-uac-bye.c:18-37](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-bye.c#L18-L37)
- [sip-dialog.c:125-131](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/sip-dialog.c#L125-L131)

### SIP消息构建、解析与处理
- 消息结构：通过sip_message_create/init系列函数构建请求/响应，支持from/to/contact/via/route等头部。
- 载荷处理：HTTP解析器提取Content-Length与payload，供上层处理。
- 路由选择：根据Route/Set-Route与Request-URI决定下一跳。

```mermaid
flowchart TD
A["创建消息"] --> B["初始化头部/URI"]
B --> C["填充Body/Content-Type"]
C --> D["写入字节流"]
D --> E["选择下一跳URI"]
E --> F["传输层发送"]
```

图表来源
- [sip-message.h:92-111](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/include/sip-message.h#L92-L111)
- [sip-message.c:433-470](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/sip-message.c#L433-L470)

章节来源
- [sip-message.h:92-111](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/include/sip-message.h#L92-L111)
- [sip-message.c:433-470](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/sip-message.c#L433-L470)

### SDP媒体协商与编码设置
- MediaSdp：定义编码器代号、名称、时钟频率、声道数等映射，遵循GB/T 28181-2022附录G。
- SipClient.SetCodec：根据ChannelID与CallID更新通道与会话的编码信息，驱动媒体端适配。

章节来源
- [MediaSdp.h:1-46](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L1-L46)
- [SipClient.cpp:230-250](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L230-L250)

## 依赖关系分析
- SipClient依赖：
  - eXosip2/osip2：底层SIP栈，负责网络收发、认证、事务调度。
  - libsip：UAC事务与对话管理，提供REGISTER/INVITE/ACK/BYE方法。
  - 业务模块：CGB28181提供回调与配置。
- 内部耦合：
  - SipClient与Device/Channel：设备与通道模型，承载媒体与信令关联。
  - SipClient与SubscribeDeal/MsgDeal/CallDeal：事件处理器解耦不同业务域。

```mermaid
graph LR
GB["CGB28181"] --> SC["SipClient"]
SC --> EX["eXosip2/osip2"]
SC --> LS["libsip(UAC)"]
SC --> CH["Channel/Device"]
SC --> SUB["SubscribeDeal"]
SC --> MSG["MsgDeal"]
SC --> CALL["CallDeal"]
```

图表来源
- [gb28181.cpp:32-42](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.cpp#L32-L42)
- [SipClient.cpp:44-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L44-L135)

章节来源
- [gb28181.cpp:32-42](file://Hi3516/share/ipc_share/protocols/gb28181/gb28181.cpp#L32-L42)
- [SipClient.cpp:44-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L44-L135)

## 性能与可靠性
- 事务重传与超时
  - UDP不可靠传输：按T1指数退避重传，直至T2上限；TIMER_B超时触发408。
  - 可靠传输（TCP）：不重复重传，仅TIMER_B超时。
- 注册退避重试
  - 针对401/407挑战失败、网络超时等场景，采用指数退避，避免注册风暴。
- 会话与对话
  - dialog按callid/tag匹配，确保多路会话隔离；BYE后及时清理。
- 传输选择
  - 根据配置选择TCP/UDP监听，必要时启用rport/NAT穿透选项。

章节来源
- [sip-uac-transaction.c:20-28](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-transaction.c#L20-L28)
- [sip-uac-transaction.c:72-98](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-transaction.c#L72-L98)
- [sip-uac-transaction.c:154-169](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-transaction.c#L154-L169)
- [SipClient.cpp:58-135](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L58-L135)
- [SipClient.cpp:422-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L422-L725)

## 故障排查指南
- 注册失败
  - 检查401/407挑战字段是否有效，确认MD5或GB35114认证是否启用。
  - 观察是否出现302重定向，确认Contact URI解析与目标地址更新。
  - 查看退避重试日志，避免短时间内大量REGISTER导致平台拒绝。
- 会话建立失败
  - 核对INVITE/200 OK/ACK的CSeq与方法一致性。
  - 检查SDP媒体参数是否匹配，确认编码设置是否正确。
- 会话无法终止
  - 确认BYE请求是否发送，200 OK后dialog是否被清理。
- 网络问题
  - 检查TCP/UDP监听端口与NAT穿透配置。
  - 观察TIMER_A/TIMER_B行为，判断重传与超时是否符合预期。

章节来源
- [SipClient.cpp:422-725](file://Hi3516/share/ipc_share/protocols/gb28181/sip/network/SipClient.cpp#L422-L725)
- [sip-uac-ack.c:8-84](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-ack.c#L8-L84)
- [sip-uac-transaction.c:154-169](file://Hi3516/share/cam_share/data/osa_base/libmedia/libsip/src/uac/sip-uac-transaction.c#L154-L169)

## 结论
本SIP信令协议栈在GB28181框架下实现了完整的注册、会话控制与媒体协商能力。通过eXosip2/osip2与libsip的组合，提供了健壮的事务处理、对话管理与消息构建解析机制。结合退避重试、心跳保活与SDP媒体映射，满足GB28181设备的稳定接入与媒体互通需求。建议在扩展新功能时保持对RFC3261与GB/T 28181规范的严格遵循，并持续完善错误恢复与可观测性。

## 附录
- SIP扩展头域使用建议
  - Content-Type：在MESSAGE/INFO等消息中明确媒体类型（如application/xml、application/sdp）。
  - Content-Disposition：在MESSAGE中指定处理动作（如session;handling=require）。
  - Contact/Via/Routes：正确维护会话路由与NAT穿透。
- 调试方法
  - 开启SIP_DEBUG日志，捕获完整请求/响应报文。
  - 使用抓包工具验证Via/Branch/CSeq一致性。
  - 校验SDP媒体参数与设备编码能力匹配。