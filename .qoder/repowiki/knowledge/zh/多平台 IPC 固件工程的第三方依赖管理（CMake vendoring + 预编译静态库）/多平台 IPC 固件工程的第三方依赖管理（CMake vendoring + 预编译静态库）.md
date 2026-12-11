---
kind: dependency_management
name: 多平台 IPC 固件工程的第三方依赖管理（CMake vendoring + 预编译静态库）
category: dependency_management
scope:
    - '**'
source_files:
    - Hi3516/ipc_platform/third-party/softwareLicense.txt
    - Hi3516/share/cam_share/media/ipc_rtspserver/cmake/IpcRtspServerOptions.cmake
    - Hi3516/share/cam_share/media/ipc_rtspserver/cmake/SmolrtspOffline.cmake
    - Hi3516/share/cam_share/media/ipc_rtspserver/cmake/LibeventVendor.cmake
    - Hi3516/ipc_platform/lib/libevent/libevent.cmake
    - Hi3516/ipc_platform/lib/rtsp_smol/rtsp_smol.cmake
    - Hi3516/hi3516_ipc/ipc.cmake
    - rv1126/rk_pipeline/3rdparty/CMakeLists.txt
    - rv1126/rk_pipeline/3rdparty/3rdparty.cmake
    - Hi3516/share/ai_share/opencv4.5.5/lib/cmake/opencv4/OpenCVConfig.cmake
---

## 1. 总体方案

本仓库是面向 Hi3516CV610 与 RV1126B 两套芯片的 IPC 摄像机固件工程，**没有使用任何语言级包管理器**（无 `go.mod`/`package.json`/`requirements.txt`/`setup.py`）。依赖管理完全基于 **CMake + 源码 vendoring + 预编译静态归档** 的组合：

- 运行时 C/C++ 依赖以 **vendored 源码树** 形式存放在各子模块的 `third_party/` 或 `3rdparty/` 目录中；
- 平台相关二进制依赖（OpenCV、libevent、RKNN runtime、RGA）以 **预编译静态库/动态库** 形式通过 CMake target 暴露；
- 根文件系统镜像中的系统工具（busybox、nginx、openssl、curl 等）由外部脚本在 `Hi3516/ipc_platform/third-party/` 下提供，并以 `softwareLicense.txt` 集中登记许可证。

## 2. 关键文件与位置

| 类别 | 路径 | 作用 |
|---|---|---|
| 许可证清单 | `Hi3516/ipc_platform/third-party/softwareLicense.txt` | 按许可证类型（BSD/GPL/LGPL/MIT/OpenSSL/zlib/Apache 等）列出所有嵌入的开源组件及版本 |
| 平台第三方资源 | `Hi3516/ipc_platform/third-party/` / `rv1126/ipc_platform/third-party/` | 存放 nginx、html/ttf 字体、spawn-fcgi、`IpcComponents-V*.exe` 等打包进 rootfs 的二进制/资源 |
| RK 平台 3rdparty | `rv1126/rk_pipeline/3rdparty/CMakeLists.txt`、`3rdparty.cmake` | 声明 rknnmrt、librga 的头文件与 `.so/.a` 路径并 install 到 `lib/` |
| RTSP 服务端 vendoring | `Hi3516/share/cam_share/media/ipc_rtspserver/cmake/IpcRtspServerOptions.cmake`、`SmolrtspOffline.cmake`、`LibeventVendor.cmake` | smolrtsp 家族与 libevent 的 vendoring 入口 |
| 平台 libevent 接入 | `Hi3516/ipc_platform/lib/libevent/libevent.cmake` | 从 `ipc_platform/lib/libevent/` 加载已构建的 `libevent.a` 及其 evhttp/evdns/evws 补充归档 |
| 平台 smolrtsp 接入 | `Hi3516/ipc_platform/lib/rtsp_smol/rtsp_smol.cmake` | 加载 `libsmolrtsp.a` 静态库 |
| OpenCV 配置 | `Hi3516/share/ai_share/opencv4.5.5/lib/cmake/opencv4/OpenCVConfig.cmake`、`rv1126/rk_pipeline/lib/cmake/opencv4/OpenCVConfig.cmake` | 供上层 find_package(OpenCV) 定位预编译 OpenCV 4.5.5 |

## 3. 架构与约定

### 3.1 分层 vendoring 策略

- **应用层 vendoring**：`share/cam_share/media/ipc_rtspserver/third_party/smolrtsp/` 存放 smolrtsp、datatype99、interface99、metalang99、slice99 等上游源码。`SmolrtspOffline.cmake` 通过设置 `FETCHCONTENT_SOURCE_DIR_<NAME>` 和 `FETCHCONTENT_FULLY_DISCONNECTED=ON`，强制 CMake 只从本地 vendored 目录拉取，禁止联网下载。
- **平台层 vendoring**：`ipc_platform/lib/<library>/` 存放跨平台复用的预编译静态库（如 `libevent.a`、`libsmolrtsp.a`），由 `ipc.cmake` 统一 include。
- **芯片 SDK 层 vendoring**：`rv1126/rk_pipeline/3rdparty/{rknpu2,librga}/` 存放 Rockchip 官方 SDK 头文件与 `.so/.a`。

