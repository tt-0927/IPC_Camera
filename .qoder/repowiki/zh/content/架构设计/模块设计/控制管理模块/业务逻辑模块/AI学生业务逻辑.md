# AI学生业务逻辑

<cite>
**本文引用的文件**   
- [ai_student_define.h](file://Hi3516/share/ipc_share/common/define/ai_student_define.h)
- [StudentBehaviorTimeline.cpp](file://Hi3516/share/ai_share/0630Ai/Timeline/StudentBehaviorTimeline.cpp)
- [student_behavior_process_v1.h](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_StudentBehaviorV1/include/student_behavior_process_v1.h)
- [student_behavior_process_v2.h](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_StudentBehaviorV2/include/student_behavior_process_v2.h)
- [student_behavior.h](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/student_behavior.h)
- [attendance.h](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h)
- [ai_student_business.hpp](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.hpp)
- [ai_student_business.cpp](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.cpp)
- [ai_classroom.hpp](file://rv1126/share/ipc_share/control/business/ai_student_business/ai_classroom.hpp)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与资源特性](#性能与资源特性)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：接口与配置要点](#附录接口与配置要点)

## 简介
本文件面向“AI学生业务逻辑”模块，聚焦教育场景下的学生行为分析、课堂活动检测与考勤管理。文档从系统架构、数据模型、处理流程、触发条件、判定规则、告警机制到接口定义与配置要点进行系统化说明，帮助开发者快速理解并正确集成该能力。

## 项目结构
围绕学生业务，代码主要分布在以下层次：
- 公共数据模型层：统一的学生、教师、课程、班级、考勤与行为数据结构定义。
- 算法后处理层：学生姿态行为的模型输出后处理接口（V1/V2）。
- 课堂行为采样层：将单帧姿态与几何特征映射为多类行为三态结果。
- 考勤账本层：基于人脸比对与位置证据的到课统计与名单快照。
- 业务编排层：对接上层业务，聚合行为与考勤计算，提供查询与回调。

```mermaid
graph TB
subgraph "公共数据模型"
D1["ai_student_define.h<br/>学生/教师/课程/班级/考勤/行为"]
end
subgraph "算法后处理"
A1["student_behavior_process_v1.h"]
A2["student_behavior_process_v2.h"]
end
subgraph "课堂行为采样"
B1["student_behavior.h<br/>CStudentBehaviorSampler"]
end
subgraph "考勤账本"
C1["attendance.h<br/>CAttendanceLedger/CAttendParam_S"]
end
subgraph "业务编排"
E1["ai_student_business.hpp/.cpp<br/>CAiStudentBusiness"]
E2["ai_classroom.hpp<br/>CAiClassRoom(含监控线程/回调)"]
end
D1 --> E1
A1 --> B1
A2 --> B1
B1 --> E2
C1 --> E2
E1 --> E2
```

图表来源
- [ai_student_define.h:23-153](file://Hi3516/share/ipc_share/common/define/ai_student_define.h#L23-L153)
- [student_behavior_process_v1.h:9-10](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_StudentBehaviorV1/include/student_behavior_process_v1.h#L9-L10)
- [student_behavior_process_v2.h:9-10](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_StudentBehaviorV2/include/student_behavior_process_v2.h#L9-L10)
- [student_behavior.h:25-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/student_behavior.h#L25-L67)
- [attendance.h:42-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L42-L67)
- [ai_student_business.hpp:47-75](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.hpp#L47-L75)
- [ai_classroom.hpp:106-149](file://rv1126/share/ipc_share/control/business/ai_student_business/ai_classroom.hpp#L106-L149)

章节来源
- [ai_student_define.h:23-153](file://Hi3516/share/ipc_share/common/define/ai_student_define.h#L23-L153)
- [student_behavior_process_v1.h:9-10](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_StudentBehaviorV1/include/student_behavior_process_v1.h#L9-L10)
- [student_behavior_process_v2.h:9-10](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_StudentBehaviorV2/include/student_behavior_process_v2.h#L9-L10)
- [student_behavior.h:25-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/student_behavior.h#L25-L67)
- [attendance.h:42-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L42-L67)
- [ai_student_business.hpp:47-75](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.hpp#L47-L75)
- [ai_classroom.hpp:106-149](file://rv1126/share/ipc_share/control/business/ai_student_business/ai_classroom.hpp#L106-L149)

## 核心组件
- 公共数据模型：定义学生、教师、课程、班级、考勤状态与汇总、行为记录、表现记录等核心结构。
- 行为时间线：对行为打点序列进行排序、分段、专注度曲线构建与统计。
- 行为采样器：将单帧姿态与几何特征映射为多类行为三态结果，供规则引擎做时长累积与事件生成。
- 考勤账本：维护每节课的观测、命名、合并、去重、到课人数与名单快照。
- 业务编排：对外暴露处理入口、节流控制、班级信息管理与回调分发。

章节来源
- [ai_student_define.h:23-153](file://Hi3516/share/ipc_share/common/define/ai_student_define.h#L23-L153)
- [StudentBehaviorTimeline.cpp:8-167](file://Hi3516/share/ai_share/0630Ai/Timeline/StudentBehaviorTimeline.cpp#L8-L167)
- [student_behavior.h:45-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/student_behavior.h#L45-L67)
- [attendance.h:219-337](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L219-L337)
- [ai_student_business.hpp:47-75](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.hpp#L47-L75)

## 架构总览
整体流程分为三层：
- 感知与识别层：模型输出经后处理得到目标关键点；姿态采样器输出多类行为三态；人脸比对产出身份候选。
- 分析与决策层：行为时间线累计行为段与专注度曲线；考勤账本累计在场时长、命名与到课人数。
- 业务编排层：接收检测结果，按课程生命周期驱动行为与考勤计算，并提供查询与回调。

```mermaid
sequenceDiagram
participant ALG as "算法后处理<br/>post_process_v1/v2"
participant SAM as "行为采样器<br/>CStudentBehaviorSampler"
participant LED as "考勤账本<br/>CAttendanceLedger"
participant BUS as "业务编排<br/>CAiStudentBusiness"
participant ROOM as "课堂编排<br/>CAiClassRoom"
ALG->>SAM : 模型输出关键点/姿态特征
SAM-->>ROOM : 多类行为三态结果
ALG->>LED : 人脸特征/框/相似度
LED-->>ROOM : 到课人数/名单快照
BUS->>ROOM : Handle(检测结果, 行为列表)
ROOM->>ROOM : 行为时间线累计/专注度曲线
ROOM->>BUS : onBehaviorTriggered(行为事件)
ROOM->>BUS : onAttendanceTriggered(考勤汇总)
```

图表来源
- [student_behavior_process_v1.h:9-10](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_StudentBehaviorV1/include/student_behavior_process_v1.h#L9-L10)
- [student_behavior_process_v2.h:9-10](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_StudentBehaviorV2/include/student_behavior_process_v2.h#L9-L10)
- [student_behavior.h:45-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/student_behavior.h#L45-L67)
- [attendance.h:219-337](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L219-L337)
- [ai_student_business.cpp:58-67](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.cpp#L58-L67)
- [ai_classroom.hpp:120-131](file://rv1126/share/ipc_share/control/business/ai_student_business/ai_classroom.hpp#L120-L131)

## 详细组件分析

### 公共数据模型（学生/教师/课程/班级/考勤/行为）
- 学生实体包含唯一标识、姓名与人脸特征向量。
- 教师实体包含科目信息。
- 课程实体包含起止时间与教师。
- 班级聚合教师、学生与课程。
- 考勤状态枚举覆盖出勤、迟到、请假、早退、缺勤；汇总结构包含应到/实到/各类别人数。
- 行为类型枚举覆盖听讲、实践、演示、阅读、讨论、情绪波动/曲线等。
- 行为记录包含开始/结束、触发时间与行为类型。
- 学生表现记录包含专注度均值、专注/涣散阶段描述与活跃度报告。
- 人脸信息包含特征向量、坐标、姓名与相似度。

```mermaid
classDiagram
class Student {
+string id
+string name
+vector<float> vecFaceFeature
}
class Teacher {
+string id
+string name
+string subject
}
class Course {
+string id
+string name
+int64 nStart
+int64 nDurtion
+string strStart
+Teacher teacher
}
class ClassInfo {
+string classId
+string className
+vector<Student> students
+vector<Course> courses
}
class AttendanceSummary {
+int total
+int nActualPeople
+int present
+int late
+int leave
+int earlyLeave
+int absent
}
class BehaviorRecord {
+bool bState
+string strTriggerTime
+PlatformBehaviorType_E eBehaviorType
}
class StudentPerformance {
+int nFocusAverage
+string strFocusData
+string strDistractionData
+string strEngagementReport
}
Student <.. ClassInfo : "属于"
Teacher <.. Course : "授课"
Course <.. ClassInfo : "属于"
```

图表来源
- [ai_student_define.h:23-153](file://Hi3516/share/ipc_share/common/define/ai_student_define.h#L23-L153)

章节来源
- [ai_student_define.h:23-153](file://Hi3516/share/ipc_share/common/define/ai_student_define.h#L23-L153)

### 行为时间线与专注度计算
- 行为添加：按课堂时间戳追加行为打点。
- 核心统计：排序、计数、每种行为总时长、专注/涣散最长时段、行为时间段划分。
- 专注度曲线：以固定窗口（例如30条行为）计算专注比例，得到曲线与均值/极值/占比。
- 行为分类：听讲/实践/演示归为专注；阅读/讨论/下桌归为涣散。

```mermaid
flowchart TD
Start(["开始"]) --> Add["追加行为打点"]
Add --> Sort["按时间排序"]
Sort --> Count["行为次数统计"]
Count --> Seg["计算每种行为总时长与时间段"]
Seg --> FocusSeg["专注/涣散最长段"]
FocusSeg --> Curve["构建专注度曲线(窗口=30)"]
Curve --> Stats["统计均值/极值/占比"]
Stats --> End(["结束"])
```

图表来源
- [StudentBehaviorTimeline.cpp:8-167](file://Hi3516/share/ai_share/0630Ai/Timeline/StudentBehaviorTimeline.cpp#L8-L167)
- [StudentBehaviorTimeline.cpp:208-263](file://Hi3516/share/ai_share/0630Ai/Timeline/StudentBehaviorTimeline.cpp#L208-L263)

章节来源
- [StudentBehaviorTimeline.cpp:8-167](file://Hi3516/share/ai_share/0630Ai/Timeline/StudentBehaviorTimeline.cpp#L8-L167)
- [StudentBehaviorTimeline.cpp:208-263](file://Hi3516/share/ai_share/0630Ai/Timeline/StudentBehaviorTimeline.cpp#L208-L263)

### 行为采样器（姿态→多类行为三态）
- 输出列顺序严格对应行为列映射表，确保规则引擎能正确分发。
- 每帧每人一次全量采样，仅做纯计算，不分配堆内存、不加锁、不累加统计。
- 行为列包括站立、举手、抬头、低头、回头、玩手机、听讲、阅读、讨论、讲台区域、上台演示、表情识别等。

```mermaid
classDiagram
class IBehaviorSampler {
<<interface>>
+name() string
+behaviors() vector<Behavior_E>
+samplePerson(in, out) void
}
class CStudentBehaviorSampler {
-vector<Behavior_E> m_vecBehavior
+name() string
+behaviors() vector<Behavior_E>
+samplePerson(in, out) void
}
IBehaviorSampler <|.. CStudentBehaviorSampler
```

图表来源
- [student_behavior.h:25-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/student_behavior.h#L25-L67)

章节来源
- [student_behavior.h:25-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/student_behavior.h#L25-L67)

### 考勤账本（到课统计与名单快照）
- 参数校验：提供 attendanceParamOk 对门限、尺寸、阈值等进行自检。
- 观测输入：跟踪ID、座位先验、帧时基、人脸框、是否做过比对、匹配结果、归一化位置等。
- 行记录：键名、身份ID、姓名、跟踪ID、座位、首次/末次时间、累计在场时长、样本数、命中数、最佳相似度、是否计入到课、是否已命名等。
- 统计指标：观测总数、拒绝观测、人脸过小、远带尝试/命中、无脸、未比对、命中/未命中、低分、命名次数、合并次数、座位复用/漂移、重复计数、表满回收、底库不可用、姓名截断等。
- 会话管理：beginSession/closeSession/reset；snapshot 输出报表快照（启用标志、关闭标志、到课人数、已命名人数、应到人数、差异、已知标志、名单）。
- 去重与合并：同座位、同位置、人头上限；同身份合并；座位复用改绑；位置重入合并。

```mermaid
classDiagram
class CAttendParam_S {
+bool bEnable
+int64 llPresentMinMs
+int64 llGapMaxMs
+int32 nMinFacePx
+int32 nFaceFarMinPx
+float fFarMatchScore
+int32 nFarMinHits
+int32 nMinMatchHits
+float fMinMatchScore
+int64 llRowIdleMs
+int32 nExpectedNum
+vector<int32> vecRegionIds
}
class CAttendObs_S {
+int32 nTrackId
+int32 nSeatId
+int64 llFrameMs
+int32 nFaceW
+int32 nFaceH
+bool bMatchTried
+CFaceMatch_S stMatch
+float fNormX
+float fNormY
+float fHeadNorm
+int32 nFramePersons
}
class CAttendRec_S {
+string strKey
+string strPersonId
+string strName
+int32 nTrackId
+int32 nSeatId
+int64 llFirstMs
+int64 llLastMs
+int64 llSeenMs
+uint32 nSampleNum
+uint32 nMatchNum
+float fBestScore
+bool bCounted
+bool bNamed
+int64 llCountBeatMs
+float fLastX
+float fLastY
+float fLastHeadNorm
}
class CAttendStat_S {
+uint64 u64Obs
+uint64 u64RejectObs
+uint64 u64FaceSmall
+uint64 u64FaceFarTry
+uint64 u64FaceFarHit
+uint64 u64NoFace
+uint64 u64NoMatch
+uint64 u64MatchHit
+uint64 u64MatchMiss
+uint64 u64ScoreLow
+uint64 u64Named
+uint64 u64Merge
+uint64 u64SeatMerge
+uint64 u64ReentryMerge
+uint64 u64SeatRebind
+uint64 u64SeatDrift
+uint64 u64DupSeat
+uint64 u64DupPos
+uint64 u64DupHead
+uint64 u64RowFull
+uint64 u64Recycle
+uint64 u64GalleryAbsent
+uint64 u64NameTruncated
}
class CAttendanceLedger {
+setParam(param)
+setGallery(gallery)
+observe(obs) bool
+mergeSamePerson(old,new) bool
+presentNum() int32
+namedNum() int32
+expectedNum() int32
+absentNum() int32
+roster(out) int32
+records(out) int32
+beginSession(expected)
+closeSession(nowMs)
+reset()
+stat() CAttendStat_S
+rowInUse() int32
+statText() string
+snapshot(out) void
}
CAttendanceLedger --> CAttendParam_S : "使用"
CAttendanceLedger --> CAttendObs_S : "消费"
CAttendanceLedger --> CAttendRec_S : "维护"
CAttendanceLedger --> CAttendStat_S : "统计"
```

图表来源
- [attendance.h:42-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L42-L67)
- [attendance.h:88-111](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L88-L111)
- [attendance.h:116-138](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L116-L138)
- [attendance.h:143-186](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L143-L186)
- [attendance.h:219-337](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L219-L337)

章节来源
- [attendance.h:42-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L42-L67)
- [attendance.h:88-111](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L88-L111)
- [attendance.h:116-138](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L116-L138)
- [attendance.h:143-186](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L143-L186)
- [attendance.h:219-337](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L219-L337)

### 业务编排（行为与考勤的统一入口）
- 处理入口：接收每帧学生检测结果与行为列表，转发给课堂编排对象。
- 节流控制：isDetect 控制行为分析触发频率（示例实现为秒级间隔判断）。
- 班级信息管理：获取/更新班级信息。
- 数据查询：获取考勤记录、学生行为记录、学生表现记录。
- 课堂编排：内部持有考勤计算器与行为计算器，以及课程监控线程；支持停用课程、停止监控线程；提供行为与考勤回调。

```mermaid
sequenceDiagram
participant APP as "上层应用"
participant BUS as "CAiStudentBusiness"
participant ROOM as "CAiClassRoom"
participant BEH as "行为计算器"
participant ATT as "考勤计算器"
APP->>BUS : Handle(vst, stOutData)
BUS->>ROOM : handle(人数, 行为列表)
ROOM->>BEH : 累计行为/专注度曲线
ROOM->>ATT : 累计在场/命名/到课
BEH-->>BUS : onBehaviorTriggered(行为事件)
ATT-->>BUS : onAttendanceTriggered(考勤汇总)
APP->>BUS : getAttendanceRecord/getStudentBehaviorRecord/getStudentPerformanceRecord
```

图表来源
- [ai_student_business.cpp:58-67](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.cpp#L58-L67)
- [ai_student_business.cpp:89-117](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.cpp#L89-L117)
- [ai_student_business.hpp:47-75](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.hpp#L47-L75)
- [ai_classroom.hpp:106-149](file://rv1126/share/ipc_share/control/business/ai_student_business/ai_classroom.hpp#L106-L149)

章节来源
- [ai_student_business.cpp:58-67](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.cpp#L58-L67)
- [ai_student_business.cpp:89-117](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.cpp#L89-L117)
- [ai_student_business.hpp:47-75](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.hpp#L47-L75)
- [ai_classroom.hpp:106-149](file://rv1126/share/ipc_share/control/business/ai_student_business/ai_classroom.hpp#L106-L149)

## 依赖关系分析
- 公共数据模型被业务编排与报表侧共同依赖，保证数据口径一致。
- 行为后处理接口（V1/V2）为算法侧抽象，具体实现由平台适配；行为采样器依赖这些接口输出的关键点/姿态特征。
- 考勤账本依赖人脸比对接口（IFaceGallery），并提供空底库实现以保证可用性。
- 业务编排依赖课堂编排，课堂编排内部组合行为与考勤计算器。

```mermaid
graph LR
Model["ai_student_define.h"] --> Biz["ai_student_business.hpp/.cpp"]
PostV1["student_behavior_process_v1.h"] --> Sampler["student_behavior.h"]
PostV2["student_behavior_process_v2.h"] --> Sampler
Sampler --> Room["ai_classroom.hpp"]
Ledger["attendance.h"] --> Room
Biz --> Room
```

图表来源
- [ai_student_define.h:23-153](file://Hi3516/share/ipc_share/common/define/ai_student_define.h#L23-L153)
- [student_behavior_process_v1.h:9-10](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_StudentBehaviorV1/include/student_behavior_process_v1.h#L9-L10)
- [student_behavior_process_v2.h:9-10](file://Hi3516/share/ai_share/AiAlgorithm/BaseAIModel/TargetDetection/RK_StudentBehaviorV2/include/student_behavior_process_v2.h#L9-L10)
- [student_behavior.h:45-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/student_behavior.h#L45-L67)
- [attendance.h:219-337](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L219-L337)
- [ai_student_business.hpp:47-75](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.hpp#L47-L75)
- [ai_classroom.hpp:106-149](file://rv1126/share/ipc_share/control/business/ai_student_business/ai_classroom.hpp#L106-L149)

## 性能与资源特性
- 行为采样器强调热路径零分配、无锁、无统计，适合每帧×每人的高频调用。
- 行为时间线在 finalize 时进行排序与窗口统计，复杂度与行为点数线性相关，窗口大小固定（如30）。
- 考勤账本采用定长行表（CLASSROOM_MAX_PERSONS），避免动态扩容；统计字段丰富便于现场定位瓶颈。
- 业务编排提供节流控制，降低频繁触发的开销。

[本节为通用性能讨论，不直接分析具体文件]

## 故障排查指南
- 行为侧
  - 若专注度曲线为空或异常，检查行为打点数量与窗口大小，确认 isFocusBehavior/isDistractBehavior 的分类是否符合预期。
  - 若长时间无行为事件，检查行为持续时长阈值与规则引擎配置。
- 考勤侧
  - 若到课人数偏低：检查人脸尺寸门限、远带分数门限、最小命中次数、行空闲回收时间。
  - 若命名率低：检查底库是否可用、相似度门限、连续命中次数、座位先验与座位漂移。
  - 若人数虚高：检查同位置重入合并、座位复用改绑、重复计数去重策略。
  - 通过 CAttendStat_S 各项计数器定位问题环节（如无脸、未比对、低分、底库不可用等）。

章节来源
- [attendance.h:143-186](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L143-L186)
- [attendance.h:219-337](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L219-L337)
- [StudentBehaviorTimeline.cpp:208-263](file://Hi3516/share/ai_share/0630Ai/Timeline/StudentBehaviorTimeline.cpp#L208-L263)

## 结论
该模块以清晰的分层设计实现了教育场景下的学生行为分析与课堂考勤管理：行为侧通过采样器与时间线完成行为分段与专注度评估；考勤侧通过账本完成到课统计与名单快照；业务编排层统一接入上层，提供查询与回调。通过丰富的参数与统计指标，可在不同硬件与模型条件下灵活调优，满足实际教学监控需求。

[本节为总结性内容，不直接分析具体文件]

## 附录：接口与配置要点

### 学生识别与行为判定触发条件
- 行为识别触发：业务编排的 isDetect 控制触发频率（示例为秒级间隔），每次触发后将检测结果与行为列表交给课堂编排进行累计。
- 行为判定规则：
  - 专注行为：听讲、实践、演示。
  - 涣散行为：阅读、讨论、下桌。
  - 专注度曲线：按固定窗口（如30条行为）计算专注比例。
- 行为事件回调：当行为持续时间达到阈值时，课堂编排回调 onBehaviorTriggered，业务层可据此上报或告警。

章节来源
- [ai_student_business.cpp:119-129](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.cpp#L119-L129)
- [StudentBehaviorTimeline.cpp:208-263](file://Hi3516/share/ai_share/0630Ai/Timeline/StudentBehaviorTimeline.cpp#L208-L263)
- [ai_classroom.hpp:120-131](file://rv1126/share/ipc_share/control/business/ai_student_business/ai_classroom.hpp#L120-L131)

### 考勤管理策略
- 参数校验：使用 attendanceParamOk 校验参数有效性。
- 关键参数：
  - 到课时长门限 llPresentMinMs。
  - 单次观测最大补计时长 llGapMaxMs。
  - 人脸短边下限 nMinFacePx、远带下限 nFaceFarMinPx。
  - 远带分数门限 fFarMatchScore、远带最小命中 nFarMinHits。
  - 命名所需连续命中 nMinMatchHits、相似度门限 fMinMatchScore。
  - 行空闲回收 llRowIdleMs、应到人数 nExpectedNum、检测区域 vecRegionIds。
- 数据流：
  - observe 投喂观测。
  - mergeSamePerson 合并同身份两条跟踪。
  - beginSession/closeSession 控制课程生命周期。
  - snapshot 输出报表快照。

章节来源
- [attendance.h:42-67](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L42-L67)
- [attendance.h:219-337](file://rv1126/rv1126b_ipc/main_app/ai_app/detect_mode/classroom/behavior/attendance.h#L219-L337)

### 学生数据管理
- 存储结构：
  - 学生：id、name、vecFaceFeature。
  - 教师：id、name、subject。
  - 课程：id、name、nStart、nDurtion、strStart、teacher。
  - 班级：classId、className、students、courses。
- 行为记录：
  - StudentBehaviorRecord：classId、courseId、behaviorTimeline。
  - StudentPerformanceRecord：classId、courseId、performance。
- 历史查询：
  - 通过 CAiStudentBusiness::getStudentBehaviorRecord / getStudentPerformanceRecord 获取。

章节来源
- [ai_student_define.h:23-153](file://Hi3516/share/ipc_share/common/define/ai_student_define.h#L23-L153)
- [ai_student_business.cpp:99-117](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.cpp#L99-L117)

### 业务接口定义与参数校验
- 处理入口：Handle(vst, stOutData)。
- 节流控制：isDetect。
- 班级信息：getClassInfo/updateClassInfo。
- 数据查询：getAttendanceRecord/getStudentBehaviorRecord/getStudentPerformanceRecord。
- 课堂编排：deactivateCourse/stopMonitor/onBehaviorTriggered/onAttendanceTriggered。

章节来源
- [ai_student_business.hpp:47-75](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.hpp#L47-L75)
- [ai_student_business.cpp:58-67](file://Hi3516/share/ipc_share/control/business/ai_student_business/ai_student_business.cpp#L58-L67)
- [ai_classroom.hpp:106-149](file://rv1126/share/ipc_share/control/business/ai_student_business/ai_classroom.hpp#L106-L149)

### 教育场景使用示例与配置指导
- 典型流程：
  1) 初始化班级信息（学生、教师、课程）。
  2) 设置考勤参数（人脸尺寸、分数门限、到课时长等）。
  3) 启动课程（beginSession），进入监控。
  4) 每帧接收检测结果，调用 Handle 传入人数与行为列表。
  5) 监听 onBehaviorTriggered 与 onAttendanceTriggered 回调，进行告警或上报。
  6) 课程结束时 closeSession，导出快照与报表。
- 配置建议：
  - 根据摄像头分辨率与安装高度调整人脸尺寸门限与远带分数门限。
  - 根据教室规模与座位布局合理设置座位先验与座位漂移容忍。
  - 根据教学节奏调整行为持续时长阈值与专注度窗口大小。

[本节为概念性指导，不直接分析具体文件]