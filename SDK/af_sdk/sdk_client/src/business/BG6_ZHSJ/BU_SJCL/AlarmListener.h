/**
 * @file AlarmListener.h
 * @author tianl (tianl@kfb.cn)
 * @date 2026-07-28
 * @LastEditors  : qinjt@kfb.cn
 * @LastEditTime : 2026-07-28
 *
 * @brief AlarmListener 模块接口与类型定义
 * 功能说明：
 * 1. 声明 AlarmListener 模块对外接口和数据类型
 * 2. 定义模块依赖的常量、回调或辅助类型
 * 3. 为调用方提供明确且稳定的编译期契约
 */
#pragma once

#include <tvsdkhttplib.h>
#include <string>
#include <thread>
#include <atomic>
#include <mutex>
#include <chrono>
#include <memory>
#include <functional>
#include <condition_variable>
#include "NetTVSDKClientInterface.h"

using namespace tvsdk;

class CAlarmListener : public std::enable_shared_from_this<CAlarmListener>
{
public:
    CAlarmListener(const std::string& host, int nPort, const std::string& user, const std::string& pass);
    ~CAlarmListener();

    bool StartListen(void* pUserHandle, const std::string& sessionId);

    /**
     * @author tianl (tianl@kfb.cn)
     * @brief 更新报警监听会话标识。
     * @param [in] newSessionId 重连后获得的新会话标识。
     * @return 无返回值。
     */
    void UpdateSessionId(const std::string& newSessionId)
    {
        std::lock_guard<std::mutex> lk(m_stSessionIdMutex);
        m_strSessionId = newSessionId;
    }

    /**
     * @author tianl (tianl@kfb.cn)
     * @brief 主动中断当前报警连接，以便监听线程使用新会话重新建立连接。
     * @return 无返回值。
     */
    void ForceReconnect()
    {
        /* 同步 stop() 可能被在飞请求的 socket_mutex_ 卡死，改异步执行 */
        std::shared_ptr<httplib::Client> pClientToStop;
        {
            std::unique_lock<std::timed_mutex> lk(m_stClientMutex, std::defer_lock);
            if (lk.try_lock_for(std::chrono::milliseconds(500)))
            {
                pClientToStop = m_pClient;
            }
        }
        if (pClientToStop)
        {
            std::thread([pClientToStop]() { pClientToStop->stop(); }).detach();
        }
    }

    /**
     * @brief 更新报警监听后续连接使用的鉴权凭据
     * @param [in] strUsername 用户名
     * @param [in] strPassword 新密码
     * @return 无返回值
     */
    void UpdateCredentials(const std::string& strUsername, const std::string& strPassword);

    void Stop();

    bool IsRunning() const { return m_bRunning; }

    /* session 过期回调：当服务端返回 401 时通知上层触发重新登录 */
    using SessionExpiredCallback = std::function<void()>;
    void SetSessionExpiredCallback(SessionExpiredCallback cb) { m_fnSessionExpiredCallback = cb; }
/**
 * @author tianl (tianl@kfb.cn)
 * @brief 执行 SetCallback 定义的内联处理。
 * @param [in] cb 函数处理参数。
 * @param [in,out] pUserData 函数处理参数。
 * @return 无返回值。
 */

    void SetCallback(NET_AlarmCallBack cb, void* pUserData)
    {
        m_fnAlarmCallback = cb;
        m_pAlarmUserData = pUserData;
    }
/**
 * @author tianl (tianl@kfb.cn)
 * @brief 执行 SetChannelStatusCallback 定义的内联处理。
 * @param [in] cb 函数处理参数。
 * @param [in,out] pUserData 函数处理参数。
 * @return 无返回值。
 */

    void SetChannelStatusCallback(NET_ChannelStatusCallBack cb, void* pUserData)
    {
        m_fnChannelStatusCallback = cb;
        m_pChannelStatusUserData = pUserData;
    }

private:
    void AlarmLoop();
    void HealthMonitorLoop();  /* 独立线程检测连接假死（read_timeout 可能失效） */

private:
    std::string m_strHost;
    int m_nPort;
    std::string m_strUsername;
    std::string m_strPassword;
    std::string m_strSessionId;
    std::mutex m_stSessionIdMutex;  /* 保护 m_strSessionId 的跨线程读写 */
    void* m_hUser = nullptr; /* For callback identification */

    std::shared_ptr<httplib::Client> m_pClient;
    std::timed_mutex m_stClientMutex;       /* 保护 m_pClient 的跨线程访问；timed 支持 Stop() 的有界尝试 */
    std::thread m_stThread;
    std::atomic<bool> m_bRunning{false};

    NET_AlarmCallBack m_fnAlarmCallback = nullptr;
    void* m_pAlarmUserData = nullptr;

    NET_ChannelStatusCallBack m_fnChannelStatusCallback = nullptr;
    void* m_pChannelStatusUserData = nullptr;

    SessionExpiredCallback m_fnSessionExpiredCallback = nullptr;

    /* 连接健康监控计数器 */
    std::atomic<int> m_nReceivedHeartbeatCount{0};  /* 收到的心跳包数 */
    std::atomic<int> m_nReceivedAlarmCount{0};      /* 收到的报警数 */
    std::atomic<int64_t> m_lLastDataTimeMilliseconds{0}; /* 最后一次收到数据的时间(ms)，原子变量，跨线程安全 */
    std::atomic<bool> m_bFirstDataReceived{false}; /* 当前连接是否已收到过数据（区分"连接建立中"和"数据中断"） */
    std::chrono::steady_clock::time_point m_stConnectionStartTime{}; /* 当前连接建立时间 */
    std::chrono::steady_clock::time_point m_stLastAlarmTime{}; /* 最后一次收到报警的时间 */
    std::chrono::steady_clock::time_point m_stLastStatisticTime{};  /* 数据统计时间（替代 static，每个实例独立） */

    /* 健康监控线程：当 read_timeout 失效导致 Get() 永久阻塞时，强制中断恢复 */
    std::thread m_stHealthMonitorThread;
    std::atomic<bool> m_bHealthMonitorRunning{false};
    std::atomic<int> m_nReconnectCount{0};     /* 连接尝试次数（用于诊断） */
    std::atomic<bool> m_bAlarmLoopExited{false}; /* AlarmLoop 退出标记：用于 Stop() 判断是否可以安全 join */
    std::atomic<bool> m_bHealthMonitorExited{false}; /* HealthMonitorLoop 退出标记：Stop() 有界 join 用 */

    /* 会话过期回调开关：Stop() 置 false，StartListen() 置 true。
     * 防止监听线程在会话对象（回调捕获的是 CUserSession 裸 this）已销毁后仍回调。 */
    std::atomic<bool> m_bSessionExpiredCbEnabled{true};

    /* 等待基元：健康监控周期、重连退避、AlarmLoop 退出通知共用；
     * Stop() 置标志后 notify，使 join 不再依赖 1 秒/100 毫秒轮询的相位。 */
    std::mutex m_stWaitMutex;
    std::condition_variable m_cvHealth;
    std::condition_variable m_cvLoopWait;
    std::condition_variable m_cvExit;

    /* 健康监控恢复限流：防止无限循环恢复导致线程泄露 */
    static constexpr int kMaxRecoveriesPerWindow = 5;  /* 5分钟内最多恢复5次 */
    static constexpr int kRecoveryWindowSec = 300;     /* 恢复计数窗口(5分钟) */
    int m_nRecoveryCountInWindow = 0;                   /* 当前窗口内的恢复次数 */
    std::chrono::steady_clock::time_point m_stRecoveryWindowStart{}; /* 恢复窗口起始时间 */
};
