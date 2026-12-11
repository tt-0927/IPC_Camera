# HTTP API接口

<cite>
**本文引用的文件**   
- [cgi.cpp](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp)
- [cgi.hpp](file://Hi3516/hi3516_ipc/cgi-enc/cgi.hpp)
- [http_sdk_gateway.cpp](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与限流](#性能与限流)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)

## 简介
本文件为 IPC_Camera 设备的 HTTP API 接口文档，聚焦于设备侧的 Web CGI 网关与 HTTP-SDK 转发适配层。文档覆盖以下方面：
- RESTful API 设计规范（URL命名、HTTP方法、状态码约定、错误响应格式）
- 设备控制接口（人脸抓拍/比对配置、目标库管理、人脸人员管理）
- 媒体流控制接口（编码参数、码率、分辨率等实时配置的接入方式说明）
- 认证授权机制（登录流程、权限验证、Token与安全访问控制建议）
- 请求/响应示例（JSON字段、校验规则、业务处理流程）
- API版本管理与向后兼容（HTTP-SDK命令映射、ActionCode透传）
- 性能优化策略、请求限流与缓存机制（实现现状与建议）

## 项目结构
本项目在 Hi3516 平台通过 CGI 进程暴露统一入口，内部通过短连接将请求转交给后端服务；同时提供 HTTP-SDK 通用命令入口，将外部 SDK 命令转换为内部 ActionCode 进行统一处理。

```mermaid
graph TB
Client["客户端"] --> HTTP["CGI处理器<br/>解析请求/构造报文"]
HTTP --> Gateway["HTTP-SDK网关<br/>命令名/码解析与映射"]
HTTP --> Backend["后端服务<br/>按ActionCode分发处理"]
Gateway --> Backend
```

图示来源
- [cgi.cpp:263-279](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L263-L279)
- [http_sdk_gateway.cpp:228-334](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L228-L334)

章节来源
- [cgi.cpp:162-379](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L162-L379)
- [http_sdk_gateway.cpp:18-334](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L18-L334)

## 核心组件
- CGIProcessor：Web请求主处理器，负责读取请求体、构建后端JSON、校验ActionCode、分发到具体处理器并输出响应。
- JsonHelper：JSON解析与生成工具，封装cJSON操作，提供统一的响应结构。
- CommandHandler/JsonCommandHandler/LoginCommandHandler：命令处理器抽象与具体实现，用于将后端返回结果写回HTTP响应。
- NetworkClient：网络发送封装，通过短连接将请求投递给后端服务。
- CHttpSdkGateway：HTTP-SDK命令转发适配层，将URI与方法匹配到的请求转换为内部ActionCode JSON。

章节来源
- [cgi.hpp:122-329](file://Hi3516/hi3516_ipc/cgi-enc/cgi.hpp#L122-L329)
- [cgi.cpp:35-154](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L35-L154)
- [http_sdk_gateway.cpp:18-334](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L18-L334)

## 架构总览
整体请求处理链路如下：
- 客户端发起HTTP请求
- CGI处理器读取环境变量与请求体
- 若命中HTTP-SDK通用入口，则调用网关转换逻辑
- 根据ActionCode路由到对应处理器
- 通过短连接将消息发送至后端服务
- 后端回调中设置CORS头并输出JSON响应

```mermaid
sequenceDiagram
participant C as "客户端"
participant G as "CGI处理器"
participant GW as "HTTP-SDK网关"
participant B as "后端服务"
C->>G : "POST /api/v1/sdk/command"
G->>G : "读取请求体/校验JSON"
G->>GW : "isGatewayRequest()/buildBackendJson()"
GW-->>G : "返回包含ActionCode的JSON"
G->>B : "sendToBackend(ActionCode, JSON)"
B-->>G : "回调执行处理器并输出JSON"
G-->>C : "Content-Type : application/json<br/>标准响应体"
```

图示来源
- [cgi.cpp:222-379](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L222-L379)
- [http_sdk_gateway.cpp:228-334](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L228-L334)

## 详细组件分析

### CGI处理器与请求生命周期
- 读取请求体：限制最大2MB，防止内存溢出；失败时抛出异常。
- 构建后端JSON：优先识别旧ActionCode JSON；否则判断是否HTTP-SDK通用入口，若是则调用网关转换。
- 校验ActionCode：仅允许已注册的Action执行。
- 分发与回调：通过短连接发送到后端，回调中设置CORS头并按ActionCode选择处理器输出JSON。

```mermaid
flowchart TD
Start(["进入processRequest"]) --> ReadBody["readRequestBody()"]
ReadBody --> BuildJson["buildBackendJson()"]
BuildJson --> Validate{"ActionCode有效?"}
Validate --> |否| ErrResp["sendErrorResponse()"]
Validate --> |是| Dispatch["processCommand() -> sendToBackend()"]
Dispatch --> Callback["后端回调execute()"]
Callback --> Output["写入Content-Type与JSON"]
ErrResp --> End(["结束"])
Output --> End
```

图示来源
- [cgi.cpp:222-379](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L222-L379)

章节来源
- [cgi.cpp:222-379](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L222-L379)

### HTTP-SDK网关与命令映射
- 通用入口URI：/api/v1/sdk/command
- 支持方法：POST、PUT
- 命令来源：支持数字命令码或命令名字符串（自动标准化为大写）
- 映射表：将SDK命令码映射到内部ActionCode，并保留业务Data对象
- 默认设备名与用户名：IPC、admin

```mermaid
classDiagram
class CHttpSdkGateway {
+isGatewayUri(strUri) bool
+isGatewayRequest(strMethod, strUri) bool
+resolveSdkCommand(strCommand) int
+sdkCommandToActionCode(nSdkCommand) int
+buildBackendJson(strRequestBody, nActionCode) string
}
class SdkCommandMap_S {
+pCommandName : const char*
+nSdkCommand : int
+nActionCode : int
+pDescription : const char*
}
CHttpSdkGateway --> SdkCommandMap_S : "使用映射表"
```

图示来源
- [http_sdk_gateway.cpp:26-63](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L26-L63)
- [http_sdk_gateway.cpp:228-334](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L228-L334)

章节来源
- [http_sdk_gateway.cpp:228-334](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L228-L334)

### 命令处理器体系
- CommandHandler：定义execute/getActionCode接口
- LoginCommandHandler：处理登录相关（当前实现直接输出XML内容）
- JsonCommandHandler：通用JSON透传处理器，将后端返回JSON原样写出

```mermaid
classDiagram
class CommandHandler {
<<interface>>
+execute(pMsg) int
+getActionCode() int
}
class LoginCommandHandler {
+execute(pMsg) int
+getActionCode() int
}
class JsonCommandHandler {
-m_nActionCode : int
+execute(pMsg) int
+getActionCode() int
}
CommandHandler <|-- LoginCommandHandler
CommandHandler <|-- JsonCommandHandler
```

图示来源
- [cgi.hpp:122-186](file://Hi3516/hi3516_ipc/cgi-enc/cgi.hpp#L122-L186)
- [cgi.cpp:122-154](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L122-L154)

章节来源
- [cgi.hpp:122-186](file://Hi3516/hi3516_ipc/cgi-enc/cgi.hpp#L122-L186)
- [cgi.cpp:122-154](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L122-L154)

### 数据模型与响应格式
- 标准响应结构：包含ActionCode、DeviceName、UserName、Return、Data
- Data字段：业务数据对象，由后端填充
- 错误响应：当发生异常或无效ActionCode时，返回统一错误结构

```mermaid
erDiagram
RESPONSE {
int ActionCode
string DeviceName
string UserName
int Return
object Data
}
```

图示来源
- [cgi.hpp:63-80](file://Hi3516/hi3516_ipc/cgi-enc/cgi.hpp#L63-L80)
- [cgi.cpp:51-87](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L51-L87)

章节来源
- [cgi.hpp:63-80](file://Hi3516/hi3516_ipc/cgi-enc/cgi.hpp#L63-L80)
- [cgi.cpp:51-87](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L51-L87)

### 设备控制接口（人脸识别与目标库）
支持的内部ActionCode（由网关映射与处理器注册可见）：
- 人脸抓拍配置：获取/设置
- 人脸比对配置：设置
- 目标库管理：添加/删除/修改/获取
- 人脸人员管理：添加/删除/修改/获取

这些接口通过HTTP-SDK通用入口提交，或在传统ActionCode JSON下直接调用。

章节来源
- [http_sdk_gateway.cpp:26-63](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L26-L63)
- [cgi.cpp:172-194](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L172-L194)

### 媒体流控制接口（视频编码、码率、分辨率）
- 当前代码未直接暴露媒体流控制的HTTP-SDK命令映射。
- 如需新增，可在HTTP-SDK网关的命令映射表中增加相应条目，并在后端服务中实现对应ActionCode的处理逻辑。
- 建议在网关层保持命令名与ActionCode的双向映射，便于扩展与维护。

章节来源
- [http_sdk_gateway.cpp:26-63](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L26-L63)

### 认证授权机制
- 登录处理器：LoginCommandHandler目前直接输出XML内容，未实现完整的鉴权流程。
- 默认用户与设备名：在响应结构中固定为“admin”和“IPC”。
- Token与安全访问控制：当前实现未包含Token签发、校验与权限控制逻辑。建议在后端服务中引入JWT/OAuth2等方案，并在CGI层增加Authorization头校验与白名单策略。

章节来源
- [cgi.hpp:54-57](file://Hi3516/hi3516_ipc/cgi-enc/cgi.hpp#L54-L57)
- [cgi.cpp:122-137](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L122-L137)

### 请求/响应示例与校验规则
- 通用入口URI：/api/v1/sdk/command
- 支持方法：POST、PUT
- 请求体字段：
  - Command/SdkCommand/SdkCommandName：三选一，指定SDK命令（数字或字符串）
  - Data：业务数据对象（可选）
- 响应体字段：
  - ActionCode：内部动作码
  - DeviceName：设备名称（默认IPC）
  - UserName：用户名（默认admin）
  - Return：返回码（0成功，非0失败）
  - Data：业务数据对象

校验规则：
- JSON必须合法
- 若走HTTP-SDK入口，需包含有效的Command/SdkCommand/SdkCommandName之一
- 请求体大小限制为2MB
- 仅支持已注册的ActionCode

章节来源
- [http_sdk_gateway.cpp:150-220](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L150-L220)
- [cgi.cpp:222-279](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L222-L279)

### API版本管理与向后兼容
- 向后兼容：
  - 支持旧版ActionCode JSON直接透传
  - 新增HTTP-SDK通用入口以兼容SDK调用方
- 版本管理：
  - URI中包含版本号/api/v1/，便于后续演进
  - 命令映射表集中维护，便于扩展新命令而不影响既有行为

章节来源
- [http_sdk_gateway.cpp:22-63](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L63)
- [cgi.cpp:263-279](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L263-L279)

## 依赖关系分析
- CGI处理器依赖：
  - cJSON：JSON解析与序列化
  - shortLink：短连接通信
  - action_code：ActionCode常量定义
  - path_define/IpcRet/dlog：路径、返回码、日志等基础设施
- HTTP-SDK网关依赖：
  - action_code：ActionCode常量
  - cJSON：JSON解析与构造

```mermaid
graph LR
CGI["CGI处理器"] --> CJ["cJSON"]
CGI --> SL["shortLink"]
CGI --> AC["action_code"]
CGI --> IR["IpcRet"]
CGI --> DL["dlog"]
GW["HTTP-SDK网关"] --> CJ
GW --> AC
```

图示来源
- [cgi.hpp:40-47](file://Hi3516/hi3516_ipc/cgi-enc/cgi.hpp#L40-L47)
- [http_sdk_gateway.cpp:15-16](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L15-L16)

章节来源
- [cgi.hpp:40-47](file://Hi3516/hi3516_ipc/cgi-enc/cgi.hpp#L40-L47)
- [http_sdk_gateway.cpp:15-16](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L15-L16)

## 性能与限流
- 请求体大小限制：2MB，避免过大请求导致内存压力
- CORS头设置：每次回调均设置跨域头，确保浏览器跨域访问
- 日志重定向：CGI标准输出与错误输出重定向至文件，便于排错
- 输入清洗：提供sanitizeInputString工具函数，可用于进一步的安全加固
- 限流与缓存：当前实现未内置限流与缓存机制，建议在后端服务或前置代理层实现令牌桶/漏桶限流与热点数据缓存

章节来源
- [cgi.cpp:222-254](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L222-L254)
- [cgi.cpp:305-309](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L305-L309)
- [cgi.cpp:387-447](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L387-L447)

## 故障排查指南
常见问题与定位要点：
- JSON解析失败：检查请求体是否为合法JSON，是否包含必需的Command/SdkCommand/SdkCommandName
- 未支持的ActionCode：确认是否在网关映射表中存在对应映射，或是否使用了旧版ActionCode但未被注册
- 请求体过大：超过2MB将被拒绝，需压缩或分片上传
- CORS跨域问题：确认服务端已设置Access-Control-Allow-*头，且前端请求携带正确Header
- 后端回调未返回：检查短连接通信是否正常，后端服务是否正常运行

章节来源
- [cgi.cpp:203-220](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L203-L220)
- [cgi.cpp:263-279](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L263-L279)
- [cgi.cpp:332-379](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L332-L379)

## 结论
本项目的HTTP API以CGI为统一入口，结合HTTP-SDK网关实现了命令的统一转发与内部ActionCode的分发。现有能力覆盖了人脸识别与目标库管理的设备控制接口，并通过通用入口提供了良好的扩展性。媒体流控制接口尚未暴露，可通过网关映射与后端处理进行扩展。认证授权机制需要进一步完善，建议在后端服务中引入Token与权限控制。性能方面，当前实现了请求体大小限制与日志重定向，可在此基础上引入限流与缓存以提升稳定性与吞吐。