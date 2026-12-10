/**
 * @FilePath     : web_server.h
 * @Author       : zhangjc (zhangjc@kfb.cn)
 * @Date         : 2024-10-08 13:46:32
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:04
 * @Description  : 网页 WebSocket 服务端：接收网页命令并分发任务，维护连接与在线用户，推送事件通知
 */

#pragma once

#include "task_manage.h"
#include "Singleton.h"
#include "IpcRet.h"
#include "WebSocketServer.h"
#include "IOBase.h"

#include <atomic>

/* 连接信息结构体 */
typedef struct _ConnectionInfo_
{
    void *pHandle = nullptr; /* 通信句柄 */
    std::string ip;          /* 通信IP */
    int userId = 0;          /* 在线用户ID，未登录时为0 */
} ConnectionInfo_S;

/* 待清理的连接信息 */
typedef struct _PendingCleanup_
{
    std::string ip;        /* IP地址 */
    int userId = 0;        /* 用户ID */
    time_t disconnectTime; /* 断开时间：秒级时间戳，用于和重连宽限期比较 */
} PendingCleanup_S;

/**
 * @brief 网页 WebSocket 服务端。
 * @note  连接映射与待下线列表由 m_connectionMutex 保护；清理线程每秒检查一次待下线记录。
 */
class CWebServer : public CSingleton<CWebServer>
{
    /**
     * @brief   : 构造服务端；单例只能由 CSingleton 创建
     * @return   {void}
     */
    CWebServer() = default;
public:
    /**
     * @brief   : 析构服务端
     * @return   {void}
     */
    ~CWebServer() = default;
    friend class CSingleton<CWebServer>;

    /**
     * @brief   : 启动 WebSocket 监听并启动连接清理线程
     * @return   {IpcRet_E} OK：成功
     * @note    : 重复调用会重复创建监听和线程，只能在服务初始化阶段调用一次。
     */
    IpcRet_E init();
    /**
     * @brief   : 停止连接清理线程并释放监听
     * @return   {IpcRet_E} OK：成功
     * @note    : 返回前等待清理线程退出。
     */
    IpcRet_E deinit();
    /**
     * @brief   : 绑定任务表并注册本服务要推送的通知
     * @param    {std::shared_ptr<CTaskManage>} pTaskManage：任务表，生命周期需覆盖本服务
     * @return   {void}
     * @note    : 订阅在初始化阶段注册完，运行期不再增删。
     */
    void set_taskManage(std::shared_ptr<CTaskManage> pTaskManage);
    /**
     * @brief   : 向网页连接发送报文
     * @param    {const void} *pData：完整报文
     * @param    {int} nDataLen：报文字节数
     * @param    {int} nActionCode：命令码
     * @param    {void} *pHandle：目标连接句柄，nullptr 表示广播给所有连接
     * @return   {int} 0：成功，非 0：监听句柄为空或发送失败
     */
    int send(const void *pData, int nDataLen, int nActionCode, void *pHandle = nullptr);
    /**
     * @brief   : 设置心跳报文
     * @param    {const void} *pData：心跳报文
     * @param    {size_t} nLength：报文长度
     * @return   {void}
     * @note    : 当前没有实现，保留声明供旧调用方链接；心跳由网络层自行处理。
     */
    void set_heartbeat(const void *pData, size_t nLength);
    /**
     * @brief   : 处理心跳消息
     * @param    {Net::Message_S&} stMessage：收到的消息
     * @param    {Net::UserParam_S&} stUserParam：连接参数
     * @return   {void}
     */
    void deal_heartbeat(Net::Message_S& stMessage, Net::UserParam_S &stUserParam);
    /**
     * @brief   : 处理连接建立/断开事件
     * @param    {Net::Message_S&} stMessage：状态消息，pData 指向 int 状态码
     * @param    {Net::UserParam_S&} stUserParam：连接参数
     * @return   {void}
     * @note    : 建立时登记连接并通知状态观察者；断开时按用户保留重连宽限期。
     */
    void deal_status(Net::Message_S& stMessage, Net::UserParam_S &stUserParam);
    /**
     * @brief   : 处理网页命令并交给任务表执行
     * @param    {Net::Message_S&} stMessage：命令报文，函数内解析 ActionCode
     * @param    {Net::UserParam_S&} stUserParam：连接参数
     * @return   {void}
     * @note    : 从连接映射取在线用户ID，任务据此校验管理员权限，不采信报文里的 UserName。
     */
    void deal_message(Net::Message_S& stMessage, Net::UserParam_S &stUserParam);

    /**
     * @brief 获取登录设备客户端的ip
     * @return std::string 客户端IP
     */
    std::string get_loginclient_ip();

    /**
     * @brief 获取使用者设备客户端的ip
     * @return std::string 客户端IP
     */
    std::string get_userclient_ip();

    /**
     * @brief   : 取连接绑定的在线用户ID
     * @param    {const void} *pHandle：websocket 连接句柄
     * @return   {int} 在线用户ID；未登录或连接不存在返回 0
     */
    int getOnlineUserId(const void *pHandle);

    /**
     * @brief   : 设置网络状态观察者
     * @param    {Common::StatusCallback} observer：网页连接建立/断开时回调
     * @return   {void}
     */
    void set_statusObserver(Common::StatusCallback observer);

