# HTTP RESTful API

<cite>
**本文引用的文件**   
- [cgi.cpp](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp)
- [http_sdk_gateway.cpp](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp)
- [action_code.h](file://Hi3516/share/ipc_share/common/action_code.h)
- [main.cpp（HTTP人脸客户端示例）](file://SDK/af_sdk/sdk_client/demo/BG6_ZHSJ/http_face/main.cpp)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细接口说明](#详细接口说明)
6. [依赖关系分析](#依赖关系分析)
7. [性能与限制](#性能与限制)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：版本与兼容性](#附录版本与兼容性)

## 简介
本文件为 IPC_Camera 设备的 HTTP RESTful API 文档，聚焦设备侧对外暴露的 Web CGI 入口与“HTTP-SDK”命令转发机制。该实现以统一的 JSON 报文在 HTTP 层承载内部 ActionCode 指令，既支持传统的 ActionCode 直传模式，也支持通过 /api/v1/sdk/command 统一入口进行 SDK 命令名或编号转发的模式。

- 协议形态：HTTP + JSON
- 统一入口：/api/v1/sdk/command（POST/PUT）
- 认证方式：当前 CGI 层未实现鉴权校验；CORS 已开放
- 安全建议：生产环境应结合反向代理或网关进行鉴权、限流与审计

## 项目结构
设备侧 HTTP 处理链路主要由以下模块组成：
- Web CGI 处理器：负责解析请求体、构造后端任务、分发到内部业务
- HTTP-SDK 网关：将外部 SDK 命令映射为内部 ActionCode
- 内部动作码定义：集中管理所有业务命令编号与语义

```mermaid
graph TB
Client["客户端"] --> HTTP["HTTP 服务器<br/>CGI 入口"]
HTTP --> Processor["CGIProcessor<br/>请求解析/路由"]
Processor --> Gateway["CHttpSdkGateway<br/>命令映射"]
Processor --> Backend["内部业务总线<br/>ActionCode 分发"]
Backend --> Services["视频/AI/系统等服务"]
```

图示来源
- [cgi.cpp:162-377](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L162-L377)
- [http_sdk_gateway.cpp:22-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L335)
- [action_code.h:114-1214](file://Hi3516/share/ipc_share/common/action_code.h#L114-L1214)

章节来源
- [cgi.cpp:162-377](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L162-L377)
- [http_sdk_gateway.cpp:22-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L335)
- [action_code.h:114-1214](file://Hi3516/share/ipc_share/common/action_code.h#L114-L1214)

## 核心组件
- CGIProcessor：统一接收 HTTP 请求，读取并校验 JSON，兼容旧式 ActionCode 报文与 HTTP-SDK 转发模式，设置 CORS 头，并将请求发送到内部短连接总线。
- CHttpSdkGateway：提供 /api/v1/sdk/command 的统一入口，解析 Command/SdkCommand/SdkCommandName，将其标准化后映射为内部 ActionCode，并封装 Data 透传给后端。
- ActionCode 枚举：集中定义全部内部命令编号，包括设备信息、网络、录制、抓图、AI 等能力。

章节来源
- [cgi.cpp:162-377](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L162-L377)
- [http_sdk_gateway.cpp:22-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L335)
- [action_code.h:114-1214](file://Hi3516/share/ipc_share/common/action_code.h#L114-L1214)

## 架构总览
下图展示一次典型 HTTP-SDK 请求的处理流程：从客户端发起 POST/PUT 到统一入口，经 CGI 解析、网关映射，最终由内部业务处理并返回 JSON。

```mermaid
sequenceDiagram
participant C as "客户端"
participant H as "HTTP/CGI"
participant P as "CGIProcessor"
participant G as "CHttpSdkGateway"
participant B as "内部业务总线"
participant S as "具体服务"
C->>H : POST /api/v1/sdk/command
H->>P : 读取请求体
P->>P : 校验JSON结构
alt 兼容旧ActionCode
P->>B : 直接分发ActionCode
else HTTP-SDK模式
P->>G : 解析Command/SdkCommand/SdkCommandName
G-->>P : 返回ActionCode+Data
P->>B : 分发ActionCode+Data
end
B->>S : 执行业务逻辑
S-->>B : 返回结果
B-->>P : 回调响应
P-->>C : application/json 响应
```

图示来源
- [cgi.cpp:256-377](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L256-L377)
- [http_sdk_gateway.cpp:150-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L150-L335)

## 详细接口说明

### 通用约定
- 基础路径
  - HTTP-SDK 统一入口：/api/v1/sdk/command
- 支持的 HTTP 方法
  - POST、PUT（GET/OPTIONS 用于探测与跨域预检）
- 请求体格式
  - Content-Type: application/json
  - 两种模式：
    - 传统模式：直接携带 { "ActionCode": <number>, ... }
    - HTTP-SDK 模式：携带 { "Command": "<name>|<number>", "Data": {...} }
      - Command 可为字符串命令名或十进制数字
      - 若未提供 Data，则默认使用根对象去掉路由字段后的内容作为 Data
- 响应体格式
  - Content-Type: application/json
  - 标准结构：{ "ActionCode": <number>, "DeviceName": "IPC", "UserName": "admin", "Return": <code>, "Data": {...} }
- 状态码
  - HTTP 状态码：200 表示 CGI 成功处理；业务错误通过 Return 字段表达
  - Return 非 0 表示业务失败，具体含义由对应 ActionCode 的业务实现决定
- 跨域与安全
  - 已开启 CORS：Access-Control-Allow-Origin: *
  - 当前 CGI 层未做身份鉴权；建议在网关层补充鉴权与访问控制

章节来源
- [cgi.cpp:196-220](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L196-L220)
- [cgi.cpp:256-377](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L256-L377)
- [http_sdk_gateway.cpp:22-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L335)

### HTTP-SDK 统一入口
- URL：/api/v1/sdk/command
- 方法：POST、PUT
- 请求体字段
  - Command：字符串命令名或十进制数字
  - SdkCommand：可选，数字命令码
  - SdkCommandName：可选，字符串命令名
  - Data：业务数据对象（可选；缺省时自动提取根对象去除路由字段）
- 行为
  - 将 Command/SdkCommand/SdkCommandName 标准化并解析为内部 ActionCode
  - 将 Data 原样透传至后端
  - 返回标准 JSON 响应

章节来源
- [http_sdk_gateway.cpp:22-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L335)

### 设备管理 API（ActionCode 视角）
以下为设备侧可识别的内部 ActionCode 分类与常用项。调用方通过 HTTP-SDK 或直接发送包含 ActionCode 的 JSON 来触发相应功能。

- 基本信息
  - AC_GET_DEVICE_INFO：获取设备基本信息
  - AC_SET_DEVICE_INFO：修改设备基本信息
- 时间与时钟
  - AC_GET_TIME_INFO：获取时间配置
  - AC_SET_TIME_INFO：修改时间配置
  - AC_GET_NOW_TIME：获取当前时间
  - AC_TEST_NTPSERVER：NTP 服务器测试
- 串口与外设
  - AC_GET_SERIAL_INFO / AC_SET_SERIAL_INFO：232 串口配置
  - AC_GET_485_SERIAL_INFO / AC_SET_485_SERIAL_INFO：485 串口配置
  - AC_GET_PERIPHERAL_INFO / AC_SET_PERIPHERAL_INFO：外设设置
- 本机与网页插件
  - AC_GET_DEVICE_CONFIG / AC_SET_DEVICE_CONFIG：本机配置
  - AC_GET_WEB_PLUGIN_PARAM / AC_SET_WEB_PLUGIN_PARAM：网页插件参数
- 智能资源分配
  - AC_GET_SMART_EVENT_ENABLE_STATUS / AC_SET_SMART_EVENT_ENABLE_STATUS：智能事件启用情况
- 元数据
  - AC_GET_METADATA_CONFIG / AC_SET_METADATA_CONFIG：Metadata 配置
- 网页功能开关
  - AC_GET_WEB_FEATURE_CONFIG：网页功能配置（只读）

章节来源
- [action_code.h:715-756](file://Hi3516/share/ipc_share/common/action_code.h#L715-L756)

### 视频与录制 API（ActionCode 视角）
- 预览与对讲
  - AC_GET_PREVIEW_INFO / AC_SET_PREVIEW_INFO：预览信息
  - AC_GET_COLLECT_AUDIO_INFO / AC_SET_INTERCOM_INFO / AC_GET_INTERCOM_INFO / AC_SET_BROADCAST_INFO / AC_GET_INTERCOM_AND_BROADCAST_STATUS：采集音频、对讲、广播与控制
- 回放
  - AC_SET_REPLAY_LAYOUT_INFO / AC_SET_REPLAY_FILE / AC_SET_REPLAY_PLAY / AC_SET_REPLAY_SEEK / AC_SET_REPLAY_SPEED / AC_GET_REPLAY_MEDIA_INFO / AC_GET_REPLAY_IPC_LIST / AC_SET_REPLAY_DIGITAL_ZOOM / AC_SET_REPLAY_VOICE / AC_SET_REPLAY_ADAPT_RES / AC_ADD_LABEL / AC_SET_LOCK / AC_PLAY_FILE / AC_GET_VIDEO_TIME / AC_SET_REPLAY_INFO / AC_SET_REPLAY_START / AC_SET_REPLAY_PAUSE / AC_SET_REPLAY_STOP：回放相关控制
- 录制
  - AC_CONTROL_RECORD_INFO / AC_CONTROL_VIDEO_CONFIG / AC_CONTROL_AUDIO_CONFIG / AC_STREAM_VIDEO_DATE / AC_STREAM_AUDIO_DATE / AC_NOTICE_RECORD_FILE_INFO / AC_DEL_RECORD_FILE_INFO / AC_SET_RECORD_FILE_INFO / AC_FIND_RECORD_FILE_INFO / AC_NOTICE_RECORD_TS_FILE_INFO / AC_NOTICE_RECORD_EXCEPTION / AC_GET_HUMAN_RECORD / AC_SET_HUMAN_RECORD / AC_DOWNLOAD_RECORD_FILE / AC_NOTICE_DOWNLOAD_RECORD_PROGRESS / AC_NOTICE_RECORD_AUDIO_RESTART / AC_GET_RECORD_ADVANCED_PARAM / AC_SET_RECORD_ADVANCED_PARAM / AC_GET_RECORD_SCHEDULE / AC_SET_RECORD_SCHEDULE / AC_GET_RECORD_STATUS：录制配置、数据流、文件管理与状态查询
- 抓图
  - AC_GET_CAPTURE_PLAN_INFO / AC_SET_CAPTURE_PLAN_INFO / AC_GET_CAPTURE_PARAM_INFO / AC_SET_CAPTURE_PARAM_INFO：抓图计划与参数

章节来源
- [action_code.h:630-690](file://Hi3516/share/ipc_share/common/action_code.h#L630-L690)
- [action_code.h:1082-1151](file://Hi3516/share/ipc_share/common/action_code.h#L1082-L1151)

### AI 功能 API（ActionCode 视角）
- 人脸抓拍与比对
  - AC_GET_FACE_CAPTURE_INFO / AC_SET_FACE_CAPTURE_INFO：人脸抓拍配置
  - AC_GET_FACE_CAPTURE_OVERLAY_INFO_INFO / AC_SET_FACE_CAPTURE_OVERLAY_INFO_INFO：人脸抓拍叠加信息
  - AC_PUSH_FACE_CAPTURE_INFO / AC_SET_PUSH_FACE_CAPTURE_INFO：推送人脸抓拍信息
  - AC_SET_FACE_COMPARE_INFO / AC_GET_FACE_COMPARE_INFO：人脸比对配置
- 人脸识别
  - AC_GET_FACE_RECOGNITION_INFO / AC_SET_FACE_RECOGNITION_INFO：人脸识别配置
- 目标库与人员管理
  - AC_ADD_TARGET_LIB / AC_DEL_TARGET_LIB / AC_SET_TARGET_LIB / AC_GET_TARGET_LIB：目标库增删改查
  - AC_ADD_FACE_INFO / AC_DEL_FACE_INFO / AC_SET_FACE_INFO / AC_GET_FACE_INFO / AC_DEL_FACE_FILE / AC_CLEAR_FACE_DATABASE：人脸人员信息与特征库管理
- 其他智能检测
  - 大量场景智能与行为分析相关 ActionCode（如烟火、拥堵、跌倒、玩手机、安全帽等），均通过 GET/SET 配置类命令进行启用与参数调整

章节来源
- [action_code.h:341-398](file://Hi3516/share/ipc_share/common/action_code.h#L341-L398)
- [action_code.h:1045-1064](file://Hi3516/share/ipc_share/common/action_code.h#L1045-L1064)
- [action_code.h:456-552](file://Hi3516/share/ipc_share/common/action_code.h#L456-L552)

### 系统运维与升级 API（ActionCode 视角）
- 系统维护
  - AC_REBOOT / AC_RESET_SIMPLE / AC_RESET_COMPLETELY：重启与重置
  - AC_EXPORT_DEVICE_PARAM / AC_IMPORT_DEVICE_PARAM：导出/导入设备参数
  - AC_FIND_LOG / AC_EXPORT_LOG：查找与导出日志
  - AC_UPLOAD_OPERATION_LOG：上传运维日志
- 升级
  - AC_DO_UPGRADE / AC_CHECK_UPGRADE / AC_SET_UPGRADE / AC_GET_UPGRADE_MAINTAIN / AC_SET_UPGRADE_MAINTAIN / AC_GET_UPGRADE_STATUS / AC_DOWNLOAD_GRADEPACK：执行升级、检查版本、设置与维护、下载升级包
- 安全与服务
  - AC_GET_SECURITY_SERVICES_INFO / AC_SET_SECURITY_SERVICES_INFO：安全服务配置
  - AC_GET_HTTPS_INFO / AC_CONFIG_HTTPS_INFO：HTTPS 配置
  - AC_GET_AUTH_METHOD / AC_SET_AUTH_METHOD：认证方式配置

章节来源
- [action_code.h:758-800](file://Hi3516/share/ipc_share/common/action_code.h#L758-L800)
- [action_code.h:883-890](file://Hi3516/share/ipc_share/common/action_code.h#L883-L890)

### 网络与平台集成（ActionCode 视角）
- 网络配置
  - AC_GET_NETWORK_INFO / AC_SET_NETWORK_INFO：网络配置
  - AC_GET_PORT_INFO / AC_SET_PORT_INFO：端口配置
  - AC_GET_PORT_MAP_INFO / AC_SET_PORT_MAP_INFO：端口映射
  - AC_GET_DDNS_INFO / AC_SET_DDNS_INFO：DDNS
  - AC_GET_PPPOE_INFO / AC_SET_PPPOE_INFO：PPPOE
  - AC_GET_LOG_SERVER_INFO / AC_SET_LOG_SERVER_INFO：日志服务器
  - AC_GET_SNMP_INFO / AC_SET_SNMP_INFO：SNMP
  - AC_GET_EAMIL_INFO / AC_SET_EAMIL_INFO：Email
  - AC_TEST_EAMIL：Email 测试
  - AC_GET_INTEGRATION_PROTO_INFO / AC_SET_INTEGRATION_PROTO_INFO：集成协议
  - AC_GET_ONVIF_INFO / AC_SET_ONVIF_INFO：ONVIF 配置
  - AC_GET_QOS_INFO / AC_SET_QOS_INFO：QoS
  - AC_GET_BONJOUR_INFO / AC_SET_BONJOUR_INFO：Bonjour
- 证书与信任链
  - AC_GET_TRUST_CA_INFO / AC_INSTALL_TRUST_CA_FILE / AC_DELETE_TRUST_CA_FILE / AC_DOWNLOAD_TRUST_CA_FILE：受信任 CA 证书
  - AC_GET_DEVICE_CA_INFO / AC_INSTALL_DEVICE_CA_FILE / AC_DELETE_DEVICE_CA_FILE / AC_DOWNLOAD_DEVICE_CA_FILE / AC_CREATE_REQUEST_CA_FILE / AC_CREATE_INSTALL_DEVICE_CA_FILE / AC_DELETE_REQUEST_CSR_FILE：设备证书与 CSR
- 平台接入
  - AC_PLATFORM_CONN / AC_PLATFORM_STOREDEVICE / AC_PLATFORM_GETINFO：平台连接与信息管理

章节来源
- [action_code.h:812-953](file://Hi3516/share/ipc_share/common/action_code.h#L812-L953)
- [action_code.h:965-969](file://Hi3516/share/ipc_share/common/action_code.h#L965-L969)

### 事件检索与算法（ActionCode 视角）
- 事件检索
  - AC_SEARCH_BY_RECORD_TYPE / AC_SEARCH_BY_EVENT_TYPE / AC_SEARCH_BY_VEHICLE_INFO / AC_SEARCH_BY_CHANNEL_ID / AC_SEARCH_BY_DATE / AC_SEARCH_BY_TIME / AC_SEARCH_BY_IMAGE / AC_SEARCH_BY_PERSON_FACE / AC_SEARCH_FACE_COMPARE / AC_FACE_COMPARE_BY_IMAGE / AC_SEARCH_BY_LABLE / AC_FACE_COMPARE_BY_2IMAGE / AC_SEARCH_BY_RECORD_TS_TYPE：多条件检索
  - AC_DOWNLOAD_IMAGE_FILE_INFO：下载图片文件信息
- 算法规则
  - AC_CLEAR_RULE / AC_SET_EVENT_RULE / AC_GET_EVENT_RULE / AC_GET_PERIMETER_EVENT_MODE / AC_SET_PERIMETER_EVENT_MODE / AC_GET_SMART_EVENT_INFO / AC_CLEAR_SMART_EVENT / AC_SET_ALGORITHM_CONFIG / AC_SET_ALL_ALGORITHM_CONFIG / AC_GET_ALL_ALGORITHM_CONFIG：规则与算法配置

章节来源
- [action_code.h:970-1043](file://Hi3516/share/ipc_share/common/action_code.h#L970-L1043)

### 存储与激活（ActionCode 视角）
- 存储管理
  - AC_GET_STORAGE_MANAGE_INFO / AC_SET_STORAGE_MANAGE_INFO：存储管理参数
  - AC_INIT_SD_CARD / AC_GET_SD_CARD_STATUS：SD 卡格式化与状态
- 设备激活
  - AC_GET_REGISTER_INFO / AC_SET_REGISTRATION_CODE / AC_SET_ACTIVATIONPWD / AC_REGISTER_GET_TIMEINFO / AC_MANUAL_TIMECONFIG / AC_MANUAL_NETWORKCONFIG / AC_GET_ACTIVATIONINFO / AC_AUTO_CONFIG_NETWORK：注册、密码、时间与网络配置

章节来源
- [action_code.h:1153-1183](file://Hi3516/share/ipc_share/common/action_code.h#L1153-L1183)

### 请求与响应示例

- 传统模式（直接携带 ActionCode）
  - 请求
    - URL：任意 CGI 入口（例如 /cgi-bin/xxx）
    - Method：POST
    - Body：{"ActionCode": 4000, "Data": {"key": "value"}}
  - 响应
    - Status：200
    - Body：{"ActionCode": 4000, "DeviceName": "IPC", "UserName": "admin", "Return": 0, "Data": {...}}

- HTTP-SDK 模式（统一入口）
  - 请求
    - URL：/api/v1/sdk/command
    - Method：POST 或 PUT
    - Body：{"Command": "NET_TV_GET_FACECAPTUREINFO", "Data": {"channel": 1}}
  - 响应
    - Status：200
    - Body：{"ActionCode": 2518, "DeviceName": "IPC", "UserName": "admin", "Return": 0, "Data": {"face_capture_config": {...}}}

- 错误响应
  - 当 ActionCode 不支持或 JSON 结构无效时，CGI 会返回错误 JSON，Return 为非 0，Data 可能为空或包含错误描述。

章节来源
- [cgi.cpp:51-87](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L51-L87)
- [cgi.cpp:203-220](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L203-L220)
- [http_sdk_gateway.cpp:292-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L292-L335)

## 依赖关系分析
- CGIProcessor 依赖：
  - 环境变量读取（REQUEST_METHOD、REQUEST_URI、CONTENT_LENGTH）
  - 短连接网络客户端（shortLink_creat_netClient）
  - JSON 解析与序列化（cJSON）
- CHttpSdkGateway 依赖：
  - ActionCode 映射表（g_astCommandMap）
  - JSON 解析与构造（cJSON）
- ActionCode 枚举：
  - 作为内部命令契约，贯穿 CGI、网关与业务层

```mermaid
classDiagram
class CGIProcessor {
+processRequest()
+buildBackendJson()
+sendToBackend()
}
class CHttpSdkGateway {
+isGatewayUri()
+isGatewayRequest()
+resolveSdkCommand()
+sdkCommandToActionCode()
+buildBackendJson()
}
class ActionCode {
<<enum>>
+AC_GET_DEVICE_INFO
+AC_SET_DEVICE_INFO
+...
}
CGIProcessor --> CHttpSdkGateway : "HTTP-SDK 模式"
CGIProcessor --> ActionCode : "内部命令分发"
```

图示来源
- [cgi.cpp:162-377](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L162-L377)
- [http_sdk_gateway.cpp:22-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L335)
- [action_code.h:114-1214](file://Hi3516/share/ipc_share/common/action_code.h#L114-L1214)

章节来源
- [cgi.cpp:162-377](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L162-L377)
- [http_sdk_gateway.cpp:22-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L22-L335)
- [action_code.h:114-1214](file://Hi3516/share/ipc_share/common/action_code.h#L114-L1214)

## 性能与限制
- 请求体大小限制：最大 2MB，防止内存溢出
- 并发与阻塞：CGI 进程模型下，长耗时操作（如升级、大文件下载）应避免同步阻塞，建议使用异步通知与轮询状态
- 媒体流：视频流通常通过 RTSP/RTMP 等协议传输，HTTP 仅用于控制面；避免通过 HTTP 传输大体积媒体数据
- 鉴权缺失风险：当前 CGI 层未实现鉴权，生产部署需配合反向代理或网关进行鉴权、限流与审计

章节来源
- [cgi.cpp:222-254](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L222-L254)

## 故障排查指南
- JSON 解析失败
  - 现象：返回 Return 非 0，Data 为空或包含错误信息
  - 排查：确认 Content-Type 为 application/json，Body 为合法 JSON
- 不支持的 ActionCode
  - 现象：CGI 抛出“Unsupported action code”
  - 排查：核对 ActionCode 是否在枚举中定义且已注册处理器
- HTTP-SDK 命令未支持或缺少 Command
  - 现象：网关抛出异常
  - 排查：确保 Command/SdkCommand/SdkCommandName 至少提供一个，且名称或编号在映射表中存在
- CORS 预检失败
  - 现象：浏览器跨域请求被拦截
  - 排查：确保 OPTIONS 请求能正确返回 CORS 头

章节来源
- [cgi.cpp:203-220](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L203-L220)
- [cgi.cpp:281-290](file://Hi3516/hi3516_ipc/cgi-enc/cgi.cpp#L281-L290)
- [http_sdk_gateway.cpp:292-335](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L292-L335)

## 结论
本项目的 HTTP 接口以 CGI 为中心，采用统一的 JSON 报文承载内部 ActionCode，并通过 /api/v1/sdk/command 提供 SDK 命令转发能力。该设计简化了外部调用，同时保持了内部命令体系的稳定性。生产环境建议增加鉴权、限流与审计，并对长耗时操作采用异步模式。

## 附录：版本与兼容性
- API 版本
  - HTTP-SDK 统一入口固定为 /api/v1/sdk/command
- 向后兼容
  - 传统模式：直接携带 ActionCode 的 JSON 仍被支持
  - HTTP-SDK 模式：Command 支持字符串命令名与十进制数字，兼容新旧写法
- 命令映射
  - 常见 NET_* 命令与内部 ActionCode 的映射由网关维护，新增命令需在映射表中登记

章节来源
- [http_sdk_gateway.cpp:49-63](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L49-L63)
- [http_sdk_gateway.cpp:150-186](file://Hi3516/hi3516_ipc/cgi-enc/http_sdk_gateway.cpp#L150-L186)
- [main.cpp（HTTP人脸客户端示例）:24-28](file://SDK/af_sdk/sdk_client/demo/BG6_ZHSJ/http_face/main.cpp#L24-L28)
- [main.cpp（HTTP人脸客户端示例）:148-170](file://SDK/af_sdk/sdk_client/demo/BG6_ZHSJ/http_face/main.cpp#L148-L170)