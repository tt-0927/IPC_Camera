---
kind: external_dependency
name: live555 RTSP/RTP 流媒体库
slug: live555
category: external_dependency
category_hints:
    - framework_behavior
scope:
    - '**'
source_files:
    - Hi3516/share/ipc_share/push_stream/rtsp/rtsp_server.cpp
    - docs/IPC_CAMERA_RTSP_LIVE555_DEEP_DIVE.md
---

项目不直接调用 live555 API，而是通过 `CRtspServer` / `rtspServer_base` 封装，采用生产者写队列、live555 FramedSource 按需拉取的模型。

- URL 约定：主码流 `/Streaming/Channels/101`，子码流 `/Streaming/Channels/102`。
- 普通型号每路 RTSP 队列只有 4 个视频帧和 4 个音频帧，最多 4 个客户端；新客户端请求 IDR，关键参数集到来前丢弃普通帧。
- teardown 时若未 join 相关线程，存在 UAF 风险，需按源码实际生命周期处理。

该行为是稳定集成模式，不是版本绑定 bug；具体方法名以 live555 官方文档为准。