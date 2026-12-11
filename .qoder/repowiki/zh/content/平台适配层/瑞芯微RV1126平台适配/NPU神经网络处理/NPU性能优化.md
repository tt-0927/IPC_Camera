# NPU性能优化

<cite>
**本文引用的文件**   
- [rknn_api.h](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h)
- [CixModelOpt.cpp](file://rv1126/share/ai_share/AiModules/Inference/Cix/Common/ModelOpt/CixModelOpt.cpp)
- [classroom_config.h](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/conf/classroom_config.h)
- [visionText_analysis.cpp](file://rv1126/rv1126b_ipc/main_app/ai_app/analysis_mode/visionText_analysis/visionText_analysis.cpp)
- [postprocess.cc](file://rv1126/rk_pipeline/example/luckfox_pico_rtsp_yolov5/src/postprocess.cc)
- [stream_video.cpp](file://rv1126/rv1126b_ipc/main_app/av/video/stream/stream_video.cpp)
</cite>

## 目录
1. [引言](#引言)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能考量](#性能考量)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录](#附录)

## 引言
本技术文档面向RV1126平台的NPU性能优化，围绕以下目标展开：
- 提升NPU利用率：批处理大小调整、流水线并行与多核利用策略。
- 模型优化方法：算子融合、内存布局优化与计算图优化。
- 实时视频分析调优：帧率控制、延迟优化与资源竞争避免。
- 性能分析与调试：CPU/NPU利用率监控、内存使用分析与瓶颈定位。
- 案例研究：不同场景下的优化效果与最佳实践。
- 常见问题：内存碎片化、缓存未命中与硬件资源冲突的解决方案。

## 项目结构
本项目在RV1126平台下包含推理运行时（RKNN）、AI应用管线与示例工程：
- RKNN API层：提供上下文管理、输入输出张量、异步执行、性能采集、内存管理与多核调度等能力。
- AI推理封装：对RKNN进行作业创建、输入加载、推理执行与结果获取的统一封装。
- 业务管线：视频流初始化、ISP共享服务、编码与AI后处理。
- 示例工程：YOLOv5后处理与量化反量化流程参考实现。

```mermaid
graph TB
subgraph "应用层"
APP["AI应用<br/>检测/分析/跟踪"]
end
subgraph "推理封装层"
INFER["推理封装<br/>作业创建/输入加载/推理/结果获取"]
end
subgraph "运行时层"
RKNN["RKNN API<br/>上下文/张量/异步/性能/内存/多核"]
end
subgraph "系统层"
MPP["媒体管线<br/>VI/VENC/VPSS/RGA"]
OS["操作系统内核<br/>驱动/内存/同步"]
end
APP --> INFER
INFER --> RKNN
APP --> MPP
MPP --> OS
RKNN --> OS
```

图表来源
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)
- [CixModelOpt.cpp:200-240](file://rv1126/share/ai_share/AiModules/Inference/Cix/Common/ModelOpt/CixModelOpt.cpp#L200-L240)
- [stream_video.cpp:123-147](file://rv1126/rv1126b_ipc/main_app/av/video/stream/stream_video.cpp#L123-L147)

章节来源
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)
- [CixModelOpt.cpp:200-240](file://rv1126/share/ai_share/AiModules/Inference/Cix/Common/ModelOpt/CixModelOpt.cpp#L200-L240)
- [stream_video.cpp:123-147](file://rv1126/rv1126b_ipc/main_app/av/video/stream/stream_video.cpp#L123-L147)

## 核心组件
- RKNN API接口：定义上下文、张量属性、查询命令、异步标志、性能采集、内存分配与同步、多核掩码等关键能力。
- 推理封装模块：统一创建作业、加载输入张量、执行推理、获取输出并处理错误。
- 视频流与ISP：初始化共享ISP服务，统一管理图像配置，减少重复初始化开销。
- 后处理示例：YOLOv5量化结果解码、阈值过滤与坐标还原，体现INT8推理路径的数据流转。

章节来源
- [rknn_api.h:23-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L23-L748)
- [CixModelOpt.cpp:200-240](file://rv1126/share/ai_share/AiModules/Inference/Cix/Common/ModelOpt/CixModelOpt.cpp#L200-L240)
- [stream_video.cpp:123-147](file://rv1126/rv1126b_ipc/main_app/av/video/stream/stream_video.cpp#L123-L147)
- [postprocess.cc:232-264](file://rv1126/rk_pipeline/example/luckfox_pico_rtsp_yolov5/src/postprocess.cc#L232-L264)

## 架构总览
下图展示从视频采集到NPU推理再到后处理的端到端数据流，强调零拷贝与异步执行的关键点。

```mermaid
sequenceDiagram
participant VI as "视频输入(VI)"
participant VPSS as "视频预处理(VPSS/RGA)"
participant CPU as "CPU(预处理/后处理)"
participant NPU as "NPU(RKNN)"
participant ENC as "编码器(VENC)"
VI->>VPSS : 原始帧(NV12/YUV)
VPSS->>CPU : 可选裁剪/缩放(BGR/RGB)
CPU->>NPU : 设置输入/提交推理(rknn_inputs_set/rknn_run)
NPU-->>CPU : 异步返回(rknn_outputs_get)
CPU->>ENC : 后处理+编码
ENC-->>CPU : 码流输出
```

图表来源
- [rknn_api.h:494-581](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L494-L581)
- [CixModelOpt.cpp:200-240](file://rv1126/share/ai_share/AiModules/Inference/Cix/Common/ModelOpt/CixModelOpt.cpp#L200-L240)
- [stream_video.cpp:123-147](file://rv1126/rv1126b_ipc/main_app/av/video/stream/stream_video.cpp#L123-L147)

## 详细组件分析

### RKNN API与NPU利用率优化
- 异步执行与帧率提升：启用异步模式可在单线程中提高帧率，但当前帧结果可能为上一帧；多线程模式下无需开启。
- 性能采集：开启性能采集可获取详细性能报告，但会降低帧率，适合离线分析。
- 多核利用：支持设置NPU核心掩码与批量核心数，以充分利用多核算力。
- 内存管理：支持外部内存分配、SRAM分配、权重/内部内存设置、IO缓冲复用与内存同步，降低拷贝与碎片化。

```mermaid
flowchart TD
Start(["初始化RKNN"]) --> Flags["选择运行标志<br/>异步/性能采集/外部内存/SRAM"]
Flags --> CoreMask["设置NPU核心掩码/批量核心数"]
CoreMask --> MemAlloc["分配/复用输入输出内存"]
MemAlloc --> Run["提交推理(rknn_run)"]
Run --> GetOut["获取输出(rknn_outputs_get)"]
GetOut --> PerfQuery{"是否采集性能?"}
PerfQuery --> |是| QueryPerf["查询性能详情/运行时间"]
PerfQuery --> |否| End(["结束/下一帧"])
QueryPerf --> End
```

图表来源
- [rknn_api.h:35-75](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L35-L75)
- [rknn_api.h:114-148](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L114-L148)
- [rknn_api.h:221-232](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L221-L232)
- [rknn_api.h:509-539](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L509-L539)
- [rknn_api.h:600-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L600-L748)

章节来源
- [rknn_api.h:35-75](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L35-L75)
- [rknn_api.h:114-148](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L114-L148)
- [rknn_api.h:221-232](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L221-L232)
- [rknn_api.h:509-539](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L509-L539)
- [rknn_api.h:600-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L600-L748)

### 推理封装与作业管理
- 作业创建：通过作业配置指定分区ID、QoS等级与内存区域，创建推理作业。
- 输入加载：遍历输入张量，校验非空并加载至作业。
- 错误处理：捕获创建与加载失败信息，打印错误消息并回退。

```mermaid
flowchart TD
A["开始推理"] --> B["构建作业配置<br/>分区/QoS/内存区域"]
B --> C["创建推理作业"]
C --> D{"创建成功?"}
D --> |否| E["记录错误并返回"]
D --> |是| F["遍历输入张量"]
F --> G["校验非空并加载输入"]
G --> H{"加载成功?"}
H --> |否| I["记录错误并返回"]
H --> |是| J["执行推理/获取输出"]
```

图表来源
- [CixModelOpt.cpp:200-240](file://rv1126/share/ai_share/AiModules/Inference/Cix/Common/ModelOpt/CixModelOpt.cpp#L200-L240)

章节来源
- [CixModelOpt.cpp:200-240](file://rv1126/share/ai_share/AiModules/Inference/Cix/Common/ModelOpt/CixModelOpt.cpp#L200-L240)

### 流水线并行与交错提交
- 主闸控制：通过主开关控制“提交/等待”拆分行为，确保整体协议一致性。
- 提前提交与交错：人脸检测提前到跟踪后、姿态前；姿态/手机复核交替提交，减少等待时间。
- 每拍分散特征提取：按人数分拍取特征，降低单次负载峰值。
- 预热规则：在NPU等待期进行规则层收尾，隐藏部分CPU侧开销。

```mermaid
flowchart TD
S["开始一帧处理"] --> MainGate{"主闸开启?"}
MainGate --> |否| Seq["串行submitAndWait"]
MainGate --> |是| FaceEarly["人脸检测提前提交"]
FaceEarly --> PosePhone["姿态/手机复核交替提交"]
PosePhone --> FeatPerBeat["每拍分散取特征"]
FeatPerBeat --> Preheat["NPU等待期预热规则层"]
Preheat --> Wait["等待结果/合并输出"]
Seq --> Wait
```

图表来源
- [classroom_config.h:447-463](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/conf/classroom_config.h#L447-L463)

章节来源
- [classroom_config.h:447-463](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/conf/classroom_config.h#L447-L463)

### 视频流与ISP共享服务
- ISP共享服务注册：在AIQ就绪后注册共享ISP服务，后续所有图像配置由统一事务下发，减少重复初始化与资源竞争。
- 错误回退：若注册失败，需正确释放借用的RK AIQ上下文与相关资源。

```mermaid
flowchart TD
Init["初始化视频模块"] --> ISPReg["注册共享ISP服务"]
ISPReg --> Check{"注册成功?"}
Check --> |否| Deinit["释放RK AIQ上下文/相关资源"]
Check --> |是| StreamInit["初始化流/编码"]
```

图表来源
- [stream_video.cpp:123-147](file://rv1126/rv1126b_ipc/main_app/av/video/stream/stream_video.cpp#L123-L147)

章节来源
- [stream_video.cpp:123-147](file://rv1126/rv1126b_ipc/main_app/av/video/stream/stream_video.cpp#L123-L147)

### 后处理与量化路径
- INT8推理路径：后处理中对量化数据进行阈值比较、类别选择与置信度计算，并进行反量化到浮点。
- 尺寸与网格：根据网格尺寸与步长解析检测结果，过滤低置信度框。

```mermaid
flowchart TD
In["NPU输出(INT8)"] --> Scan["遍历网格/候选框"]
Scan --> MaxClass["选择最大类别概率"]
MaxClass --> Thresh{"超过阈值?"}
Thresh --> |否| Next["下一个候选"]
Thresh --> |是| Dequant["反量化到浮点"]
Dequant --> Collect["收集框/类别/分数"]
Collect --> Next
```

图表来源
- [postprocess.cc:232-264](file://rv1126/rk_pipeline/example/luckfox_pico_rtsp_yolov5/src/postprocess.cc#L232-L264)

章节来源
- [postprocess.cc:232-264](file://rv1126/rk_pipeline/example/luckfox_pico_rtsp_yolov5/src/postprocess.cc#L232-L264)

### 实时视频分析的CPU回退路径
- 当RGA生成全帧失败时，从原始NV12数据重新转换，保证鲁棒性。
- 先尝试从Desframe裁剪缩放再颜色转换，失败则回退到NV12路径。

```mermaid
flowchart TD
Start["读取帧"] --> RGAPath["RGA生成Desframe"]
RGAPath --> TryCrop{"裁剪/缩放/颜色转换成功?"}
TryCrop --> |是| UseDes["使用Desframe继续处理"]
TryCrop --> |否| NV12Fallback["从NV12重新转换"]
NV12Fallback --> Continue["继续后处理"]
UseDes --> Continue
```

图表来源
- [visionText_analysis.cpp:1239-1261](file://rv1126/rv1126b_ipc/main_app/ai_app/analysis_mode/visionText_analysis/visionText_analysis.cpp#L1239-L1261)

章节来源
- [visionText_analysis.cpp:1239-1261](file://rv1126/rv1126b_ipc/main_app/ai_app/analysis_mode/visionText_analysis/visionText_analysis.cpp#L1239-L1261)

## 依赖关系分析
- RKNN API作为底层运行时，被推理封装模块调用，提供上下文、张量、异步、性能与内存管理能力。
- 业务应用依赖推理封装与视频管线，形成“应用→封装→运行时→系统”的分层依赖。
- 示例工程的后处理代码展示了量化数据的解码与反量化逻辑，与RKNN的INT8推理路径一致。

```mermaid
graph LR
APP["AI应用"] --> INF["推理封装"]
INF --> RKNN["RKNN API"]
APP --> PIPE["视频管线(VI/VPSS/VENC)"]
PIPE --> SYS["系统内核/驱动"]
RKNN --> SYS
```

图表来源
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)
- [CixModelOpt.cpp:200-240](file://rv1126/share/ai_share/AiModules/Inference/Cix/Common/ModelOpt/CixModelOpt.cpp#L200-L240)
- [stream_video.cpp:123-147](file://rv1126/rv1126b_ipc/main_app/av/video/stream/stream_video.cpp#L123-L147)

章节来源
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)
- [CixModelOpt.cpp:200-240](file://rv1126/share/ai_share/AiModules/Inference/Cix/Common/ModelOpt/CixModelOpt.cpp#L200-L240)
- [stream_video.cpp:123-147](file://rv1126/rv1126b_ipc/main_app/av/video/stream/stream_video.cpp#L123-L147)

## 性能考量
- 批处理大小调整：结合RKNN的多核掩码与批量核心数设置，平衡吞吐与时延；在多路检测场景中，适当增大批大小以提升NPU利用率。
- 流水线并行：采用“提前提交+交错提交+每拍分散特征”的组合策略，隐藏NPU等待期的CPU开销，提升整体吞吐。
- 多核利用：合理设置NPU核心掩码，避免单核过载；在多任务并发时，将不同任务分配到不同核心以降低争用。
- 内存布局优化：优先使用NC1HWC2或NHWC等NPU友好格式，减少格式转换；复用输入输出缓冲区，降低分配与拷贝开销。
- 计算图优化：在模型侧启用算子融合（如卷积+BN），减少中间缓冲与访存；在后处理侧尽量向量化与SIMD优化。
- 帧率控制：在单线程场景谨慎开启异步模式；在多线程场景保持同步获取，避免帧序错乱。
- 资源竞争避免：统一ISP配置事务，避免重复初始化；在视频管线与AI推理之间建立背压机制，防止队列堆积。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 内存碎片化：
  - 使用外部内存分配与IO缓冲复用，减少频繁malloc/free。
  - 通过RKNN内存查询接口检查权重与内部内存占用，评估碎片风险。
- 缓存未命中：
  - 使用NPU友好数据格式（NC1HWC2/NHWC）以减少转换。
  - 在后处理中尽量顺序访问数据，避免随机访问导致的缓存抖动。
- 硬件资源冲突：
  - 统一ISP服务注册与配置，避免重复初始化导致资源泄漏。
  - 合理设置NPU核心掩码，避免多任务抢占同一核心。
- 性能瓶颈定位：
  - 开启性能采集，查询详细性能报告与运行时间，定位热点算子。
  - 对比前后处理耗时，识别CPU侧瓶颈（如颜色转换、缩放）。

章节来源
- [rknn_api.h:114-148](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L114-L148)
- [rknn_api.h:600-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L600-L748)
- [stream_video.cpp:123-147](file://rv1126/rv1126b_ipc/main_app/av/video/stream/stream_video.cpp#L123-L147)

## 结论
通过对RKNN API的异步执行、多核利用与内存管理的合理使用，结合推理封装的作业管理与视频管线的统一配置，可以在RV1126平台上显著提升NPU利用率与整体吞吐。同时，采用流水线并行、交错提交与预热策略，能有效隐藏等待开销，降低延迟。在模型侧启用算子融合与NPU友好数据格式，在后处理侧进行向量化优化，进一步减少访存与计算开销。通过性能采集与内存查询工具，可以精准定位瓶颈并持续优化。

[本节为总结性内容，不直接分析具体文件]

## 附录
- 常用RKNN API参考：
  - 上下文与模型：rknn_init、rknn_destroy、rknn_query
  - 输入输出：rknn_inputs_set、rknn_outputs_get、rknn_outputs_release
  - 异步与性能：rknn_run、rknn_wait、性能采集标志
  - 内存管理：rknn_create_mem、rknn_destroy_mem、rknn_set_io_mem、rknn_mem_sync
  - 多核调度：rknn_set_core_mask、rknn_set_batch_core_num

章节来源
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)