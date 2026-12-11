---
kind: error_handling
name: TVSDK 错误码体系与 C/C++ 混合的错误处理约定
category: error_handling
scope:
    - '**'
source_files:
    - SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h
    - SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h
    - SDK/af_sdk/sdk_share/include/NetTVSDKTransport.h
    - Hi3516/share/ipc_share/protocols/tvsdk/include/NetTVSDKServer.h
    - Hi3516/share/ipc_share/protocols/tvsdk/src/callbacks/tvsdk_callbacks.cpp
    - Hi3516/hi3516_ipc/main_app/stream_media/video/stream_video.cpp
    - Hi3516/hi3516_ipc/cgi-enc/cgic.c
---

## 1. 采用的系统/方案

仓库采用 **C 风格枚举 + 返回值** 的错误处理模型，没有使用异常（`throw`）或 `panic/recover`。核心错误类型集中在 SDK 公共头文件中，通过 `NET_COMMON_ECODE_E`、`NET_RECORD_ECODE_E`、`NET_TVMediaErrCode` 等枚举统一表达；IPC 平台业务层（Hi3516/RV1126B 的 main_app）则使用本地 `IpcRet_E` / `ERR_OK` / `ERR` 等整型返回码。

- TVSDK 公共错误码定义于 `SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h`，包含三个主要枚举：
  - `tagNETTVCommonErrCode`（通用错误码，如 `NET_E_FAILED=-1`、`NET_E_SUCCEED=0`、`NET_E_INVALID_PARAM=102`、`NET_E_NO_MEMORY=105`、`NET_E_TIMEOUT=114`、`NET_E_CONNECT_ERROR=200` 等）
  - `tagNETTVRecordErrCode`（录播相关，如 `NET_E_NO_DISK=-1001`、`NET_E_USER_DISK_NOSPACE=-1014`、`NET_E_SD_FULL=-1063`）
  - `tagNETTVMediaErrCode`（媒体播放相关，如 `NET_E_PLAYER_FAIL=1001`、`NET_E_FAIL_TO_DECODE=1528`、`NET_E_PACKET_LOSE=1525`）
- IPC 协议层在 `Hi3516/share/ipc_share/protocols/tvsdk/include/NetTVSDKServer.h` 中再次以 `enum tagNETTVServerErrCode` 形式暴露相同语义的错误码，供 IPC 服务端回调函数返回。

## 2. 关键文件与位置

| 文件 | 作用 |
|---|---|
| `SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h` | TVSDK 公共头，定义 `NET_COMMON_ECODE_E`、`NET_RECORD_ECODE_E`、`NET_TVMediaErrCode` 三大错误码枚举及 `NET_API` 导出宏 |
| `SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h` | HTTP URL 解析错误码（与上述枚举配合） |
| `SDK/af_sdk/sdk_share/include/NetTVSDKTransport.h` | 传输层错误码 |
| `Hi3516/share/ipc_share/protocols/tvsdk/include/NetTVSDKServer.h` | IPC 服务端接口头，重新声明 `NET_E_*` 错误码常量，供 IPC 应用回调使用 |
| `Hi3516/share/ipc_share/protocols/tvsdk/src/callbacks/tvsdk_callbacks.cpp` | TVSDK 回调实现，集中返回 `NET_E_NULL_POINT`、`NET_E_NO_USER`、`NET_E_SET_CFG_FAILED`、`NET_E_INVALID_PARAM` 等 |
| `Hi3516/hi3516_ipc/main_app/stream_media/video/stream_video.cpp` | 视频流模块，使用本地 `IpcRet_E` / `ERR` / `OK` 返回值，并通过 RAII 守卫 `VencStreamReleaseGuard` 兜底释放资源 |
| `Hi3516/hi3516_ipc/cgi-enc/cgic.c` | CGI 库，大量使用 `goto error;` + `return -1;` 的传统 C 错误路径 |
| `rv1126/rv1126b_ipc/main_app/**` | RV1126B 平台主程序，遵循与 Hi3516 相同的 `IpcRet_E` 约定 |

## 3. 架构与约定

### 3.1 三层错误码分层

