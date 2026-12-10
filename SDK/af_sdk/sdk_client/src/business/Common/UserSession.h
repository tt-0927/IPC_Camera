/**
 * @file UserSession.h
 * @author tianl (tianl@kfb.cn)
 * @date 2026-07-28
 * @LastEditors  : qinjt@kfb.cn
 * @LastEditTime : 2026-07-28
 *
 * @brief UserSession 模块接口与类型定义
 * 功能说明：
 * 1. 声明 UserSession 模块对外接口和数据类型
 * 2. 定义模块依赖的常量、回调或辅助类型
 * 3. 为调用方提供明确且稳定的编译期契约
 */
#pragma once

#include <tvsdkhttplib.h>
#include <string>
#include <thread>
#include <atomic>
#include <map>
#include <mutex>
#include <memory>
#include <iostream>
#include <condition_variable>

#include "NetTVSDKClientInterface.h"

/* 前置声明（CAlarmListener 定义于全局作用域）：裁剪 BU_SJCL 时仅声明不引入 */
class CAlarmListener;
#ifndef BU_SJCL_EXCLUDE
#include "BG6_ZHSJ/BU_SJCL/AlarmListener.h"
#endif

using namespace tvsdk;

/* 用户句柄类型 */
typedef void* LPUSER_HANDLE;

/* 会话断开回调函数类型 */
using OnSessionLostCallback = std::function<void(LPUSER_HANDLE)>;

struct CommandRequest_S
{
    /* 基础信息 */
    std::string method;         /* "GET", "POST", "PUT", "DELETE" */
    std::string url;            /* 基础 URL */

    /* 数据部分 */
    std::string jsonBody;       /* JSON 字符串 body */
    std::map<std::string, std::string> queryParams; /* URL 查询参数 ?key=val */

    /* 二进制拓展 (如果需要上传文件) */
    const char* binData = nullptr;
    size_t binSize = 0;

    /* 构造函数简化使用 */
    CommandRequest_S(const std::string& strMethod, const std::string& strUrl) : method(strMethod), url(strUrl) {}
    CommandRequest_S() = default;
};

class CUserSession : public std::enable_shared_from_this<CUserSession>
{
public:
    CUserSession(LPUSER_HANDLE userHand,  const std::string& host, int nPort,
                 const std::string& user, const std::string& pass,
                 int nHbInterval, int nMaxRetry,
                 int nConnectTimeout, int nReceiveTimeout,
                 OnSessionLostCallback callback);
    ~CUserSession();

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 初始化并验证登录（带Digest认证）
     * @return 成功返回true，失败返回false
     */
    bool ConnectAndLogin();

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 启动心跳线程
     */
    void StartHeartbeat();

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 停止会话（线程安全）
     * @details 停止所有线程，关闭客户端连接，设置离线状态
     */
    void Stop();

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 重连循环（内部使用）
     * @details 使用指数退避策略重新登录，成功后恢复心跳和报警监听
     */
    void ReconnectLoop();

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 发送请求到设备
     * @param [in] req 请求参数
     * @param [out] outRespBody 响应体输出
     * @return 成功返回true，失败返回false
     */
    bool SendRequest(const CommandRequest_S& req, std::string& outRespBody);

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 设置报警回调函数
     * @param [in] cb 报警回调函数指针
     * @param [in] pUserData 用户数据
     */
    void SetAlarmCallback(NET_AlarmCallBack cb, void* pUserData);

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 设置通道状态回调函数
     * @param [in] cb 通道状态回调函数指针
     * @param [in] pUserData 用户数据
     */
    void SetChannelStatusCallback(NET_ChannelStatusCallBack cb, void* pUserData);

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 开始监听报警消息
     * @return 成功返回true，失败返回false
     */
    bool StartAlarmListen();

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 停止监听报警消息
     * @return 成功返回true，失败返回false
     */
    bool StopAlarmListen();

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 获取在线状态
     * @return 在线返回true，离线返回false
     */
    bool IsOnline() const { return m_bOnline; }

