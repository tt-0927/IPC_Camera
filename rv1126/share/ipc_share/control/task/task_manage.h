/***
 * @FilePath     : task_manage.h
 * @Author       : zhangjc (zhangjc@kfb.cn)
 * @Date         : 2024-09-30 14:05:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:04
 * @Description  : 任务表：按命令码绑定任务实例，分发执行、结果回投与订阅推送
 */

#pragma once

#include <map>
#include <memory>
#include <vector>
#include <set>

#include "dlog.h"
#include "av_task.h"
#include "capture_task.h"
#include "preview_task.h"
#include "system_task.h"
#include "web_plugin_task.h"
#include "network_task.h"
// #include "ReplayTask.h"
#include "record_task.h"
#include "task.h"
#include "user_task.h"
#include "event_task.h"
#include "picture_task.h"
#include "register_task.h"

class CTaskManage
{
public:
    /**
     * @brief   : 构造任务表
     * @return   {void}
     */
    CTaskManage() = default;
    /**
     * @brief   : 析构任务表
     * @return   {void}
     */
    ~CTaskManage() = default;
    /**
     * @brief   : 绑定任务
     * @tparam TaskType 任务类
     * @param    {int} nActionCode：命令码
     * @return   {void}
     * @note    : 只在启动阶段调用，运行期任务表只读，execute/publish 不加锁。
     */
    template <class TaskType>
    void bind(int nActionCode)
    {
        m_taskMap[nActionCode] = std::make_shared<TaskType>();
        m_taskMap[nActionCode]->set_actionCode(nActionCode);
        // m_taskMap[nActionCode] = []() -> std::shared_ptr<Task::CTask> {
        //     return std::make_shared<TaskType>();
        // };
    }
    /**
     * @brief   : 按命令码执行任务或投递异步结果
     * @param    {int} nActionCode：命令码
     * @param    {Task::Info_S} stInfo：连接句柄、原始报文、请求者和在线用户ID
     * @return   {int} 0：已处理；-1：命令码未绑定或任务实例为空
     * @note    : 报文带 Return 字段时按异步结果交给任务，不再执行 handle。
     */
    int execute(int nActionCode, Task::Info_S stInfo);
    /**
     * @brief   : 为下一次异步结果登记处理函数
     * @param    {int} nActionCode：命令码
     * @param    {std::function<void(std::string)>} fnDealFunc：结果处理函数
     * @return   {void}
     */
    void deal_result(int nActionCode, std::function<void(std::string)> fnDealFunc);
    /**
     * @brief   : 为单个命令码注册订阅
     * @param    {int} nActionCode：命令码
     * @param    {Task::ResultCallback} fnResultCallback：推送回调
     * @return   {void}
     */
    void register_subscribe(int nActionCode, Task::ResultCallback fnResultCallback);
    /**
     * @brief   : 批量注册订阅
     * @param    {std::vector<int>} actionCode：命令码列表
     * @param    {Task::ResultCallback} fnResultCallback：推送回调
     * @return   {void}
     * @note    : 命令码未绑定时逐个报错跳过，不影响其余命令码。
     */
    void register_subscribe(std::vector<int> actionCode, Task::ResultCallback fnResultCallback);
    /**
     * @brief   : 发布已组好头的报文
     * @param    {int} nActionCode：命令码
     * @param    {const void} *pData：完整报文
     * @param    {int} nLen：报文字节数
     * @return   {int} 0：已交给任务；-1：命令码未绑定或任务实例为空
     */
    int publish(int nActionCode, const void *pData, int nLen);
    /**
     * @brief 以任务统一报文头发布异步通知（ActionCode、DeviceName、Return=0）
     * @param nActionCode 命令码
     * @param message Data 部分的 JSON 字符串
     * @return int 0 成功，<0 任务未绑定
     */
    int publish(int nActionCode, const std::string &message);

private:
    /**
     * @brief 任务map，<命令码，任务类>
     * @note  任务实例常驻复用，启动阶段由 bind 写入，运行期只读。
     */
    std::map<int, std::shared_ptr<Task::CTask>> m_taskMap;
    // std::map<int, std::function<std::shared_ptr<Task::CTask>()>> m_taskMap;
    /**
     * @brief 订阅map, <命令码，回调函数>
     */
    // std::map<int, std::set<Task::ResultCallback, Task::ResultCallbackCompare>> m_subscribeMap;
};
