# Hi3516 upgrade 升级程序

独立进程接收网页 CGI、ONVIF HTTP 和 MQTT 云端转发的升级请求，从本次包读取清单并安装文件。完整网页包在校验和网络配置恢复成功后清理旧网页，再重启设备。

## 代码入口

| 路径 | 职责 |
| --- | --- |
| `main.cpp` | 信号、日志和时区初始化；启动不删除网页 |
| `manage/upgrade_logic.cpp` | 整包预检查、安装、网络配置备份恢复和成功/失败处理 |
| `manage/package_manifest_reader.*` | 从受限 tar 数据区列成员、读取清单和流式安装 |
| `manage/manifest_manage.*` | 清单解析、逐文件 SHA-256 校验、受限网页清理 |
| `manage/data_manage.*` | 当前进程内的升级查询状态 |
| `communication/` | UDS 请求和状态通信 |
| `tests/` | 使用临时安装根的生产代码主机测试 |

格式、兼容性和失败规则见 [升级包清单与安装规则](../../docs/upgrade/升级包清单格式规范.md)。首次切换升级程序见 [首次迁移计划](../../docs/upgrade/升级程序首次迁移.md)。

## 修改约束

- 保留 Hi3516 包头和 `version[0]` 的 NUL，ONVIF 上传入口依赖它。
- 只校验本次包内清单，不能枚举板上历史清单来决定本次安装结果。
- 只有明确的完整网页包能清理 `/var/www/html`，顶层 opt 保留且不跟随软链。
- 网络恢复、网页清理和结果保存失败都不能报告整次升级成功。
- 直接覆盖文件没有全文件回滚保证。

未改动的网络配置在恢复时不重写，但 tar 覆盖被 `chattr +i` 锁定的 DNS 文件仍会失败；程序不自动解锁。任意构造 tar 的目录软链绕过风险与板端待验证项见上述安装规则和迁移计划。

## 主机测试与构建

```sh
bash hi3516_ipc/upgrade/tests/run_host_tests.sh --tar /usr/bin/tar
bash hi3516_ipc/upgrade/tests/run_host_tests.sh --tar /usr/bin/busybox
./build.sh -m upgrade
```

命令从工作区根目录运行。固件构建前核对当前平台分支、型号、镜头和 CMake 缓存来源；`stream` 编译不能代替独立 `upgrade` 目标。主机测试不调用真实 reboot，不能替代板端断电和首次迁移演练。
