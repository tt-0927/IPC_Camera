# PTZ云台控制

<cite>
**本文引用的文件**   
- [PtzCmd.h](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.h)
- [PtzCmd.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.cpp)
- [PtzType.h](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzType.h)
- [SipModule.h](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.h)
- [SipModule.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp)
- [MethodRequest.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/request/MethodRequest.cpp)
- [SipDevice.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/device/SipDevice.cpp)
- [EventBusiness.cpp](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/EventBusiness.cpp)
- [ptz.c](file://Hi3516/share/ipc_share/protocols/onvif/service/ptz.c)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与精度优化](#性能与精度优化)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录](#附录)

## 简介
本技术文档聚焦于GB/T 28181协议下的PTZ（云台）控制能力，覆盖命令格式、协议规范、XML Control报文结构、解析与编码流程、预置点管理、巡航与扫描、状态反馈与回调、以及ONVIF侧的相对移动接口。文档同时给出运动控制算法建议（速度调节、平滑运动、轨迹规划）、兼容性处理与测试验证方法，帮助开发者在现有代码基础上完善高精度、低延迟的云台控制实现。

## 项目结构
围绕GB28181的PTZ控制，关键代码分布在以下模块：
- 指令生成与解析：PtzCmd.h/.cpp、PtzType.h
- SIP模块对外API：SipModule.h/.cpp
- 请求体组装（MANSCDP XML）：MethodRequest.cpp
- 设备层分发：SipDevice.cpp
- 精准控制事件回调：EventBusiness.cpp
- ONVIF相对移动接口：ptz.c

```mermaid
graph TB
A["上层调用<br/>SipModule::PtzCtrl / PresetCtrl"] --> B["设备分发<br/>SipDevice::PtzCtrl"]
B --> C["请求构造<br/>MethodRequest::make_manscdp_body"]
C --> D["指令编码<br/>PtzCmd::cmdString/cmdCode/cmdLens"]
D --> E["SIP/MANSCDP发送"]
F["设备回包/精准控制事件"] --> G["EventBusiness::HandleDevicePTZCtrl"]
G --> H["回调上抛<br/>GetPTZPreciseCtrlCb"]
```

**图表来源**
- [SipModule.cpp:183-205](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L183-L205)
- [SipDevice.cpp:348-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/device/SipDevice.cpp#L348-L392)
- [MethodRequest.cpp:142-173](file://Hi3516/share/ipc_share/protocols/gb28181/sip/request/MethodRequest.cpp#L142-L173)
- [PtzCmd.cpp:16-144](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.cpp#L16-L144)
- [EventBusiness.cpp:1586-1629](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/EventBusiness.cpp#L1586-L1629)

**章节来源**
- [SipModule.h:114-134](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.h#L114-L134)
- [SipModule.cpp:183-205](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L183-L205)
- [MethodRequest.cpp:142-173](file://Hi3516/share/ipc_share/protocols/gb28181/sip/request/MethodRequest.cpp#L142-L173)
- [PtzCmd.h:14-58](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.h#L14-L58)
- [PtzCmd.cpp:16-144](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.cpp#L16-L144)
- [SipDevice.cpp:348-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/device/SipDevice.cpp#L348-L392)
- [EventBusiness.cpp:1586-1629](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/EventBusiness.cpp#L1586-L1629)

## 核心组件
- PtzCmd：负责将高层云台操作转换为GB28181所需的8字节指令码，并计算校验位；提供三种构造方式：通用PTZ、原始四字节拼接、镜头FI控制。
- PtzParser：解析接收到的8字节指令，填充control_cmd_t，支持PTZ、FI、预置位、巡航、扫描等类型。
- SipModule：对外暴露PtzCtrl/PresetCtrl等接口，内部委托到具体设备实例。
- MethodRequest：构建MANSCDP XML Body，包含Control/CmdType/SN/DeviceID/PTZCmd/Info等节点。
- SipDevice：根据SipPtzType_E枚举映射为具体的PtzCtlRequest/LensCtlRequest。
- EventBusiness：处理设备侧精准控制事件，提取Pan/Tilt/Zoom并回调给上层。

**章节来源**
- [PtzCmd.h:61-150](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.h#L61-L150)
- [PtzCmd.cpp:153-387](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.cpp#L153-L387)
- [SipModule.h:114-134](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.h#L114-L134)
- [MethodRequest.cpp:109-173](file://Hi3516/share/ipc_share/protocols/gb28181/sip/request/MethodRequest.cpp#L109-L173)
- [SipDevice.cpp:348-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/device/SipDevice.cpp#L348-L392)
- [EventBusiness.cpp:1586-1629](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/EventBusiness.cpp#L1586-L1629)

## 架构总览
下图展示从上层调用到设备执行、再到事件回调的完整链路。

```mermaid
sequenceDiagram
participant App as "上层应用"
participant Mod as "SipModule"
participant Dev as "SipDevice"
participant Req as "MethodRequest"
participant Enc as "PtzCmd"
participant Net as "SIP网络"
participant CB as "EventBusiness"
App->>Mod : PtzCtrl(device, cmd, speed)
Mod->>Dev : PtzCtrl(chnID, enCmd, nSpeed)
Dev->>Req : 构造PtzCtlRequest/LensCtlRequest
Req->>Enc : cmdString()/cmdCode()/cmdLens()
Enc-->>Req : 返回8字节指令字符串
Req-->>Net : MANSCDP XML(Control/PTZCmd)
Net-->>CB : 设备精准控制事件(XML)
CB-->>App : 回调GetPTZPreciseCtrlCb(Pan/Tilt/Zoom)
```

**图表来源**
- [SipModule.cpp:183-205](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L183-L205)
- [SipDevice.cpp:348-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/device/SipDevice.cpp#L348-L392)
- [MethodRequest.cpp:142-173](file://Hi3516/share/ipc_share/protocols/gb28181/sip/request/MethodRequest.cpp#L142-L173)
- [PtzCmd.cpp:16-144](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.cpp#L16-L144)
- [EventBusiness.cpp:1586-1629](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/EventBusiness.cpp#L1586-L1629)

## 详细组件分析

### 指令编码与解析（PtzCmd）
- 指令码定义：PTZ方向、变焦、FI光圈/聚焦、预置位、巡航、扫描等常量宏。
- 编码函数：
  - cmdString：组合水平/垂直/变焦动作与速度，生成8字节指令串并计算校验位。
  - cmdCode：直接按四字节参数拼装指令串。
  - cmdLens：封装光圈与聚焦控制。
- 解析函数：
  - ParseControlCmd：读取8字节，识别指令类别并分派到具体解析器。
  - parse_ptz：解析PTZ方向与速度、变焦速度与方向。
  - parse_fi：解析光圈与聚焦方向与速度。
  - parse_preset：设置/调用/删除预置位及索引。
  - parse_patrol：添加/删除/设置速度与停留时间/开始巡航。
  - parse_scan：开始/边界设置/速度设置。

```mermaid
flowchart TD
Start(["输入8字节指令"]) --> Read["读取B4~B7"]
Read --> Classify{"B4指令类别"}
Classify --> |PTZ| PTZ["parse_ptz<br/>方向+速度+变焦"]
Classify --> |FI| FI["parse_fi<br/>光圈/聚焦"]
Classify --> |PRESET| PRESET["parse_preset<br/>设置/调用/删除"]
Classify --> |PATROL| PATROL["parse_patrol<br/>组号/点位/速度/时间"]
Classify --> |SCAN| SCAN["parse_scan<br/>开始/边界/速度"]
Classify --> |STOP| STOP["CONTROL_STOP"]
PTZ --> End(["输出control_cmd_t"])
FI --> End
PRESET --> End
PATROL --> End
SCAN --> End
STOP --> End
```

**图表来源**
- [PtzCmd.cpp:153-387](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.cpp#L153-L387)

**章节来源**
- [PtzCmd.h:14-58](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.h#L14-L58)
- [PtzCmd.cpp:16-144](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.cpp#L16-L144)
- [PtzCmd.cpp:153-387](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.cpp#L153-L387)

### 数据类型与控制模型（PtzType）
- control_type_e：控制类型枚举（PTZ/FI/预置位/巡航/扫描/辅助/停止）。
- control_cmd_t：统一承载各类子命令的结构体，便于上层统一处理。
- 子结构：ptz_cmd_zoom_t、ptz_cmd_tilt_t、ptz_cmd_pan_t、fi_cmd_iris_t、fi_cmd_focus_t、preset_cmd_t、patrol_cmd_t、scan_cmd_t。
- PtzCommand_E：面向外部的云台操作枚举（左/右/上/下/对角/变焦/光圈/聚焦/停止）。

```mermaid
classDiagram
class control_cmd_t {
+uint8_t first_byte
+uint8_t version
+uint8_t check
+control_type_e ctrltype
+ptz_cmd_pan_t ptz_pan
+ptz_cmd_tilt_t ptz_tilt
+ptz_cmd_zoom_t ptz_zoom
+fi_cmd_focus_t fi_focus
+fi_cmd_iris_t fi_iris
+preset_cmd_t preset
+patrol_cmd_t patrol
+scan_cmd_t autoscan
}
class ptz_cmd_pan_t
class ptz_cmd_tilt_t
class ptz_cmd_zoom_t
class fi_cmd_iris_t
class fi_cmd_focus_t
class preset_cmd_t
class patrol_cmd_t
class scan_cmd_t
control_cmd_t --> ptz_cmd_pan_t
control_cmd_t --> ptz_cmd_tilt_t
control_cmd_t --> ptz_cmd_zoom_t
control_cmd_t --> fi_cmd_iris_t
control_cmd_t --> fi_cmd_focus_t
control_cmd_t --> preset_cmd_t
control_cmd_t --> patrol_cmd_t
control_cmd_t --> scan_cmd_t
```

**图表来源**
- [PtzType.h:127-177](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzType.h#L127-L177)

**章节来源**
- [PtzType.h:12-177](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzType.h#L12-L177)

### SIP模块与设备分发（SipModule / SipDevice）
- SipModule：
  - PtzCtrl：查找设备并按通道下发PTZ控制。
  - PresetCtrl：查找设备并按通道下发预置位控制。
- SipDevice：
  - 将SipPtzType_E映射为PtzCtlRequest或LensCtlRequest，传入对应方向、速度、变焦速度。

```mermaid
flowchart LR
A["SipModule::PtzCtrl"] --> B["SipDevice::PtzCtrl"]
B --> C{"enCmd分支"}
C --> |UP/DOWN/LEFT/RIGHT| D["PtzCtlRequest(方向, 速度)"]
C --> |TOP_LEFT/TOP_RIGHT/LOWER_LEFT/LOWER_RIGHT| E["PtzCtlRequest(组合方向, 速度)"]
C --> |ZOOM_UP/ZOOM_DOWN| F["PtzCtlRequest(变焦, 速度)"]
C --> |FOCUS_UP/FOCUS_DOWN| G["LensCtlRequest(聚焦, 速度)"]
C --> |RESET/STOP| H["PtzCtlRequest(无动作)"]
```

**图表来源**
- [SipModule.cpp:183-205](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L183-L205)
- [SipDevice.cpp:348-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/device/SipDevice.cpp#L348-L392)

**章节来源**
- [SipModule.h:114-134](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.h#L114-L134)
- [SipModule.cpp:183-205](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L183-L205)
- [SipDevice.cpp:348-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/device/SipDevice.cpp#L348-L392)

### MANSCDP XML Control报文结构
- 根节点：Control
- 子节点：
  - CmdType：DeviceControl
  - SN：请求序列号
  - DeviceID：通道ID
  - PTZCmd：8字节指令字符串（由PtzCmd生成）
  - Info.ControlPriority：优先级（示例为5）

```mermaid
graph TB
Root["Control"] --> CT["CmdType=DeviceControl"]
Root --> SN["SN"]
Root --> DID["DeviceID"]
Root --> PC["PTZCmd(8字节)"]
Root --> INFO["Info"]
INFO --> PRI["ControlPriority"]
```

**图表来源**
- [MethodRequest.cpp:142-173](file://Hi3516/share/ipc_share/protocols/gb28181/sip/request/MethodRequest.cpp#L142-L173)

**章节来源**
- [MethodRequest.cpp:142-173](file://Hi3516/share/ipc_share/protocols/gb28181/sip/request/MethodRequest.cpp#L142-L173)

### 精准控制事件与回调（EventBusiness）
- 解析设备上报的精准控制XML，提取SN、DeviceID、PTZPreciseCtrl（Pan/Tilt/Zoom）。
- 通过SipModule::GetPTZPreciseCtrlCb回调上层，供业务逻辑使用。

```mermaid
sequenceDiagram
participant Net as "网络"
participant EB as "EventBusiness"
participant SM as "SipModule"
participant App as "上层应用"
Net-->>EB : 精准控制事件(XML)
EB->>EB : 解析SN/DeviceID/PTZPreciseCtrl
EB->>SM : GetPTZPreciseCtrlCb()
SM-->>App : 回调(Pan/Tilt/Zoom)
```

**图表来源**
- [EventBusiness.cpp:1586-1629](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/EventBusiness.cpp#L1586-L1629)
- [SipModule.h:384-388](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.h#L384-L388)

**章节来源**
- [EventBusiness.cpp:1586-1629](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/EventBusiness.cpp#L1586-L1629)
- [SipModule.h:384-388](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.h#L384-L388)

### ONVIF相对移动接口（参考）
- ONVIF服务中ContinuousMove/RelativeMove接口存在占位实现，用于后续对接云台移动。
- 当前未启用实际驱动调用，仅保留框架。

**章节来源**
- [ptz.c:208-250](file://Hi3516/share/ipc_share/protocols/onvif/service/ptz.c#L208-L250)

## 依赖关系分析
- SipModule依赖SipDevice进行设备级控制转发。
- SipDevice依赖MethodRequest构造MANSCDP XML。
- MethodRequest依赖PtzCmd进行8字节指令编码。
- EventBusiness依赖SipModule获取精准控制回调句柄。

```mermaid
graph LR
SM["SipModule"] --> SD["SipDevice"]
SD --> MR["MethodRequest"]
MR --> PC["PtzCmd"]
EB["EventBusiness"] --> SM
```

**图表来源**
- [SipModule.cpp:183-205](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L183-L205)
- [SipDevice.cpp:348-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/device/SipDevice.cpp#L348-L392)
- [MethodRequest.cpp:142-173](file://Hi3516/share/ipc_share/protocols/gb28181/sip/request/MethodRequest.cpp#L142-L173)
- [PtzCmd.cpp:16-144](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.cpp#L16-L144)
- [EventBusiness.cpp:1586-1629](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/EventBusiness.cpp#L1586-L1629)

**章节来源**
- [SipModule.cpp:183-205](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L183-L205)
- [SipDevice.cpp:348-392](file://Hi3516/share/ipc_share/protocols/gb28181/sip/device/SipDevice.cpp#L348-L392)
- [MethodRequest.cpp:142-173](file://Hi3516/share/ipc_share/protocols/gb28181/sip/request/MethodRequest.cpp#L142-L173)
- [PtzCmd.cpp:16-144](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.cpp#L16-L144)
- [EventBusiness.cpp:1586-1629](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/EventBusiness.cpp#L1586-L1629)

## 性能与精度优化
- 速度调节
  - 使用PtzCmd.cmdString时，nMoveSpeed与nZoomSpeed分别控制水平/垂直移动速度与变焦速度。建议在高频控制场景采用阶梯式速度曲线，避免机械冲击。
- 平滑运动
  - 在上层对Pan/Tilt/Zoom进行缓动插值（如S曲线），结合事件回调中的实时位置信息，动态调整目标角度，减少抖动。
- 轨迹规划
  - 基于预设巡航点（Patrol）与预置位（Preset）组合，规划多段路径；在每段之间加入减速与停顿，提升观感与稳定性。
- 响应时间调优
  - 合理设置Info.ControlPriority，确保控制优先级；在网络拥塞时优先保证控制信令。
- 异常处理策略
  - 对设备不存在、通道无效、XML解析失败等错误进行日志记录与重试；对连续控制超时进行自动停止，防止卡死。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 设备不存在
  - 现象：SipModule::PtzCtrl返回失败，日志提示设备不存在。
  - 排查：确认设备ID与通道ID是否正确，设备是否在线。
- 通道未找到
  - 现象：EventBusiness解析事件时无法获取通道信息。
  - 排查：检查GetChannelByID返回值与通道注册情况。
- 指令编码错误
  - 现象：设备无响应或行为异常。
  - 排查：核对PtzCmd生成的8字节指令与校验位是否符合GB28181规范。
- 精准控制回调未触发
  - 现象：上层未收到PTZPreciseCtrl回调。
  - 排查：确认SipModule::GetPTZPreciseCtrlCb已正确注册，且设备侧支持精准控制上报。

**章节来源**
- [SipModule.cpp:183-205](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.cpp#L183-L205)
- [EventBusiness.cpp:1586-1629](file://Hi3516/share/ipc_share/protocols/gb28181/sip/event/EventBusiness.cpp#L1586-L1629)
- [PtzCmd.cpp:16-144](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.cpp#L16-L144)

## 结论
本项目在GB28181协议下实现了完整的PTZ控制链路：从SipModule对外API到SipDevice分发、MethodRequest构造MANSCDP XML、PtzCmd编码8字节指令，再到EventBusiness精准控制回调。代码结构清晰、职责明确，具备良好的扩展性。在此基础上，可进一步完善平滑运动、轨迹规划、异常恢复与兼容性适配，以满足不同云台设备的控制需求。

[本节为总结性内容，不直接分析具体文件]

## 附录
- GB28181相关常量与宏：见PtzCmd.h中的指令码定义与解析宏。
- 数据类型定义：见PtzType.h中的control_cmd_t与各子结构。
- 外部枚举：见SipModule.h中的SipPtzType_E与SipPresetType_E。

**章节来源**
- [PtzCmd.h:14-58](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzCmd.h#L14-L58)
- [PtzType.h:12-177](file://Hi3516/share/ipc_share/protocols/gb28181/sip/PtzType.h#L12-L177)
- [SipModule.h:391-430](file://Hi3516/share/ipc_share/protocols/gb28181/sip/SipModule.h#L391-L430)