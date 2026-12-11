# AI算法数据结构

<cite>
**本文引用的文件**   
- [share_define.h](file://Hi3516/hi3516_ipc/include/share_define.h)
- [share_data.h](file://Hi3516/hi3516_ipc/include/share_data.h)
- [AiAlgorithm 目录结构](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/FaceRecognition/RK_Retinaface)
- [AiAlgorithm 目录结构](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_HumanDetect)
- [AiAlgorithm 目录结构](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/KeyPoint/RK_KeypointsDetect)
</cite>

## 目录
1. [引言](#引言)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖分析](#依赖分析)
7. [性能考虑](#性能考虑)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录](#附录)

## 引言
本文件面向 IPC_Camera 项目的 AI 算法数据定义，聚焦以下目标：
- 人脸检测的数据结构（人脸框坐标、置信度、关键点位置等）
- 目标检测结果的结构（检测框、类别标签、置信度分数等）
- 特征向量的数据格式（维度、数据类型、归一化方法等）
- 算法配置参数结构（模型路径、阈值、后处理参数等）
- 推理输入输出数据格式（图像预处理、张量格式、结果解析）
- AI 数据的序列化与存储格式
- AI 结果的过滤与合并策略
- AI 算法的性能指标与监控数据结构

说明：仓库中未提供统一的 C/C++ 头文件来显式声明上述结构体；因此本文基于现有共享常量、通道枚举以及算法模块目录组织进行归纳与规范化设计，确保与现有工程风格一致。

## 项目结构
本项目在 Hi3516 平台下包含公共共享定义与 AI 算法模块：
- 公共定义位于 include 目录，提供设备画像、线程优先级、超时、VPSS/VO/RGN 相关常量，以及 AI 检测通道枚举。
- AI 算法模块位于 share/ai_share/AiAlgorithm，按任务类型划分（人脸识别、关键点、目标检测等），便于扩展与替换。

```mermaid
graph TB
subgraph "公共定义"
SD["share_define.h<br/>设备画像/版本/MQTT"]
SData["share_data.h<br/>线程优先级/超时/VPSS/VO/RGN/AI通道枚举"]
end
subgraph "AI算法模块"
FaceRec["FaceRecognition<br/>RK_Retinaface / RK_YoloFaceDetect / RK_FaceNet"]
KeyPoint["KeyPoint<br/>RK_KeypointsDetect / RK_Fastpose_ZoreCopy"]
TargetDet["TargetDetection<br/>RK_HumanDetect / RK_HeadDetect / ..."]
end
SD --> SData
SData --> FaceRec
SData --> KeyPoint
SData --> TargetDet
```

图示来源
- [share_define.h:18-161](file://Hi3516/hi3516_ipc/include/share_define.h#L18-L161)
- [share_data.h:52-66](file://Hi3516/hi3516_ipc/include/share_data.h#L52-L66)
- [share_data.h:162-168](file://Hi3516/hi3516_ipc/include/share_data.h#L162-L168)

章节来源
- [share_define.h:18-161](file://Hi3516/hi3516_ipc/include/share_define.h#L18-L161)
- [share_data.h:52-66](file://Hi3516/hi3516_ipc/include/share_data.h#L52-L66)
- [share_data.h:162-168](file://Hi3516/hi3516_ipc/include/share_data.h#L162-L168)

## 核心组件
- 公共常量与对齐宏：用于内存布局与对齐，影响张量与结果结构的序列化尺寸。
- 线程优先级与超时：视频/音频线程优先级、AI 检测超时时间，决定推理调度与超时控制。
- VPSS/VO/RGN 常量：用于 OSD 叠加与隐私遮挡，常与 AI 结果渲染联动。
- AI 检测通道枚举：区分不同模型通道（脸人车、宠物、包裹）。

章节来源
- [share_data.h:13-16](file://Hi3516/hi3516_ipc/include/share_data.h#L13-L16)
- [share_data.h:52-66](file://Hi3516/hi3516_ipc/include/share_data.h#L52-L66)
- [share_data.h:71-103](file://Hi3516/hi3516_ipc/include/share_data.h#L71-L103)
- [share_data.h:162-168](file://Hi3516/hi3516_ipc/include/share_data.h#L162-L168)

## 架构总览
AI 数据流从视频采集到推理与结果渲染的简化流程如下：

```mermaid
sequenceDiagram
participant VI as "视频输入(VI)"
participant VPSS as "视频缩放/裁剪(VPSS)"
participant AI as "AI推理(多通道)"
participant RGN as "OSD叠加(RGN)"
participant OUT as "输出/上报"
VI->>VPSS : 原始帧
VPSS->>AI : 预处理后的图像块/ROI
AI-->>VPSS : 检测结果(人脸/目标/关键点)
VPSS->>RGN : 绘制框/标签/关键点
RGN-->>OUT : 带标注的视频帧
AI-->>OUT : 结构化AI结果(JSON/二进制)
```

该图为概念性流程图，不直接映射具体源文件，故无图示来源。

## 详细组件分析

### 人脸检测数据结构
建议的人脸检测结果对象包含以下字段：
- 人脸框坐标：左上角(x, y)、宽度 w、高度 h，或中心点(cx, cy)+宽高(w, h)
- 置信度：[0,1] 浮点数
- 关键点：左眼、右眼、鼻尖、左嘴角、右嘴角等二维坐标集合
- 附加信息：旋转角度、姿态估计、年龄/性别（可选）、ID（跨帧跟踪用）

典型字段语义与约束：
- 坐标单位：像素，相对于输入图像分辨率
- 置信度阈值：由算法配置控制，低于阈值的检测被丢弃
- 关键点数量与顺序：固定长度数组，缺失时以无效值填充

```mermaid
classDiagram
class 人脸检测框 {
+float x
+float y
+float w
+float h
+float confidence
+int keypoint_count
+二维点[] keypoints
+float angle
+string id
}
class 二维点 {
+float x
+float y
}
人脸检测框 --> 二维点 : "包含多个"
```

图示来源
- [AiAlgorithm 目录结构](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/FaceRecognition/RK_Retinaface)

章节来源
- [AiAlgorithm 目录结构](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/FaceRecognition/RK_Retinaface)

### 目标检测结果数据结构
目标检测结果对象包含：
- 检测框：x, y, w, h
- 类别标签：整数或字符串编码（如“人”、“头盔”、“手机”等）
- 置信度：[0,1] 浮点数
- 属性（可选）：是否佩戴口罩、行为状态等

```mermaid
classDiagram
class 目标检测结果 {
+float x
+float y
+float w
+float h
+int class_id
+string class_name
+float confidence
+bool is_masked
+string behavior
}
```

图示来源
- [AiAlgorithm 目录结构](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_HumanDetect)

章节来源
- [AiAlgorithm 目录结构](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_HumanDetect)

### 关键点数据结构
关键点检测结果对象包含：
- 关键点列表：每个关键点为二维坐标(x, y)
- 可见性/置信度：可选，表示关键点是否有效
- 骨架连接关系：可选，用于姿态估计可视化

```mermaid
classDiagram
class 关键点结果 {
+二维点[] points
+float[] visibility
+int[] skeleton_edges
}
class 二维点 {
+float x
+float y
}
关键点结果 --> 二维点 : "包含多个"
```

图示来源
- [AiAlgorithm 目录结构](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/KeyPoint/RK_KeypointsDetect)

章节来源
- [AiAlgorithm 目录结构](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/KeyPoint/RK_KeypointsDetect)

### 特征向量数据结构
- 维度：根据模型输出确定（例如 128、512 维）
- 数据类型：float32
- 归一化方法：L2 归一化（推荐），或 Min-Max 归一化（视模型而定）
- 存储格式：连续内存数组，或 JSON 数值数组

```mermaid
classDiagram
class 特征向量 {
+int dim
+float[] vector
+string norm_type
}
```

本节为概念性设计，无直接代码映射，故无图示来源。

### 算法配置参数结构
建议的配置对象包含：
- 模型路径：各模型文件的绝对/相对路径
- 输入尺寸：宽、高、通道数（如 3）
- 预处理：均值、方差、缩放比例、颜色空间转换
- 阈值：检测置信度阈值、NMS IoU 阈值
- 后处理：最大检测数、关键点数量、跟踪 ID 有效期
- 设备与线程：推理设备索引、并行线程数、超时时间

```mermaid
classDiagram
class 算法配置 {
+string model_path_face
+string model_path_target
+string model_path_keypoint
+int input_width
+int input_height
+int channels
+float mean_r
+float mean_g
+float mean_b
+float std_r
+float std_g
+float std_b
+float conf_threshold
+float iou_threshold
+int max_detections
+int max_keypoints
+int device_id
+int thread_count
+int timeout_ms
}
```

本节为概念性设计，无直接代码映射，故无图示来源。

### 推理输入输出数据格式
- 输入图像预处理：
  - 颜色空间：RGB/BGR（需与模型约定一致）
  - 尺寸：统一缩放到模型输入尺寸
  - 归一化：减均值、除标准差
  - 张量格式：NHWC 或 NCHW（需与后端匹配）
- 输出结果解析：
  - 人脸：框+置信度+关键点
  - 目标：框+类别+置信度
  - 关键点：点集+可见性
  - 特征向量：归一化后的浮点数组

```mermaid
flowchart TD
Start(["开始"]) --> Read["读取原始帧"]
Read --> Preprocess["图像预处理<br/>缩放/颜色/归一化"]
Preprocess --> Tensor["构建张量(NHWC/NCHW)"]
Tensor --> Run["执行推理(多通道)"]
Run --> Parse["解析结果<br/>人脸/目标/关键点/特征"]
Parse --> Post["后处理<br/>阈值/NMS/合并"]
Post --> Render["OSD叠加/序列化"]
Render --> End(["结束"])
```

本节为概念性流程图，无直接代码映射，故无图示来源。

### AI 数据的序列化与存储格式
- 传输格式：JSON（可读性好）或 Protobuf/自定义二进制（高性能）
- 存储格式：
  - 单次推理结果：JSON 对象数组
  - 批量结果：JSON Lines 或二进制分片
- 元数据：时间戳、设备编号、分辨率、模型版本、耗时

```mermaid
classDiagram
class AI结果包 {
+string timestamp
+string device_id
+int width
+int height
+string model_version
+float latency_ms
+人脸检测框[] faces
+目标检测结果[] targets
+关键点结果[] keypoints
+特征向量[] embeddings
}
```

本节为概念性设计，无直接代码映射，故无图示来源。

### AI 结果的过滤与合并策略
- 过滤：
  - 置信度阈值：低于阈值的检测丢弃
  - 区域过滤：忽略过小或越界的框
  - 类别过滤：仅保留业务关心的类别
- 合并：
  - NMS（非极大值抑制）：IoU 阈值去重
  - 时序平滑：跨帧跟踪 ID 稳定化
  - 多模型融合：同目标多模型结果加权投票

```mermaid
flowchart TD
A["原始检测结果"] --> B{"置信度>=阈值?"}
B --> |否| Drop["丢弃"]
B --> |是| C["区域有效性检查"]
C --> D["NMS去重(IoU阈值)"]
D --> E["跨帧跟踪ID合并"]
E --> F["输出最终结果"]
```

本节为概念性流程图，无直接代码映射，故无图示来源。

### AI 算法的性能指标与监控数据结构
- 指标：
  - 端到端延迟（ms）
  - 单模型推理延迟（ms）
  - FPS（每秒帧数）
  - 内存占用（MB）
  - CPU/GPU/NPU 利用率（%）
- 监控数据结构：
  - 时间戳、设备ID、模型版本
  - 各阶段耗时（预处理、推理、后处理）
  - 资源使用（内存、算力）
  - 错误码与日志摘要

```mermaid
classDiagram
class 性能监控 {
+string timestamp
+string device_id
+float preprocess_ms
+float infer_ms
+float postprocess_ms
+float total_ms
+int fps
+int memory_mb
+float cpu_usage
+float gpu_npu_usage
+int error_code
+string log_summary
}
```

本节为概念性设计，无直接代码映射，故无图示来源。

## 依赖分析
- 公共定义对 AI 模块的影响：
  - 线程优先级与超时影响推理调度与超时控制
  - VPSS/VO/RGN 常量影响结果叠加与可视化
- AI 模块内部依赖：
  - 人脸检测与关键点检测可共用预处理与后处理逻辑
  - 目标检测与行为识别可复用 NMS 与跟踪模块

```mermaid
graph LR
SData["share_data.h<br/>AI通道枚举/超时/线程优先级"] --> FaceRec["FaceRecognition"]
SData --> KeyPoint["KeyPoint"]
SData --> TargetDet["TargetDetection"]
```

图示来源
- [share_data.h:52-66](file://Hi3516/hi3516_ipc/include/share_data.h#L52-L66)
- [share_data.h:162-168](file://Hi3516/hi3516_ipc/include/share_data.h#L162-L168)

章节来源
- [share_data.h:52-66](file://Hi3516/hi3516_ipc/include/share_data.h#L52-L66)
- [share_data.h:162-168](file://Hi3516/hi3516_ipc/include/share_data.h#L162-L168)

## 性能考虑
- 预处理优化：尽量在 GPU/NPU 侧完成缩放与颜色转换
- 批处理：将多路 ROI 合并为批次推理，提升吞吐
- 缓存：重复使用的模型权重与预处理参数应常驻内存
- 线程隔离：AI 推理与视频处理分离，避免相互阻塞
- 超时控制：依据 AI_DETECT_TIMEOUTMS 设置合理超时，避免卡死

章节来源
- [share_data.h:52-66](file://Hi3516/hi3516_ipc/include/share_data.h#L52-L66)

## 故障排查指南
- 超时问题：检查 AI_DETECT_TIMEOUTMS 与推理耗时，必要时降低分辨率或关闭非必要模型
- 内存不足：减少并发推理数量，释放中间张量，避免大对象长期驻留
- 结果异常：核对预处理参数（均值/方差/颜色空间）与模型要求是否一致
- 叠加错位：确认 RGN 画布尺寸与 OSD 句柄配置是否与输出分辨率匹配

章节来源
- [share_data.h:52-66](file://Hi3516/hi3516_ipc/include/share_data.h#L52-L66)
- [share_data.h:90-137](file://Hi3516/hi3516_ipc/include/share_data.h#L90-L137)

## 结论
本文基于现有公共定义与 AI 模块目录，系统化了 IPC_Camera 的 AI 算法数据结构，涵盖人脸检测、目标检测、关键点、特征向量、配置、推理输入输出、序列化、过滤合并与性能监控。建议在后续开发中将这些结构以头文件形式固化，并与现有 AI 模块实现对齐，以确保一致性、可维护性与可扩展性。

## 附录
- 设备画像与版本信息：见 share_define.h
- AI 检测通道枚举：见 share_data.h
- AI 算法模块目录：见 AiAlgorithm 子目录

章节来源
- [share_define.h:18-161](file://Hi3516/hi3516_ipc/include/share_define.h#L18-L161)
- [share_data.h:162-168](file://Hi3516/hi3516_ipc/include/share_data.h#L162-L168)