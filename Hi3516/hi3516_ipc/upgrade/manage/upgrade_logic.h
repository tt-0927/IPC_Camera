/*
 * @FilePath     : upgrade_logic.h
 * @Author       : yanzeh yanzeh@kfb.cn
 * @Date         : 2023-08-26 11:22:29
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-20 16:28:00
 * @Description  : 升级逻辑模块
 */
#pragma once

#include "IpcRet.h"
#include "upgrade_define.h"
#include "manifest_manage.h"

/**
 * @brief 提交升级请求，创建分离线程执行安装。
 * @param stUpgradeInfo 上传文件路径等请求数据，函数复制路径后交给升级线程。
 * @return OK：线程已创建；负值：已有升级在运行或请求未能启动。
 * @note OK 不代表安装成功；后续结果通过升级查询状态获取。
 */
IpcRet_E upgrade_start(UpgradeInfo_S stUpgradeInfo);

/**
 * @brief 清理升级上传目录遗留文件。
 * @return {void} 失败只记录日志，不改变持久升级阶段。
 * @note 进程启动时调用一次，清除上次升级中断（如断电）残留的升级包，
 *       避免残留包长期占用 flash
 */
void upgrade_logic_cleanup_upload_leftover(void);

/** @brief 安装并校验整个升级文件，调用者负责成功后的上传清理和重启。
 * @param source 升级文件路径，调用期间内容应保持不变。
 * @param root 安装根，产品使用 /，主机测试使用临时目录。
 * @param error 首个失败对象及错误码；开始调用时清空旧错误。
 * @param tarExecutable tar 或 BusyBox 可执行文件。
 * @return OK：安装、配置恢复、所需清理、同步和完成记录均成功；负值：本次未完成。
 * @note 调用者须串行执行并忽略 SIGPIPE；失败可能已覆盖部分文件，只恢复本次网络备份。 */
IpcRet_E upgrade_install_package_file(const char *source,
                                      const std::string &root,
                                      UpgradeError_S &error,
                                      const char *tarExecutable = "tar");
