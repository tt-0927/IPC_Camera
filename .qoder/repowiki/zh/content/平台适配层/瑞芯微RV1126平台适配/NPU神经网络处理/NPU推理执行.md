# NPU推理执行

<cite>
**本文引用的文件**   
- [ModelOptV1_0.cpp](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp)
- [CVInferenceRK_V1_0.cpp](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp)
- [rknn_api.h](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h)
- [yolov5.h](file://rv1126/rk_pipeline/include/rknn/yolov5.h)
- [postprocess.h](file://rv1126/rk_pipeline/include/rknn/postprocess.h)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与内存优化](#性能与内存优化)
8. [多线程推理指南](#多线程推理指南)
9. [常见问题排查](#常见问题排查)
10. [结论](#结论)

## 简介
本文件面向RV1126平台的NPU推理，围绕RKNN API的模型加载、输入数据准备、推理执行与结果获取流程进行系统化说明；并结合仓库中的实现，解释NPU内存管理机制（权重/内部/IO缓冲）、零拷贝与外部内存分配、以及性能采集与监控方法。同时给出在现有代码基础上扩展多线程推理的建议方案，并总结常见问题的定位与优化策略。

## 项目结构
本项目中与NPU推理相关的核心代码位于：
- rk_pipeline/3rdparty/rknpu2/include/rknn_api.h：RKNN C API定义，包含上下文管理、张量属性、内存接口、性能查询等。
- share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp：封装了模型初始化、IO属性查询、run调用与输出释放等通用流程。
- share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp：面向CV场景的推理封装，负责输入尺寸校验、参数初始化与推理前置检查。
- rk_pipeline/include/rknn/yolov5.h、postprocess.h：YOLOv5示例的结构体与后处理接口定义。

```mermaid
graph TB
subgraph "应用层"
CV["CVInferenceRK_V1_0<br/>CV推理封装"]
YOLO["YOLOv5示例<br/>yolov5.h / postprocess.h"]
end
subgraph "模型操作层"
MO["CModelOpt<br/>ModelOptV1_0.cpp"]
end
subgraph "RKNN SDK"
API["rknn_api.h<br/>API/类型/内存接口"]
end
CV --> MO
YOLO --> MO
MO --> API
```

**图表来源** 
- [CVInferenceRK_V1_0.cpp:23-62](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp#L23-L62)
- [ModelOptV1_0.cpp:33-173](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L33-L173)
- [rknn_api.h:440-597](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L597)
- [yolov5.h:32-57](file://rv1126/rk_pipeline/include/rknn/yolov5.h#L32-L57)
- [postprocess.h:16-38](file://rv1126/rk_pipeline/include/rknn/postprocess.h#L16-L38)

**章节来源**
- [CVInferenceRK_V1_0.cpp:23-62](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp#L23-L62)
- [ModelOptV1_0.cpp:33-173](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L33-L173)
- [rknn_api.h:440-597](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L597)
- [yolov5.h:32-57](file://rv1126/rk_pipeline/include/rknn/yolov5.h#L32-L57)
- [postprocess.h:16-38](file://rv1126/rk_pipeline/include/rknn/postprocess.h#L16-L38)

## 核心组件
- RKNN API（rknn_api.h）
  - 上下文与生命周期：rknn_init/rknn_destroy/rknn_query
  - IO设置与执行：rknn_inputs_set/rknn_run/rknn_outputs_get/rknn_outputs_release
  - 内存管理：rknn_create_mem/rknn_destroy_mem/rknn_set_io_mem/rknn_set_weight_mem/rknn_set_internal_mem/rknn_mem_sync
  - 性能采集：RKNN_FLAG_COLLECT_PERF_MASK + RKNN_QUERY_PERF_DETAIL/RKNN_QUERY_PERF_RUN
- 模型操作封装（ModelOptV1_0.cpp）
  - init：加载模型、查询SDK版本、查询IO数量与属性
  - run：设置输入、执行推理、获取输出
  - releaseOutputs：释放输出缓冲区
- CV推理封装（CVInferenceRK_V1_0.cpp）
  - init/unInit：创建/销毁模型对象与IO数组
  - initParams：初始化rknn_input/rknn_output结构体，设置数据类型、格式、是否float输出
  - inferenceInfe：输入图像尺寸/通道一致性校验
- YOLOv5示例（yolov5.h/postprocess.h）
  - rknn_app_context_t：封装rknn上下文、IO数量、输入输出属性、权重/内部内存指针等
  - post_process：目标检测后处理接口

**章节来源**
- [rknn_api.h:440-597](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L597)
- [ModelOptV1_0.cpp:33-173](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L33-L173)
- [ModelOptV1_0.cpp:227-265](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L227-L265)
- [CVInferenceRK_V1_0.cpp:23-62](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp#L23-L62)
- [CVInferenceRK_V1_0.cpp:118-177](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp#L118-L177)
- [CVInferenceRK_V1_0.cpp:179-231](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp#L179-L231)
- [yolov5.h:32-57](file://rv1126/rk_pipeline/include/rknn/yolov5.h#L32-L57)
- [postprocess.h:16-38](file://rv1126/rk_pipeline/include/rknn/postprocess.h#L16-L38)

## 架构总览
下图展示了从应用到RKNN驱动的完整调用链，包括模型加载、输入准备、推理执行与结果获取。

```mermaid
sequenceDiagram
participant App as "应用(CV/YOLO)"
participant Model as "CModelOpt"
participant RKNN as "RKNN API"
App->>Model : init()
Model->>RKNN : rknn_init(模型路径/二进制)
Model->>RKNN : rknn_query(IN_OUT_NUM)
Model->>RKNN : rknn_query(INPUT_ATTR/OUTPUT_ATTR)
App->>Model : run(inputs, outputs)
Model->>RKNN : rknn_inputs_set(inputs)
Model->>RKNN : rknn_run()
Model->>RKNN : rknn_outputs_get(outputs)
App->>Model : releaseOutputs(outputs)
Model->>RKNN : rknn_outputs_release(outputs)
```

**图表来源**
- [ModelOptV1_0.cpp:33-173](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L33-L173)
- [ModelOptV1_0.cpp:227-265](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L227-L265)
- [rknn_api.h:440-597](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L597)

## 详细组件分析

### 模型加载与初始化（CModelOpt）
- 初始化流程
  - 通过rknn_init加载模型（支持直接传入模型路径或二进制数据）
  - 使用rknn_query获取SDK版本、IO数量、输入输出张量属性
- 资源清理
  - unInit中调用rknn_destroy释放上下文

关键点
- 若使用二进制模型，需先loadModel读取文件内容再传给rknn_init
- 建议开启性能采集标志以获取详细耗时信息

**章节来源**
- [ModelOptV1_0.cpp:33-173](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L33-L173)
- [ModelOptV1_0.cpp:267-322](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L267-L322)

### 推理执行流程（CModelOpt::run）
- 步骤
  - 校验已初始化且输入输出数量匹配
  - rknn_inputs_set设置输入
  - rknn_run执行推理
  - rknn_outputs_get获取输出
- 输出释放
  - 通过releaseOutputs调用rknn_outputs_release释放由API分配的缓冲区

注意
- 当rknn_output.is_prealloc为FALSE时，rknn_outputs_release会释放buf指针

**章节来源**
- [ModelOptV1_0.cpp:227-265](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L227-L265)

### CV推理封装（CCVInferenceRK）
- init/unInit
  - 创建/销毁CModelOpt实例与rknn_input/rknn_output数组
- initParams
  - 为每个输入设置index/type/fmt/size/pass_through
  - 为每个输出设置want_float=1以获得浮点输出
- inferenceInfe
  - 校验模型限制尺寸与通道数，确保输入图像满足要求

典型用法
- 根据输入图像的宽高和通道数，调整预处理逻辑以满足模型期望

**章节来源**
- [CVInferenceRK_V1_0.cpp:23-62](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp#L23-L62)
- [CVInferenceRK_V1_0.cpp:118-177](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp#L118-L177)
- [CVInferenceRK_V1_0.cpp:179-231](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp#L179-L231)

### YOLOv5示例结构
- rknn_app_context_t
  - 封装rknn_context、IO数量、输入输出属性、权重/内部内存指针等
- postprocess.h
  - 定义检测结果结构体与后处理函数post_process

用途
- 作为端到端示例，展示如何结合RKNN API完成检测任务的后处理

**章节来源**
- [yolov5.h:32-57](file://rv1126/rk_pipeline/include/rknn/yolov5.h#L32-L57)
- [postprocess.h:16-38](file://rv1126/rk_pipeline/include/rknn/postprocess.h#L16-L38)

## 依赖关系分析
- CVInferenceRK依赖CModelOpt进行模型加载与推理
- CModelOpt直接调用RKNN API完成底层交互
- YOLOv5示例基于rknn_app_context_t组织上下文，并使用postprocess进行结果解析

```mermaid
classDiagram
class CCVInferenceRK {
+init()
+unInit()
+initParams()
+inferenceInfe()
}
class CModelOpt {
+init()
+unInit()
+run()
+releaseOutputs()
}
class RKNN_API {
+rknn_init()
+rknn_query()
+rknn_inputs_set()
+rknn_run()
+rknn_outputs_get()
+rknn_outputs_release()
+rknn_create_mem()
+rknn_set_io_mem()
+rknn_set_weight_mem()
+rknn_set_internal_mem()
+rknn_mem_sync()
}
class YOLOv5Ctx {
+rknn_context
+io_num
+input_attrs
+output_attrs
+net_mem
}
CCVInferenceRK --> CModelOpt : "使用"
CModelOpt --> RKNN_API : "调用"
YOLOv5Ctx --> RKNN_API : "使用"
```

**图表来源**
- [CVInferenceRK_V1_0.cpp:23-62](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp#L23-L62)
- [ModelOptV1_0.cpp:33-173](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L33-L173)
- [rknn_api.h:440-597](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L597)
- [yolov5.h:32-57](file://rv1126/rk_pipeline/include/rknn/yolov5.h#L32-L57)

**章节来源**
- [CVInferenceRK_V1_0.cpp:23-62](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp#L23-L62)
- [ModelOptV1_0.cpp:33-173](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L33-L173)
- [rknn_api.h:440-597](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L597)
- [yolov5.h:32-57](file://rv1126/rk_pipeline/include/rknn/yolov5.h#L32-L57)

## 性能与内存优化

### 性能采集与分析
- 启用性能采集
  - 在rknn_init时设置RKNN_FLAG_COLLECT_PERF_MASK
- 查询性能
  - RKNN_QUERY_PERF_DETAIL：获取详细算子耗时字符串
  - RKNN_QUERY_PERF_RUN：获取单次推理耗时（微秒）

建议
- 仅在调试阶段开启性能采集，避免影响帧率
- 将性能统计与日志系统结合，便于长期跟踪

**章节来源**
- [rknn_api.h:42-45](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L42-L45)
- [rknn_api.h:118-123](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L118-L123)
- [rknn_api.h:300-312](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L300-L312)

### NPU内存管理机制
- 内存类型
  - 权重内存：rknn_set_weight_mem
  - 内部激活内存：rknn_set_internal_mem
  - IO内存：rknn_set_io_mem
- 内存分配方式
  - 内部分配：rknn_create_mem
  - 外部分配（零拷贝）：rknn_create_mem_from_phys / rknn_create_mem_from_fd / rknn_create_mem_from_mb_blk
- 内存同步
  - rknn_mem_sync：CPU与设备间缓存一致性同步（TO/FROM/BIDIRECTIONAL）

优化策略
- 优先使用外部内存（DMA buf/MB blk）减少拷贝
- 复用IO缓冲区，避免频繁分配释放
- 合理设置pass_through与fmt/type以减少驱动内转换开销

**章节来源**
- [rknn_api.h:600-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L600-L748)

### 输入输出缓冲区管理
- rknn_input
  - index/buf/size/type/fmt/pass_through
  - pass_through=TRUE时，数据直接透传到模型输入节点，不做格式/类型转换
- rknn_output
  - want_float：是否将量化输出转换为float
  - is_prealloc：是否预分配buf
  - rknn_outputs_release会根据is_prealloc决定是否释放buf

实践建议
- 对高频推理场景，预分配输出缓冲区并设置is_prealloc=TRUE
- 对于需要CPU二次处理的输出，确保在访问前执行rknn_mem_sync(RKNN_MEMORY_SYNC_FROM_DEVICE)

**章节来源**
- [rknn_api.h:377-409](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L377-L409)
- [rknn_api.h:737-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L737-L748)

## 多线程推理指南
虽然仓库未提供现成的线程池实现，但可基于RKNN API特性进行扩展：

- 多上下文并行
  - 每个线程维护独立的rknn_context，避免锁竞争
  - 可通过rknn_dup_context复制上下文以共享权重内存（配合RKNN_FLAG_SHARE_WEIGHT_MEM）
- 异步模式
  - 单线程可用RKNN_FLAG_ASYNC_MASK提升吞吐，但当前帧结果可能滞后
  - 多线程无需开启该标志
- 任务调度与负载均衡
  - 使用线程池分发推理任务，按模型大小与复杂度均衡负载
  - 控制并发度，避免超过NPU核心数导致争用

参考流程

```mermaid
flowchart TD
Start(["开始"]) --> CreatePool["创建线程池(固定大小)"]
CreatePool --> Submit["提交推理任务(图像预处理+输入准备)"]
Submit --> Run{"是否有空闲上下文?"}
Run --> |是| Exec["rknn_inputs_set -> rknn_run -> rknn_outputs_get"]
Run --> |否| Wait["等待队列/限流"]
Exec --> Post["后处理/结果消费"]
Post --> Release["释放输出/同步缓存"]
Release --> Next["下一个任务"]
Wait --> Submit
```

注意事项
- 避免跨线程共享同一rknn_context
- 合理使用RKNN_FLAG_ASYNC_MASK仅用于单线程高吞吐场景
- 使用rknn_set_core_mask（如平台支持）绑定特定NPU核心

[本节为概念性指导，不直接分析具体源码文件]

## 常见问题排查

- 内存不足
  - 现象：rknn_create_mem/rknn_set_io_mem失败
  - 排查：检查外部内存是否足够；确认是否重复分配未释放；评估权重/内部内存占用
  - 解决：复用IO缓冲；使用外部内存；关闭不必要的性能采集

- 推理精度下降
  - 现象：量化模型输出异常
  - 排查：确认want_float设置；检查输入数据归一化/缩放；核对pass_through与fmt/type
  - 解决：保持与训练一致的预处理；必要时关闭pass_through让驱动自动转换

- 性能瓶颈
  - 现象：帧率低、延迟高
  - 排查：开启性能采集，查看热点算子；检查是否存在大量CPU-GPU拷贝
  - 解决：使用零拷贝；减少格式/类型转换；调优线程并发度

- 输入尺寸不匹配
  - 现象：推理失败或结果异常
  - 排查：对比模型输入属性dims与fmt；检查CVInferenceRK的尺寸校验逻辑
  - 解决：在预处理阶段裁剪/缩放至模型期望尺寸

**章节来源**
- [CVInferenceRK_V1_0.cpp:179-231](file://rv1126/share/ai_share/AiScenario/Inference/RK/CV/CVInferenceRK_V1_0.cpp#L179-L231)
- [rknn_api.h:600-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L600-L748)

## 结论
通过对仓库中RKNN API与模型封装的分析，我们明确了RV1126平台上NPU推理的标准流程与关键优化点：
- 使用CModelOpt统一封装模型生命周期与推理调用，降低上层复杂度
- 借助RKNN API的零拷贝与外部内存机制，显著降低数据搬运开销
- 通过性能采集接口定位热点，结合线程池与多上下文策略提升吞吐
- 严格遵循输入输出属性与格式约定，保证推理稳定性与精度

在实际工程中，建议：
- 将CVInferenceRK与CModelOpt作为基础推理框架，按需扩展不同模型适配层
- 引入统一的内存池与任务队列，实现稳定高效的批量推理
- 在生产环境关闭性能采集，仅在调试阶段开启

[本节为总结性内容，不直接分析具体源码文件]