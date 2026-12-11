# RTSP流媒体服务

<cite>
**本文引用的文件**   
- [Hi3516/hi3516_ipc/ipc.cmake](file://Hi3516/hi3516_ipc/ipc.cmake)
- [Hi3516/hi3516_ipc/main_app/CMakeLists.txt](file://Hi3516/hi3516_ipc/main_app/CMakeLists.txt)
- [Hi3516/hi3516_ipc/main_app/stream_main.cpp](file://Hi3516/hi3516_ipc/main_app/stream_main.cpp)
- [Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp](file://Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp)
- [Hi3516/share/ipc_share/push_stream/push_stream.cpp](file://Hi3516/share/ipc_share/push_stream/push_stream.cpp)
- [Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h)
- [Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp)
- [Hi3516/share/cam_share/media/ipc_rtspserver/README.md](file://Hi3516/share/cam_share/media/ipc_rtspserver/README.md)
- [Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp](file://Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp)
- [Hi3516/share/cam_share/media/ipc_rtspserver/src/server_impl.h](file://Hi3516/share/cam_share/media/ipc_rtspserver/src/server_impl.h)
- [Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp](file://Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp)
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp)
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh)
- [Hi3516/share/cam_share/media/live555/mediaServer/DynamicRTSPServer.cpp](file://Hi3516/share/cam_share/media/live555/mediaServer/DynamicRTSPServer.cpp)
- [Hi3516/share/cam_share/media/live555/testProgs/testRTSPClient.cpp](file://Hi3516/share/cam_share/media/live555/testProgs/testRTSPClient.cpp)
- [Hi3516/ipc_platform/lib/RtspServer/RtspServer.cmake](file://Hi3516/ipc_platform/lib/RtspServer/RtspServer.cmake)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与并发调优](#性能与并发调优)
8. [网络与NAT穿透](#网络与nat穿透)
9. [故障排查与调试](#故障排查与调试)
10. [结论](#结论)

## 简介
本技术文档围绕 IPC_Camera 的 RTSP 流媒体服务展开，重点说明两种后端实现：
- 新后端：基于 smolrtsp 与自研 ipc_rtspserver 库（默认路径）
- 旧后端：基于 Live555 框架（可选回退路径）

文档覆盖服务器初始化、会话管理、媒体流控制、RTP/RTCP 传输机制（TCP/UDP）、RTSP 命令处理流程（DESCRIBE/SETUP/PLAY/PAUSE）、URL 生成规则、认证与安全配置、性能调优参数、并发连接限制、资源管理与常见问题排查。

## 项目结构
IPC_Camera 在构建阶段通过 CMake 选项选择 RTSP 后端；运行时由上层任务触发 CRtspServer 的 init/deinit，并调用底层库进行协议与传输处理。

```mermaid
graph TB
A["应用入口<br/>stream_main.cpp"] --> B["网络任务<br/>network_task.cpp"]
A --> C["推流模块<br/>push_stream.cpp"]
B --> D["CRtspServer 封装层<br/>rtsp_server.{h,cpp}"]
C --> D
D --> E["新后端: ipc_rtspserver<br/>smolrtsp + libevent"]
D --> F["旧后端: Live555<br/>libRtspServer"]
E --> G["poc 示例<br/>ipc_rtspserver/poc/main.cpp"]
F --> H["Live555 示例<br/>live555MediaServer.cpp"]
```

图表来源
- [Hi3516/hi3516_ipc/main_app/stream_main.cpp](file://Hi3516/hi3516_ipc/main_app/stream_main.cpp)
- [Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp](file://Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp)
- [Hi3516/share/ipc_share/push_stream/push_stream.cpp](file://Hi3516/share/ipc_share/push_stream/push_stream.cpp)
- [Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp)
- [Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp](file://Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp)
- [Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp](file://Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp)

章节来源
- [Hi3516/hi3516_ipc/ipc.cmake:23-50](file://Hi3516/hi3516_ipc/ipc.cmake#L23-L50)
- [Hi3516/hi3516_ipc/main_app/CMakeLists.txt:81-92](file://Hi3516/hi3516_ipc/main_app/CMakeLists.txt#L81-L92)

## 核心组件
- CRtspServer 封装层
  - 负责读取产品配置、映射编码帧到库帧视图、维护对外 URL 缓存。
  - 支持双后端：默认 smolrtsp/ipc_rtspserver，可选 live555。
- ipc_rtspserver（新后端）
  - 提供 ServerConfig/StreamConfig、FrameHub、Annex-B 扫描、RTP/RTCP 发送器、Digest 认证、libevent 事件循环等能力。
- Live555（旧后端）
  - 提供 RTSPServer、DynamicRTSPServer、客户端连接与会话生命周期、RTP/RTCP over TCP/UDP、HTTP 隧道等能力。

章节来源
- [Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h:104-157](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h#L104-L157)
- [Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp:1-40](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp#L1-L40)
- [Hi3516/share/cam_share/media/ipc_rtspserver/README.md:15-46](file://Hi3516/share/cam_share/media/ipc_rtspserver/README.md#L15-L46)
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh:40-150](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh#L40-L150)

## 架构总览
下图展示从应用入口到协议栈的整体数据与控制流。

```mermaid
sequenceDiagram
participant App as "应用进程"
participant Net as "网络任务"
participant Push as "推流模块"
participant Srv as "CRtspServer"
participant Lib as "ipc_rtspserver/Live555"
participant Client as "RTSP 客户端"
App->>Net : 启动/停止
Net->>Srv : init()/deinit()
App->>Push : 启动/停止
Push->>Srv : init()/deinit()
Srv->>Lib : 创建 Server / 配置 Stream
Client->>Lib : DESCRIBE/SETUP/PLAY/PAUSE
Lib-->>Client : SDP/Transport/200 OK
Lib-->>Client : RTP/RTCP 数据
```

图表来源
- [Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp:736-740](file://Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp#L736-L740)
- [Hi3516/share/ipc_share/push_stream/push_stream.cpp:148-197](file://Hi3516/share/ipc_share/push_stream/push_stream.cpp#L148-L197)
- [Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp:179-240](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp#L179-L240)
- [Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp:25-101](file://Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp#L25-L101)

## 详细组件分析

### CRtspServer 封装层（smolrtsp 路径）
- 职责
  - 将产品配置转换为 ipc_rtsp::ServerConfig/StreamConfig。
  - 维护对外展示的 IP 与 URL 缓存。
  - 不直接做媒体缓冲，仅做帧视图映射。
- 关键流程
  - buildStreamConfigs：根据视频/音频/码率分档生成 StreamConfig 列表。
  - init：构造 ServerConfig，调用 ipc_rtsp::Server::Create 创建实例。
  - deinit：释放服务器实例。

```mermaid
flowchart TD
Start(["init 入口"]) --> Build["buildStreamConfigs()<br/>生成 StreamConfig 列表"]
Build --> MakeCfg["构造 ServerConfig<br/>端口/绑定IP/广告IP/并发上限"]
MakeCfg --> Create["ipc_rtsp::Server::Create(...)"]
Create --> Done(["返回 IpcRet_E"])
```

图表来源
- [Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp:42-179](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp#L42-L179)
- [Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp:179-240](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp#L179-L240)

章节来源
- [Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h:104-157](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.h#L104-L157)
- [Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp:1-40](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp#L1-L40)
- [Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp:179-240](file://Hi3516/share/ipc_share/push_stream/rtsp_smol/rtsp_server.cpp#L179-L240)

### ipc_rtspserver（新后端）
- 目录与职责
  - src/adapter：smolrtsp 隔离层。
  - src/net：libevent 事件循环/监听/连接/有界输出/UDP。
  - src/rtsp：控制器/会话/URL路由/SDP。
  - src/auth：Digest 认证。
  - src/media：FrameHub/Annex-B 扫描/参数集缓存/邮箱/文件源。
  - src/rtp：每 track RTP 发送器与 RTCP SR/BYE。
  - src/metrics：计数器。
  - src/support：日志/时间/MD5/文本。
- poc 示例
  - 演示如何设置 ServerConfig（端口、绑定地址、广告 IP、最大连接数、播放客户端数、Digest 认证），并加载主/子码流 Annex-B 或 JPEG 文件作为源。

```mermaid
classDiagram
class ServerConfig {
+uint16 port
+string bind_address
+string advertised_ip
+int max_connections
+int max_playing_clients
+AuthMode auth.mode
+string auth.user
+string auth.password
}
class StreamConfig {
+Codec codec
+uint fps
+Source source
}
class Server {
+Create(config, streams, out) Result
}
Server --> ServerConfig : "使用"
Server --> StreamConfig : "管理多个"
```

图表来源
- [Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp:323-334](file://Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp#L323-L334)
- [Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp:407-408](file://Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp#L407-L408)

章节来源
- [Hi3516/share/cam_share/media/ipc_rtspserver/README.md:15-46](file://Hi3516/share/cam_share/media/ipc_rtspserver/README.md#L15-L46)
- [Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp:299-334](file://Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp#L299-L334)
- [Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp:439-475](file://Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp#L439-L475)
- [Hi3516/share/cam_share/media/ipc_rtspserver/src/server_impl.h:11](file://Hi3516/share/cam_share/media/ipc_rtspserver/src/server_impl.h#L11)

### Live555（旧后端）
- 关键点
  - DynamicRTSPServer 创建 RTSPServer，支持 554/8554 端口切换。
  - 支持 HTTP 隧道（80/8000/8080）。
  - 提供 UserAuthenticationDatabase 用于访问控制。
  - RTSPServer.hh 暴露了 RTSPClientConnection/RTSPClientSession 以及 DESCRIBE/SETUP/PLAY/PAUSE 等回调钩子。
  - RTSPServer.cpp 中实现了 createNewClientConnection/createNewClientSession，并在连接建立时进行并发上限检查与日志记录。

```mermaid
sequenceDiagram
participant Main as "main()"
participant Dyn as "DynamicRTSPServer"
participant Srv as "RTSPServer"
participant Conn as "RTSPClientConnection"
participant Ses as "RTSPClientSession"
Main->>Dyn : createNew(env, port, authDB)
Dyn-->>Main : RTSPServer*
Main->>Srv : setUpTunnelingOverHTTP(80|8000|8080)
Note over Main,Srv : 打印 URL 前缀与支持的媒体类型
Conn->>Srv : handleCmd_DESCRIBE/SETUP/PLAY/PAUSE
Ses-->>Conn : 响应 200 OK/SDP
Ses-->>Conn : RTP/RTCP 数据流
```

图表来源
- [Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp:25-101](file://Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp#L25-L101)
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh:249-353](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh#L249-L353)
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp:2830-2852](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp#L2830-L2852)

章节来源
- [Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp:25-101](file://Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp#L25-L101)
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh:40-150](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh#L40-L150)
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp:2800-2922](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp#L2800-L2922)

### RTSP 命令处理流程（Live555）
- DESCRIBE：获取 SDP 描述。
- SETUP：协商传输（RTP/RTCP over UDP/TCP），分配会话 ID。
- PLAY：开始发送媒体流。
- PAUSE：暂停媒体流。
- GET_PARAMETER/SET_PARAMETER：默认作为保活处理。

```mermaid
flowchart TD
A["收到 RTSP 请求"] --> B{"命令类型?"}
B --> |DESCRIBE| C["查找 Session -> 返回 SDP"]
B --> |SETUP| D["解析 Transport -> 创建 Subsession -> 返回 200 OK"]
B --> |PLAY| E["启动 RTP/RTCP 发送"]
B --> |PAUSE| F["暂停 Subsession 流"]
B --> |GET/SET_PARAMETER| G["返回 200 OK保活"]
C --> H["结束"]
D --> H
E --> H
F --> H
G --> H
```

图表来源
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp:2800-2828](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp#L2800-L2828)
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh:249-353](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh#L249-L353)

### RTP/RTCP 传输机制（TCP/UDP）
- UDP：默认模式，低延迟，适合局域网。
- TCP：适用于防火墙/NAT 环境，可通过 RTSP-over-HTTP 隧道穿越。
- Live555 支持禁用 RTP over TCP 或启用 TLS/SRTP（安全增强）。

```mermaid
graph LR
Enc["编码器帧"] --> Hub["FrameHub/Annex-B 扫描"]
Hub --> RTP["RTP 发送器"]
RTP --> UDP["UDP 传输"]
RTP --> TCP["TCP 传输"]
TCP --> HTTP["HTTP 隧道(可选)"]
RTP --> RTCP["RTCP SR/BYE"]
```

图表来源
- [Hi3516/share/cam_share/media/ipc_rtspserver/README.md:22-30](file://Hi3516/share/cam_share/media/ipc_rtspserver/README.md#L22-L30)
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh:139-155](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh#L139-L155)

## 依赖关系分析
- 构建期
  - CMake 选项 IPC_RTSP_BACKEND 决定链接 smolrtsp 或 live555。
  - libRtspServer 静态优先链接策略。
- 运行期
  - network_task.cpp 与 push_stream.cpp 分别触发 CRtspServer 的 init/deinit。
  - CRtspServer 内部委托 ipc_rtspserver 或 Live555 完成协议与传输。

```mermaid
graph TB
CMake["ipc.cmake/CMakeLists.txt"] --> Backend["选择后端: smolrtsp | live555"]
Backend --> Link["链接 libRtspServer 或 ipc_rtspserver"]
Run["network_task.cpp/push_stream.cpp"] --> CRtsp["CRtspServer"]
CRtsp --> New["ipc_rtspserver"]
CRtsp --> Old["Live555"]
```

图表来源
- [Hi3516/hi3516_ipc/ipc.cmake:23-50](file://Hi3516/hi3516_ipc/ipc.cmake#L23-L50)
- [Hi3516/hi3516_ipc/main_app/CMakeLists.txt:81-92](file://Hi3516/hi3516_ipc/main_app/CMakeLists.txt#L81-L92)
- [Hi3516/ipc_platform/lib/RtspServer/RtspServer.cmake:1-24](file://Hi3516/ipc_platform/lib/RtspServer/RtspServer.cmake#L1-L24)
- [Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp:736-740](file://Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp#L736-L740)
- [Hi3516/share/ipc_share/push_stream/push_stream.cpp:148-197](file://Hi3516/share/ipc_share/push_stream/push_stream.cpp#L148-L197)

章节来源
- [Hi3516/hi3516_ipc/ipc.cmake:23-50](file://Hi3516/hi3516_ipc/ipc.cmake#L23-L50)
- [Hi3516/hi3516_ipc/main_app/CMakeLists.txt:81-92](file://Hi3516/hi3516_ipc/main_app/CMakeLists.txt#L81-L92)
- [Hi3516/ipc_platform/lib/RtspServer/RtspServer.cmake:1-24](file://Hi3516/ipc_platform/lib/RtspServer/RtspServer.cmake#L1-L24)

## 性能与并发调优
- 并发连接限制
  - Live555 侧在 createNewClientConnection 中进行全局计数与上限拒绝，避免过载。
- 播放客户端限制
  - ipc_rtspserver 的 ServerConfig.max_playing_clients 控制同时播放数量。
- 带宽自适应
  - 建议结合 QoS 与码率分档（StreamConfig）动态调整。
- 线程模型
  - 生产者线程（编码）与 I/O 线程（libevent/Live555）隔离，减少锁竞争。

```mermaid
flowchart TD
In["新连接到达"] --> Check["检查 gs_nClientCount >= MAX_CONNECT_NUM?"]
Check --> |是| Deny["拒绝连接并关闭 socket"]
Check --> |否| Accept["创建 RTSPClientConnection"]
Accept --> Log["记录当前连接数"]
```

图表来源
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp:2830-2847](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp#L2830-L2847)

章节来源
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp:2830-2847](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.cpp#L2830-L2847)
- [Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp:323-328](file://Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp#L323-L328)

## 网络与NAT穿透
- UDP vs TCP
  - 优先 UDP；若受防火墙/NAT 影响，切换到 TCP 或启用 RTSP-over-HTTP 隧道。
- 隧道与加密
  - Live555 支持 setUpTunnelingOverHTTP 与 setTLSState（SRTP 加密）。
- 广告 IP
  - 通过 ServerConfig.advertised_ip 指定对外可见 IP，便于 NAT 场景下正确告知客户端。

章节来源
- [Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp:91-99](file://Hi3516/share/cam_share/media/live555/mediaServer/live555MediaServer.cpp#L91-L99)
- [Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh:139-155](file://Hi3516/share/cam_share/media/live555/liveMedia/RTSPServer.hh#L139-L155)
- [Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp:323-327](file://Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp#L323-L327)

## 故障排查与调试
- 常见现象
  - 无法建立连接：检查端口占用、防火墙规则、NAT 映射。
  - 黑屏/卡顿：检查码率与带宽匹配、UDP 丢包、TCP 重传。
  - 认证失败：确认 Digest 用户名/密码是否正确。
- 调试技巧
  - 使用 poc 示例以文件源快速验证协议链路。
  - 开启 Debug 日志级别，观察握手与传输过程。
  - 使用抓包工具（tcpdump/Wireshark）分析 RTSP/RTP/RTCP 报文。

章节来源
- [Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp:320-334](file://Hi3516/share/cam_share/media/ipc_rtspserver/poc/main.cpp#L320-L334)
- [Hi3516/share/cam_share/media/live555/testProgs/testRTSPClient.cpp:428-461](file://Hi3516/share/cam_share/media/live555/testProgs/testRTSPClient.cpp#L428-L461)

## 结论
- 新后端 ipc_rtspserver 提供更清晰的模块化设计与可观测性，适合现代嵌入式平台。
- 旧后端 Live555 成熟稳定，具备丰富的扩展点（认证、隧道、加密）。
- 建议在生产环境中：
  - 明确选择后端并通过 CMake 固定。
  - 合理配置并发上限与播放客户端数。
  - 针对网络环境选择 UDP/TCP 与是否启用隧道/加密。
  - 结合 QoS 与码率分档优化带宽利用。