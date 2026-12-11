---
kind: logging_system
name: IPC 固件日志系统：dlog + zlog 双栈与 TVSDK 日志管理接口
category: logging_system
scope:
    - '**'
source_files:
    - Hi3516/share/cam_share/common/log/dlog.h
    - Hi3516/share/cam_share/common/log/common/logcommon.c
    - Hi3516/share/cam_share/common/log/control/logcontrol.c
    - Hi3516/share/cam_share/common/log/nslog/nslog.c
    - Hi3516/ipc_platform/lib/zlog/zlog.cmake
    - Hi3516/share/ipc_share/control/task/sub_task/system_task.h
    - Hi3516/share/ipc_share/protocols/tvsdk/include/NetTVSDKServer.h
    - SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h
    - SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerImpl.h
---

## 1. 使用的系统与框架

本仓库采用**两层日志体系**：

- **应用层统一输出门面 `dlog`**（位于 `Hi3516/share/cam_share/common/log/dlog.h` 及 RV1126 侧的对应文件），封装了 `LOG_TRACE / LOG_DEBUG / LOG_INFO / LOG_WARN / LOG_ERROR` 五个级别，并通过 `dlog_trace/debug/info/warn/error` 宏自动注入 `__FILE__/__LINE__/__FUNCTION__`，同时附带 ANSI 颜色前缀（`LOG_LIGHT_PURPLE/BLUE/GREEN/YELLOW/RED`）。
- **底层输出引擎 `zlog`**（第三方库，位于 `Hi3516/ipc_platform/lib/zlog/`），用于本地文件落盘以及通过 UDP socket 远程转发。`nslog.c` 中通过 `dzlog_init()` 初始化 zlog，并注册自定义 `output(zlog_msg_t*)` 回调，将包含 `NOTICE` 字段的日志经 UDP 发送到远端。

此外，海思 MPP 内核侧有独立的 `CONFIG_OT_LOG_TRACE_SUPPORT` 开关（见 `hi_pipeline/mpp/include/autoconf.h`、`ot_debug.h`），属于芯片 SDK 自带的 trace 机制，与应用层 dlog/zlog 相互独立。

## 2. 关键文件与包

| 路径 | 作用 |
|---|---|
| `Hi3516/share/cam_share/common/log/dlog.h` | 五档日志级别定义 + `dlog_*` 宏包装 |
| `Hi3516/share/cam_share/common/log/common/logcommon.c` | 公共日志函数：`get_logPathPrefix()`、`get_dlogOutputLevel()`（默认返回 `LOG_TRACE`） |
| `Hi3516/share/cam_share/common/log/control/logcontrol.c` | 日志文件扫描与 JSON 打包（供 ExportLog 使用） |
| `Hi3516/share/cam_share/common/log/nslog/nslog.c` | zlog 远程输出：UDP socket、`init_remote_zlog()`、`NslogInit()`、进程级开关读取 `/opt/rk/nslog/nslog_status.conf` |
| `Hi3516/ipc_platform/lib/zlog/` | zlog 三方库源码/头文件/构建脚本 |
| `Hi3516/share/ipc_share/control/task/sub_task/system_task.h` | 暴露 `FindLog / ExportLog / TestLogServer / SetLogServer / GetLogServer` 等 TaskSubClass |
| `Hi3516/share/ipc_share/protocols/tvsdk/include/NetTVSDKServer.h` | TVSDK 对外 API：`NET_serverSetLogToFile(...)`、`NET_serverRegisterFindLogCb/SetLogServerCb/GetLogServerCb/ExportLogCb` |
| `SDK/af_sdk/sdk_server/src/interface/NetTVSDKServerImpl.h` | Server 侧实现入口 `DoSetLogToFile` |
| `SDK/af_sdk/sdk_client/include/NetTVSDKClientInterface.h` | Client 侧 `NET_clientSetLogToFile` 声明 |

RV1126 平台在 `rv1126/share/cam_share/common/log/dlog.h` 提供与 Hi3516 侧一致的 dlog 头文件，保证跨平台一致调用。

## 3. 架构与约定

