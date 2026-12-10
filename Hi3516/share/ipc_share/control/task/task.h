/**
 * @FilePath     : task.h
 * @Author       : zjc
 * @Date         : 2022-11-01 00:00:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:04
 * @Description  : 命令基类：保存任务报文、请求者回调与订阅者，提供结果回发和异步发布
 */
#pragma once
#include <functional>
#include <string>
#include <set>
#include <mutex>
#include <queue>

#include "Json.h"
#include "common_define.h"
/* 命令相关 */
namespace Task
{

    /**
     * @brief 任务结果回调指针
     */
    using ResultCallback = std::function<int(const void *, int, int, void *)>;

    // 自定义比较器
    struct ResultCallbackCompare
    {
        bool operator()(const ResultCallback &lhs, const ResultCallback &rhs) const
        {
            return lhs.target_type().before(rhs.target_type());
        }
    };
    /**
     * @brief 任务信息结构体
     * @note  按 enRequester 排序，同一来源的多个连接在 m_infos 里只保留一条。
     */
    typedef struct Info_
    {
        /* websocket/UDS 连接句柄；结果按该句柄回发，nullptr 表示没有连接（内部任务）。 */
        void *pHandler = nullptr;
        /* 原始请求报文，含 ActionCode 与 Data；任务从 Data 里解析参数。 */
        std::string data;
        /**
         * @brief 任务请求者
         */
        Common::Requester_E enRequester = Common::REQUESTER_NONE;
        /**
         * @brief 任务结果回调
         */
        ResultCallback fnResultCallbacks;
        /**
         * @brief 任务唯一ID
         */
        int nUniqueId = 0;
        /* 报文里的 UserName，只用于回包回显；权限判断不能采信它。 */
        std::string user;
        /* 连接绑定的在线用户ID，0 表示没有登录态（模型写命令据此校验管理员） */
        int nOnlineUserId = 0;
        /* 任务操作者Ip */
        std::string strIp;
        bool operator<(const Info_ &stInfo) const
        {
            return this->enRequester < stInfo.enRequester;
        }
    } Info_S;

    /**
     * @brief 命令基类：一个任务码对应一个实例，实例由 CTaskManage 常驻持有。
     * @note  同一实例会被多个连接复用，set_info 与 result 之间用 m_mtx 保护；
     *        handle() 在调用方线程同步执行，执行期间该线程不能再处理其他命令。
     */
    class CTask
    {
    public:
        /**
         * @brief   : 构造任务实例
         * @param    {std::string} taskData：任务报文，可后续由 set_info 覆盖
         * @return   {void}
         */
        CTask(std::string taskData = std::string()) : m_taskData(taskData) {}
        /**
         * @brief   : 析构任务实例
         * @return   {void}
         */
        virtual ~CTask() {}
        /**
         * @brief   : 执行任务
         * @return   {void}
         * @note    : 由 CTaskManage::execute 在调用方线程同步调用；实现需自行决定
         *            同步回包还是启动后台流程后异步 result。
         */
        virtual void handle() = 0;

        /**
         * @brief   : 登记一次异步结果处理
         * @param    {std::function<void(std::string)>} fnDealFunc：收到结果报文时调用的函数
         * @return   {void}
         * @note    : 按先进先出排队，每个结果报文取一个处理函数。
         */
        void deal_result(std::function<void(std::string)> fnDealFunc);
        /**
         * @brief   : 丢弃所有待处理的异步结果处理函数
         * @return   {void}
         */
        void clear_deal_result();
        /**
         * @brief   : 用队首处理函数消费一条异步结果
         * @param    {std::string} data：异步返回的完整报文
         * @return   {void}
         * @note    : 没有登记处理函数时直接返回，不打印结果日志。
         */
        void deal_result(std::string data);
        /**
         * @brief   : 取出报文中的 Data 节点
         * @param    {std::string} jsonData：完整请求报文
         * @return   {std::string} Data 节点序列化结果；解析失败时返回原报文，Data 为空时返回根节点
         */
        std::string get_data(std::string jsonData);
        /**
         * @brief   : 向所有等待中的请求者回发结果
         * @param    {std::string} res：Data 部分的 JSON
         * @param    {int} nRet：Return 字段，0 表示成功
         * @return   {int} 固定返回 0；回发后清空任务报文和请求者集合
         */
        int result(std::string res, int nRet = 0);
        /**
         * @brief   : 向所有等待中的请求者回发空结果
         * @param    {int} nRet：Return 字段，表示错误码
         * @return   {void}
         */
        void result(int nRet);

        /**
         * @brief   : 向订阅者推送一条通知
         * @param    {std::string} message：Data 部分的 JSON，统一补 ActionCode、DeviceName、Return=0
         * @return   {void}
         * @note    : 不发给请求者，只发给注册过 register_subscribe 的连接。
         */
        void publish(std::string message);

