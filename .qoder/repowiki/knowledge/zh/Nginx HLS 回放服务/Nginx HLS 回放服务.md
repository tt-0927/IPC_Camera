---
kind: external_dependency
name: Nginx HLS 回放服务
slug: nginx
category: external_dependency
category_hints:
    - vendor_identity
scope:
    - '**'
source_files:
    - docs/IPC_CAMERA_AI_PROJECT_CONTEXT.md
---

设备回放主路径是录像查询 + Nginx 静态 HLS，而不是 live555 RTSP 回放。直播正常但回放失败时，应优先检查 record 生成的 TS/m3u8、录像数据库和 Nginx 配置。

Nginx 作为目标机 rootfs 中的部署组件，不在源码树内实现。