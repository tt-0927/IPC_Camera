# SDK开发接口

<cite>
**本文引用的文件**   
- [NetTVSDKClientInterface.h](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h)
- [NetTVSDKServerInterface.h](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h)
- [NetTVSDKCommon.h](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h)
- [SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md](file://SDK/af_sdk/SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md)
- [tvsdk_server.cpp](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与可靠性建议](#性能与可靠性建议)
8. [错误码与异常处理](#错误码与异常处理)
9. [多语言集成指南](#多语言集成指南)
10. [故障排查](#故障排查)
11. [结论](#结论)

## 简介
本文件为 IPC_Camera 项目的客户端 SDK 开发接口文档，面向需要在应用层对接 IPC/NVR 设备的开发者。文档围绕以下目标展开：
- 客户端 SDK 初始化、参数配置与连接建立流程
- 设备发现与管理接口（局域网扫描、设备信息获取、远程连接）
- 流媒体播放接口（实时预览、历史回放、录像下载、截图保存）
- 设备控制接口（PTZ、参数设置、固件升级、系统重启等）
- AI 功能接口（人脸检测、目标识别、行为分析等智能事件）
- 多语言支持说明（C/C++、Python、Java 等）
- 错误码定义、异常处理策略与性能优化建议
- 完整代码示例路径与集成指南

## 项目结构
IPC_Camera 的 SDK 部分位于 `SDK/af_sdk`，采用“客户端 + 服务端 + 共享头”的分层设计：
- `sdk_client`：对外暴露给上层应用的 C 风格 API，负责登录、心跳、报警监听、回放、下载、语音对讲等能力
- `sdk_server`：供宿主程序（如 NVR/IPC）注册回调并推送消息，实现设备侧能力映射
- `sdk_share`：公共类型、宏、常量、错误码和数据结构定义，被客户端与服务端共同使用

```mermaid
graph TB
subgraph "SDK/af_sdk"
Client["sdk_client<br/>客户端API"]
Server["sdk_server<br/>服务端回调"]
Share["sdk_share<br/>公共头与类型"]
end
App["上层应用"] --> Client
Host["宿主程序(NVR/IPC)"] --> Server
Client --> Share
Server --> Share
```

**图示来源**
- [NetTVSDKClientInterface.h:1-120](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L1-L120)
- [NetTVSDKServerInterface.h:1-120](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L1-L120)
- [NetTVSDKCommon.h:1-120](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L1-L120)

**章节来源**
- [NetTVSDKClientInterface.h:1-120](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L1-L120)
- [NetTVSDKServerInterface.h:1-120](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L1-L120)
- [NetTVSDKCommon.h:1-120](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L1-L120)

## 核心组件
本节从调用方视角梳理 SDK 的核心能力模块：
- 会话与会话管理：登录、登出、心跳保活、断线重连
- 设备发现：UDP 组播扫描、POE 网络参数下发
- 流媒体：实时预览、回放查询与控制、录像下载、录像帧 TCP 流
- 设备控制：通用设备控制入口、配置读写、用户密码修改、升级与系统操作
- 报警与通道状态：报警回调、通道上下线回调、长连接推送
- 语音对讲：音频采集/发送、对端 PCM 数据回调
- AI 智能事件：人脸/行人/机动车/非机动车抓拍与行为分析事件推送

**章节来源**
- [NetTVSDKClientInterface.h:120-646](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L120-L646)
- [NetTVSDKServerInterface.h:70-800](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L70-L800)
- [NetTVSDKCommon.h:636-800](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L636-L800)

## 架构总览
SDK 的连接与心跳框架基于 HTTP 短连接（登录/心跳/命令）与 SSE 长连接（报警推送）组合实现。客户端通过 UserSession 管理会话生命周期，通过 ClientAlarmManager 订阅报警流；服务端通过 SessionManager 维护在线会话，并通过 SdkHttpServer 提供路由分发。

```mermaid
sequenceDiagram
participant App as "上层应用"
participant Client as "客户端SDK(UserSession)"
participant Server as "服务端SDK(SessionManager)"
participant Http as "HTTP服务(SdkHttpServer)"
participant Alarm as "报警模块(AlarmModule)"
App->>Client : "NET_clientInit / NET_clientLogin"
Client->>Http : "POST /Basic/Login"
Http->>Server : "解析请求/生成SessionId"
Server-->>Http : "返回SessionId"
Http-->>Client : "登录成功"
Client->>Client : "启动心跳线程"
Client->>Http : "GET /Basic/KeepLive(周期)"
Http->>Server : "更新活跃时间"
Note over Client,Server : "心跳失败达到阈值后触发指数退避重连"
App->>Client : "NET_clientStartListen"
Client->>Http : "GET /AlarmEvent/Listen(session_id)"
Http->>Server : "建立SSE流式响应"
Server->>Alarm : "PushAlarmToSession"
Alarm-->>Server : "入队报警消息"
Server-->>Client : "multipart/form-data推送(含附件)"
Client-->>App : "回调NET_AlarmCallBack"
```

**图示来源**
- [SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md:214-330](file://SDK/af_sdk/SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md#L214-L330)
- [SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md:333-535](file://SDK/af_sdk/SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md#L333-L535)
- [SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md:539-710](file://SDK/af_sdk/SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md#L539-L710)

## 详细组件分析

### 客户端初始化与连接建立
- 初始化与清理
  - `NET_clientInit`：初始化客户端环境
  - `NET_clientCleanup`：清理资源
- 日志与版本
  - `NET_clientSetLogToFile`：设置日志等级、路径、文件大小与数量
  - `NET_clientGetSdkVersion`：获取SDK版本
- 超时与保活
  - `NET_clientSetRevTimeOut`：设置接收超时
  - `NET_clientSetConnectTime`：设置等待时间与尝试次数
  - `NET_clientSetAutoReconnect`：启用/禁用自动重连
- 登录与登出
  - `NET_clientLogin`：传入设备登录信息，返回用户句柄
  - `NET_clientLogout`：同步收尾心跳与报警监听线程，并向设备发送注销请求

```mermaid
flowchart TD
Start(["应用启动"]) --> Init["调用NET_clientInit"]
Init --> Log["可选：NET_clientSetLogToFile"]
Log --> Timeout["可选：NET_clientSetRevTimeOut / NET_clientSetConnectTime"]
Timeout --> Login["调用NET_clientLogin"]
Login --> Heartbeat["启动心跳(内部)"]
Heartbeat --> Listen["可选：NET_clientStartListen"]
Listen --> End(["业务运行"])
End --> Logout["调用NET_clientLogout"]
Logout --> Cleanup["调用NET_clientCleanup"]
```

**图示来源**
- [NetTVSDKClientInterface.h:34-151](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L34-L151)

**章节来源**
- [NetTVSDKClientInterface.h:34-151](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L34-L151)
- [SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md:214-330](file://SDK/af_sdk/SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md#L214-L330)

### 设备发现与管理
- 局域网设备搜索
  - `NET_clientSearchDiscovery`：UDP 组播扫描，支持指定网卡 IP、超时、输出设备列表
- POE 网络参数下发
  - `NET_clientSetPoeNetwork`：未登录状态下按 MAC 设置摄像机网络参数
- 设备信息获取（服务端侧）
  - 服务端通过 `cb_get_discovery_device_info` 填充设备名称、ID、类型、固件版本等信息

```mermaid
sequenceDiagram
participant App as "上层应用"
participant Client as "客户端SDK"
participant Net as "网络栈"
participant Dev as "设备(UDP组播)"
App->>Client : "NET_clientSearchDiscovery(iface, timeout, list, maxCount)"
Client->>Net : "发送UDP组播探测报文"
Net-->>Dev : "广播到局域网"
Dev-->>Net : "返回设备信息"
Net-->>Client : "聚合设备列表"
Client-->>App : "返回pDeviceList与pnOutCount"
```

**图示来源**
- [NetTVSDKClientInterface.h:530-554](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L530-L554)
- [tvsdk_server.cpp:266-305](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L266-L305)

**章节来源**
- [NetTVSDKClientInterface.h:530-554](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L530-L554)
- [tvsdk_server.cpp:266-305](file://Hi3516/share/ipc_share/protocols/tvsdk/src/tvsdk_server.cpp#L266-L305)

### 流媒体播放接口
- 实时预览
  - 通过设备能力与配置接口获取 RTSP URL 或预览信息，由上层播放器解码
- 历史回放
  - `NET_clientGetReplayUrl`：根据通道和时间查询回放URL
  - `NET_clientControlReplay`：开始/停止/倍速控制
  - `NET_clientGetReplayRecordList`：查询NVR回放时间段
- 录像下载
  - 同步下载：`NET_clientDownloadRecordFile`
  - 异步任务：`NET_clientStartDownloadRecordFile` / `NET_clientStopDownloadRecordFile`
  - 进度与状态：`NET_DownloadProgressCb`、`NET_clientGetDownloadRecordFileStatus`、`NET_clientWaitDownloadRecordFile`
- 录像帧TCP流
  - `NET_clientStartRecordFrameStream`：启动录像帧TCP流，回调帧数据
  - `NET_clientStopRecordFrameStream`：停止对应流ID

```mermaid
flowchart TD
A["选择回放条件(通道/时间)"] --> B["NET_clientGetReplayRecordList"]
B --> C{"有可用时间段?"}
C -- 否 --> E["提示无录像"]
C -- 是 --> D["NET_clientGetReplayUrl"]
D --> F["播放器打开URL进行回放"]
F --> G["NET_clientControlReplay(开始/暂停/倍速)"]
G --> H["结束回放"]
```

**图示来源**
- [NetTVSDKClientInterface.h:222-254](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L222-L254)

**章节来源**
- [NetTVSDKClientInterface.h:222-254](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L222-L254)
- [NetTVSDKClientInterface.h:269-418](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L269-L418)
- [NetTVSDKClientInterface.h:583-599](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L583-L599)

### 设备控制接口
- 统一设备控制入口
  - `NET_clientDeviceControl`：传入 `NET_DeviceControlInfo_S` 执行硬件控制
- 配置读写
  - `NET_clientGetDevConfig` / `NET_clientSetDevConfig`：按命令码读写设备配置
- 用户密码修改
  - `NET_clientSetUserPassword`：需旧密码校验
- 升级与系统操作
  - 上传固件：`NET_clientUploadFile`
  - 声音报警自定义音频上传：`NET_clientUploadAlarmAudio`
  - 服务端侧注册系统控制回调：重启、关机、格式化磁盘、恢复默认

```mermaid
classDiagram
class DeviceControl {
+lpUserID
+pstCtrlInfo
+返回值BOOL
}
class ConfigOps {
+lpUserID
+nChannelID
+nCommand
+lpBuffer
+nBufferSize
+pnBytesReturned
}
class SystemOps {
+UploadFile()
+UploadAlarmAudio()
+RegisterControlRebootCb()
+RegisterControlShutdownCb()
+RegisterControlFormatDiskCb()
+RegisterControlResetCb()
}
DeviceControl <.. ConfigOps : "共用命令码机制"
DeviceControl <.. SystemOps : "系统级控制"
```

**图示来源**
- [NetTVSDKClientInterface.h:210-218](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L210-L218)
- [NetTVSDKClientInterface.h:461-491](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L461-L491)
- [NetTVSDKClientInterface.h:507-527](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L507-L527)
- [NetTVSDKServerInterface.h:656-660](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L656-L660)

**章节来源**
- [NetTVSDKClientInterface.h:210-218](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L210-L218)
- [NetTVSDKClientInterface.h:461-491](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L461-L491)
- [NetTVSDKClientInterface.h:507-527](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L507-L527)
- [NetTVSDKServerInterface.h:656-660](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L656-L660)

### AI功能接口
- 服务端推送AI抓拍与行为分析事件
  - 人脸抓拍：`NET_serverPushFaceCaptureInfo`
  - 行人抓拍：`NET_serverPushPersonCaptureInfo`
  - 机动车抓拍：`NET_serverPushMotorvehicleCaptureInfo`
  - 非机动车抓拍：`NET_serverPushNonMotorvehicleCaptureInfo`
- 客户端接收
  - 通过 `NET_clientSetAlarmCallBack` 接收报警回调，按命令码区分事件类型
- 常见AI事件类型（参考公共头）
  - 人脸侦测/比对、人员聚集、徘徊、跌倒、抽烟、玩手机、烟火、翻越围栏、拥堵、逆行等

```mermaid
sequenceDiagram
participant Host as "宿主程序"
participant Server as "服务端SDK"
participant Client as "客户端SDK"
participant App as "上层应用"
Host->>Server : "NET_serverPushFaceCaptureInfo(...)"
Server->>Client : "SSE推送报警(multipart/form-data)"
Client->>Client : "解析JSON与附件"
Client-->>App : "回调NET_AlarmCallBack(Command=NET_ALARM_FACE_CAPTURE)"
```

**图示来源**
- [NetTVSDKServerInterface.h:93-131](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L93-L131)
- [NetTVSDKClientInterface.h:157-208](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L157-L208)
- [NetTVSDKCommon.h:674-731](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L674-L731)

**章节来源**
- [NetTVSDKServerInterface.h:93-131](file://SDK/af_sdk/sdk_server/include/NetTVSDKServerInterface.h#L93-L131)
- [NetTVSDKClientInterface.h:157-208](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L157-L208)
- [NetTVSDKCommon.h:674-731](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L674-L731)

### 语音对讲接口
- 启动对讲：`NET_clientStartVoiceCom`
- 发送音频：`NET_clientVoiceComSendData`
- 停止对讲：`NET_clientStopVoiceCom`
- 音频回调：`NET_VoiceComCallBack`（设备端PCM数据）

**章节来源**
- [NetTVSDKClientInterface.h:601-638](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L601-L638)

## 依赖关系分析
- 客户端依赖
  - 公共头 `NetTVSDKCommon.h`：类型、宏、错误码、常量
  - 心跳与重连逻辑：见连接心跳框架文档
- 服务端依赖
  - 公共头 `NetTVSDKCommon.h`
  - 设备能力与配置回调：通过 `NET_serverRegister*` 系列接口注册
- 外部协议
  - UDP 组播用于设备发现
  - HTTP/SSE 用于登录、心跳、命令与报警推送

```mermaid
graph LR
Common["NetTVSDKCommon.h"] --> Client["sdk_client"]
Common --> Server["sdk_server"]
Client --> Heartbeat["心跳与重连框架"]
Server --> Callbacks["配置与能力回调"]
Client --> Discovery["UDP组播设备发现"]
Server --> Http["HTTP/SSE服务"]
```

**图示来源**
- [NetTVSDKCommon.h:1-120](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L1-L120)
- [SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md:1-80](file://SDK/af_sdk/SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md#L1-L80)

**章节来源**
- [NetTVSDKCommon.h:1-120](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L1-L120)
- [SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md:1-80](file://SDK/af_sdk/SDK_CONNECTION_HEARTBEAT_FRAMEWORK.md#L1-L80)

## 性能与可靠性建议
- 心跳与重连
  - 合理设置心跳间隔与最大重试次数，避免频繁重连造成拥塞
  - 使用指数退避策略，降低瞬时网络抖动影响
- 下载并发
  - 同步下载走全局共享管道，多客户端并发同一设备会互相干扰
  - 需要并发或中途停止的场景请使用异步任务接口
- 日志与调试
  - 生产环境建议开启 INFO/WARN/ERROR 级别，避免 TRACE/DEBUG 全量输出影响性能
- 内存与缓冲区
  - 注意回调中缓冲区大小与拷贝开销，避免在回调中进行耗时计算

[本节为通用指导，不直接分析具体文件]

## 错误码与异常处理
- 错误码获取
  - `NET_clientGetLastError`：获取最近一次错误码
  - `NET_clientGetErrorMsg`：获取错误描述字符串（UTF-8）
- 异常回调
  - `NET_clientSetExceptionCallBack`：注册异常与重连消息回调
- 下载任务错误
  - `NET_clientGetDownloadRecordFileError`：获取任务结束时记录的SDK错误码

```mermaid
flowchart TD
Call["调用SDK接口"] --> Check{"返回TRUE?"}
Check -- 否 --> Err["NET_clientGetLastError()"]
Err --> Msg["NET_clientGetErrorMsg()"]
Msg --> Handle["应用层错误处理(重试/降级/告警)"]
Check -- 是 --> Next["继续业务流程"]
```

**图示来源**
- [NetTVSDKClientInterface.h:63-74](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L63-L74)
- [NetTVSDKClientInterface.h:76-98](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L76-L98)
- [NetTVSDKClientInterface.h:390-398](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L390-L398)

**章节来源**
- [NetTVSDKClientInterface.h:63-74](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L63-L74)
- [NetTVSDKClientInterface.h:76-98](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L76-L98)
- [NetTVSDKClientInterface.h:390-398](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L390-L398)

## 多语言集成指南
- C/C++
  - 直接包含 `NetTVSDKClientInterface.h`，链接客户端库
  - 按照接口注释调用初始化、登录、报警监听、回放与下载等函数
- Python
  - 使用 ctypes 或 cffi 加载动态库，声明对应的 C 函数签名
  - 将回调函数包装为 Python 函数，注意线程安全与内存释放
- Java
  - 使用 JNI 封装 C API，或在 JVM 外运行 C 进程并通过 IPC 通信
  - 注意回调线程与 Java 主线程的交互方式，避免阻塞UI线程

[本节为通用指导，不直接分析具体文件]

## 故障排查
- 无法登录
  - 检查用户名/密码与设备名称是否正确
  - 查看 `NET_clientGetLastError()` 与 `NET_clientGetErrorMsg()`
- 心跳失败与频繁重连
  - 调整心跳间隔与最大重试次数
  - 确认网络连通性与中间设备（防火墙/NAT）是否断开长连接
- 报警未收到
  - 确认已调用 `NET_clientStartListen`
  - 检查服务端是否注册了相关报警推送回调
- 回放URL为空
  - 确认通道与时间范围有效
  - 检查服务端是否实现了回放URL回调

**章节来源**
- [NetTVSDKClientInterface.h:139-151](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L139-L151)
- [NetTVSDKClientInterface.h:196-208](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L196-L208)
- [NetTVSDKClientInterface.h:222-254](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L222-L254)

## 结论
本SDK以清晰的C风格API与稳定的公共头为基础，提供了完整的IPC/NVR接入能力。通过HTTP+SSE的组合，既保证了命令交互的简洁性，又实现了报警事件的低延迟推送。开发者可在此基础上构建稳定可靠的视频监控系统，并结合AI能力实现丰富的智能场景。

[本节为总结性内容，不直接分析具体文件]