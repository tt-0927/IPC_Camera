# HTTP协议数据结构

<cite>
**本文引用的文件**   
- [tvsdkhttplib.h](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h)
- [httpAuthHandler.h](file://Hi3516/share/ipc_share/network/http/httpAuthHandler.h)
- [http_sdk_gateway.cpp](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp)
- [cgic.h](file://Hi3516/hi3516_ipc/cgi-enc/cgic.h)
- [platform_manager.cpp](file://rv1126/share/ipc_share/control/business/network/platform/platform_manager.cpp)
- [face_capture_http_event_publisher.cpp](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/internal/linkage/face_capture_http_event_publisher.cpp)
- [libevent http.c](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/http.c)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能考虑](#性能考虑)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录](#附录)

## 简介
本文件为 IPC_Camera 项目的 HTTP 协议数据结构文档，聚焦于：
- HTTP 请求与响应的报文格式（请求行、响应行、头部、消息体）
- RESTful API 的数据格式（GET/POST/PUT/DELETE 参数与返回）
- JSON 在 HTTP 传输中的序列化规范（设备配置、状态、告警等）
- multipart/form-data 与 chunked 传输编码
- HTTP 认证相关头字段（Basic、Digest、Bearer Token）
- HTTP 客户端连接池与请求队列的数据结构设计
- HTTP/2 多路复用与数据帧格式的说明

## 项目结构
本项目中 HTTP 相关能力由以下模块共同构成：
- HTTP 服务器与客户端基础库：基于 cpp-httplib 的 tvsdkhttplib.h，提供 Request/Response、路由、线程池、分块传输、multipart/form-data 等能力
- 认证处理：httpAuthHandler.h 实现 Basic/Digest 认证流程与会话管理
- HTTP-SDK 网关：http_sdk_gateway.cpp 将外部 HTTP-SDK 请求转换为内部 ActionCode 调用
- CGI 兼容层：cgic.h 暴露传统 CGI 环境变量与表单解析接口
- 平台侧 JSON 数据构造：platform_manager.cpp 展示设备信息 JSON 字段组织方式
- Bearer Token 使用示例：face_capture_http_event_publisher.cpp 展示 Authorization: Bearer 的使用
- Chunked 传输参考：libevent http.c 展示 Transfer-Encoding: chunked 的发送逻辑

```mermaid
graph TB
Client["HTTP 客户端"] --> Gateway["HTTP-SDK 网关<br/>/api/v1/sdk/command"]
Gateway --> Router["HTTP 路由器<br/>cpp-httplib Server"]
Router --> Auth["认证处理器<br/>Basic/Digest/Bearer"]
Router --> Handler["业务处理器<br/>REST/CGI/文件服务"]
Handler --> Data["JSON 数据模型<br/>设备/状态/告警"]
Handler --> File["文件上传下载<br/>multipart/form-data / chunked"]
```

**图示来源**
- [http_sdk_gateway.cpp:22-24](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L24)
- [tvsdkhttplib.h:1103-1138](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L1103-L1138)
- [httpAuthHandler.h:35-97](file://Hi3516/share/ipc_share/network/http/httpAuthHandler.h#L35-L97)
- [platform_manager.cpp:1064-1200](file://rv1126/share/ipc_share/control/business/network/platform/platform_manager.cpp#L1064-L1200)
- [libevent http.c:3368-3414](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/http.c#L3368-L3414)

**章节来源**
- [tvsdkhttplib.h:1103-1200](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L1103-L1200)
- [httpAuthHandler.h:35-97](file://Hi3516/share/ipc_share/network/http/httpAuthHandler.h#L35-L97)
- [http_sdk_gateway.cpp:22-24](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L24)
- [platform_manager.cpp:1064-1200](file://rv1126/share/ipc_share/control/business/network/platform/platform_manager.cpp#L1064-L1200)
- [libevent http.c:3368-3414](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/http.c#L3368-L3414)

## 核心组件
- HTTP 请求/响应对象
  - Request：包含 method、path、headers、body、params、ranges、form、path_params 等
  - Response：包含 version、status、reason、headers、trailers、body、location 等
- 表单与分片上传
  - FormData/MultipartFormData/FormFields/FormFiles 用于 multipart/form-data
  - ContentProvider/ContentProviderWithoutLength/DataSink 支持流式上传/下载
- 路由与处理器
  - Server::Get/Post/Put/Patch/Delete 注册处理器
  - PathParamsMatcher/RegexMatcher 支持路径参数与正则匹配
- 线程池与任务队列
  - ThreadPool/TaskQueue 提供并发处理与请求队列
- 认证
  - CHttpAuthHandler 支持 Basic/Digest，并维护 nonce/opaque 会话
- SDK 网关
  - 将 HTTP-SDK 请求（Command/SdkCommand/SdkCommandName/Data）映射到内部 ActionCode

**章节来源**
- [tvsdkhttplib.h:583-842](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L583-L842)
- [tvsdkhttplib.h:913-1007](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L913-L1007)
- [tvsdkhttplib.h:1025-1095](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L1025-L1095)
- [httpAuthHandler.h:35-97](file://Hi3516/share/ipc_share/network/http/httpAuthHandler.h#L35-L97)
- [http_sdk_gateway.cpp:286-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L286-L335)

## 架构总览
下图展示一次典型 HTTP-SDK 命令转发的端到端流程：客户端发起 POST/PUT 到统一入口，网关解析 JSON 并转换为内部 ActionCode，交由后端处理。

```mermaid
sequenceDiagram
participant Client as "HTTP 客户端"
participant Gateway as "HTTP-SDK 网关"
participant Router as "HTTP 路由器"
participant Auth as "认证处理器"
participant Backend as "内部业务处理器"
Client->>Gateway : POST /api/v1/sdk/command {Command/SdkCommand/SdkCommandName, Data}
Gateway->>Gateway : 解析 Command/SdkCommand/SdkCommandName
Gateway->>Backend : 构造 {ActionCode, SdkCommand, SdkCommandName, DeviceName, UserName, Data}
Backend-->>Gateway : 业务结果
Gateway-->>Client : JSON 响应
```

**图示来源**
- [http_sdk_gateway.cpp:22-24](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L24)
- [http_sdk_gateway.cpp:286-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L286-L335)

**章节来源**
- [http_sdk_gateway.cpp:22-24](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L24)
- [http_sdk_gateway.cpp:286-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L286-L335)

## 详细组件分析

### HTTP 请求与响应报文格式
- 请求行
  - 方法：GET/HEAD/POST/PUT/DELETE/CONNECT/OPTIONS/TRACE/PATCH/PRI
  - 目标：URI（含 path 与 query）
  - 版本：HTTP/1.1 或 HTTP/1.0
- 响应行
  - 版本：HTTP/1.1
  - 状态码：标准状态码集合（如 200、201、206、302、400、401、403、404、500 等）
  - 原因短语：对应状态码的描述
- 头部
  - 通用：Host、User-Agent、Accept、Authorization、Cookie、Referer、Content-Type、Content-Length、Transfer-Encoding、Range、If-None-Match、ETag 等
  - 自定义：根据业务需要扩展
- 消息体
  - JSON：application/json
  - 表单：multipart/form-data
  - 二进制：根据 content_type 指定
  - 分块：Transfer-Encoding: chunked

```mermaid
flowchart TD
Start(["接收请求"]) --> ParseLine["解析请求行<br/>method/path/version"]
ParseLine --> ParseHeaders["读取头部字段"]
ParseHeaders --> BodyType{"消息体类型？"}
BodyType --> |JSON| ParseJSON["解析 application/json"]
BodyType --> |表单| ParseMultipart["解析 multipart/form-data"]
BodyType --> |二进制| ReadBinary["按 Content-Length 读取"]
ParseJSON --> Route["路由匹配"]
ParseMultipart --> Route
ReadBinary --> Route
Route --> Handle["调用处理器"]
Handle --> WriteResp["写入响应行/头部/消息体"]
WriteResp --> End(["结束"])
```

**图示来源**
- [tvsdkhttplib.h:8085-8130](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L8085-L8130)
- [tvsdkhttplib.h:8977-9015](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L8977-L9015)

**章节来源**
- [tvsdkhttplib.h:8085-8130](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L8085-L8130)
- [tvsdkhttplib.h:8977-9015](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L8977-L9015)

### RESTful API 数据格式
- 通用约定
  - URL：RESTful 风格，路径参数通过 :param 捕获
  - 方法：GET 查询、POST 创建、PUT 更新、DELETE 删除
  - 请求体：JSON；查询参数：URL query string
  - 响应体：JSON，包含 code/message/data 等字段（具体以业务为准）
- 路径参数
  - 通过 PathParamsMatcher 捕获，存入 Request::path_params
- 查询参数
  - 通过 Params（multimap）访问

```mermaid
classDiagram
class Request {
+string method
+string path
+string matched_route
+Params params
+Headers headers
+Headers trailers
+string body
+string remote_addr
+int remote_port
+string local_addr
+int local_port
+string version
+string target
+MultipartFormData form
+Ranges ranges
+Match matches
+unordered_map~string,string~ path_params
}
class Response {
+string version
+int status
+string reason
+Headers headers
+Headers trailers
+string body
+string location
}
Request <.. Response : "HTTP 交互"
```

**图示来源**
- [tvsdkhttplib.h:720-842](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L720-L842)

**章节来源**
- [tvsdkhttplib.h:720-842](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L720-L842)
- [tvsdkhttplib.h:1039-1095](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L1039-L1095)

### JSON 序列化规范（设备配置、状态、告警）
- 设备信息 JSON 字段示例（来自 platform_manager.cpp）
  - sn、name、ip、port、account、password、protocol、resolution、storage、use_storage、type_id、version、mac_address、live_url、playback_url、updated_at、created_at、id、device_uuid
- 告警事件推送
  - 使用 Authorization: Bearer Token 进行鉴权
  - 事件载荷遵循业务定义的 JSON schema（例如 face capture 事件）

```mermaid
erDiagram
DEVICE {
string sn
string name
string ip
int port
string account
string password
string protocol
string resolution
string storage
string use_storage
int type_id
string version
string mac_address
string live_url
string playback_url
string updated_at
string created_at
int id
string device_uuid
}
```

**图示来源**
- [platform_manager.cpp:1064-1200](file://rv1126/share/ipc_share/control/business/network/platform/platform_manager.cpp#L1064-L1200)

**章节来源**
- [platform_manager.cpp:1064-1200](file://rv1126/share/ipc_share/control/business/network/platform/platform_manager.cpp#L1064-L1200)
- [face_capture_http_event_publisher.cpp:133](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/internal/linkage/face_capture_http_event_publisher.cpp#L133)

### multipart/form-data 与 chunked 传输
- multipart/form-data
  - 表单字段：FormFields（name/content/headers）
  - 文件字段：FormFiles（name/content/filename/content_type/headers）
  - MultipartFormData 提供 get_field/get_file 等便捷访问
- chunked 传输
  - 当无 Content-Length 且需要发送主体时，优先使用 Transfer-Encoding: chunked
  - 每段长度以十六进制表示，后跟 CRLF，最后以长度为 0 的分块结束

```mermaid
flowchart TD
A["开始上传"] --> B["设置 Content-Type: multipart/form-data; boundary=..."]
B --> C["逐字段输出 --boundary\r\nContent-Disposition: form-data; name=..."]
C --> D{"是否文件？"}
D --> |是| E["追加 filename/content-type 等头部"]
D --> |否| F["直接输出文本内容"]
E --> G["输出文件二进制数据"]
F --> H["输出文本数据"]
G --> I["继续下一个字段"]
H --> I
I --> J["输出 --boundary--\r\n"]
J --> K["结束"]
```

**图示来源**
- [tvsdkhttplib.h:596-636](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L596-L636)
- [libevent http.c:3368-3414](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/http.c#L3368-L3414)

**章节来源**
- [tvsdkhttplib.h:596-636](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L596-L636)
- [libevent http.c:3368-3414](file://Hi3516/share/cam_share/media/ipc_rtspserver/third_party/libevent/http.c#L3368-L3414)

### HTTP 认证相关数据结构
- Basic 认证
  - Authorization: Basic base64(username:password)
  - 未认证时返回 401，并在 WWW-Authenticate 中携带 realm
- Digest 认证
  - 服务端生成 nonce/opaque/realm/algorithm/qop
  - 客户端计算 response = MD5(H(A1):nonce:...) 或 SHA-256/SHA-512
  - 会话存储：DigestAuthSession（realm、last_active、client_ip、last_nc）
- Bearer Token
  - Authorization: Bearer <token>
  - 常用于第三方平台回调或事件推送

```mermaid
classDiagram
class CHttpAuthHandler {
+set_auth_info(realm,user,passwd)
+handle_authentication(req,res) bool
+handle_digest_auth(req,res) bool
+handle_basic_auth(req,res) bool
+detect_auth_type(auth_header) AuthType
-send_challenge(res,stale)
-send_basic_challenge(res)
-generate_nonce() string
-generate_opaque() string
-parse_digest_header(header,params) bool
-verify_digest_auth(req,params) bool
-calculate_digest_response(username,password,method,params) string
-md5_hex(input) string
-base64_decode(encoded) string
-verify_session(nonce) bool
-save_session(nonce,opaque) void
-cleanup_expired_sessions() void
-realm_ string
-user_passwords_ map
-sessions_ map
-sessions_mutex_ mutex
-supported_auth_types_ vector
}
class DigestParams {
+string username
+string realm
+string nonce
+string uri
+string response
+string qop
+string nc
+string cnonce
+string opaque
}
class DigestAuthSession {
+string realm
+time_t last_active
+string client_ip
+uint32_t last_nc
}
CHttpAuthHandler --> DigestParams : "解析/验证"
CHttpAuthHandler --> DigestAuthSession : "会话管理"
```

**图示来源**
- [httpAuthHandler.h:35-119](file://Hi3516/share/ipc_share/network/http/httpAuthHandler.h#L35-L119)
- [tvsdkhttplib.h:6639-6677](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L6639-L6677)

**章节来源**
- [httpAuthHandler.h:35-119](file://Hi3516/share/ipc_share/network/http/httpAuthHandler.h#L35-L119)
- [tvsdkhttplib.h:6639-6677](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L6639-L6677)

### HTTP-SDK 网关数据模型
- 输入 JSON 字段
  - Command/SdkCommand/SdkCommandName（三选一）
  - Data（可选，业务负载）
- 内部转换
  - 将 Command/SdkCommand/SdkCommandName 解析为 SdkCommand 数值
  - 映射为内部 ActionCode
  - 构造后端 JSON：{ActionCode, SdkCommand, SdkCommandName, DeviceName, UserName, Data}

```mermaid
flowchart TD
In["原始请求体 JSON"] --> ParseCmd["解析 Command/SdkCommand/SdkCommandName"]
ParseCmd --> MapAction["映射为 ActionCode"]
MapAction --> BuildBody["构造后端 JSON<br/>ActionCode/SdkCommand/SdkCommandName/DeviceName/UserName/Data"]
BuildBody --> Out["转发至内部处理器"]
```

**图示来源**
- [http_sdk_gateway.cpp:154-186](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L154-L186)
- [http_sdk_gateway.cpp:286-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L286-L335)

**章节来源**
- [http_sdk_gateway.cpp:154-186](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L154-L186)
- [http_sdk_gateway.cpp:286-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L286-L335)

### CGI 兼容层
- 暴露 CGI 环境变量（如 REQUEST_METHOD、CONTENT_TYPE、QUERY_STRING、REMOTE_ADDR 等）
- 提供表单解析函数（字符串、整数、浮点、多选、单选、文件上传等）
- 适用于遗留 CGI 应用迁移

**章节来源**
- [cgic.h:24-75](file://Hi3516/hi3516_ipc/cgi-enc/cgic.h#L24-L75)
- [cgic.h:96-186](file://Hi3516/hi3516_ipc/cgi-enc/cgic.h#L96-L186)

### HTTP/2 多路复用与数据帧格式
- 多路复用
  - 单 TCP 连接上并行多个请求/响应流
  - 通过流标识符（stream ID）区分不同请求
- 数据帧
  - HEADERS：头部帧
  - DATA：数据帧
  - SETTINGS：设置帧
  - WINDOW_UPDATE：流量控制帧
  - PING/PONG：心跳探测
  - RST_STREAM/CANCEL_STREAM：错误与取消
- 本项目中 libwebsockets 抽象协议层定义了可复用流标志位（MUXABLE_STREAM），可用于指示底层支持类似 HTTP/2 的多路复用能力

```mermaid
graph LR
Conn["TCP 连接"] --> Stream1["Stream 1 (GET /api/1)"]
Conn --> Stream2["Stream 2 (POST /api/2)"]
Conn --> Stream3["Stream 3 (GET /api/3)"]
Stream1 --> Frames1["HEADERS/DATA/SETTINGS/WINDOW_UPDATE"]
Stream2 --> Frames2["HEADERS/DATA/SETTINGS/WINDOW_UPDATE"]
Stream3 --> Frames3["HEADERS/DATA/SETTINGS/WINDOW_UPDATE"]
```

**图示来源**
- [protocols.h:25-65](file://Hi3516/share/cam_share/communication/network/websocket/include/libwebsockets/abstract/protocols.h#L25-L65)

**章节来源**
- [protocols.h:25-65](file://Hi3516/share/cam_share/communication/network/websocket/include/libwebsockets/abstract/protocols.h#L25-L65)

## 依赖关系分析
- 组件耦合
  - HTTP-SDK 网关依赖 cJSON 进行 JSON 解析与序列化
  - 认证处理器依赖 httplib::Request/Response 与加密工具（MD5/SHA）
  - 路由与处理器依赖 cpp-httplib 的 Server/Matcher
  - 文件上传下载依赖 multipart/form-data 与 chunked 传输
- 外部依赖
  - OpenSSL（可选，用于 TLS）
  - zlib/brotli/zstd（可选，用于压缩）
  - libevent（参考实现 chunked 传输）

```mermaid
graph TB
Gateway["HTTP-SDK 网关"] --> JSON["cJSON"]
Gateway --> Router["cpp-httplib Server"]
Router --> Auth["认证处理器"]
Router --> Handler["业务处理器"]
Handler --> File["multipart/form-data / chunked"]
Auth --> Crypto["MD5/SHA/Base64"]
```

**图示来源**
- [http_sdk_gateway.cpp:15-16](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L15-L16)
- [httpAuthHandler.h:35-97](file://Hi3516/share/ipc_share/network/http/httpAuthHandler.h#L35-L97)
- [tvsdkhttplib.h:1103-1138](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L1103-L1138)

**章节来源**
- [http_sdk_gateway.cpp:15-16](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L15-L16)
- [httpAuthHandler.h:35-97](file://Hi3516/share/ipc_share/network/http/httpAuthHandler.h#L35-L97)
- [tvsdkhttplib.h:1103-1138](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L1103-L1138)

## 性能考虑
- 连接复用
  - Keep-Alive 超时与最大连接数可通过 Server 配置调整
- 线程池
  - ThreadPool 支持最大排队请求数限制，避免内存耗尽
- 分块传输
  - 大文件上传/下载建议使用 chunked，降低内存峰值
- 压缩
  - 启用 zlib/brotli/zstd 压缩可降低带宽占用（需权衡 CPU）
- 超时与限流
  - 合理设置 read/write/idle 超时，防止慢客户端占用资源

**章节来源**
- [tvsdkhttplib.h:45-186](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L45-L186)
- [tvsdkhttplib.h:913-1007](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L913-L1007)

## 故障排查指南
- 常见错误
  - 无效请求行/方法/版本：检查 parse_request_line 与支持的 methods 集合
  - 头部过长/过多：检查 HEADER_MAX_LENGTH/HEADER_MAX_COUNT
  - 载荷过大：检查 PAYLOAD_MAX_LENGTH
  - 认证失败：检查 Basic/Digest 参数与 nonce 会话
- 调试建议
  - 启用 error_logger 记录错误上下文
  - 使用 logger 打印请求/响应摘要
  - 对 multipart/form-data 与 chunked 传输增加分段日志

**章节来源**
- [tvsdkhttplib.h:844-882](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L844-L882)
- [tvsdkhttplib.h:8085-8130](file://SDK/af_sdk/sdk_share/tools/http/tvsdkhttplib.h#L8085-L8130)
- [httpAuthHandler.h:73-97](file://Hi3516/share/ipc_share/network/http/httpAuthHandler.h#L73-L97)

## 结论
本项目基于 cpp-httplib 构建了完整的 HTTP 服务器与客户端能力，并通过认证处理器、HTTP-SDK 网关、CGI 兼容层与平台侧 JSON 数据构造，形成了从接入到业务的完整链路。针对大文件传输与实时性场景，提供了 multipart/form-data 与 chunked 传输方案；同时支持 Basic/Digest/Bearer Token 多种认证方式。对于 HTTP/2，虽未在核心代码中直接实现，但通过 libwebsockets 抽象协议层展示了多路复用的概念与标志位，便于后续扩展。

## 附录
- 常用状态码
  - 2xx：成功（200、201、206）
  - 3xx：重定向（302、304）
  - 4xx：客户端错误（400、401、403、404、413、415）
  - 5xx：服务端错误（500、502、503）
- 常用头部
  - Authorization、WWW-Authenticate、Content-Type、Content-Length、Transfer-Encoding、Range、ETag、If-None-Match、Cookie、Set-Cookie

[本节为通用说明，不直接分析具体文件]