### 3.1 日志级别
`dlog.h` 定义固定五级：
```
LOG_TRACE = 0   /* 跟踪日志 */
LOG_DEBUG = 1   /* debug日志 */
LOG_INFO  = 2   /* info日志 */
LOG_WARN  = 3   /* 警告日志 */
LOG_ERROR = 4   /* 错误日志 */
```
所有业务模块通过 `#include "dlog.h"` 后直接使用 `dlog(LOG_ERROR, ...)` 或 `dlog_error(...)` 宏输出。

### 3.2 本地文件落盘
由 TVSDK 提供的 `NET_serverSetLogToFile(nLogLevel, pstrLogDir, nLogFileSize, nLogFileNum)` 控制：设置日志目录、单文件大小、滚动文件数量。该 API 同时在 Hi3516 和 RV1126 平台的 `NetTVSDKServer.h` 中声明，并在 SDK server 侧通过 `DoSetLogToFile` 分发。

### 3.3 远程日志（zlog UDP）
`nslog.c` 维护全局状态 `g_nslog_status`（`NS_OPEN` / `NS_CLOSE`），启动时读取配置文件 `/opt/rk/nslog/nslog_status.conf`（若不存在则 `control_createConfig_file()` 创建默认条目）。当状态为 `NS_OPEN` 时调用 `init_remote_zlog()` → `dzlog_init(remote_conf_name, remote_output_type)` → 注册 `output()` 回调，仅转发包含 `NOTICE` 的消息到配置的 IP:Port。

### 3.4 按进程开关
`nslog_status.conf` 以 `[process_name]:flag` 形式记录每个进程的开关（如 `[daemon]:1`、`[filemanagement]:1`、`[remote]:1` 等），`control_readNslog_status(pProcessName)` 通过字符串匹配定位当前进程名并解析 flag。这是运行时动态开关的约定格式。

### 3.5 日志检索与导出
系统任务层暴露 `FindLog` / `ExportLog` 子任务，配合 `logcontrol.c` 中的 `getLogFiles()`：遍历指定目录、筛选 `.log` 后缀并按日期和设备类型过滤，最终用 cJSON 组装 `{DownloadPath, ToMac, logPaths:[{path}]}` 结构返回给上层。

### 3.6 TVSDK 日志配置 API
对外暴露一组回调注册 API：
- `NET_serverRegisterFindLogCb()`
- `NET_serverRegisterExportLogCb()`
- `NET_serverRegisterGetLogServerCb()`
- `NET_serverRegisterSetLogServerCb()`
- `NET_serverSetLogToFile()`
客户端侧对应 `NET_clientSetLogToFile()`。

## 4. 约定与约束

- **应用代码统一通过 `dlog.h` 输出**：仓库内绝大多数 C 源文件（`main_app/*`、`share/cam_share/*`、`share/ai_share/*`）均以 `#include "dlog.h"` 并使用 `dlog(LOG_*, ...)` 或 `dlog_*` 宏，未见直接调用 `printf` 作为调试输出的主流模式。
- **日志级别常量不可扩展**：`LOG_TRACE..LOG_ERROR` 在 `dlog.h` 中以 `#define` 硬编码，新增级别需修改头文件及 `dlog_printf` 分支。
- **远程日志启用条件**：`NslogInit()` 成功的前提是 `/opt/rk/nslog/nslog_status.conf` 中对应进程 flag 非 0；否则直接返回且保持 `g_nslog_status == NS_CLOSE`，不会建立 UDP socket。
- **远程输出仅透传含 `NOTICE` 的消息**：`output()` 中 `strstr(msg->buf,"NOTICE") == NULL` 即丢弃，意味着只有 zlog 规则命中 `NOTICE` 级别的日志才会被发送。
- **日志文件命名约定**：`getLogFiles()` 仅处理文件名中包含 `.log` 的文件，并按请求中的 `Date` 与 `TypeName` 字段做字符串匹配过滤。
- **默认输出级别**：`get_dlogOutputLevel()` 当前返回 `LOG_TRACE`（注释掉的设备差异化逻辑已禁用），即默认开启全部级别。
- **内核/驱动 trace 与应用日志隔离**：`CONFIG_OT_LOG_TRACE_SUPPORT`、`CONFIG_OT_LOG_TRACE_LEVEL` 等编译期宏控制的是 MPP 内核侧 trace，不与应用层 dlog/zlog 混用。
- **跨平台一致性**：Hi3516 与 RV1126 两套平台均在各自的 `share/cam_share/common/log/dlog.h` 提供相同接口，确保上层业务代码无需平台分支即可编译。