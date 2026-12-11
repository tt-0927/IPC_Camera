# WebSocket实时通信

<cite>
**本文引用的文件**   
- [WebSocketServer.cpp](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp)
- [EvwsServer.cpp](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp)
- [LibWSServer.cpp](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp)
- [websocket.cmake](file://Hi3516/share/ipc_share/network/websocket/websocket.cmake)
- [CommonServer.cpp](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp)
- [CommonClient.cpp](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp)
- [websocket_client.c](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.c)
- [http_util.c](file://Hi3516/share/cam_share/data/osa_base/websocket/http_util.c)
- [nginx.conf](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与优化](#性能与优化)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)

## 简介
本技术文档围绕 IPC_Camera 的 WebSocket 实时通信能力，系统性说明连接建立、握手升级、生命周期管理、消息推送机制、数据格式规范、心跳保活、断线重连、安全策略、前端集成要点以及常见网络问题处理。后端提供两套可切换实现：基于 libevent evws 的新后端与基于 libwebsockets 的旧后端，二者对外暴露统一接口，上层业务无需感知差异。

## 项目结构
WebSocket 相关代码主要分布在以下位置：
- 统一服务器封装：Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp
- 后端实现（二选一）：
  - libevent evws：Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp
  - libwebsockets：Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp
- 构建配置：Hi3516/share/ipc_share/network/websocket/websocket.cmake
- 通用 WS 服务/客户端示例：
  - CommonServer.cpp、CommonClient.cpp（cam_share 层）
- 设备侧 C 语言 WS 客户端与 HTTP 工具：
  - websocket_client.c、http_util.c
- 反向代理配置（Nginx）：rootfs 中的 nginx.conf

```mermaid
graph TB
A["应用层<br/>业务回调"] --> B["WebSocketServer<br/>统一封装"]
B --> C["EvwsServer<br/>libevent evws 后端"]
B --> D["LibWSServer<br/>libwebsockets 后端"]
C --> E["evhttp/evws<br/>HTTP 升级/WS 帧"]
D --> F["lws_context<br/>协议回调"]
G["Nginx 反向代理"] --> B
H["前端浏览器"] --> G
```

图表来源
- [WebSocketServer.cpp:24-38](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L24-L38)
- [EvwsServer.cpp:55-123](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L55-L123)
- [LibWSServer.cpp:17-51](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L17-L51)
- [websocket.cmake:1-14](file://Hi3516/share/ipc_share/network/websocket/websocket.cmake#L1-L14)
- [nginx.conf:267-273](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf#L267-L273)

章节来源
- [websocket.cmake:1-62](file://Hi3516/share/ipc_share/network/websocket/websocket.cmake#L1-L62)

## 核心组件
- WebSocketServer：统一抽象，负责心跳线程、消息分发、上传路径设置、DSCP QoS 等；根据编译期宏选择 EvwsServer 或 LibWSServer。
- EvwsServer：基于 libevent 的 evhttp + evws 实现，支持 TLS、文件上传子协议、背压保护、慢客户端断开。
- LibWSServer：基于 libwebsockets 的实现，定义 http-only 与 file-upload 两个协议，维护连接表与发送队列。
- CommonServer/CommonClient：cam_share 层的通用 WS 服务端/客户端封装，提供状态回调、数据回调与心跳线程。
- websocket_client.c：设备端 C 语言 WS 客户端，支持两种实现路径（libwebsocket 或直接 socket），包含 URL 解析、异步写队列、异常重连。
- http_util.c：URL 解析、参数编码/解码、查询参数解析。

章节来源
- [WebSocketServer.cpp:24-171](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L24-L171)
- [EvwsServer.cpp:29-123](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L29-L123)
- [LibWSServer.cpp:17-51](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L17-L51)
- [CommonServer.cpp:16-148](file://Hi3516/share/cam_share/communication/network/websocket/CommonServer/CommonServer.cpp#L16-L148)
- [CommonClient.cpp:255-331](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L255-L331)
- [websocket_client.c:358-407](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.c#L358-L407)
- [http_util.c:9-60](file://Hi3516/share/cam_share/data/osa_base/websocket/http_util.c#L9-L60)

## 架构总览
WebSocket 连接从浏览器发起，经 Nginx 反向代理转发到设备上的 WebSocket 服务。统一封装层根据编译选项选择具体后端实现。连接建立后，服务端通过回调将连接事件与消息上送业务层；业务层通过统一 send 接口向指定或全部连接推送消息。

```mermaid
sequenceDiagram
participant Browser as "浏览器"
participant Nginx as "Nginx 反向代理"
participant Server as "WebSocketServer"
participant Backend as "EvwsServer/LibWSServer"
participant Biz as "业务回调"
Browser->>Nginx : "GET / (Upgrade : websocket)"
Nginx->>Server : "转发 HTTP 请求"
Server->>Backend : "创建会话/协议初始化"
Backend-->>Server : "连接建立回调"
Server-->>Biz : "STATUS_SUCCESS(连接成功)"
Note over Browser,Backend : "握手完成，进入 WS 帧传输阶段"
Browser->>Backend : "WS 文本/二进制帧"
Backend-->>Server : "on_ws_msg/on_receive"
Server-->>Biz : "Message_S(动作码+载荷)"
Biz-->>Server : "send(Message_S)"
Server->>Backend : "广播/单播"
Backend-->>Browser : "WS 帧响应"
```

图表来源
- [EvwsServer.cpp:285-321](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L285-L321)
- [LibWSServer.cpp:189-244](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L189-L244)
- [WebSocketServer.cpp:58-67](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L58-L67)
- [nginx.conf:267-273](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf#L267-L273)

## 详细组件分析

### 连接建立与握手升级
- 统一入口：WebSocketServer 构造时根据 IPC_WS_BACKEND_EVWS 宏选择 EvwsServer 或 LibWSServer，并启动心跳线程。
- EvwsServer：
  - 使用 evhttp 监听端口，注册 /file-upload 与普通消息路由。
  - 通过 evws_new_session 完成 HTTP 到 WebSocket 的升级；若失败返回 400。
  - 支持在 SSL 启用时注入 OpenSSL filter，强制 TLS。
- LibWSServer：
  - 注册 http-only 与 file-upload 两个协议，lws_create_context 创建上下文。
  - LWS_CALLBACK_ESTABLISHED 触发连接建立回调，上报 STATUS_SUCCESS。

```mermaid
flowchart TD
Start(["HTTP 请求到达"]) --> CheckProto{"是否 WebSocket 升级?"}
CheckProto -- "否" --> Reject["返回 400/普通 HTTP"]
CheckProto -- "是" --> Upgrade["evws_new_session / lws 协议建立"]
Upgrade --> Register["注册连接/协议上下文"]
Register --> Notify["上报连接成功(STATUS_SUCCESS)"]
Notify --> Ready["进入帧收发阶段"]
```

图表来源
- [EvwsServer.cpp:285-321](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L285-L321)
- [LibWSServer.cpp:189-244](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L189-L244)

章节来源
- [WebSocketServer.cpp:24-38](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L24-L38)
- [EvwsServer.cpp:55-123](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L55-L123)
- [LibWSServer.cpp:17-51](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L17-L51)

### 连接生命周期管理
- 连接建立：EvwsServer 在 setup_ws_session 中注册连接并上报 STATUS_SUCCESS；LibWSServer 在 LWS_CALLBACK_ESTABLISHED 中记录客户端并上报。
- 连接关闭：EvwsServer 在 on_ws_close 中置空句柄、清理连接表并上报 STATUS_DISCONNECT；LibWSServer 在 LWS_CALLBACK_CLOSED 中移除客户端并上报。
- 资源释放：EvwsServer 析构时唤醒 event loop、free evhttp、SSL_CTX、event_base；LibWSServer 析构时遍历关闭所有连接并销毁 context。

```mermaid
stateDiagram-v2
[*] --> 已建立 : "握手成功"
已建立 --> 已关闭 : "close/异常/主动断开"
已关闭 --> [*]
```

图表来源
- [EvwsServer.cpp:466-502](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L466-L502)
- [LibWSServer.cpp:246-309](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L246-L309)
- [EvwsServer.cpp:621-667](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L621-L667)
- [LibWSServer.cpp:586-619](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L586-L619)

章节来源
- [EvwsServer.cpp:466-502](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L466-L502)
- [LibWSServer.cpp:246-309](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L246-L309)

### 消息推送机制
- 统一接口：WebSocketServer::send 加锁后调用后端 send，支持按 pHandle 单播或广播。
- EvwsServer：
  - 对每个连接检查输出缓冲积压（背压），超过阈值丢弃并计数，连续超限则断开慢客户端。
  - 仅对非上传连接广播，避免误发至文件上传会话。
- LibWSServer：
  - 将待发消息入队，等待 LWS_CALLBACK_SERVER_WRITEABLE 时批量写出。
  - 支持按 pWsi 精确匹配目标连接。

```mermaid
sequenceDiagram
participant Biz as "业务层"
participant Srv as "WebSocketServer"
participant BE as "后端(Evws/LibWSServer)"
participant Conn as "连接集合"
Biz->>Srv : "send(Message_S)"
Srv->>BE : "send(Message_S)"
alt 单播(pHandle 非空)
BE->>Conn : "查找目标连接"
BE->>Conn : "写入/排队"
else 广播
BE->>Conn : "遍历连接(排除上传会话)"
BE->>Conn : "写入/排队"
end
```

图表来源
- [WebSocketServer.cpp:58-67](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L58-L67)
- [EvwsServer.cpp:560-619](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L560-L619)
- [LibWSServer.cpp:59-102](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L59-L102)

章节来源
- [WebSocketServer.cpp:58-67](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L58-L67)
- [EvwsServer.cpp:560-619](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L560-L619)
- [LibWSServer.cpp:59-102](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L59-L102)

### 消息格式规范
- JSON 文本：当前载荷以 JSON 文本为主，EvwsServer 使用 evws_send_text，LibWSServer 使用 LWS_WRITE_TEXT。
- 二进制数据：EvwsServer 接收侧区分 TEXT/BINARY 帧；上传场景使用二进制分片写入磁盘。
- 压缩：代码未实现应用层压缩；如需压缩可在业务层对 JSON 进行 gzip/deflate 后再传输，注意两端一致。
- 字段约定：消息体为 JSON，包含动作码 ActionCode 等字段；CGI 层也使用相同 ActionCode 概念用于命令路由。

章节来源
- [EvwsServer.cpp:378-448](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L378-L448)
- [LibWSServer.cpp:355-425](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L355-L425)
- [cgi.cpp:59-79](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L59-L79)

### 心跳检测与保活
- 服务端心跳：WebSocketServer 启动独立线程周期性发送心跳消息，间隔由 nHeartbeatInterval 配置；心跳载荷可通过 set_heartbeat 自定义。
- 客户端心跳：CommonClient 提供心跳线程，周期调用心跳回调生成数据并发送。
- 设备侧心跳：websocket_client.c 内置定时器与事件循环，支持保活。

```mermaid
flowchart TD
TStart["心跳线程启动"] --> Sleep["等待间隔(毫秒)"]
Sleep --> CheckExit{"退出标志?"}
CheckExit -- "是" --> End["结束"]
CheckExit -- "否" --> Build["组装心跳消息"]
Build --> Send["send(广播)"]
Send --> Sleep
```

图表来源
- [WebSocketServer.cpp:111-138](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L111-L138)
- [CommonClient.cpp:290-331](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L290-L331)
- [websocket_client.c:50-72](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.c#L50-L72)

章节来源
- [WebSocketServer.cpp:111-138](file://Hi3516/share/ipc_share/network/websocket/WebSocketServer.cpp#L111-L138)
- [CommonClient.cpp:290-331](file://Hi3516/share/cam_share/communication/network/websocket/CommonClient/CommonClient.cpp#L290-L331)
- [websocket_client.c:50-72](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.c#L50-L72)

### 断线重连与异常处理
- 设备侧客户端：websocket_client.c 在读取错误或可读事件异常时触发重连逻辑，支持自动重连开关。
- 后端背压保护：EvwsServer 检测到慢客户端输出积压超限，丢弃发送并累计次数，达到阈值后主动断开连接，防止资源耗尽。
- 错误日志：两端均记录关键错误信息，便于定位。

```mermaid
flowchart TD
ReadErr["读事件异常/读长度为零"] --> ReconnectFlag{"允许重连?"}
ReconnectFlag -- "是" --> Reconnect["重新建立连接"]
ReconnectFlag -- "否" --> Close["关闭连接/清理事件"]
Overrun["输出积压超限"] --> Drop["丢弃本轮发送"]
Drop --> Count["累计超限次数"]
Count --> Threshold{"超过阈值?"}
Threshold -- "是" --> Disconnect["主动断开慢客户端"]
Threshold -- "否" --> Continue["继续处理"]
```

图表来源
- [websocket_client.c:410-444](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.c#L410-L444)
- [EvwsServer.cpp:596-619](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L596-L619)

章节来源
- [websocket_client.c:410-444](file://Hi3516/share/cam_share/data/osa_base/websocket/websocket_client.c#L410-L444)
- [EvwsServer.cpp:596-619](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L596-L619)

### 文件上传机制
- 子协议隔离：EvwsServer 与 LibWSServer 均支持 file-upload 子协议，用于大文件分片上传。
- 参数传递：首条文本帧携带 JSON 参数（如 type、文件名等），服务端解析后设置存储路径。
- 分片写入：二进制帧累积写入临时文件，EOF 后合并并通知进度。
- 进度上报：服务端定期通过 WS 文本帧下发进度，前端可展示上传进度。

章节来源
- [EvwsServer.cpp:224-246](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L224-L246)
- [EvwsServer.cpp:504-558](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L504-L558)
- [LibWSServer.cpp:453-584](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L453-L584)

### 安全考虑
- TLS 支持：
  - EvwsServer：在 EVWS_HAVE_OPENSSL 条件下创建 SSL_CTX，设置最低 TLS 版本，加载证书与私钥，并通过 bufferevent_openssl_filter_new 注入 TLS。
  - LibWSServer：在启用 SSL 时设置证书与私钥路径，并开启全局 SSL 初始化。
- 身份验证与权限控制：
  - 建议在握手前通过 HTTP 头或查询参数进行鉴权（例如 token、签名），在后端解析后决定是否接受连接。
  - 可在连接建立回调中校验用户权限，拒绝非法连接。
- 数据加密：
  - 传输层使用 TLS 加密；应用层如需额外加密，可对 JSON 载荷进行对称加密后再发送。

章节来源
- [EvwsServer.cpp:96-112](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L96-L112)
- [EvwsServer.cpp:125-180](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L125-L180)
- [LibWSServer.cpp:32-42](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L32-L42)

### 前端集成示例（JavaScript）
- 连接建立：
  - 使用 new WebSocket("wss://host/path") 或 ws:// 进行连接。
  - 监听 onopen、onmessage、onclose、onerror 事件。
- 事件监听与数据绑定：
  - 在 onmessage 中解析 JSON，根据 ActionCode 分发到不同处理器。
  - 将状态变化（连接成功/断开）与 UI 状态绑定。
- 心跳与重连：
  - 前端可定时发送心跳帧（TEXT），或在空闲时发送 ping。
  - 在 onclose 中根据策略进行指数退避重连。
- 文件上传：
  - 使用 file-upload 子协议，先发送 JSON 参数帧，再分片发送二进制帧，最后等待 EOF 与进度回调。

章节来源
- [EvwsServer.cpp:248-283](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L248-L283)
- [LibWSServer.cpp:453-584](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L453-L584)

## 依赖关系分析
- 构建期依赖：
  - websocket.cmake 根据 IPC_WS_BACKEND 选择 evws 或 libwebsockets，并引入对应 include 与源文件。
  - evws 后端需要平台 libevent 与 OpenSSL（可选）。
- 运行期依赖：
  - EvwsServer 依赖 evhttp/evws 与 OpenSSL（TLS）。
  - LibWSServer 依赖 libwebsockets。
  - Nginx 作为反向代理需正确配置 WebSocket 升级头与超时。

```mermaid
graph LR
CMake["websocket.cmake"] --> Evws["EvwsServer.cpp"]
CMake --> Lws["LibWSServer.cpp"]
Evws --> LibEvent["libevent(evws)"]
Evws --> OpenSSL["OpenSSL(TLS)"]
Lws --> LibWebsockets["libwebsockets"]
Nginx["Nginx 反向代理"] --> Server["WebSocketServer"]
```

图表来源
- [websocket.cmake:1-62](file://Hi3516/share/ipc_share/network/websocket/websocket.cmake#L1-L62)
- [EvwsServer.cpp:96-112](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L96-L112)
- [LibWSServer.cpp:32-42](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L32-L42)
- [nginx.conf:267-273](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf#L267-L273)

章节来源
- [websocket.cmake:1-62](file://Hi3516/share/ipc_share/network/websocket/websocket.cmake#L1-L62)

## 性能与优化
- 连接池管理：
  - 后端维护连接集合，EvwsServer 使用互斥锁保护；LibWSServer 使用 vhost 与 clientInfos 列表。
  - 建议在上层实现连接复用与限流，避免过多长连接导致内存增长。
- 消息队列：
  - LibWSServer 使用 per-client 消息队列，在可写回调中批量写出，减少系统调用。
  - EvwsServer 直接写出，但具备背压保护，避免慢客户端拖垮整体。
- 内存优化：
  - 避免在回调中进行大量分配；尽量复用缓冲区。
  - 上传分片写入磁盘，减少内存占用。
- QoS/DSCP：
  - 两端均支持设置 IP_TOS/DSCP，提升管理流量优先级。

章节来源
- [EvwsServer.cpp:560-619](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L560-L619)
- [LibWSServer.cpp:59-102](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L59-L102)
- [EvwsServer.cpp:204-222](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L204-L222)
- [LibWSServer.cpp:218-228](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L218-L228)

## 故障排查指南
- 跨域访问：
  - 确保 Nginx 配置允许跨域头（Access-Control-Allow-*），并在前端正确设置 origin。
- 代理配置：
  - Nginx 必须转发 Upgrade、Connection、Sec-WebSocket-* 头，并设置合理的 proxy_read_timeout 与 proxy_send_timeout。
- 移动端兼容性：
  - 部分移动网络会中断长连接，建议前端实现心跳与重连；必要时使用 wss 提高稳定性。
- 常见问题定位：
  - 查看服务端日志（dlog/lws log）确认握手与帧收发。
  - 检查 TLS 证书与密钥路径是否正确。
  - 确认文件上传路径权限与磁盘空间。

章节来源
- [nginx.conf:267-273](file://Hi3516/hi3516cv610/rootfs_debug_musl_arm/opt/cam/third-party/nginx/conf/nginx.conf#L267-L273)
- [EvwsServer.cpp:125-180](file://Hi3516/share/ipc_share/network/websocket/libevent/EvwsServer.cpp#L125-L180)
- [LibWSServer.cpp:32-42](file://Hi3516/share/ipc_share/network/websocket/libwebsockets/LibWSServer.cpp#L32-L42)

## 结论
IPC_Camera 的 WebSocket 实时通信采用统一封装与双后端实现，兼顾灵活性与可维护性。EvwsServer 提供更强的背压保护与 TLS 支持，LibWSServer 提供成熟的协议回调模型。结合 Nginx 反向代理、心跳保活、断线重连与安全策略，可满足设备端实时事件通知、状态同步与大文件上传等典型场景。实际部署中应关注跨域、代理超时、TLS 配置与移动端兼容性，并根据业务需求优化连接池、消息队列与内存使用。