# MPP系统管理与优化

<cite>
**本文引用的文件**   
- [Hi3516/hi_pipeline/mpp/common/mpp_sys.c](file://Hi3516/hi_pipeline/mpp/common/mpp_sys.c)
- [Hi3516/hi_pipeline/mpp/common/mpp_sys.h](file://Hi3516/hi_pipeline/mpp/common/mpp_sys.h)
- [Hi3516/hi_pipeline/common/mpi_buf.c](file://Hi3516/hi_pipeline/common/mpi_buf.c)
- [Hi3516/hi_pipeline/common/mpi_buf.h](file://Hi3516/hi_pipeline/common/mpi_buf.h)
- [Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c](file://Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c)
- [rv1126/rk_pipeline/include/rockchip/mpp_buffer.h](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h)
- [rv1126/rk_pipeline/include/rockchip/mpp_log.h](file://rv1126/rk_pipeline/include/rockchip/mpp_log.h)
- [Hi3516/share/cam_share/utils/cpp_base/memoryso/memory_leak.cpp](file://Hi3516/share/cam_share/utils/cpp_base/memoryso/memory_leak.cpp)
- [Hi3516/hi3516_ipc/sample_aidetect/sample_aidetect.c](file://Hi3516/hi3516_ipc/sample_aidetect/sample_aidetect.c)
- [rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.h](file://rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.h)
- [rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp](file://rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp)
- [Hi3516/ipc_platform/lib/agent++/include/agent_pp/threads.h](file://Hi3516/ipc_platform/lib/agent++/include/agent_pp/threads.h)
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
本技术文档面向Rockchip MPP（多媒体处理平台）在IPC摄像头系统中的管理与优化，围绕以下主题展开：
- 系统初始化与生命周期管理：系统启动、模块加载、优雅关闭
- 内存管理机制：内存池分配、共享内存使用、内存泄漏检测
- 设备句柄管理：资源分配、引用计数、句柄释放
- 多线程安全机制：线程同步、锁机制、并发访问控制
- 性能监控工具：CPU使用率统计、内存占用分析、性能瓶颈识别
- 调试技巧：日志记录、错误追踪、性能分析
- 常见问题与稳定性优化：资源竞争、死锁检测、系统级优化策略

## 项目结构
本项目包含多平台适配代码，其中与MPP系统管理直接相关的核心路径位于Hi3516的hi_pipeline和sample_comm_sys实现中；同时rv1126平台的mpp_buffer接口提供了统一的缓冲抽象。整体结构如下：
- Hi3516/hi_pipeline/mpp/common：封装MPP系统、VB缓存池、音频模块的初始化与配置
- Hi3516/hi_pipeline/common：通用数据缓冲区封装
- Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c：系统级初始化流程、VB配置、模块绑定/解绑
- rv1126/rk_pipeline/include/rockchip/mpp_buffer.h：MPP缓冲对象与同步宏定义
- 诊断与性能：thread_performance_registry提供低开销原子统计；sample_aidetect提供CPU/进程内存采样
- 线程与同步：agent++线程库提供Synchronized/Lock/Thread等基础能力

```mermaid
graph TB
subgraph "应用层"
APP["业务应用<br/>流媒体/AI推理"]
end
subgraph "MPP系统封装"
MPP_SYS["mpp_sys.c/h<br/>系统/VB/音频接口"]
SAMPLE_COMM["sample_comm_sys.c<br/>系统初始化/绑定/解绑"]
MPI_BUF["mpi_buf.c/h<br/>数据缓冲区封装"]
end
subgraph "底层驱动与SDK"
SS_MPI["ss_mpi_*<br/>系统/VB/音频API"]
RK_MPP["mpp_buffer.h<br/>缓冲对象/同步宏"]
end
APP --> MPP_SYS
APP --> SAMPLE_COMM
MPP_SYS --> SS_MPI
SAMPLE_COMM --> SS_MPI
SAMPLE_COMM --> RK_MPP
MPI_BUF --> APP
```

**图示来源** 
- [Hi3516/hi_pipeline/mpp/common/mpp_sys.c:12-60](file://Hi3516/hi_pipeline/mpp/common/mpp_sys.c#L12-L60)
- [Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c:231-453](file://Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c#L231-L453)
- [rv1126/rk_pipeline/include/rockchip/mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)

**章节来源**
- [Hi3516/hi_pipeline/mpp/common/mpp_sys.c:12-60](file://Hi3516/hi_pipeline/mpp/common/mpp_sys.c#L12-L60)
- [Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c:231-453](file://Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c#L231-L453)

## 核心组件
- MPP系统控制接口：提供系统初始化/去初始化、VB缓存池配置与初始化、音频模块初始化/去初始化
- 系统公共模块：负责VB配置、系统初始化顺序、模块绑定/解绑、信号处理与IO映射
- 数据缓冲区封装：统一分配/释放用户态数据缓冲区
- MPP缓冲抽象：提供缓冲类型、地址、fd/hnd/index等元信息以及同步宏

**章节来源**
- [Hi3516/hi_pipeline/mpp/common/mpp_sys.h:30-84](file://Hi3516/hi_pipeline/mpp/common/mpp_sys.h#L30-L84)
- [Hi3516/hi_pipeline/common/mpi_buf.h:20-30](file://Hi3516/hi_pipeline/common/mpi_buf.h#L20-L30)
- [rv1126/rk_pipeline/include/rockchip/mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)

## 架构总览
MPP系统在应用层通过封装接口进行系统级初始化与资源管理，底层调用ss_mpi_*系列API完成具体硬件模块的控制。系统初始化遵循“先VB后系统”的顺序，确保视频缓存池可用后再启用系统模块。模块间的数据通路通过VI-VPSS-VENC等通道绑定建立。

```mermaid
sequenceDiagram
participant App as "应用"
participant SysWrap as "mppSys_init/uninit"
participant VBWrap as "mppVb_set_cfg/init/uninit"
participant AudioWrap as "mppAudio_init/uninit"
participant SS as "ss_mpi_* API"
App->>VBWrap : 设置VB配置
VBWrap->>SS : ss_mpi_vb_set_cfg()
App->>VBWrap : 初始化VB
VBWrap->>SS : ss_mpi_vb_init()
App->>SysWrap : 初始化系统
SysWrap->>SS : ss_mpi_sys_init()
App->>AudioWrap : 初始化音频
AudioWrap->>SS : ss_mpi_audio_init()
Note over App,SS : 运行阶段：模块绑定/解绑、数据流处理
App->>AudioWrap : 去初始化音频
AudioWrap->>SS : ss_mpi_audio_exit()
App->>SysWrap : 去初始化系统
SysWrap->>SS : ss_mpi_sys_exit()
App->>VBWrap : 去初始化VB
VBWrap->>SS : ss_mpi_vb_exit()
```

**图示来源** 
- [Hi3516/hi_pipeline/mpp/common/mpp_sys.c:12-60](file://Hi3516/hi_pipeline/mpp/common/mpp_sys.c#L12-L60)
- [Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c:231-306](file://Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c#L231-L306)

## 详细组件分析

### 系统初始化与生命周期管理
- 初始化顺序：先VB配置与初始化，再系统初始化，最后音频模块初始化
- 优雅关闭：按相反顺序去初始化，确保资源正确释放
- 补充配置：支持VB补充配置以启用特定功能（如BNR/Mask）
- 模块绑定/解绑：VI到VPSS、VI到VENC、VPSS到VENC的绑定/解绑接口

```mermaid
flowchart TD
Start(["开始"]) --> SetVB["设置VB配置<br/>ss_mpi_vb_set_cfg"]
SetVB --> InitVB["初始化VB<br/>ss_mpi_vb_init"]
InitVB --> InitSys["初始化系统<br/>ss_mpi_sys_init"]
InitSys --> InitAudio["初始化音频<br/>ss_mpi_audio_init"]
InitAudio --> Run["运行阶段：绑定/解绑/数据处理"]
Run --> ExitAudio["去初始化音频<br/>ss_mpi_audio_exit"]
ExitAudio --> ExitSys["去初始化系统<br/>ss_mpi_sys_exit"]
ExitSys --> ExitVB["去初始化VB<br/>ss_mpi_vb_exit"]
ExitVB --> End(["结束"])
```

**图示来源** 
- [Hi3516/hi_pipeline/mpp/common/mpp_sys.c:12-60](file://Hi3516/hi_pipeline/mpp/common/mpp_sys.c#L12-L60)
- [Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c:231-453](file://Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c#L231-L453)

**章节来源**
- [Hi3516/hi_pipeline/mpp/common/mpp_sys.c:12-60](file://Hi3516/hi_pipeline/mpp/common/mpp_sys.c#L12-L60)
- [Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c:231-453](file://Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c#L231-L453)

### 内存管理机制
- VB缓存池：通过ot_vb_cfg配置块大小与数量，初始化后供各模块使用
- 用户态缓冲：mpiBuf_init分配并清零内存，mpiBuf_uninit释放
- 共享内存映射：sample_sys_io_mmap将物理地址映射为虚拟地址，便于跨模块共享
- MPP缓冲对象：MppBufferInfo统一描述缓冲类型、尺寸、指针、fd/hnd/index等元信息
- 内存泄漏检测：Memory_Leak_Check包装malloc/free，记录分配点与地址列表，辅助定位泄漏

```mermaid
classDiagram
class MpiBuf_S {
+pData : 指针
+u32Len : 长度
+u32Size : 容量
+mpiBuf_init(size)
+mpiBuf_uninit()
}
class MppBufferInfo {
+type : 缓冲类型
+size : 大小
+ptr : 虚拟地址
+hnd : 句柄
+fd : 文件描述符
+index : 索引
}
class Memory_Leak_Check {
+sdk_malloc(length, file, func, line)
-list_lock : 互斥量
-listCheckHandle : 分配记录表
}
MpiBuf_S --> Memory_Leak_Check : "可选集成"
MppBufferInfo <.. MpiBuf_S : "可替换为MPP缓冲"
```

**图示来源** 
- [Hi3516/hi_pipeline/common/mpi_buf.h:20-30](file://Hi3516/hi_pipeline/common/mpi_buf.h#L20-L30)
- [Hi3516/hi_pipeline/common/mpi_buf.c:13-36](file://Hi3516/hi_pipeline/common/mpi_buf.c#L13-L36)
- [rv1126/rk_pipeline/include/rockchip/mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)
- [Hi3516/share/cam_share/utils/cpp_base/memoryso/memory_leak.cpp:48-85](file://Hi3516/share/cam_share/utils/cpp_base/memoryso/memory_leak.cpp#L48-L85)

**章节来源**
- [Hi3516/hi_pipeline/common/mpi_buf.c:13-36](file://Hi3516/hi_pipeline/common/mpi_buf.c#L13-L36)
- [rv1126/rk_pipeline/include/rockchip/mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)
- [Hi3516/share/cam_share/utils/cpp_base/memoryso/memory_leak.cpp:48-85](file://Hi3516/share/cam_share/utils/cpp_base/memoryso/memory_leak.cpp#L48-L85)

### 设备句柄管理
- 引用计数：media_device_ref/media_device_unref提供设备实例的引用计数管理，防止过早释放
- 句柄服务：win_object_handle_service/win_iocp_handle_service提供句柄构造/销毁/关闭/释放/取消等操作
- 资源生命周期：句柄创建后需显式close/release，避免资源泄漏

```mermaid
classDiagram
class MediaDevice {
+ref_count : 引用计数
+media_device_ref()
+media_device_unref()
}
class WinObjectHandleService {
+construct()
+destroy()
+close()
+release()
+cancel()
}
class WinIOCPServerHandleService {
+assign()
+is_open()
+native_handle()
+move_construct()
+move_assign()
}
MediaDevice <.. WinObjectHandleService : "可能作为底层资源"
WinObjectHandleService <.. WinIOCPServerHandleService : "不同平台实现"
```

**图示来源** 
- [rv1126/rk_pipeline/include/rockchip/common/mediactl/mediactl.h:82-101](file://rv1126/rk_pipeline/include/rockchip/common/mediactl/mediactl.h#L82-L101)
- [Hi3516/share/ipc_share/shared_library/asio/asio/detail/win_object_handle_service.hpp:89-129](file://Hi3516/share/ipc_share/shared_library/asio/asio/detail/win_object_handle_service.hpp#L89-L129)
- [Hi3516/share/ipc_share/shared_library/asio/asio/detail/win_iocp_handle_service.hpp:87-125](file://Hi3516/share/ipc_share/shared_library/asio/asio/detail/win_iocp_handle_service.hpp#L87-L125)

**章节来源**
- [rv1126/rk_pipeline/include/rockchip/common/mediactl/mediactl.h:82-101](file://rv1126/rk_pipeline/include/rockchip/common/mediactl/mediactl.h#L82-L101)
- [Hi3516/share/ipc_share/shared_library/asio/asio/detail/win_object_handle_service.hpp:89-129](file://Hi3516/share/ipc_share/shared_library/asio/asio/detail/win_object_handle_service.hpp#L89-L129)
- [Hi3516/share/ipc_share/shared_library/asio/asio/detail/win_iocp_handle_service.hpp:87-125](file://Hi3516/share/ipc_share/shared_library/asio/asio/detail/win_iocp_handle_service.hpp#L87-L125)

### 多线程安全机制
- 线程与同步：agent++提供Synchronized、Lock、Thread、ThreadManager等基础类，支持wait/notify/全局同步
- 原子统计：thread_performance_registry使用std::atomic与compare_exchange_weak实现无锁或低锁开销的性能统计
- 并发访问控制：热路径仅做原子累加与直方图更新，低频报告线程读取快照并重置

```mermaid
classDiagram
class Synchronized {
+wait()
+wait(timeout)
+notify()
+notify_all()
}
class Lock {
+wait(timeout)
+notify()
-sync : Synchronized&
}
class Thread {
+run()
+start()
+join()
}
class CThreadPerformanceRegistry {
+record_elapsed(probe, metric, us)
+record_result(probe, success, timeout)
+snapshot_and_reset(out, count)
-astProbeData[]
-update_max(atomic, value)
}
Lock --> Synchronized : "组合"
Thread --> Synchronized : "继承"
CThreadPerformanceRegistry ..> Synchronized : "可选同步"
```

**图示来源** 
- [Hi3516/ipc_platform/lib/agent++/include/agent_pp/threads.h:121-173](file://Hi3516/ipc_platform/lib/agent++/include/agent_pp/threads.h#L121-L173)
- [Hi3516/ipc_platform/lib/agent++/include/agent_pp/threads.h:268-295](file://Hi3516/ipc_platform/lib/agent++/include/agent_pp/threads.h#L268-L295)
- [rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.h:155-184](file://rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.h#L155-L184)
- [rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp:65-99](file://rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp#L65-L99)

**章节来源**
- [Hi3516/ipc_platform/lib/agent++/include/agent_pp/threads.h:121-173](file://Hi3516/ipc_platform/lib/agent++/include/agent_pp/threads.h#L121-L173)
- [rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp:65-99](file://rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp#L65-L99)

### 性能监控与调试
- CPU使用率统计：sample_aidetect通过读取系统/进程CPU时间差计算百分比
- 进程内存占用：读取/proc/[pid]/status或类似接口获取VmRSS等指标
- 日志系统：mpp_log/mpp_err提供分级日志输出，便于运行时诊断
- 性能注册表：CThreadPerformanceRegistry提供低开销原子统计，支持快照导出

```mermaid
flowchart TD
A["采集周期开始"] --> B["读取系统CPU时间"]
B --> C["读取进程CPU时间"]
C --> D["休眠1秒"]
D --> E["再次读取系统/进程CPU时间"]
E --> F["计算增量与总时间"]
F --> G["计算CPU使用率百分比"]
G --> H["输出统计结果"]
```

**图示来源** 
- [Hi3516/hi3516_ipc/sample_aidetect/sample_aidetect.c:161-178](file://Hi3516/hi3516_ipc/sample_aidetect/sample_aidetect.c#L161-L178)

**章节来源**
- [Hi3516/hi3516_ipc/sample_aidetect/sample_aidetect.c:161-178](file://Hi3516/hi3516_ipc/sample_aidetect/sample_aidetect.c#L161-L178)
- [rv1126/rk_pipeline/include/rockchip/mpp_log.h:55-76](file://rv1126/rk_pipeline/include/rockchip/mpp_log.h#L55-L76)
- [rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.h:155-184](file://rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.h#L155-L184)

## 依赖关系分析
- mpp_sys.c依赖ss_mpi_*系列API完成系统/VB/音频控制
- sample_comm_sys.c依赖ss_mpi_*进行系统初始化、VB配置、模块绑定/解绑
- mpi_buf.c依赖标准库分配内存，提供统一缓冲封装
- mpp_buffer.h提供MPP缓冲抽象，供上层统一操作
- thread_performance_registry依赖原子变量与直方桶统计，提供低开销性能采集

```mermaid
graph LR
MPP_SYS["mpp_sys.c"] --> SS_MPI["ss_mpi_*"]
SAMPLE_COMM["sample_comm_sys.c"] --> SS_MPI
MPI_BUF["mpi_buf.c"] --> STD["标准库"]
MPP_BUFFER["mpp_buffer.h"] --> APP["上层应用"]
PERF_REG["thread_performance_registry.*"] --> ATOMIC["std::atomic"]
```

**图示来源** 
- [Hi3516/hi_pipeline/mpp/common/mpp_sys.c:12-60](file://Hi3516/hi_pipeline/mpp/common/mpp_sys.c#L12-L60)
- [Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c:231-453](file://Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c#L231-L453)
- [Hi3516/hi_pipeline/common/mpi_buf.c:13-36](file://Hi3516/hi_pipeline/common/mpi_buf.c#L13-L36)
- [rv1126/rk_pipeline/include/rockchip/mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)
- [rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp:65-99](file://rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp#L65-L99)

**章节来源**
- [Hi3516/hi_pipeline/mpp/common/mpp_sys.c:12-60](file://Hi3516/hi_pipeline/mpp/common/mpp_sys.c#L12-L60)
- [Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c:231-453](file://Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c#L231-L453)
- [Hi3516/hi_pipeline/common/mpi_buf.c:13-36](file://Hi3516/hi_pipeline/common/mpi_buf.c#L13-L36)
- [rv1126/rk_pipeline/include/rockchip/mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)
- [rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp:65-99](file://rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp#L65-L99)

## 性能考量
- 初始化顺序对性能的影响：先VB后系统，避免后续模块因缓存不可用而重试或失败
- 缓冲复用与对齐：合理设置VB块大小与数量，减少碎片与拷贝
- 原子统计的热路径优化：使用relaxed语义与CAS更新最大值，降低锁开销
- I/O映射与页对齐：mmap时按页对齐，避免频繁映射/解映射带来的开销

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 资源竞争：检查模块绑定/解绑是否成对出现，避免重复绑定或提前解绑
- 死锁检测：确认Lock/Synchronized的使用范围，避免长时间持有锁；使用超时等待
- 内存泄漏：启用Memory_Leak_Check，结合分配点信息定位未释放内存
- 性能瓶颈：通过thread_performance_registry导出快照，分析耗时分布与直方图峰值
- 日志定位：使用mpp_log/mpp_err输出关键路径状态，结合系统/进程CPU与内存统计定位问题

**章节来源**
- [Hi3516/share/cam_share/utils/cpp_base/memoryso/memory_leak.cpp:48-85](file://Hi3516/share/cam_share/utils/cpp_base/memoryso/memory_leak.cpp#L48-L85)
- [rv1126/rk_pipeline/include/rockchip/mpp_log.h:55-76](file://rv1126/rk_pipeline/include/rockchip/mpp_log.h#L55-L76)
- [rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.h:155-184](file://rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.h#L155-L184)

## 结论
通过对MPP系统初始化与生命周期、内存管理、设备句柄、多线程安全、性能监控与调试的系统化梳理，可在IPC摄像头系统中实现稳定高效的音视频处理流水线。建议在生产环境中启用内存泄漏检测与性能注册表，结合日志与CPU/内存统计进行持续优化。

[本节为总结性内容，不直接分析具体文件]

## 附录
- 常用API路径参考：
  - 系统/VB/音频初始化与去初始化：[Hi3516/hi_pipeline/mpp/common/mpp_sys.c:12-60](file://Hi3516/hi_pipeline/mpp/common/mpp_sys.c#L12-L60)
  - 系统初始化流程与模块绑定：[Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c:231-453](file://Hi3516/hi_pipeline/mpp/common/sample_comm_sys.c#L231-L453)
  - 数据缓冲区封装：[Hi3516/hi_pipeline/common/mpi_buf.c:13-36](file://Hi3516/hi_pipeline/common/mpi_buf.c#L13-L36)
  - MPP缓冲抽象：[rv1126/rk_pipeline/include/rockchip/mpp_buffer.h:154-183](file://rv1126/rk_pipeline/include/rockchip/mpp_buffer.h#L154-L183)
  - 性能统计注册表：[rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp:65-99](file://rv1126/share/ipc_share/standard/diagnostics/thread_performance_registry.cpp#L65-L99)
  - 线程与同步基础：[Hi3516/ipc_platform/lib/agent++/include/agent_pp/threads.h:121-173](file://Hi3516/ipc_platform/lib/agent++/include/agent_pp/threads.h#L121-L173)