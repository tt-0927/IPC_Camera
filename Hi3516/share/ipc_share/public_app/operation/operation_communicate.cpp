/**
 * @FilePath     : operation_communicate.cpp
 * @Author       : tianl (tianl@kfb.cn)
 * @Date         : 2025-05-14
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:40:00
 * @Description  : operation 进程的运维通道：通过 UDS 接收 control 的消息，
 *                 处理升级包查询下载、产测结果上传和模型下载命令，并维护
 *                 MQTT 日志上报。
 */
#include "dlog.h"
#include "common_define.h"
#include "path_define.h"
#include "action_code.h"
#include "operation_communicate.h"
#include "system_convert.h"
#include "convert_interface.h"
#include "network_define.h"
#include "timezone_runtime.h"

#include "TCPServer.h"
#include "UDSServer.h"
#include "ProductionUploader.h"

#include <atomic>
#include <thread>

#if CAP_ALGO_MODEL
#include "model_download_executor.h"
#endif

/* 产测上传载荷上限：结果 JSON 只有几 KB，超过视为异常请求 */
static const size_t kProductionUploadMaxSize = 256 * 1024;
#if CAP_BLUETOOTH
#include "bluetooth/ble_gatt_server.h"
#endif

extern "C"
{
#include "http_communicate.h"
}

int OperationServer::init()
{
    Net::Param_S stParam;
    /* 设置心跳码、状态码 */
    stParam.stInitParam.nHearbeatCode = AC_HEARTBIT;
    stParam.stInitParam.nStatusCode = AC_STATUS;
    /* 设置命令码回调函数 */
    using namespace std::placeholders;
    stParam.stInitParam.fnDefaultCallback = std::bind(&OperationServer::deal_message, this, _1, _2);
    stParam.stInitParam.callbackMap[stParam.stInitParam.nHearbeatCode] = std::bind(&OperationServer::deal_heartbeat, this, _1, _2);
    ;
    stParam.stInitParam.callbackMap[stParam.stInitParam.nStatusCode] = std::bind(&OperationServer::deal_status, this, _1, _2);
    ;
    /* 设置ip、端口号 */
    stParam.stInitParam.ip = std::string("127.0.0.1");
    stParam.stInitParam.nPort = IN_CONTROL_OPERATION_PROT;
    /* 创建客户端 */
    m_pHandler = std::make_shared<Net::UDSServer>(stParam);
    /* mqtt配置信息初始化 */
    mqtt_load_config();
    /* 创建mqtt句柄 */
    System::LogServerInfo_S stLogServerInfo;
    Convert::read_file(LOG_SERVER_INFO_FILE, stLogServerInfo);
    mqtt_init(stLogServerInfo);
    /* 运维平台信息初始化 */
    init_maintenace();
#if CAP_ALGO_MODEL
    /* 下载 worker 在后台线程回包，send 内部自带发送锁，可以直接调用 */
    ModelDownload::CModelDownloadExecutor::instance().setSender(
        [](int actionCode, const std::string &payload) {
            OperationServer::instance()->send_withHead(payload, actionCode);
        });
    ModelDownload::CModelDownloadExecutor::instance().init();
#endif
    return 0;
}

void OperationServer::deinit()
{
#if CAP_ALGO_MODEL
    /* 先停 worker 再退出：避免回包线程访问已销毁的 OperationServer */
    ModelDownload::CModelDownloadExecutor::instance().deinit();
#endif
}

int OperationServer::send(
    std::string data,
    int nActionCode,
    void *pHdndler)
{
    if (!m_pHandler)
    {
        return -1;
    }
    std::lock_guard<std::mutex> lock(m_sendMutex);
    Net::Param_S stParam;
    Net::Message_S stMessage;
    stMessage.pHandle = pHdndler;
    stMessage.nActionCode = nActionCode;
    stMessage.pData = data.c_str();
    stMessage.nDataLength = data.length();
#if CAP_ALGO_MODEL
    if (nActionCode >= AC_MODEL_DOWNLOAD_RESOLVE && nActionCode <= AC_MODEL_DOWNLOAD_RESULT)
    {
        /* 模型下载消息可能带签名 URL，不打印报文内容 */
        dlog_debug("发送模型下载内部消息[%d]", nActionCode);
    }
    else
#endif
    {
        dlog_debug("发送指令码【%d】\n%s", nActionCode, data.data());
    }
    return m_pHandler->send(stMessage);
}

int OperationServer::send_withHead(std::string data, int nActionCode, void *pHdndler)
{
    fill_head(data, nActionCode);
    return send(data, nActionCode, pHdndler);
}

