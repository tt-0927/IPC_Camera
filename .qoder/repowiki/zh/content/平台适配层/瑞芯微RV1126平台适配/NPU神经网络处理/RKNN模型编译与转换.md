# RKNN模型编译与转换

<cite>
**本文引用的文件**   
- [rknn_api.h](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h)
- [PetRecognitionDetect.json](file://rv1126/ipc_platform/environment/model/PetRecognitionDetect.json)
- [Mouse.json](file://rv1126/ipc_platform/environment/model/Mouse.json)
- [PersonDetectDetect.json](file://rv1126/ipc_platform/environment/model_bak/PersonDetectDetect.json)
- [README.md](file://rv1126/rk_pipeline/README.md)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能考量](#性能考量)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录](#附录)

## 简介
本文件面向RV1126平台，系统化说明如何将TensorFlow、PyTorch、ONNX等AI框架模型转换为RKNN格式，并给出在RV1126B设备上的推理集成要点。文档涵盖：
- 模型转换工具链与参数配置（含量化选项）
- 支持的模型类型与算子范围
- 常见问题与解决方案
- INT8/FP16量化的原理与效果
- 从原始模型到RKNN模型的完整流程示例（以路径引用代替代码片段）
- 模型性能评估方法与优化建议

## 项目结构
本项目在RV1126分支下包含RK NPU运行时头文件与若干已转换的RKNN模型配置文件，便于理解目标平台上的模型部署形态与输入输出约定。

```mermaid
graph TB
subgraph "RV1126工程"
A["rv1126/rk_pipeline/3rdparty/rknpu2/include<br/>rknn_api.h"]
B["rv1126/ipc_platform/environment/model/*.json<br/>模型描述与路径"]
C["rv1126/rk_pipeline/README.md<br/>平台API说明"]
end
D["开发机: 模型转换工具<br/>TF/PT/ONNX -> .rknn"]
E["RV1126B设备: 运行RKNN Runtime<br/>加载.rknn并推理"]
D --> E
E --> A
E --> B
```

图示来源
- [rknn_api.h:1-755](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L1-L755)
- [README.md:1-33](file://rv1126/rk_pipeline/README.md#L1-L33)

章节来源
- [README.md:1-33](file://rv1126/rk_pipeline/README.md#L1-L33)

## 核心组件
- RKNN运行时API头文件：定义上下文、张量属性、数据类型、量化类型、内存接口、查询与性能统计等，是RV1126上推理集成的基础。
- 模型描述JSON：用于指定模型路径、预处理参数（尺寸、通道、均值方差）、后处理阈值与标签名等，指导应用层如何喂入数据与解析结果。
- 平台API说明：概述RK MPI封装与多媒体管线，帮助将视觉采集、预处理与NPU推理串联。

章节来源
- [rknn_api.h:1-755](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L1-L755)
- [PetRecognitionDetect.json:1-28](file://rv1126/ipc_platform/environment/model/PetRecognitionDetect.json#L1-L28)
- [Mouse.json:1-27](file://rv1126/ipc_platform/environment/model/Mouse.json#L1-L27)
- [PersonDetectDetect.json:1-27](file://rv1126/ipc_platform/environment/model_bak/PersonDetectDetect.json#L1-L27)
- [README.md:1-33](file://rv1126/rk_pipeline/README.md#L1-L33)

## 架构总览
下图展示从训练框架到RV1126B设备推理的端到端流程，包括转换、量化、部署与运行时调用。

```mermaid
sequenceDiagram
participant Dev as "开发机"
participant Conv as "模型转换工具<br/>TF/PT/ONNX->.rknn"
participant Qnt as "量化器<br/>INT8/FP16"
participant DevTarget as "RV1126B设备"
participant RT as "RKNN Runtime<br/>rknn_api.h"
participant App as "业务应用"
Dev->>Conv : 导出或准备原始模型(.pt/.pb/.onnx)
Conv->>Qnt : 选择量化策略(可选)
Qnt-->>Conv : 生成.rknn
Conv-->>DevTarget : 拷贝.rknn至设备
DevTarget->>RT : rknn_init() 加载.rknn
App->>RT : rknn_inputs_set()/rknn_run()
RT-->>App : rknn_outputs_get() 获取结果
App->>App : 后处理(阈值/NMS/标签映射)
```

图示来源
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)

## 详细组件分析

### RKNN运行时API（rknn_api.h）
- 上下文与生命周期
  - 初始化/销毁：rknn_init / rknn_destroy
  - 上下文复制：rknn_dup_context
- 查询接口
  - 输入/输出数量与属性：RKNN_QUERY_IN_OUT_NUM, RKNN_QUERY_INPUT_ATTR, RKNN_QUERY_OUTPUT_ATTR
  - 性能统计：RKNN_QUERY_PERF_DETAIL, RKNN_QUERY_PERF_RUN
  - SDK/驱动版本：RKNN_QUERY_SDK_VERSION
  - 动态形状范围：RKNN_QUERY_INPUT_DYNAMIC_RANGE
- 张量与数据类型
  - 数据类型：FP32/FP16/INT8/UINT8/INT16/UINT16/INT32/UINT32/INT64/BOOL/INT4
  - 量化类型：NONE/DFP/AFFINE_ASYMMETRIC
  - 数据布局：NCHW/NHWC/NC1HWC2
- 内存管理
  - 外部/内部内存创建与释放：rknn_create_mem_from_phys/fd/mb_blk/create/destroy
  - 权重/内部/IO内存绑定：rknn_set_weight_mem / rknn_set_internal_mem / rknn_set_io_mem
  - 缓存同步：rknn_mem_sync
- 推理流程
  - 设置输入：rknn_inputs_set
  - 执行推理：rknn_run / rknn_wait
  - 获取输出：rknn_outputs_get / rknn_outputs_release
  - 动态形状：rknn_set_input_shapes

```mermaid
classDiagram
class RKNN_API {
+初始化(context,model,size,flag,extend) int
+销毁(context) int
+查询(context,cmd,info,size) int
+设置输入(context,n_inputs,inputs[]) int
+运行(context,extend) int
+等待(context,extend) int
+获取输出(context,n_outputs,outputs[],extend) int
+释放输出(context,n_outputs,outputs[]) int
+创建内存(ctx,size) rknn_tensor_mem*
+销毁内存(ctx,mem) int
+设置权重/内部/IO内存(ctx,mem) int
+同步缓存(context,mem,mode) int
+设置输入形状(ctx,n_inputs,attr[]) int
}
```

图示来源
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)

章节来源
- [rknn_api.h:1-755](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L1-L755)

### 模型描述JSON（模型部署元数据）
- 字段含义
  - model_path：设备上.rknn模型路径
  - pre_process.size/channel/type/mean/std/padding：输入图像尺寸、通道数、颜色空间、归一化参数、填充策略
  - inference.framework：目标平台标识（如rv1126b）
  - post_precess.confidence/nms/label_name：置信度阈值、NMS阈值、类别标签
- 典型用途
  - 应用启动时读取JSON，自动完成预处理参数配置与后处理逻辑
  - 多模型并行时通过不同JSON区分任务（检测/分类/关键点等）

```mermaid
flowchart TD
Start(["应用启动"]) --> ReadCfg["读取模型JSON"]
ReadCfg --> ParsePP["解析预处理参数<br/>size/channel/type/mean/std/padding"]
ReadCfg --> ParsePost["解析后处理参数<br/>confidence/nms/label_name"]
ParsePP --> LoadModel["加载.rknn模型"]
ParsePost --> RunInfer["执行推理"]
LoadModel --> RunInfer
RunInfer --> PostProc["后处理: 阈值/NMS/标签映射"]
PostProc --> End(["输出检测结果"])
```

图示来源
- [PetRecognitionDetect.json:1-28](file://rv1126/ipc_platform/environment/model/PetRecognitionDetect.json#L1-L28)
- [Mouse.json:1-27](file://rv1126/ipc_platform/environment/model/Mouse.json#L1-L27)
- [PersonDetectDetect.json:1-27](file://rv1126/ipc_platform/environment/model_bak/PersonDetectDetect.json#L1-L27)

章节来源
- [PetRecognitionDetect.json:1-28](file://rv1126/ipc_platform/environment/model/PetRecognitionDetect.json#L1-L28)
- [Mouse.json:1-27](file://rv1126/ipc_platform/environment/model/Mouse.json#L1-L27)
- [PersonDetectDetect.json:1-27](file://rv1126/ipc_platform/environment/model_bak/PersonDetectDetect.json#L1-L27)

### 模型转换与量化（开发机侧）
- 支持源格式
  - TensorFlow（.pb/.saved_model）、PyTorch（.pt/.pth）、ONNX（.onnx）
- 转换流程
  - 导出/准备原始模型
  - 使用RKNN转换工具生成.rknn
  - 可选开启量化（INT8/FP16）
- 关键参数（概念性说明）
  - target_platform：RV1126/RV1126B
  - quantization：int8/float16/auto
  - input_data_type/input_size：与模型JSON保持一致
  - optimization_level：根据场景权衡精度与速度
- 量化技术要点
  - FP16量化：对权重进行半精度压缩，通常精度损失小，推理更快
  - INT8量化：对权重/激活进行8位量化，需校准数据集；显著降低显存与带宽，提升吞吐
  - 校准数据：覆盖真实分布，避免极端值导致精度下降
  - 回退策略：不支持算子在GPU/CPU回退执行（由运行时决定）

```mermaid
flowchart TD
A["原始模型<br/>TF/PT/ONNX"] --> B["选择target_platform=RV1126B"]
B --> C{"是否量化?"}
C --> |否| D["生成.rknn(FP32)"]
C --> |是| E["选择量化类型<br/>INT8/FP16"]
E --> F["准备校准数据(INT8)"]
F --> G["生成.rknn(量化)"]
D --> H["部署到设备"]
G --> H
```

[本节为概念性流程，不直接分析具体源码文件]

### 推理集成（RV1126B设备侧）
- 步骤概览
  - 初始化RKNN上下文并加载.rknn
  - 查询输入/输出属性（维度、类型、布局、量化参数）
  - 分配或绑定输入/输出缓冲区（可零拷贝）
  - 设置输入数据（注意pass_through与type/fmt）
  - 执行推理并获取输出
  - 后处理（阈值/NMS/标签映射）
- 性能采集
  - 启用性能收集标志，查询每算子耗时与整体运行时间

```mermaid
sequenceDiagram
participant App as "业务应用"
participant RT as "RKNN Runtime"
App->>RT : rknn_init()
RT-->>App : 返回context
App->>RT : rknn_query(IN/OUT ATTR)
App->>RT : rknn_set_io_mem() 绑定缓冲
App->>RT : rknn_inputs_set() 设置输入
App->>RT : rknn_run()
RT-->>App : rknn_outputs_get()
App->>RT : rknn_outputs_release()
App->>RT : rknn_destroy()
```

图示来源
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)

章节来源
- [rknn_api.h:440-748](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L440-L748)

## 依赖关系分析
- 运行时依赖
  - RV1126B设备上的RKNN驱动与固件版本需与SDK匹配
  - 若模型为预编译模式，需确保驱动兼容
- 应用依赖
  - 应用需遵循JSON中定义的预处理/后处理约定
  - 输入数据布局与类型需与模型一致（NCHW/NHWC/NC1HWC2）

```mermaid
graph LR
App["业务应用"] --> JSON["模型JSON<br/>预处理/后处理参数"]
App --> RT["RKNN Runtime<br/>rknn_api.h"]
RT --> DRV["NPU驱动/固件"]
JSON -.-> RT
```

图示来源
- [rknn_api.h:1-755](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L1-L755)
- [PetRecognitionDetect.json:1-28](file://rv1126/ipc_platform/environment/model/PetRecognitionDetect.json#L1-L28)

章节来源
- [rknn_api.h:1-755](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L1-L755)
- [PetRecognitionDetect.json:1-28](file://rv1126/ipc_platform/environment/model/PetRecognitionDetect.json#L1-L28)

## 性能考量
- 量化选择
  - FP16：适合对精度敏感且希望快速落地的场景
  - INT8：追求极致吞吐与低内存占用，需充分校准数据
- 输入布局
  - 尽量使用NCHW以减少运行时格式转换开销
- 批处理与核心掩码
  - 合理设置batch core num与core mask（视平台能力）
- 性能采集
  - 启用性能收集标志，定位瓶颈算子
- 内存管理
  - 使用外部内存/零拷贝减少拷贝开销
  - 合理使用rknn_mem_sync保证CPU/设备一致性

[本节提供通用指导，不直接分析具体源码文件]

## 故障排查指南
- 常见错误码
  - 设备不可用/不匹配：检查驱动与固件版本是否与SDK匹配
  - 模型无效/不兼容：确认.rknn为目标平台构建，且优化级别/预编译模式与驱动兼容
  - 输入/输出无效：核对输入维度、类型、布局与JSON一致
- 调试建议
  - 使用性能查询接口定位慢算子
  - 逐步验证预处理与后处理是否正确
  - 对比FP32与量化模型输出差异，缩小问题范围

章节来源
- [rknn_api.h:77-95](file://rv1126/rk_pipeline/3rdparty/rknpu2/include/rknn_api.h#L77-L95)

## 结论
- 在RV1126B平台上，推荐先以FP32/FP16跑通模型，再引入INT8量化以获得更高吞吐
- 严格对齐JSON中的预处理/后处理参数，确保输入数据与模型期望一致
- 充分利用RKNN API的性能采集与内存管理接口，持续优化端到端延迟与资源占用

[本节为总结性内容，不直接分析具体源码文件]

## 附录
- 模型转换示例路径（以路径引用代替代码）
  - TensorFlow -> .rknn：参考“开发机侧转换流程”图示
  - PyTorch -> .rknn：参考“开发机侧转换流程”图示
  - ONNX -> .rknn：参考“开发机侧转换流程”图示
- 推理集成示例路径（以路径引用代替代码）
  - 初始化/查询/设置输入/运行/获取输出/释放/销毁：参考“推理集成序列图”

[本节为补充信息，不直接分析具体源码文件]