### 3.2 可插拔后端

`Hi3516/hi3516_ipc/ipc.cmake` 通过 `IPC_RTSP_BACKEND` 缓存变量选择 RTSP 后端：

```cmake
set(IPC_RTSP_BACKEND "smolrtsp" CACHE STRING "RTSP 后端：smolrtsp（新）| live555（旧）")
```

当为 `smolrtsp` 时 include `libevent.cmake`；否则报错要求必须是 `smolrtsp` 或 `live555`。这使 RTSP 实现成为可切换的依赖项。

### 3.3 libevent 双模式

`IpcRtspServerOptions.cmake` 定义 `IPC_RTSP_LIBEVENT_MODE`（`SOURCE` 或 `SDK`）：

- `SOURCE` 模式：从 `IPC_RTSP_LIBEVENT_ROOT`（默认 `third_party/libevent`）作为独立源码工作树 add_subdirectory；
- `SDK` 模式：从 `IPC_RTSP_LIBEVENT_SDK_DIR` 指向的 staging 目录加载预编译产物。

`LibeventVendor.cmake` 在找不到 `CMakeLists.txt` 时给出明确提示，要求用 `-DIPC_RTSP_LIBEVENT_ROOT=<独立源码工作树>` 指定。

### 3.4 离线构建约束

`SmolrtspOffline.cmake` 显式关闭 FetchContent 的网络能力：

```cmake
set(FETCHCONTENT_FULLY_DISCONNECTED ON CACHE BOOL "禁止 FetchContent 联网下载" FORCE)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON CACHE BOOL "禁止 FetchContent 更新步骤" FORCE)
```

并在循环中对 slice99/metalang99/datatype99/interface99 逐一检查 `${IPC_RTSP_VENDOR_ROOT}/${dep}/CMakeLists.txt` 是否存在，缺失则 `FATAL_ERROR`。

### 3.5 预编译静态库校验

`Hi3516/ipc_platform/lib/libevent/libevent.cmake` 在构建前检查 `libevent.a` 与 `config.h` 是否存在，缺失时提示需先在 `cam_opensource_library/libevent-openipc` 执行 `./compile.sh <cross-prefix>` 并将产物同步到 `ipc_platform/lib/libevent/`。对 evhttp/evdns/evws 三个补充归档也做存在性检查并 warning。

`Hi3516/ipc_platform/lib/rtsp_smol/rtsp_smol.cmake` 同样检查 `libsmolrtsp.a`，缺失时提示需要先构建 `libipc_rtspserver.a` 与 `libsmolrtsp.a`。

## 4. 约定与规则

- **依赖来源**：所有第三方 C/C++ 依赖均以 vendored 源码或预编译归档形式存在于仓库内，不依赖远程包管理器安装。
- **许可证合规**：`Hi3516/ipc_platform/third-party/softwareLicense.txt` 按许可证分类列出全部嵌入组件（含 busybox、nginx、openssl、curl、jsoncpp、jQuery、protobuf、sqlite/sqlcipher 等）及对应版本号，作为产品分发时的开源合规清单。
- **离线构建**：smolrtsp 系列依赖必须通过 `IPC_RTSP_VENDOR_ROOT` 指向本地 vendored 目录，且 `FETCHCONTENT_FULLY_DISCONNECTED` 被强制开启，禁止构建期联网。
- **平台库前置条件**：libevent 与 smolrtsp 的静态归档必须由外部工程（`cam_opensource_library/libevent-openipc` 等）使用目标交叉工具链预先构建，再同步到 `ipc_platform/lib/<lib>/`，消费方仅负责链接。
- **OpenCV 固定版本**：AI 侧使用 OpenCV 4.5.5，通过 `share/ai_share/opencv4.5.5/` 下的 `OpenCVConfig.cmake` 暴露给 find_package。
- **Rockchip SDK 绑定**：RV1126 平台的 rknnmrt 与 librga 直接引用 `rv1126/rk_pipeline/3rdparty/` 下的 SDK 目录，install 到输出 `lib/`。
- **可选特性开关**：通过 CMake cache 选项控制依赖行为，如 `IPC_RTSP_SHARED`、`IPC_RTSP_EXCEPTIONS`、`IPC_RTSP_WITH_MJPEG`、`IPC_RTSP_WARNINGS_AS_ERRORS`、`IPC_RTSP_BUILD_TESTS`、`IPC_RTSP_BUILD_POC`、`IPC_RTSP_LIBEVENT_BROKEN_MMAP`、`CMAKE_DISABLE_PRECOMPILE_HEADERS` 等。

## 5. 未覆盖范围

仓库中没有发现 Python/Node.js/Go/Rust 等语言的依赖清单文件（`requirements.txt`、`package.json`、`go.mod`、`Cargo.toml`），也没有私有 PyPI/npm registry 或 GOPRIVATE 配置。辅助工具目录 `tools/` 下的 Python 脚本未附带依赖声明，属于一次性脚本而非可发布包。