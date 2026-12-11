---
kind: external_dependency
name: FFmpeg 录像封装工具链
slug: ffmpeg
category: external_dependency
category_hints:
    - vendor_identity
scope:
    - '**'
source_files:
    - docs/IPC_CAMERA_AI_PROJECT_CONTEXT.md
---

`record` 进程接收 stream 经 TCP 10001 发送的编码音视频，使用 FFmpeg 直接 remux 为 MPEG-TS，按 60 秒和关键帧切片并维护 m3u8；回放通过 Nginx 静态 HLS 提供，不走 live555 RTSP。

这是部署侧的外部二进制依赖，ABI 与目标机 musl 环境有关；新增录像格式或切片策略时应优先检查 record 进程而非 stream。