1. **底层平台层**（Hi3516 MPI / RK MPP / 驱动）：返回芯片 SDK 定义的整型状态码（如 `OK`、`HI_ERR_XXX`），由平台适配层转换为上层错误码。
2. **IPC 业务层**（`main_app`）：内部使用 `IpcRet_E` 枚举（`ERR_OK` / `ERR` 等）+ `dlog_error` / `dlog_warn` 日志记录，不直接向上抛出。
3. **TVSDK 对外 API 层**：所有对外 C 接口统一返回 `NET_COMMON_ECODE_E`，调用方通过返回值判断成功/失败，并通过 `NET_TV_GetLastError`（见文档 `NET_TV_GetLastError.html`）获取详细错误信息。

### 3.2 回调函数的错误约定

IPC 服务端回调函数（如 `cb_set_user_password`、`validate_video_resolution`、`tvsdk_preserve_event_rules`）签名统一为 `NET_COMMON_ECODE_E`，注释明确说明“处理成功返回 `NET_E_SUCCEED`，其他值表示失败”。例如：

```cpp
static NET_COMMON_ECODE_E cb_set_user_password(pNET_UserPasswordInfo_S pInfo)
{
    if (!pInfo) return NET_E_NULL_POINT;
    // ...
    return NET_E_SET_CFG_FAILED;
}
```

### 3.3 资源释放的 RAII 兜底

在 `stream_video.cpp` 中，`VencStreamReleaseGuard` 类通过析构函数兜底释放 VENC 码流资源，避免异常路径长期占用编码器缓存。这是仓库内少数显式防御性编程示例，体现“即使发生异常也要归还资源”的约定。

### 3.4 传统 C 代码的错误路径

CGI 库 (`cgi-enc/cgic.c`) 使用经典的 `goto error;` + `return -1;` 模式，多处连续跳转至同一清理标签，属于第三方库遗留风格，未纳入 TVSDK 错误体系。

## 4. 观察到的约定与约束

- **对外 API 返回值必须使用 `NET_COMMON_ECODE_E`**：所有 TVSDK 对外 C 接口（包括回调）均以此枚举作为返回值，禁止直接返回 `int` 或自定义错误码。
- **成功值为 0**：`NET_E_SUCCEED = 0`，失败值为非零整数，调用方通过 `if (ret != NET_E_SUCCEED)` 判断错误。
- **参数校验优先返回 `NET_E_INVALID_PARAM`**：在 `tvsdk_callbacks.cpp` 和多个 demo 回调中，空指针或非法参数一律返回 `NET_E_INVALID_PARAM`。
- **配置操作失败返回 `NET_E_GET_CFG_FAILED` / `NET_E_SET_CFG_FAILED`**：区分读取与写入两类配置错误。
- **内存不足返回 `NET_E_NO_MEMORY` / `NET_E_NEED_MORE_MEMORY`**：前者用于分配失败，后者用于提示需要更大缓冲区。
- **超时统一返回 `NET_E_TIMEOUT`**：网络、IO、等待场景统一使用该错误码。
- **日志与错误码分离**：错误码负责传递结构化错误信息，`dlog_error` / `dlog_warn` 仅用于辅助诊断，不替代返回值检查。
- **无异常机制**：C 代码不使用 `try/catch`，C++ 代码（如 `stream_video.cpp`）虽引入 `<exception>` 但未见 `throw` 使用，错误通过返回值传播。
- **无全局 errno 依赖**：除 `NET_E_SYSCALL_FALIED` 注释提示“请查看 errno”外，业务错误不依赖 `errno`。
- **错误码分组命名**：通用错误（100~199）、连接/消息（200~299）、媒体播放（1001~15xx、2000+）、录制（-1xxx）按数值区间分组，便于分类处理。

## 5. 缺失或不一致之处

- `Hi3516/share/ipc_share/protocols/tvsdk/include/NetTVSDKServer.h` 与 `NetTVSDKCommon.h` 中的 `NET_E_*` 常量存在重复定义，两者需保持同步，否则可能产生编译期不一致风险。
- `main_app` 内部仍使用 `IpcRet_E` / `ERR` / `OK` 等本地错误码，未完全统一到 TVSDK 错误体系，跨进程边界时才转换。
- 未发现统一的错误码到人类可读字符串的映射表（如 `strerror` 风格函数），错误呈现依赖调用方自行处理。