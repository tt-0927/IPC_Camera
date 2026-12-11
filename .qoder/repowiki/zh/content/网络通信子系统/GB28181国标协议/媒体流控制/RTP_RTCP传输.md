# RTP/RTCP传输

<cite>
**本文引用的文件**   
- [rtp-header.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-header.h)
- [rtcp-header.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtcp-header.h)
- [rtp-packet.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-packet.h)
- [rtp-member.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-member.h)
- [rtp-util.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-util.h)
- [rtp-h264-pack.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c)
- [rtp-h265-pack.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c)
- [MediaRtp.h](file://Hi3516/share/cam_share/protocols/gb28181/sip/media/MediaRtp.h)
- [RtpServer.h](file://Hi3516/share/cam_share/protocols/gb28181/sip/RtpServer.h)
- [mk_rtp_server.h](file://Hi3516/ipc_platform/lib/ZLMediaKit/include/mk_rtp_server.h)
- [rtcp.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp.c)
- [rtcp-rr.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp-rr.c)
- [RTCP.cpp](file://Hi3516/share/cam_share/media/live555/liveMedia/RTCP.cpp)
- [rtpdec.c](file://Hi3516/share/cam_share/src_mod/ffmpeg4.3/libavformat/rtpdec.c)
</cite>

## 目录
1. [引言](#引言)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与网络适应性](#性能与网络适应性)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录](#附录)

## 引言
本技术文档围绕GB28181协议下的RTP/RTCP传输机制，结合仓库中ZLMediaKit、librtp、Live555与FFmpeg等实现，系统阐述：
- RTP数据包的封装格式、头部字段、负载类型标识与时戳计算；
- RTCP控制报文（SR/RR、SDES/CNAME）及丢包统计；
- RTP序列号管理、时间戳同步与乱序重组；
- 网络适应性调整（带宽估计、抖动缓冲、丢包重传策略）；
- 音视频同步（PTS/DTS处理、时钟域转换）；
- 性能监控指标、网络质量评估与优化调优方法；
- 防火墙穿透与NAT适配方案。

## 项目结构
本项目在IPC平台侧通过ZLMediaKit提供GB28181 RTP服务器能力，并在共享库层使用自研librtp进行RTP/RTCP编解码与成员状态维护，同时集成Live555与FFmpeg的RTCP/SDES逻辑用于测试与参考实现。

```mermaid
graph TB
subgraph "应用层"
GB["GB28181 业务模块"]
end
subgraph "媒体服务层"
ZLM["ZLMediaKit<br/>mk_rtp_server.h"]
RtpSrv["RtpServer.h"]
end
subgraph "RTP/RTCP核心"
LRTP["librtp<br/>rtp-header.h / rtcp-header.h"]
H264["H.264 打包 rtp-h264-pack.c"]
H265["H.265 打包 rtp-h265-pack.c"]
RR["RR解析 rtcp-rr.c"]
end
subgraph "第三方参考"
L555["Live555 RTCP.cpp"]
FFM["FFmpeg rtpdec.c"]
end
GB --> RtpSrv
RtpSrv --> ZLM
ZLM --> LRTP
LRTP --> H264
LRTP --> H265
LRTP --> RR
LRTP -.-> L555
LRTP -.-> FFM
```

图表来源
- [mk_rtp_server.h:17-34](file://Hi3516/ipc_platform/lib/ZLMediaKit/include/mk_rtp_server.h#L17-L34)
- [RtpServer.h:96-111](file://Hi3516/share/cam_share/protocols/gb28181/sip/RtpServer.h#L96-L111)
- [rtp-header.h:8-19](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-header.h#L8-L19)
- [rtcp-header.h:28-61](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtcp-header.h#L28-L61)
- [rtp-h264-pack.c:44-58](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L44-L58)
- [rtp-h265-pack.c:28-42](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L28-L42)
- [rtcp-rr.c:6-44](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp-rr.c#L6-L44)
- [RTCP.cpp:1131-1170](file://Hi3516/share/cam_share/media/live555/liveMedia/RTCP.cpp#L1131-L1170)
- [rtpdec.c:362-400](file://Hi3516/share/cam_share/src_mod/ffmpeg4.3/libavformat/rtpdec.c#L362-L400)

章节来源
- [mk_rtp_server.h:17-34](file://Hi3516/ipc_platform/lib/ZLMediaKit/include/mk_rtp_server.h#L17-L34)
- [RtpServer.h:96-111](file://Hi3516/share/cam_share/protocols/gb28181/sip/RtpServer.h#L96-L111)

## 核心组件
- RTP头部与数据包结构：定义版本、填充、扩展、CSRC、标记位、负载类型、序列号、时间戳、SSRC等字段，并提供序列化/反序列化接口。
- RTCP头部与控制报文：包括SR（发送端报告）、RR（接收端报告）、SDES（源描述，含CNAME）等结构体与常量。
- 编码打包器：H.264/H.265的RTP载荷打包，支持单NALU与FU分片，遵循RFC6184/RFC7798，统一使用90kHz时钟。
- 成员状态与序列号管理：维护每个SSRC的序列号、时间戳、抖动、丢包统计等。
- GB28181 RTP服务器：基于ZLMediaKit创建RTP服务器，支持UDP/TCP模式与流ID绑定。

章节来源
- [rtp-header.h:8-19](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-header.h#L8-L19)
- [rtp-packet.h:8-17](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-packet.h#L8-L17)
- [rtcp-header.h:28-61](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtcp-header.h#L28-L61)
- [rtp-h264-pack.c:44-58](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L44-L58)
- [rtp-h265-pack.c:28-42](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L28-L42)
- [rtp-member.h:10-35](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-member.h#L10-L35)
- [mk_rtp_server.h:17-34](file://Hi3516/ipc_platform/lib/ZLMediaKit/include/mk_rtp_server.h#L17-L34)

## 架构总览
下图展示从编码器到RTP/RTCP封装、再到GB28181服务器的整体流程。

```mermaid
sequenceDiagram
participant Enc as "视频编码器(H.264/H.265)"
participant Pack as "RTP打包器(rtp-h26x-pack.c)"
participant Lib as "librtp(rtp-header/rtcp-header)"
participant Srv as "RtpServer/ZLMediaKit"
participant Net as "网络(UDP/TCP)"
Enc->>Pack : 输入NALU + PTS(90kHz)
Pack->>Lib : 设置PT/Seq/Timestamp/SSRC
Lib-->>Pack : 序列化RTP头
Pack-->>Srv : 回调packet(data,len,ts,flags)
Srv->>Net : 发送RTP/RTCP(SR/RR/SDES)
```

图表来源
- [rtp-h264-pack.c:178-214](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L178-L214)
- [rtp-h265-pack.c:156-189](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L156-L189)
- [rtp-packet.h:20-23](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-packet.h#L20-L23)
- [mk_rtp_server.h:17-34](file://Hi3516/ipc_platform/lib/ZLMediaKit/include/mk_rtp_server.h#L17-L34)

## 详细组件分析

### RTP头部与数据包封装
- 头部字段：版本(v)、填充(p)、扩展(x)、CSRC计数(cc)、标记位(m)、负载类型(pt)、序列号(seq)、时间戳(timestamp)、同步源(ssrc)。
- 固定头部长度12字节，支持可选CSRC列表、扩展头与负载数据。
- 提供序列化/反序列化函数，便于跨平台网络字节序处理。

```mermaid
classDiagram
class RTPHeader {
+uint v
+uint p
+uint x
+uint cc
+uint m
+uint pt
+uint seq
+uint timestamp
+uint ssrc
}
class RTPPacket {
+RTPHeader rtp
+uint csrc[16]
+void* extension
+uint extlen
+const void* payload
+int payloadlen
}
RTPPacket --> RTPHeader : "包含"
```

图表来源
- [rtp-header.h:8-19](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-header.h#L8-L19)
- [rtp-packet.h:8-17](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-packet.h#L8-L17)

章节来源
- [rtp-header.h:8-19](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-header.h#L8-L19)
- [rtp-packet.h:8-17](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-packet.h#L8-L17)
- [rtp-util.h:37-46](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-util.h#L37-L46)

### RTCP控制报文（SR/RR/SDES）
- SR（发送端报告）：包含SSRC、NTP时间戳、RTP时间戳、发送包数与字节数。
- RR（接收端报告）：包含SSRC与多个报告块（丢包率、累计丢包、扩展最高序列号、抖动、上次SR时间、延迟）。
- SDES（源描述）：支持CNAME等项，用于会话标识。

```mermaid
flowchart TD
Start(["收到RTCP"]) --> Type{"类型?"}
Type --> |SR| ParseSR["解析SR: SSRC/NTP/RTP时间/包数/字节数"]
Type --> |RR| ParseRR["解析RR: SSRC+ReportBlock(s)"]
Type --> |SDES| ParseSDES["解析SDES: CNAME等项"]
ParseSR --> UpdateStats["更新发送端统计"]
ParseRR --> UpdateLoss["更新丢包/抖动/LSR/DLSR"]
ParseSDES --> BindCNAME["绑定CNAME标识"]
UpdateStats --> End(["结束"])
UpdateLoss --> End
BindCNAME --> End
```

图表来源
- [rtcp-header.h:28-61](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtcp-header.h#L28-L61)
- [rtcp-rr.c:6-44](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp-rr.c#L6-L44)
- [RTCP.cpp:1131-1170](file://Hi3516/share/cam_share/media/live555/liveMedia/RTCP.cpp#L1131-L1170)
- [rtpdec.c:362-400](file://Hi3516/share/cam_share/src_mod/ffmpeg4.3/libavformat/rtpdec.c#L362-L400)

章节来源
- [rtcp-header.h:28-61](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtcp-header.h#L28-L61)
- [rtcp-rr.c:6-44](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp-rr.c#L6-L44)
- [RTCP.cpp:1131-1170](file://Hi3516/share/cam_share/media/live555/liveMedia/RTCP.cpp#L1131-L1170)
- [rtpdec.c:362-400](file://Hi3516/share/cam_share/src_mod/ffmpeg4.3/libavformat/rtpdec.c#L362-L400)

### H.264/H.265 RTP打包与分片
- H.264：遵循RFC6184，支持单NALU与FU-A分片；VCL NALU设置标记位；时间戳为采样时间，时钟90kHz。
- H.265：遵循RFC7798，同样采用FU-A分片与90kHz时钟。
- 根据MTU限制选择单包或分片，按顺序递增序列号。

```mermaid
flowchart TD
In(["输入NALU + PTS"]) --> CheckSize{"是否超过MTU?"}
CheckSize --> |否| Single["单NALU封装"]
CheckSize --> |是| FU["FU-A分片封装"]
Single --> SetM["设置标记位(M)"]
FU --> SetMFU["设置FU标志(Start/End)"]
SetM --> Serialize["序列化RTP头"]
SetMFU --> Serialize
Serialize --> Send["回调发送(packet)"]
```

图表来源
- [rtp-h264-pack.c:89-113](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L89-L113)
- [rtp-h264-pack.c:115-176](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L115-L176)
- [rtp-h265-pack.c:73-99](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L73-L99)
- [rtp-h265-pack.c:101-154](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L101-L154)

章节来源
- [rtp-h264-pack.c:178-214](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L178-L214)
- [rtp-h265-pack.c:156-189](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L156-L189)

### GB28181 RTP服务器与RTP推流
- ZLMediaKit提供mk_rtp_server_create接口，支持端口监听、TCP模式与流ID绑定。
- RtpServer对外暴露sendVideoData接口，将视频帧送入GB28181路径。

```mermaid
sequenceDiagram
participant App as "应用层"
participant RS as "RtpServer"
participant ZK as "ZLMediaKit mk_rtp_server"
participant Net as "网络"
App->>RS : sendVideoData(frame)
RS->>ZK : 创建RTP服务器(port/tcp_mode/stream_id)
ZK->>Net : 监听/连接并收发RTP/RTCP
```

图表来源
- [RtpServer.h:96-111](file://Hi3516/share/cam_share/protocols/gb28181/sip/RtpServer.h#L96-L111)
- [mk_rtp_server.h:17-34](file://Hi3516/ipc_platform/lib/ZLMediaKit/include/mk_rtp_server.h#L17-L34)

章节来源
- [RtpServer.h:96-111](file://Hi3516/share/cam_share/protocols/gb28181/sip/RtpServer.h#L96-L111)
- [mk_rtp_server.h:17-34](file://Hi3516/ipc_platform/lib/ZLMediaKit/include/mk_rtp_server.h#L17-L34)

### RTP序列号管理与乱序重组
- 初始化probation阶段，连续正确序列后进入正常跟踪。
- 检测回绕、大跳变、重复/乱序，维护cycles与bad_seq以恢复稳定序列基线。
- 结合jitter与丢包统计，辅助下游缓冲与重排。

```mermaid
flowchart TD
Init(["初始化probation"]) --> Prob{"连续正确?"}
Prob --> |是| Normal["进入正常跟踪"]
Prob --> |否| ResetProb["重置probation"]
Normal --> Delta{"delta < DROPOUT?"}
Delta --> |是| Wrap{"seq < last_seq?"}
Wrap --> |是| IncCycle["cycles += 2^16"]
Wrap --> |否| UpdateSeq["更新last_seq"]
Delta --> |否| LargeJump{"大跳变"}
LargeJump --> BadSeq["记录bad_seq或重置"]
IncCycle --> UpdateSeq
UpdateSeq --> End(["完成"])
ResetProb --> End
BadSeq --> End
```

图表来源
- [rtcp.c:8-75](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp.c#L8-L75)
- [rtp-member.h:6-8](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-member.h#L6-L8)

章节来源
- [rtcp.c:8-75](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp.c#L8-L75)
- [rtp-member.h:10-35](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-member.h#L10-L35)

### 音视频同步与时间戳处理
- 视频：RTP时间戳设置为内容采样时间，统一使用90kHz时钟（H.264/H.265打包器均如此）。
- 音频：GB28181附录C定义了多种音频编码的RTP映射（如PCMA/G729/AAC等），采样率通常为8kHz（具体依编码而定）。
- 时钟域转换：上层PTS（如编码器输出）需转换为RTP时间戳（乘以相应时钟频率），保证音视频对齐。

章节来源
- [rtp-h264-pack.c:185-186](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L185-L186)
- [rtp-h265-pack.c:163-164](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L163-L164)
- [MediaRtp.h:20-59](file://Hi3516/share/cam_share/protocols/gb28181/sip/media/MediaRtp.h#L20-L59)

### 丢包统计与网络质量评估
- RR报告块提供fraction（瞬时丢包率）、cumulative（累计丢包数）、exthsn（扩展最高序列号）、jitter（抖动）、lsr/dlsr（往返时延估算）。
- Live555与FFmpeg参考实现展示了如何构造RR与SDES（CNAME），以及计算DLSR。

章节来源
- [rtcp-header.h:52-61](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtcp-header.h#L52-L61)
- [rtcp-rr.c:30-43](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp-rr.c#L30-L43)
- [RTCP.cpp:1131-1170](file://Hi3516/share/cam_share/media/live555/liveMedia/RTCP.cpp#L1131-L1170)
- [rtpdec.c:362-400](file://Hi3516/share/cam_share/src_mod/ffmpeg4.3/libavformat/rtpdec.c#L362-L400)

## 依赖关系分析
- librtp内部：rtp-header/rtcp-header定义基础结构；rtp-packet提供序列化；rtp-member维护成员状态；payload子模块实现H.264/H.265打包。
- 上层集成：ZLMediaKit提供RTP服务器能力；RtpServer作为GB28181适配层；Live555/FFmpeg提供参考实现。

```mermaid
graph LR
Header["rtp-header.h"] --> Packet["rtp-packet.h"]
RTCPHeader["rtcp-header.h"] --> RR["rtcp-rr.c"]
Member["rtp-member.h"] --> Seq["rtcp.c"]
PayloadH264["rtp-h264-pack.c"] --> Packet
PayloadH265["rtp-h265-pack.c"] --> Packet
ZLM["mk_rtp_server.h"] --> RtpSrv["RtpServer.h"]
```

图表来源
- [rtp-header.h:8-19](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-header.h#L8-L19)
- [rtcp-header.h:28-61](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtcp-header.h#L28-L61)
- [rtp-packet.h:8-17](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-packet.h#L8-L17)
- [rtp-member.h:10-35](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-member.h#L10-L35)
- [rtcp.c:8-75](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp.c#L8-L75)
- [rtcp-rr.c:6-44](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp-rr.c#L6-L44)
- [rtp-h264-pack.c:44-58](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L44-L58)
- [rtp-h265-pack.c:28-42](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L28-L42)
- [mk_rtp_server.h:17-34](file://Hi3516/ipc_platform/lib/ZLMediaKit/include/mk_rtp_server.h#L17-L34)
- [RtpServer.h:96-111](file://Hi3516/share/cam_share/protocols/gb28181/sip/RtpServer.h#L96-L111)

## 性能与网络适应性
- 带宽估计与自适应码率：依据RR中的丢包率与抖动趋势，动态调整编码器码率或分辨率（由上层业务决定）。
- 抖动缓冲：利用jitter与exthsn估算到达抖动，合理设置播放缓冲，平衡时延与卡顿。
- 丢包重传：RTP本身无重传，可在应用层引入NACK/ARQ（例如PLI/FIR触发关键帧重传）或在可靠传输之上叠加（如SRT/WebRTC）。
- MTU与分片：根据链路MTU选择单包或FU分片，避免IP分片带来的额外开销与丢包风险。
- 时钟同步：确保RTP时间戳与NTP/PTP对齐，减少音视频漂移。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 序列号异常：检查probation与large jump分支，确认是否出现bad_seq或cycles溢出未更新。
- 丢包率高：关注RR中的fraction与cumulative，结合jitter与dlsr判断网络拥塞或设备瓶颈。
- 音视频不同步：核对视频90kHz时间戳与音频采样时钟换算是否正确，检查PTS到RTP时间戳转换。
- NAT/防火墙问题：优先使用UDP；必要时启用ZLMediaKit的TCP模式或部署STUN/TURN。

章节来源
- [rtcp.c:8-75](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp.c#L8-L75)
- [rtcp-rr.c:30-43](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/source/rtcp-rr.c#L30-L43)
- [rtp-h264-pack.c:185-186](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L185-L186)
- [rtp-h265-pack.c:163-164](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L163-L164)
- [mk_rtp_server.h:17-34](file://Hi3516/ipc_platform/lib/ZLMediaKit/include/mk_rtp_server.h#L17-L34)

## 结论
本仓库在GB28181场景下，通过ZLMediaKit提供RTP服务器能力，结合librtp对RTP/RTCP进行标准化封装与统计，辅以Live555与FFmpeg的参考实现，形成了完整的音视频实时传输链路。通过对RTP头部、RTCP控制报文、序列号管理、时间戳同步与网络适应性的系统化设计与实现，能够满足监控摄像头的低时延、高可靠传输需求。

[本节为总结性内容，不直接分析具体文件]

## 附录
- GB28181附录C定义的RTP负载类型映射（视频PS/MPEG4/H264/SVAC/H265；音频PCMA/SVACA/G723/G729/G722/AAC）。
- 常用工具：tcpdump/Wireshark抓包分析RTP/RTCP字段；ZLMediaKit日志定位RTP服务器状态。

章节来源
- [MediaRtp.h:20-59](file://Hi3516/share/cam_share/protocols/gb28181/sip/media/MediaRtp.h#L20-L59)