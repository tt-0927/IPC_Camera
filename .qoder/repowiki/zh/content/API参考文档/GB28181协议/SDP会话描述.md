# SDP会话描述

<cite>
**本文引用的文件**   
- [MediaSdp.h](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h)
- [MediaSdp.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp)
- [CallEvent.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp)
- [sdp.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/sdp.h)
- [sdp.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp.c)
- [sdp-a-rtpmap.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp-a-rtpmap.c)
- [sdp-a-fmtp.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp-a-fmtp.c)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与兼容性建议](#性能与兼容性建议)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)

## 简介
本文件面向IPC_Camera项目的GB28181 SDP（会话描述协议）实现，系统性说明SDP消息结构与字段定义、媒体类型配置（视频H.264/H.265、音频G.711/AAC等）、网络地址与端口配置、RTP载荷类型映射、offer/answer协商流程、私有扩展字段以及优化与兼容性处理建议。文档以代码为依据，结合工程中的解析与协商逻辑进行阐述，帮助开发者快速理解并正确使用SDP能力。

## 项目结构
本项目在GB28181协议栈中实现了SDP的解析与协商：
- 数据结构与接口定义位于 MediaSdp.h
- 解析与协商逻辑位于 MediaSdp.cpp
- 事件层调用解析与协商生成应答SDP，位于 CallEvent.cpp
- 通用SDP解析库提供基础能力，位于 sdp.h / sdp.c
- a=rtpmap 与 a=fmtp 属性解析工具位于 sdp-a-rtpmap.c / sdp-a-fmtp.c

```mermaid
graph TB
subgraph "GB28181 SDP模块"
MS_H["MediaSdp.h<br/>数据结构与接口"]
MS_CPP["MediaSdp.cpp<br/>解析与协商实现"]
CE_CPP["CallEvent.cpp<br/>事件层调用"]
end
subgraph "通用SDP解析库"
SDP_H["sdp.h<br/>API声明"]
SDP_C["sdp.c<br/>RFC4566解析"]
RTPMAP["sdp-a-rtpmap.c<br/>a=rtpmap解析"]
FMTP["sdp-a-fmtp.c<br/>a=fmtp解析(H264/H265/MPEG4)"]
end
CE_CPP --> MS_CPP
MS_CPP --> MS_H
MS_CPP --> SDP_C
MS_CPP --> RTPMAP
MS_CPP --> FMTP
```

**图表来源** 
- [MediaSdp.h:1-389](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L1-L389)
- [MediaSdp.cpp:35-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L519)
- [CallEvent.cpp:596-615](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L596-L615)
- [sdp.h:1-101](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/sdp.h#L1-L101)
- [sdp.c:272-570](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp.c#L272-L570)
- [sdp-a-rtpmap.c:1-91](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp-a-rtpmap.c#L1-L91)
- [sdp-a-fmtp.c:14-303](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp-a-fmtp.c#L14-L303)

**章节来源**
- [MediaSdp.h:1-389](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L1-L389)
- [MediaSdp.cpp:35-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L519)
- [CallEvent.cpp:596-615](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L596-L615)
- [sdp.h:1-101](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/sdp.h#L1-L101)
- [sdp.c:272-570](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp.c#L272-L570)
- [sdp-a-rtpmap.c:1-91](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp-a-rtpmap.c#L1-L91)
- [sdp-a-fmtp.c:14-303](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp-a-fmtp.c#L14-L303)

## 核心组件
- SdpInfo_S：封装解析后的SDP信息，包括原始报文、SSRC、音视频编码参数、连接信息、rtpmap映射、会话类型、回放时间、下载速度、媒体类型等。
- Map_S：记录单个RTP载荷类型的编码器名称、时钟频率、通道数等。
- VideoInfo_S / AudioInfo_S：分别描述视频与音频的编码格式、分辨率、帧率、码率、采样率等。
- ConnectionInfo_S：描述媒体连接的IP、端口、TCP/UDP、IPv6、主动/被动模式、收发方向等。
- SdpNegotiate_S：用于构造Answer SDP的本地协商参数（ID、IP、端口、起止时间、音视频参数）。

关键接口：
- parseSdp：解析远端SDP为SdpInfo_S。
- negotiateSdp：根据远端SDP和本地协商参数生成Answer SDP。

**章节来源**
- [MediaSdp.h:19-346](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L19-L346)
- [MediaSdp.cpp:35-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L519)

## 架构总览
SDP在GB28181中的工作流如下：
- 设备收到INVITE请求后，事件层从SIP消息体提取SDP，调用parseSdp解析。
- 解析结果包含会话类型、媒体类型、连接信息、rtpmap映射、私有字段y/f等。
- 事件层填充本地协商参数（strID、strIP、nPort、音视频参数），调用negotiateSdp生成Answer SDP。
- Answer SDP通过SIP响应返回给对端，完成offer/answer协商。

```mermaid
sequenceDiagram
participant Client as "对端(平台)"
participant SIP as "SIP事件层(CallEvent)"
participant SDP as "SDP解析/协商(MediaSdp)"
participant Parser as "通用SDP解析(sdp.c/rtpmap/fmtp)"
Client->>SIP : INVITE + SDP(Offer)
SIP->>SDP : parseSdp(SDP)
SDP->>Parser : 解析v/o/s/c/t/m/a/y/f等
Parser-->>SDP : 结构化数据(SdpInfo_S)
SDP-->>SIP : SdpInfo_S
SIP->>SDP : negotiateSdp(SdpInfo_S, 本地协商参数)
SDP-->>SIP : Answer SDP
SIP-->>Client : 200 OK + SDP(Answer)
```

**图表来源** 
- [CallEvent.cpp:596-615](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L596-L615)
- [MediaSdp.cpp:35-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L519)
- [sdp.c:272-570](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp.c#L272-L570)
- [sdp-a-rtpmap.c:1-91](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp-a-rtpmap.c#L1-L91)
- [sdp-a-fmtp.c:14-303](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp-a-fmtp.c#L14-L303)

## 详细组件分析

### SDP字段与数据结构
- v=：协议版本，固定为0。
- o=：会话发起者信息，包含用户名、会话ID、会话版本、网络类型(IN)、地址类型(IP4/IP6)、单播地址。
- s=：会话名称，用于区分会话类型（Play/Playback/Download/Talk）。
- c=IN IP4：会话级或媒体级连接信息，包含网络类型、地址类型和地址。
- t=：会话起止时间（NTP时间戳），回放场景使用。
- m=：媒体描述行，指定媒体类型(video/audio)、端口、传输协议(RTP/AVP或TCP/RTP/AVP)、载荷类型列表。
- a=：属性行，常见包括：
  - a=rtpmap：<payload type> <encoding name>/<clock rate>[/<encoding parameters>]
  - a=fmtp：<format> <format specific parameters>
  - a=sendonly/receiveonly/setup/connection等控制属性。
- y=：GB28181私有字段，携带十位SSRC。
- f=：GB28181私有字段，承载音视频编码参数（如视频编码格式、分辨率、帧率、码率类型与大小；音频编码格式、码率、采样率）。

数据结构对应：
- SdpInfo_S.sdp：原始SDP文本。
- SdpInfo_S.strSSRC：来自y=字段的SSRC。
- SdpInfo_S.stVideo/stAudio：来自f=字段的音视频参数。
- SdpInfo_S.stVideoConn/stAudioConn：来自m=/c=及a=属性的连接与控制信息。
- SdpInfo_S.mapVideo/mapAudio：来自a=rtpmap的载荷类型到编码器信息的映射。
- SdpInfo_S.enSessionType：由s=字段推导的会话类型。
- SdpInfo_S.nStartTime/nEndTime：t=字段的时间范围。
- SdpInfo_S.mediaType：当前媒体类型（视频或音频）。

**章节来源**
- [MediaSdp.h:46-346](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L46-L346)
- [MediaSdp.cpp:35-349](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L349)
- [sdp.h:10-101](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/sdp.h#L10-L101)
- [sdp.c:272-570](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp.c#L272-L570)

### 媒体类型与编码参数
- 视频编码：支持MPEG4、H.264、SVAC、3GP、H.265等枚举类型；分辨率支持QCIF/CIF/4CIF/D1/720P/1080PI及自定义宽高；码率类型支持CBR/VBR；同时记录帧率与码率大小。
- 音频编码：支持G.711/G.723/G.729/G.722/SVAC/AAC等枚举类型；码率与采样率采用专用枚举表示。
- f=字段解析：将“v/编码格式/分辨率/帧率/码率类型/码率大小”与“a/编码格式/码率大小/采样率”分别解析为VideoInfo_S与AudioInfo_S。

注意：
- 当分辨率为VR_OTHER时，需从字符串中解析宽高。
- 码率单位在注释中标注为kb/s，采样率单位为kHz。

**章节来源**
- [MediaSdp.h:57-244](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L57-L244)
- [MediaSdp.cpp:729-848](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L729-L848)

### 网络地址与端口配置
- c=IN IP4：会话级或媒体级连接信息，解析得到网络类型、地址类型与地址。
- m=video/audio：媒体端口与传输协议（RTP/AVP或TCP/RTP/AVP）。
- ConnectionInfo_S：封装IP、端口、是否TCP、是否IPv6、TCP主动/被动、接收/发送方向等。
- 协商Answer时，根据远端是否TCP决定m=行的传输协议前缀；若远端设置setup:active，则Answer设置为setup:passive，否则设置为setup:active。

**章节来源**
- [MediaSdp.h:246-281](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L246-L281)
- [MediaSdp.cpp:192-249](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L192-L249)
- [MediaSdp.cpp:411-436](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L411-L436)

### RTP载荷类型映射表
- a=rtpmap：将载荷类型号与编码器名称、时钟频率关联。
- 工程中维护mapVideo/mapAudio，键为payload type，值为Map_S（包含编码器名称、时钟频率、通道数）。
- 解析顺序遵循m=行中payload优先级，先占位再更新rtpmap匹配项。

示例映射（依据工程枚举与注释）：
- H.264：通常使用payload类型（例如98），编码器名称H264，时钟频率90000。
- H.265：通常使用payload类型（例如98），编码器名称H265，时钟频率90000。
- G.711：payload类型8，编码器名称PCMU/PCMA，时钟频率8000。
- AAC：payload类型通常为96/97/98等，编码器名称MP4A-LATM或MPEG4-GENERIC，时钟频率8000/44100/48000等。

注意：
- 具体payload类型可能因设备与平台而异，应以远端SDP的a=rtpmap为准。
- 工程中优先选择PS封装格式的payload类型进行协商。

**章节来源**
- [MediaSdp.h:19-44](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.h#L19-L44)
- [MediaSdp.cpp:174-249](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L174-L249)
- [sdp-a-rtpmap.c:1-91](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp-a-rtpmap.c#L1-L91)

### Offer/Answer协商流程
- 解析阶段：parseSdp读取远端SDP，填充SdpInfo_S，包括会话类型、媒体类型、连接信息、rtpmap映射、私有字段y/f等。
- 协商阶段：negotiateSdp根据远端SDP和本地SdpNegotiate_S构造Answer SDP：
  - v=0
  - o=<本地ID> 25 25 IN IP4 <本地IP>
  - s=Play/Playback/Download/Talk（依据远端会话类型）
  - c=IN IP4 <本地IP>
  - t=<开始时间> <结束时间>（回放场景）
  - m=video/audio <端口> RTP/AVP或TCP/RTP/AVP <选定的payload>
  - a=sendonly
  - a=setup:active/passive（依据远端setup）
  - a=connection:new
  - a=rtpmap:<payload> <codec>/<clockrate>
  - y=<远端SSRC>
  - f=v/...;a/...（按本地协商参数填充）

```mermaid
flowchart TD
Start(["开始"]) --> Parse["解析远端SDP<br/>parseSdp()"]
Parse --> FillLocal["填充本地协商参数<br/>SdpNegotiate_S"]
FillLocal --> BuildAnswer["构建Answer SDP<br/>negotiateSdp()"]
BuildAnswer --> CheckTCP{"远端是否TCP?"}
CheckTCP --> |是| UseTCP["m=行使用TCP/RTP/AVP"]
CheckTCP --> |否| UseUDP["m=行使用RTP/AVP"]
UseTCP --> SetupCheck{"远端setup:active?"}
UseUDP --> SetupCheck
SetupCheck --> |是| SetPassive["Answer设置setup:passive"]
SetupCheck --> |否| SetActive["Answer设置setup:active"]
SetPassive --> AddRtpmap["添加a=rtpmap"]
SetActive --> AddRtpmap
AddRtpmap --> AddYF["添加y=与f="]
AddYF --> End(["结束"])
```

**图表来源** 
- [MediaSdp.cpp:351-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L351-L519)

**章节来源**
- [MediaSdp.cpp:351-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L351-L519)

### 私有扩展字段
- y=：GB28181私有字段，携带十位SSRC，用于媒体流标识。
- f=：GB28181私有字段，承载音视频编码参数，格式为“v/编码格式/分辨率/帧率/码率类型/码率大小a/编码格式/码率大小/采样率”。
- downloadspeed：a=属性中的私有扩展，用于指示下载速度。

使用方法：
- 解析时从SDP中提取y=与f=内容，填充至SdpInfo_S.strSSRC、stVideo、stAudio。
- 协商时根据本地策略填充f=字段，确保对端能正确解码。

**章节来源**
- [MediaSdp.cpp:44-117](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L44-L117)
- [MediaSdp.cpp:442-516](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L442-L516)

## 依赖关系分析
- MediaSdp.cpp依赖：
  - MediaSdp.h：数据结构与接口。
  - eXosip相关函数：解析SDP消息树（o/s/t/m/c/a等）。
  - 通用SDP解析库：sdp.c提供RFC4566解析；sdp-a-rtpmap.c解析a=rtpmap；sdp-a-fmtp.c解析a=fmtp（H264/H265/MPEG4）。
- CallEvent.cpp依赖：
  - MediaSdp.cpp：调用parseSdp与negotiateSdp。
  - SIP事件框架：获取SIP请求体与发送响应。

```mermaid
graph LR
CE["CallEvent.cpp"] --> MS["MediaSdp.cpp"]
MS --> MH["MediaSdp.h"]
MS --> SC["sdp.c"]
MS --> RM["sdp-a-rtpmap.c"]
MS --> FT["sdp-a-fmtp.c"]
```

**图表来源** 
- [CallEvent.cpp:596-615](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L596-L615)
- [MediaSdp.cpp:35-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L519)
- [sdp.c:272-570](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp.c#L272-L570)
- [sdp-a-rtpmap.c:1-91](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp-a-rtpmap.c#L1-L91)
- [sdp-a-fmtp.c:14-303](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/source/sdp-a-fmtp.c#L14-L303)

**章节来源**
- [CallEvent.cpp:596-615](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/CallEvent.cpp#L596-L615)
- [MediaSdp.cpp:35-519](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L35-L519)

## 性能与兼容性建议
- 媒体流参数优化：
  - 视频：合理设置分辨率、帧率与码率类型（CBR/VBR），在高带宽环境下可提升清晰度，低带宽环境建议降低帧率或切换为CBR以提升稳定性。
  - 音频：根据网络状况选择合适的采样率与码率，G.711适合语音清晰但占用带宽较高，AAC在相同质量下更节省带宽。
- 兼容性处理：
  - 对远端SDP不规范的情况，解析器应容错处理（例如忽略缺失字段或使用默认值）。
  - TCP传输时务必正确处理setup属性（active/passive）与connection:new，避免连接复用导致播放异常。
  - payload类型协商优先选择双方共同支持的编码器，工程中优先PS封装格式以确保兼容。
- 私有字段：
  - y=与f=字段需严格遵循GB28181规范，确保对端能正确解析与解码。
  - downloadspeed等私有属性应在必要时使用，避免影响标准兼容性。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 无法建立媒体连接：
  - 检查m=行端口与c=地址是否正确。
  - 确认TCP模式下setup属性是否匹配（远端active则本地passive）。
- 解码失败：
  - 核对a=rtpmap与a=fmtp参数是否与编码器能力一致。
  - 检查f=字段中的编码格式、分辨率、帧率、码率是否与设备能力匹配。
- SSRC不一致：
  - 确认y=字段是否正确传递，确保媒体流标识一致。
- 回放时间错误：
  - 检查t=字段是否为NTP时间戳，并进行正确的转换。

**章节来源**
- [MediaSdp.cpp:192-249](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L192-L249)
- [MediaSdp.cpp:411-516](file://Hi3516/share/ipc_share/protocols/gb28181/sip/media/MediaSdp.cpp#L411-L516)

## 结论
本项目在GB28181协议栈中实现了完整的SDP解析与协商能力，涵盖v/o/s/c/t/m/a等核心字段，支持H.264/H.265与G.711/AAC等编码格式，并提供私有扩展字段y=与f=以满足GB28181要求。通过parseSdp与negotiateSdp两个核心接口，系统能够稳健地完成offer/answer协商，适配UDP/TCP传输与不同媒体类型。建议在部署时关注媒体参数优化与兼容性处理，确保在不同网络环境与设备间稳定运行。

[本节为总结性内容，不直接分析具体文件]