# Rockchip MPP媒体处理

<cite>
**本文引用的文件**   
- [rockit_vi.c](file://rv1126/rk_pipeline/vi/rockit_vi.c)
- [rockit_venc.c](file://rv1126/rk_pipeline/venc/rockit_venc.c)
- [rockit_vdec.c](file://rv1126/rk_pipeline/vdec/rockit_vdec.c)
- [rockit_aenc.c](file://rv1126/rk_pipeline/aenc/rockit_aenc.c)
- [rockit_adec.c](file://rv1126/rk_pipeline/adec/rockit_adec.c)
- [rk_mpi.h](file://rv1126/rk_pipeline/include/rockchip/rk_mpi.h)
- [rk_comm_venc.h](file://rv1126/rk_pipeline/include/rk_comm_venc.h)
- [mpp_buffer.h](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h)
</cite>

## 目录
1. [引言](#引言)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与调优](#性能与调优)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)

## 引言
本技术文档面向Rockchip MPP（Media Process Platform）在IPC摄像头系统中的使用，重点围绕VI视频输入、VENC视频编码、VDEC视频解码以及AENC/ADEC音频编解码模块的初始化、通道配置、数据流控制与资源管理。文档同时给出内存池管理、设备句柄生命周期、零拷贝优化、多通道并行等最佳实践，并总结常见问题与调优策略。

## 项目结构
本项目在RV1126平台下提供一套基于MPP的媒体管线封装，关键实现位于：
- vi: 视频输入封装
- venc: 视频编码封装
- vdec: 视频解码封装
- aenc: 音频编码封装
- adec: 音频解码封装
- include/rockchip: MPP接口与公共类型定义

```mermaid
graph TB
subgraph "应用层"
APP["业务应用"]
end
subgraph "媒体管线封装"
VI["VI 封装<br/>rockit_vi.c"]
VENC["VENC 封装<br/>rockit_venc.c"]
VDEC["VDEC 封装<br/>rockit_vdec.c"]
AENC["AENC 封装<br/>rockit_aenc.c"]
ADEC["ADEC 封装<br/>rockit_adec.c"]
end
subgraph "MPP系统"
RK_MPI["MPP API<br/>rk_mpi.h"]
COMM_VENC["公共类型<br/>rk_comm_venc.h"]
MBUF["内存缓冲<br/>mpp_buffer.h"]
end
APP --> VI
VI --> VENC
VDEC --> APP
AENC --> APP
APP --> ADEC
VI --> RK_MPI
VENC --> RK_MPI
VDEC --> RK_MPI
AENC --> RK_MPI
ADEC --> RK_MPI
VENC --> COMM_VENC
VDEC --> MBUF
AENC --> MBUF
ADEC --> MBUF
```

图表来源
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)
- [rockit_venc.c:22-120](file://rv1126/rk_pipeline/venc/rockit_venc.c#L22-L120)
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_aenc.c:9-33](file://rv1126/rk_pipeline/aenc/rockit_aenc.c#L9-L33)
- [rockit_adec.c:17-40](file://rv1126/rk_pipeline/adec/rockit_adec.c#L17-L40)
- [rk_mpi.h:20-32](file://rv1126/rk_pipeline/include/rockchip/rk_mpi.h#L20-L32)
- [rk_comm_venc.h:357-393](file://rv1126/rk_pipeline/include/rk_comm_venc.h#L357-L393)
- [mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)

章节来源
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)
- [rockit_venc.c:22-120](file://rv1126/rk_pipeline/venc/rockit_venc.c#L22-L120)
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_aenc.c:9-33](file://rv1126/rk_pipeline/aenc/rockit_aenc.c#L9-L33)
- [rockit_adec.c:17-40](file://rv1126/rk_pipeline/adec/rockit_adec.c#L17-L40)
- [rk_mpi.h:20-32](file://rv1126/rk_pipeline/include/rockchip/rk_mpi.h#L20-L32)
- [rk_comm_venc.h:357-393](file://rv1126/rk_pipeline/include/rk_comm_venc.h#L357-L393)
- [mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)

## 核心组件
- VI（Video Input）：负责设备与管道绑定、通道属性配置、帧获取与释放、可选GDC校正。
- VENC（Video Encoder）：支持H.264/H.265/JPEG/MJPEG编码，码率控制（CBR/VBR/AVBR）、GOP设置、VUI参数、单包/多包输出、帧内刷新平滑。
- VDEC（Video Decoder）：支持多种格式解码，按帧或流模式输入，用户内存池可选，支持动态宽高/格式切换、用户图片插入。
- AENC（Audio Encoder）：PCM到压缩音频流的编码，支持多通道、采样率、位宽、码率配置。
- ADEC（Audio Decoder）：压缩音频流到PCM的解码，支持阻塞/非阻塞取帧、状态查询、清空缓存。

章节来源
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)
- [rockit_venc.c:22-120](file://rv1126/rk_pipeline/venc/rockit_venc.c#L22-L120)
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_aenc.c:9-33](file://rv1126/rk_pipeline/aenc/rockit_aenc.c#L9-L33)
- [rockit_adec.c:17-40](file://rv1126/rk_pipeline/adec/rockit_adec.c#L17-L40)

## 架构总览
MPP作为底层媒体处理平台，通过统一的API暴露编码器、解码器、音视频I/O能力。上层封装将具体调用细节抽象为更易用的接口，并提供内存池、句柄生命周期管理等保障。

```mermaid
sequenceDiagram
participant App as "应用"
participant VI as "VI封装"
participant VENC as "VENC封装"
participant VDEC as "VDEC封装"
participant AENC as "AENC封装"
participant ADEC as "ADEC封装"
participant MPP as "MPP内核/驱动"
App->>VI : 初始化设备/通道
VI->>MPP : 配置设备/管道/通道
VI-->>App : 返回帧句柄
App->>VENC : 发送帧/获取码流
VENC->>MPP : 编码(含RC/GOP/VUI)
VENC-->>App : 返回码流包
App->>VDEC : 发送码流/获取帧
VDEC->>MPP : 解码(按帧/流模式)
VDEC-->>App : 返回YUV帧
App->>AENC : 发送PCM/获取音频码流
AENC->>MPP : 编码
AENC-->>App : 返回音频包
App->>ADEC : 发送音频码流/获取PCM
ADEC->>MPP : 解码
ADEC-->>App : 返回PCM帧
```

图表来源
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)
- [rockit_venc.c:22-120](file://rv1126/rk_pipeline/venc/rockit_venc.c#L22-L120)
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_aenc.c:9-33](file://rv1126/rk_pipeline/aenc/rockit_aenc.c#L9-L33)
- [rockit_adec.c:17-40](file://rv1126/rk_pipeline/adec/rockit_adec.c#L17-L40)

## 详细组件分析

### VI（视频输入）模块
- 初始化流程
  - 获取设备属性，若未配置则设置设备属性
  - 启用设备并将设备绑定到管道
  - 配置通道属性（分辨率、像素格式、压缩模式、帧率、缓冲区数量等）
  - 启用通道
- 帧数据获取
  - 通过通道获取帧句柄，随后释放帧
- GDC校正（可选）
  - 从配置文件加载FEC参数，创建GDC通道进行畸变校正

```mermaid
flowchart TD
Start(["VI初始化入口"]) --> GetDevAttr["获取设备属性"]
GetDevAttr --> NeedSet{"需要设置设备属性?"}
NeedSet --> |是| SetDevAttr["设置设备属性"]
NeedSet --> |否| EnableDev["启用设备"]
SetDevAttr --> EnableDev
EnableDev --> BindPipe["设备绑定管道"]
BindPipe --> SetChnAttr["配置通道属性"]
SetChnAttr --> EnableChn["启用通道"]
EnableChn --> OptionalGDC["可选: 配置GDC校正"]
OptionalGDC --> Ready(["就绪"])
```

图表来源
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)
- [rockit_vi.c:93-147](file://rv1126/rk_pipeline/vi/rockit_vi.c#L93-L147)

章节来源
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)
- [rockit_vi.c:93-147](file://rv1126/rk_pipeline/vi/rockit_vi.c#L93-L147)

### VENC（视频编码）模块
- 编码协议与码率控制
  - H.264/H.265/JPEG/MJPEG
  - CBR/VBR/AVBR码率模式，GOP长度、统计时间、目标/最大/最小码率
- VUI与时序
  - H.264/H.265 VUI时间信息设置，固定帧率标志与时钟刻度
- 单包/多包输出
  - 根据编码格式设置u32OneStreamBuffer，控制SPS/PPS/SEI是否组合到I帧
- 码流平滑与帧内刷新
  - 根据平滑等级计算每帧刷新的宏块行数/列数，降低码率波动
- QP与质量映射
  - 根据图像质量级别映射QP范围、Qfactor范围，平衡清晰度与码率

```mermaid
classDiagram
class RkVenc_S {
+stNeedParam
+stExParam
+rockitVenc_h264_attr_fill()
+rockitVenc_h265_attr_fill()
+rockitVenc_jpeg_attr_fill()
+rockitVenc_mjpeg_attr_fill()
+rockitVenc_set_codec_type_attr()
+rockitVenc_rc_param_fill()
+rockitVenc_set_intraRefresh()
}
class VENC_CHN_ATTR_S {
+stVencAttr
+stRcAttr
+stGopAttr
}
class VENC_RC_PARAM_S {
+stParamH264
+stParamH265
+stParamMjpeg
}
RkVenc_S --> VENC_CHN_ATTR_S : "填充/设置"
RkVenc_S --> VENC_RC_PARAM_S : "高级参数"
```

图表来源
- [rockit_venc.c:22-120](file://rv1126/rk_pipeline/venc/rockit_venc.c#L22-L120)
- [rockit_venc.c:186-244](file://rv1126/rk_pipeline/venc/rockit_venc.c#L186-L244)
- [rockit_venc.c:330-597](file://rv1126/rk_pipeline/venc/rockit_venc.c#L330-L597)
- [rk_comm_venc.h:357-393](file://rv1126/rk_pipeline/include/rk_comm_venc.h#L357-L393)

章节来源
- [rockit_venc.c:22-120](file://rv1126/rk_pipeline/venc/rockit_venc.c#L22-L120)
- [rockit_venc.c:186-244](file://rv1126/rk_pipeline/venc/rockit_venc.c#L186-L244)
- [rockit_venc.c:330-597](file://rv1126/rk_pipeline/venc/rockit_venc.c#L330-L597)
- [rk_comm_venc.h:357-393](file://rv1126/rk_pipeline/include/rk_comm_venc.h#L357-L393)

### VDEC（视频解码）模块
- 初始化流程
  - 设置模块参数（MB源为用户或私有）
  - 计算解码帧缓冲大小，创建解码通道
  - 设置通道参数（压缩模式、输出顺序、DEI开关等）
  - 可选创建并绑定用户内存池
  - 启动接收码流，设置显示模式
- 数据流
  - 发送码流（支持直通/拷贝模式），超时建议为通道帧间隔的4倍
  - 获取解码帧，检测EOS帧并释放
  - 支持动态改变宽高、解码格式、插入用户图片

```mermaid
sequenceDiagram
participant App as "应用"
participant VDEC as "VDEC封装"
participant MPP as "MPP"
App->>VDEC : 初始化(宽度/高度/格式/模式)
VDEC->>MPP : SetModParam/CreateChn/SetChnParam
VDEC->>MPP : StartRecvStream
App->>VDEC : 发送码流(SendStream)
VDEC->>MPP : SendStream
VDEC-->>App : 获取帧(GetFrame)
App->>VDEC : 释放帧(ReleaseFrame)
```

图表来源
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_vdec.c:18-57](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L18-L57)

章节来源
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_vdec.c:18-57](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L18-L57)

### AENC（音频编码）模块
- 初始化
  - 设置编码类型、通道数、采样率、位宽、码率
  - 创建编码通道，获取FD
- 数据流
  - 发送PCM帧（支持bypass模式），获取编码后的音频流
  - 释放编码帧

章节来源
- [rockit_aenc.c:9-33](file://rv1126/rk_pipeline/aenc/rockit_aenc.c#L9-L33)
- [rockit_aenc.c:40-75](file://rv1126/rk_pipeline/aenc/rockit_aenc.c#L40-L75)
- [rockit_aenc.c:77-99](file://rv1126/rk_pipeline/aenc/rockit_aenc.c#L77-L99)

### ADEC（音频解码）模块
- 初始化
  - 设置解码类型、模式、缓冲计数/大小
  - 创建解码通道
- 数据流
  - 发送码流结束标识
  - 发送音频码流（bypass模式），获取PCM帧
  - 查询通道状态、清空缓存、释放帧

章节来源
- [rockit_adec.c:17-40](file://rv1126/rk_pipeline/adec/rockit_adec.c#L17-L40)
- [rockit_adec.c:60-65](file://rv1126/rk_pipeline/adec/rockit_adec.c#L60-L65)
- [rockit_adec.c:73-102](file://rv1126/rk_pipeline/adec/rockit_adec.c#L73-L102)
- [rockit_adec.c:109-119](file://rv1126/rk_pipeline/adec/rockit_adec.c#L109-L119)
- [rockit_adec.c:127-137](file://rv1126/rk_pipeline/adec/rockit_adec.c#L127-L137)
- [rockit_adec.c:146-156](file://rv1126/rk_pipeline/adec/rockit_adec.c#L146-L156)

## 依赖关系分析
- VI依赖RK_MPI_VI系列接口完成设备/管道/通道配置与帧操作
- VENC依赖RK_MPI_VENC系列接口，结合公共类型定义（VENC_CHN_ATTR_S、VENC_RC_PARAM_S等）完成编码参数配置
- VDEC依赖RK_MPI_VDEC系列接口，结合内存缓冲接口（MB）完成解码数据流
- AENC/ADEC依赖RK_MPI_AENC/RK_MPI_ADEC系列接口，结合MB完成音频数据零拷贝

```mermaid
graph LR
VI["VI封装"] --> RK_MPI_VI["RK_MPI_VI_*"]
VENC["VENC封装"] --> RK_MPI_VENC["RK_MPI_VENC_*"]
VENC --> COMM_VENC["VENC公共类型"]
VDEC["VDEC封装"] --> RK_MPI_VDEC["RK_MPI_VDEC_*"]
VDEC --> MB["MB缓冲接口"]
AENC["AENC封装"] --> RK_MPI_AENC["RK_MPI_AENC_*"]
AENC --> MB
ADEC["ADEC封装"] --> RK_MPI_ADEC["RK_MPI_ADEC_*"]
ADEC --> MB
```

图表来源
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)
- [rockit_venc.c:22-120](file://rv1126/rk_pipeline/venc/rockit_venc.c#L22-L120)
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_aenc.c:9-33](file://rv1126/rk_pipeline/aenc/rockit_aenc.c#L9-L33)
- [rockit_adec.c:17-40](file://rv1126/rk_pipeline/adec/rockit_adec.c#L17-L40)
- [rk_comm_venc.h:357-393](file://rv1126/rk_pipeline/include/rk_comm_venc.h#L357-L393)
- [mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)

章节来源
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)
- [rockit_venc.c:22-120](file://rv1126/rk_pipeline/venc/rockit_venc.c#L22-L120)
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_aenc.c:9-33](file://rv1126/rk_pipeline/aenc/rockit_aenc.c#L9-L33)
- [rockit_adec.c:17-40](file://rv1126/rk_pipeline/adec/rockit_adec.c#L17-L40)
- [rk_comm_venc.h:357-393](file://rv1126/rk_pipeline/include/rk_comm_venc.h#L357-L393)
- [mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)

## 性能与调优
- 多通道并行处理
  - 为每个VI/VENC/VDEC/AENC/ADEC通道独立分配句柄，避免共享状态竞争
  - 合理设置各通道的缓冲队列深度（如VI u32BufCount、VENC stream buffer count、VDEC frame/stream buffer counts）
- 零拷贝优化
  - 使用MB_EXT_CONFIG将用户数据直接包装为MB，设置bBypassMbBlk为TRUE，减少拷贝
  - 在VENC/VDEC/AENC/ADEC中尽量复用MB池，避免频繁分配释放
- 硬件加速利用
  - 使用VENC的硬件编码路径，开启参考帧共享以节省内存（注意对超大帧重编的影响）
  - 使用VDEC的用户内存池（MB_SOURCE_USER）以降低系统开销
- 码率与质量平衡
  - 根据场景选择CBR/VBR/AVBR；在VBR模式下可提升动态场景质量
  - 调整图像质量级别与QP范围，平衡清晰度与码率稳定性
  - 启用帧内刷新（Intra Refresh）平滑码率，降低突发码率导致的网络抖动
- 时序与延迟
  - VDEC发送码流超时建议为通道帧间隔的4倍，避免BUF_FULL错误
  - 合理设置VENC GOP长度与VUI时间信息，确保播放器时序稳定

章节来源
- [rockit_venc.c:330-597](file://rv1126/rk_pipeline/venc/rockit_venc.c#L330-L597)
- [rockit_venc.c:629-740](file://rv1126/rk_pipeline/venc/rockit_venc.c#L629-L740)
- [rockit_vdec.c:18-57](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L18-L57)
- [rockit_vdec.c:307-463](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L307-L463)
- [rockit_aenc.c:40-75](file://rv1126/rk_pipeline/aenc/rockit_aenc.c#L40-L75)
- [rockit_adec.c:73-102](file://rv1126/rk_pipeline/adec/rockit_adec.c#L73-L102)

## 故障排查指南
- 编码质量调优
  - 现象：画面模糊或码率过高
  - 排查：检查图像质量级别与QP范围映射，确认CBR/VBR模式与目标码率匹配
  - 参考：[rockit_venc.c:330-597](file://rv1126/rk_pipeline/venc/rockit_venc.c#L330-L597)
- 解码延迟优化
  - 现象：播放卡顿或首帧延迟大
  - 排查：增大VDEC帧/流缓冲数量，调整SendStream超时，避免BUF_FULL
  - 参考：[rockit_vdec.c:18-57](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L18-L57)
- 内存溢出处理
  - 现象：进程崩溃或无法分配MB
  - 排查：检查MB池大小与数量，确保用户模式MB池正确绑定到VDEC通道
  - 参考：[rockit_vdec.c:427-451](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L427-L451), [mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)
- 设备/通道状态异常
  - 现象：Enable/Disable失败或Get/Set属性失败
  - 排查：确认设备已启用且已绑定管道，通道属性先于使能设置
  - 参考：[rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)

章节来源
- [rockit_venc.c:330-597](file://rv1126/rk_pipeline/venc/rockit_venc.c#L330-L597)
- [rockit_vdec.c:18-57](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L18-L57)
- [rockit_vdec.c:427-451](file://rv1126/rk_pipeline/vdec/rockit_vdec.c#L427-L451)
- [rockit_vi.c:152-236](file://rv1126/rk_pipeline/vi/rockit_vi.c#L152-L236)
- [mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)

## 结论
通过对VI/VENC/VDEC/AENC/ADEC模块的系统化封装与参数调优，可在Rockchip MPP平台上实现高效稳定的音视频采集、编码、解码与传输。实践中应重点关注：
- 合理的通道与缓冲配置，避免资源竞争与溢出
- 零拷贝与内存池复用，降低CPU与内存压力
- 码率控制与帧内刷新，平衡画质与码率稳定性
- 严格的句柄生命周期管理，防止资源泄漏