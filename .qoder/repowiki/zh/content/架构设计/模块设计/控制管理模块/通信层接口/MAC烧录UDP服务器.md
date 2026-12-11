# MAC烧录UDP服务器

<cite>
**本文引用的文件**   
- [burn_mac_udp_server.cpp](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp)
- [burn_mac_udp_server.h](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.h)
- [action_code.h](file://Hi3516/share/ipc_share/common/action_code.h)
- [network_manage.cpp](file://Hi3516/share/ipc_share/control/business/network/network_manage.cpp)
- [network_task.cpp](file://Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与并发特性](#性能与并发特性)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：协议与接口说明](#附录协议与接口说明)

## 简介
本文件为“MAC烧录UDP服务器”的完整技术文档，面向产线烧录工具与系统集成人员。内容涵盖：
- UDP通信协议定义（帧格式、校验机制）
- 查询与设置流程的状态管理、错误处理与进度反馈
- MAC地址合规性检测与持久化策略
- 安全验证、权限控制与审计日志现状
- 批量处理能力与限制
- 使用示例、脚本思路与调试建议

## 项目结构
该功能位于IPC平台控制层，核心实现由一个单例类提供UDP服务，配合网络管理与任务子系统完成状态上报与Web集成。

```mermaid
graph TB
subgraph "控制层"
Burn["CBurnMacUdpServer<br/>UDP接收与处理"]
NetMgr["CNetworkManage<br/>网卡信息/校验"]
TaskNet["Task::Network<br/>MAC校验任务"]
Web["CWebServer<br/>结果推送"]
end
subgraph "系统层"
OSNet["os_networkunque_*<br/>UDP收发"]
Sys["SystemManage<br/>重启"]
end
Burn --> OSNet
Burn --> NetMgr
Burn --> Web
Burn --> Sys
TaskNet --> NetMgr
```

图表来源
- [burn_mac_udp_server.cpp:25-61](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L25-L61)
- [burn_mac_udp_server.cpp:144-201](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L144-L201)
- [network_manage.cpp:1492-1517](file://Hi3516/share/ipc_share/control/business/network/network_manage.cpp#L1492-L1517)
- [network_task.cpp:292-333](file://Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp#L292-L333)

章节来源
- [burn_mac_udp_server.h:19-50](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.h#L19-L50)
- [action_code.h:28-28](file://Hi3516/share/ipc_share/common/action_code.h#L28-L28)

## 核心组件
- CBurnMacUdpServer：单例UDP服务器，负责监听端口、解析帧、分发到查询或设置处理逻辑，并写配置、通知Web、触发重启。
- CNetworkManage：提供网卡信息获取、MAC地址合规性检查等能力。
- Task::Network：在Web侧暴露MAC校验接口，内部调用网络管理或UDP服务器状态。
- SystemManage：设备重启入口。
- CWebServer：将烧录结果以JSON形式推送到Web前端。

章节来源
- [burn_mac_udp_server.cpp:25-61](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L25-L61)
- [network_manage.cpp:1492-1517](file://Hi3516/share/ipc_share/control/business/network/network_manage.cpp#L1492-L1517)
- [network_task.cpp:292-333](file://Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp#L292-L333)

## 架构总览
下图展示从外部烧录工具到设备端处理的端到端流程。

```mermaid
sequenceDiagram
participant Tool as "外部烧录工具"
participant UDP as "CBurnMacUdpServer"
participant Net as "CNetworkManage"
participant Web as "CWebServer"
participant Sys as "SystemManage"
Tool->>UDP : 发送查询帧(8字节)
UDP-->>Tool : 返回当前MAC帧(14字节)
Tool->>UDP : 发送设置帧(14字节)
UDP->>Net : 读取网卡信息/校验MAC
UDP->>UDP : 写入MAC配置文件
UDP->>Web : 推送烧录成功事件(JSON)
UDP->>Sys : 请求重启
Sys-->>UDP : 重启回调
```

图表来源
- [burn_mac_udp_server.cpp:144-201](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L144-L201)
- [burn_mac_udp_server.cpp:204-261](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L204-L261)
- [burn_mac_udp_server.cpp:273-351](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L273-L351)

## 详细组件分析

### UDP服务器类 CBurnMacUdpServer
职责
- 初始化UDP监听（单播模式），绑定OUT_BURN_MAC_PORT端口
- 解析入站帧，区分查询与设置指令
- 查询：组装包含当前MAC的响应帧
- 设置：校验目标MAC、写入配置文件、更新内存状态、通过Web推送结果、触发重启

关键方法
- init/deinit：生命周期管理
- recvData：统一接收入口，按帧头判断命令类型
- handleGetOpt：构造查询响应
- handleSetOpt：执行设置流程
- write_macConfigureFile：生成ifconfig命令脚本并落盘
- fill_common：封装通用JSON字段用于Web推送

状态字段
- m_bMacValid：是否已烧录
- m_strNewMac：暂存的新MAC（用于查询时优先返回新值）

```mermaid
classDiagram
class CBurnMacUdpServer {
+init() IpcRet_E
+deinit() IpcRet_E
+getMacValid(bMacValid) void
-recvData(pRecvInfo) void*
-handleGetOpt(handle, ipInfo, ip, port) void
-handleSetOpt(recv, handle, ipInfo, ip, port) void
-write_macConfigureFile(name, mac) bool
-fill_common(data) void
-split(str, delim) vector<string>
-trimmed(str) string
-m_stuBurnMacHandle : NetworkMulticast_S*
-m_bMacValid : bool
-m_strNewMac : string
}
```

图表来源
- [burn_mac_udp_server.h:19-50](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.h#L19-L50)
- [burn_mac_udp_server.cpp:25-61](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L25-L61)
- [burn_mac_udp_server.cpp:144-201](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L144-L201)
- [burn_mac_udp_server.cpp:204-261](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L204-L261)
- [burn_mac_udp_server.cpp:273-351](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L273-L351)

章节来源
- [burn_mac_udp_server.cpp:25-61](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L25-L61)
- [burn_mac_udp_server.cpp:144-201](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L144-L201)
- [burn_mac_udp_server.cpp:204-261](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L204-L261)
- [burn_mac_udp_server.cpp:273-351](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L273-L351)

### MAC校验与状态管理
- 启动时通过CNetworkManage::check_mac_valid()判定是否已烧录，设置m_bMacValid
- 非垃圾站平台分支直接取布尔返回值；垃圾站平台分支比较返回值是否为0
- Web侧可通过Task::Network::GetCheckMacValid查询当前MAC有效性

```mermaid
flowchart TD
Start(["进程启动"]) --> GetInfo["获取网卡信息"]
GetInfo --> CheckValid{"MAC已烧录?"}
CheckValid --> |是| SetFlag["m_bMacValid=true"]
CheckValid --> |否| ClearFlag["m_bMacValid=false"]
SetFlag --> End(["就绪"])
ClearFlag --> End
```

图表来源
- [burn_mac_udp_server.cpp:25-61](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L25-L61)
- [network_manage.cpp:1492-1517](file://Hi3516/share/ipc_share/control/business/network/network_manage.cpp#L1492-L1517)
- [network_task.cpp:292-333](file://Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp#L292-L333)

章节来源
- [burn_mac_udp_server.cpp:25-61](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L25-L61)
- [network_manage.cpp:1492-1517](file://Hi3516/share/ipc_share/control/business/network/network_manage.cpp#L1492-L1517)
- [network_task.cpp:292-333](file://Hi3516/share/ipc_share/control/task/sub_task/network_task.cpp#L292-L333)

### 设置流程与持久化
设置流程要点
- 仅当物理MAC前缀不为特定厂商默认值时才允许写入
- 拒绝全零MAC
- 写入配置文件（生成ifconfig hw ether命令）
- 更新内存状态并通知Web
- 成功后重启设备使生效

```mermaid
flowchart TD
S0["收到设置帧"] --> V1["参数合法性检查"]
V1 --> V2{"MAC前缀合法?"}
V2 --> |否| E1["忽略/记录日志"]
V2 --> |是| V3["构造MAC字符串"]
V3 --> V4{"MAC非全零?"}
V4 --> |否| E2["拒绝并记录日志"]
V4 --> |是| W1["写入MAC配置文件"]
W1 --> W2{"写入成功?"}
W2 --> |否| E3["标记失败"]
W2 --> |是| U1["更新m_bMacValid/m_strNewMac"]
U1 --> P1["通过Web推送结果"]
P1 --> R1["触发系统重启"]
```

图表来源
- [burn_mac_udp_server.cpp:273-351](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L273-L351)

章节来源
- [burn_mac_udp_server.cpp:273-351](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L273-L351)

## 依赖关系分析
- UDP底层：os_networkunque_init/os_networkunque_exit/os_networkunque_ip_send
- 网络信息：CNetworkManage::get_system_networkInfo
- MAC校验：CNetworkManage::check_mac_valid
- Web集成：CWebServer::send
- 系统操作：SystemManage::system_reboot

```mermaid
graph LR
Burn["CBurnMacUdpServer"] --> OS["os_networkunque_*"]
Burn --> Net["CNetworkManage"]
Burn --> Web["CWebServer"]
Burn --> Sys["SystemManage"]
```

图表来源
- [burn_mac_udp_server.cpp:25-61](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L25-L61)
- [burn_mac_udp_server.cpp:273-351](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L273-L351)

章节来源
- [burn_mac_udp_server.cpp:25-61](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L25-L61)
- [burn_mac_udp_server.cpp:273-351](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L273-L351)

## 性能与并发特性
- UDP接收回调设置为异步处理（nasync_deal=1），适合高吞吐场景
- 单次查询/设置处理逻辑轻量，主要开销在文件系统写入与系统重启
- 未实现批量聚合或事务回滚；批量烧录应由上层工具串行或加锁控制

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
常见问题与建议
- 无法监听端口：检查OUT_BURN_MAC_PORT是否被占用；确认init返回值
- 收不到查询/设置帧：核对源IP与本地IP是否一致（代码中做了相等判断才处理）
- 设置无效：检查MAC前缀是否符合要求；避免全零MAC；确认配置文件路径可写
- Web无结果推送：确认CWebServer可用且ActionCode正确
- 重启后未生效：确认配置文件被系统启动脚本执行；必要时手动执行生成的ifconfig命令

章节来源
- [burn_mac_udp_server.cpp:25-61](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L25-L61)
- [burn_mac_udp_server.cpp:144-201](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L144-L201)
- [burn_mac_udp_server.cpp:273-351](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L273-L351)

## 结论
MAC烧录UDP服务器提供了简洁可靠的产线烧录通道，具备查询与设置两种能力，并通过Web推送与系统重启保证状态一致性。其协议简单、校验明确，适合自动化产线环境。建议在批量场景中由上层工具进行顺序控制与重试，并在需要时增强安全校验与审计日志。

[本节为总结性内容，不直接分析具体文件]

## 附录：协议与接口说明

### UDP端口
- 端口号：OUT_BURN_MAC_PORT = 50000

章节来源
- [action_code.h:28-28](file://Hi3516/share/ipc_share/common/action_code.h#L28-L28)

### 帧格式与校验
- 查询帧（8字节）
  - 固定头：data[0]=0xAA, data[1]=0x00, data[2]=0x07, data[5]=0x0A, data[7]=0xAD
  - 其余位置保留
- 查询响应（14字节）
  - 固定头：data[0]=0xAA, data[1]=0x00, data[2]=0x0D, data[3]=0x00, data[4]=0x00, data[5]=0x0B
  - MAC数据：data[6..11]为6字节MAC
  - 校验和：data[12] = (data[1]+...+data[11]) & 0xFF
  - 尾标：data[13]=0xAD
- 设置帧（14字节）
  - 固定头：data[0]=0xAA, data[1]=0x00, data[2]=0x0D, data[5]=0x0C, data[13]=0xAD
  - MAC数据：data[6..11]为待写入的6字节MAC
- 设置确认（8字节）
  - 固定头：data[0]=0xAA, data[1]=0x00, data[2]=0x07, data[3]=0x00, data[4]=0x00, data[5]=0xA5
  - 校验和：data[6] = (data[1]+...+data[5])
  - 尾标：data[7]=0xAD

章节来源
- [burn_mac_udp_server.cpp:175-198](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L175-L198)
- [burn_mac_udp_server.cpp:204-261](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L204-L261)
- [burn_mac_udp_server.cpp:337-346](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L337-L346)

### 状态管理与进度反馈
- 启动阶段：根据check_mac_valid()设置m_bMacValid
- 查询阶段：若已修改过MAC，优先返回m_strNewMac
- 设置阶段：
  - 写入配置文件
  - 更新m_bMacValid与m_strNewMac
  - 通过Web推送AC_GET_CHECK_MAC_VALID事件
  - 触发系统重启

章节来源
- [burn_mac_udp_server.cpp:25-61](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L25-L61)
- [burn_mac_udp_server.cpp:204-261](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L204-L261)
- [burn_mac_udp_server.cpp:273-351](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L273-L351)

### MAC地址生成算法、唯一性与冲突检测
- 生成算法：由外部烧录工具生成并下发，设备端不做随机生成
- 唯一性保证：设备端不进行全局唯一性检查，需由上游工具保证
- 冲突检测：未发现本机或网段内MAC冲突检测逻辑

[本节基于现有实现总结，未引入额外假设]

### 安全验证、权限控制与审计日志
- 安全验证：未发现对UDP帧的签名或加密校验，仅做长度与固定头校验
- 权限控制：未发现访问控制列表或鉴权逻辑
- 审计日志：通过dlog_debug/dlog_info/dlog_error输出关键步骤，便于问题定位

章节来源
- [burn_mac_udp_server.cpp:144-201](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L144-L201)
- [burn_mac_udp_server.cpp:273-351](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L273-L351)

### 批量处理能力
- 当前实现为单条处理，未内置批量队列或事务
- 建议上层工具串行发送，或在应用层维护批次状态与重试机制

[本节为通用指导，不直接分析具体文件]

### 使用示例与脚本思路
- 查询示例
  - 向设备IP的50000端口发送8字节查询帧
  - 等待14字节响应，解析MAC字段
- 设置示例
  - 向设备IP的50000端口发送14字节设置帧
  - 等待8字节确认帧
  - 设备将重启，重启后可再次查询验证
- 批量脚本建议
  - 读取设备列表与MAC映射表
  - 循环发送设置帧，记录每次结果
  - 对失败项进行重试与告警

[本节为通用指导，不直接分析具体文件]

### 调试工具建议
- 抓包：使用tcpdump或Wireshark过滤udp port 50000
- 日志：关注dlog_debug/dlog_info/dlog_error输出
- 验证：重启后通过Web接口或查询帧确认MAC生效

章节来源
- [burn_mac_udp_server.cpp:144-201](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L144-L201)
- [burn_mac_udp_server.cpp:273-351](file://Hi3516/share/ipc_share/control/communication/burn_mac_udp_server.cpp#L273-L351)