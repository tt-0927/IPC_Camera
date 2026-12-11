# AI模型管理

<cite>
**本文引用的文件**   
- [AiManage.hpp](file://Hi3516/share/ai_share/AiApplyModule/AiManage.hpp)
- [model_pool.h](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h)
- [model_pool.cpp](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp)
- [deepsort_feature.cpp](file://Hi3516/share/ai_share/AiAlgorithm/AIApply/RK_CameraTrack/feature/src/deepsort_feature.cpp)
- [main.cpp（AI应用入口）](file://rv1126/share/ai_share/AiApplyModule/Demo/main.cpp)
- [manifest_manage.cpp](file://Hi3516/hi3516_ipc/upgrade/manage/manifest_manage.cpp)
- [upgrade_logic.cpp](file://Hi3516/hi3516_ipc/upgrade/manage/upgrade_logic.cpp)
</cite>

## 目录
1. [引言](#引言)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与资源特性](#性能与资源特性)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：模型格式、转换与部署流水线](#附录模型格式转换与部署流水线)

## 引言
本技术文档围绕“AI模型管理”展开，聚焦于端侧IPC相机系统中的模型加载、运行、版本管理与配置切换。代码库中已实现：
- 面向RKNN的模型加载与推理接口；
- 基于模型池的驻留控制、内存预算、时间片轮转与空闲卸载；
- 通过升级子系统进行包级版本管理与回滚；
- 以统一AI管理模块对外暴露参数设置、场景切换与结果处理等能力。

本文从系统架构、关键数据结构、数据流、错误处理与性能特征入手，给出可操作的部署与排障建议，并补充模型格式规范与工具链说明。

## 项目结构
仓库中与AI模型管理直接相关的代码主要分布在以下位置：
- Hi3516平台：AI算法与RKNN推理示例、AI管理模块头文件、升级子系统；
- rv1126平台：课堂检测场景下的模型池实现、AI应用入口；
- 共享层：AI算法模块中的RKNN初始化与输入输出属性查询。

```mermaid
graph TB
subgraph "应用层"
A["AI管理模块<br/>CAiManage"]
B["AI应用入口<br/>main.cpp"]
end
subgraph "推理与模型管理"
C["模型池<br/>CModelPool / IModelHandle"]
D["RKNN推理示例<br/>deepsort_feature.cpp"]
end
subgraph "系统与升级"
E["升级清单与逻辑<br/>manifest_manage.cpp / upgrade_logic.cpp"]
end
B --> A
A --> C
C --> D
A --> E
```

图表来源
- [AiManage.hpp:37-707](file://Hi3516/share/ai_share/AiApplyModule/AiManage.hpp#L37-L707)
- [model_pool.h:75-347](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h#L75-L347)
- [model_pool.cpp:115-418](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L115-L418)
- [deepsort_feature.cpp:100-197](file://Hi3516/share/ai_share/AiAlgorithm/AIApply/RK_CameraTrack/feature/src/deepsort_feature.cpp#L100-L197)
- [manifest_manage.cpp:174-224](file://Hi3516/hi3516_ipc/upgrade/manage/manifest_manage.cpp#L174-L224)
- [upgrade_logic.cpp:253-260](file://Hi3516/hi3516_ipc/upgrade/manage/upgrade_logic.cpp#L253-L260)

章节来源
- [AiManage.hpp:37-707](file://Hi3516/share/ai_share/AiApplyModule/AiManage.hpp#L37-L707)
- [model_pool.h:75-347](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h#L75-L347)
- [model_pool.cpp:115-418](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L115-L418)
- [deepsort_feature.cpp:100-197](file://Hi3516/share/ai_share/AiAlgorithm/AIApply/RK_CameraTrack/feature/src/deepsort_feature.cpp#L100-L197)
- [manifest_manage.cpp:174-224](file://Hi3516/hi3516_ipc/upgrade/manage/manifest_manage.cpp#L174-L224)
- [upgrade_logic.cpp:253-260](file://Hi3516/hi3516_ipc/upgrade/manage/upgrade_logic.cpp#L253-L260)

## 核心组件
- CAiManage：AI管理单例，负责参数设置、场景切换、通信与结果处理，是上层业务与底层AI能力的统一入口。
- CModelPool：模型池，负责模型注册、按需加载、内存预算、时间片轮转、空闲卸载与状态快照。
- IModelHandle：推理后端抽象，定义同步run与可选的两段式async接口，以及阈值下发与驻留大小上报。
- RKNN推理示例：展示rknn_init、rknn_query、rknn_inputs_set、rknn_outputs_release等标准流程。
- 升级子系统：提供版本解析与适用型号校验，支撑模型与固件的热更新与回滚。

章节来源
- [AiManage.hpp:37-707](file://Hi3516/share/ai_share/AiApplyModule/AiManage.hpp#L37-L707)
- [model_pool.h:75-347](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h#L75-L347)
- [model_pool.cpp:115-418](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L115-L418)
- [deepsort_feature.cpp:100-197](file://Hi3516/share/ai_share/AiAlgorithm/AIApply/RK_CameraTrack/feature/src/deepsort_feature.cpp#L100-L197)
- [manifest_manage.cpp:174-224](file://Hi3516/hi3516_ipc/upgrade/manage/manifest_manage.cpp#L174-L224)
- [upgrade_logic.cpp:253-260](file://Hi3516/hi3516_ipc/upgrade/manage/upgrade_logic.cpp#L253-L260)

## 架构总览
整体架构由“应用入口 → AI管理 → 模型池 → 推理后端（RKNN）→ 升级与配置”构成。AI管理模块对外暴露统一的参数与场景API；模型池在运行时按需加载RKNN模型，并进行内存与时间片管理；升级子系统保证模型与配置的版本一致性与回滚能力。

```mermaid
sequenceDiagram
participant App as "应用入口<br/>main.cpp"
participant AiM as "AI管理<br/>CAiManage"
participant Pool as "模型池<br/>CModelPool"
participant Loader as "加载器<br/>ModelLoaderFn"
participant RKNN as "RKNN后端<br/>deepsort_feature.cpp"
App->>AiM : 获取单例并初始化
AiM->>Pool : 注册模型描述
AiM->>Pool : acquire(key, deadline)
Pool->>Pool : 文件存在性检查/内存预算/时间片仲裁
Pool->>Loader : 调用注入的加载函数
Loader->>RKNN : rknn_init / query / set inputs
RKNN-->>Loader : 返回推理句柄
Loader-->>Pool : 返回IModelHandle
Pool-->>AiM : 返回租约CModelLease
AiM-->>App : 使用模型进行推理/结果处理
```

图表来源
- [main.cpp（AI应用入口）:13-16](file://rv1126/share/ai_share/AiApplyModule/Demo/main.cpp#L13-L16)
- [AiManage.hpp:37-707](file://Hi3516/share/ai_share/AiApplyModule/AiManage.hpp#L37-L707)
- [model_pool.cpp:232-418](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L232-L418)
- [deepsort_feature.cpp:100-197](file://Hi3516/share/ai_share/AiAlgorithm/AIApply/RK_CameraTrack/feature/src/deepsort_feature.cpp#L100-L197)

## 详细组件分析

### 模型文件格式规范与转换工具
- RKNN模型：
  - 典型路径与命名：如“./weights/HeadDetect.rknn”“Deepsort_facenet.rknn”。
  - 运行时通过rknn_init加载，并通过rknn_query获取SDK版本、输入输出数量与张量属性，再设置输入格式（如NCHW/NHWC、数据类型），最后执行推理并释放输出。
- ONNX模型：
  - 仓库未包含ONNX到RKNN的转换脚本或工具类；若需支持，建议在构建期使用Rockchip官方工具链完成ONNX→RKNN转换，并在模型描述中指定目标设备与精度。
- 自定义格式：
  - 模型池通过注入的ModelLoaderFn解耦具体加载实现，因此可在不改动池逻辑的前提下扩展新格式（例如封装ONNXRuntime或TFLite）。

章节来源
- [deepsort_feature.cpp:100-197](file://Hi3516/share/ai_share/AiAlgorithm/AIApply/RK_CameraTrack/feature/src/deepsort_feature.cpp#L100-L197)
- [model_pool.h:137-139](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h#L137-L139)

### 模型加载流程：文件校验、内存映射与初始化
- 文件校验：
  - 在acquire前对strModelPath执行access(F_OK)预检，缺失则标记MODEL_MISSING并拒绝加载。
- 内存预算与驻留控制：
  - 通过canAdmit结合当前可用内存与保留余量判断是否允许加载；
  - 重资源组（POSE/FACE）采用时间片轮转，必要时让出对侧组驻留；
  - 空闲超时后自动卸载，降低常驻内存。
- 初始化过程：
  - 加载器内部调用RKNN API完成模型加载、IO属性查询与输入准备；
  - 成功后将IModelHandle置入池并记账真实驻留KB。

```mermaid
flowchart TD
Start(["acquire(key)"]) --> CheckKey["键是否存在"]
CheckKey --> |否| Disabled["返回DISABLED"]
CheckKey --> |是| FileCheck["文件存在性检查"]
FileCheck --> |缺失| Missing["返回MODEL_MISSING"]
FileCheck --> |存在| Budget["内存预算判定"]
Budget --> |不足| MakeRoom["尝试时间片让路"]
MakeRoom --> |仍不足| OutOfBudget["返回OUT_OF_BUDGET"]
MakeRoom --> |足够| Load["串行化加载(loadViaLoader)"]
Load --> Init["RKNN初始化/IO属性查询"]
Init --> Success["注册句柄/记账驻留/READY"]
Init --> Fail["记录失败/冷却窗/LOAD_FAILED"]
```

图表来源
- [model_pool.cpp:232-418](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L232-L418)
- [model_pool.cpp:589-645](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L589-L645)
- [model_pool.cpp:647-670](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L647-L670)

章节来源
- [model_pool.cpp:232-418](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L232-L418)
- [model_pool.cpp:589-645](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L589-L645)
- [model_pool.cpp:647-670](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L647-L670)

### 模型版本管理：兼容性检查、热更新与回滚
- 版本元数据：
  - 升级清单解析version字段，用于标识模型/固件版本；
  - 升级逻辑中包含适用型号校验，确保包与设备匹配。
- 热更新机制：
  - 模型池支持描述热更：当描述变更时，正在加载的结果会被丢弃，下次acquire按新描述重新加载；
  - 通过unloadGroup/unloadKey主动卸载，配合start/stop控制卸载线程。
- 回滚策略：
  - 升级子系统在解析清单后进行版本与型号校验，失败则中止安装；
  - 结合备份目录（如model_bak）可实现回滚到上一版本。

```mermaid
sequenceDiagram
participant Upg as "升级逻辑<br/>upgrade_logic.cpp"
participant Man as "清单管理<br/>manifest_manage.cpp"
participant Pool as "模型池<br/>CModelPool"
Upg->>Man : 解析清单(version/适用型号)
Man-->>Upg : 返回版本信息与校验结果
Upg->>Upg : 校验失败则中止/回滚
Upg->>Pool : 触发描述热更/卸载旧模型
Pool-->>Upg : 返回卸载与状态
```

图表来源
- [manifest_manage.cpp:174-224](file://Hi3516/hi3516_ipc/upgrade/manage/manifest_manage.cpp#L174-L224)
- [upgrade_logic.cpp:253-260](file://Hi3516/hi3516_ipc/upgrade/manage/upgrade_logic.cpp#L253-L260)
- [model_pool.cpp:375-387](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L375-L387)

章节来源
- [manifest_manage.cpp:174-224](file://Hi3516/hi3516_ipc/upgrade/manage/manifest_manage.cpp#L174-L224)
- [upgrade_logic.cpp:253-260](file://Hi3516/hi3516_ipc/upgrade/manage/upgrade_logic.cpp#L253-L260)
- [model_pool.cpp:375-387](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L375-L387)

### 模型配置管理：参数调优、场景适配与动态切换
- 参数设置：
  - CAiManage提供set_params/update_params/get_params，以及针对各算法场景的参数设置接口（人数统计、行为识别、表情识别、人脸检测、轨迹检测、板书识别等）。
- 场景适配：
  - 通过switchTeacherScreen/switchStudentScreen/switchStudentCloseUp等方法切换画面与关注对象；
  - 通过startInteraction/startTour/startTaught等开启不同行为模式。
- 动态切换：
  - 模型池支持unloadGroup/unloadKey与evictIdle，便于在场景切换时快速回收资源；
  - 可通过peek在不增加引用计数的前提下探测已驻留模型的状态。

章节来源
- [AiManage.hpp:63-349](file://Hi3516/share/ai_share/AiApplyModule/AiManage.hpp#L63-L349)
- [model_pool.h:282-307](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h#L282-L307)
- [model_pool.cpp:477-560](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L477-L560)

### 模型部署工具链：编译、打包与分发
- 编译：
  - 各平台通过CMake与平台脚本组织构建；RKNN推理示例位于算法模块中，可直接集成至AI应用。
- 打包：
  - 升级子系统提供清单与版本信息，结合makepackage生成安装包；
  - 根文件系统镜像构建脚本用于将模型与配置写入目标设备。
- 分发：
  - 通过升级通道推送包，设备端解析清单并校验适用型号后安装；
  - 安装失败时保持原版本，避免变砖。

章节来源
- [manifest_manage.cpp:174-224](file://Hi3516/hi3516_ipc/upgrade/manage/manifest_manage.cpp#L174-L224)
- [upgrade_logic.cpp:253-260](file://Hi3516/hi3516_ipc/upgrade/manage/upgrade_logic.cpp#L253-L260)

### 端到端流水线：训练→部署→评估→基准测试
- 训练与导出：
  - 在PC端训练得到ONNX/TensorFlow/PyTorch模型，使用Rockchip工具链转换为RKNN；
  - 根据目标设备选择精度（INT8/FP16）与优化选项。
- 部署：
  - 将RKNN模型与JSON配置放入设备指定目录；
  - 启动AI应用，CAiManage初始化后由模型池按需加载。
- 质量评估与基准测试：
  - 通过snapshot/stat获取模型驻留、加载耗时与状态；
  - 结合业务指标（准确率、召回率、延迟）与系统指标（内存占用、CPU/NPU利用率）进行评估。

章节来源
- [model_pool.h:187-207](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h#L187-L207)
- [model_pool.cpp:562-587](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L562-L587)

## 依赖关系分析
- CAiManage依赖：
  - 通信模块（远程AI服务器/本地服务）、结果处理模块、解析模块、平台管理模块；
  - 定时器/计时器用于周期性任务（人脸识别、行为分析等）。
- CModelPool依赖：
  - 时钟与日志工具；
  - 内存查询与预算判定；
  - 注入的ModelLoaderFn（RKNN或其他后端）。
- RKNN推理示例依赖：
  - Rockchip NPU SDK（rknn_init/query/inputs_set/outputs_release）。

```mermaid
classDiagram
class CAiManage {
+get_instance()
+set_params()
+update_params()
+get_params()
+switchTeacherScreen()
+switchStudentScreen()
+startInteraction()
+end_aiAnalysis()
}
class CModelPool {
+registerModel()
+acquire()
+unloadGroup()
+unloadKey()
+evictIdle()
+snapshot()
+stat()
}
class IModelHandle {
<<interface>>
+run()
+asyncCapable()
+runStart()
+runWait()
+residentKb()
+setThresholds()
}
class DeepsortFeature {
+rknn_init()
+rknn_query()
+rknn_inputs_set()
+rknn_outputs_release()
}
CAiManage --> CModelPool : "注册/获取模型"
CModelPool --> IModelHandle : "持有句柄"
IModelHandle <|-- DeepsortFeature : "RKNN实现"
```

图表来源
- [AiManage.hpp:37-707](file://Hi3516/share/ai_share/AiApplyModule/AiManage.hpp#L37-L707)
- [model_pool.h:75-347](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h#L75-L347)
- [deepsort_feature.cpp:100-197](file://Hi3516/share/ai_share/AiAlgorithm/AIApply/RK_CameraTrack/feature/src/deepsort_feature.cpp#L100-L197)

章节来源
- [AiManage.hpp:37-707](file://Hi3516/share/ai_share/AiApplyModule/AiManage.hpp#L37-L707)
- [model_pool.h:75-347](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h#L75-L347)
- [deepsort_feature.cpp:100-197](file://Hi3516/share/ai_share/AiAlgorithm/AIApply/RK_CameraTrack/feature/src/deepsort_feature.cpp#L100-L197)

## 性能与资源特性
- 内存预算：
  - canAdmit结合可用内存与保留余量，防止过度分配导致OOM；
  - residentKb为真实驻留KB，未知时保守记账，避免高估。
- 时间片轮转：
  - POSE/FACE为重资源组，按时间片驻留，到期后让出给对侧组，减少同时驻留带来的峰值压力。
- 并发与锁：
  - 加载串行化（m_mtxLoad），避免瞬时内存峰值与NPU争抢；
  - 业务锁外进行加载耗时操作，降低热点路径阻塞。
- 空闲卸载：
  - 默认每秒巡检一次，卸载空闲且超时的模型，降低常驻内存。

章节来源
- [model_pool.cpp:589-645](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L589-L645)
- [model_pool.cpp:682-703](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L682-L703)
- [model_pool.cpp:647-670](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L647-L670)

## 故障排查指南
- 格式不兼容：
  - 现象：rknn_init或rknn_query失败；
  - 排查：确认模型是否为RKNN格式，是否与目标设备/SDK版本匹配；检查输入输出属性是否符合预期。
- 内存不足：
  - 现象：acquire返回OUT_OF_BUDGET或GROUP_BUSY；
  - 排查：查看snapshot/stat，确认驻留总量与保留余量；调整llReserveKb或关闭非关键功能；等待时间片让路。
- 版本冲突：
  - 现象：升级失败或模型加载被丢弃；
  - 排查：检查清单version与适用型号；确认描述热更是否发生；必要时回滚到上一版本。
- 模型文件缺失：
  - 现象：acquire返回MODEL_MISSING；
  - 排查：确认strModelPath是否正确，文件是否存在于设备；修复路径或重新部署模型。

章节来源
- [model_pool.cpp:273-311](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L273-L311)
- [model_pool.cpp:313-345](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L313-L345)
- [model_pool.cpp:375-387](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp#L375-L387)
- [deepsort_feature.cpp:100-197](file://Hi3516/share/ai_share/AiAlgorithm/AIApply/RK_CameraTrack/feature/src/deepsort_feature.cpp#L100-L197)

## 结论
该项目的AI模型管理以“模型池+RKNN后端”为核心，实现了按需加载、内存预算、时间片轮转与空闲卸载，有效缓解端侧资源压力；通过升级子系统保障版本一致性与回滚能力；CAiManage提供统一API，便于上层业务进行参数调优与场景切换。建议在构建期完善ONNX→RKNN转换流程，并结合snapshot/stat建立持续的性能与质量评估体系。

## 附录：模型格式、转换与部署流水线
- 模型格式：
  - RKNN：端侧NPU原生格式，推荐在构建期转换；
  - ONNX：通用中间格式，需经工具链转换为目标RKNN；
  - 自定义格式：通过ModelLoaderFn扩展，不影响池逻辑。
- 转换工具：
  - 建议使用Rockchip官方工具链完成ONNX/TensorFlow/PyTorch→RKNN转换；
  - 根据设备能力选择量化与优化策略。
- 部署流水线：
  - 训练导出→工具链转换→打包（含清单与版本）→升级通道分发→设备端校验安装→模型池按需加载→运行期监控与评估。

章节来源
- [model_pool.h:137-139](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h#L137-L139)
- [manifest_manage.cpp:174-224](file://Hi3516/hi3516_ipc/upgrade/manage/manifest_manage.cpp#L174-L224)
- [upgrade_logic.cpp:253-260](file://Hi3516/hi3516_ipc/upgrade/manage/upgrade_logic.cpp#L253-L260)