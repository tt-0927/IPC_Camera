# RTSP协议数据结构

<cite>
**本文引用的文件**   
- [rtsp_server.h](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h)
- [codec_map.cpp](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/codec_map.cpp)
- [rtsp-client.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h)
- [rtsp-header-transport.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-transport.h)
- [rtsp-header-session.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-session.h)
- [rtsp-header-range.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-range.h)
- [rtp-header.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-header.h)
- [rtp-packet.h](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-packet.h)
- [rtp-h264-pack.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c)
- [rtp-h265-pack.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c)
- [rtp-mp4a-latm-pack.c](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-mp4a-latm-pack.c)
</cite>

## 目录
1. [引言](#引言)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与背压特性](#性能与背压特性)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)

## 引言
本文面向IPC_Camera项目的RTSP子系统，聚焦于“协议数据结构”的完整说明。内容覆盖：
- RTSP请求与响应消息的关键字段定义（OPTIONS、DESCRIBE、SETUP、PLAY、TEARDOWN等）
- RTP负载封装格式（H.264/H.265视频帧、AAC音频帧）
- RTSP会话状态管理的数据结构与状态转换
- RTCP控制包数据格式（SR、RR、BYE）
- RTSP over TCP与UDP的封装差异
- 典型交互流程与状态机图

本说明以仓库中实际代码为依据，重点引用以下模块：
- smolrtsp风格的RTSP服务器薄封装层
- librtsp客户端/头解析器
- librtp的RTP头部与载荷打包实现
- H.264/H.265/AAC的RTP封装逻辑

## 项目结构
本项目中与RTSP/RTP相关的主要源码位于：
- Hi3516/share/ipc_share/push_stream/rtsp_smol：产品侧RTSP服务器薄封装（CRtspServer）
- Hi3516/share/cam_share/data/osa_base/libmedia/librtsp：RTSP客户端与头部解析
- Hi3516/share/cam_share/data/osa_base/libmedia/librtp：RTP头部与载荷打包（H.264/H.265/AAC）

```mermaid
graph TB
A["应用层<br/>预览/推流/ONVIF"] --> B["RTSP服务器封装<br/>CRtspServer"]
B --> C["ipc_rtspserver库<br/>连接/会话/鉴权/分发"]
C --> D["RTP打包器<br/>H.264/H.265/AAC"]
C --> E["网络传输层<br/>TCP/UDP"]
F["RTSP客户端库<br/>librtsp"] --> G["头部解析<br/>Transport/Session/Range"]
D --> H["RTP头部<br/>rtp_header_t"]
```

图示来源
- [rtsp_server.h:131-358](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h#L131-L358)
- [rtsp-client.h:12-109](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h#L12-L109)
- [rtp-header.h:8-19](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-header.h#L8-L19)

章节来源
- [rtsp_server.h:1-358](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h#L1-L358)
- [rtsp-client.h:1-115](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h#L1-L115)

## 核心组件
- CRtspServer：RTSP服务器对外接口，负责配置映射、URL缓存、IDR回调、QoS/DSCP、端口设置、音视频入队等。
- rtsp_client_t：RTSP客户端抽象，提供describe/setup/play/pause/teardown/announce/record等API，并通过回调通知上层。
- RTP打包器：针对H.264/H.265/AAC的RTP载荷封装，处理NALU分片、Marker位、时间戳、序列号等。
- Transport/Session/Range头部解析：用于解析RTSP SETUP/PLAY等消息中的关键头部字段。

章节来源
- [rtsp_server.h:131-358](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h#L131-L358)
- [rtsp-client.h:12-109](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h#L12-L109)
- [rtp-h264-pack.c:1-228](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L1-L228)
- [rtp-h265-pack.c:1-203](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L1-L203)
- [rtp-mp4a-latm-pack.c:1-142](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-mp4a-latm-pack.c#L1-L142)

## 架构总览
下图展示从编码线程到网络发送的整体数据流与控制流：

```mermaid
sequenceDiagram
participant Enc as "编码线程"
participant Srv as "CRtspServer"
participant Lib as "ipc_rtspserver库"
participant Pack as "RTP打包器"
participant Net as "网络(TCP/UDP)"
participant Cli as "RTSP客户端(可选)"
Enc->>Srv : sendVideoData()/sendAudioData()
Srv->>Lib : 提交帧视图/共享帧
Lib->>Pack : 选择编码器(H264/H265/AAC)
Pack-->>Lib : RTP数据包
Lib->>Net : 发送RTP/RTCP
Note over Lib,Net : 控制面(RTSP)与媒体面(RTP/RTCP)分离
Cli->>Lib : describe/setup/play/teardown
Lib-->>Cli : SDP/Transport/Session/Range
```

图示来源
- [rtsp_server.h:181-213](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h#L181-L213)
- [rtsp-client.h:63-109](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h#L63-L109)

## 详细组件分析

### RTSP请求与响应消息结构
- OPTIONS：查询服务器能力，通常返回支持的METHOD列表。
- DESCRIBE：获取SDP描述，包含媒体类型、编解码器、RTP Payload Type、时钟频率、SSRC等。
- SETUP：协商传输方式（UDP单播/组播或TCP interleaved），指定client_port/server_port或interleaved通道；服务端返回Session ID与超时。
- PLAY：开始播放，可携带Range（NPT/SMPTE/CLOCK）与Scale参数。
- TEARDOWN：结束会话，释放资源。

关键字段与结构：
- Transport头部：支持RTP/AVP/TCP与RTP/AVP;unicast/multicast，含client_port/server_port、destination/source、interleaved通道、mode（PLAY/RECORD）。
- Session头部：包含session标识与timeout。
- Range头部：支持SMPTE/NPT/CLOCK三种时间基准，from/to范围与time参数。

章节来源
- [rtsp-header-transport.h:8-54](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-transport.h#L8-L54)
- [rtsp-header-session.h:4-10](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-session.h#L4-L10)
- [rtsp-header-range.h:6-30](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-range.h#L6-L30)

#### RTSP方法参数结构表
| 方法 | 主要请求头/参数 | 主要响应头/参数 | 说明 |
| --- | --- | --- | --- |
| OPTIONS | - | Methods | 列举支持的方法集合 |
| DESCRIBE | Accept: application/sdp | Content-Type: application/sdp<br/>Content-Length | 返回SDP，包含媒体描述与fmtp参数 |
| SETUP | Transport: RTP/AVP;unicast;client_port=...<br/>或RTP/AVP/TCP;interleaved=... | Transport: ...;server_port=...<br/>Session: id; timeout=... | 协商传输与端口/通道，建立会话 |
| PLAY | Range: npt=...-...<br/>Scale: ... | 2xx + Session | 开始媒体流播放 |
| PAUSE | - | 2xx + Session | 暂停播放 |
| TEARDOWN | - | 2xx | 关闭会话并释放资源 |

章节来源
- [rtsp-client.h:63-109](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h#L63-L109)
- [rtsp-header-transport.h:26-54](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-transport.h#L26-L54)
- [rtsp-header-session.h:4-10](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-session.h#L4-L10)
- [rtsp-header-range.h:20-30](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-range.h#L20-L30)

### RTP负载封装格式
- H.264（RFC6184）
  - 单NAL单元模式：每个RTP包承载一个NALU，Marker位在VCL NALU上置1。
  - FU-A分片：大帧拆分为FU-A Start/FU-A Continue/FU-A End，使用FU Indicator与FU Header。
  - 时钟频率：90kHz。
- H.265（RFC7798）
  - 单NAL单元模式与FU-A分片类似，但FU Header长度不同，NAL Unit Type位置与掩码不同。
  - 时钟频率：90kHz。
- AAC（RFC6416，LATM）
  - 将AAC ADTS帧剥离ADTS头后按LATM语法分片，每包前附加LengthInfo字段，Marker位在audioMuxElement边界置1。
  - 时钟频率：根据采样率（常见为48kHz）。

RTP公共头部结构：
- v/p/x/cc/m/pt/seq/timestamp/ssrc等字段，由rtp_header_t定义。
- rtp_packet_t提供序列化/反序列化接口。

章节来源
- [rtp-header.h:8-19](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-header.h#L8-L19)
- [rtp-packet.h:6-17](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-packet.h#L6-L17)
- [rtp-h264-pack.c:1-228](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L1-L228)
- [rtp-h265-pack.c:1-203](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L1-L203)
- [rtp-mp4a-latm-pack.c:1-142](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-mp4a-latm-pack.c#L1-L142)

#### H.264 RTP打包流程图
```mermaid
flowchart TD
Start(["输入H.264帧"]) --> FindNAL["查找NALU起始码"]
FindNAL --> SizeCheck{"是否小于MTU?"}
SizeCheck --> |是| Single["单NALU封装<br/>设置Marker(VCL)"]
SizeCheck --> |否| FU_A["FU-A分片<br/>Start/Continue/End"]
Single --> Serialize["序列化RTP头部+载荷"]
FU_A --> Serialize
Serialize --> NextSeq["递增序列号"]
NextSeq --> End(["输出RTP包"])
```

图示来源
- [rtp-h264-pack.c:79-113](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L79-L113)
- [rtp-h264-pack.c:115-176](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L115-L176)
- [rtp-h264-pack.c:178-214](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h264-pack.c#L178-L214)

#### H.265 RTP打包流程图
```mermaid
flowchart TD
Start(["输入H.265帧"]) --> FindNAL["查找NALU起始码"]
FindNAL --> SizeCheck{"是否小于MTU?"}
SizeCheck --> |是| Single["单NALU封装<br/>设置Marker(VCL)"]
SizeCheck --> |否| FU["FU-A分片<br/>Start/Continue/End"]
Single --> Serialize["序列化RTP头部+载荷"]
FU --> Serialize
Serialize --> NextSeq["递增序列号"]
NextSeq --> End(["输出RTP包"])
```

图示来源
- [rtp-h265-pack.c:55-99](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L55-L99)
- [rtp-h265-pack.c:101-154](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L101-L154)
- [rtp-h265-pack.c:156-189](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-h265-pack.c#L156-L189)

#### AAC(LATM) RTP打包流程图
```mermaid
flowchart TD
Start(["输入AAC帧(可能含ADTS)"]) --> StripADTS{"是否含ADTS头?"}
StripADTS --> |是| Remove["移除ADTS头"]
StripADTS --> |否| Keep["保留原始载荷"]
Remove --> LATM["构造LATM LengthInfo"]
Keep --> LATM
LATM --> Fragment["按MTU分片"]
Fragment --> Marker["在audioMuxElement边界置Marker"]
Marker --> Serialize["序列化RTP头部+LATM头+载荷"]
Serialize --> NextSeq["递增序列号"]
NextSeq --> End(["输出RTP包"])
```

图示来源
- [rtp-mp4a-latm-pack.c:60-128](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/payload/rtp-mp4a-latm-pack.c#L60-L128)

### RTSP会话状态管理与状态机
- 状态定义（概念性）：
  - Idle：未初始化或未监听
  - Listening：已启动监听
  - Options：已收到OPTIONS
  - Describe：已获取SDP
  - Setup：已协商传输与会话
  - Play：已开始播放
  - Pause：已暂停
  - Teardown：会话结束
  - Error：错误分支（认证失败、传输不可用、资源不足等）

- 状态转换要点：
  - 首次连接进入Listening，随后接受OPTIONS/DESCRIBE。
  - SETUP成功后分配Session ID与超时，进入Setup。
  - PLAY成功后进入Play；PAUSE进入Pause；TEARDOWN回到Idle。
  - 任何阶段出现错误（如鉴权失败、端口冲突、队列溢出）转入Error并清理资源。

```mermaid
stateDiagram-v2
[*] --> Idle
Idle --> Listening : "init/start"
Listening --> Options : "接收OPTIONS"
Options --> Describe : "DESCRIBE"
Describe --> Setup : "SETUP成功"
Setup --> Play : "PLAY成功"
Play --> Pause : "PAUSE"
Pause --> Play : "PLAY恢复"
Play --> Teardown : "TEARDOWN"
Pause --> Teardown : "TEARDOWN"
Options --> Error : "鉴权失败/不支持"
Describe --> Error : "SDP解析失败"
Setup --> Error : "Transport不可用/端口冲突"
Play --> Error : "RTP/RTCP异常/背压硬限"
Teardown --> Idle : "清理完成"
Error --> Idle : "重试/重置"
```

图示来源
- [rtsp-client.h:63-109](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h#L63-L109)
- [rtsp-header-session.h:4-10](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-session.h#L4-L10)

章节来源
- [rtsp-client.h:63-109](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h#L63-L109)
- [rtsp-header-session.h:4-10](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-session.h#L4-L10)

### RTSP over TCP与UDP封装差异
- UDP（RTP/AVP;unicast）
  - 通过client_port/server_port对分别承载RTP与RTCP。
  - 低延迟，但对丢包敏感，需依赖上层重传或FEC策略。
- TCP（RTP/AVP/TCP;interleaved）
  - 复用RTSP控制通道，使用interleaved通道号（通常为0-1）承载RTP/RTCP。
  - 可靠性更好，但存在TCP队头阻塞风险。

Transport头部字段说明：
- transport：RTP/AVP/TCP或RTP/AVP
- multicast：单播/组播
- destination/source：目标/源地址
- layer：仅在SETUP响应中使用
- mode：PLAY/RECORD
- append：仅RECORD模式
- interleaved1/interleaved2：TCP模式下RTP/RTCP通道号
- rtp.u.client_port1/client_port2、server_port1/server_port2：UDP模式下的端口对
- rtp.u.ssrc：RTP同步源标识

章节来源
- [rtsp-header-transport.h:8-54](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-transport.h#L8-L54)

### RTCP控制包数据格式
- SR（Sender Report）
  - 发送端报告，包含NTP时间戳、RTP时间戳、发送包计数与字节数等。
- RR（Receiver Report）
  - 接收端报告，包含丢包率、抖动、往返时延估计等。
- BYE
  - 会话结束信号，指示参与者离开。

注意：当前仓库未直接提供RTCP解析/构建的具体实现文件，上述格式为协议标准说明，供对接与扩展参考。

[本节为通用协议说明，不直接分析具体文件]

### 典型交互流程示例
```mermaid
sequenceDiagram
participant Client as "RTSP客户端"
participant Server as "RTSP服务器(CRtspServer)"
participant Media as "媒体路径(RTP/RTCP)"
Client->>Server : OPTIONS
Server-->>Client : 200 OK (Methods)
Client->>Server : DESCRIBE
Server-->>Client : 200 OK (SDP)
Client->>Server : SETUP (Transport : UDP/TCP)
Server-->>Client : 200 OK (Transport; Session; Timeout)
Client->>Server : PLAY (Range : NPT/SMPTE/CLOCK)
Server-->>Client : 200 OK
Note over Media : 开始RTP/RTCP媒体流
Client->>Server : PAUSE
Server-->>Client : 200 OK
Client->>Server : TEARDOWN
Server-->>Client : 200 OK
```

图示来源
- [rtsp-client.h:63-109](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h#L63-L109)
- [rtsp-header-transport.h:26-54](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-transport.h#L26-L54)
- [rtsp-header-range.h:20-30](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-header-range.h#L20-L30)

## 依赖关系分析
- CRtspServer依赖：
  - 音视频配置结构体（Video_NS/Audio_NS）
  - 网络信息结构体（Network::Info_S）
  - 内部库ipc_rtspserver（连接/会话/鉴权/分发）
- librtsp依赖：
  - Transport/Session/Range头部解析
  - 回调机制（onannounce/ondescribe/onsetup/onplay/onteardown）
- librtp依赖：
  - RTP头部结构（rtp_header_t）
  - 载荷打包器（H.264/H.265/AAC）

```mermaid
graph LR
Srv["CRtspServer"] --> Lib["ipc_rtspserver库"]
Lib --> Pack["RTP打包器(H264/H265/AAC)"]
Pack --> RtpHdr["RTP头部(rtp_header_t)"]
Cli["RTSP客户端(librtsp)"] --> Hdr["Transport/Session/Range解析"]
```

图示来源
- [rtsp_server.h:131-358](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h#L131-L358)
- [rtsp-client.h:12-109](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h#L12-L109)
- [rtp-header.h:8-19](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-header.h#L8-L19)

章节来源
- [rtsp_server.h:131-358](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h#L131-L358)
- [rtsp-client.h:12-109](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h#L12-L109)
- [rtp-header.h:8-19](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtp/include/rtp-header.h#L8-L19)

## 性能与背压特性
- 并发限制：
  - 服务级总额与流级上限由宏定义控制，支持高内存型号翻倍。
- 背压预算：
  - 采用“积压时长”判定（软限/硬限），超过硬限断开持续漏水但仍有进展的客户端。
  - 队列深度与字节上限按设备能力调整，避免内存爆仓。
- 指标与诊断：
  - 提供运行时指标快照dump，便于定位拥塞与丢包问题。

章节来源
- [rtsp_server.h:47-97](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h#L47-L97)
- [rtsp_server.h:297-300](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h#L297-L300)

## 故障排查指南
- 常见问题与定位：
  - 鉴权失败：检查用户名/密码与摘要算法配置。
  - 传输不可用：确认UDP端口可用或TCP interleaved通道正确。
  - 背压触发：检查客户端接收速率与网络质量，必要时降低码率或分辨率。
  - IDR请求：确保回调已注册并能触发关键帧生成。
- 建议步骤：
  - 启用日志与指标dump，观察RTSP控制面与RTP/RTCP统计。
  - 抓包验证Transport/Session/Range字段是否符合预期。
  - 逐步缩小问题域（先UDP再TCP，先主码流再子码流）。

章节来源
- [rtsp_server.h:284-300](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h#L284-L300)
- [rtsp-client.h:63-109](file://Hi3516/share/cam_share/data/osa_base/libmedia/librtsp/include/rtsp-client.h#L63-L109)

## 结论
本文基于IPC_Camera仓库的实际代码，系统梳理了RTSP协议的数据结构与交互流程，涵盖：
- RTSP方法与头部字段的定义与用法
- RTP负载封装（H.264/H.265/AAC）的实现细节
- 会话状态机与典型交互流程
- RTSP over TCP/UDP的差异
- 性能与背压设计要点

这些内容为后续扩展RTCP支持、优化媒体分发与提升稳定性提供了坚实基础。