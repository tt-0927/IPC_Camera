# NPU神经网络处理

<cite>
**本文引用的文件**   
- [rknn_api.h](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h)
- [CVInferenceRK.cpp](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp)
- [ModelOptV1_0.cpp](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp)
- [rockit_ai.h](file://rv1126/rk_pipeline/ai/rockit_ai.h)
- [rockit_ai.c](file://rv1126/rk_pipeline/ai/rockit_ai.c)
</cite>

## 目录
1. [引言](#引言)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与内存优化](#性能与内存优化)
8. [常见问题排查](#常见问题排查)
9. [结论](#结论)
10. [附录](#附录)

## 引言
本技术文档面向RV1126平台的NPU（Neural Processing Unit）推理子系统，围绕RKNN API的使用、模型加载与推理流程、支持的AI模型格式、NPU内存管理机制、性能调优策略，以及与MPP的集成方案进行系统化说明。文档同时给出目标检测、人脸识别、姿态估计等常见算法在工程中的落地要点，并总结常见问题与排障方法。

## 项目结构
本项目在RV1126平台下包含以下关键路径：
- RKNN SDK头文件：定义NPU上下文、张量、输入输出、内存管理、查询与运行API
- 推理封装层：提供统一的模型初始化、参数校验、输入输出缓冲分配与推理调用
- 音频采集封装：通过rockit_ai模块对接RK MPP AI接口，完成音频采集与VQE/AED增强
- 示例模型与配置：包含多种已转换的.rknn模型及对应的JSON配置文件

```mermaid
graph TB
subgraph "应用层"
APP["业务应用"]
end
subgraph "推理封装层"
CVI["CCVInferenceRK<br/>统一推理封装"]
MO["CModelOpt<br/>模型操作封装"]
end
subgraph "RKNN运行时"
RKAPI["rknn_api.h<br/>NPU API定义"]
end
subgraph "媒体处理(MPP)"
ROCKITAI["rockit_ai.c/h<br/>AI采集封装"]
MPIAI["RK_MPI_AI_*<br/>底层AI/MPI接口"]
end
APP --> CVI
CVI --> MO
MO --> RKAPI
APP --> ROCKITAI
ROCKITAI --> MPIAI
```

图表来源
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)
- [CVInferenceRK.cpp:23-102](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L23-L102)
- [ModelOptV1_0.cpp:227-291](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L227-L291)
- [rockit_ai.h:29-153](file://rv1126/rk_pipeline/ai/rockit_ai.h#L29-L153)
- [rockit_ai.c:97-227](file://rv1126/rk_pipeline/ai/rockit_ai.c#L97-L227)

章节来源
- [rknn_api.h:1-755](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L1-L755)
- [CVInferenceRK.cpp:1-581](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L1-L581)
- [ModelOptV1_0.cpp:227-291](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L227-L291)
- [rockit_ai.h:1-153](file://rv1126/rk_pipeline/ai/rockit_ai.h#L1-L153)
- [rockit_ai.c:1-453](file://rv1126/rk_pipeline/ai/rockit_ai.c#L1-L453)

## 核心组件
- RKNN API（rknn_api.h）：定义NPU上下文、张量属性、输入输出结构体、内存对象、查询命令、运行与等待、结果获取、零拷贝内存创建与同步等能力
- 推理封装（CVInferenceRK.cpp）：解析模型配置、创建模型操作对象、初始化输入输出内存、设置数据格式与类型、执行推理与释放资源
- 模型操作（ModelOptV1_0.cpp）：封装模型加载、初始化、run()调用rknn_inputs_set/rknn_run/rknn_outputs_get的标准流程
- 音频采集封装（rockit_ai.c/h）：封装RK_MPI_AI_*接口，提供设备初始化、通道参数、VQE/AED使能、帧获取与释放、音量与声道模式控制

章节来源
- [rknn_api.h:104-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L104-L748)
- [CVInferenceRK.cpp:23-102](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L23-L102)
- [ModelOptV1_0.cpp:227-291](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L227-L291)
- [rockit_ai.h:29-153](file://rv1126/rk_pipeline/ai/rockit_ai.h#L29-L153)
- [rockit_ai.c:97-227](file://rv1126/rk_pipeline/ai/rockit_ai.c#L97-L227)

## 架构总览
下图展示从应用到NPU推理的端到端调用链，以及音频采集与MPP的集成点。

```mermaid
sequenceDiagram
participant App as "应用"
participant CVI as "CCVInferenceRK"
participant MO as "CModelOpt"
participant RK as "RKNN运行时(rknn_api.h)"
participant AI as "rockit_ai.c"
participant MPP as "RK_MPI_AI_*"
App->>CVI : init()/unInit()
CVI->>MO : 创建并初始化模型
MO->>RK : rknn_init()/query()
App->>CVI : setInputDatas()/inferenceInfe()
CVI->>MO : run(pInputs, pOutputs)
MO->>RK : rknn_inputs_set()
MO->>RK : rknn_run()
MO->>RK : rknn_outputs_get()
App->>AI : rockitAi_alloc()/get_frame()
AI->>MPP : RK_MPI_AI_GetFrame/SetVqeAttr/EnableVqe
AI-->>App : AUDIO_FRAME_S
```

图表来源
- [CVInferenceRK.cpp:23-102](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L23-L102)
- [ModelOptV1_0.cpp:227-291](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L227-L291)
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)
- [rockit_ai.c:97-227](file://rv1126/rk_pipeline/ai/rockit_ai.c#L97-L227)

## 详细组件分析

### RKNN API与推理流程
- 上下文与标志位：支持优先级、异步模式、性能收集、外部内存分配、权重共享、FENCE同步、GPU回退、SRAM启用与共享等
- 张量与格式：支持NCHW/NHWC/NC1HWC2，数据类型涵盖FP32/FP16/INT8/UINT8/INT16/UINT16/INT32/UINT32/INT64/BOOL/INT4
- 输入输出：rknn_input/rknn_output结构体，支持pass-through直传与自动转换；支持预分配输出缓冲
- 内存管理：rknn_create_mem/destroy_mem、rknn_set_io_mem、rknn_set_weight_mem/internal_mem、rknn_mem_sync
- 运行与查询：rknn_run/rknn_wait/rknn_outputs_get/rknn_query（含性能统计、内存大小、动态shape范围等）

```mermaid
flowchart TD
Start(["开始"]) --> Init["rknn_init()<br/>加载模型/创建上下文"]
Init --> Query["rknn_query()<br/>查询输入输出属性/内存大小"]
Query --> AllocIO["rknn_create_mem()<br/>申请输入输出缓冲"]
AllocIO --> SetIO["rknn_set_io_mem()<br/>绑定缓冲到张量"]
SetIO --> Run["rknn_run()<br/>执行推理"]
Run --> GetOut["rknn_outputs_get()<br/>获取结果"]
GetOut --> Sync["rknn_mem_sync()<br/>CPU/设备缓存一致性(可选)"]
Sync --> End(["结束"])
```

图表来源
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)

章节来源
- [rknn_api.h:23-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L23-L748)

### 推理封装层（CCVInferenceRK）
- 初始化流程：解析JSON配置（模型路径、预处理参数、推理框架信息），创建CModelOpt并初始化，获取输入输出属性，分配rknn_tensor_mem并绑定到NPU
- 输入数据处理：根据模型输入维度与stride，将图像数据拷贝至NPU缓冲；支持NHWC零拷贝场景下的宽度stride差异处理
- 输出处理：针对特定芯片（如rv1103/rv1106）开启INT8输出路径，否则使用FLOAT32输出
- 资源释放：销毁输入输出缓冲与模型对象

```mermaid
classDiagram
class CCVInferenceRK {
+init() bool
+unInit() bool
+checkModelConfig() bool
+checkModelPreConfig() bool
+checkModelInferConfig() bool
+checkModelProConfig() bool
+getSizeLimit(nIndex, width, height, channel) bool
+initParams() bool
+setInputDatas(pDataBuffer, inputIndex) void
+inferenceInfe(imgSize, inputIndex) bool
}
```

图表来源
- [CVInferenceRK.cpp:23-102](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L23-L102)
- [CVInferenceRK.cpp:436-518](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L436-L518)
- [CVInferenceRK.cpp:520-581](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L520-L581)

章节来源
- [CVInferenceRK.cpp:23-102](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L23-L102)
- [CVInferenceRK.cpp:436-518](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L436-L518)
- [CVInferenceRK.cpp:520-581](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L520-L581)

### 模型操作封装（CModelOpt）
- 标准推理流程：rknn_inputs_set -> rknn_run -> rknn_outputs_get
- 模型加载：从文件读取模型二进制，供上层初始化使用

```mermaid
sequenceDiagram
participant MO as "CModelOpt"
participant RK as "RKNN运行时"
MO->>RK : rknn_inputs_set(pInputs)
MO->>RK : rknn_run()
MO->>RK : rknn_outputs_get(pOutputs)
```

图表来源
- [ModelOptV1_0.cpp:227-291](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L227-L291)

章节来源
- [ModelOptV1_0.cpp:227-291](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L227-L291)

### 音频采集与MPP集成（rockit_ai）
- 设备初始化：设置声卡属性、采样率、位宽、声道数、队列长度，启用ACodec ADC与增益控制
- VQE/AED增强：根据配置填充AI_VQE_CONFIG_S与AI_VQE_MOD_ENABLE_S，设置工作采样率、帧长、通道布局，使能AEC/AGC/AINR等模块
- 帧获取与释放：通过RK_MPI_AI_GetFrame获取AUDIO_FRAME_S，并通过RK_MPI_MB_Handle2VirAddr获取虚拟地址；释放时调用RK_MPI_AI_ReleaseFrame
- 声道模式与音量：支持动态切换声道模式与音量调节

```mermaid
flowchart TD
AStart["rockitAi_init()"] --> SetAttr["设置AI设备属性/ACodec/增益"]
SetAttr --> EnableChn["启用AI通道/VQE/AED"]
EnableChn --> GetFrame["RK_MPI_AI_GetFrame()"]
GetFrame --> VirAddr["RK_MPI_MB_Handle2VirAddr()"]
VirAddr --> UseData["业务处理PCM数据"]
UseData --> Release["RK_MPI_AI_ReleaseFrame()"]
Release --> AEnd["rockitAi_uninit()"]
```

图表来源
- [rockit_ai.c:97-227](file://rv1126/rk_pipeline/ai/rockit_ai.c#L97-L227)
- [rockit_ai.c:285-336](file://rv1126/rk_pipeline/ai/rockit_ai.c#L285-L336)

章节来源
- [rockit_ai.h:29-153](file://rv1126/rk_pipeline/ai/rockit_ai.h#L29-L153)
- [rockit_ai.c:97-227](file://rv1126/rk_pipeline/ai/rockit_ai.c#L97-L227)
- [rockit_ai.c:285-336](file://rv1126/rk_pipeline/ai/rockit_ai.c#L285-L336)

## 依赖关系分析
- 推理封装层依赖RKNN API进行上下文管理、张量操作与内存分配
- 模型操作封装对RKNN API进行二次封装，简化run流程
- 音频采集封装依赖RK_MPI_AI_*接口，与MPP系统紧密耦合
- 业务应用通过CCVInferenceRK与rockit_ai两个抽象层分别接入NPU推理与音频采集

```mermaid
graph LR
APP["业务应用"] --> CVI["CCVInferenceRK"]
CVI --> RKAPI["rknn_api.h"]
CVI --> MO["CModelOpt"]
APP --> ROCKITAI["rockit_ai.c/h"]
ROCKITAI --> MPI["RK_MPI_AI_*"]
```

图表来源
- [CVInferenceRK.cpp:23-102](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L23-L102)
- [ModelOptV1_0.cpp:227-291](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L227-L291)
- [rockit_ai.c:97-227](file://rv1126/rk_pipeline/ai/rockit_ai.c#L97-L227)

章节来源
- [CVInferenceRK.cpp:23-102](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L23-L102)
- [ModelOptV1_0.cpp:227-291](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L227-L291)
- [rockit_ai.c:97-227](file://rv1126/rk_pipeline/ai/rockit_ai.c#L97-L227)

## 性能与内存优化
- 批处理与多核
  - 可通过rknn_set_batch_core_num设置批处理核心数量
  - 在多核设备上可使用rknn_set_core_mask指定NPU核心掩码（当前代码注释指出仅RK3588支持）
- 异步与性能采集
  - 初始化时设置RKNN_FLAG_ASYNC_MASK可提升单线程帧率（以不获取当前帧结果为代价）
  - 设置RKNN_FLAG_COLLECT_PERF_MASK可启用性能统计，便于定位瓶颈
- 内存优化
  - 使用RKNN_FLAG_MEM_ALLOC_OUTSIDE或RKNN_FLAG_INTERNAL_ALLOC_OUTSIDE将权重/内部缓冲置于外部内存
  - 使用rknn_set_io_mem绑定预分配缓冲，减少拷贝
  - 使用rknn_mem_sync在CPU与设备间同步缓存，保证一致性
- 数据格式与量化
  - 输入优先使用NHWC以适配零拷贝路径；必要时使用NCHW避免转换
  - 针对特定芯片（如rv1103/rv1106）可启用INT8输出路径以降低带宽与内存占用

章节来源
- [rknn_api.h:23-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L23-L748)
- [CVInferenceRK.cpp:436-518](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L436-L518)

## 常见问题排查
- 模型加载失败
  - 检查模型文件路径与权限，确认二进制完整
  - 核对驱动与SDK版本匹配，避免设备不兼容错误码
- 推理精度问题
  - 确认输入数据格式与尺寸与模型一致（NCHW/NHWC、stride、均值方差归一化）
  - 针对INT8模型，确保量化参数正确，必要时切换到FLOAT32输出验证
- 内存不足
  - 使用rknn_query(RKNN_QUERY_MEM_SIZE)查看权重与内部内存需求
  - 启用外部内存分配与零拷贝，减少重复分配
  - 合理设置批处理核心数与异步模式，降低峰值内存
- 音频采集异常
  - 检查ACodec ADC开关与增益配置
  - 确认VQE/AED参数合法（如间隔时间仅支持10ms或16ms）
  - 确保通道模式与声道布局与硬件一致

章节来源
- [ModelOptV1_0.cpp:267-291](file://rv1126/share/ai_share/AiScenario/Inference/RK/Common/ModelOpt/ModelOptV1_0.cpp#L267-L291)
- [CVInferenceRK.cpp:520-581](file://rv1126/share/ai_share/AiModules/Inference/RK/CVInferenceRK.cpp#L520-L581)
- [rockit_ai.c:166-201](file://rv1126/rk_pipeline/ai/rockit_ai.c#L166-L201)

## 结论
本仓库在RV1126平台上提供了完整的NPU推理与音频采集能力：通过RKNN API实现模型加载、推理执行与结果获取；通过CCVInferenceRK与CModelOpt封装简化了推理流程；通过rockit_ai对接MPP AI接口完成音频采集与增强。结合批处理、异步模式、外部内存与零拷贝等技术，可在有限资源下实现高效稳定的AI视频分析流水线。

## 附录
- 支持的AI模型格式
  - RKNN模型：直接由rknn_init加载
  - ONNX/TFLite模型：需先转换为.rknn再部署（仓库中提供大量.rknn模型与对应JSON配置）
- 常见算法示例
  - 目标检测：YOLO系列.rknn模型与JSON配置
  - 人脸识别：FaceDetect/FaceEvaluate/FaceExpression.rknn模型
  - 姿态估计：相关.rknn模型可按相同流程加载与推理