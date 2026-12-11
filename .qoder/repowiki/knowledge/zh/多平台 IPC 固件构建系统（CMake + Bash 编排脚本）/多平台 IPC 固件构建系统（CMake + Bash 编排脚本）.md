---
kind: build_system
name: 多平台 IPC 固件构建系统（CMake + Bash 编排脚本）
category: build_system
scope:
    - '**'
source_files:
    - Hi3516/build.sh
    - Hi3516/ipc_platform/build/path.conf
    - Hi3516/ipc_platform/build/make_process.sh
    - Hi3516/hi3516_ipc/CMakeLists.txt
    - Hi3516/hi3516_ipc/ipc.cmake
    - Hi3516/ipc_platform/ipc_platform.cmake
    - rv1126/rv1126b_ipc/CMakeLists.txt
    - rv1126/rv1126b_ipc/ipc.cmake
    - rv1126/rk_pipeline/rk_pipeline.cmake
    - rv1126/rv1126b_2ti_firmware/build.sh
---

## 1. 总体方案

仓库采用 **CMake** 作为跨平台编译配置核心，配合 **Bash 编排脚本** 完成参数解析、设备/镜头/项目类型选择、版本号生成、升级包与固件镜像打包。顶层 `build.sh` 已损坏不可用；实际入口是各平台子目录下的 `build.sh`：
- Hi3516CV610 平台：`Hi3516/build.sh`
- RV1126B 平台：`rv1126/rv1126b_2ti_firmware/build.sh`

两套平台共享 `share/{ai_share,cam_share,ipc_share}` 业务代码，通过各自的 `ipc.cmake` 引入平台适配层（`hi_pipeline` / `rk_pipeline`）和第三方库。

## 2. 关键文件与职责

| 文件 | 职责 |
|---|---|
| `Hi3516/build.sh` | 顶层编排：解析 `-m/-b/-d/-s/--project/-p/-i/-a/--all-focal/--all-project/--batch-itc-models/--daily/--copyright` 等选项，调用 `make_process.sh` 编译、`make_packet.sh` 打升级包、`make_image.sh` 打固件包 |
| `Hi3516/ipc_platform/build/path.conf` | 全局路径、设备/镜头/项目白名单、版本号自动提取、蓝牙运行时拷贝、共享库去重等公共函数 |
| `Hi3516/ipc_platform/build/make_process.sh` | CMake 配置缓存判断、增量编译、`RelWithDebInfo` 下生成 `.debug` 符号文件 |
| `Hi3516/hi3516_ipc/CMakeLists.txt` | 顶层 CMake 入口，`add_subdirectory(main_app, daemon, operation, record, upgrade, test_venc_batch_crop)` |
| `Hi3516/hi3516_ipc/ipc.cmake` | Hi3516 平台 CMake 配置：工具链、可选 RTSP/WS/OSD 后端、DEVICE_TYPE/SENSOR_TYPE/PROJECT_TYPE 宏注入、编译器 flags |
| `Hi3516/ipc_platform/ipc_platform.cmake` | 交叉编译工具链定义：`arm-v01c02-linux-musleabi-gcc/g++/ar/ranlib/ld` |
| `rv1126/rv1126b_ipc/CMakeLists.txt` | RV1126B 顶层 CMake 入口 |
| `rv1126/rv1126b_ipc/ipc.cmake` | RV1126B 平台 CMake 配置，引用 `rk_pipeline` 及大量第三方库 |
| `rv1126/rk_pipeline/rk_pipeline.cmake` | 媒体管线模块聚合（adec/aenc/ai/ao/common/rgn/tde/venc/vi/vpss/vdec/vgs/vo） |
| `rv1126/rv1126b_2ti_firmware/build.sh` | RV1126B 固件镜像打包：`mkfs_ext4.sh` → EXT4 镜像 → `Linux_Pack_Firmware/mk-update_pack.sh` 生成 `update.img` |
| `SDK/af_sdk/sdk_server/sdk_server.cmake` / `sdk_share/sdk_share.cmake` | TVSDK 服务端与共享库的 CMake 配置 |

## 3. 架构与约定

### 3.1 平台分层
```
share/          ← 业务代码（AI、摄像机、IPC 通用）
├── ai_share/
├── cam_share/
└── ipc_share/
Hi3516/         ← 海思平台适配
├── hi_pipeline/        ← MPP/SVP/Cipher 封装
├── ipc_platform/       ← 交叉工具链、第三方库、打包脚本
└── hi3516cv610/        ← 芯片 SDK（bin/rootfs_debug_musl_arm）
rv1126/           ← Rockchip 平台适配
├── rk_pipeline/        ← RK MPI 多媒体管线封装
├── rv1126b_ipc/        ← IPC 应用 CMake
└── rv1126b_*_firmware/ ← 固件镜像打包
```

