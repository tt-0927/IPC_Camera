# VDEC视频解码模块

<cite>
**本文引用的文件**   
- [rockit_vdec.c](file://rv1126/rk_pipeline/vdec/rockit_vdec.c)
- [rockit_vdec.h](file://rv1126/rk_pipeline/vdec/rockit_vdec.h)
- [rk_mpi_vdec.h](file://rv1126/rk_pipeline/include/rk_mpi_vdec.h)
- [rk_comm_vdec.h](file://rv1126/rk_pipeline/include/rk_comm_vdec.h)
- [rk_vdec_cmd.h](file://rv1126/rk_pipeline/include/rockchip/rk_vdec_cmd.h)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与质量优化](#性能与质量优化)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：示例流程与最佳实践](#附录示例流程与最佳实践)

## 简介
本技术文档围绕Rockchip MPP的VDEC（Video Decoder）视频解码模块，结合仓库中RV1126平台的封装实现与接口定义，系统阐述以下主题：
- 初始化流程与解码器实例创建
- 支持的解码格式与兼容性说明
- 解码参数配置（输出格式、分辨率适配、色彩空间）
- 解码流程控制（流式解码、随机访问、关键帧定位）
- 性能优化策略（多通道并行、硬件加速、内存优化）
- 解码质量调优（后处理选项、去块滤波、色彩增强）
- 常见问题与资源管理
- 完整示例流程与错误处理最佳实践

## 项目结构
本项目在RV1126平台下对MPP的VDEC进行了高层封装，提供统一的API用于创建解码通道、发送码流、获取解码帧以及释放资源。核心文件组织如下：
- 封装实现层：vdec/rockit_vdec.c/.h
- MPI接口层：include/rk_mpi_vdec.h
- 公共数据结构：include/rk_comm_vdec.h
- 调试查询命令：include/rockchip/rk_vdec_cmd.h

```mermaid
graph TB
subgraph "应用层"
APP["业务应用"]
end
subgraph "封装层"
RKVDEC["RkVdec_S<br/>rockit_vdec.c/.h"]
end
subgraph "MPI接口层"
MPI_VDEC["RK_MPI_VDEC_*<br/>rk_mpi_vdec.h"]
end
subgraph "公共定义层"
COMM_VDEC["VDEC_CHN_ATTR_S/VDEC_STREAM_S等<br/>rk_comm_vdec.h"]
end
subgraph "内核/MPP驱动"
KERNEL["VDEC驱动/MPP内核"]
end
APP --> RKVDEC
RKVDEC --> MPI_VDEC
MPI_VDEC --> COMM_VDEC
COMM_VDEC --> KERNEL
```

图表来源
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rk_mpi_vdec.h:17-53](file://rv1126/rk_pipeline/include/rk_mpi_vdec.h#L17-L53)
- [rk_comm_vdec.h:87-114](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L87-L114)

章节来源
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rk_mpi_vdec.h:17-53](file://rv1126/rk_pipeline/include/rk_mpi_vdec.h#L17-L53)
- [rk_comm_vdec.h:87-114](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L87-L114)

## 核心组件
- RkVdec_S句柄：封装了解码所需的全部参数、回调函数指针及运行时状态，包括输入输出格式、缓冲计数、功能开关等。
- 必需参数RkVdecNeedParam_S：包含源分辨率、通道索引、编码ID、输入模式、输出像素格式、压缩模式等。
- 功能参数RkvdecExParam_S：包含帧缓冲个数、发送缓冲个数、用户内存池开关、隔行扫描开关、时域运动矢量预测开关、显示模式等。
- 媒体数据RkMediaData_S：封装待解码数据、大小、释放回调、EOS标志、超时时间、PTS等。

```mermaid
classDiagram
class RkVdec_S {
+RkVdecNeedParam_S stNeedParam
+RkvdecExParam_S stExParam
+int nChnFd
+MB_POOL nPool
+rockitVdec_send_stream(pMediaData) int
+rockitVdec_get_frame(pHandle, pstFrame, timeout) int
+rockitVdec_get_frameVir(pstFrame, pData, size) int
+rockitVdec_release_frame(pHandle, pstFrame) int
+rockitVdec_reset_vdecChn(pHandle) int
+rockitVdec_get_chnAttr(pHandle, pstAttr, pstParam) int
+rockitVdec_set_chnAttr(pHandle, pstAttr, pstParam) int
+rockitVdec_change_wh(pHandle, width, height) int
+rockitVdec_change_codecId(pHandle, codecId) int
+rockitVdec_set_userPic(pHandle, pUserPic) int
+rockitVdec_show_userPic(pHandle, bInstant) int
+rockitVdec_disShow_userPic(pHandle) int
+rockitVdec_init(pHandle) int
+rockitVdec_uninit(pHandle) int
}
class RkVdecNeedParam_S {
+unsigned int unSrcWidth
+unsigned int unSrcHeight
+int nChnIndex
+RK_CODEC_ID_E enCodecId
+VIDEO_MODE_E eInputMode
+PIXEL_FORMAT_E eOutputPixFmt
+COMPRESS_MODE_E eCompressMode
}
class RkvdecExParam_S {
+unsigned int unFrameBufferCnt
+unsigned int unSendBufferCnt
+RK_BOOL bEnableMbPool
+RK_BOOL bEnableDei
+RK_BOOL bEnableColmv
+VIDEO_DISPLAY_MODE_E eDisPlayMode
}
class RkMediaData_S {
+RkVdec_S* pHandle
+uint8_t* pData
+int nSize
+RK_MPI_MB_FREE_CB pFreeFunCB
+RK_BOOL bEos
+int nTimeMs
+uint64_t nPts
}
RkVdec_S --> RkVdecNeedParam_S : "包含"
RkVdec_S --> RkvdecExParam_S : "包含"
RkVdec_S --> RkMediaData_S : "使用"
```

图表来源
- [rockit_vdec.h:33-181](file://rv1126/rk_pipeline/vdec/rockit_vdec.h#L33-L181)

章节来源
- [rockit_vdec.h:33-181](file://rv1126/rk_pipeline/vdec/rockit_vdec.h#L33-L181)

## 架构总览
VDEC模块通过封装层调用MPI接口，最终由内核/MPP驱动完成硬件解码。典型调用链如下：
- 应用层调用RkVdec_S的方法进行初始化、发送码流、获取帧、释放资源。
- 封装层将上层数据转换为VDEC_STREAM_S并调用RK_MPI_VDEC_SendStream。
- 解码完成后通过RK_MPI_VDEC_GetFrame返回VIDEO_FRAME_INFO_S。
- 支持用户自定义内存池绑定，减少拷贝开销。

```mermaid
sequenceDiagram
participant App as "应用"
participant Vdec as "RkVdec_S"
participant MPI as "RK_MPI_VDEC_*"
participant Kernel as "VDEC驱动/MPP"
App->>Vdec : rockitVdec_alloc(stParam)
Vdec->>Vdec : rockitVdec_init()
Vdec->>MPI : RK_MPI_VDEC_CreateChn(...)
Vdec->>MPI : RK_MPI_VDEC_SetChnParam(...)
Vdec->>MPI : RK_MPI_VDEC_StartRecvStream(...)
loop 解码循环
App->>Vdec : rockitVdec_send_stream(RkMediaData_S)
Vdec->>MPI : RK_MPI_VDEC_SendStream(...)
Vdec->>MPI : RK_MPI_VDEC_GetFrame(..., timeout)
MPI-->>Vdec : VIDEO_FRAME_INFO_S
Vdec-->>App : 返回帧信息
end
App->>Vdec : rockitVdec_uninit()
Vdec->>MPI : RK_MPI_VDEC_StopRecvStream(...)
Vdec->>MPI : RK_MPI_VDEC_DestroyChn(...)
```

图表来源
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_vdec.c:489-529](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L489-L529)
- [rk_mpi_vdec.h:17-53](file://rv1126/rk_pipeline/include/rk_mpi_vdec.h#L17-L53)

## 详细组件分析

### 初始化和实例创建
- 分配句柄：rockitVdec_alloc负责填充必需参数和功能参数，并绑定方法表。
- 初始化：rockitVdec_init设置模块参数、计算帧缓冲大小、创建解码通道、设置通道参数、可选绑定用户内存池、启动接收码流、设置显示模式。
- 反初始化：rockitVdec_uninit停止接收、重置通道、关闭FD、解绑内存池、销毁通道、销毁内存池。

关键点：
- JPEG/MJPEG强制按帧模式输入；其他格式遵循传入的输入模式。
- 支持用户内存池模式以减少拷贝，提升吞吐。
- 根据bEnableColmv决定是否启用时域运动矢量预测，影响H.264/H.265解码行为。

章节来源
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_vdec.c:489-529](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L489-L529)
- [rockit_vdec.c:466-487](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L466-L487)

### 解码参数配置
- 通道属性VDEC_CHN_ATTR_S：包含输入模式、编码类型、宽高、虚拟宽高、缓冲大小和数量、像素格式、压缩模式等。
- 通道参数VDEC_CHN_PARAM_S：区分视频和图片两类，视频类包含去隔行、错误阈值、解码模式、输出顺序、压缩模式、视频格式；图片类包含输出像素格式和透明度。
- 模块参数VDEC_MOD_PARAM_S：控制内存来源、最小缓冲模式、并行模式、最大宽高、切片数、外部内存级别等。

配置要点：
- 输出像素格式与压缩模式需与下游消费端一致。
- 对于JPEG/MJPEG，设置stVdecPictureParam.enPixelFormat；对于视频格式，设置stVdecVideoParam.enCompressMode。
- 可通过enDecMode限制解码帧类型（IPB/IP/I），以节省算力或降低延迟。
- 通过enOutputOrder控制输出顺序（显示顺序或解码顺序）。

章节来源
- [rk_comm_vdec.h:45-72](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L45-L72)
- [rk_comm_vdec.h:87-105](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L87-L105)
- [rk_comm_vdec.h:172-178](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L172-L178)
- [rockit_vdec.c:392-413](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L392-L413)

### 支持的解码格式与兼容性
- 代码中对JPEG/MJPEG采用特殊处理（按帧模式输入），并在图片参数中设置输出像素格式。
- 视频格式（如H.264/H.265/MPEG-4等）走视频参数路径，可配置压缩模式、去隔行、解码模式等。
- 具体支持的编码ID枚举值位于公共头文件中，实际能力取决于芯片与MPP固件版本。

兼容性建议：
- 优先确认目标平台对H.264/H.265/MPEG-4/JPEG/MJPEG的支持情况。
- 若出现不支持的字段或协议，参考VDEC_DECODE_ERROR_S中的错误位进行诊断。

章节来源
- [rockit_vdec.c:326-334](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L326-L334)
- [rockit_vdec.c:392-401](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L392-L401)
- [rk_comm_vdec.h:116-126](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L116-L126)

### 解码流程控制
- 流式解码：默认VIDEO_MODE_STREAM，按码流片段持续送入，适合实时流。
- 帧模式：JPEG/MJPEG强制VIDEO_MODE_FRAME，按帧为单位送入。
- 随机访问与关键帧定位：
  - 通过enDecMode限制解码帧类型，有助于快速定位关键帧。
  - 利用bEndOfFrame/bEndOfStream标记帧边界与流结束，辅助播放器做跳转与恢复。
  - 可使用QueryStatus查询剩余字节/帧数、已解码帧数等状态，辅助同步与回退。

章节来源
- [rk_comm_vdec.h:35-43](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L35-L43)
- [rk_comm_vdec.h:128-139](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L128-L139)
- [rockit_vdec.c:16-55](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L16-L55)

### 内存与缓冲管理
- 帧缓冲与码流缓冲：通过u32FrameBufCnt/u32StreamBufCnt控制队列深度，避免缓冲区溢出。
- 用户内存池：启用bEnableMbPool后，创建MB_POOL并绑定到解码通道，减少拷贝，提高吞吐。
- 内存释放：当pFreeFunCB为空时，解码会拷贝数据，用户需自行释放；非空时内部引用并自动释放。

章节来源
- [rockit_vdec.c:16-55](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L16-L55)
- [rockit_vdec.c:427-451](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L427-L451)
- [rockit_vdec.h:46-68](file://rv1126/rk_pipeline/vdec/rockit_vdec.h#L46-L68)

### 旋转与用户图片插入
- 旋转：通过RK_MPI_VDEC_SetRotation/GetRotation设置/获取旋转角度。
- 用户图片：支持设置静态图片并在解码中断或异常时插入，可选择立即或延迟插入。

章节来源
- [rk_mpi_vdec.h:33-34](file://rv1126/rk_pipeline/include/rk_mpi_vdec.h#L33-L34)
- [rockit_vdec.c:228-305](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L228-L305)

## 依赖关系分析
- 封装层rockit_vdec.c依赖MPI接口层rk_mpi_vdec.h提供的API。
- 数据结构定义集中在rk_comm_vdec.h，被封装层与MPI层共同使用。
- 调试查询命令在rk_vdec_cmd.h中定义，便于运行时状态检查。

```mermaid
graph LR
ROCKIT["rockit_vdec.c/.h"] --> MPI_H["rk_mpi_vdec.h"]
ROCKIT --> COMM["rk_comm_vdec.h"]
DEBUG["rk_vdec_cmd.h"] -.-> ROCKIT
```

图表来源
- [rockit_vdec.c:7-31](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L7-L31)
- [rk_mpi_vdec.h:7-10](file://rv1126/rk_pipeline/include/rk_mpi_vdec.h#L7-L10)
- [rk_comm_vdec.h:7-11](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L7-L11)
- [rk_vdec_cmd.h:23-32](file://rv1126/rk_pipeline/include/rockchip/rk_vdec_cmd.h#L23-L32)

章节来源
- [rockit_vdec.c:7-31](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L7-L31)
- [rk_mpi_vdec.h:7-10](file://rv1126/rk_pipeline/include/rk_mpi_vdec.h#L7-L10)
- [rk_comm_vdec.h:7-11](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L7-L11)
- [rk_vdec_cmd.h:23-32](file://rv1126/rk_pipeline/include/rockchip/rk_vdec_cmd.h#L23-L32)

## 性能与质量优化

### 性能优化策略
- 多通道并行解码：为不同输入流创建多个VDEC通道，合理分配通道索引，充分利用硬件并行能力。
- 硬件加速利用：确保使用MPP内核驱动，避免软件解码路径；必要时调整VDEC_MOD_PARAM_S中的并行模式与外部内存级别。
- 内存优化：
  - 启用用户内存池（bEnableMbPool=true）以减少拷贝。
  - 合理设置u32FrameBufCnt/u32StreamBufCnt，避免缓冲区不足导致的RK_ERR_VDEC_BUF_FULL。
  - 使用bBypassMbBlk直通模式，避免额外拷贝。
- 输入模式选择：
  - 实时流使用VIDEO_MODE_STREAM；JPEG/MJPEG使用VIDEO_MODE_FRAME。
  - 对高延迟场景，适当增大超时时间（建议为帧间隔的4倍），避免阻塞。

章节来源
- [rockit_vdec.c:16-55](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L16-L55)
- [rockit_vdec.c:427-451](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L427-L451)
- [rk_comm_vdec.h:172-178](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L172-L178)

### 解码质量调优
- 去隔行（DEI）：通过bEnableDei开启，适用于隔行扫描源。
- 时域运动矢量预测（TMVP）：通过bEnableColmv控制，影响H.264/H.265的解码效率与质量。
- 输出顺序：enOutputOrder=DISPLAY或DEC，影响B帧输出顺序与显示时序。
- 压缩模式：enCompressMode控制输出是否压缩，需与下游消费端匹配。
- 颜色空间：eOutputPixFmt决定输出像素格式，需与渲染/编码管线一致。

章节来源
- [rockit_vdec.c:403-413](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L403-L413)
- [rk_comm_vdec.h:45-72](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L45-L72)

## 故障排查指南
常见错误与处理：
- RK_ERR_VDEC_BUF_FULL：缓冲区满，建议增大u32FrameBufCnt/u32StreamBufCnt或延长超时时间。
- RK_ERR_VDEC_NOT_SUPPORT：不支持的格式或字段，检查enType/enCodecId与平台能力。
- RK_ERR_VDEC_NOBUF/NOMEM：内存不足，检查内存池配置与系统可用内存。
- 解码错误位：通过VDEC_DECODE_ERROR_S检查s32FormatErr/s32PicSizeErrSet/s32StreamUnsprt等位，定位具体问题。

诊断工具：
- 使用QueryStatus查询通道状态，包括剩余字节/帧数、已解码帧数、宽高等。
- 使用调试查询命令（MPP_DEC_QUERY_*）获取FPS/BPS/工作负载等信息。

章节来源
- [rk_comm_vdec.h:182-210](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L182-L210)
- [rk_comm_vdec.h:128-139](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L128-L139)
- [rk_vdec_cmd.h:23-32](file://rv1126/rk_pipeline/include/rockchip/rk_vdec_cmd.h#L23-L32)

## 结论
本VDEC模块在RV1126平台上提供了稳定高效的视频解码能力，通过对MPP接口的封装，简化了初始化、参数配置、流式解码与资源管理流程。结合实际应用场景，合理配置输出格式、缓冲大小与功能开关，可在保证画质的同时获得更佳的性能表现。建议在集成过程中严格校验平台能力与格式兼容性，并结合状态查询与错误位进行问题定位。

## 附录：示例流程与最佳实践

### 完整解码示例流程
- 分配句柄：rockitVdec_alloc(stParam)，设置必需参数（分辨率、通道索引、编码ID、输入模式、输出像素格式、压缩模式）。
- 初始化解码器：rockitVdec_init()，设置模块参数、计算帧缓冲大小、创建通道、设置通道参数、可选绑定内存池、启动接收码流。
- 解码循环：
  - 构造RkMediaData_S，设置pData/nSize/pFreeFunCB/bEos/nTimeMs/nPts。
  - 调用rockitVdec_send_stream()发送码流。
  - 调用rockitVdec_get_frame()获取解码帧，检查FRAME_FLAG_SNAP_END以识别EOS。
  - 使用rockitVdec_get_frameVir()获取虚拟地址并进行后续处理。
  - 调用rockitVdec_release_frame()释放帧。
- 清理：rockitVdec_uninit()停止接收、重置通道、关闭FD、解绑内存池、销毁通道与内存池。

章节来源
- [rockit_vdec.c:489-529](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L489-L529)
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_vdec.c:59-96](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L59-L96)
- [rockit_vdec.c:466-487](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L466-L487)

### 错误处理最佳实践
- 对所有RK_MPI_*调用返回值进行检查，记录错误码并分类处理。
- 针对RK_ERR_VDEC_BUF_FULL，动态调整超时时间与缓冲计数。
- 遇到不支持的格式或协议，降级到软件解码或提示用户更换码流。
- 使用QueryStatus与调试查询命令监控解码状态，及时发现瓶颈与异常。

章节来源
- [rockit_vdec.c:120-162](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L120-L162)
- [rk_comm_vdec.h:182-210](file://rv1126/rk_pipeline/include/rk_comm_vdec.h#L182-L210)
- [rk_vdec_cmd.h:23-32](file://rv1126/rk_pipeline/include/rockchip/rk_vdec_cmd.h#L23-L32)