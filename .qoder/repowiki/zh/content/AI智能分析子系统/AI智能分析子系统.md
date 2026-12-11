# AI智能分析子系统

<cite>
**本文引用的文件**   
- [Hi3516/hi3516_ipc/main_app/ai_app/README.md](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md)
- [Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h)
- [Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_detect.h](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_detect.h)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/internal/pipeline/migration/hvf_people_flow_migration_controller.cpp](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/internal/pipeline/migration/hvf_people_flow_migration_controller.cpp)
- [Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp](file://Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp)
- [rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.h](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.h)
- [rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.cpp](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.cpp)
</cite>

## 目录
1. [引言](#引言)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与优化](#性能与优化)
8. [模型训练、部署与更新流程](#模型训练部署与更新流程)
9. [媒体流水线集成](#媒体流水线集成)
10. [常见问题与排障](#常见问题与排障)
11. [结论](#结论)

## 引言
本技术文档面向 IPC_Camera 的 AI 智能分析子系统，聚焦 Hi3516 平台上的算法调度、推理引擎选择、模型加载机制、人脸识别、目标检测、人流统计与人员密度、结果标准化与事件分发、以及性能优化与资源管理。文档同时说明与媒体处理流水线的集成方式，包括帧数据获取、ROI 区域处理、结果回调和异常恢复策略，并提供可操作的配置与排障建议。

## 项目结构
AI 智能分析子系统主要位于 `main_app/ai_app` 下，采用“算法模块 + 统一检测层 + 流处理接口”的分层组织：
- 流入口与算法编排：`interface/algo_stream_deal.h`、`interface/algo_detect.h`
- 统一检测层：`algorithm_mode/detection/detection_engine.*`
- 传统算法实现：`algorithm_mode/algorithm/*`（人脸、HVF 脸人车、移动侦测、遮挡侦测等）
- 跨平台事件标准化与分发：`share/ipc_share/event/pipeline/core/result_dispatcher.cpp`
- 设备侧 README 对架构、迁移模式、坐标合同与能力宏进行说明：`algorithm_mode/README.md`

```mermaid
graph TB
A["媒体源<br/>VPSS/VI"] --> B["algo_stream_deal<br/>算法流入口"]
B --> C{"统一检测引擎<br/>CUnifiedDetectionEngine"}
B --> D["HVF 脸人车链路<br/>CHVFDetect"]
B --> E["人脸独立链路<br/>CFaceDetect"]
C --> F["IDetectionModel 适配器<br/>MD/OD/展馆模型"]
D --> G["HVF 结果转换与事件分发"]
E --> H["人脸抓拍/比对处理器"]
G --> I["结果标准化与事务输出<br/>result_dispatcher"]
H --> I
```

图表来源
- [Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h:49-154](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L49-L154)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp:265-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L265-L364)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:335-396](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L335-L396)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp:190-233](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp#L190-L233)
- [Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp:78-87](file://Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp#L78-L87)

章节来源
- [Hi3516/hi3516_ipc/main_app/ai_app/README.md:1-156](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md#L1-L156)
- [Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h:49-154](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L49-L154)
- [Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_detect.h:15-67](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_detect.h#L15-L67)

## 核心组件
- 算法流入口 `CAlgoStreamDeal`：负责音视频流接入、算法实例生命周期管理、运行时命令分发、名单库入库独占资源保护、事件统计上报器注入。
- 统一检测引擎 `CUnifiedDetectionEngine`：每通道单 Worker 线程，latest-wins 队列，串行执行已注册模型；提供 `IDetectionModel` 接口与 `CFramePreparer` 缩放/裁剪缓冲复用。
- HVF 脸人车链路 `CHVFDetect`：封装海思 HVF 推理、模型输入尺寸读取、缩放送帧、多业务处理器（人脸、徘徊、停车、越界、入侵、进入/离开、人流统计、人员密度）。
- 人脸独立链路 `CFaceDetect`：人脸检测+特征提取+比对+抓拍的独立 Worker，支持低内存临时启动、异步 VB 帧池、OSD 框输出。
- 结果标准化与事件分发：基于 `AiPipeline_NS::IResultProcessor`、`CResultDispatcher`、`CPeopleFlowProcessor` 等共享处理器，统一三尺寸坐标合同与事务输出。

章节来源
- [Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h:49-154](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L49-L154)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp:64-166](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L64-L166)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:335-396](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L335-L396)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp:190-233](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp#L190-L233)
- [Hi3516/hi3516_ipc/main_app/ai_app/README.md:11-52](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md#L11-L52)

## 架构总览
AI 子系统在 Hi3516 上采用“统一检测层 + 传统 HVF 链路 + 人脸独立链路”的混合架构：
- 统一检测层承担 MD/OD/展馆模型的统一调度与帧准备，消除重复线程与缩放逻辑。
- HVF 链路继续承载海思人脸/人/车及多种行为事件，并通过迁移控制器对接新 Pipeline。
- 人脸链路独立运行，避免长耗时推理阻塞其他算法。

```mermaid
sequenceDiagram
participant Media as "媒体源"
participant Stream as "CAlgoStreamDeal"
participant Engine as "CUnifiedDetectionEngine"
participant Model as "IDetectionModel(适配)"
participant HVF as "CHVFDetect"
participant Face as "CFaceDetect"
participant Disp as "CResultDispatcher"
Media->>Stream : 视频帧
Stream->>Engine : recvMediaData()
Stream->>HVF : recvMediaData()
Stream->>Face : recvMediaData()
Engine->>Model : shouldProcess()/process()
HVF->>HVF : 缩放至模型输入分辨率
HVF->>Disp : 标准化结果/事件
Face->>Face : 检测+特征+比对+抓拍
Face->>Disp : 人脸事件/OSD
Note over Engine,Disp : 统一检测层串行执行模型，HVF/Face 各自管线产出标准结果
```

图表来源
- [Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h:49-154](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L49-L154)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp:149-256](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp#L149-L256)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:429-493](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L429-L493)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp:319-534](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp#L319-L534)
- [Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp:78-87](file://Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp#L78-L87)

## 详细组件分析

### 统一检测引擎与帧准备器
- 模型接口 `IDetectionModel`：声明描述（名称、输入分辨率、是否裁剪、执行顺序、启动延时）、使能判断、帧率控制、处理入口、懒初始化/反初始化、可选扩展（配置路由、事件上报、运行时命令、重建标志、裁剪区域）。
- 帧准备器 `CFramePreparer`：按模型声明的目标分辨率执行缩放/裁剪，同帧内相同参数复用结果，按 (宽,高) 维度懒创建并复用 VB 缓冲，避免不同模型区域交替时频繁分配。
- 引擎 `CUnifiedDetectionEngine`：Worker 线程串行执行模型，latest-wins 队列容量为 2；支持模型注册、懒初始化、失败隔离、配置变更重初始化。

```mermaid
classDiagram
class IDetectionModel {
+descriptor() DetectionModelDescriptor_S
+isEnabled() bool
+shouldProcess(nChannelId) bool
+process(pPreparedFrame, stMediaData) int
+init() int
+unInit() void
+setAlgoEnCfg(stAlgoConfig) void
+setEventStatisticsReporter(pReporter) void
+handleRuntimeCommand(stCommand) int
+needsReinit() bool
+crop_rect() Rect_S*
}
class CFramePreparer {
+begin_frame() void
+prepare(pSrcFrame, nDstW, nDstH, pCropRect, ppOut) int
+destroy() void
}
class CUnifiedDetectionEngine {
+recvMediaData(stMediaData) void
+setAlgoEnCfg(stAlgoConfig) void
+setEventStatisticsReporter(pReporter) void
+handleRuntimeCommand(stCommand) int
+register_model(pModel) void
+start() void
+shutdown() void
}
CUnifiedDetectionEngine --> IDetectionModel : "注册/调度"
CUnifiedDetectionEngine --> CFramePreparer : "帧准备"
```

图表来源
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp:64-166](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L64-L166)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp:168-259](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L168-L259)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp:265-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L265-L364)

章节来源
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp:64-166](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L64-L166)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp:149-256](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp#L149-L256)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp:270-458](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp#L270-L458)

### 人脸识别模块
人脸链路包含检测、特征提取、身份匹配与抓拍：
- 检测与预处理：独立 Worker 线程，latest-wins 队列，必要时缩放至检测分辨率，异步 VB 帧池避免覆盖。
- 特征与比对：特征处理器在启用比对时加载特征模型，采集比对目标（含矩形、关键点、置信度），执行比对流程。
- 抓拍与 OSD：根据规则触发抓拍，使用原始源帧编码全景图/目标图，保证清晰度；同时输出 OSD 框。

```mermaid
flowchart TD
Start(["接收媒体帧"]) --> CheckEnabled{"算法是否启用?"}
CheckEnabled --> |否| Sleep["休眠等待"]
CheckEnabled --> |是| InitCheck{"检测线程是否就绪?"}
InitCheck --> |否| LazyInit["懒初始化/重试"]
InitCheck --> |是| QueuePop["从队列取帧"]
QueuePop --> ScaleCheck{"是否需要缩放?"}
ScaleCheck --> |是| Scale["VGS 缩放到检测分辨率"]
ScaleCheck --> |否| UseSrc["使用源帧"]
Scale --> AsyncAlloc["申请异步VB帧"]
UseSrc --> AsyncAlloc
AsyncAlloc --> CopyData["拷贝NV21数据"]
CopyData --> Submit["提交异步检测任务"]
Submit --> PostProcess["抓拍/比对/OSD后处理"]
PostProcess --> Release["释放异步帧"]
Release --> End(["结束"])
LazyInit --> Sleep
Sleep --> Start
```

图表来源
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp:319-534](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp#L319-L534)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp:190-233](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp#L190-L233)

章节来源
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp:190-233](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp#L190-L233)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp:319-534](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp#L319-L534)

### 目标检测与行为分析（HVF 链路）
HVF 链路负责海思 HVF 推理与多类行为事件：
- 模型输入尺寸读取：通过 SDK 查询模型输入分辨率，若不一致则先缩放再送入 HVF。
- 事件处理器：人脸、徘徊、停车、越界、入侵、进入/离开、人流统计、人员密度（受能力宏控制）。
- 迁移控制器：在统一事件 Pipeline 模式下，将区域事件族与人脸/徘徊等统一交给迁移控制器原子配置与处理。

```mermaid
sequenceDiagram
participant Stream as "CAlgoStreamDeal"
participant HVF as "CHVFDetect"
participant SDK as "海思HVFSDK"
participant Proc as "各事件处理器"
participant Mig as "迁移控制器"
Stream->>HVF : recvMediaData()
HVF->>HVF : init() 读取模型输入尺寸
HVF->>SDK : sendFrame(缩放后的帧)
alt 统一事件Pipeline
HVF->>Mig : process(HVF结果, 源帧, 源尺寸)
Mig-->>Proc : 分发到具体处理器
else 传统链路
HVF->>Proc : 直接调用各处理器
end
```

图表来源
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:335-396](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L335-L396)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:429-493](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L429-L493)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:497-728](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L497-L728)

