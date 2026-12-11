# SDP协商机制

<cite>
**本文引用的文件**   
- [MediaSdp.h](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h)
- [MediaSdp.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp)
- [CallEvent.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp)
- [MediaRtp.h](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaRtp.h)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与兼容性考量](#性能与兼容性考量)
8. [调试与排错指南](#调试与排错指南)
9. [结论](#结论)

## 简介
本文件面向GB/T 28181协议中的SDP（Session Description Protocol）协商机制，围绕代码实现给出结构化、可落地的技术文档。内容涵盖：
- SDP消息结构与语义：会话描述、媒体描述、属性字段
- 完整协商流程：offer/answer模型、能力协商、参数匹配规则
- 支持的媒体类型与编码：视频H.264/H.265、音频G.711/AAC等
- 网络传输协议：UDP/RTP/AVP与TCP/RTP/AVP
- SDP构建、解析与验证逻辑：语法检查、语义校验、兼容处理
- 示例、调试工具与常见问题解决方案

## 项目结构
本项目在IPC平台中实现了基于eXosip的SIP/SDP能力，并在GB28181场景下对SDP进行扩展解析与协商。关键路径如下：
- GB28181 SDP数据结构与接口定义：MediaSdp.h
- SDP解析与协商实现：MediaSdp.cpp
- SIP事件回调与SDP交互入口：CallEvent.cpp
- PS封装标识常量：MediaRtp.h

```mermaid
graph TB
subgraph "SIP/SDP层"
CE["CallEvent.cpp<br/>SIP事件回调"]
MS_H["MediaSdp.h<br/>数据结构与接口"]
MS_CPP["MediaSdp.cpp<br/>解析与协商实现"]
MR_H["MediaRtp.h<br/>PS编码标识"]
end
CE --> MS_CPP
MS_CPP --> MS_H
MS_CPP --> MR_H
```

图表来源
- [CallEvent.cpp:201-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L201-L392)
- [MediaSdp.h:18-389](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L18-L389)
- [MediaSdp.cpp:35-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L519)
- [MediaRtp.h:27-27](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaRtp.h#L27-L27)

章节来源
- [CallEvent.cpp:201-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L201-L392)
- [MediaSdp.h:18-389](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L18-L389)
- [MediaSdp.cpp:35-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L519)
- [MediaRtp.h:27-27](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaRtp.h#L27-L27)

## 核心组件
- SdpInfo_S：承载解析后的SDP信息，包括会话类型、时间范围、SSRC、音视频连接信息、rtpmap映射、下载速度等
- SdpNegotiate_S：本地用于生成Answer SDP的参数集合，包含ID、IP、端口、起止时间、音视频能力
- parseSdp()：将原始SDP字符串解析为SdpInfo_S
- negotiateSdp()/negotiateSdpaudio()：根据远端SdpInfo_S和本地SdpNegotiate_S生成Answer SDP

章节来源
- [MediaSdp.h:283-389](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L283-L389)
- [MediaSdp.cpp:35-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L519)

## 架构总览
SDP协商在SIP INVITE/200 OK流程中完成，具体步骤：
- 设备侧收到INVITE请求后，解析SDP体，提取会话类型、媒体能力、连接信息、SSRC等
- 根据会话类型（点播/回放/下载/对讲）决定上层行为（如开启发流、创建会话、读取录像）
- 构造本地SdpNegotiate_S，调用negotiateSdp()生成Answer SDP并返回200 OK

```mermaid
sequenceDiagram
participant Dev as "设备(本机)"
participant SIP as "SIP栈(eXosip)"
participant SDP as "SDP模块(MediaSdp)"
participant App as "业务层(CallEvent/Channel)"
Dev->>SIP : 接收INVITE(含SDP)
SIP->>App : on_proceeding/on_invite
App->>SDP : parseSdp(SDP文本)
SDP-->>App : SdpInfo_S
App->>App : 根据会话类型初始化资源/发流
App->>SDP : negotiateSdp(SdpInfo_S, SdpNegotiate_S)
SDP-->>App : Answer SDP文本
App->>SIP : 发送200 OK(含Answer SDP)
```

图表来源
- [CallEvent.cpp:201-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L201-L392)
- [MediaSdp.cpp:35-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L519)

## 详细组件分析

### SDP数据结构与枚举
- 会话类型：Play/Playback/Download/Talk/Broadcast
- 视频类型：MPEG4/H264/SVAC/3GP/H265
- 视频分辨率：QCIF/CIF/4CIF/D1/720P/1080PI/自定义
- 码率类型：CBR/VBR
- 音频类型：G711/G723/G729/G722/SVAC/AAC
- 音频码率/采样率：按GB28181定义的枚举值
- 连接信息：IP、端口、是否TCP、是否IPv6、TCP主动/被动、recvonly/sendonly
- rtpmap映射：payload type到编码器名称与时钟频率

```mermaid
classDiagram
class Map_S {
+int nPayloadType
+string strCodecName
+int nClockRate
+int nChannel
}
class VideoInfo_S {
+VideoType_E enType
+VideoResolution_E enResolution
+int nWidth
+int nHeight
+int nFrameRate
+int nBitRate
+VideoBitRateType_E enBitRateType
+int nPayload
}
class AudioInfo_S {
+AudioType_E enType
+AudioBit_E enBit
+AudioSampleRate_E enSampleRate
+int nPayload
}
class ConnectionInfo_S {
+bool bHaveConnection
+string strIP
+int nPort
+bool bIsTcp
+bool bIsIPV6
+bool bTcpActive
+bool bRecvOnly
}
class SdpInfo_S {
+string sdp
+string strSSRC
+VideoInfo_S stVideo
+AudioInfo_S stAudio
+ConnectionInfo_S stVideoConn
+ConnectionInfo_S stAudioConn
+map<int,Map_S> mapVideo
+map<int,Map_S> mapAudio
+Session_E enSessionType
+uint64_t nStartTime
+uint64_t nEndTime
+int nDownloadSpeed
+MediaType_E mediaType
}
class SdpNegotiate_S {
+string strID
+string strIP
+int nPort
+uint64_t nStartTime
+uint64_t nEndTime
+VideoInfo_S stVideo
+AudioInfo_S stAudio
}
SdpInfo_S --> VideoInfo_S
SdpInfo_S --> AudioInfo_S
SdpInfo_S --> ConnectionInfo_S
SdpInfo_S --> Map_S : "rtpmap"
SdpNegotiate_S --> VideoInfo_S
SdpNegotiate_S --> AudioInfo_S
```

图表来源
- [MediaSdp.h:18-389](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L18-L389)

章节来源
- [MediaSdp.h:46-346](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L46-L346)

### SDP解析流程（parseSdp）
- 首先解析GB28181特有字段：
  - y=：SSRC（十位）
  - f=：固定格式“v/编码/分辨率/帧率/码率类型/码率大小 a/编码/码率/采样率”
- 其次使用eXosip解析标准SDP：
  - s=：会话名称，映射到会话类型
  - t=：开始/结束时间（回放/下载）
  - m=video/audio：媒体行，解析payload列表、端口、协议（是否TCP）
  - c=IN IP4/IP6：连接地址
  - a=rtpmap：payload type到编码器名与时钟频率
  - a=setup:active/passive：TCP主动/被动
  - a=recvonly/sendonly：方向控制
  - a=downloadspeed：下载速度（回放/下载）
- 填充SdpInfo_S，包括mapVideo/mapAudio、连接信息、会话类型、时间范围、SSRC、下载速度等

```mermaid
flowchart TD
Start(["进入parseSdp"]) --> ParseGB["解析GB28181特有字段<br/>y= SSRC<br/>f= 音视频能力"]
ParseGB --> ParseStd["使用eXosip解析标准SDP<br/>s=/t=/m=/c=/a="]
ParseStd --> FillFields["填充SdpInfo_S<br/>会话类型/时间/SSRC/连接/rtpmap"]
FillFields --> End(["返回SdpInfo_S"])
```

图表来源
- [MediaSdp.cpp:35-349](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L349)

章节来源
- [MediaSdp.cpp:35-349](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L349)

### SDP协商流程（negotiateSdp/negotiateSdpaudio）
- 从远端SdpInfo_S中提取PS编码的payload type（通过rtpmap映射）
- 构造Answer SDP：
  - v=0 / o= / s=（会话名称）/ c=IN IP4 / t=起止时间
  - m=video或audio，端口与协议（UDP/RTP/AVP或TCP/RTP/AVP）
  - a=sendonly（仅发送）
  - a=setup:active/passive（依据远端TCP主动标记取反）
  - a=connection:new（新连接不复用）
  - a=rtpmap:<pt> <codec>/<clockrate>
  - y=<SSRC>
  - f=...（按本地SdpNegotiate_S填充音视频能力）
- 更新negInfo.stVideo.nPayload为协商后的payload type

```mermaid
flowchart TD
NStart(["进入negotiateSdp"]) --> FindPS["查找远端PS payload type"]
FindPS --> BuildHeader["构建SDP头<br/>v/o/s/c/t"]
BuildHeader --> BuildMedia["构建媒体行<br/>m=video/audio<br/>端口/协议(RTP/AVP或TCP/RTP/AVP)"]
BuildMedia --> SetAttrs["设置属性<br/>a=sendonly/a=setup/a=connection/new/a=rtpmap/y/f"]
SetAttrs --> UpdateNeg["更新negInfo.stVideo.nPayload"]
UpdateNeg --> NEnd(["返回Answer SDP"])
```

图表来源
- [MediaSdp.cpp:351-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L351-L519)
- [MediaSdp.cpp:522-727](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L522-L727)

章节来源
- [MediaSdp.cpp:351-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L351-L519)
- [MediaSdp.cpp:522-727](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L522-L727)

### SIP事件与SDP交互（CallEvent）
- 收到INVITE时：
  - 解析SDP体，调用parseSdp得到SdpInfo_S
  - 根据会话类型执行不同逻辑：
    - Play：通知上层开启发流，创建RTP/PS封装通道
    - Playback/Download：创建会话，上抛录制文件信息，必要时调整读取速度
  - 构造SdpNegotiate_S，调用negotiateSdp生成Answer SDP，返回200 OK
- 收到200 OK时：
  - 再次解析SDP体，获取远端最终能力（如SSRC），创建播放RTP通道

```mermaid
sequenceDiagram
participant SIP as "SIP栈"
participant CE as "CallEvent"
participant SDP as "MediaSdp"
participant CH as "Channel/StreamManager"
SIP->>CE : INVITE(含SDP)
CE->>SDP : parseSdp()
SDP-->>CE : SdpInfo_S
CE->>CH : 根据会话类型初始化/发流
CE->>SDP : negotiateSdp()
SDP-->>CE : Answer SDP
CE->>SIP : 200 OK(Answer SDP)
SIP->>CE : 200 OK(含SDP)
CE->>SDP : parseSdp()
SDP-->>CE : SdpInfo_S
CE->>CH : 创建播放RTP通道
```

图表来源
- [CallEvent.cpp:201-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L201-L392)
- [CallEvent.cpp:60-145](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L60-L145)

章节来源
- [CallEvent.cpp:60-145](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L60-L145)
- [CallEvent.cpp:201-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L201-L392)

## 依赖关系分析
- MediaSdp.cpp依赖：
  - eXosip库：用于解析标准SDP（sdp_message_*系列函数）
  - 日志库dlog：输出调试信息
  - SipUtils：字符串分割、安全数值转换等工具
  - MediaRtp.h：PS编码标识常量（RTPMAP_PS_CODEC）
- CallEvent.cpp依赖：
  - Channel/StreamManager：会话与流管理
  - CRtpServer：RTP服务状态管理

```mermaid
graph LR
MS_CPP["MediaSdp.cpp"] --> EXOSIP["eXosip(sdp_message_*)"]
MS_CPP --> DLOG["dlog日志"]
MS_CPP --> UTILS["SipUtils工具"]
MS_CPP --> MR_H["MediaRtp.h(RTPMAP_PS_CODEC)"]
CE_CPP["CallEvent.cpp"] --> CHANNEL["Channel/StreamManager"]
CE_CPP --> RTPSRV["CRtpServer"]
```

图表来源
- [MediaSdp.cpp:9-22](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L9-L22)
- [MediaRtp.h:27-27](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaRtp.h#L27-L27)
- [CallEvent.cpp:201-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L201-L392)

章节来源
- [MediaSdp.cpp:9-22](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L9-L22)
- [MediaRtp.h:27-27](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaRtp.h#L27-L27)
- [CallEvent.cpp:201-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L201-L392)

## 性能与兼容性考量
- 协议选择：
  - UDP/RTP/AVP：默认，低开销
  - TCP/RTP/AVP：当远端声明TCP时启用，需正确设置a=setup:active/passive
- 媒体封装：
  - 统一采用PS封装（RTPMAP_PS_CODEC），简化解码链路
- 兼容性：
  - 支持GB28181-2016与2022差异（如Talk会话兼容）
  - 对非规范SDP报文具备容错（eXosip解析不依赖返回值判断）
- 扩展性：
  - 通过枚举与映射结构可扩展新的编码与分辨率

[本节为通用指导，不直接分析具体文件]

## 调试与排错指南
- 常见错误与定位：
  - 未找到SDP数据：检查INVITE/200 OK是否携带SDP体
  - 通道不存在：核对URI username是否为有效Channel ID
  - 分配本地端口失败：检查端口占用与NAT策略
  - TCP连接问题：确认a=setup:active/passive与远端一致
- 调试建议：
  - 启用SIP_SDP_DEBUG宏以打印解析细节
  - 记录INVITE与200 OK的SDP全文，对比f=与a=rtpmap字段
  - 使用tcpdump/Wireshark抓包，观察RTP/RTCP流与TCP握手

章节来源
- [CallEvent.cpp:216-233](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L216-L233)
- [CallEvent.cpp:364-375](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L364-L375)
- [MediaSdp.cpp:24-24](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L24-L24)

## 结论
该实现以eXosip为基础，结合GB28181扩展字段，提供了完整的SDP解析与协商能力。通过统一的PS封装与严格的TCP模式控制，确保在不同网络环境下的稳定传输。建议在集成时重点关注：
- 会话类型与上层行为的对应关系
- TCP主动/被动模式的正确配置
- f=与a=rtpmap字段的完整性与一致性
- 日志与抓包辅助定位问题

[本节为总结性内容，不直接分析具体文件]