void OperationServer::deal_status(
    Net::Message_S &stMessage,
    Net::UserParam_S &stUserParam)
{
    int nStatus = *(const int *)stMessage.pData;
    if (nStatus == Net::STATUS_SUCCESS)
    {
        dlog_debug("客户端已接入");
    }
    else
    {
        dlog_debug("客户端已断开");
    }
}

void OperationServer::deal_heartbeat(Net::Message_S &stMessage, Net::UserParam_S &stUserParam)
{
    // dlog_debug("接收到心跳消息：%s", stMessage.pData);
}

void OperationServer::deal_message(
    Net::Message_S &stMessage,
    Net::UserParam_S &stUserParam)
{
    /* 时区刷新不携带业务数据，也不需要回包 */
    if (stMessage.nActionCode == AC_RELOAD_TIMEZONE)
    {
        TimezoneRuntime_NS::reload_timezone("operation", "控制通道通知");
        return;
    }

    std::string data;
    /* 发送的信息 */
    std::string strSend;
    std::string strData;
#if CAP_BLUETOOTH
    unsigned int nUniqueId = 0;
    int nBleReturn = -1;
#endif
    if (stMessage.nActionCode != AC_UPLOAD_OPERATION_LOG)
    {
#if CAP_ALGO_MODEL
        if (stMessage.nActionCode >= AC_MODEL_DOWNLOAD_RESOLVE &&
            stMessage.nActionCode <= AC_MODEL_DOWNLOAD_RESULT)
        {
            dlog_debug("接收到模型下载内部消息[%d]", stMessage.nActionCode);
        }
        else
#endif
        {
            dlog_debug("接收到[%d]消息：%s", stMessage.nActionCode, stMessage.pData);
        }

        /* 接收到的数据 */
        std::string strMsgData(static_cast<const char *>(stMessage.pData));

        Json::Object *pJsonRoot = Json::init(strMsgData);
        if (!pJsonRoot)
        {
            dlog_error("参数错误,不是json数据");
            return;
        }

        Json::Object *pJsonData = Json::get(pJsonRoot, "Data");
        data = Json::to_string(pJsonData);
#if CAP_BLUETOOTH
        Json::get(pJsonRoot, "UniqueId", nUniqueId);
        Json::get(pJsonRoot, "Return", nBleReturn);
#endif
        Json::deinit(pJsonRoot);
    }

    /* TODO 异步处理消息 */
    switch (stMessage.nActionCode)
    {
#if CAP_ALGO_MODEL
    case AC_MODEL_DOWNLOAD_RESOLVE:
    {
        /* 只投递查询命令；UDS 读线程不等待网络，回包由 worker 异步发送 */
        std::string taskId;
        std::string modelId;
        std::string plainSha256;
        long long plainSize = 0;
        Json::Object *pRoot = Json::init(data);
        if (pRoot != NULL)
        {
            Json::get(pRoot, "task_id", taskId);
            Json::get(pRoot, "model_id", modelId);
            Json::get(pRoot, "plain_size", plainSize);
            Json::get(pRoot, "plain_sha256", plainSha256);
            Json::deinit(pRoot);
        }
        if (!taskId.empty() && !modelId.empty())
        {
            ModelDownload::CModelDownloadExecutor::instance().resolve(
                taskId, modelId, (unsigned long long) plainSize, plainSha256);
        }
        break;
    }
    case AC_MODEL_DOWNLOAD_START:
    {
        /* 偏移和长度在 JSON 里是整数，统一转成 64 位无符号再投递 */
        ModelDownload::StartParams_S params;
        long long cipherSize = 0;
        long long plainSize = 0;
        long long offset = 0;
        Json::Object *pRoot = Json::init(data);
        if (pRoot != NULL)
        {
            Json::get(pRoot, "task_id", params.taskId);
            Json::get(pRoot, "model_id", params.modelId);
            Json::get(pRoot, "url", params.url);
            Json::get(pRoot, "offset", offset);
            Json::get(pRoot, "etag", params.etag);
            Json::get(pRoot, "cipher_size", cipherSize);
            Json::get(pRoot, "cipher_sha256", params.cipherSha256);
            Json::get(pRoot, "plain_size", plainSize);
            Json::get(pRoot, "plain_sha256", params.plainSha256);
            Json::get(pRoot, "staging_path", params.stagingPath);
            Json::deinit(pRoot);
        }
        params.rangeOffset = (unsigned long long)offset;
        params.cipherSize = (unsigned long long)cipherSize;
        params.plainSize = (unsigned long long)plainSize;
        if (!params.taskId.empty() && !params.modelId.empty() && !params.url.empty())
        {
            ModelDownload::CModelDownloadExecutor::instance().start(params);
        }
        break;
    }
    case AC_MODEL_DOWNLOAD_CANCEL:
    {
        /* 取消只设置标记；正在下载的 worker 在下一次回调时中止并清理暂存 */
        std::string taskId;
        Json::Object *pRoot = Json::init(data);
        if (pRoot != NULL)
        {
            Json::get(pRoot, "task_id", taskId);
            Json::deinit(pRoot);
        }
        if (!taskId.empty())
        {
            ModelDownload::CModelDownloadExecutor::instance().cancel(taskId);
        }
        break;
    }
#endif
#if CAP_BLUETOOTH
    case AC_CONNECT_WIFI_STA:
    {
        bool success = false;
        int errorCode = ::Network::WIFI_CONNECT_SUCCESS;
        Json::Object *root = Json::init(data);
        if (root)
        {
            Json::get(root, "success", success);
            Json::get(root, "error_code", errorCode);
            Json::deinit(root);
        }
        BleProvisioning::BleGattServer::instance().onExternalCommandResult(
            BleProvisioning::CMD_WIFI_CONNECT, nUniqueId, success,
            success ? "wifi_connected" :
            (errorCode == ::Network::WIFI_CONNECT_BUSY
                 ? "provisioning_busy" : "wifi_connect_failed"));
        break;
    }
    case AC_PLATFORM_CONN:
    {
        bool success = false;
        std::string reason;
        Json::Object *root = Json::init(data);
        if (root)
        {
            Json::get(root, "connection_status", success);
            Json::get(root, "reason", reason);
            Json::deinit(root);
        }
        BleProvisioning::BleGattServer::instance().onExternalCommandResult(
            BleProvisioning::CMD_PLATFORM_CONNECT, nUniqueId, success,
            success ? "platform_connected" :
            (reason == "internet_unavailable" ? "internet_unavailable" :
             "platform_connect_failed"));
        break;
    }
    case AC_PLATFORM_GETINFO:
    {
        bool connected = false;
        Json::Object *root = Json::init(data);
        if (root)
        {
            Json::get(root, "connection_status", connected);
            Json::deinit(root);
        }
        BleProvisioning::BleGattServer::instance().onExternalCommandResult(
            BleProvisioning::CMD_PLATFORM_GET_STATUS, nUniqueId, connected,
            connected ? "platform_connected" : "platform_offline");
        break;
    }
    case AC_SCAN_WIFI_STA:
    {
        bool success = false;
        bool provisioningBusy = false;
        Json::Object *root = Json::init(data);
        if (root)
        {
            success = Json::get(root, "list") != NULL;
            std::string status;
            Json::get(root, "status", status);
            provisioningBusy = status == "provisioning_busy";
            Json::deinit(root);
        }
        BleProvisioning::BleGattServer::instance().onExternalCommandResult(
            BleProvisioning::CMD_WIFI_SCAN, nUniqueId, success,
            success ? data :
            (provisioningBusy ? "provisioning_busy" : "wifi_scan_failed"));
        break;
    }
    case AC_GET_BLE_WIFI_CURRENT_INFO:
    {
        const bool success = nBleReturn == 0 && !data.empty();
        BleProvisioning::BleGattServer::instance().onExternalCommandResult(
            BleProvisioning::CMD_WIFI_GET_CURRENT_INFO, nUniqueId, success,
            success ? data : "wifi_info_failed");
        break;
    }
#if CAP_NETWORK_4G
    case AC_GET_4G_INFO:
    {
        BleProvisioning::BleGattServer::instance().onExternalCommandResult(
            BleProvisioning::CMD_4G_GET_STATUS, nUniqueId,
            nBleReturn == 0 && !data.empty(),
            nBleReturn == 0 && !data.empty() ? data : "4g_status_failed");
        break;
    }
#endif
#endif
    /* 测试服务器 */
    case AC_TEST_LOG_SERVER:
    {
        int nRet;
        System::LogServerInfo_S stLogServerInfo;
        Convert::to_struct(data, stLogServerInfo);
        /* 直接上抛到指定Topic */
        dlog_debug("测试运维服务器");
        nRet = mqtt_test(stLogServerInfo);
        fill_returnHead(strSend, AC_TEST_LOG_SERVER, nRet);
        send(strSend, AC_TEST_LOG_SERVER);
        break;
    }
    case AC_SET_LOG_SERVER:
    {
        int nRet;
        System::LogServerInfo_S stLogServerInfo;
        Convert::to_struct(data, stLogServerInfo);
        dlog_debug("设置运维服务器信息");
        mqtt_init(stLogServerInfo);
        break;
    }
    case AC_UPLOAD_OPERATION_LOG:
    {

        MqttMsg_S *stMsg = reinterpret_cast<MqttMsg_S *>(const_cast<void *>(stMessage.pData));
        const char *pActualData = reinterpret_cast<const char *>(stMsg) + sizeof(MqttMsg_S);
        dlog_debug("日志上报运维平台 内容[%s] 长度[%d]", pActualData, stMsg->nLen);
        stMsg->pMsg = new char[stMsg->nLen];
        memcpy(stMsg->pMsg, pActualData, stMsg->nLen);
        mqtt_publish(*stMsg);
        free(stMsg->pMsg);
        break;
    }
    /* 获取最新升级包版本 */
    case AC_CHECK_UPGRADE:
    {
        dlog_debug("获取运维平台升级包版本");
        int nId = 0, nType = 0;
        int nPageId = 1;
        char achVersion[128];
        char achUrl[128];
        char pKeyWord[128] = MQTT_DEVICE_NAME;
        System::UpgradeVersion_S stUpgradeVersion;

        UpgradeDataItem_S *pUpgradeData = NULL;
        size_t itemCount = 0;
        // 动态分配空间
        itemCount = 10;
        pUpgradeData = (UpgradeDataItem_S *)malloc(itemCount * sizeof(UpgradeDataItem_S));
        if (pUpgradeData == NULL)
        {
            // 处理分配失败
            dlog_error("Memory allocation failed");
            fill_returnHead(strSend, AC_CHECK_UPGRADE, 0);
            send(strSend, AC_CHECK_UPGRADE);
            break;
        }
        m_reqNormalThread.requeryLogin(MQTT_LOGIN, MQTT_PASSWORD);

        int nDataSize = 1;
        int nRet = get_upgradePackInfoCopy(MQTT_LOGIN, MQTT_PASSWORD, pKeyWord, nType, nPageId, pUpgradeData, &nDataSize);
        dlog_info("nDataSize:%d", nDataSize);
        if (nRet == 0)
        {
            get_latestVersion(pUpgradeData, nDataSize, achVersion, &m_upgradeId, achUrl);
            dlog_debug("获取到最新版本号:%s 对应id:%d 下载链接:%s", achVersion, m_upgradeId, achUrl);
            stUpgradeVersion.strVersion = achVersion;
            m_newPackurl = achUrl;
            free(pUpgradeData);
            strSend = Convert::to_string(stUpgradeVersion);
        }

        fill_returnHead(strSend, AC_CHECK_UPGRADE, nRet);
        send(strSend, AC_CHECK_UPGRADE);
        break;
    }
    /* 下载升级包 */
    case AC_DOWNLOAD_GRADEPACK:
    {
        dlog_debug("下载升级包");
        char achFile[128];
        ::System::UpgradeInfo_S stUpgradeInfo;
        int nRet;
        nRet = get_upgradePack(MQTT_LOGIN, MQTT_PASSWORD, m_upgradeId, UPLOAD_PATH, achFile);

        if (nRet == 0)
        {
            stUpgradeInfo.strUpgradePath = achFile;
            strSend = Convert::to_string(stUpgradeInfo);
        }

        fill_returnHead(strSend, AC_DOWNLOAD_GRADEPACK, nRet);
        send(strSend, AC_DOWNLOAD_GRADEPACK);
        break;
    }
    /* 产测结果上传：由 stream 转发，实际上传在本进程后台线程执行 */
    case AC_UPLOAD_PRODUCTION_TEST:
    {
        dlog_debug("接收到产测结果上传请求");
        std::string strMac;
        std::string strResults;
        Json::Object *pUploadData = Json::init(data);
        if (pUploadData != NULL)
        {
            Json::get(pUploadData, "mac", strMac);
            Json::Object *pResults = Json::get(pUploadData, "results");
            if (pResults != NULL)
            {
                strResults = Json::to_string(pResults);
            }
            Json::deinit(pUploadData);
        }

        if (data.size() > kProductionUploadMaxSize || strMac.empty() || strResults.empty())
        {
            dlog_error("产测上传参数错误: MAC[%s] 数据长度[%zu]", strMac.c_str(), data.size());
            fill_returnHead(strSend, AC_UPLOAD_PRODUCTION_TEST, ERR_WEB_PARAM);
            send(strSend, AC_UPLOAD_PRODUCTION_TEST);
            break;
        }

        /* 同一时刻只允许一个上传：登录+上传最长 45 秒，重复请求直接拒绝 */
        static std::atomic<bool> s_bUploading{ false };
        bool bExpected = false;
        if (!s_bUploading.compare_exchange_strong(bExpected, true))
        {
            dlog_error("上一次产测上传仍未结束，拒绝本次请求");
            fill_returnHead(strSend, AC_UPLOAD_PRODUCTION_TEST, ERR_WEB_OPERATE_FREQUENT);
            send(strSend, AC_UPLOAD_PRODUCTION_TEST);
            break;
        }

        /* 后台线程执行，避免阻塞 UDS 读线程（心跳与其它控制消息） */
        std::thread(
            [strMac, strResults]()
            {
                int nUploadRet = ProductionUploader::upload(strResults, strMac);
                std::string strReply;
                OperationServer::instance()->fill_returnHead(strReply, AC_UPLOAD_PRODUCTION_TEST, nUploadRet);
                OperationServer::instance()->send(strReply, AC_UPLOAD_PRODUCTION_TEST);
                s_bUploading.store(false);
            })
            .detach();
        break;
    }
    default:
        break;
    }
}