章节来源
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:335-396](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L335-L396)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:429-493](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L429-L493)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:497-728](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L497-L728)

### 人流统计与人员密度（统一事件 Pipeline）
- 三尺寸坐标合同：实际源帧尺寸、模型输入尺寸、原生结果坐标尺寸（几何归一化基准），禁止互相隐式替代。
- 迁移控制器：设置算法分辨率与模型输入尺寸，重建 Converter 以刷新坐标合同；当模型尺寸非法时新链路不可用，Legacy 继续运行。
- 结果标准化：通过 `CResultDispatcher` 同步、确定顺序、事务输出，确保处理器失败不污染最终输出。

```mermaid
flowchart TD
A["HVF检测结果"] --> B["坐标合同校验<br/>源帧/模型输入/原生结果"]
B --> C{"模型输入尺寸有效?"}
C --> |否| Legacy["回退Legacy链路"]
C --> |是| Conv["CHisiHvfResultConverter<br/>标准化为DetectionBatch_S"]
Conv --> D["CResultDispatcher<br/>事务输出"]
D --> E["CPeopleFlowProcessor<br/>共享人流统计"]
D --> F["CPeopleDensityProcessor<br/>人员密度"]
E --> G["输出适配/报警状态机/OSD/JPEG"]
F --> G
```

