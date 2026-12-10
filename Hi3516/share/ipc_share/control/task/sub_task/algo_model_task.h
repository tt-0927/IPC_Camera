/**
 * @FilePath     : algo_model_task.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 14:05:42
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:04
 * @Description  : 算法模型管理命令（7110~7116）
 */
#pragma once

#include "task_sub_class.h"

/**
 * @brief 算法模型管理命令：每个类对应一个命令码，handle() 把请求转给模型任务管理器。
 * @note  7110 查询目录与状态；7112 按 task_id 查询任务；7111 按 models 数组创建下载，
 *        已安装模型跳过并回 already_installed；7113 按 task_id 取消；7114 删除模型，
 *        已删除时回 already_missing；7115 导入本地模型，受理后回 upload_token；
 *        7116 只作为 publish 订阅锚点，不响应同步请求。
 */
namespace Task
{
namespace AlgoModelTask
{
TaskSubClass(GetStatus)    /* 7110 查询目录与状态 */
TaskSubClass(GetTask)      /* 7112 查询任务 */
TaskSubClass(CreateDownload) /* 7111 创建下载任务 */
TaskSubClass(CancelTask)   /* 7113 取消下载任务 */
TaskSubClass(DeleteModel)  /* 7114 删除模型 */
TaskSubClass(ImportModel)  /* 7115 本地导入 */
TaskSubClass(NotifyStatus) /* 7116 任务状态异步推送（只作为 publish 订阅锚点） */
}
}