    /**
     * @brief 设置自动重连开关
     * @param [in] bEnable TRUE启用自动重连，FALSE禁用
     * @note 禁用后，心跳失败达上限时仅通知上层会话断开，不再启动ReconnectLoop
     *       与海康 NET_DVR_SetReconnectCallBack、大华 CLIENT_SetAutoReconnect 对齐
     */
    void SetAutoReconnect(bool bEnable) { m_bAutoReconnect = bEnable; }

    /**
     * @brief 获取自动重连开关状态
     * @return TRUE表示启用，FALSE表示禁用
     */
    bool IsAutoReconnect() const { return m_bAutoReconnect; }

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 获取用户句柄
     * @return 用户句柄
     */
    LPUSER_HANDLE GetUserId() const { return m_hUser; }

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 获取会话ID
     * @return 会话ID
     */
    std::string GetSessionId() const { return m_strSessionId; }

    /**
     * @brief 更新当前会话使用的 HTTP 鉴权凭据
     * @param [in] strUsername 用户名
     * @param [in] strPassword 新密码
     * @return 成功返回 true，参数无效返回 false
     */
    bool UpdateCredentials(const std::string& strUsername, const std::string& strPassword);
    
    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 获取设备主机地址
     * @return 主机地址
     */
    std::string GetHost() const { return m_strHost; }

    /**
     * @brief 获取本会话对端的设备类型
     * @return 设备类型，参见枚举 NET_DEVICE_TYPE_E；未登录/未识别时为 NET_DTYPE_UNKNOWN
     * @details 由 NET_clientLogin 拉取 /TVAPI/V1.0/Device/GetInfo 后写入，
     *          供 ConfigQuery 做命令支持性校验与专属结构体分发。
     */
    INT32 GetDeviceType() const { return m_nDeviceType; }

    /**
     * @brief 设置本会话对端的设备类型
     * @param [in] nType 设备类型，参见枚举 NET_DEVICE_TYPE_E
     */
    void SetDeviceType(INT32 nType) { m_nDeviceType = nType; }

private:
    /**
 * @author tianl (tianl@kfb.cn)
     * @brief SSE长连接循环线程函数（备用心跳方式）
     */
    /**
     * @brief   : 回收线程对象：非当前线程则有界等待后 join，否则（超时/自回收）detach。
     * @param [in,out] stThread 待回收的线程对象，回收后不可再使用。
     * @param [in] pExited 与该线程配对的退出标志（由 SpawnLoopThread 创建并登记）。
     * @return  无
     * @note 必须在未持有 m_stThreadLifecycleMutex 的情况下调用；
     *       循环线程卡死（半开 TCP 在飞请求）时 3 秒兜底后 detach。
     */
    void ReapThread(std::thread &stThread, std::shared_ptr<std::atomic<bool>> pExited);

    /**
     * @brief   : 创建会话循环线程的统一入口：shared_from_this 自持 + 退出登记。
     * @param [in] fn 循环函数（HeartbeatLoop / ReconnectLoop / SseLoop）。
     * @param [in,out] rpExited 输出：与本线程配对的、新生成的退出标志。
     * @return  新线程对象。
     * @note 自持保证超时 detach 后线程仍能安全跑完循环并登记退出。
     */
    std::thread SpawnLoopThread(void (CUserSession::*fn)(), std::shared_ptr<std::atomic<bool>> &rpExited);

    void SseLoop();

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 心跳保活循环线程函数
     * @details 定时发送心跳包检测连接状态
     */
    void HeartbeatLoop();

    /**
     * @brief   : 重建心跳专用 HTTP 客户端
     * @note 心跳不再与业务命令共用 m_pCommandClient / m_stCommandMutex，
     *       使 Stop() 可以直接 stop() 打断在飞的 KeepLive，而不必等读超时结束。
     */
    void RebuildHeartbeatClient();

    /**
     * @brief   : 主动通知服务端注销（尽力而为）
     * @note 服务端 /Basic/Logout 仅按 session_id 删除会话记录。不通知时服务端要等到
     *       SESSION_TIMEOUT_SEC(300s) 才清理，期间同一 NVR 会残留多条会话。
     */
    void NotifyServerLogout();

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 报警监听由AlarmListener管理
     */
    /* AlarmLoop managed by AlarmListener */

private:
    LPUSER_HANDLE m_hUser;
    std::string m_strHost;
    int m_nPort;
    std::string m_strUsername;
    std::string m_strPassword;
    std::string m_strSessionId;

