/***
 * @FilePath     : operation_client.cpp
 * @Author       : tianl (tianl@kfb.cn)
 * @Date         : 2025-05-14 10:02:22
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:04
 * @Description  : 运维客户端：通过本地 UDS 连接运维进程，收发运维命令与模型下载通知
 */

#include "operation_client.h"
#include "dlog.h"
#include "action_code.h"
#include "UDSClient.h"
#if CAP_ALGO_MODEL
#include "Json.h"
#include "model_task_manager.h"
#endif

IpcRet_E COperationClient::init()
{
    Net::Param_S stParam;
    /* 设置心跳码、状态码 */
    stParam.stInitParam.nHearbeatCode = AC_HEARTBIT;
    stParam.stInitParam.nStatusCode = AC_STATUS;
    /* 设置命令码回调函数 */
    using namespace std::placeholders;
    stParam.stInitParam.fnDefaultCallback = std::bind(&COperationClient::deal_message, this, _1, _2);
    stParam.stInitParam.callbackMap[stParam.stInitParam.nHearbeatCode] = std::bind(&COperationClient::deal_heartbeat, this, _1, _2);
    stParam.stInitParam.callbackMap[stParam.stInitParam.nStatusCode] = std::bind(&COperationClient::deal_status, this, _1, _2);
    stParam.stInitParam.callbackMap[30032] = std::bind(&COperationClient::deal_heartbeat, this, _1, _2);
    /* 设置ip、端口号 */
    stParam.stInitParam.ip = std::string("127.0.0.1");
    stParam.stInitParam.nPort = IN_CONTROL_OPERATION_PROT;
    /* 创建客户端 */
    m_pHandler = std::make_shared<Net::UDSClient>(stParam);
    return OK;
}
IpcRet_E COperationClient::deinit()
{
    return OK;
}

void COperationClient::set_taskManage(std::shared_ptr<CTaskManage> pTaskManage)
{
    m_pTaskManage = pTaskManage;
}
int COperationClient::send(const void *pData, int nDataLen, int nActionCode, void *pHdndler)
{
    if (!m_pHandler)
    {
        return -1;
    }
    Net::Param_S stParam;
    Net::Message_S stMessage;
    stMessage.pHandle = pHdndler;
    stMessage.nActionCode = nActionCode;
    stMessage.pData = pData;
    stMessage.nDataLength = nDataLen;
    return m_pHandler->send(stMessage);
}

void COperationClient::deal_heartbeat(Net::Message_S &stMessage, Net::UserParam_S &stUserParam)
{
    // dlog_debug("接收到心跳消息：%s", stMessage.pData);
}
void COperationClient::deal_status(Net::Message_S &stMessage, Net::UserParam_S &stUserParam)
{
    int nStatus = *(const int *)stMessage.pData;
    if (nStatus == Net::STATUS_SUCCESS)
    {
        dlog_debug("已接入服务端");
    }
    else
    {
        dlog_debug("已断开服务端");
    }
}
void COperationClient::deal_message(Net::Message_S &stMessage, Net::UserParam_S &stUserParam)
{
    if (m_pTaskManage == nullptr)
    {
        dlog_error("无绑定任务");
        return;
    }
#if CAP_ALGO_MODEL
    if (stMessage.nActionCode >= AC_MODEL_DOWNLOAD_RESOLVE &&
        stMessage.nActionCode <= AC_MODEL_DOWNLOAD_RESULT)
    {
        /* 模型下载消息可能带签名 URL，不打印报文内容 */
        dlog_debug("接收到模型下载内部消息[%d]", stMessage.nActionCode);
    }
    else
#endif
    {
        dlog_debug("接收到[%d]消息：%s", stMessage.nActionCode, stMessage.pData);
    }
#if CAP_ALGO_MODEL
    /* 模型下载的内部多次通知直接交给任务管理器，不走任务 execute：
     * 这类消息没有网页请求方，不需要回包，只驱动下载状态推进。 */
    if (stMessage.nActionCode == AC_MODEL_DOWNLOAD_META ||
        stMessage.nActionCode == AC_MODEL_DOWNLOAD_PROGRESS ||
        stMessage.nActionCode == AC_MODEL_DOWNLOAD_RESULT)
    {
        std::string inner;
        Json::Object *pRoot = Json::init(static_cast<const char *>(stMessage.pData));
        if (pRoot != NULL)
        {
            Json::Object *pData = Json::get(pRoot, "Data");
            if (pData != NULL)
            {
                inner = Json::to_string(pData);
            }
            Json::deinit(pRoot);
        }
        if (!inner.empty())
        {
            AlgoModel_NS::CModelTaskManager::instance().onOperationMessage(stMessage.nActionCode, inner);
        }
        return;
    }
#endif
    Task::Info_S stInfo;
    stInfo.pHandler = stMessage.pHandle;
    stInfo.data = static_cast<const char *>(stMessage.pData);
    stInfo.enRequester = Common::REQUESTER_OPERATION;
    stInfo.fnResultCallbacks = std::bind(&COperationClient::send, this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4);
    int ret = m_pTaskManage->execute(stMessage.nActionCode, stInfo);
    if (ret < 0)
    {
        dlog_error("未绑定任务");
        return;
    }
}

void COperationClient::fill_head(std::string &data, int nActionCode)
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
    return;
}

int COperationClient::send_withHead(std::string data, int nActionCode, void *pHdndler)
{
    fill_head(data, nActionCode);
    return send(data.c_str(), data.length() + 1, nActionCode, pHdndler);
}

void COperationClient::set_statusObserver(Common::StatusCallback observer)
{
    m_statusObserver = observer;
}