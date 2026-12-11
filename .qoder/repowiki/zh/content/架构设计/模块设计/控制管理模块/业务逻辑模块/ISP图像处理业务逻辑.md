# ISP图像处理业务逻辑

<cite>
**本文引用的文件**   
- [isp_control.h](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h)
- [isp_control.cpp](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp)
- [isp_business_service.h](file://Hi3516/share/ipc_share/control/business/isp/orchestration/isp_business_service.h)
- [isp_param_orchestrator.h](file://Hi3516/share/ipc_share/control/business/isp/orchestration\param\isp_param_orchestrator.h)
- [isp_scene_orchestrator.h](file://Hi3516/share/ipc_share/control/business/isp/orchestration\scene\isp_scene_orchestrator.h)
- [isp_runtime_arbiter.h](file://Hi3516/share/ipc_share/control/business/isp\runtime\isp_runtime_arbiter.h)
- [README.md](file://Hi3516/share/ipc_share/control/business/isp/README.md)
</cite>

## 目录
1. [引言](#引言)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与优化策略](#性能与优化策略)
8. [效果评估与质量监控](#效果评估与质量监控)
9. [故障排查指南](#故障排查指南)
10. [结论](#结论)
11. [附录：场景配置示例与建议](#附录场景配置示例与建议)

## 引言
本文件面向ISP图像处理业务逻辑模块，聚焦图像信号处理的业务规则与实现方式，覆盖曝光控制、白平衡调节、降噪、宽动态、强光抑制、伽马曲线、镜像翻转等参数管理；解释ISP配置的动态调整、场景自适应与性能优化策略；阐述效果评估与质量监控思路；给出业务接口定义、参数校验与效果预览建议，并提供不同场景下的配置示例和优化建议。

## 项目结构
ISP业务由“共享业务编排层”和“平台设备控制层”组成：
- 共享业务编排层负责配置事务、优先级选择、场景计划、日夜模式、灯光时序与硬件执行调度，不直接调用芯片SDK。
- 平台设备控制层负责将网页/持久化参数映射到具体MPP/OT底层属性，并处理传感器类型、Gamma、IR-CUT等硬件相关细节。

```mermaid
graph TB
subgraph "共享业务编排层"
Biz["CIspBusinessService<br/>业务服务"]
Repo["CIspConfigRepository<br/>配置仓储"]
Param["CIspParamOrchestrator<br/>参数应用服务"]
Scene["CIspSceneOrchestrator<br/>场景资源管理器"]
Arbiter["CIspRuntimeArbiter<br/>优先级选择器"]
Reconciler["CIspRuntimeReconciler<br/>单线程硬件执行器"]
Scheduler["CIspSceneScheduler<br/>场景计划调度器"]
DayNight["CIspDayNightModeController<br/>日夜模式控制器"]
end
subgraph "平台设备控制层"
Control["CIspControl<br/>设备参数控制门面"]
MPP["MPP/OT 底层接口"]
end
Biz --> Repo
Biz --> Param
Biz --> Scene
Biz --> Arbiter
Biz --> Reconciler
Biz --> Scheduler
Biz --> DayNight
Param --> Control
Scene --> Control
Reconciler --> Control
Control --> MPP
```

**图表来源**
- [isp_business_service.h:27-49](file://Hi3516/share/ipc_share/control/business/isp/orchestration/isp_business_service.h#L27-L49)
- [isp_param_orchestrator.h:16-45](file://Hi3516/share/ipc_share/control/business/isp/orchestration\param\isp_param_orchestrator.h#L16-L45)
- [isp_scene_orchestrator.h:14-44](file://Hi3516/share/ipc_share/control/business/isp/orchestration\scene\isp_scene_orchestrator.h#L14-L44)
- [isp_runtime_arbiter.h:18-104](file://Hi3516/share/ipc_share/control/business/isp\runtime\isp_runtime_arbiter.h#L18-L104)
- [isp_control.h:17-153](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h#L17-L153)

**章节来源**
- [README.md:1-50](file://Hi3516/share/ipc_share/control/business/isp/README.md#L1-L50)

## 核心组件
- CIspBusinessService：创建并连接优先级选择、硬件执行、场景计划和日夜控制等组件，是共享ISP业务服务的入口。
- CIspParamOrchestrator：从配置仓储读取参数，按固定顺序再次应用到平台适配端口。
- CIspSceneOrchestrator：管理平台场景资源的初始化与释放。
- CIspRuntimeArbiter：按优先级合并用户场景、计划场景、日夜模式、补光总控与临时灯光抢占，输出最终待应用设置。
- CIspRuntimeReconciler：单线程串行执行硬件更新，避免并发冲突。
- CIspSceneScheduler：每秒检查本地时间，计算命中的配置场景并提交请求。
- CIspDayNightModeController：处理DAY/NIGHT/TIME/AUTO模式切换。
- CIspControl：设备侧参数控制门面，负责将网页值映射为MPP/OT属性，并下发至底层。

**章节来源**
- [isp_business_service.h:27-49](file://Hi3516/share/ipc_share/control/business/isp/orchestration/isp_business_service.h#L27-L49)
- [isp_param_orchestrator.h:16-45](file://Hi3516/share/ipc_share/control/business/isp/orchestration\param\isp_param_orchestrator.h#L16-L45)
- [isp_scene_orchestrator.h:14-44](file://Hi3516/share/ipc_share/control/business/isp/orchestration\scene\isp_scene_orchestrator.h#L14-L44)
- [isp_runtime_arbiter.h:18-104](file://Hi3516/share/ipc_share/control/business/isp\runtime\isp_runtime_arbiter.h#L18-L104)
- [isp_control.h:17-153](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h#L17-L153)

## 架构总览
ISP业务采用“编排+执行”的解耦架构：
- 编排层（orchestration）负责策略、优先级、时序与生命周期管理。
- 执行层（runtime/reconciler）保证硬件操作串行化与幂等性。
- 设备控制层（device）负责参数映射与底层API调用。

```mermaid
sequenceDiagram
participant Web as "上层业务/网页"
participant Biz as "CIspBusinessService"
participant Arbiter as "CIspRuntimeArbiter"
participant Reconciler as "CIspRuntimeReconciler"
participant Param as "CIspParamOrchestrator"
participant Scene as "CIspSceneOrchestrator"
participant Control as "CIspControl"
participant MPP as "MPP/OT 底层"
Web->>Biz : apply_scene(用户场景)
Biz->>Arbiter : update_user_scene(场景)
Biz->>Scene : init/deinit(场景资源)
Biz->>Reconciler : submit_to_reconciler()
Reconciler->>Param : replay_web_params(场景, 运行场景)
Param->>Control : set_*_attr(...)
Control->>MPP : ss_mpi_isp_set_* / ot_mpi_isp_set_*
MPP-->>Control : 返回结果
Control-->>Param : OK/错误码
Param-->>Reconciler : 执行结果
Reconciler-->>Biz : transition_progress
```

**图表来源**
- [isp_business_service.h:80-119](file://Hi3516/share/ipc_share/control/business/isp/orchestration/isp_business_service.h#L80-L119)
- [isp_param_orchestrator.h:31-45](file://Hi3516/share/ipc_share/control/business/isp/orchestration\param\isp_param_orchestrator.h#L31-L45)
- [isp_control.h:47-153](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h#L47-L153)

## 详细组件分析

### 设备参数控制门面 CIspControl
CIspControl是设备侧的参数控制门面，提供基础图像参数与高级功能控制接口，包括亮度、对比度、饱和度、锐度、曝光、白平衡、降噪、背光/WDR/HLS、视频镜像、日夜检测灵敏度、Gamma等。它通过调参画像（Tuning Profile）将网页百分比值映射到MPP/OT系统值，并在不同运行场景下选择不同的映射表与工作模式。

关键职责：
- 初始化/去初始化ISP链路，确保VI pipe与传感器型号一致。
- 注入机型调参画像，作为所有参数映射的来源。
- 设置运行场景上下文，决定当前使用的调参场景索引。
- 对每个参数进行“读取完整属性→修改目标字段→写回”的原子式更新，避免覆盖其他模块已下发的配置。
- 将网页值映射到系统值时，使用统一的偏移与缩放规则，保证边界安全与可逆映射。

```mermaid
classDiagram
class CIspControl {
+init() int
+deinit() int
+set_tuning_profile(profile) int
+set_runtime_scene_context(scene) int
+apply_gamma_attr() int
+get/set_imageParam_attr(...)
+get/set_exposure_attr(...)
+get/set_awb_attr(...)
+get/set_nr_attr(...)
+get/set_backLight_attr(...)
+get/set_videoMirror_attr(...)
+get/set_dayNight_attr(...)
-set_brightness(n) int
-get_brightness(out) int
-set_saturation(n) int
-get_saturation(out) int
-set_contrast(n) int
-get_contrast(out) int
-set_sharpness(n) int
-get_sharpness(out) int
-set_wdr_attr(attr) int
-get_wdr_attr(out) int
-set_hls_attr(attr) int
-get_hls_attr(out) int
-get_tuning_scene() IspTuningScene_E
-m_viPipe : int
-m_isInitialized : atomic<bool>
-m_pTuningProfile : Hi3516TuningProfile_S*
-m_enTuningScene : atomic<IspTuningScene_E>
}
```

**图表来源**
- [isp_control.h:17-251](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h#L17-L251)

#### 曝光控制与防横纹
- 支持自动/手动曝光模式，并根据是否启用抗闪烁（防横纹）设置antiflicker频率与模式。
- 曝光补偿根据白天/夜晚白光/夜晚红外场景从调参画像中选择对应等级。
- HLS（强光抑制）通过曝光tolerance表达，关闭值可能与有效等级重合，因此开关状态以持久化配置为准。

```mermaid
flowchart TD
Start(["进入 set_exposure_attr"]) --> CheckAntiBanding{"是否启用抗闪烁?"}
CheckAntiBanding --> |是| SetAF["设置自动模式与antiflicker使能/频率/模式"]
CheckAntiBanding --> |否| ReadComp["读取调参画像中当前场景的曝光补偿等级"]
SetAF --> ApplyExp["写入ot_isp_exposure_attr"]
ReadComp --> ApplyExp
ApplyExp --> RetOK{"底层返回OK?"}
RetOK --> |是| EndOK["返回成功"]
RetOK --> |否| Err["记录错误并返回失败"]
```

**图表来源**
- [isp_control.cpp:841-874](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L841-L874)

**章节来源**
- [isp_control.cpp:841-874](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L841-L874)
- [isp_control.cpp:657-715](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L657-L715)

#### 白平衡调节
- 支持自动白平衡与手动白平衡模式。
- 手动模式下通过R/GR/GB/B四通道增益设置AWB预设。
- 读取当前AWB属性后仅更新控制方式与相关增益，避免覆盖其他模块配置。

```mermaid
flowchart TD
Start(["进入 set_awb_attr"]) --> GetAttr["读取当前wb_attr"]
GetAttr --> ModeCheck{"op_type=自动/手动?"}
ModeCheck --> |自动| SetAuto["设置自动模式"]
ModeCheck --> |手动| SetManual["设置R/GR/GB/B增益"]
SetAuto --> ApplyWB["写入ss_mpi_isp_set_wb_attr"]
SetManual --> ApplyWB
ApplyWB --> RetOK{"底层返回OK?"}
RetOK --> |是| EndOK["返回成功"]
RetOK --> |否| Err["记录错误并返回失败"]
```

**图表来源**
- [isp_control.cpp:947-964](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L947-L964)

**章节来源**
- [isp_control.cpp:915-964](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L915-L964)

#### 降噪参数映射
- 普通与高级模式共用SNR/TNR公式，DNR直写MPP字段fine_g1。
- 网页降噪等级通过map_user_to_scaled_system映射到MPP 3DNR参数。

```mermaid
flowchart TD
Start(["进入 apply_nr_levels"]) --> MapTNR["映射TNR等级"]
MapTNR --> MapSNR["映射SNR等级"]
MapSNR --> SetFields["设置nr_norm_param_v2各字段"]
SetFields --> Done["完成"]
```

**图表来源**
- [isp_control.cpp:77-97](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L77-L97)

**章节来源**
- [isp_control.cpp:77-97](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L77-L97)

#### Gamma曲线应用
- Gamma当前不暴露网页配置，仅在日夜场景切换链路内部应用。
- 若未启用CMOS Gamma或画像未注入，则跳过Gamma应用。

**章节来源**
- [isp_control.h:147-153](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h#L147-L153)
- [isp_control.cpp:877-912](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L877-L912)

#### 基础图像参数（亮度/对比度/饱和度/锐度）
- 所有基础参数均通过CSC或Sharpen属性读写，先读完整属性再修改目标字段。
- 锐度在夜间红外场景沿用自动策略，限制自动锐度上限；白天与夜晚白光使用手动锐度。

**章节来源**
- [isp_control.cpp:256-513](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L256-L513)
- [isp_control.cpp:379-456](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L379-L456)

#### 宽动态与强光抑制
- WDR通过DRC属性启用与强度设置，强度按场景映射。
- HLS通过曝光tolerance表达，关闭值可能与有效等级重合，开关状态以持久化配置为准。

**章节来源**
- [isp_control.cpp:584-655](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L584-L655)
- [isp_control.cpp:657-715](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L657-L715)

### 共享业务服务 CIspBusinessService
CIspBusinessService是共享ISP业务服务，负责创建并连接以下子组件：
- 配置仓储（CIspConfigRepository）
- 参数应用服务（CIspParamOrchestrator）
- 场景资源管理器（CIspSceneOrchestrator）
- 优先级选择器（CIspRuntimeArbiter）
- 单线程硬件执行器（CIspRuntimeReconciler）
- 日夜模式控制器（CIspDayNightModeController）
- 场景计划调度器（CIspSceneScheduler）

对外提供能力查询、配置校验、场景应用、计划变更、临时灯光抢占与恢复默认配置等接口。

```mermaid
classDiagram
class CIspBusinessService {
+init() int
+deinit() int
+update_param(type) int
+update_daynight(old,new) int
+apply_scene(scene) int
+on_schedule_changed() int
+validate_image_param(config) int
+validate_daynight(config) int
+get_capability_profile(out) int
+apply_config(value) int
+reconcile_all() int
+begin_light_override(override,outToken) int
+end_light_override(token) int
+update_fill_light_gate(gate) int
-apply_user_config_scene(scene) int
-apply_schedule_config_scene(scene,active) int
-apply_config_scene_transition(oldTarget,rollback) int
-rollback_init() void
-submit_to_reconciler() void
-m_stProfile : IspCapabilityProfile_S
-m_stTiming : IspTransitionTiming_S
-m_stIspRepository : CIspConfigRepository
-m_stParamOrchestrator : CIspParamOrchestrator
-m_stSceneOrchestrator : CIspSceneOrchestrator
-m_stArbiter : CIspRuntimeArbiter
-m_stReconciler : CIspRuntimeReconciler
-m_stModeController : CIspDayNightModeController
-m_stScheduler : CIspSceneScheduler
-m_bInitialized : bool
-m_bGateSinkRegistered : bool
-m_bReconcilerStarted : atomic<bool>
}
```

**图表来源**
- [isp_business_service.h:27-204](file://Hi3516/share/ipc_share/control/business/isp/orchestration/isp_business_service.h#L27-L204)

**章节来源**
- [isp_business_service.h:27-204](file://Hi3516/share/ipc_share/control/business/isp/orchestration/isp_business_service.h#L27-L204)

### 参数应用服务 CIspParamOrchestrator
CIspParamOrchestrator负责：
- 按配置类型从仓储读取持久化参数并下发到平台适配端口。
- 按固定顺序重放网页参数：image→exposure→backlight→AWB→NR→mirror→on_scene_applied。

```mermaid
flowchart TD
Start(["replay_web_params"]) --> Order["按固定顺序逐项应用"]
Order --> Image["image参数"]
Image --> Exposure["exposure参数"]
Exposure --> Backlight["backlight参数"]
Backlight --> AWB["AWB参数"]
AWB --> NR["NR参数"]
NR --> Mirror["videoMirror参数"]
Mirror --> OnScene["on_scene_applied回调"]
OnScene --> End["完成"]
```

**图表来源**
- [isp_param_orchestrator.h:31-45](file://Hi3516/share/ipc_share/control/business/isp/orchestration\param\isp_param_orchestrator.h#L31-L45)

**章节来源**
- [isp_param_orchestrator.h:16-61](file://Hi3516/share/ipc_share/control/business/isp/orchestration\param\isp_param_orchestrator.h#L16-L61)

### 场景资源管理器 CIspSceneOrchestrator
CIspSceneOrchestrator负责平台场景资源的初始化与释放，确保运行场景切换与网页参数重放统一由reconciler串行执行。

**章节来源**
- [isp_scene_orchestrator.h:14-44](file://Hi3516/share/ipc_share/control/business/isp/orchestration\scene\isp_scene_orchestrator.h#L14-L44)

### 优先级选择器 CIspRuntimeArbiter
CIspRuntimeArbiter负责合并多源设置请求，并按优先级计算最终待应用设置：
- 计划场景优先于用户场景。
- 日夜模式与补光总控影响最终目标。
- 临时灯光抢占需受外设总控限制，且具备token机制与过期清理。

```mermaid
flowchart TD
Inputs["用户场景/计划场景/日夜/补光总控/临时灯光"] --> Merge["合并与优先级排序"]
Merge --> Resolve["resolve_target_locked()"]
Resolve --> Target["输出IspRuntimeTarget_S"]
```

**图表来源**
- [isp_runtime_arbiter.h:18-129](file://Hi3516/share/ipc_share/control/business/isp\runtime\isp_runtime_arbiter.h#L18-L129)

**章节来源**
- [isp_runtime_arbiter.h:18-129](file://Hi3516/share/ipc_share/control/business/isp\runtime\isp_runtime_arbiter.h#L18-L129)

## 依赖关系分析
- 共享业务服务依赖四个平台适配器：参数应用、场景提供、日夜检测、外设控制。
- 设备控制层依赖MPP/OT底层接口，并通过调参画像进行参数映射。
- 两类场景分离：网页配置场景（SceneType_E）与内部日夜场景（IspRuntimeScene_E），互不覆盖。

```mermaid
graph LR
Biz["CIspBusinessService"] --> Adapters["IIspParameterApplier/IIspSceneProvider/IIspDayNightDetector/IIspPeripheralController"]
Biz --> Repo["CIspConfigRepository"]
Biz --> Arbiter["CIspRuntimeArbiter"]
Biz --> Reconciler["CIspRuntimeReconciler"]
Biz --> Scheduler["CIspSceneScheduler"]
Biz --> DayNight["CIspDayNightModeController"]
Param["CIspParamOrchestrator"] --> Control["CIspControl"]
Scene["CIspSceneOrchestrator"] --> Control
Control --> MPP["MPP/OT 底层"]
```

**图表来源**
- [README.md:87-94](file://Hi3516/share/ipc_share/control/business/isp/README.md#L87-L94)
- [isp_business_service.h:180-204](file://Hi3516/share/ipc_share/control/business/isp/orchestration/isp_business_service.h#L180-L204)
- [isp_control.h:241-251](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.h#L241-L251)

**章节来源**
- [README.md:52-78](file://Hi3516/share/ipc_share/control/business/isp/README.md#L52-L78)
- [isp_business_service.h:180-204](file://Hi3516/share/ipc_share/control/business/isp/orchestration/isp_business_service.h#L180-L204)

## 性能与优化策略
- 串行执行：硬件更新由CIspRuntimeReconciler单线程串行执行，避免并发冲突与状态不一致。
- 最小化更新：短时间内多次更新只处理最后一次，减少底层调用次数。
- 参数映射优化：使用统一的偏移与缩放映射函数，避免重复计算与越界风险。
- 场景计划节流：计划调度器每秒检查一次本地时间副本，命中状态无变化不提交新请求。
- 外设补光重试：外设失败按平台提供的时间间隔有限重试，等待期间可被新更新中断。

**章节来源**
- [README.md:65-78](file://Hi3516/share/ipc_share/control/business/isp/README.md#L65-L78)
- [README.md:80-86](file://Hi3516/share/ipc_share/control/business/isp/README.md#L80-L86)

## 效果评估与质量监控
- 过渡结果监控：transition progress中的错误码表示本次执行结果；last completed generation仅表示该次已处理结束，不代表成功。
- 日志诊断：CIspControl在各参数设置路径记录错误码与关键中间值，便于定位失败点。
- 持久化一致性：HLS开关状态以持久化配置为准，避免从底层属性反推导致误判。
- 场景计划审计：计划调度器不启动/停止自动日夜检测，但会记录命中状态变化，便于上层统计。

**章节来源**
- [README.md:65-78](file://Hi3516/share/ipc_share/control/business/isp/README.md#L65-L78)
- [isp_control.cpp:657-715](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L657-L715)

## 故障排查指南
- 初始化失败：检查CIspControl::init中VI pipe与传感器型号是否一致，确认调参画像已注入。
- 参数设置失败：查看对应set_*_attr的错误日志，确认映射表与场景上下文是否正确。
- 白平衡异常：确认awb op_type与增益字段是否按预期写入，避免与其他模块覆盖。
- 曝光补偿异常：检查抗闪烁开关与曝光补偿等级是否与当前场景匹配。
- 计划场景不生效：确认计划调度器是否运行，计划是否禁用或未命中。

**章节来源**
- [isp_control.cpp:174-214](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L174-L214)
- [isp_control.cpp:841-874](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L841-L874)
- [README.md:80-86](file://Hi3516/share/ipc_share/control/business/isp/README.md#L80-L86)

## 结论
本ISP业务模块通过共享编排层与设备控制层的解耦设计，实现了参数映射、场景自适应、日夜模式与灯光时序的统一管理。CIspControl负责底层参数映射与硬件调用，CIspBusinessService负责策略与生命周期管理，CIspRuntimeArbiter与CIspRuntimeReconciler保证设置优先级与串行执行。整体架构具备良好的可扩展性与可维护性，适用于多平台复用与场景定制。

## 附录：场景配置示例与建议
以下为不同场景下的ISP配置建议与优化要点（基于代码行为与README说明）：

- 普通场景
  - 推荐开启WDR中等强度，适度提升对比度与饱和度。
  - 白平衡设为自动，锐度手动中等。
  - 曝光补偿按白天场景等级设置。

- 顺光场景
  - 降低WDR强度，避免过曝。
  - 适当提高饱和度与锐度，增强细节。
  - 曝光补偿保持中性或略降。

- 背光场景
  - 开启WDR高亮区域抑制，结合HLS阈值调整。
  - 背光区域权重提高中心或上/下区域。
  - 曝光补偿根据背光方向微调。

- 低光照场景
  - 提高NR的SNR/TNR等级，注意噪点与清晰度平衡。
  - 锐度自动模式限制上限，避免噪声放大。
  - 白平衡手动增益微调色偏。

- 自定义1/自定义2
  - 根据实际部署环境保存参数槽位，定期回放验证。
  - 结合场景计划定时切换，避免频繁硬件切换。

- 夜间白光/夜间红外/夜间关灯/夜间智能补光
  - 内部日夜场景切换时，先切换平台场景资源，再重放网页参数。
  - Gamma曲线在日夜链路内部应用，不暴露网页配置。
  - IR-CUT与补光联动由外设总控限制最大功率，禁止绕过总控。

**章节来源**
- [README.md:58-63](file://Hi3516/share/ipc_share/control/business/isp/README.md#L58-L63)
- [isp_control.cpp:379-456](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L379-L456)
- [isp_control.cpp:841-874](file://Hi3516/hi3516_ipc/main_app/stream_media/video/isp/device/isp_control.cpp#L841-L874)