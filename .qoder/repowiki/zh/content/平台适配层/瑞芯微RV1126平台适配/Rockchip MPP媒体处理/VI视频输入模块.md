# VI视频输入模块

<cite>
**本文引用的文件**   
- [mpp_vi.c](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c)
- [sample_comm_vi.c](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c)
- [rk_mpi_vi.h](file://rv1126/rk_pipeline/include/rk_mpi_vi.h)
- [rockit_vi.c](file://rv1126/rk_pipeline/vi/rockit_vi.c)
- [luckfox_mpi.cc](file://rv1126/rk_pipeline/example/luckfox_pico_rtsp_opencv_capture/src/luckfox_mpi.cc)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与优化](#性能与优化)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：完整流程示例路径](#附录完整流程示例路径)

## 简介
本技术文档聚焦于Rockchip MPP的VI（Video Input）视频输入模块，围绕初始化流程、设备探测与通道配置、传感器接口（MIPI CSI）、帧数据获取机制（同步/异步、缓冲区与内存映射）、以及性能优化与常见问题进行系统化说明。文档同时给出从初始化到数据采集的端到端流程参考路径，便于快速落地。

## 项目结构
仓库中与VI相关的代码主要分布在以下位置：
- Hi3516平台封装层：对海思MPP的VI能力进行封装，提供统一的初始化、通道配置、帧获取与释放等API。
- Rockchip平台MPI头文件与实现：定义RK_MPI_VI系列接口，用于设备、管道、通道的控制与数据流管理。
- 示例工程：演示如何在应用侧使用VI进行通道初始化与帧采集。

```mermaid
graph TB
subgraph "应用层"
APP["业务应用"]
end
subgraph "封装层(Hi3516)"
HI_MPP_VI["mpp_vi.c<br/>VI封装实现"]
HI_COMM_VI["sample_comm_vi.c<br/>MIPI/传感器/系统公共逻辑"]
end
subgraph "SDK层(Rockchip)"
RK_MPI_H["rk_mpi_vi.h<br/>RK_MPI_VI接口声明"]
RK_VI_IMPL["rockit_vi.c<br/>VI封装实现(示例)"]
end
subgraph "硬件抽象"
HW["SoC VI/ISP/MIPI硬件"]
end
APP --> HI_MPP_VI
HI_MPP_VI --> HI_COMM_VI
HI_MPP_VI --> RK_MPI_H
RK_VI_IMPL --> RK_MPI_H
RK_MPI_H --> HW
HI_COMM_VI --> HW
```

图表来源
- [mpp_vi.c:62-132](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L62-L132)
- [sample_comm_vi.c:1151-1189](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1151-L1189)
- [rk_mpi_vi.h:17-58](file://rv1126/rk_pipeline/include/rk_mpi_vi.h#L17-L58)
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)

章节来源
- [mpp_vi.c:1-357](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L1-L357)
- [sample_comm_vi.c:1120-1319](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1120-L1319)
- [rk_mpi_vi.h:1-109](file://rv1126/rk_pipeline/include/rk_mpi_vi.h#L1-L109)
- [rockit_vi.c:1-330](file://rv1126/rk_pipeline/vi/rockit_vi.c#L1-L330)

## 核心组件
- 封装层VI模块（Hi3516）
  - 负责VI设备与管道的创建、绑定、属性设置、通道启用/禁用、帧获取与释放、镜像/翻转控制、VB池绑定等。
  - 关键函数：初始化、去初始化、获取管道帧、释放管道帧、获取通道帧、释放通道帧、设置镜像/翻转。
- 公共逻辑（MIPI/传感器）
  - 负责MIPI RX时钟、复位、组合属性、扩展数据类型属性的配置；传感器时钟与复位序列控制。
- SDK层VI接口（Rockchip）
  - 暴露RK_MPI_VI系列API，涵盖设备属性、管道生命周期、通道属性、帧获取/释放、事件回调、DIS/GDC/SWCAC等高级特性。
- 示例实现（Rockchip）
  - 展示如何调用RK_MPI_VI接口完成设备使能、Dev-Pipe绑定、通道属性配置与通道启用。

章节来源
- [mpp_vi.c:62-132](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L62-L132)
- [sample_comm_vi.c:1151-1189](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1151-L1189)
- [rk_mpi_vi.h:17-58](file://rv1126/rk_pipeline/include/rk_mpi_vi.h#L17-L58)
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)

## 架构总览
VI数据流从传感器经MIPI进入SoC的VI/ISP管线，最终通过管道和通道输出给上层应用。典型路径如下：
- 传感器 -> MIPI RX -> VI设备 -> VI管道 -> VI通道 -> 应用层帧缓冲
- 可选：WDR融合组、3DNR、EPTZ、DIS、GDC等处理节点在管道或通道阶段参与。

```mermaid
sequenceDiagram
participant Sensor as "图像传感器"
participant MIPI as "MIPI RX"
participant VIDev as "VI设备"
participant VIPipe as "VI管道"
participant VIChn as "VI通道"
participant App as "应用层"
Sensor->>MIPI : 像素数据流
MIPI->>VIDev : 接收并解析
VIDev->>VIPipe : 绑定后转发帧
VIPipe->>VIChn : 按通道输出
VIChn-->>App : GetChnFrame/GetPipeFrame
App-->>VIChn : ReleaseChnFrame/ReleasePipeFrame
```

图表来源
- [sample_comm_vi.c:1151-1189](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1151-L1189)
- [mpp_vi.c:182-206](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L182-L206)
- [rk_mpi_vi.h:41-58](file://rv1126/rk_pipeline/include/rk_mpi_vi.h#L41-L58)

## 详细组件分析

### 初始化流程（系统初始化、设备探测、通道配置）
- 系统初始化
  - 启动MIPI RX：包括传感器时钟、复位、MIPI时钟、复位、组合属性与扩展数据类型属性配置。
  - 设置VI设备属性并启用设备。
  - 设置VI与VPSS工作模式（在线/离线），绑定Dev与Pipe。
- 设备探测
  - 通过查询设备状态、检查是否已配置/启用，决定是否需要SetDevAttr/EnableDev。
- 通道配置
  - 创建VI Pipe，设置在线PIPE时钟，启用Pipe。
  - 设置Pipe数据来源、VB来源，绑定用户VB池（可选）。
  - 设置VI通道属性（分辨率、帧率、像素格式、压缩模式、深度、ISP选项等），启用通道。

```mermaid
flowchart TD
Start(["开始"]) --> InitMIPI["初始化MIPI RX<br/>传感器时钟/复位<br/>MIPI时钟/复位<br/>组合属性/扩展数据类型"]
InitMIPI --> SetDevAttr["设置VI设备属性"]
SetDevAttr --> EnableDev["启用VI设备"]
EnableDev --> BindDevPipe["绑定Dev与Pipe"]
BindDevPipe --> CreatePipe["创建VI Pipe"]
CreatePipe --> SetPipeClock["设置在线PIPE时钟"]
SetPipeClock --> StartPipe["启用VI Pipe"]
StartPipe --> SetPipeVB["设置Pipe VB来源/绑定用户VB池"]
SetPipeVB --> SetChnAttr["设置VI通道属性<br/>分辨率/帧率/像素格式/压缩模式/深度"]
SetChnAttr --> EnableChn["启用VI通道"]
EnableChn --> Ready(["就绪"])
```

图表来源
- [sample_comm_vi.c:1151-1189](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1151-L1189)
- [mpp_vi.c:62-132](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L62-L132)
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)

章节来源
- [sample_comm_vi.c:1151-1189](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1151-L1189)
- [mpp_vi.c:62-132](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L62-L132)
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)

### 视频输入通道配置参数
- 分辨率设置
  - 通过通道属性中的尺寸字段设置宽高，支持缩放输出（ScaWidth/ScaHeight）。
- 帧率配置
  - 源帧率与目标帧率可分别设置，默认-1表示跟随上游或自动。
- 像素格式选择
  - 常用YUV420SP等格式；根据下游编码或算法需求选择合适格式。
- 压缩模式
  - 可选择无压缩或硬件压缩（如AFBC/RBC），需与编码器/处理器匹配。
- ISP选项
  - 内存类型（MMAP/DMABUF等）、缓冲区数量、最大尺寸、实体名称等。
- 其他
  - 深度（队列深度）、镜像/翻转、EPTZ裁剪、DIS防抖、SWCAC等。

章节来源
- [rockit_vi.c:17-55](file://rv1126/rk_pipeline/vi/rockit_vi.c#L17-L55)
- [luckfox_mpi.cc:55-77](file://rv1126/rk_pipeline/example/luckfox_pico_rtsp_opencv_capture/src/luckfox_mpi.cc#L55-L77)
- [mpp_vi.c:307-347](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L307-L347)

### 帧数据获取机制（同步/异步、缓冲区与内存映射）
- 同步读取
  - 通过GetChnFrame/GetPipeFrame阻塞等待指定超时时间获取帧。
- 异步读取
  - 可通过事件回调注册（RegChnEventCallback）或轮询方式获取可用帧。
- 缓冲区管理
  - 支持用户自定义VB池（User VB Pool）与公共VB池（Common VB Pool）。
  - 可绑定/解绑Pipe/Channel到特定VB池，控制缓冲数量与大小。
- 内存映射
  - 支持V4L2内存类型（MMAP/DMABUF），结合DMA-BUF与DRM Prime进行零拷贝传输。
  - 可使用wrapbuffer宏将物理/虚拟地址包装为RGA处理所需缓冲对象。

```mermaid
sequenceDiagram
participant App as "应用层"
participant VIChn as "VI通道"
participant VB as "VB池"
participant DMA as "DMA/DRM"
App->>VIChn : GetChnFrame(timeout)
VIChn->>VB : 分配/复用帧缓冲
VB-->>VIChn : 返回VIDEO_FRAME_INFO
VIChn-->>App : 帧句柄/描述符
App->>DMA : 若需零拷贝，使用DMABUF/Prime FD
App->>VIChn : ReleaseChnFrame(frame)
```

图表来源
- [mpp_vi.c:182-206](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L182-L206)
- [rk_mpi_vi.h:41-58](file://rv1126/rk_pipeline/include/rk_mpi_vi.h#L41-L58)
- [rockit_vi.c:57-67](file://rv1126/rk_pipeline/vi/rockit_vi.c#L57-L67)

章节来源
- [mpp_vi.c:182-206](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L182-L206)
- [rk_mpi_vi.h:41-58](file://rv1126/rk_pipeline/include/rk_mpi_vi.h#L41-L58)
- [rockit_vi.c:57-67](file://rv1126/rk_pipeline/vi/rockit_vi.c#L57-L67)

### 传感器接口配置（MIPI CSI、时钟、电源）
- MIPI CSI接口
  - 设置HS模式、组合属性（combo_dev_attr）、扩展数据类型属性（ext_data_type_attr）。
  - 控制MIPI RX时钟与复位序列。
- 传感器时钟与复位
  - 开启传感器时钟、复位/取消复位，确保传感器稳定输出。
- 电源管理
  - 通过MIPI控制命令开关时钟与复位，避免功耗浪费。

章节来源
- [sample_comm_vi.c:1121-1149](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1121-L1149)
- [sample_comm_vi.c:1151-1189](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1151-L1189)
- [sample_comm_vi.c:1192-1215](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1192-L1215)

### 图像处理与增强（ISP/EPTZ/DIS/GDC/SWCAC）
- EPTZ（电子变焦/平移/旋转）
  - 通过SetEptz/GetEptz动态调整ROI与视角。
- DIS（数字防抖）
  - 配置DIS属性与参数，提升运动场景稳定性。
- GDC（几何校正/桶形畸变校正）
  - 在示例中展示了基于FEC模式的GDC通道配置与参数加载。
- SWCAC（软件色彩校正）
  - 通过SetSwcacConfig/GetSwcacConfig调整色彩表现。

章节来源
- [rk_mpi_vi.h:81-92](file://rv1126/rk_pipeline/include/rk_mpi_vi.h#L81-L92)
- [rockit_vi.c:93-147](file://rv1126/rk_pipeline/vi/rockit_vi.c#L93-L147)

## 依赖关系分析
- 封装层与SDK层
  - mpp_vi.c依赖RK_MPI_VI接口（由rk_mpi_vi.h声明），并在需要时调用sample_comm_vi.c提供的公共逻辑。
- 公共逻辑与硬件
  - sample_comm_vi.c通过底层ioctl与控制命令操作MIPI与传感器。
- 示例工程
  - rockit_vi.c与luckfox_mpi.cc直接调用RK_MPI_VI接口完成VI通道初始化与帧获取。

```mermaid
graph LR
MPP_VI["mpp_vi.c"] --> RK_MPI["rk_mpi_vi.h"]
MPP_VI --> COMM_VI["sample_comm_vi.c"]
ROCKIT_VI["rockit_vi.c"] --> RK_MPI
LUCKFOX["luckfox_mpi.cc"] --> RK_MPI
```

图表来源
- [mpp_vi.c:1-357](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L1-L357)
- [sample_comm_vi.c:1120-1319](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1120-L1319)
- [rk_mpi_vi.h:1-109](file://rv1126/rk_pipeline/include/rk_mpi_vi.h#L1-L109)
- [rockit_vi.c:1-330](file://rv1126/rk_pipeline/vi/rockit_vi.c#L1-L330)
- [luckfox_mpi.cc:55-77](file://rv1126/rk_pipeline/example/luckfox_pico_rtsp_opencv_capture/src/luckfox_mpi.cc#L55-L77)

章节来源
- [mpp_vi.c:1-357](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L1-L357)
- [sample_comm_vi.c:1120-1319](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1120-L1319)
- [rk_mpi_vi.h:1-109](file://rv1126/rk_pipeline/include/rk_mpi_vi.h#L1-L109)
- [rockit_vi.c:1-330](file://rv1126/rk_pipeline/vi/rockit_vi.c#L1-L330)
- [luckfox_mpi.cc:55-77](file://rv1126/rk_pipeline/example/luckfox_pico_rtsp_opencv_capture/src/luckfox_mpi.cc#L55-L77)

## 性能与优化
- 多通道并行采集
  - 通过多个VI通道并行输出，结合不同Pipe/ChnID，提高吞吐。
- 零拷贝传输
  - 使用DMABUF/DRM Prime减少内存拷贝，降低CPU占用与延迟。
- 硬件加速利用
  - 启用压缩模式（如AFBC/RBC）配合编码器；使用GDC/SWCAC/DIS等硬件能力减轻CPU负担。
- 缓冲区策略
  - 合理设置VB池块数与块大小，避免频繁分配/释放；根据3DNR等场景适当增加缓冲深度。
- 时钟与流水线
  - 正确设置在线PIPE时钟与工作模式，避免瓶颈；必要时调整VPSS工作模式以匹配负载。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 图像质量调优
  - 检查像素格式与压缩模式是否与下游一致；调整EPTZ与DIS参数；校准SWCAC与ISP参数。
- 采集延迟优化
  - 增大缓冲深度；使用零拷贝；减少不必要的格式转换；合理设置帧率。
- 内存溢出处理
  - 检查VB池块数与块大小；确保及时释放帧；避免重复绑定/未解绑导致资源泄漏。
- MIPI/传感器问题
  - 确认时钟与复位顺序；检查组合属性与扩展数据类型属性是否正确；核对传感器驱动与寄存器配置。

章节来源
- [mpp_vi.c:141-171](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L141-L171)
- [sample_comm_vi.c:1192-1215](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1192-L1215)
- [rockit_vi.c:259-280](file://rv1126/rk_pipeline/vi/rockit_vi.c#L259-L280)

## 结论
VI模块在Rockchip MPP中承担从传感器到应用的数据通路职责。通过合理的设备与通道配置、MIPI接口设置、缓冲区与内存映射策略，以及硬件加速能力的充分利用，可以实现高吞吐、低延迟、高质量的图像采集。本文档提供了从初始化到数据采集的完整流程与优化建议，帮助开发者快速构建稳定的视频输入链路。

[本节为总结性内容，不直接分析具体文件]

## 附录：完整流程示例路径
- 初始化与通道配置
  - [mpp_vi.c:62-132](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L62-L132)
  - [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)
- MIPI与传感器配置
  - [sample_comm_vi.c:1151-1189](file://Hi3516/hi_pipeline/mpp/common/sample_comm_vi.c#L1151-L1189)
- 帧获取与释放
  - [mpp_vi.c:182-206](file://Hi3516/hi_pipeline/mpp/vi/mpp_vi.c#L182-L206)
  - [rockit_vi.c:57-67](file://rv1126/rk_pipeline/vi/rockit_vi.c#L57-L67)
- 示例工程通道初始化
  - [luckfox_mpi.cc:55-77](file://rv1126/rk_pipeline/example/luckfox_pico_rtsp_opencv_capture/src/luckfox_mpi.cc#L55-L77)