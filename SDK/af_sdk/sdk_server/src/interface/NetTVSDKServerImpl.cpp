#include <cstring>
#include <cstdint>
#include <limits>
#include <string>
#include "NetTVSDKServerImpl.h"
#include "ServerModule.h"
#include "SessionModule.h"
#include "RouteModule.h"
#ifndef BU_SJCL_EXCLUDE
#include "AlarmModule.h"
#endif
#ifndef BG6_ZHSJ_EXCLUDE
#include "BG6_ZHSJ/DiscoveryResponder.h"
#endif
#include "NetSdkLog.h"

// 全局设备名称变量，供SDKConvert使用
std::string g_sdkDeviceName = "AF_SDK";

#define NETTVSDK_MAKE_VERSION(major, minor, rev1, rev2) \
    ((uint32_t)( \
        ((major & 0xFF) << 24) | \
        ((minor & 0xFF) << 16) | \
        ((rev1 & 0xFF) << 8) | \
        (rev2 & 0xFF) \
    ))

#define NETTVSDK_VERSION  NETTVSDK_MAKE_VERSION(1, 0, 1, 0)

CNetTVSDKServerImpl::CNetTVSDKServerImpl()
    : m_bInitialized(false)
{
    NETSDK_LOG_MESSAGE_DEBUG("CNetTVSDKServerImpl: Creating all modules...");

    // 创建所有模块
    m_pServerModule = std::make_unique<CServerModule>();
    m_pSessionModule = std::make_unique<CSessionModule>();
    m_pRouteModule = std::make_unique<CRouteModule>();
#ifndef BU_SJCL_EXCLUDE
    m_pAlarmModule = std::make_unique<CAlarmModule>(m_pSessionModule.get());
#endif

    NETSDK_LOG_MESSAGE_DEBUG("CNetTVSDKServerImpl: All modules created");
}

CNetTVSDKServerImpl::~CNetTVSDKServerImpl()
{
    if (m_bInitialized)
    {
        DoCleanup();
    }
    NETSDK_LOG_MESSAGE_DEBUG("CNetTVSDKServerImpl: Destroyed");
}

BOOL CNetTVSDKServerImpl::DoInit(UINT32 uPort,
                                CHAR strUserName[NET_LEN_132],
                                CHAR strPassword[NET_LEN_132],
                                CHAR strDeviceName[NET_LEN_132])
{
    if (m_bInitialized)
    {
        NETSDK_LOG_MESSAGE_WARN("SDK Server already initialized");
        return FALSE;
    }

    NETSDK_LOG_MESSAGE_INFO("=== SDK Server Initialization Started ===");

    // 保存设备名称到全局变量
    if (strDeviceName && strlen(strDeviceName) > 0)
    {
        g_sdkDeviceName = strDeviceName;
    }
    NETSDK_LOG_MESSAGE_INFO("SDK Server device name: %s", g_sdkDeviceName.c_str());

    // 1. 设置鉴权信息
    std::string strAuthUserName = (strlen(strUserName) > 0) ? strUserName : "admin";
    std::string strAuthPassword = (strlen(strPassword) > 0) ? strPassword : "admin@123";

    if (!m_pSessionModule->SetAuthInfo("NetTVSDK", strAuthUserName, strAuthPassword))
    {
        NETSDK_LOG_MESSAGE_ERROR("Failed to set authentication info");
        return FALSE;
    }

    // 2. 注册路由
    if (!m_pRouteModule->RegisterAllRoutes())
    {
        NETSDK_LOG_MESSAGE_ERROR("Failed to register routes");
        return FALSE;
    }

    // 3. 启动HTTP服务器
    if (!m_pServerModule->Start(uPort))
    {
        NETSDK_LOG_MESSAGE_ERROR("Failed to start HTTP server");
        m_pRouteModule->ClearRoutes();
        return FALSE;
    }

    m_bInitialized = true;
    NETSDK_LOG_MESSAGE_INFO("=== SDK Server Initialized Successfully (Port: %u) ===", uPort);
    return TRUE;
}

