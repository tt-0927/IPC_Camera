# ISP图像信号处理

<cite>
**本文引用的文件**   
- [Hi3516 平台 ISP README](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/README.md)
- [Hi3516 ISP 运行时启动器声明](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/bootstrap/isp_runtime_bootstrap.h)
- [Hi3516 ISP 运行时启动器实现](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/bootstrap/isp_runtime_bootstrap.cpp)
- [Hi3516 ISP 参数映射与运行策略配置加载实现](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/config/isp_profile_config_loader.cpp)
- [Hi3516 ISP 参数适配端口声明](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/platform/isp_parameter_applier_hi3516.h)
- [Hi3516 ISP 参数适配端口实现](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/platform/isp_parameter_applier_hi3516.cpp)
- [ISP 参数控制模块接口](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h)
- [Hi3516 MPP 公共 ISP 头文件](file://Hi3516/hi_pipeline/mpp/include/ot_common_isp.h)
- [Hi3516 MPP 公共 3A 头文件](file://Hi3516/hi_pipeline/mpp/cbb/isp/include/ot_common_3a.h)
- [MPP 示例 ISP 公共实现](file://Hi3516/hi_pipeline/mpp/common/sample_comm_isp.c)
- [场景参数内部设置实现](file://Hi3516/hi_pipeline/mpp/common/scene_setparam_inner.c)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与功耗优化](#性能与功耗优化)
8. [调试与问题排查](#调试与问题排查)
9. [结论](#结论)

## 简介
本技术文档面向海思 Hi3516 平台的图像信号处理器（ISP）子系统，围绕代码仓库中 Hi3516 平台适配层、共享业务服务、MPP 底层接口和场景参数系统展开。文档重点说明：
- ISP 处理流水线：从传感器 RAW 数据到色彩校正、白平衡、自动曝光、降噪、宽动态、去雾、HDR 等关键算法在系统中的组织方式。
- 配置参数体系：传感器初始化、3A 算法参数、图像质量参数、日夜场景切换、Gamma 后处理、IR-CUT 联动等。
- 场景模式策略：室内、室外、低光照等环境下的参数调整思路。
- 性能优化：处理延迟、功耗控制和内存使用优化建议。
- 常见问题与调试方法：噪点抑制、去雾、HDR 等高级功能的配置方法与排障流程。

## 项目结构
Hi3516 平台的 ISP 适配层位于 `hi3516_ipc/main_app/stream_media/video/isp`，负责把上层共享 ISP 业务服务与底层 MPP 能力对接起来。其核心职责包括：
- 构建并注册共享 ISP 业务服务。
- 提供平台适配器，将通用参数下发给 `CIspControl`。
- 管理场景资源、日夜检测、补光与 IR-CUT 外设。
- 通过 INI 配置加载网页参数映射与运行策略。

```mermaid
graph TB
A["应用层<br/>视频流主程序"] --> B["共享 ISP 业务服务<br/>CIspBusinessService"]
B --> C["Hi3516 运行时启动器<br/>CHi3516IspRuntimeBootstrap"]
C --> D["平台适配器<br/>CIspParameterApplierHi3516"]
D --> E["ISP 参数控制门面<br/>CIspControl"]
E --> F["MPP 公共 ISP 接口<br/>ot_common_isp.h / sample_comm_isp.c"]
C --> G["场景参数系统<br/>scene_setparam_inner.c"]
C --> H["传感器与 3A 库注册<br/>sample_comm_isp.c"]
```

**图表来源**
- [Hi3516 平台 ISP README:1-72](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/README.md#L1-L72)
- [Hi3516 ISP 运行时启动器实现:46-167](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/bootstrap/isp_runtime_bootstrap.cpp#L46-L167)
- [Hi3516 ISP 参数适配端口实现:14-54](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/platform/isp_parameter_applier_hi3516.cpp#L14-L54)
- [MPP 示例 ISP 公共实现:365-401](file://Hi3516/hi_pipeline/mpp/common/sample_comm_isp.c#L365-L401)

**章节来源**
- [Hi3516 平台 ISP README:1-72](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/README.md#L1-L72)

## 核心组件
本节梳理 Hi3516 ISP 子系统的关键组件及其职责。

| 组件 | 主要职责 | 关键接口或行为 |
| --- | --- | --- |
| CHi3516IspRuntimeBootstrap | 创建硬件参数、驱动、适配器，注册共享业务服务，完成 ISP 运行时初始化 | `init()`、`deinit()` |
| CIspParameterApplierHi3516 | 将通用图像、曝光、背光、AWB、降噪、镜像参数映射到 Hi3516 设置，并在场景生效后应用 Gamma | `apply_image()`、`apply_exposure()`、`apply_backlight()`、`apply_awb()`、`apply_nr()`、`apply_mirror()`、`on_scene_applied()` |
| CIspControl | ISP 参数控制门面，封装网页参数到 MPP 参数的映射、调参画像注入、Gamma 应用 | `set_*`、`get_*`、`set_tuning_profile()`、`apply_gamma_attr()` |
| ot_common_isp.h | 定义 ISP 公共数据结构、错误码、AE/AWB/NR/DRC/WDR/CSC 等模块属性 | AE、AWB、NR、DRC、WDR、CSC、DP、CA、CLUT 等结构体 |
| scene_setparam_inner.c | 场景参数内部设置，按 ISO、WDR 比例、时间滤波等动态计算 DRC、NR、Gamma、CA 等参数 | `scene_set_isp_drc_attr()`、`scene_set_nr_attr_para()`、`scene_blend_tone_mapping()` |
| sample_comm_isp.c | 传感器回调、3A 库注册、ISP 运行线程、镜像翻转等底层示例逻辑 | `sample_comm_isp_sensor_regiter_callback()`、`sample_comm_isp_run()` |

**章节来源**
- [Hi3516 ISP 运行时启动器声明:27-51](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/bootstrap/isp_runtime_bootstrap.h#L27-L51)
- [Hi3516 ISP 参数适配端口声明:18-81](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/platform/isp_parameter_applier_hi3516.h#L18-L81)
- [ISP 参数控制模块接口:17-250](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h#L17-L250)
- [Hi3516 MPP 公共 ISP 头文件:146-180](file://Hi3516/hi_pipeline/mpp/include/ot_common_isp.h#L146-L180)
- [场景参数内部设置实现:471-683](file://Hi3516/hi_pipeline/mpp/common/scene_setparam_inner.c#L471-L683)
- [MPP 示例 ISP 公共实现:365-401](file://Hi3516/hi_pipeline/mpp/common/sample_comm_isp.c#L365-L401)

## 架构总览
Hi3516 的 ISP 架构采用“共享业务服务 + 平台适配器 + MPP 底层”的分层设计。共享核心不直接操作硬件，而是通过四个适配边界调用平台实现；平台侧则负责把通用参数转换为 Hi3516 的 MPP 设置。

```mermaid
classDiagram
class CHi3516IspRuntimeBootstrap {
+init() int
+deinit() int
}
class CIspParameterApplierHi3516 {
+set_runtime_scene_context(enRuntimeScene) int
+apply_image(stConfig) int
+apply_exposure(stConfig) int
+apply_backlight(stConfig) int
+apply_awb(stConfig) int
+apply_nr(stConfig) int
+apply_mirror(stConfig) int
+on_scene_applied(enRuntimeScene) int
}
class CIspControl {
+set_imageParam_attr(stImage) int
+set_exposure_attr(stExpAttr) int
+set_awb_attr(stAwbInfo) int
+set_nr_attr(stDnrInfo) int
+set_backLight_attr(stBackAttr) int
+set_videoMirror_attr(stVideoAdjust) int
+set_tuning_profile(pProfile) int
+apply_gamma_attr() int
}
class OtCommonIsP {
<<MPP 公共接口>>
}
class SceneSetParamInner {
<<场景参数内部设置>>
}
CHi3516IspRuntimeBootstrap --> CIspParameterApplierHi3516 : "创建并注册"
CIspParameterApplierHi3516 --> CIspControl : "参数映射与下发"
CIspControl --> OtCommonIsP : "调用 MPP 设置"
CHi3516IspRuntimeBootstrap --> SceneSetParamInner : "场景参数动态计算"
```

**图表来源**
- [Hi3516 ISP 运行时启动器声明:27-51](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/bootstrap/isp_runtime_bootstrap.h#L27-L51)
- [Hi3516 ISP 参数适配端口声明:18-81](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/platform/isp_parameter_applier_hi3516.h#L18-L81)
- [ISP 参数控制模块接口:17-250](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h#L17-L250)
- [场景参数内部设置实现:471-683](file://Hi3516/hi_pipeline/mpp/common/scene_setparam_inner.c#L471-L683)

## 详细组件分析

### 运行时启动器：CHi3516IspRuntimeBootstrap
该启动器是 Hi3516 ISP 共享服务的入口。它负责：
- 构建 ISP 支持的功能和参数范围。
- 加载 ISP 参数映射与运行策略 INI。
- 构建补光和 IR-CUT 板级参数。
- 创建平台适配器，并把补光、IR-CUT 接入共享外设控制器。
- 设置时间要求与时钟回调，创建共享业务服务。
- 向 `CIspManage` 注册服务并执行初始化。

```mermaid
sequenceDiagram
participant App as "应用层"
participant Bootstrap as "CHi3516IspRuntimeBootstrap"
participant Service as "CIspBusinessService"
participant Manage as "CIspManage"
participant Control as "CIspControl"
App->>Bootstrap : init()
Bootstrap->>Bootstrap : 构建能力与配置
Bootstrap->>Bootstrap : 创建平台适配器与驱动
Bootstrap->>Service : 构造共享业务服务
Bootstrap->>Manage : set_business_service(Service)
Bootstrap->>Manage : init()
Manage-->>Bootstrap : 初始化结果
Bootstrap-->>App : 返回 OK 或错误码
```

**图表来源**
- [Hi3516 ISP 运行时启动器实现:46-167](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/bootstrap/isp_runtime_bootstrap.cpp#L46-L167)

**章节来源**
- [Hi3516 平台 ISP README:33-45](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/README.md#L33-L45)
- [Hi3516 ISP 运行时启动器实现:46-167](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/bootstrap/isp_runtime_bootstrap.cpp#L46-L167)

### 参数适配端口：CIspParameterApplierHi3516
该适配器是共享核心与 Hi3516 平台之间的参数桥。它将通用配置映射为 `CIspControl` 的设置：
- 图像参数：亮度、对比度、饱和度、锐度。
- 曝光参数：自动/手动曝光及防横纹。
- 背光参数：背光补偿、WDR、HLC。
- 白平衡参数：自动/手动 AWB。
- 降噪参数：空域/时域降噪。
- 镜像参数：传感器镜像翻转。
- 场景生效后的 Gamma 后处理。

```mermaid
flowchart TD
Start(["参数下发入口"]) --> Image["apply_image()"]
Start --> Exposure["apply_exposure()"]
Start --> Backlight["apply_backlight()"]
Start --> AWB["apply_awb()"]
Start --> NR["apply_nr()"]
Start --> Mirror["apply_mirror()"]
Image --> Control["CIspControl::set_imageParam_attr()"]
Exposure --> Control
Backlight --> Control
AWB --> Control
NR --> Control
Mirror --> Control
Control --> End(["MPP 参数生效"])
```

**图表来源**
- [Hi3516 ISP 参数适配端口实现:14-54](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/platform/isp_parameter_applier_hi3516.cpp#L14-L54)

**章节来源**
- [Hi3516 ISP 参数适配端口声明:18-81](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/platform/isp_parameter_applier_hi3516.h#L18-L81)
- [Hi3516 ISP 参数适配端口实现:14-54](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/platform/isp_parameter_applier_hi3516.cpp#L14-L54)

### ISP 参数控制门面：CIspControl
`CIspControl` 是网页参数到 MPP 参数的统一入口。它提供：
- 图像基础参数读写。
- 曝光、白平衡、降噪、背光、镜像参数读写。
- 日夜参数注入与灵敏度设置。
- 机型调参画像注入。
- 明确运行场景上下文设置。
- Gamma 后处理应用。

```mermaid
classDiagram
class CIspControl {
-int m_viPipe
-std : : atomic<bool> m_isInitialized
-const Hi3516TuningProfile_S* m_pTuningProfile
-std : : atomic<IspTuningScene_E> m_enTuningScene
+init() int
+deinit() int
+get_imageParam_attr(out) int
+set_imageParam_attr(in) int
+get_exposure_attr(out) int
+set_exposure_attr(in) int
+get_awb_attr(out) int
+set_awb_attr(in) int
+get_nr_attr(out) int
+set_nr_attr(in) int
+get_backLight_attr(out) int
+set_backLight_attr(in) int
+get_videoMirror_attr(out) int
+set_videoMirror_attr(in) int
+get_dayNight_attr(out) int
+set_dayNight_attr(in) int
+set_tuning_profile(profile) int
+set_runtime_scene_context(scene) int
+apply_gamma_attr() int
}
```

**图表来源**
- [ISP 参数控制模块接口:17-250](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h#L17-L250)

**章节来源**
- [ISP 参数控制模块接口:17-250](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h#L17-L250)

### 场景参数与动态效果：scene_setparam_inner.c
该文件负责根据 ISO、WDR 比例、时间滤波等条件动态计算 DRC、NR、Gamma、CA 等参数，常用于场景切换与画质优化。

```mermaid
flowchart TD
A["输入 ISO 与 WDR 比例"] --> B["查找 ISO 等级与比率阈值"]
B --> C{"是否处于边界等级?"}
C --> |是| D["直接使用对应等级的静态参数"]
C --> |否| E["线性插值计算中间参数"]
D --> F["设置 DRC/NR/Gamma/CA 等属性"]
E --> F
F --> G["输出 ot_isp_drc_attr / ot_isp_nr_attr"]
```

**图表来源**
- [场景参数内部设置实现:471-683](file://Hi3516/hi_pipeline/mpp/common/scene_setparam_inner.c#L471-L683)

**章节来源**
- [场景参数内部设置实现:471-683](file://Hi3516/hi_pipeline/mpp/common/scene_setparam_inner.c#L471-L683)

### 传感器初始化与 3A 库注册：sample_comm_isp.c
该文件展示了传感器回调、3A 库注册、ISP 运行线程等底层示例逻辑。关键点包括：
- 根据传感器类型选择公共属性。
- 注册 AE、AWB、Thermo 等 3A 算法库。
- 绑定传感器总线信息。
- 启动 ISP 运行线程。

```mermaid
sequenceDiagram
participant SNS as "传感器对象"
participant Comm as "sample_comm_isp.c"
participant AE as "ss_mpi_ae"
participant AWB as "ss_mpi_awb"
participant ISP as "ss_mpi_isp"
Comm->>SNS : get_sns_obj(sns_type)
Comm->>AE : register(ae_lib)
Comm->>AWB : register(awb_lib)
Comm->>Comm : set_bus_info()
Comm->>ISP : run(isp_dev)
```

**图表来源**
- [MPP 示例 ISP 公共实现:365-401](file://Hi3516/hi_pipeline/mpp/common/sample_comm_isp.c#L365-L401)
- [MPP 示例 ISP 公共实现:501-567](file://Hi3516/hi_pipeline/mpp/common/sample_comm_isp.c#L501-L567)
- [MPP 示例 ISP 公共实现:595-642](file://Hi3516/hi_pipeline/mpp/common/sample_comm_isp.c#L595-L642)

**章节来源**
- [MPP 示例 ISP 公共实现:365-401](file://Hi3516/hi_pipeline/mpp/common/sample_comm_isp.c#L365-L401)
- [MPP 示例 ISP 公共实现:501-567](file://Hi3516/hi_pipeline/mpp/common/sample_comm_isp.c#L501-L567)
- [MPP 示例 ISP 公共实现:595-642](file://Hi3516/hi_pipeline/mpp/common/sample_comm_isp.c#L595-L642)

## 依赖关系分析
Hi3516 ISP 子系统的依赖关系可概括为：
- 启动器依赖能力构建器、配置加载器、平台适配器、共享业务服务。
- 参数适配器依赖 `CIspControl`。
- `CIspControl` 依赖 MPP 公共接口与场景参数系统。
- 场景参数系统依赖 ISO、WDR 比例、时间滤波等动态条件。

```mermaid
graph LR
Bootstrap["CHi3516IspRuntimeBootstrap"] --> Adapter["CIspParameterApplierHi3516"]
Adapter --> Control["CIspControl"]
Control --> MPP["ot_common_isp.h / sample_comm_isp.c"]
Bootstrap --> Scene["scene_setparam_inner.c"]
Bootstrap --> Config["isp_profile_config_loader.cpp"]
```

**图表来源**
- [Hi3516 ISP 运行时启动器实现:46-167](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/bootstrap/isp_runtime_bootstrap.cpp#L46-L167)
- [Hi3516 ISP 参数适配端口实现:14-54](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/platform/isp_parameter_applier_hi3516.cpp#L14-L54)
- [Hi3516 ISP 参数映射与运行策略配置加载实现:1-22](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/config/isp_profile_config_loader.cpp#L1-L22)

**章节来源**
- [Hi3516 平台 ISP README:47-69](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/README.md#L47-L69)

## 性能与功耗优化
结合代码结构与 MPP 接口，可从以下方面进行性能与功耗优化：

- 处理延迟优化
  - 合理设置 AE/AWB 运行间隔，避免频繁触发导致帧率抖动。
  - 使用场景参数中的时间滤波函数平滑 DRC/NR 参数变化，减少跳变。
  - 在 WDR/Fusion 模式下，注意短长帧合并与运动补偿的参数范围，避免过度计算。

- 功耗控制
  - 关闭不必要的模块 bypass 位，例如禁用未使用的 CA、CLUT、LDI 等模块。
  - 降低统计采样频率，如 AE/MG/AF 统计间隔。
  - 在低光照场景下谨慎提升 ISO 与降噪强度，避免长时间高增益带来的热功耗。

- 内存使用优化
  - 控制 BE 缓冲数量，避免过多离线 BE 配置占用内存。
  - 合理使用 LUT 大小，例如 Gamma、CA、CLUT、DRC 曲线长度。
  - 避免重复分配传感器寄存器表与缺陷像素表。

- 场景与 3A 调优
  - 根据 ISO 等级与 WDR 比例动态调整 NR 强度，避免全量开启。
  - 使用场景插值与时间滤波平滑参数过渡，减少瞬时峰值负载。
  - 在室内、室外、低光照等场景中，分别配置 AE 目标亮度、AWB 区域权重、NR 强度与 DRC 曲线。

[本节为通用指导，不直接分析具体文件]

## 调试与问题排查
针对常见图像处理问题，可参考以下调试路径：

- 噪点抑制
  - 检查 NR 参数是否随 ISO 正确插值。
  - 查看 `scene_set_nr_attr_para()` 与 `scene_set_wdr_ratio_para()` 的逻辑分支。
  - 确认 WDR 模式下 SNR SFM0 融合强度与帧间强度是否合理。

- 去雾与 HDR
  - 检查 DRC 曲线类型与强度限制，确保自动/手动模式切换正常。
  - 观察 `scene_blend_tone_mapping()` 与 `scene_set_tone_mapping_value()` 的混合系数与时间滤波。
  - 验证 WDR 合并模式与 Fusion 模式的阈值设置。

- 白平衡与色彩校正
  - 检查 AWB 区域行/列/二值化参数与区域权重。
  - 确认 AWB 算法类型与运行间隔。
  - 查看 CSC 矩阵与色域设置是否正确。

- 传感器初始化失败
  - 检查 `sample_comm_isp_sensor_regiter_callback()` 返回值。
  - 确认 AE/AWB/Thermo 库名称与 ID 设置。
  - 校验传感器总线信息与 I2C/SSP 设备号。

```mermaid
flowchart TD
A["问题定位"] --> B["检查 NR/DRC/WDR 参数"]
B --> C{"参数是否合理?"}
C --> |否| D["调整 ISO/WDR 比例映射"]
C --> |是| E["检查 AWB/CSC 配置"]
E --> F{"色彩是否正常?"}
F --> |否| G["修正 AWB 区域权重与 CSC 矩阵"]
F --> |是| H["检查传感器初始化与 3A 库注册"]
H --> I{"初始化成功?"}
I --> |否| J["核对 sensor 回调与总线信息"]
I --> |是| K["输出调试日志并复现"]
```

**图表来源**
- [场景参数内部设置实现:686-764](file://Hi3516/hi_pipeline/mpp/common/scene_setparam_inner.c#L686-L764)
- [Hi3516 MPP 公共 3A 头文件:352-396](file://Hi3516/hi_pipeline/mpp/cbb/isp/include/ot_common_3a.h#L352-L396)
- [MPP 示例 ISP 公共实现:365-401](file://Hi3516/hi_pipeline/mpp/common/sample_comm_isp.c#L365-L401)

**章节来源**
- [场景参数内部设置实现:686-764](file://Hi3516/hi_pipeline/mpp/common/scene_setparam_inner.c#L686-L764)
- [Hi3516 MPP 公共 3A 头文件:352-396](file://Hi3516/hi_pipeline/mpp/cbb/isp/include/ot_common_3a.h#L352-L396)
- [MPP 示例 ISP 公共实现:365-401](file://Hi3516/hi_pipeline/mpp/common/sample_comm_isp.c#L365-L401)

## 结论
Hi3516 平台的 ISP 子系统通过共享业务服务与平台适配器解耦了通用算法与底层 MPP 实现。启动器负责生命周期管理，参数适配器负责参数映射，`CIspControl` 提供统一控制面，场景参数系统负责动态画质优化。在实际工程中，应优先通过 INI 配置与调参画像管理参数，避免在平台宏中硬编码场景差异；同时结合 AE/AWB/NR/DRC/WDR 的动态调节机制，在不同环境下取得稳定、低功耗且高质量的图像输出。

[本节为总结性内容，不直接分析具体文件]