图表来源
- [Hi3516/hi3516_ipc/main_app/ai_app/README.md:27-52](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md#L27-L52)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/internal/pipeline/migration/hvf_people_flow_migration_controller.cpp:50-82](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/internal/pipeline/migration/hvf_people_flow_migration_controller.cpp#L50-L82)
- [Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp:78-87](file://Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp#L78-L87)

章节来源
- [Hi3516/hi3516_ipc/main_app/ai_app/README.md:27-52](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md#L27-L52)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/internal/pipeline/migration/hvf_people_flow_migration_controller.cpp:50-82](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/internal/pipeline/migration/hvf_people_flow_migration_controller.cpp#L50-L82)
- [Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp:78-87](file://Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp#L78-L87)

## 依赖关系分析
- `CAlgoStreamDeal` 持有多个算法句柄（统一检测引擎、HVF、人脸、音频、场景变更、物品、宠物、垃圾、烟火等），并通过信号槽绑定媒体流。
- 统一检测引擎依赖 `IDetectionModel` 与 `CFramePreparer`，模型注册必须在 `start()` 之前完成。
- HVF 链路依赖海思 HVF SDK，并在统一事件 Pipeline 模式下与迁移控制器协作。
- 结果标准化依赖跨平台 `result_dispatcher`，确保处理器失败不影响整体输出。

```mermaid
graph LR
Stream["CAlgoStreamDeal"] --> Engine["CUnifiedDetectionEngine"]
Stream --> HVF["CHVFDetect"]
Stream --> Face["CFaceDetect"]
Engine --> Model["IDetectionModel"]
Engine --> Prep["CFramePreparer"]
HVF --> SDK["海思HVFSDK"]
HVF --> Mig["迁移控制器"]
HVF --> Disp["result_dispatcher"]
Face --> Disp
```

图表来源
- [Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h:49-154](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L49-L154)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp:265-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L265-L364)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:335-396](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L335-L396)
- [Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp:78-87](file://Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp#L78-L87)

章节来源
- [Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h:49-154](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L49-L154)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp:265-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L265-L364)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:335-396](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L335-L396)
- [Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp:78-87](file://Hi3516/share/ipc_share/event/pipeline/core/result_dispatcher.cpp#L78-L87)

## 性能与优化
- 帧级缓存与缓冲复用：统一检测层的 `CFramePreparer` 在同帧内复用缩放/裁剪结果，按 (宽,高) 维度复用 VB 缓冲，减少重复 VGS 操作与内存分配。
- latest-wins 队列：统一检测层与人脸/HVF 链路均采用容量为 2 的队列，满帧替换旧帧，降低延迟与积压。
- 懒初始化与失败隔离：引擎 Worker 对未就绪模型跳过本帧，不阻断其他模型；初始化失败 1s 后重试。
- 推理调度参考（RV1126 Classroom）：`CInferScheduler` 提供优先级、预算、在飞槽位、EWMA 成本估计与模型池租约，可作为 NPU/GPU 加速与资源调度的参考实现。

```mermaid
flowchart TD
A["入队帧"] --> B{"队列已满?"}
B --> |是| Replace["替换最旧帧"]
B --> |否| Enqueue["入队"]
Enqueue --> Worker["Worker取帧"]
Replace --> Worker
Worker --> CacheCheck{"帧准备缓存命中?"}
CacheCheck --> |是| Reuse["复用缩放/裁剪结果"]
CacheCheck --> |否| Prepare["执行VGS缩放/裁剪"]
Prepare --> ModelExec["串行执行模型"]
Reuse --> ModelExec
ModelExec --> Next["下一模型或输出"]
```

图表来源
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp:300-396](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp#L300-L396)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp:149-256](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp#L149-L256)
- [rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.h:25-31](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.h#L25-L31)
- [rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.cpp:336-366](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.cpp#L336-L366)

章节来源
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp:300-396](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp#L300-L396)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp:149-256](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/detection/detection_engine.cpp#L149-L256)
- [rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.h:25-31](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.h#L25-L31)
- [rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.cpp:336-366](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.cpp#L336-L366)

## 模型训练、部署与更新流程
- 训练与导出：在海思工具链中训练模型并导出为 HVF 可识别格式；模型输入尺寸需与 `ss_mpi_aidetect_get_model_info` 返回一致。
- 部署：将模型文件放置于设备指定路径（如 `AI_HVF_NORMAL_MODEL_PATH`），确保路径与权限正确。
- 更新：通过升级模块替换模型文件并重启相关算法；HVF 链路在 `init()` 时重新读取模型信息，若尺寸变化会重建 Converter 与缩放目标帧。
- 能力宏控制：通过设备画像变量（如 `IPC_CAP_AI_PEOPLE_FLOW_PIPELINE`、`IPC_CAP_UNIFIED_DETECTION_MD/OD`、`IPC_CAP_AI_EXHIBITION_PEOPLE_FLOW`、`IPC_CAP_AI_PEOPLE_DENSITY_PIPELINE`）编译期切换新旧链路。

章节来源
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:335-396](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L335-L396)
- [Hi3516/hi3516_ipc/main_app/ai_app/README.md:38-52](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md#L38-L52)
- [Hi3516/hi3516_ipc/main_app/ai_app/README.md:91-102](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md#L91-L102)
- [Hi3516/hi3516_ipc/main_app/ai_app/README.md:144-156](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md#L144-L156)

## 媒体流水线集成
- 帧数据获取：`CAlgoStreamDeal` 通过信号槽绑定 `CAVHandler` 的视频/音频发送信号，接收 VPSS/VI 输出的帧。
- ROI 区域处理：统一检测层在模型前执行缩放/裁剪，裁剪区域基于缩放后的算法坐标系；HVF 链路在送 HVF 前按模型输入尺寸缩放。
- 结果回调机制：HVF 与人脸链路均输出 OSD 框与事件；统一事件 Pipeline 通过 `CResultDispatcher` 进行事务输出，处理器失败丢弃半成品。

```mermaid
sequenceDiagram
participant VI as "VI/VPSS"
participant Handler as "CAVHandler"
participant Stream as "CAlgoStreamDeal"
participant Engine as "CUnifiedDetectionEngine"
participant HVF as "CHVFDetect"
participant Face as "CFaceDetect"
participant OSD as "OSD/VGS-JPEG"
VI->>Handler : 视频帧
Handler->>Stream : m_sendVideoDataSig
Stream->>Engine : recvMediaData()
Stream->>HVF : recvMediaData()
Stream->>Face : recvMediaData()
Engine->>Engine : 缩放/裁剪(ROI)
HVF->>HVF : 缩放至模型输入
Face->>Face : 检测/特征/比对
Engine-->>OSD : 检测结果框
HVF-->>OSD : 检测结果框
Face-->>OSD : 人脸框/抓拍图
```

图表来源
- [Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h:156-225](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L156-L225)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp:300-396](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp#L300-L396)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:429-493](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L429-L493)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp:449-534](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp#L449-L534)

章节来源
- [Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h:156-225](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L156-L225)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.cpp:300-396](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/detection/detection_engine.cpp#L300-L396)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp:429-493](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/hvf_detect.cpp#L429-L493)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp:449-534](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp#L449-L534)

## 常见问题与排障
- 精度问题：
  - 确认模型输入尺寸与算法分辨率一致；若不一致，检查 HVF 链路缩放逻辑与坐标合同。
  - 人流统计/密度链路在模型输入尺寸非法时新链路不可用，应回退 Legacy 链路并排查模型文件。
- 性能瓶颈：
  - 检查统一检测层是否启用帧准备缓存与缓冲复用；确认队列容量与 latest-wins 策略。
  - 参考 RV1126 Classroom 推理调度器的优先级与预算机制，评估 NPU/GPU 资源占用。
- 资源限制：
  - 人脸链路异步 VB 帧池不足时会丢弃当前输入帧，需增加帧池大小或降低并发。
  - 名单库入库独占资源时，低内存设备一次只允许一个任务，避免 YOLO 与 ArcFace 同时驻留。

章节来源
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/hvf_detect/internal/pipeline/migration/hvf_people_flow_migration_controller.cpp:50-82](file://Hi3516/hi3516_ipc/main_app/algorithm_mode/algorithm/hvf_detect/internal/pipeline/migration/hvf_people_flow_migration_controller.cpp#L50-L82)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp:235-292](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp#L235-L292)
- [Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp:154-188](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/face_detect/face_detect.cpp#L154-L188)
- [rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.cpp:336-366](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/infer_scheduler.cpp#L336-L366)

## 结论
AI 智能分析子系统在 Hi3516 平台上通过统一检测层、HVF 传统链路与人脸独立链路协同工作，实现了高效的算法调度、稳定的帧准备与缓冲复用、标准化的结果输出与事件分发。结合能力宏与迁移控制器，系统可在不同设备画像下灵活切换新旧链路，兼顾性能与兼容性。未来可进一步引入推理调度器的优先级与预算机制，优化 NPU/GPU 资源利用，提升整体吞吐与时延表现。