    int m_nHeartbeatInterval;
    int m_nMaxRetry;

    std::atomic<bool> m_bRunning{false};
    std::atomic<bool> m_bOnline{false};
    std::atomic<bool> m_bAutoReconnect{true}; /* 自动重连开关，默认启用（向后兼容） */

    /* 对端设备类型（NET_DEVICE_TYPE_E）。用 atomic 是因为心跳/重连线程与业务线程可能并发读写 */
    std::atomic<INT32> m_nDeviceType{NET_DTYPE_UNKNOWN};

    /* 命令发送锁 (保护 CmdClient 串行发送)
     * 用 timed_mutex：Stop() 只做有界尝试（try_lock_for），不再被一条读超时
     * 长达 60s 的在飞命令无限期挡住；取锁失败时跳过 stop()，由 SendRequest
     * 持有的 shared_ptr 保证会话与客户端在请求结束前不被释放。 */
    std::timed_mutex m_stCommandMutex;

    std::thread m_stSseThread;
    std::thread m_stHeartbeatThread;

    int m_nConnectionTimeout;      /* 连接超时（秒） */
    int m_nReceiveTimeout;     /* 接收超时（秒） */

    /**
 * @author tianl (tianl@kfb.cn)
     * @brief 双客户端隔离设计
     */
    std::unique_ptr<httplib::Client> m_pCommandClient; /* 短连接：发命令 */
    std::unique_ptr<httplib::Client> m_pSseClient; /* 长连接：SSE心跳 */

    /* 心跳专用客户端：请求期间不持 m_stCommandMutex，Stop() 可直接 stop() 打断。
     * 用 shared_ptr 是因为 HeartbeatLoop 取快照后即在锁外发请求。 */
    std::mutex m_stHeartbeatClientMutex;
    std::shared_ptr<httplib::Client> m_pHeartbeatClient;

    OnSessionLostCallback m_fnSessionLostCallback;        /* 会话断开 回调处理 */


    /* Reconnect members */
    std::atomic<bool> m_bReconnecting{false};  /* 重连中标志 */
    std::atomic<int> m_nReconnectDelay{1};       /* 当前重连延迟（秒） */
    std::thread m_stReconnectThread;              /* 重连线程 */
    std::mutex m_stReconnectMutex;                /* 重连互斥锁 */

    /* 线程生命周期锁：统一保护 m_stSseThread / m_stHeartbeatThread / m_stReconnectThread
     * 的创建、join、detach 与赋值。std::thread 对象本身非线程安全，并发 join/detach/赋值
     * 属未定义行为，曾导致 pthread_join 内部 SIGSEGV。
     * 约定：本锁始终为最内层锁，持锁期间不得再获取其它锁。 */
    std::mutex m_stThreadLifecycleMutex;

    /* 串行化并发 Stop()，并为其提供幂等语义 */
    std::mutex m_stStopMutex;

    /* 终态标志：Stop() 置位后不再允许创建重连/心跳线程，避免关闭过程中线程复活 */
    std::atomic<bool> m_bStopped{false};

    /* 等待基元：心跳周期与重连退避用它等待，Stop()/重连置标志后 notify 立即唤醒，
     * 使 join 不再受 1 秒切片的睡眠相位影响（登出路径耗时的主要来源）。 */
    std::mutex m_stRunWaitMutex;
    std::condition_variable m_cvRunWait;

    /* 循环线程退出登记：SpawnLoopThread 生成独立标志配对存放在 m_pXXXExited，
     * 线程结束时置位并 notify m_cvLoopExit，ReapThread 据此做有界 join。 */
    std::mutex m_stLoopExitMutex;
    std::condition_variable m_cvLoopExit;
    std::shared_ptr<std::atomic<bool>> m_pSseExited;
    std::shared_ptr<std::atomic<bool>> m_pHeartbeatExited;
    std::shared_ptr<std::atomic<bool>> m_pReconnectExited;

    /* Alarm members */
    std::shared_ptr<CAlarmListener> m_pAlarmManager;
};