    /**
     * @brief   : 检查指定IP是否存在活跃的已登录连接
     * @param    {std::string} ip：客户端IP
     * @return   {bool} true：存在活跃已登录连接，false：不存在
     */
    bool hasActiveLoggedInConnectionByIp(const std::string &ip);

    /**
     * @brief   : 按IP移除待下线记录
     * @param    {std::string} ip：客户端IP
     * @return   {void}
     */
    void clearPendingCleanupByIp(const std::string &ip);

private:
    /**
     * @brief   : 启动清理连接信息线程
     * @return   {void}
     */
    void startCleanupThread();

    /**
     * @brief   : 停止清理连接信息线程
     * @return   {void}
     * @note    : 置停止标志后 join，返回时线程已退出。
     */
    void stopCleanupThread();

    /**
     * @brief   : 清理连接信息线程函数
     * @return   {void}
     * @note    : 每秒扫描待下线列表，超过重连宽限期仍未回连的才真正下线。
     */
    void cleanupThreadFunc();

    /**
     * @brief   : 为不同任务构建结果回调
     * @param    {int} nActionCode：任务码
     * @return   {Task::ResultCallback} 任务结果回调
     */
    Task::ResultCallback buildResultCallback(int nActionCode);

    /**
     * @brief   : 登录结果发送前立即绑定在线用户ID
     * @param    {void} *pData：发送数据
     * @param    {int} nDataLen：数据长度
     * @param    {int} nActionCode：任务码
     * @param    {void} *pHandle：websocket连接句柄
     * @return   {int} 0：沿用发送结果，非0：发送失败时的返回值
     */
    int sendWithLoginBind(const void *pData, int nDataLen, int nActionCode, void *pHandle);

    /**
     * @brief   : 添加websocket连接句柄、IP至 句柄 -> 连接信息映射管理
     * @param    {void*} pHandle websocket连接句柄
     * @param    {string&} ip 连接的IP地址
     * @return   {void}
     */
    void addConnection(void* pHandle, const std::string& ip);

    /**
     * @brief   : 从句柄 -> 连接信息映射管理移除websocket连接句柄
     * @param    {void*} pHandle websocket连接句柄
     * @return   {void}
     * @note    : 最后一个连接断开时只登记待下线，实际下线要等重连宽限期结束。
     */
    void removeConnection(void* pHandle);

    /**
     * @brief   : 为连接关联用户ID，并取消该ID的待下线状态
     * @param    {void} *pHandle：websocket连接句柄
     * @param    {int} userId：在线用户ID
     * @return   {bool} true：关联成功，false：关联失败
     */
    bool setUserIdForConnection(void *pHandle, const int userId);

    /**
     * @brief   : 为连接取消关联用户ID，并取消该ID的待下线状态
     * @param    {void} *pHandle websocket连接句柄
     * @param    {int} userId 在线用户ID
     * @return   {void}
     */
    void deleteUserIdForConnection(void *pHandle, const int userId);

    /**
     * @brief   : 检查指定用户ID是否还有其他活动连接
     * @param   {int} userId 要检查的用户ID
     * @return  {bool} true 如果存在其他连接 false 如果不存在
     * @note    : 调用方必须已持有 m_connectionMutex。
     */
    bool hasOtherConnections(const int userId);

    /**
     * @brief   : 处理用户真正下线
     * @param    {int} userId 在线用户ID
     * @param    {string} &ip 连接的IP地址
     * @return   {void}
     * @note    : 通过任务表执行 AC_DELETE_ONLINE_USERS；任务表未绑定时只打印错误。
     */
    void handleUserOffline(const int userId, const std::string &ip);

#if CAP_AUDIO_OUTPUT
    /**
     * @brief   : 用户下线后，关闭对讲/广播任务
     * @param    {string} &ip 下线用户的IP地址
     * @return   {void}
     */
    void closeAudio(const std::string &ip);
#endif

private:
    /* 网络监听与发送句柄；deinit 后置空。 */
    std::shared_ptr<Net::IOBase> m_pHandler = nullptr;
    /* 非拥有引用；由 ControlManage 创建并保证生命周期覆盖本服务。 */
    std::shared_ptr<CTaskManage> m_pTaskManage = nullptr;
    std::string m_heartbeat;

    /* 登录设备IP */
    std::string m_LoginDeviceIp;
    /* 使用者的设备IP */
    std::string m_UserDeviceIp;

    /* 网页连接建立/断开通知回调；未设置时不回调。 */
    Common::StatusCallback m_statusObserver;

    /* 在线连接管理 */
    /* 句柄 -> 连接信息映射管理；lock: m_connectionMutex 保护。 */
    std::map<void *, ConnectionInfo_S> m_mapConnections;
    /* 待清理的连接信息；lock: m_connectionMutex 保护，一个 userId 最多一条。 */
    std::vector<PendingCleanup_S> m_vecPendingCleanup;
    /* lock: 保护 m_mapConnections 与 m_vecPendingCleanup。 */
    std::mutex m_connectionMutex;
    /* 清理线程；由 startCleanupThread 创建、stopCleanupThread join。 */
    std::thread m_cleanupThread;
    /* 停止清理标志；置 true 后线程退出循环。 */
    std::atomic<bool> m_bStopCleanup;
    /* 清理检查间隔(秒) */
    const int CLEANUP_CHECK_INTERVAL = 1;
    /* 重连宽限期(秒) */
    const int RECONNECT_GRACE_PERIOD = 5;
};
