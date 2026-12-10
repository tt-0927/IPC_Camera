### build：编译脚本、生成库

### sdk_client：客户端

### sdk_server：服务端

### sdk_share：共享模块

af_sdk/
├── sdk_server/           ← 服务端（NVR/IPC设备侧集成）
│   ├── include/          ← C语言对外API（NetTVSDKServerInterface.h）
│   ├── src/
│   │   ├── interface/    ← 接口层：C API实现 + PIMPL协调器
│   │   │   ├── NetTVSDKServerImpl.cpp/h  ← PIMPL协调器
│   │   │   ├── NetTVSDKServerInterface.cpp ← C API实现
│   │   │   └── BG6_ZHSJ/
│   │   │       └── BU_SJCL/  ← NetTVRecordFrameInterface.cpp、NetTVVoiceComInterface.cpp（录像帧/语音对讲专用接口）
│   │   ├── service/      ← 服务层：HTTP服务器、会话管理、模块管理、设备发现、语音对讲、录像帧流
│   │   │   ├── http/        ← SdkHttpServer、HttpAuthHandler、RouteRegistry、HttpBasicCommand
│   │   │   ├── server/      ← ServerModule、SessionModule、RouteModule
│   │   │   ├── session/     ← SessionManager、ServerSession
│   │   │   └── BG6_ZHSJ/    ← DiscoveryResponder
│   │   │       └── BU_SJCL/  ← AlarmModule、VoiceComServer、RecordFrameServer
│   │   ├── business/     ← 业务层：设备信息、能力集、配置、控制、回放、录像帧等业务处理
│   │   │   ├── Common/   ← DeviceBusiness、DeviceCapabilityBusiness、DeviceConfigBusiness、DeviceControlBusiness
│   │   │   │               CommonDomain、ConfigDomainBase ← 配置域注册与查表分发基类
│   │   │   └── BG6_ZHSJ/ ← NvrBusiness、PlaybackBusiness、RecordFrameBusiness、SjclDomain（BU_SJCL/）
│   │   │                   IpcBusiness、SjgzDomain（BU_SJGZ/）
│   │   │                   SjlbDomain（BU_SJLB/）
│   │   └── cb/           ← 回调层：执行宿主程序注册的回调函数
│   │       ├── Common/   ← NetTVDeviceCb、NetTVCapabilityCb、NetTVConfigCb（及对应Execute头文件）
│   │       └── BG6_ZHSJ/ ← NetTVEventConfigCb、NetTVNvrConfigCb、NetTVNvrDeviceCb（BU_SJCL/）
│   │                       NetTVIpcConfigCb、NetTVIpcImageConfigCb（BU_SJGZ/）
│   │                       NetTVRecordConfigCb（BU_SJLB/）
│   └── demo/             ← 调用示例
│       ├── Common/       ← 通用功能示例
│       │   ├── config/       ← 配置Get/Set 完整演示
│       │   └── capability/   ← 能力集查询示例
│       └── BG6_ZHSJ/     ← BG6 部门特有功能示例
│           ├── alarm/        ← 报警监听示例
│           ├── discovery/    ← 设备发现示例
│           └── http_face/    ← HTTP 人脸数据库 API 示例
├── sdk_client/           ← 客户端（上位机/平台侧集成）
│   ├── include/          ← C语言对外API（NetTVSDKClientInterface.h）
│   ├── src/
│   │   ├── business/     ← 业务层：会话管理、报警监听、命令执行、设备发现、录像帧流、语音对讲
│   │   │   ├── Common/   ← SessionManager、UserSession、CommandExecutor、ErrorManage、VoiceComHub、RecordFrameHub、ConfigQuery、ConfigHelpers
│   │   │   └── BG6_ZHSJ/ ← DiscoveryProber
│   │   │                   AlarmListener、RecordFrameStream、VoiceComStream（BU_SJCL/）
│   │   └── interface/    ← C API入口（NetTVSDKClientInterface.cpp）
│   └── demo/             ← 调用示例
│       ├── Common/       ← 通用功能示例
│       │   ├── config/       ← 配置Get/Set 完整演示
│       │   └── capability/   ← 能力集查询示例
│       └── BG6_ZHSJ/     ← BG6 部门特有功能示例
│           ├── alarm/        ← 报警监听示例
│           ├── discovery/    ← 设备发现示例
│           └── http_face/    ← HTTP 人脸数据库 API 示例
└── sdk_share/            ← 共享工具库
    ├── include/          ← 公共类型定义(NetTVSDKCommon.h)、URL宏(NetTVSDKHttpUrl.h)、传输抽象(NetTVSDKTransport.h)
    └── tools/            ← 数据转换(convert/)、JSON处理、设备发现、HTTP工具、日志、设计模式(design/)
```
