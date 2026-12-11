# 客户端SDK

<cite>
**本文引用的文件**   
- [NetTVSDKClientInterface.h](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h)
- [NetTVSDKClientInterface.cpp](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp)
- [NetTVSDKCommon.h](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h)
- [main.cpp（报警示例）](file://SDK/af_sdk/sdk_client/demo/BG6_ZHSJ/alarm/main.cpp)
- [main.c（能力集示例）](file://SDK/af_sdk/sdk_client/demo/Common/capability/main.c)
- [main.cpp（通用客户端测试）](file://SDK/af_sdk/sdk_client/demo/Common/client_test/main.cpp)
- [main.cpp（配置示例）](file://SDK/af_sdk/sdk_client/demo/Common/config/main.cpp)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与稳定性建议](#性能与稳定性建议)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：常用接口速查](#附录常用接口速查)

## 简介
本文件为 IPC_Camera 项目的客户端 SDK 文档，面向需要集成设备发现、登录认证、流媒体回放、录像下载、设备控制与系统升级的开发者。文档围绕以下目标展开：
- 说明 SDK 初始化流程，包括 `NET_clientInit()`、日志配置 `NET_clientSetLogToFile()`、接收超时 `NET_clientSetRevTimeOut()`、连接参数 `NET_clientSetConnectTime()`。
- 记录设备发现功能，包括局域网扫描 `NET_clientSearchDiscovery()`、POE 网络配置 `NET_clientSetPoeNetwork()` 和设备信息获取。
- 说明设备登录认证机制，包括 `NET_clientLogin()`、`NET_clientLogout()` 和异常回调 `NET_clientSetExceptionCallBack()`。
- 详细记录流媒体播放接口，包括实时预览、历史回放 `NET_clientGetReplayUrl()`、录像下载 `NET_clientDownloadRecordFile()` 等。
- 提供设备控制接口说明，包括 PTZ 控制、参数设置 `NET_clientSetDevConfig()`、固件升级 `NET_clientUploadFile()` 和系统重启操作。
- 给出完整的代码示例路径与错误处理策略。

## 项目结构
客户端 SDK 主要位于 `SDK/af_sdk` 下，关键目录如下：
- `sdk_client/include`：对外 C/C++ 头文件，定义所有公开 API。
- `sdk_client/src/interface`：客户端接口实现，封装会话、命令执行、错误码、日志等。
- `sdk_share/include`：公共类型、宏、常量、枚举定义，被客户端与服务端共享。
- `sdk_client/demo`：示例程序，演示初始化、登录、回放、下载、配置、升级等用法。

```mermaid
graph TB
A["应用层<br/>调用方程序"] --> B["客户端SDK接口<br/>NetTVSDKClientInterface.h"]
B --> C["客户端接口实现<br/>NetTVSDKClientInterface.cpp"]
C --> D["公共类型与常量<br/>NetTVSDKCommon.h"]
C --> E["会话/命令/错误管理<br/>内部模块"]
E --> F["设备HTTP/组播/UDP通信"]
```

**图表来源**  
- [NetTVSDKClientInterface.h:28-151](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L28-L151)
- [NetTVSDKClientInterface.cpp:183-400](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L183-L400)
- [NetTVSDKCommon.h:227-245](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L227-L245)

**章节来源**  
- [NetTVSDKClientInterface.h:1-151](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L1-L151)
- [NetTVSDKClientInterface.cpp:183-400](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L183-L400)
- [NetTVSDKCommon.h:227-245](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L227-L245)

## 核心组件
本节聚焦客户端 SDK 的核心能力与入口函数：
- 生命周期管理：`NET_clientInit()`、`NET_clientCleanup()`。
- 日志与错误：`NET_clientSetLogToFile()`、`NET_clientGetLastError()`、`NET_clientGetErrorMsg()`。
- 连接与超时：`NET_clientSetRevTimeOut()`、`NET_clientSetConnectTime()`、`NET_clientSetAutoReconnect()`。
- 登录与注销：`NET_clientLogin()`、`NET_clientLogout()`。
- 设备发现：`NET_clientSearchDiscovery()`、`NET_clientSetPoeNetwork()`。
- 回放与下载：`NET_clientGetReplayUrl()`、`NET_clientControlReplay()`、`NET_clientDownloadRecordFile()`、异步下载系列接口。
- 设备控制：`NET_clientDeviceControl()`、`NET_clientSetDevConfig()`、`NET_clientUploadFile()`。

**章节来源**  
- [NetTVSDKClientInterface.h:28-151](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L28-L151)
- [NetTVSDKClientInterface.h:222-510](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L222-L510)
- [NetTVSDKClientInterface.cpp:183-400](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L183-L400)

## 架构总览
客户端 SDK 采用“接口声明 + 接口实现 + 公共类型”的分层设计：
- 接口层：`NetTVSDKClientInterface.h` 暴露稳定 API，供上层应用调用。
- 实现层：`NetTVSDKClientInterface.cpp` 负责参数校验、JSON 序列化、HTTP 命令执行、错误码设置。
- 公共层：`NetTVSDKCommon.h` 定义基础类型、长度常量、能力开关、告警类别等。

```mermaid
sequenceDiagram
participant App as "应用"
participant SDK as "客户端SDK接口"
participant Impl as "客户端接口实现"
participant Dev as "设备"
App->>SDK : NET_clientInit()
SDK->>Impl : 初始化会话管理器/错误管理
Impl-->>App : TRUE/FALSE
App->>SDK : NET_clientSetLogToFile(...)
SDK->>Impl : 初始化日志并设置等级
Impl-->>App : TRUE/FALSE
App->>SDK : NET_clientSetRevTimeOut(...)
SDK->>Impl : 设置全局接收超时
Impl-->>App : TRUE/FALSE
App->>SDK : NET_clientSetConnectTime(...)
SDK->>Impl : 设置连接等待时间与重试次数
Impl-->>App : TRUE/FALSE
App->>SDK : NET_clientLogin(...)
SDK->>Impl : 构造登录请求并执行
Impl->>Dev : HTTP登录请求
Dev-->>Impl : 返回设备信息
Impl-->>App : 用户句柄或NULL
```

**图表来源**  
- [NetTVSDKClientInterface.cpp:183-400](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L183-L400)
- [NetTVSDKClientInterface.h:28-151](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L28-L151)

## 详细组件分析

### SDK 初始化与配置
- `NET_clientInit()`：首次调用前必须成功；重复调用会失败。内部设置会话管理器已初始化标志，并清零错误码。
- `NET_clientCleanup()`：退出前调用，停止录像帧与语音对讲资源，清理会话管理器。
- `NET_clientSetLogToFile(nLogLevel, pstrLogDir, nLogFileSize, nLogFileNum)`：
  - 日志等级语义：0 最详细（TRACE），数值越大输出越少；无“关闭”档。
  - 默认单文件大小 5MB，默认文件数 10。
  - 同时启用控制台同步输出。
- `NET_clientSetRevTimeOut(pstRevTimeout)`：设置全局接收超时时间。
- `NET_clientSetConnectTime(nWaitTime, nTrytimes)`：设置单次连接等待时间与重试次数。
- `NET_clientSetAutoReconnect(lpUserID, bEnable)`：启用后心跳失败达上限自动指数退避重连；禁用则仅通知上层。

```mermaid
flowchart TD
Start(["开始"]) --> Init["调用 NET_clientInit()"]
Init --> InitOk{"初始化成功?"}
InitOk --> |否| Err1["返回FALSE<br/>检查是否重复初始化"]
InitOk --> |是| LogCfg["调用 NET_clientSetLogToFile(...)"]
LogCfg --> LogOk{"日志配置成功?"}
LogOk --> |否| Err2["返回FALSE<br/>检查日志目录/大小/数量"]
LogOk --> |是| RevTO["调用 NET_clientSetRevTimeOut(...)"]
RevTO --> ConnTO["调用 NET_clientSetConnectTime(...)"]
ConnTO --> End(["完成"])
```

**图表来源**  
- [NetTVSDKClientInterface.cpp:183-290](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L183-L290)
- [NetTVSDKClientInterface.cpp:338-382](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L338-L382)

**章节来源**  
- [NetTVSDKClientInterface.h:28-129](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L28-L129)
- [NetTVSDKClientInterface.cpp:183-290](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L183-L290)
- [NetTVSDKClientInterface.cpp:338-382](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L338-L382)

### 设备发现与POE网络配置
- `NET_clientSearchDiscovery(pstrInterfaceIP, uTimeoutMs, pDeviceList, nMaxCount, pnOutCount)`：
  - 使用 UDP 组播在局域网内搜索设备。
  - 可指定网卡 IP；传 NULL 使用默认网卡。
  - 超时建议 2000~5000ms。
  - 重复调用无需再次初始化。
- `NET_clientSetPoeNetwork(pstConfig)`：
  - 未登录通过 JSON 组播协议按 MAC 设置摄像机网络参数。
  - 必须先调用 `NET_clientInit()`，不需要登录。

```mermaid
sequenceDiagram
participant App as "应用"
participant SDK as "客户端SDK"
participant Prober as "发现探针"
participant Dev as "设备"
App->>SDK : NET_clientSearchDiscovery(iface_ip, timeout, list, max, count)
SDK->>Prober : search(iface_ip, timeout, list, max, count)
Prober->>Dev : UDP组播探测
Dev-->>Prober : 设备信息响应
Prober-->>SDK : 填充设备列表
SDK-->>App : TRUE/FALSE
App->>SDK : NET_clientSetPoeNetwork(config)
SDK->>Prober : set_network(config)
Prober->>Dev : JSON组播报文(按MAC设置网络)
Dev-->>Prober : 确认/错误
Prober-->>SDK : 结果
SDK-->>App : TRUE/FALSE
```

**图表来源**  
- [NetTVSDKClientInterface.cpp:1620-1667](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L1620-L1667)
- [NetTVSDKClientInterface.h:530-554](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L530-L554)

**章节来源**  
- [NetTVSDKClientInterface.h:530-554](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L530-L554)
- [NetTVSDKClientInterface.cpp:1620-1667](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L1620-L1667)

### 设备登录与注销
- `NET_clientLogin(pstDevLoginInfo, pstDevInfo)`：
  - 传入设备 IP、端口、用户名、密码。
  - 成功后返回用户句柄 `lpUserID`，并填充设备基本信息。
- `NET_clientLogout(lpUserID)`：
  - 同步收尾心跳、报警监听线程，并向设备发送一次短超时的注销请求。
  - 禁止在报警回调线程内直接调用，应投递到业务线程后再调用。
- `NET_clientSetExceptionCallBack(cbExceptionCallBack, lpUserData)`：
  - 注册异常与重连消息回调，用于处理断线、重连等事件。

```mermaid
sequenceDiagram
participant App as "应用"
participant SDK as "客户端SDK"
participant Session as "会话管理"
participant Dev as "设备"
App->>SDK : NET_clientLogin(loginInfo, devInfo)
SDK->>Session : 创建会话并发起登录
Session->>Dev : HTTP登录请求
Dev-->>Session : 返回设备信息
Session-->>SDK : 用户句柄
SDK-->>App : lpUserID 或 NULL
App->>SDK : NET_clientSetExceptionCallBack(cb, userData)
SDK->>Session : 注册异常回调
App->>SDK : NET_clientLogout(lpUserID)
SDK->>Session : 停止心跳/报警监听
Session->>Dev : 发送注销请求
Dev-->>Session : 确认
Session-->>SDK : 清理会话
SDK-->>App : TRUE/FALSE
```

**图表来源**  
- [NetTVSDKClientInterface.cpp:384-400](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L384-L400)
- [NetTVSDKClientInterface.h:131-151](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L131-L151)
- [NetTVSDKClientInterface.h:76-98](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L76-L98)

**章节来源**  
- [NetTVSDKClientInterface.h:76-151](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L76-L151)
- [NetTVSDKClientInterface.cpp:384-400](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L384-L400)

### 流媒体回放与录像下载
- 历史回放 URL 获取：`NET_clientGetReplayUrl(lpUserID, pstInfo, pnBytesReturned)`
  - 调用前填写通道与时间范围，返回后读取播放 URL。
  - 内部将条件序列化为 JSON，通过 HTTP POST 请求设备，再反序列化为响应结构体。
- 回放控制：`NET_clientControlReplay(...)` 控制开始/停止/倍速，返回会话ID与播放URL。
- 录像查询：`NET_clientGetReplayRecordList(...)` 获取 NVR 回放时间段；`NET_clientQueryRecordFiles(...)` 分页查询真实录像文件。
- 同步下载：`NET_clientDownloadRecordFile(...)` 阻塞下载至结束，支持进度回调。
- 异步下载：`NET_clientStartDownloadRecordFile(...)` 启动任务，配合 `NET_clientCancelDownloadRecordFile()`、`NET_clientGetDownloadRecordFileStatus()`、`NET_clientWaitDownloadRecordFile()`、`NET_clientReleaseDownloadRecordFile()`、`NET_clientStopDownloadRecordFile()`、`NET_clientCancelAndReleaseDownloadRecordFile()` 管理任务生命周期。

```mermaid
sequenceDiagram
participant App as "应用"
participant SDK as "客户端SDK"
participant Cmd as "命令执行器"
participant Dev as "设备"
App->>SDK : NET_clientGetReplayUrl(lpUserID, info)
SDK->>Cmd : ExecuteRaw("POST", replay_url, body)
Cmd->>Dev : HTTP请求
Dev-->>Cmd : 返回JSON
Cmd-->>SDK : 响应体
SDK-->>App : 填充info并返回TRUE/FALSE
App->>SDK : NET_clientDownloadRecordFile(lpUserID, chn, date, start, end, path, cb, user)
SDK->>Cmd : ExecuteRaw("GET/PUT", download_url, stream)
Cmd->>Dev : 下载流
Dev-->>Cmd : 数据块
Cmd-->>SDK : 进度回调
SDK-->>App : 成功/失败
```

**图表来源**  
- [NetTVSDKClientInterface.cpp:1477-1510](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L1477-L1510)
- [NetTVSDKClientInterface.h:222-428](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L222-L428)

**章节来源**  
- [NetTVSDKClientInterface.h:222-428](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L222-L428)
- [NetTVSDKClientInterface.cpp:1477-1510](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L1477-L1510)

### 设备控制与参数设置
- 统一设备控制入口：`NET_clientDeviceControl(lpUserID, pstCtrlInfo)`
  - 支持 PTZ 云台控制、声光控制、雨刷、补光灯、继电器、重启、重置、厂商自定义控制。
  - PTZ 速度范围受 `NET_MIN_PTZ_SPEED_LEVEL` 与 `NET_MAX_PTZ_SPEED_LEVEL` 限制。
- 参数设置：`NET_clientSetDevConfig(lpUserID, nChannelID, nCommand, lpInBuffer, nInBufferSize, pnBytesReturned)`
  - 用于修改设备配置，如 NTP、系统时间、报警输入输出、通道名称、系统重启/关机/格式化/复位等。
- 固件升级：`NET_clientUploadFile(lpUserID, pstrFilePath, pstrRemoteName)`
  - 上传本地固件文件到设备，远程文件名由调用方指定。

```mermaid
classDiagram
class DeviceControl {
+uControlType : uint
+uCommand : uint
+uSpeed : uint
+uDurationMs : uint
+uSize : uint
+uChannelID : uint
}
class ControlTypes {
<<enum>>
PTZ
ALARM_LIGHT
WIPER
FILL_LIGHT
RELAY
REBOOT
RESET
CUSTOM
}
DeviceControl --> ControlTypes : "uControlType"
```

**图表来源**  
- [NetTVSDKCommon.h:1521-1536](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L1521-L1536)
- [NetTVSDKClientInterface.cpp:565-604](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L565-L604)

**章节来源**  
- [NetTVSDKClientInterface.h:210-218](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L210-L218)
- [NetTVSDKClientInterface.h:467-510](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L467-L510)
- [NetTVSDKCommon.h:1521-1536](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L1521-L1536)
- [NetTVSDKClientInterface.cpp:565-604](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L565-L604)

### 代码示例与最佳实践
- 初始化与日志配置示例：
  - 参考 [main.cpp（报警示例）:584-606](file://SDK/af_sdk/sdk_client/demo/BG6_ZHSJ/alarm/main.cpp#L584-L606)。
- 连接超时与接收超时示例：
  - 参考 [main.cpp（通用客户端测试）:915-927](file://SDK/af_sdk/sdk_client/demo/Common/client_test/main.cpp#L915-L927)。
- 设备发现示例：
  - 参考 [main.cpp（通用客户端测试）:1103-1107](file://SDK/af_sdk/sdk_client/demo/Common/client_test/main.cpp#L1103-L1107)。
- 登录与注销示例：
  - 参考 [main.cpp（报警示例）:619-663](file://SDK/af_sdk/sdk_client/demo/BG6_ZHSJ/alarm/main.cpp#L619-L663)。
  - 参考 [main.c（能力集示例）:728-765](file://SDK/af_sdk/sdk_client/demo/Common/capability/main.c#L728-L765)。
- 参数设置与系统操作示例：
  - 参考 [main.cpp（通用客户端测试）:1495-1529](file://SDK/af_sdk/sdk_client/demo/Common/client_test/main.cpp#L1495-L1529)。
  - 参考 [main.cpp（通用客户端测试）:3034-3123](file://SDK/af_sdk/sdk_client/demo/Common/client_test/main.cpp#L3034-L3123)。
- 录像下载示例：
  - 参考 [main.cpp（配置示例）:2733-2755](file://SDK/af_sdk/sdk_client/demo/Common/config/main.cpp#L2733-L2755)。

**章节来源**  
- [main.cpp（报警示例）:584-663](file://SDK/af_sdk/sdk_client/demo/BG6_ZHSJ/alarm/main.cpp#L584-L663)
- [main.c（能力集示例）:728-765](file://SDK/af_sdk/sdk_client/demo/Common/capability/main.c#L728-L765)
- [main.cpp（通用客户端测试）:915-927](file://SDK/af_sdk/sdk_client/demo/Common/client_test/main.cpp#L915-L927)
- [main.cpp（通用客户端测试）:1103-1107](file://SDK/af_sdk/sdk_client/demo/Common/client_test/main.cpp#L1103-L1107)
- [main.cpp（通用客户端测试）:1495-1529](file://SDK/af_sdk/sdk_client/demo/Common/client_test/main.cpp#L1495-L1529)
- [main.cpp（通用客户端测试）:3034-3123](file://SDK/af_sdk/sdk_client/demo/Common/client_test/main.cpp#L3034-L3123)
- [main.cpp（配置示例）:2733-2755](file://SDK/af_sdk/sdk_client/demo/Common/config/main.cpp#L2733-L2755)

## 依赖关系分析
- 客户端接口依赖公共类型与常量，例如 PTZ 速度范围、最大通道数、录像查询分页上限等。
- 客户端接口实现依赖会话管理器、错误管理、命令执行器、日志模块。
- 设备发现依赖 UDP 组播与 JSON 组播协议。
- 回放与下载依赖 HTTP 接口与流式传输。

```mermaid
graph LR
H["NetTVSDKClientInterface.h"] --> I["NetTVSDKClientInterface.cpp"]
I --> C["NetTVSDKCommon.h"]
I --> S["会话/命令/错误管理"]
S --> U["UDP/组播"]
S --> HTTP["HTTP/流式传输"]
```

**图表来源**  
- [NetTVSDKClientInterface.h:28-151](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L28-L151)
- [NetTVSDKClientInterface.cpp:183-400](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L183-L400)
- [NetTVSDKCommon.h:227-245](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L227-L245)

**章节来源**  
- [NetTVSDKClientInterface.h:28-151](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L28-L151)
- [NetTVSDKClientInterface.cpp:183-400](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L183-L400)
- [NetTVSDKCommon.h:227-245](file://SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h#L227-L245)

## 性能与稳定性建议
- 合理设置接收超时与连接重试：在网络不稳定时适当增大 `NET_clientSetRevTimeOut()` 与 `NET_clientSetConnectTime()` 的参数，避免频繁断线。
- 启用自动重连：对长时间运行的应用建议开启 `NET_clientSetAutoReconnect()`，利用指数退避降低重连风暴。
- 日志级别调优：生产环境建议使用 INFO 或 WARN 级别，减少磁盘 IO 压力；调试阶段使用 TRACE 或 DEBUG。
- 并发下载注意：同步下载走全局共享管道，多客户端并发同一设备会互相干扰；需要并发或中途停止的场景请改用异步下载接口。
- PTZ 控制速度范围：确保 `uSpeed` 在 `NET_MIN_PTZ_SPEED_LEVEL` 与 `NET_MAX_PTZ_SPEED_LEVEL` 之间，避免无效参数错误。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 初始化失败：
  - 检查是否重复调用 `NET_clientInit()`。
  - 检查 `NET_clientSetLogToFile()` 的日志目录是否存在且可写。
- 登录失败：
  - 检查设备 IP、端口、用户名、密码是否正确。
  - 调用 `NET_clientGetLastError()` 与 `NET_clientGetErrorMsg()` 获取错误码与描述。
- 回放 URL 获取失败：
  - 检查通道号与时间范围是否合法。
  - 检查设备是否处于在线状态。
- 下载失败：
  - 检查保存路径后缀是否符合期望格式（mkv/mp4/mov/ts）。
  - 对于异步下载，使用 `NET_clientGetDownloadRecordFileError()` 获取任务错误码。
- 设备控制失败：
  - 检查 `uControlType`、`uCommand`、`uSpeed`、`uDurationMs` 是否合法。
  - 对于重启/关机/格式化等操作，确认权限与业务逻辑允许。

**章节来源**  
- [NetTVSDKClientInterface.cpp:183-290](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L183-L290)
- [NetTVSDKClientInterface.cpp:1477-1510](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L1477-L1510)
- [NetTVSDKClientInterface.cpp:565-604](file://SDK/af_sdk/sdk_client/src/interface/NetTVSDKClientInterface.cpp#L565-L604)

## 结论
IPC_Camera 客户端 SDK 提供了从设备发现、登录认证、流媒体回放、录像下载到设备控制与系统升级的完整能力。通过清晰的接口分层与丰富的示例代码，开发者可以快速集成并构建稳定的监控应用。建议在项目中合理使用超时、重连、日志与错误处理机制，以确保在不同网络环境与设备状态下的鲁棒性。

[本节为总结，不直接分析具体文件]

## 附录：常用接口速查
- 初始化与清理：`NET_clientInit()`、`NET_clientCleanup()`
- 日志与错误：`NET_clientSetLogToFile()`、`NET_clientGetLastError()`、`NET_clientGetErrorMsg()`
- 连接与超时：`NET_clientSetRevTimeOut()`、`NET_clientSetConnectTime()`、`NET_clientSetAutoReconnect()`
- 登录与注销：`NET_clientLogin()`、`NET_clientLogout()`
- 设备发现：`NET_clientSearchDiscovery()`、`NET_clientSetPoeNetwork()`
- 回放与下载：`NET_clientGetReplayUrl()`、`NET_clientControlReplay()`、`NET_clientDownloadRecordFile()`、异步下载系列接口
- 设备控制：`NET_clientDeviceControl()`、`NET_clientSetDevConfig()`、`NET_clientUploadFile()`

**章节来源**  
- [NetTVSDKClientInterface.h:28-510](file://SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h#L28-L510)