BOOL CNetTVSDKServerImpl::DoCleanup()
{
    if (!m_bInitialized)
    {
        NETSDK_LOG_MESSAGE_DEBUG("SDK Server not initialized, skip cleanup");
        return TRUE;
    }

    NETSDK_LOG_MESSAGE_INFO("=== SDK Server Cleanup Started ===");

    // 按相反顺序清理模块
    // 1. 停止HTTP服务器（阻止新请求）
    m_pServerModule->Stop();

    // 2. 清理会话
    m_pSessionModule->Cleanup();

    // 3. 清理路由和业务单例
    m_pRouteModule->ClearRoutes();

    m_bInitialized = false;
    NETSDK_LOG_MESSAGE_INFO("=== SDK Server Cleanup Completed ===");
    return TRUE;
}

BOOL CNetTVSDKServerImpl::DoSetLogToFile(INT32 nLogLevel, CHAR* pstrLogDir,
                                        INT32 nLogFileSize, INT32 nLogFileNum)
{
    if (pstrLogDir == NULL)
    {
        return FALSE;
    }

    // 构造完整日志路径
   char strLogPath[512] = {0};
#ifdef _WIN32
    snprintf(strLogPath, sizeof(strLogPath), "%s\\NetTVSDKServer.log", pstrLogDir);
#else
    snprintf(strLogPath, sizeof(strLogPath), "%s/NetTVSDKServer.log", pstrLogDir);
#endif

    if (nLogFileSize <= 0)
    {
        nLogFileSize = 5 * 1024 * 1024; // Default 5MB
    }

    if (nLogFileNum <= 0)
    {
        nLogFileNum = 10; // Default 10 files
    }

    // 初始化日志
    if (initSdkLogBySize("NetTVSDKServer", strLogPath, nLogFileSize, nLogFileNum) != 0)
    {
        return FALSE;
    }

    // 设置日志输出同步输出控制台
    syncPrintf(true);

    // 设置日志等级
    setLogLevel(nLogLevel);

    return TRUE;
}

INT32 CNetTVSDKServerImpl::DoGetSDKVersion()
{
    return NETTVSDK_VERSION;
}

INT32 CNetTVSDKServerImpl::DoGetClientCount()
{
    if (!m_bInitialized)
    {
        return 0;
    }

    size_t uSessionCount = m_pSessionModule->GetActiveSessionCount();
    if (uSessionCount > static_cast<size_t>(std::numeric_limits<INT32>::max()))
    {
        return std::numeric_limits<INT32>::max();
    }

    return static_cast<INT32>(uSessionCount);
}

BOOL CNetTVSDKServerImpl::DoSetUserPasswd(CHAR strUserName[NET_LEN_132],
                                         CHAR strPassword[NET_LEN_132])
{
    if (!strlen(strUserName) || !strlen(strPassword))
    {
        NETSDK_LOG_MESSAGE_ERROR("SetUserPasswd: Invalid parameters (empty string)");
        return FALSE;
    }

    return m_pSessionModule->UpdatePassword(strUserName, strPassword);
}

BOOL CNetTVSDKServerImpl::DoPushAlarmInfo(NET_Alarmer_S* pAlarmer,
                                         INT32 nCommand,
                                         LPVOID pAlarmInfo,
                                         INT32 nBufLen)
{
    if (!m_bInitialized)
    {
        NETSDK_LOG_MESSAGE_ERROR("PushAlarmInfo: SDK Server not initialized");
        return FALSE;
    }

#ifndef BU_SJCL_EXCLUDE
    return m_pAlarmModule->PushAlarmInfo(pAlarmer, nCommand, pAlarmInfo, nBufLen);
#else
    (void)pAlarmer; (void)nCommand; (void)pAlarmInfo; (void)nBufLen;
    return FALSE;  /* BU_SJCL 已裁剪：报警转发不可用 */
#endif
}

