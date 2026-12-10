/**
 * @file CServerModule.cpp
 * @author tianl (tianl@kfb.cn)
 * @date 2026-07-28
 * @LastEditors  : qinjt@kfb.cn
 * @LastEditTime : 2026-11-19
 *
 * @brief CServerModule 模块实现
 * 功能说明：
 * 1. 实现 CServerModule 模块核心逻辑
 * 2. 校验输入参数并管理模块资源生命周期
 * 3. 向上层提供可复用的 SDK 能力
 */
/*
 * @Author       : chenchl
 * @Date         : 2025-01-02 16:01:20
 * @LastEditors  : chenchl
 * @LastEditTime : 2025-01-02 17:03:03
 * @FilePath     : CServerModule.cpp
 * @Description  : HTTP服务器管理模块实现，负责HTTP服务器的启动、停止和状态管理
 */

#include "ServerModule.h"
#include "SdkHttpServer.h"
#include "NetSdkLog.h"

/**
 * 构造函数
 */
CServerModule::CServerModule()
    : m_uPort(0)
    , m_bRunning(false)
{
    NETSDK_LOG_MESSAGE_DEBUG("CServerModule created");
}

/**
 * 析构函数
 * @details 自动调用Stop()停止服务器并释放资源
 */
CServerModule::~CServerModule()
{
    if (m_bRunning)
    {
        Stop();
    }
    NETSDK_LOG_MESSAGE_DEBUG("CServerModule destroyed");
}

/**
 * 启动HTTP服务器
 * @details 创建HTTP服务器实例，绑定指定端口，开始监听请求；
 *          若状态标志仍为运行中但监听线程已异常退出，则先清理残留状态再重启
 * @param uPort 服务器端口号
 * @return TRUE表示成功，FALSE表示失败
 */
BOOL CServerModule::Start(UINT32 uPort)
{
    if (m_bRunning)
    {
        /*
         * m_bRunning 为 TRUE 但 CSdkHttpServer 已不再监听，说明监听线程异常退出
         * （例如 accept 层致命错误）。此时必须清理残留状态后重启，否则上层固件
         * "发现未运行就拉起"的看门狗逻辑会永远拿到 FALSE 而无法自愈。
         */
        std::shared_ptr<CSdkHttpServer> pServer = CSdkHttpServer::instance();
        if (pServer && pServer->IsRunning())
        {
            NETSDK_LOG_MESSAGE_WARN("HTTP Server already running on port %u", m_uPort);
            return NET_FALSE;
        }

        NETSDK_LOG_MESSAGE_ERROR("检测到 HTTP 服务已停止但状态标志仍为运行中，执行自愈重启");
        if (pServer)
        {
            pServer->StopServer();
        }
        m_bRunning = false;
        m_uPort = 0;
    }

    NETSDK_LOG_MESSAGE_INFO("Starting HTTP Server on port %u...", uPort);

    if (CSdkHttpServer::instance()->startServer(static_cast<uint32_t>(uPort)) != 0)
    {
        NETSDK_LOG_MESSAGE_ERROR("Failed to start HTTP server on port %u", uPort);
        return NET_FALSE;
    }

    m_uPort = uPort;
    m_bRunning = true;
    NETSDK_LOG_MESSAGE_INFO("HTTP Server started successfully on port %u", uPort);
    return NET_TRUE;
}

/**
 * 停止HTTP服务器
 * @details 停止HTTP服务器监听，销毁服务器实例
 * @return TRUE表示成功，FALSE表示失败
 */
BOOL CServerModule::Stop()
{
    if (!m_bRunning)
    {
        NETSDK_LOG_MESSAGE_DEBUG("HTTP Server not running, skip stop");
        return NET_TRUE;
    }

    NETSDK_LOG_MESSAGE_INFO("Stopping HTTP Server on port %u...", m_uPort);

    CSdkHttpServer::instance()->StopServer();
    /*
     * 不调用 CSdkHttpServer::DestroyInstance()：CSingleton::instance() 用
     * std::call_once 创建，销毁后 once_flag 仍处于"已触发"状态，之后 instance()
     * 只会返回空指针，导致 Stop() 再 Start() 必然对空指针解引用。服务内部的
     * httplib::Server 已由 startServer() 每次重建，无需销毁单例。
     */

    m_bRunning = false;
    m_uPort = 0;
    NETSDK_LOG_MESSAGE_INFO("HTTP Server stopped successfully");
    return NET_TRUE;
}

/**
 * 检查服务器是否正在运行
 * @details m_bRunning 只在 Start/Stop 中改动，无法感知监听线程异常退出，
 *          因此再叠加 CSdkHttpServer 的真实监听状态，故障时返回 FALSE
 * @return TRUE表示运行中，FALSE表示已停止或监听已失效
 */
BOOL CServerModule::IsRunning() const
{
    if (!m_bRunning)
    {
        return NET_FALSE;
    }

    std::shared_ptr<CSdkHttpServer> pServer = CSdkHttpServer::instance();
    return (pServer && pServer->IsRunning()) ? NET_TRUE : NET_FALSE;
}

/**
 * 获取当前服务器端口
 * @return 端口号，0表示未启动
 */
UINT32 CServerModule::GetPort() const
{
    return m_uPort;
}
