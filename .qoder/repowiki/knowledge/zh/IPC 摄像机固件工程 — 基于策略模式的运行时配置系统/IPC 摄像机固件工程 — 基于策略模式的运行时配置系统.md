---
kind: configuration_system
name: IPC 摄像机固件工程 — 基于策略模式的运行时配置系统
category: configuration_system
scope:
    - '**'
source_files:
    - Hi3516/share/ipc_share/design/config/config_strategy.h
    - Hi3516/share/ipc_share/design/config/config_module.h
    - Hi3516/hi3516_ipc/main_app/config/config_manager.h
    - Hi3516/hi3516_ipc/main_app/config/config_manager.cpp
    - Hi3516/hi3516_ipc/main_app/config/strategies/strategy_factory.h
    - Hi3516/hi3516_ipc/main_app/config/strategies/video_strategies.h
    - Hi3516/hi3516_ipc/main_app/config/strategies/system_strategies.h
    - Hi3516/share/ipc_share/common/define/path_define.h
    - Hi3516/hi3516_ipc/include/share_define.h
    - rv1126/share/ipc_share/design/config/config_module.h
    - rv1126/rv1126b_ipc/main_app/config/config_manager.h
    - rv1126/rv1126b_ipc/main_app/config/strategies/strategy_factory.h
---

## 1. 总体方案

本仓库为 IPC 摄像机固件（Hi3516CV610 / RV1126B 双平台 TVSDK），其运行时配置系统由 C++ 层实现，核心采用 **模板化的 Strategy + Module 模式**：
- `CConfigStrategy<T>` 定义“填充默认值 + 业务定制”的抽象接口；
- `CConfigModule<T>` 是通用配置模块，负责从 JSON 文件读写、在缺失时回写默认配置；
- `CConfigManager` 作为全局单例，按设备型号通过 `CStrategyFactory` 选择具体策略，组装各业务模块。

配置文件统一以 **JSON 文本** 形式持久化到板端文件系统，路径集中由宏定义管理。没有发现独立的 YAML/TOML/`.env` 加载器；环境变量与编译期宏（`DEVICE_CODE`、`HARDWARE_VERSION`、`SYSTEM_VERSION` 等）仅用于填充默认值，不作为运行时覆盖机制。

## 2. 关键文件

| 作用 | Hi3516 路径 | RV1126 路径 |
|---|---|---|
| 策略接口 | `Hi3516/share/ipc_share/design/config/config_strategy.h` | `rv1126/share/ipc_share/design/config/config_strategy.h` |
| 通用配置模块 | `Hi3516/share/ipc_share/design/config/config_module.h` | `rv1126/share/ipc_share/design/config/config_module.h` |
| 全局配置管理器 | `Hi3516/hi3516_ipc/main_app/config/config_manager.{h,cpp}` | `rv1126/rv1126b_ipc/main_app/config/config_manager.{h,cpp}` |
| 策略工厂 | `Hi3516/hi3516_ipc/main_app/config/strategies/strategy_factory.h` | `rv1126/rv1126b_ipc/main_app/config/strategies/strategy_factory.h` |
| 视频策略 | `Hi3516/hi3516_ipc/main_app/config/strategies/video_strategies.h` | `rv1126/rv1126b_ipc/main_app/config/strategies/video_strategies.h` |
| 系统信息策略 | `Hi3516/hi3516_ipc/main_app/config/strategies/system_strategies.h` | `rv1126/rv1126b_ipc/main_app/config/strategies/system_strategies.h` |
| 所有配置文件路径宏 | `Hi3516/share/ipc_share/common/define/path_define.h` | `rv1126/share/ipc_share/common/define/path_define.h` |
| 设备型号常量 | `Hi3516/hi3516_ipc/include/share_define.h` (`DEVICE_CODE`) | `rv1126/rv1126b_ipc/include/share_define.h` |

## 3. 架构与约定

### 3.1 启动流程
1. `stream_main.cpp` 调用 `CConfigManager::init()`。
2. `CConfigManager` 读取编译期宏 `DEVICE_CODE` 作为当前设备型号。
3. 对每个业务域（目前为 video、system/DeviceInfo_S），调用 `CStrategyFactory::createXxxStrategy(model)` 创建策略实例。
4. 用该策略构造 `CConfigModule<T>`，并调用 `init()`。
5. `CConfigModule::init()` 通过 `Convert::read_file(path, config)` 尝试解析 JSON；失败则调用策略的 `fillDefault` → `customize`，再 `Convert::write_file` 回写默认文件。