        /**
         * @brief   : 向订阅者推送已组好头的报文
         * @param    {const void} *pData：完整报文
         * @param    {int} nLen：报文字节数
         * @return   {void}
         */
        void publish(const void *pData, int nLen);

        /**
         * @brief   : 判断报文是不是异步结果
         * @param    {std::string} jsonData：收到的报文
         * @return   {bool} true：带 Return 字段，交给 deal_result 处理；false：按新命令执行
         */
        bool is_result(std::string jsonData);
        /**
         * @brief   : 记录本次请求并解析报文参数
         * @param    {int} nActionCode：任务码
         * @param    {Info_S} stInfo：连接句柄、原始报文、请求者和在线用户ID
         * @return   {void}
         * @note    : 解析出的 UserName、UniqueId 写入成员；请求者按 enRequester 去重后插入 m_infos。
         */
        void set_info(int nActionCode, Info_S stInfo);

        /**
         * @brief   : 设置任务码
         * @param    {int} nActionCode：命令码，绑定任务时写入
         * @return   {void}
         */
        void set_actionCode(int nActionCode);

        /**
         * @brief   : 取任务码
         * @return   {int} 当前命令码，-1 表示还没绑定
         */
        int get_actionCode();
        /**
         * @brief   : 设置回包里的 UserName
         * @param    {std::string} user：操作者名称
         * @return   {void}
         */
        void set_user(std::string user);

        /**
         * @brief   : 设置任务操作者 Ip
         * @param    {std::string} strUserIp：操作者 IP，写操作日志时作为来源地址
         * @return   {void}
         */
        void set_userIp(std::string strUserIp);

        /**
         * @brief   : 填充回包公共头
         * @param    {std::string} &data：Data 部分 JSON，函数内替换为完整报文
         * @param    {int} nActionCode：命令码
         * @return   {void}
         */
        void fill_head(std::string &data, int nActionCode);
        /**
         * @brief   : 填充带 Return 字段的回包公共头
         * @param    {std::string} &data：Data 部分 JSON，函数内替换为完整报文
         * @param    {int} nActionCode：命令码
         * @return   {void}
         */
        void fill_returnHead(std::string &data, int nActionCode);
        /**
         * @brief   : 判断本次请求是否来自指定入口
         * @param    {Common::Requester_E} enRequester：请求来源，如网页、SSL 网页、运维
         * @return   {bool} true：m_infos 中存在该来源；false：不存在
         * @note    : 同一来源的多个连接在 m_infos 里只保留一条。
         */
        bool verify_requester(Common::Requester_E enRequester);

        /**
         * @brief   : 注册通知订阅者
         * @param    {ResultCallback} fnResultCallback：publish 时调用的发送函数
         * @return   {void}
         * @note    : 只在服务初始化阶段调用；运行期 publish 不加锁遍历 m_subscribe。
         */
        void register_subscribe(ResultCallback fnResultCallback);

    private:
        /**
         * @brief   : 拼装统一的回包报文
         * @param    {std::string} data：Data 部分 JSON
         * @param    {int} nRet：Return 字段
         * @param    {Info_S} stInfo：取 UserName、UniqueId 和连接信息
         * @return   {std::string} 带 ActionCode、DeviceName、UserName、Return 的完整报文
         */
        std::string fill_common(std::string data, int nRet, const Info_S &stInfo);

    protected:
        /**
         * @brief 任务数据：最近一次请求的原始报文
         */
        std::string m_data;
        /* 从 m_data 取出的 Data 节点，任务实现按需解析，不再重复取。 */
        std::string m_taskData;
        /**
         * @brief 任务码
         */
        int m_nActionCode = -1;
        /**
         * @brief 任务信息
         */
        std::set<Info_S> m_infos;
        /**
         * @brief 操作者
         */
        std::string m_user = std::string();
        /* 任务操作者Ip */
        std::string m_strUserIp = std::string();
        /* 连接绑定的在线用户ID，0 表示没有登录态 */
        int m_nOnlineUserId = 0;
        /**
         * @brief 订阅者集合：按回调类型去重，避免同一入口重复推送
         */
        std::set<ResultCallback, Task::ResultCallbackCompare> m_subscribe;
        /**
         * @brief 任务结果
         */
        bool m_bResult = false;
        /* 待处理的异步结果函数队列；lock: m_mtx 保护，先进先出。 */
        std::queue<std::function<void(std::string)>> m_fnDealResults;
        /* lock: 保护 m_infos、m_fnDealResults 以及 result 期间的请求者遍历。 */
        std::mutex m_mtx;
    };

}