void OperationServer::fill_head(std::string &data, int nActionCode)
{
    Json::Object *pJsonRoot = Json::init();
    Json::add(pJsonRoot, "ActionCode", nActionCode);
    Json::add(pJsonRoot, "DeviceName", "");
    Json::add(pJsonRoot, "UserName", "");

    Json::Object *pJsonData = Json::init(data);
    if (pJsonData)
    {
        Json::add(pJsonRoot, "Data", pJsonData);
    }

    data = Json::to_string(pJsonRoot);
    Json::deinit(pJsonRoot);
}

#if CAP_BLUETOOTH
void OperationServer::fill_head(std::string &data, int nActionCode,
                                unsigned int nUniqueId)
{
    Json::Object *pJsonRoot = Json::init();
    Json::add(pJsonRoot, "ActionCode", nActionCode);
    Json::add(pJsonRoot, "DeviceName", "");
    Json::add(pJsonRoot, "UserName", "");
    if (nUniqueId != 0)
        Json::add(pJsonRoot, "UniqueId", nUniqueId);

    Json::Object *pJsonData = Json::init(data);
    if (pJsonData)
        Json::add(pJsonRoot, "Data", pJsonData);

    data = Json::to_string(pJsonRoot);
    Json::deinit(pJsonRoot);
}
#endif

