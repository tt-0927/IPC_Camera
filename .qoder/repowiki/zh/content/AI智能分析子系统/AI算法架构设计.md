# AI算法架构设计

<cite>
**本文引用的文件**   
- [Hi3516 ai_app 说明](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md)
- [RV1126 ai_app 说明](file://rv1126/rv1126b_ipc/main_app/ai_app/README.md)
- [Hi3516 流处理接口定义](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h)
- [RV1126 流处理接口定义](file://rv1126/rv1126b_ipc/main_app/ai_app/interface/algo_stream_deal.h)
- [RK CV推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp)
- [RK NLP推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/NLPInferenceRK.cpp)
- [RK CV推理场景适配](file://Hi3516/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp)
- [Molchip 模型加载实现](file://Hi3516/share/ai_share/AiModules/Inference/Molchip/Common/ModelOpt/ModelOpt.cpp)
- [课堂模型池实现](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp)
- [课堂模型池头文件](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h)
- [线程池接口定义](file://Hi3516/share/ipc_share/standard/thrdpool/thrdpool.h)
- [线程池实现](file://Hi3516/share/ipc_share/standard/thrdpool/thrdpool.c)
</cite>

## 目录
1. [引言](#引言)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与资源管理](#性能与资源管理)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：配置与扩展指南](#附录配置与扩展指南)

## 引言
本技术文档面向AI算法架构设计与工程落地，围绕以下目标展开：
- 推理引擎选择策略与适配：以RKNN为主，结合平台能力与业务类型（CV、NLP）进行分层封装。
- 模型加载机制：统一模型文件格式、内存分配、缓存刷新与生命周期管理。
- 算法调度策略：统一检测层、任务队列、Worker线程与资源预算控制。
- 插件化架构：通过接口抽象、描述符注册与编译期宏开关实现动态扩展与版本兼容。
- 监控与统计：推理时间、内存占用、准确率与业务指标采集上报。
- 配置示例与扩展开发：给出可操作的接入步骤与迁移建议。

## 项目结构
仓库在Hi3516与RV1126两条产品线中分别维护AI应用入口与算法模块，整体采用“平台共享 + 设备差异”的组织方式：
- Hi3516侧：
  - main_app/ai_app：音视频流接入、算法实例管理、统一检测层与事件分发。
  - share/ai_share：推理后端（RKNN）、场景适配、公共数据结构与工具。
- RV1126侧：
  - main_app/ai_app：检测与分析模式入口，包含课堂分析等复杂业务。
  - detect_mode/classroom：课堂分析中的模型池、调度器、规则引擎与统计上报。

```mermaid
graph TB
subgraph "Hi3516"
H_APP["main_app/ai_app<br/>流接入与算法编排"]
H_SHARE["share/ai_share<br/>推理后端与场景适配"]
end
subgraph "RV1126"
R_APP["main_app/ai_app<br/>检测与分析入口"]
R_CLASSROOM["detect_mode/classroom<br/>模型池/调度/统计"]
end
H_APP --> H_SHARE
R_APP --> R_CLASSROOM
```

图表来源
- [Hi3516 ai_app 说明](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md)
- [RV1126 ai_app 说明](file://rv1126/rv1126b_ipc/main_app/ai_app/README.md)

章节来源
- [Hi3516 ai_app 说明](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md)
- [RV1126 ai_app 说明](file://rv1126/rv1126b_ipc/main_app/ai_app/README.md)

## 核心组件
- 流处理与算法编排：CAlgoStreamDeal负责音视频流接入、算法实例生命周期管理、运行时命令分发与事件统计上报。
- 统一检测层：每通道单Worker串行执行已注册模型，提供帧准备、缩放裁剪缓冲池与失败隔离。
- 推理后端：CCVInferenceRK/CNLPInferenceRK封装RKNN推理；CModelOpt负责模型文件加载与内存管理。
- 模型池与调度：CModelPool提供模型加载预算、冷却、驻留与驱逐；thrdpool提供通用线程池。
- 统计与上报：课堂分析中的tvsdk_stats与规则引擎输出行为统计、告警与周期上报。

章节来源
- [Hi3516 流处理接口定义](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h)
- [RK CV推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp)
- [RK NLP推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/NLPInferenceRK.cpp)
- [Molchip 模型加载实现](file://Hi3516/share/ai_share/AiModules/Inference/Molchip/Common/ModelOpt/ModelOpt.cpp)
- [课堂模型池实现](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp)
- [线程池接口定义](file://Hi3516/share/ipc_share/standard/thrdpool/thrdpool.h)

## 架构总览
系统按“流接入 → 统一检测 → 推理后端 → 结果标准化 → 业务处理器 → 输出执行”的链路组织，兼顾多平台与多算法。

```mermaid
sequenceDiagram
participant Stream as "音视频流"
participant AlgoStream as "CAlgoStreamDeal"
participant Engine as "统一检测引擎"
participant Model as "IDetectionModel"
participant RK as "RK推理(CV/NLP)"
participant Conv as "结果转换器"
participant Dispatch as "结果分发器"
participant Biz as "业务处理器(人流/密度/报警)"
participant Output as "输出执行(OSD/图片/上报)"
Stream->>AlgoStream : 视频/音频帧
AlgoStream->>Engine : 入队(最新优先)
Engine->>Model : 串行执行(按nOrder)
Model->>RK : 推理(CV/NLP)
RK-->>Model : 张量输出
Model->>Conv : 转换(三尺寸坐标)
Conv->>Dispatch : 标准检测结果
Dispatch->>Biz : 触发统计/状态机
Biz->>Output : 生成事件/OSD/图片
Output-->>Stream : 回写或上报
```

图表来源
- [Hi3516 ai_app 说明](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md)
- [Hi3516 流处理接口定义](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h)
- [RK CV推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp)

## 详细组件分析

### 推理后端：RKNN适配（CV与NLP）
- CCVInferenceRK：
  - 初始化流程：解析JSON模型参数 → 创建CModelOpt → init → 获取输入/输出属性 → 分配rknn_tensor_mem数组。
  - 生命周期：析构时调用unInit释放输入/输出张量与模型句柄。
  - 输入限制：根据输入属性维度与格式（NCHW/NHWC）返回宽高与通道数。
- CNLPInferenceRK：
  - 初始化流程：与CV类似，额外处理tokenize与文本输入维度。
  - 反初始化：逐个销毁rknn_input/output内存并清理tokenizer。
  - 输入限制：返回多维输入形状向量。

```mermaid
classDiagram
class CCVInferenceRK {
+init() bool
+unInit() bool
+getSizeLimit(index, width, height, channel) bool
-m_pModel
-m_pInputs
-m_pOutputs
-m_vInputAttrs
-m_vOutputAttrs
}
class CNLPInferenceRK {
+init() bool
+unInit() bool
+getSizeLimit(index, dims) bool
-m_pModel
-m_pInputs
-m_pOutputs
-m_pTokenize
-m_vInputAttrs
-m_vOutputAttrs
}
class CModelOpt {
+init() bool
+getInputAttrs(out) void
+getOutputAttrs(out) void
}
CCVInferenceRK --> CModelOpt : "使用"
CNLPInferenceRK --> CModelOpt : "使用"
```

图表来源
- [RK CV推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp)
- [RK NLP推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/NLPInferenceRK.cpp)

章节来源
- [RK CV推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp)
- [RK NLP推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/NLPInferenceRK.cpp)

### 模型加载机制：文件格式、内存管理与生命周期
- 模型文件读取：打开二进制文件 → 计算文件大小 → 分配对齐内存段 → 读入模型数据 → 刷新缓存。
- 内存管理：
  - 使用平台内存分配接口（如allocMemSegment），设置对齐字节、分配类型与共享类型。
  - 通过MMZ缓存刷新确保CPU/GPU/NPU一致性。
- 生命周期：
  - 初始化阶段完成文件到内存的映射与校验。
  - 推理前由推理后端申请输入/输出张量内存。
  - 反初始化阶段释放所有张量与模型句柄。

```mermaid
flowchart TD
Start(["开始"]) --> OpenFile["打开模型文件"]
OpenFile --> CheckOpen{"打开成功?"}
CheckOpen --> |否| Fail["返回失败"]
CheckOpen --> |是| GetSize["获取文件大小"]
GetSize --> AllocMem["分配对齐内存段"]
AllocMem --> ReadData["读入模型数据"]
ReadData --> FlushCache["刷新缓存(MMZ)"]
FlushCache --> Done(["完成"])
```

图表来源
- [Molchip 模型加载实现](file://Hi3516/share/ai_share/AiModules/Inference/Molchip/Common/ModelOpt/ModelOpt.cpp)

章节来源
- [Molchip 模型加载实现](file://Hi3516/share/ai_share/AiModules/Inference/Molchip/Common/ModelOpt/ModelOpt.cpp)

### 算法调度策略：任务队列、线程池与资源分配
- 统一检测层：
  - 每通道一个Worker线程，latest-wins队列容量为2。
  - 帧准备：按模型声明分辨率缩放/裁剪，复用缓冲与帧周期缓存。
  - 串行执行：按nOrder顺序执行已注册模型，单个模型失败不影响其他模型与引擎线程。
- 线程池：
  - thrdpool提供固定大小线程池，支持任务调度、动态扩容与销毁。
  - 内部使用消息队列与互斥锁保证线程安全。
- 资源预算：
  - 课堂模型池CModelPool在加载前进行内存预算判定，拒绝超预算加载。
  - 加载失败冷却：在冷却窗口内不重试，避免频繁失败导致抖动。
  - 驱逐循环：周期性检查空闲模型并卸载，降低驻留内存。

```mermaid
flowchart TD
QStart(["入队帧"]) --> LatestWins["latest-wins队列(容量2)"]
LatestWins --> Worker["单Worker线程"]
Worker --> Prepare["帧准备(缩放/裁剪)"]
Prepare --> Execute["串行执行模型(按nOrder)"]
Execute --> Success{"执行成功?"}
Success --> |是| Next["下一个模型"]
Success --> |否| Isolate["失败隔离(继续其他模型)"]
Next --> End(["结束"])
Isolate --> End
```

图表来源
- [Hi3516 ai_app 说明](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md)
- [线程池接口定义](file://Hi3516/share/ipc_share/standard/thrdpool/thrdpool.h)
- [课堂模型池实现](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp)

章节来源
- [Hi3516 ai_app 说明](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md)
- [线程池接口定义](file://Hi3516/share/ipc_share/standard/thrdpool/thrdpool.h)
- [线程池实现](file://Hi3516/share/ipc_share/standard/thrdpool/thrdpool.c)
- [课堂模型池实现](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp)

### 插件化架构：接口定义、动态加载与版本兼容
- 接口抽象：
  - IDetectionModel：声明名称、输入分辨率、裁剪、执行顺序、帧率控制、生命周期与处理入口。
  - DetectionModelDescriptor_S：模型描述结构体，用于引擎注册与懒初始化。
- 动态加载：
  - 引擎register_model()在start()之前注册模型，start()后由Worker懒初始化。
  - 通过编译期宏（如CAP_UNIFIED_DETECTION_MD/OD）切换LEGACY与NEW模式。
- 版本兼容：
  - 场景适配类（如CVInferenceRK_V1_0）提供版本化接口，便于后续演进。
  - 设备画像变量决定编译期能力开关，保证不同型号固件行为一致。

```mermaid
classDiagram
class IDetectionModel {
<<interface>>
+getName() string
+getInputSize() Size
+shouldProcess(frame) bool
+init() bool
+unInit() bool
+process(frame) Result
}
class DetectionModelDescriptor_S {
+name
+inputSize
+order
+frameRateControl
}
class CUnifiedDetectionEngine {
+register_model(model) void
+start() void
+stop() void
}
IDetectionModel <.. CUnifiedDetectionEngine : "注册与调度"
DetectionModelDescriptor_S <.. CUnifiedDetectionEngine : "描述信息"
```

图表来源
- [Hi3516 ai_app 说明](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md)

章节来源
- [Hi3516 ai_app 说明](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md)

### 统计与监控：推理时间、内存使用率与准确率
- 课堂分析统计：
  - tvsdk_stats维护行为片段、告警与周期上报，记录注意力、纪律占比、聚集人数等指标。
  - 规则引擎输出runs/rows/evt/drop/retired/deny/stall/frz等运行统计。
- 模型池统计：
  - CModelPoolStat_S提供池内模型数量、驻留内存、加载失败计数等快照。
- 引擎统计：
  - CEngineStat_S汇总总线、特征总线、模型池与NPU忙闲百分比。

```mermaid
graph LR
Stats["tvsdk_stats"] --> Rules["规则引擎"]
Rules --> Report["周期上报/告警"]
Pool["CModelPoolStat_S"] --> Monitor["监控面板"]
Engine["CEngineStat_S"] --> Monitor
```

图表来源
- [课堂模型池实现](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp)
- [课堂模型池头文件](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h)

章节来源
- [课堂模型池实现](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp)
- [课堂模型池头文件](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.h)

## 依赖关系分析
- 组件耦合：
  - CAlgoStreamDeal依赖CAVHandler与多个算法实例（MD/OD/Face/HVF等）。
  - 统一检测层依赖IDetectionModel与CFramePreparer。
  - 推理后端依赖CModelOpt与RKNN运行时。
- 外部依赖：
  - 线程池thrdpool提供通用并发能力。
  - 平台MMZ与RKNN库提供内存与推理加速。
- 潜在循环依赖：
  - 通过接口抽象（IDetectionModel）与描述符（DetectionModelDescriptor_S）解耦引擎与模型实现。
  - 场景适配类与推理后端分离，避免直接耦合。

```mermaid
graph TB
StreamDeal["CAlgoStreamDeal"] --> Unified["统一检测层"]
Unified --> Models["IDetectionModel集合"]
Models --> RK["RK推理(CV/NLP)"]
RK --> ModelOpt["CModelOpt"]
StreamDeal --> ThrdPool["thrdpool"]
```

图表来源
- [Hi3516 流处理接口定义](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h)
- [RK CV推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp)
- [线程池接口定义](file://Hi3516/share/ipc_share/standard/thrdpool/thrdpool.h)

章节来源
- [Hi3516 流处理接口定义](file://Hi3516/hi3516_ipc/main_app/ai_app/interface/algo_stream_deal.h)
- [RK CV推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp)
- [线程池接口定义](file://Hi3516/share/ipc_share/standard/thrdpool/thrdpool.h)

## 性能与资源管理
- 推理时间：
  - 统一检测层对每个模型进行帧率控制与跳帧，避免过载。
  - 课堂分析中NPU忙闲百分比用于动态预算调整。
- 内存使用率：
  - 模型池在加载前进行预算判定，拒绝超预算加载。
  - 驱逐循环定期卸载空闲模型，降低驻留内存。
- 准确率统计：
  - 通过业务处理器（人流/密度）与告警状态机累计正确率与误报率。
  - 统计上报周期化，便于长期趋势分析。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 模型加载失败：
  - 检查文件路径与权限，确认二进制模型可读。
  - 查看加载失败冷却日志，避免频繁重试。
  - 核对内存分配与缓存刷新是否成功。
- 推理异常：
  - 检查输入尺寸与格式是否符合模型要求（NCHW/NHWC）。
  - 确认输入/输出张量内存分配与销毁逻辑正确。
- 调度阻塞：
  - 检查Worker线程是否被长时间占用，确认帧准备与模型执行耗时。
  - 查看线程池状态与任务队列长度，必要时扩容或降级。
- 统计缺失：
  - 确认统计上报器已初始化，周期心跳正常触发。
  - 检查告警状态机与业务处理器是否正确注册。

章节来源
- [课堂模型池实现](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp)
- [RK CV推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp)
- [RK NLP推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/NLPInferenceRK.cpp)

## 结论
该AI算法架构以RKNN为核心推理后端，结合统一检测层与模型池调度，实现了多算法、多平台的可扩展设计。通过接口抽象、编译期宏与场景适配，系统在保持行为稳定的同时具备良好的演进能力。统计与监控贯穿全链路，为性能优化与问题定位提供了坚实基础。

[本节为总结性内容，不直接分析具体文件]

## 附录：配置与扩展指南
- 推理引擎选择：
  - CV任务优先使用CCVInferenceRK，NLP任务使用CNLPInferenceRK。
  - 通过JSON配置文件指定模型路径、输入输出属性与预处理参数。
- 模型加载配置：
  - 在CModelOpt中设置对齐字节、分配类型与共享类型。
  - 确保MMZ缓存刷新在每次读入后执行。
- 算法接入步骤：
  - 实现IDetectionModel接口，填写DetectionModelDescriptor_S描述。
  - 在引擎start()之前调用register_model()注册模型。
  - 通过编译期宏控制LEGACY/NEW模式切换。
- 统计与上报：
  - 集成tvsdk_stats与规则引擎，输出行为统计与告警。
  - 周期采集引擎与模型池统计，上报至监控面板。

章节来源
- [Hi3516 ai_app 说明](file://Hi3516/hi3516_ipc/main_app/ai_app/README.md)
- [RK CV推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp)
- [RK NLP推理实现](file://Hi3516/share/ai_share/AiModules/Inference/RK/NLPInferenceRK.cpp)
- [Molchip 模型加载实现](file://Hi3516/share/ai_share/AiModules/Inference/Molchip/Common/ModelOpt/ModelOpt.cpp)
- [课堂模型池实现](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/compute/model_pool.cpp)