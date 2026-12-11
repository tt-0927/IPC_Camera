# AI算法模块

<cite>
**本文引用的文件**   
- [algo_stream_deal.h](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h)
- [algo_stream_deal.cpp](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp)
- [algorithm.hpp](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/algorithm.hpp)
- [detection_engine.hpp](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp)
- [face_detect_model.hpp](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/face_detect/face_detect_model.hpp)
- [motion_detect_model.hpp](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/motion_detect/motion_detect_model.hpp)
- [algo_detect.cpp](file://rv1126/rv1126b_ipc/main_app/ai_app/interface/algo_detect.cpp)
- [algo_stream_deal.cpp（RV1126）](file://rv1126/rv1126b_ipc/main_app/ai_app/interface/algo_stream_deal.cpp)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与优化](#性能与优化)
8. [故障排查](#故障排查)
9. [结论](#结论)
10. [附录：集成规范与扩展接口](#附录集成规范与扩展接口)

## 简介
本章节面向 IPC_Camera 项目的 AI 算法模块，重点说明 CAlgoStreamDeal 类的流处理架构、算法调度机制、插件化模型加载方式、配置管理与性能优化策略。文档同时覆盖人脸识别、目标检测、行为分析等典型算法的实现要点与参数调优建议，并给出算法集成开发规范与扩展接口说明。

CAlgoStreamDeal 作为音视频流进入 AI 层的统一入口，负责：
- 接收视频/音频帧，转发到 CStreamHandler；
- 根据运行时配置动态创建/销毁算法实例；
- 将媒体数据通过信号槽分发到具体算法；
- 管理事件统计上报、运行时命令分发、名单库入库独占资源等高级能力。

## 项目结构
AI 算法相关代码主要分布在以下路径：
- Hi3516 平台：main_app/ai_app/interface 与 algorithm_mode 子目录；
- RV1126 平台：main_app/ai_app/interface 下的轻量实现；
- 共享层：share/ai_share 下包含场景、算法应用与公共工具。

```mermaid
graph TB
subgraph "AI 应用入口"
A["CAlgoStreamDeal<br/>流处理与算法调度"]
B["CAlgorithm<br/>算法抽象基类"]
end
subgraph "统一检测引擎"
E["CUnifiedDetectionEngine<br/>Worker + 队列 + 帧准备"]
F["IDetectionModel<br/>模型接口"]
G["CFaceDetectModel<br/>人脸检测模型"]
H["CMotionDetectModel<br/>移动侦测模型"]
end
subgraph "外部接入"
I["CStreamHandler<br/>媒体流处理器"]
J["事件统计上报器"]
K["运行时命令分发"]
end
A --> I
A --> B
A --> E
E --> F
F --> G
F --> H
A --> J
A --> K
```

图表来源
- [algo_stream_deal.h:49-100](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L49-L100)
- [algorithm.hpp:73-173](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/algorithm.hpp#L73-L173)
- [detection_engine.hpp:273-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L273-L364)

章节来源
- [algo_stream_deal.h:49-100](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L49-L100)
- [algorithm.hpp:73-173](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/algorithm.hpp#L73-L173)
- [detection_engine.hpp:273-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L273-L364)

## 核心组件
- CAlgoStreamDeal：流处理与算法调度中心，维护各算法实例指针，按配置绑定回调、管理生命周期、分发运行时命令。
- CAlgorithm：算法抽象基类，定义 recvMediaData、setAlgoEnCfg、handleRuntimeCommand、addFaceLibGroup 等统一接口。
- CUnifiedDetectionEngine：统一检测引擎，封装 Worker 线程、latest-wins 队列、帧准备器，串行分发到已注册模型。
- IDetectionModel：检测模型接口，描述输入分辨率、裁剪需求、执行顺序、初始化/反初始化、推理 process 等。
- CFaceDetectModel：人脸检测模型，承载抓拍、比对、跟踪、取优枢纽等链路编排。
- CMotionDetectModel：移动侦测模型适配器，封装 SVP MD SDK 句柄与逻辑判断。

章节来源
- [algo_stream_deal.h:49-100](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L49-L100)
- [algorithm.hpp:73-173](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/algorithm.hpp#L73-L173)
- [detection_engine.hpp:70-166](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L70-L166)
- [face_detect_model.hpp:45-110](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/face_detect/face_detect_model.hpp#L45-L110)
- [motion_detect_model.hpp:29-64](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/motion_detect/motion_detect_model.hpp#L29-L64)

## 架构总览
CAlgoStreamDeal 在 init 时完成一次性的算法实例预热与事件统计上报器初始化，随后创建 CStreamHandler 接收媒体流。收到视频或音频帧后，调用 CStreamHandler::recvDataProcess，再通过信号槽将数据分发给当前启用的算法实例。算法配置变更时，先解绑所有回调，再根据配置 manageAlgorithmInstances 创建/销毁算法实例，最后重新绑定回调并将配置下发给各算法。

```mermaid
sequenceDiagram
participant Stream as "CStreamHandler"
participant AlgoDeal as "CAlgoStreamDeal"
participant Algo as "CAlgorithm / 具体算法"
participant Engine as "CUnifiedDetectionEngine"
participant Model as "IDetectionModel"
Stream->>AlgoDeal : 收到视频/音频帧
AlgoDeal->>Stream : recvDataProcess(...)
Stream-->>AlgoDeal : 信号触发
AlgoDeal->>Algo : recvMediaData(...)
alt 使用统一检测引擎
Algo->>Engine : recvMediaData(...)
Engine->>Engine : latest-wins 队列入队
Engine->>Engine : Worker 串行处理
Engine->>Model : process(预缩放/裁剪帧, 原始媒体)
Model-->>Engine : 检测结果
Engine-->>Algo : 结果汇总
else Legacy 单算法
Algo-->>AlgoDeal : 直接返回结果
end
```

图表来源
- [algo_stream_deal.cpp:34-43](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L34-L43)
- [algo_stream_deal.cpp:130-201](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L130-L201)
- [detection_engine.hpp:273-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L273-L364)

## 详细组件分析

### CAlgoStreamDeal 流处理与调度
职责与关键点：
- init/deinit：一次性 runOnce 预热，创建 CStreamHandler，释放所有算法实例与上报器。
- deal_message/deal_videoStreamData/deal_audioStreamData：校验数据有效性后交给 CStreamHandler。
- bindRecvFunc：根据配置项映射到具体算法实例，分别绑定视频与音频回调。
- manageAlgorithmInstances：按开关条件创建/销毁算法实例，支持统一检测引擎与 Legacy 双路径。
- set_Algo_EnConfig/applyAlgorithmConfig：保存期望配置，必要时暂停其他算法以进行名单库独占，恢复最新配置。
- dispatchRuntimeCommand：将运行时命令广播给当前活跃算法。

```mermaid
flowchart TD
Start(["配置更新"]) --> SaveDesired["保存期望配置"]
SaveDesired --> Exclusive{"是否名单库独占?"}
Exclusive --> |是| ReturnEarly["仅保存配置，稍后恢复"]
Exclusive --> |否| Apply["applyAlgorithmConfig"]
Apply --> Unbind["解绑视频/音频回调"]
Unbind --> Manage["manageAlgorithmInstances"]
Manage --> Rebind["重新绑定回调"]
Rebind --> Notify["通知各算法 setAlgoEnCfg"]
Notify --> End(["完成"])
```

图表来源
- [algo_stream_deal.cpp:371-464](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L371-L464)
- [algo_stream_deal.cpp:203-344](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L203-L344)

章节来源
- [algo_stream_deal.cpp:34-80](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L34-L80)
- [algo_stream_deal.cpp:130-201](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L130-L201)
- [algo_stream_deal.cpp:203-369](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L203-L369)
- [algo_stream_deal.cpp:371-464](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L371-L464)
- [algo_stream_deal.cpp:520-552](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L520-L552)

### 统一检测引擎与模型接口
CUnifiedDetectionEngine 提供统一的检测 Worker 与帧准备器：
- Worker 线程从 latest-wins 队列消费帧，避免积压；
- CFramePreparer 按模型 descriptor 的输入分辨率进行缩放，并按需裁剪；
- 模型通过 register_model 注册，start() 启动 Worker；
- 引擎内部按模型 nOrder 稳定排序，串行分发 process；
- 模型可声明 needsReinit，由引擎在配置变更后重建 SDK 句柄。

```mermaid
classDiagram
class CUnifiedDetectionEngine {
+recvMediaData(stMediaData)
+setAlgoEnCfg(cfg)
+setEventStatisticsReporter(reporter)
+handleRuntimeCommand(cmd) int
+register_model(model)
+start()
+shutdown()
}
class IDetectionModel {
<<interface>>
+descriptor() DetectionModelDescriptor_S
+isEnabled() bool
+shouldProcess(channelId) bool
+process(frame, media) int
+init() int
+unInit() void
+setAlgoEnCfg(cfg)
+needsReinit() bool
+crop_rect() Rect_S*
}
class CFramePreparer {
+begin_frame()
+prepare(src, dstW, dstH, cropRect, out) int
+destroy()
}
CUnifiedDetectionEngine --> IDetectionModel : "分发"
CUnifiedDetectionEngine --> CFramePreparer : "帧准备"
```

图表来源
- [detection_engine.hpp:70-166](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L70-L166)
- [detection_engine.hpp:177-259](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L177-L259)
- [detection_engine.hpp:273-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L273-L364)

章节来源
- [detection_engine.hpp:70-166](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L70-L166)
- [detection_engine.hpp:177-259](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L177-L259)
- [detection_engine.hpp:273-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L273-L364)

### 人脸检测模型（CFaceDetectModel）
CFaceDetectModel 继承 IDetectionModel，承担人脸抓拍与比对链路编排：
- 引擎负责帧缩放至 640x640，模型持有异步 VB 帧池，避免跨帧复用冲突；
- 内部使用 CFaceDetectWorker 串行执行 YOLO 检测与 ArcFace 特征任务；
- 通过 DetectionTracker 对人脸目标进行稳定跟踪，减少误检与重复出图；
- 结合 CBestShotHub 进行链路级评分选优，为抓拍与比对提供最佳帧；
- setAlgoEnCfg 拉取 FaceCapture/FaceCompare 规则并转发处理器。

```mermaid
classDiagram
class CFaceDetectModel {
+descriptor() DetectionModelDescriptor_S
+isEnabled() bool
+shouldProcess(channelId) bool
+process(frame, media) int
+init() int
+unInit() void
+setAlgoEnCfg(cfg)
}
class CFaceDetectWorker
class CBestShotHub
class DetectionTracker_NS_CDetectionTracker
class FaceDetectInternal_CFaceCaptureProcessor
class FaceChain_NS_CFaceCompareProcessor
CFaceDetectModel --> CFaceDetectWorker : "异步推理"
CFaceDetectModel --> CBestShotHub : "取优枢纽"
CFaceDetectModel --> DetectionTracker_NS_CDetectionTracker : "目标跟踪"
CFaceDetectModel --> FaceDetectInternal_CFaceCaptureProcessor : "抓拍"
CFaceDetectModel --> FaceChain_NS_CFaceCompareProcessor : "比对"
```

图表来源
- [face_detect_model.hpp:45-110](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/face_detect/face_detect_model.hpp#L45-L110)

章节来源
- [face_detect_model.hpp:45-110](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/face_detect/face_detect_model.hpp#L45-L110)

### 移动侦测模型（CMotionDetectModel）
CMotionDetectModel 适配 SVP MD SDK：
- 持有 HiMd_S* 句柄，仅在 Worker 线程访问；
- EventManager 控制每 500ms 处理一帧，与 Legacy 一致；
- CMotionDetectLogic 封装配置、区域与报警状态机；
- needsReinit 在配置变更后由引擎重建 SDK 句柄。

章节来源
- [motion_detect_model.hpp:29-64](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/motion_detect/motion_detect_model.hpp#L29-L64)

### 算法基类与事件状态机
CAlgorithm 定义统一接口，供 CAlgoStreamDeal 与引擎调度：
- recvMediaData：接受媒体数据；
- setAlgoEnCfg：更新算法配置；
- handleRuntimeCommand：处理运行时命令；
- addFaceLibGroup/faceRetrieval/facesCompared：人脸相关扩展接口。

CAlarmStateMachine 提供事件开始/结束与冷却期控制，统一走 CEventLinkage 联动。

章节来源
- [algorithm.hpp:73-173](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/algorithm.hpp#L73-L173)
- [algorithm.hpp:227-531](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/algorithm.hpp#L227-L531)

### 平台差异与插件化加载
- Hi3516：通过 CAP_UNIFIED_DETECTION 宏启用统一检测引擎，MD/OD/FACE 均走引擎；Legacy 路径保留兼容。
- RV1126：示例中通过 algo_detect.cpp 暴露 CAlgoStreamDeal 的单例接口，供上层发送音视频与控制消息。

```mermaid
flowchart TD
Platform["平台选择"] --> Unified{"CAP_UNIFIED_DETECTION"}
Unified --> |是| EnginePath["统一检测引擎路径"]
Unified --> |否| LegacyPath["Legacy 单算法路径"]
EnginePath --> Models["注册多个 IDetectionModel"]
LegacyPath --> SingleAlgo["单个算法实例"]
```

图表来源
- [algo_stream_deal.cpp:203-344](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L203-L344)
- [algo_detect.cpp:55-70](file://rv1126/rv1126b_ipc/main_app/ai_app/interface/algo_detect.cpp#L55-L70)

章节来源
- [algo_stream_deal.cpp:203-344](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L203-L344)
- [algo_detect.cpp:55-70](file://rv1126/rv1126b_ipc/main_app/ai_app/interface/algo_detect.cpp#L55-L70)

## 依赖关系分析
- CAlgoStreamDeal 依赖 CStreamHandler 获取媒体流，依赖 CAlgorithm 抽象与具体算法实例。
- CUnifiedDetectionEngine 依赖 IDetectionModel 集合与 CFramePreparer。
- CFaceDetectModel 依赖 CFaceDetectWorker、CBestShotHub、DetectionTracker 与处理器。
- CMotionDetectModel 依赖 SVP MD SDK 与 CMotionDetectLogic。

```mermaid
graph LR
AlgoDeal["CAlgoStreamDeal"] --> Stream["CStreamHandler"]
AlgoDeal --> AlgBase["CAlgorithm"]
AlgoDeal --> Engine["CUnifiedDetectionEngine"]
Engine --> ModelIF["IDetectionModel"]
ModelIF --> FaceModel["CFaceDetectModel"]
ModelIF --> MotionModel["CMotionDetectModel"]
```

图表来源
- [algo_stream_deal.h:49-100](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L49-L100)
- [detection_engine.hpp:273-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L273-L364)

章节来源
- [algo_stream_deal.h:49-100](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h#L49-L100)
- [detection_engine.hpp:273-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L273-L364)

## 性能与优化
- 帧准备缓冲复用：CFramePreparer 按 (宽,高) 懒创建缩放/裁剪缓冲，同帧内相同参数复用结果，降低 VB 分配开销。
- Latest-wins 队列：统一检测引擎队列容量 2，丢弃旧帧，避免积压导致延迟放大。
- 独立人脸引擎：人脸推理耗时长，单独实例承载，不与 MD/OD 共享 Worker，避免互相阻塞。
- JPEG 编码通道按需释放：人脸全关时释放约 4MB MMZ 通道，减少常驻内存占用。
- 名单库入库独占：低内存设备添加名单库时暂停常驻算法，临时模型完成后立即释放，避免多模型驻留。
- 节流与冷却：人脸检测内部固定 333ms 节流，事件状态机冷却期避免频繁触发联动。

章节来源
- [detection_engine.hpp:177-259](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L177-L259)
- [face_detect_model.hpp:72-109](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/face_detect/face_detect_model.hpp#L72-L109)
- [algo_stream_deal.cpp:418-428](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L418-L428)
- [algo_stream_deal.cpp:467-518](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L467-L518)

## 故障排查
常见问题与建议：
- 回调未触发：检查 m_StreamHandler 是否初始化，确认 bindRecvFunc 是否成功绑定视频/音频回调。
- 算法未生效：核对配置项与 manageAlgorithmInstances 中的开关条件，确保对应算法实例已创建。
- 内存占用过高：确认人脸引擎与 JPEG 编码通道是否在不需要时释放；名单库入库结束后是否恢复原配置。
- 事件频繁触发：检查 CAlarmStateMachine 冷却期与 MOTION_EVENT_MAX_DURATION_SECONDS 限制。
- 名单库入库失败：查看 beginFaceLibExclusive/endFaceLibExclusive 返回值，确认临时模型创建与恢复流程。

章节来源
- [algo_stream_deal.cpp:130-201](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L130-L201)
- [algo_stream_deal.cpp:467-518](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L467-L518)
- [algorithm.hpp:227-531](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/algorithm.hpp#L227-L531)

## 结论
CAlgoStreamDeal 提供了稳定的音视频流接入与算法调度能力，配合统一检测引擎与模型接口实现了插件化的算法加载与管理。通过帧准备缓冲复用、latest-wins 队列、独立人脸引擎与名单库独占等机制，系统在嵌入式平台上兼顾了性能与稳定性。未来可在不改动调度核心的前提下，新增更多 IDetectionModel 实现以扩展业务场景。

## 附录：集成规范与扩展接口
- 新增算法步骤：
  - 实现 CAlgorithm 接口（Legacy 单算法）或 IDetectionModel 接口（统一引擎模型）；
  - 在 CAlgoStreamDeal::manageAlgorithmInstances 中按配置创建/销毁实例；
  - 在 bindRecvFunc 中将算法实例与配置开关绑定；
  - 如需事件联动，使用 CAlarmStateMachine 与 CEventLinkage。
- 关键接口说明：
  - CAlgorithm::recvMediaData：媒体数据入口；
  - CAlgorithm::setAlgoEnCfg：配置更新；
  - CUnifiedDetectionEngine::register_model/start：注册模型并启动 Worker；
  - IDetectionModel::process/init/unInit：模型推理与生命周期；
  - CAlgoStreamDeal::dispatchRuntimeCommand：运行时命令分发。
- 参数调优建议：
  - 人脸检测：调整 shouldProcess 节流与跟踪参数，平衡首次识别速度与误检率；
  - 移动侦测：合理设置 EventManager 周期与区域裁剪，避免无效帧处理；
  - 事件联动：根据场景调整冷却期与最大持续时间，防止频繁触发。

章节来源
- [algorithm.hpp:73-173](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/algorithm/algorithm.hpp#L73-L173)
- [detection_engine.hpp:273-364](file://Hi3516/hi3516_ipc/main_app/ai_app/algorithm_mode/detection/detection_engine.hpp#L273-L364)
- [algo_stream_deal.cpp:203-369](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.cpp#L203-L369)