void OperationServer::fill_returnHead(std::string &data, int nActionCode, int nRet)
{
    Json::Object *pJsonRoot = Json::init();
    Json::add(pJsonRoot, "ActionCode", nActionCode);
    Json::add(pJsonRoot, "DeviceName", "");
    Json::add(pJsonRoot, "UserName", "");
    Json::add(pJsonRoot, "Return", nRet);

    Json::Object *pJsonData = Json::init(data);
    if (pJsonData)
    {
        Json::add(pJsonRoot, "Data", pJsonData);
    }

    data = Json::to_string(pJsonRoot);
    Json::deinit(pJsonRoot);
}

void OperationServer::init_maintenace()
{
    /* 初始化配置 */
    if (!MaintenanceNS::CMaintenanceData::getInstance()->isInit())
    {
        MaintenanceNS::CMaintenanceData::getInstance()->init_config();
    }

    /* 开始检查文件线程 */
    // if(!m_checkFileThread.isInit())
    //{
    //     m_checkFileThread.init();
    // }
    // if(!m_checkFileThread.isRuning())
    //{
    //     m_checkFileThread.start();
    // }

    /* 开始请求线程 */
    if (!m_reqNormalThread.isInit())
    {
        if (m_reqNormalThread.init())
        {
            std::string strUser = MQTT_LOGIN;
            std::string strPwd = MQTT_PASSWORD;
            dlog_debug("用户名:%s 密码:%s", strUser.c_str(), strPwd.c_str());
            /* 开始请求登录 */
            m_reqNormalThread.requeryLogin(strUser, strPwd);
        }
    }
    if (!m_reqNormalThread.isRuning())
    {
        m_reqNormalThread.start();
    }

    /* 开始上传请求线程 */
    // if(!m_uploadThread.isInit())
    //{
    //     m_uploadThread.init();
    // }
    // if(!m_uploadThread.isRuning())
    //{
    //     m_uploadThread.start();
    // }
}

/* 外部手动请求登录 */
void OperationServer::login_maintemamce_communicate()
{
    if (!m_reqNormalThread.isInit())
    {
        if (m_reqNormalThread.init())
        {
            std::string strUser = MQTT_LOGIN;
            std::string strPwd = MQTT_PASSWORD;
            /* 开始请求登录 */
            m_reqNormalThread.requeryLogin(strUser, strPwd);
        }
    }
}