### 3.2 构建流水线
1. `Hi3516/build.sh` 解析参数后，根据 `-p/--packet` 或 `-i/--img` 进入升级包/固件包流程，否则走 `make_process.sh` 编译。
2. `make_process.sh` 检查 `output/cmake_temp/CMakeCache.txt`，当 `BUILD_VERSION`/`DEVICE_TYPE`/`SENSOR_TYPE`/`PROJECT_TYPE` 任一变化时重新执行 `cmake -B output/cmake_temp`，并软链接 `compile_commands.json` 到项目根目录。
3. 升级包流程：`make_packet.sh` 产出 `<device>-<chip>-<sensor>[APP/MODEL/LIB/CUSTOM/SCRIPT]-<version>-中文-升级包-<project>.bin/.tar.gz`。
4. 固件包流程：先调用升级包流程，再调用 `make_image.sh` 产出 `<device>-<chip>-<sensor>-<version>-中文-固件包-<project>.zip`。
5. RV1126B 侧独立流程：`mkfs_ext4.sh` 将 `image/rootfs_glibc_rv1126b` 打包为 7GB EXT4 镜像，再由 `mk-update_pack.sh` 生成 `update.img`。

### 3.3 版本策略
- 版本号优先级：命令行 `-v` > 从 `include/share_define.h` 中按 `DEVICE_TV_<型号>` 宏分支自动提取 `DEVICE_PROFILE_SYSTEM_VERSION`。
- `--daily`：追加 `-YYYYMMDDNNN` 后缀（`NNN` 每日归零，记录在 `build_count.txt`）。
- `--copyright`：版本号转为软著格式（去掉 minor.patch 之间的点），文件名以 `COPYRIGHT_PREFIX="AI网络摄像机安全管理软件V3.293"` 包裹。
- Git 版本写入 `include/git_version.h`（`_VERSION` 宏）。

### 3.4 设备/镜头/项目矩阵
- 设备型号白名单：`TV-3852T/H/TL/HL/TL4G/TLW/HZT`，由 `path.conf` 中的 `DEVICE_TYPES` 数组校验。
- 镜头型号白名单：`sc500ai-f4mm`、`sc533hai-f2_8mm/f4mm/f6mm/f8mm`。
- 项目类型白名单：`itc`、`中性`。
- `--all-focal`：根据 `DEVICE_FOCAL_LENGTHS` 映射表展开当前设备支持的所有焦距。
- `--all-project`：遍历所有项目类型。
- `--batch-itc-models`：固定对四款 ITC 设备（`TV-3852HL/TL/TLW/TL4G`）串行执行完整构建流程，禁止与其他模式混用。

### 3.5 依赖与开关
- 每个第三方库在 `ipc_platform/lib/<lib>/<lib>.cmake` 中单独声明，由平台 `ipc.cmake` 按需 include。
- 可插拔后端：`IPC_RTSP_BACKEND`（`smolrtsp` | `live555`）、`IPC_WS_BACKEND`（`evws` | `libwebsockets`）、`IPC_OSD_FONT_BACKEND`（`dotfont` | `sdl`）。
- 蓝牙能力由 `device_profiles.cmake` 统一控制，打包阶段通过读取 `CMakeCache.txt` 中的 `IPC_CAP_BLUETOOTH` 决定是否拷贝 D-Bus/BlueZ 运行环境。

## 4. 约定与约束

- **必须显式传递 DEVICE_TYPE**：两个平台的 `ipc.cmake` 均 `message(FATAL_ERROR "DEVICE_TYPE 未定义")`，不允许隐式默认值。
- **SENSOR_TYPE 必须为 `<model>-<focal>` 双段格式**：`ipc.cmake` 中以 `-` 拆分并校验长度为 2，否则 `FATAL_ERROR`。
- **BUILD_MODE 仅允许 Release/Debug/RelWithDebInfo**：由 `check_buile_type` 在白名单中校验。
- **设备/镜头/项目类型必须来自 path.conf 白名单**：`set_device_type`/`set_sensor_type`/`set_project_type` 会拒绝不在数组中的值。
- **打包前必须先完整编译一次**：`get_bluetooth_build_enabled` 要求 `CMakeCache.txt` 存在且 `DEVICE_TYPE` 一致，否则报错“请先完整编译再打包”。
- **Release 构建默认 strip 符号并启用 GC sections**：`-s -Os -ffunction-sections -fdata-sections` + `-Wl,--gc-sections`；`RelWithDebInfo` 保留调试符号但同样做 GC sections。
- **C/C++ 标准**：RV1126B 使用 C++17（`CMAKE_CXX_STANDARD 17`），Hi3516 使用 C++11（注释说明富瀚 gcc 6.5 不支持 C++17 库特性）。
- **所有 shell 脚本以 `set -e` 开头**，命令失败立即退出。
- **输出目录统一位于 `output/`**：`bin/`、`bin_strip/`、`packet/`、`image/`、`cmake_temp/`。
- **RV1126B 固件镜像固定为 7GB EXT4**：`PART_SIZE="7516192768"`。
- **软著模式文件名统一加前缀**：`COPYRIGHT_PREFIX="AI网络摄像机安全管理软件V3.293"`，版本号转为 `V<major>.<minor><patch>` 格式。
- **蓝牙运行时与 CMake 开关强一致**：打包阶段通过 `cmake_cache_get("IPC_CAP_BLUETOOTH", ...)` 读取同一缓存值，避免源码树与产物不一致。

## 5. 缺失项

仓库未发现 CI 配置文件（无 `.github/workflows`、`.gitlab-ci.yml`、Jenkinsfile 等），也未发现 Dockerfile；构建完全依赖本地 shell + CMake 手工触发。