BOOL CNetTVSDKServerImpl::DoPushChannelStatusInfo(NET_ChannelInfo_S* pChannelInfo)
{
    if (!m_bInitialized)
    {
        NETSDK_LOG_MESSAGE_ERROR("PushChannelStatusInfo: SDK Server not initialized");
        return FALSE;
    }

#ifndef BU_SJCL_EXCLUDE
    return m_pAlarmModule->PushChannelStatusInfo(pChannelInfo);
#else
    (void)pChannelInfo;
    return FALSE;  /* BU_SJCL 已裁剪：通道状态转发不可用 */
#endif
}

BOOL CNetTVSDKServerImpl::DoRegisterCb_GetDiscoveryDeviceInfo(
    NET_CB_GetDiscoveryDeviceInfo cbFunc)
{
    m_cbDiscoveryDeviceInfo = cbFunc;
    return (cbFunc != nullptr) ? TRUE : FALSE;
}

BOOL CNetTVSDKServerImpl::DoRegisterCb_SetNetwork(NET_CB_SetNetwork cbFunc)
{
    m_cbSetNetwork = cbFunc;
    return (cbFunc != nullptr) ? TRUE : FALSE;
}

BOOL CNetTVSDKServerImpl::DoDiscoveryStart(const CHAR* pstrInterfaceName)
{
    if (!m_cbDiscoveryDeviceInfo) {
        NETSDK_LOG_MESSAGE_ERROR("DiscoveryStart: callback not registered");
        return FALSE;
    }
#ifndef BG6_ZHSJ_EXCLUDE
    if (m_pDiscoveryResponder && m_pDiscoveryResponder->is_running()) {
        return TRUE;  /* already running */
    }

    m_pDiscoveryResponder = std::make_unique<CDiscoveryResponder>();

    /* 注册回调：C 回调 → C++ lambda */
    NET_CB_GetDiscoveryDeviceInfo cbDeviceInfo = m_cbDiscoveryDeviceInfo;
    m_pDiscoveryResponder->set_device_info_callback(
        [cbDeviceInfo](NET_DiscoveryDeviceInfo_S* pInfo) {
            if (cbDeviceInfo) cbDeviceInfo(pInfo);
        });

    NET_CB_SetNetwork cbNetwork = m_cbSetNetwork;
    m_pDiscoveryResponder->set_network_callback(
        [cbNetwork](const NET_PoeNetworkConfig_S& stConfig) {
            return cbNetwork &&
                   cbNetwork(&stConfig) == NET_E_SUCCEED;
        });

    const int nInitRet = m_pDiscoveryResponder->init(pstrInterfaceName);
    if (nInitRet < 0) {
        NETSDK_LOG_MESSAGE_ERROR("DiscoveryStart: init failed for iface[%s], ret=%d", pstrInterfaceName, nInitRet);
        m_pDiscoveryResponder.reset();
        return FALSE;
    }

    if (m_pDiscoveryResponder->start() < 0) {
        NETSDK_LOG_MESSAGE_ERROR("DiscoveryStart: start failed");
        m_pDiscoveryResponder.reset();
        return FALSE;
    }

    NETSDK_LOG_MESSAGE_INFO("Discovery started on iface[%s]", pstrInterfaceName);
    return TRUE;
#else
    (void)pstrInterfaceName;
    return FALSE;  /* BG6_ZHSJ 已裁剪：设备发现不可用 */
#endif
}

BOOL CNetTVSDKServerImpl::DoDiscoveryStop()
{
#ifndef BG6_ZHSJ_EXCLUDE
    if (m_pDiscoveryResponder) {
        m_pDiscoveryResponder->stop();
        m_pDiscoveryResponder.reset();
        NETSDK_LOG_MESSAGE_INFO("Discovery stopped");
    }
#endif
    return TRUE;
}