### 3.2 多产品型号适配
`strategy_factory.h` 中硬编码了 TV-3852T / TV-3852H / TV-3852TL / TV-3852HL / TV-3852TL4G / TV-3852TLW 等型号分支，未知型号回退到 `*Default` 策略并打 warn 日志。新增型号需同时修改工厂和策略头文件。

### 3.3 配置文件布局
所有用户可编辑配置均位于 `/opt/cam/.config/user_data/`（宏 `USER_DATA_PATH`），文件名全部为 `*.json`，例如：
- `video_config.json`、`device_info.json`
- `event_*.json`（移动侦测、人脸、烟火、垃圾暴露等数十种事件）
- `network.json`、`wifi.json`、`gb28181_client.json`、`onvif.json`、`https.json` 等网络/协议配置
- `record_schedule.json`、`capture_plan.json`、`osd_config.json` 等功能配置
- `register/register.json`、`ActivationInfo.json` 等注册/激活数据（位于 `DESIGN_DATA_PATH`）

AI 模型相关配置位于 `/opt/cam/.config/design_data/`（`DESIGN_DATA_PATH`），如 `ai_face_detection.json`、`aiRknnConfig.json`、`ai_rkllm_analysis.json`。

### 3.4 Convert 序列化层
`CConfigModule` 依赖 `Convert::read_file` / `Convert::write_file` 完成 JSON ↔ 结构体转换，该接口在 `share_define.h` 附近引入，具体实现在共享库中（未在已读文件中展开）。这是配置格式（JSON）与内存模型之间的唯一边界。

### 3.5 与 TVSDK 上层的关系
TVSDK 对外暴露的 `GetDevConfig` / `SetDevConfig` 等 API（见 `docs/helpndoc_tvsdk_topics/` 下的 HTML 文档）最终会落到这些 JSON 文件的读写，但 SDK 侧的序列化细节不在本仓库的 C++ 应用层内。

## 4. 约定与约束

- **配置文件位置约定**：所有用户数据配置文件必须使用 `path_define.h` 中定义的 `*_CONFIG_FILE` 宏引用，路径统一落在 `USER_DATA_PATH`（即 `/opt/cam/.config/user_data/`）或 `DESIGN_DATA_PATH`（`/opt/cam/.config/design_data/`），禁止业务代码直接拼接字符串路径。
- **文件格式约定**：配置统一为 JSON 文本，由 `Convert` 组件序列化为对应结构体；新增配置类型需同时提供结构体定义与 `Convert` 特化。
- **默认值生成约定**：每个 `CConfigStrategy<T>` 必须实现 `fillDefault` 与 `customize` 两个纯虚函数；当配置文件不存在或解析失败时，`CConfigModule` 会先调用 `fillDefault` 再调用 `customize`，并将结果写回磁盘。
- **多型号扩展约定**：新增产品型号需在 `strategy_factory.h` 的 `createVideoStrategy` / `createDeviceInfoStrategy` 中添加分支，并在 `video_strategies.h` / `system_strategies.h` 中提供对应的策略类；未知型号将触发 `dlog_warn` 并使用 Default 策略。
- **设备标识来源**：运行时的设备型号来自编译期宏 `DEVICE_CODE`（由 `share_define.h` 映射到 `DEVICE_PROFILE_CODE`），而非从环境变量或命令行参数读取。
- **无运行时环境变量覆盖**：未发现任何 `.env`、`getenv` 注入或运行时优先级覆盖逻辑；编译期宏（`DEVICE_NAME`、`HARDWARE_VERSION`、`SYSTEM_VERSION`、`WEB_VERSION`、`GPIO_INPUT_COUNT` 等）仅在 `fillDefault` 阶段被写入默认配置。
- **无独立 feature flag 系统**：功能开关通过条件编译宏（如 `ENABLE_GAT1400_SRC`、`ENABLE_AI_STUDENT`）控制是否导出相应配置路径，而不是运行时 feature flag。
- **跨平台一致性**：Hi3516 与 RV1126 两套 main_app 下各自维护一份 `config_manager.*` 与 `strategies/*`，但共享同一份 `share/ipc_share/design/config/{config_strategy.h, config_module.h}` 与 `common/define/path_define.h`，保证两平台配置语义一致。