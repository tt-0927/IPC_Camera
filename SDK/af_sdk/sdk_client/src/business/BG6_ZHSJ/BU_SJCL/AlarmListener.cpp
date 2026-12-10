/**
 * @file AlarmListener.cpp
 * @author tianl (tianl@kfb.cn)
 * @date 2025-12-25
 *
 * @brief 客户端告警管理类实现
 */

#include "AlarmListener.h"
#include "NetSdkLog.h"
#include "NetTVSDKHttpUrl.h"
#include "Json.h"
#include "BG6_ZHSJ/BU_SJCL/AlarmInfoConvert.h"
#include "BG6_ZHSJ/BU_SJCL/RecordInfoConvert.h"
#include "DeviceInfoConvert.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

namespace
{
std::string TrimAscii(const std::string& value)
{
    size_t uBegin = 0;
    while (uBegin < value.size() && std::isspace(static_cast<unsigned char>(value[uBegin])))
    {
        ++uBegin;
    }

    size_t uEnd = value.size();
    while (uEnd > uBegin && std::isspace(static_cast<unsigned char>(value[uEnd - 1])))
    {
        --uEnd;
    }

    return value.substr(uBegin, uEnd - uBegin);
}

bool EqualsNoCase(const std::string& lhs, const std::string& rhs)
{
    if (lhs.size() != rhs.size())
    {
        return false;
    }

    for (size_t i = 0; i < lhs.size(); ++i)
    {
        if (std::tolower(static_cast<unsigned char>(lhs[i])) !=
            std::tolower(static_cast<unsigned char>(rhs[i])))
        {
            return false;
        }
    }

    return true;
}

bool ContainsNoCase(const std::string& haystack, const std::string& needle)
{
    if (needle.empty())
    {
        return true;
    }

    auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                          [](char lhs, char rhs) {
                              return std::tolower(static_cast<unsigned char>(lhs)) ==
                                     std::tolower(static_cast<unsigned char>(rhs));
                          });
    return it != haystack.end();
}

bool GetMultipartHeaderValue(const std::string& headers,
                             const std::string& headerName,
                             std::string& value)
{
    size_t uPos = 0;
    while (uPos <= headers.size())
    {
        size_t uLineEnd = headers.find("\r\n", uPos);
        if (uLineEnd == std::string::npos)
        {
            uLineEnd = headers.size();
        }

        std::string line = headers.substr(uPos, uLineEnd - uPos);
        size_t uColon = line.find(':');
        if (uColon != std::string::npos &&
            EqualsNoCase(TrimAscii(line.substr(0, uColon)), headerName))
        {
            value = TrimAscii(line.substr(uColon + 1));
            return true;
        }

        if (uLineEnd == headers.size())
        {
            break;
        }
        uPos = uLineEnd + 2;
    }

    return false;
}

bool ParseContentLength(const std::string& headers, size_t& uContentLength)
{
    std::string value;
    if (!GetMultipartHeaderValue(headers, "Content-Length", value) || value.empty())
    {
        return false;
    }

    size_t uResult = 0;
    for (char ch : value)
    {
        if (!std::isdigit(static_cast<unsigned char>(ch)))
        {
            return false;
        }

        size_t uDigit = static_cast<size_t>(ch - '0');
        if (uResult > (std::numeric_limits<size_t>::max() - uDigit) / 10)
        {
            return false;
        }
        uResult = uResult * 10 + uDigit;
    }

    uContentLength = uResult;
    return true;
}

void TrimTrailingCrlf(std::string& value)
{
    if (value.length() >= 2 && value.substr(value.length() - 2) == "\r\n")
    {
        value.resize(value.length() - 2);
    }
}

bool IsCompleteJsonBody(const std::string& body)
{
    Json::Object* root = Json::init(body);
    if (!root)
    {
        return false;
    }

    Json::deinit(root);
    return true;
}

/* NET_ImageBuffer_S 不拥有内存；输入转换器为抓拍图片分配的缓冲区在回调后释放。 */
void ReleaseCaptureImages(NET_AlarmCaptureInfo_S& info)
{
    delete[] info.stPanoramaImg.pData;
    info.stPanoramaImg.pData = nullptr;
    info.stPanoramaImg.uDataLen = 0;

    const UINT32 uCropCount = std::min(info.uCropCount,
                                      static_cast<UINT32>(NET_CAPTURE_CROP_MAX_NUM));
    for (UINT32 i = 0; i < uCropCount; ++i)
    {
        delete[] info.stCropImages[i].stImage.pData;
        info.stCropImages[i].stImage.pData = nullptr;
        info.stCropImages[i].stImage.uDataLen = 0;
    }
}
}

/**
 * @brief 构造函数
 * @param [IN] host 设备IP地址
 * @param [IN] nPort 设备端口号
 * @param [IN] user 用户名
 * @param [IN] pass 密码
 */
CAlarmListener::CAlarmListener(const std::string& host, int nPort, const std::string& user, const std::string& pass)
    : m_strHost(host), m_nPort(nPort), m_strUsername(user), m_strPassword(pass)
{

}

/**
 * @brief 析构函数
 * @details 调用Stop()停止监听，释放所有资源
 */
CAlarmListener::~CAlarmListener()
{
    Stop();
    NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] CAlarmListener destroyed, totalReconnects=%d", m_nReconnectCount.load());
}

/**
 * @brief 更新报警监听后续连接使用的鉴权凭据
 * @param [in] strUsername 用户名
 * @param [in] strPassword 新密码
 * @return 无返回值
 */
void CAlarmListener::UpdateCredentials(const std::string& strUsername, const std::string& strPassword)
{
    std::lock_guard<std::timed_mutex> stLock(m_stClientMutex);
    m_strUsername = strUsername;
    m_strPassword = strPassword;
}

/**
 * @brief 开始监听报警消息
 * @param [IN] pUserHandle 用户登录句柄
 * @param [IN] sessionId 会话ID
 * @return 成功返回true，失败返回false
 * @details 启动报警监听线程和健康监控线程，建立长连接接收报警消息
 */
bool CAlarmListener::StartListen(void* pUserHandle, const std::string& sessionId)
{
    // 确保旧线程完全停止再启动
    Stop();

    m_hUser = pUserHandle;
    m_strSessionId = sessionId;
    m_bRunning = true;
    /* 与 Stop() 的关闭动作配对：重新启用会话过期回调 */
    m_bSessionExpiredCbEnabled = true;

    // 赋值前 m_stThread 已经被 Stop() 中 join/detach 处理完毕，安全赋值
    m_stThread = std::thread(&CAlarmListener::AlarmLoop, this);

    // 启动健康监控线程：当 read_timeout 失效导致 AlarmLoop 阻塞时，强制中断恢复
    m_lLastDataTimeMilliseconds.store(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    if (!m_bHealthMonitorRunning.exchange(true)) {
        m_bHealthMonitorExited = false;
        if (m_stHealthMonitorThread.joinable()) m_stHealthMonitorThread.join();
        m_stHealthMonitorThread = std::thread(&CAlarmListener::HealthMonitorLoop, this);
    }

    NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p StartListen: session=%s, starting AlarmLoop+HealthMonitor",
                  m_hUser, m_strSessionId.c_str());
    return true;
}


/**
 * @brief 停止监听报警消息
 * @details 停止健康监控线程和报警监听线程，关闭客户端连接，释放资源
 */
void CAlarmListener::Stop()
{
    m_bRunning = false;
    /* 先关回调开关：Stop() 可能由登出线程调用，随后 CUserSession 就可能被销毁，
     * 监听线程不得再回调会话对象（回调捕获的是 CUserSession 裸 this）。 */
    m_bSessionExpiredCbEnabled = false;

    /* P2：先打断长连接。原顺序是"先 join 健康监控、再 stop 客户端"，
     * 导致 AlarmLoop 在整个健康监控收尾期间仍阻塞在 recv 上。 */
    /* stop() 有界且异步：同步调用会与在飞请求争 socket_mutex_ 把 Stop() 卡死 */
    {
        std::unique_lock<std::timed_mutex> lk(m_stClientMutex, std::defer_lock);
        if (lk.try_lock_for(std::chrono::milliseconds(500)))
        {
            std::shared_ptr<httplib::Client> pClientToStop = m_pClient;
            m_pClient.reset();  // 释放成员引用，旧 AlarmLoop 持有的 localClient 仍保持对象存活
            lk.unlock();
            if (pClientToStop)
            {
                std::thread([pClientToStop]() { pClientToStop->stop(); }).detach();
            }
        }
        else
        {
            NETSDK_LOG_MESSAGE_WARN("[DIAG-ALARM] User-%p Stop: client mutex busy, skip abort "
                          "(left to read_timeout/HealthMonitor)",
                          m_hUser);
        }
    }

    /* P0：唤醒 AlarmLoop 重连退避等待，避免 Stop 还要等满 500ms */
    m_cvLoopWait.notify_all();

    // 先停健康监控线程
    if (m_bHealthMonitorRunning.exchange(false)) {
        /* P0：唤醒健康监控的周期等待，join 立即返回 */
        m_cvHealth.notify_all();
        if (m_stHealthMonitorThread.joinable()) {
            if (std::this_thread::get_id() == m_stHealthMonitorThread.get_id())
            {
                m_stHealthMonitorThread.detach();
            }
            else
            {
                /* 有界等待（3 秒兜底）：超时 detach，线程自持保证对象存活 */
                bool bMonitorExited = false;
                {
                    std::unique_lock<std::mutex> lk(m_stWaitMutex);
                    bMonitorExited = m_cvExit.wait_for(lk, std::chrono::seconds(3),
                                             [this]() { return m_bHealthMonitorExited.load(); });
                }
                if (bMonitorExited)
                {
                    m_stHealthMonitorThread.join();
                }
                else
                {
                    m_stHealthMonitorThread.detach();
                    NETSDK_LOG_MESSAGE_WARN("[DIAG-ALARM] User-%p Stopped: HealthMonitor STUCK, detached",
                                  m_hUser);
                }
            }
        }
    }

    // 使用 m_bAlarmLoopExited 标志 + 超时来安全关闭 AlarmLoop 线程
    // 在此平台 read_timeout 无法中断阻塞的 recv()，m_pClient->stop() 不一定能及时生效，
    // 因此保留 3 秒兜底；但正常情况下由 AlarmLoop 退出时 notify，无需轮询等待。
    if (m_stThread.joinable())
    {
        if (std::this_thread::get_id() == m_stThread.get_id())
        {
            m_stThread.detach();
        }
        else
        {
            // 等待 AlarmLoop 自然退出（最多 3 秒，事件驱动）
            bool bExited = false;
            {
                std::unique_lock<std::mutex> lk(m_stWaitMutex);
                bExited = m_cvExit.wait_for(lk, std::chrono::seconds(3),
                                           [this]() { return m_bAlarmLoopExited.load(); });
            }

            if (bExited) {
                m_stThread.join();
                NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p Stopped: AlarmLoop joined normally, totalReconnects=%d",
                              m_hUser, m_nReconnectCount.load());
            } else {
                // AlarmLoop 卡在 recv() 中无法退出，只能 detach
                m_stThread.detach();
                NETSDK_LOG_MESSAGE_WARN("[DIAG-ALARM] User-%p Stopped: AlarmLoop STUCK in recv(), detached. "
                              "totalReconnects=%d",
                              m_hUser, m_nReconnectCount.load());
            }
        }
    }
}

/**
 * @brief 报警监听循环线程
 * @details 建立长连接接收报警消息，解析multipart格式数据，分发报警回调，
 *          处理心跳检测和session过期（401），断线后自动重连
 */
void CAlarmListener::AlarmLoop()
{
    std::string boundary;
    std::string buffer;

    /* 自持：Stop() 可能在报警回调线程内执行，随后 CUserSession 就可能被销毁；
     * 本线程必须保证监听器对象活到 AlarmLoop 返回，否则后续成员访问即 UAF。 */
    std::shared_ptr<CAlarmListener> pSelf;
    try
    {
        pSelf = shared_from_this();
    }
    catch (const std::bad_weak_ptr &)
    {
        /* 非 shared_ptr 管理时退化为原行为（依赖调用方保证生命周期） */
    }

    // 返回 false 表示当前 AlarmListen 应断开（例如客户端停止）。
    auto dispatch_alarm = [&](const std::string& jsonBody) -> bool {
        Json::Object* root = Json::init(jsonBody);
        if (!root) {
            NETSDK_LOG_MESSAGE_WARN("[DIAG-ALARM] User-%p JSON parse failed, len=%zu", m_hUser, jsonBody.size());
            return true;  // JSON 解析失败，不是致命错误，继续处理
        }

        long long lCommand = 0;
        Json::get(root, "Command", lCommand);

        std::string eventType;
        Json::get(root, "Event", eventType);

        // 过滤服务端心跳包，不传递给上层
        std::string msgType;
        Json::get(root, "type", msgType);
        if (msgType == "heartbeat") {
            m_nReceivedHeartbeatCount++;
            // 心跳日志降级为 DEBUG，避免刷屏；每 30 条打印一次 INFO
            int nHb = m_nReceivedHeartbeatCount.load();
            if (nHb % 30 == 0) {
                NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p heartbeat #%d, alarms=%d, conn_alive",
                              m_hUser, nHb, m_nReceivedAlarmCount.load());
            }
            Json::deinit(root);
            return true;
        }
        m_nReceivedAlarmCount++;
        m_stLastAlarmTime = std::chrono::steady_clock::now();

        // [DIAG] 提取入队时间戳，计算端到端延迟
        long long lEnqueueTs = 0;
        Json::get(root, "enqueue_ts", lEnqueueTs);
        if (lEnqueueTs > 0) {
            auto lNowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p alarm received: cmd=0x%llX, event=%s, e2e_delay_ms=%lld",
                          m_hUser, lCommand, eventType.c_str(), lNowMs - lEnqueueTs);
        } else {
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p alarm received: cmd=0x%llX, event=%s",
                          m_hUser, lCommand, eventType.c_str());
        }

        if (eventType == "ChannelStatus" || lCommand == NET_NOTIFY_CHANNEL_STATUS)
        {
            NET_ChannelInfo_S info = {0};
            bool bParseSuccess = false;

            if (auto* channelObj = Json::get(root, "ChannelInfo"))
            {
                SDKConvert::deal(channelObj, info, true);
                bParseSuccess = true;
            }

            if (bParseSuccess && m_fnChannelStatusCallback)
            {
                m_fnChannelStatusCallback(&info, m_pChannelStatusUserData);
            }

            Json::deinit(root);
            return true;
        }

        if (!m_fnAlarmCallback)
        {
            Json::deinit(root);
            return true;
        }

        /* 与服务端一致按高字节识别基类，避免 0x6100 抓拍被识别为 0x6000 统计。 */
        INT32 nAlarmBase = ((INT32)lCommand) & 0xFF00;

        NET_Alarmer_S alarmer = {0};
        if (auto* alarmerObj = Json::get(root, "Alarmer"))
        {
            SDKConvert::deal(alarmerObj, alarmer, true);
        }

        Json::Object* alarmInfoObj = Json::get(root, "AlarmInfo");
        if (!alarmInfoObj)
        {
            std::vector<char> tmp(jsonBody.begin(), jsonBody.end());
            tmp.push_back('\0'); // ensure C-string
            INT32 nLen = (INT32)(tmp.size() - 1);
            m_fnAlarmCallback(lCommand, &alarmer, tmp.data(), &nLen, m_pAlarmUserData);
            Json::deinit(root);
            return true;
        }

        if (lCommand == NET_ALARM_FACE_COMPARE)
        {
            std::unique_ptr<NET_AlarmFaceCompareInfo_S> info(new NET_AlarmFaceCompareInfo_S());
            SDKConvert::deal(alarmInfoObj, *info, true);
            INT32 nLen = (INT32)sizeof(*info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
        }else if (nAlarmBase == NET_ALARM_BASE_BASIC)
        {
            NET_AlarmBasicInfo_S info = {0};
            SDKConvert::deal(alarmInfoObj, info, true);
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p basic parsed: cmd=0x%llX, alarmType=0x%X, timestamp=%lld, panoramaLen=%u",
                          m_hUser,
                          lCommand,
                          info.uAlarmType,
                          (long long)info.llTimestampMs,
                          info.uPanoramaImgLen);
            INT32 nLen = (INT32)sizeof(info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)&info, &nLen, m_pAlarmUserData);
        }
        else if (nAlarmBase == NET_ALARM_BASE_RULE)
        {
            auto info = std::make_unique<NET_AlarmRuleInfo_S>();
            SDKConvert::deal(alarmInfoObj, *info, true);
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p rule parsed: cmd=0x%llX, alarmType=0x%X, channel=%u, rule=%u, "
                          "target=%u, objType=%u, timestamp=%lld, rect=[%d,%d,%d,%d], panoramaLen=%u, targetLen=%u, "
                          "jsonHasPanoramaB64=%d, jsonHasTargetB64=%d",
                          m_hUser,
                          lCommand,
                          info->uAlarmType,
                          info->uChannel,
                          info->uRuleID,
                          info->uTargetID,
                          info->uObjectType,
                          (long long)info->llTimestampMs,
                          info->nLeft,
                          info->nTop,
                          info->nRight,
                          info->nBottom,
                          info->uPanoramaImgLen,
                          info->uTargetImgLen,
                          jsonBody.find("PanoramaImgBase64") != std::string::npos ? 1 : 0,
                          jsonBody.find("TargetImgBase64") != std::string::npos ? 1 : 0);
            INT32 nLen = (INT32)sizeof(*info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
        }
        else if (lCommand == NET_ALARM_OPEN_FLAME_LEAVE || lCommand == NET_ALARM_QUEUE_CROWDING)
        {
            auto info = std::make_unique<NET_AlarmRegionTriggerInfo_S>();
            SDKConvert::deal(alarmInfoObj, *info, true);
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p region trigger parsed: cmd=0x%llX, alarmType=0x%X, channel=%u, "
                          "regionCount=%u, timestamp=%lld, panoramaLen=%u, imgLen=%u",
                          m_hUser,
                          lCommand,
                          info->uAlarmType,
                          info->uChannel,
                          info->uRegionCount,
                          (long long)info->llTimestampMs,
                          info->uPanoramaImgLen,
                          info->uImgLen);
            INT32 nLen = (INT32)sizeof(*info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
        }
        else if (lCommand == NET_ALARM_FLOW_HEAT_STATISTICS)
        {
            auto info = std::make_unique<NET_AlarmFlowHeatInfo_S>();
            SDKConvert::deal(alarmInfoObj, *info, true);
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p flow heat parsed: cmd=0x%llX, channel=%u, targetCount=%u, "
                          "peopleCount=%u, timestamp=%lld, panoramaLen=%u",
                          m_hUser, lCommand, info->uChannel, info->uTargetCount, info->uPeopleCount,
                          (long long)info->llTimestampMs, info->uPanoramaImgLen);
            INT32 nLen = (INT32)sizeof(*info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
        }
        else if (lCommand == NET_ALARM_BAR_COUNTER_HYGIENE)
        {
            auto info = std::make_unique<NET_AlarmBarCounterInfo_S>();
            SDKConvert::deal(alarmInfoObj, *info, true);
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p bar counter parsed: cmd=0x%llX, channel=%u, regionCount=%u, "
                          "targetCount=%u, timestamp=%lld, panoramaLen=%u",
                          m_hUser, lCommand, info->uChannel, info->uRegionCount, info->uTargetCount,
                          (long long)info->llTimestampMs, info->uPanoramaImgLen);
            INT32 nLen = (INT32)sizeof(*info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
        }
        else if (lCommand == NET_ALARM_PEOPLE_COUNTING)
        {
            auto info = std::make_unique<NET_AlarmPeopleCountingInfo_S>();
            SDKConvert::deal(alarmInfoObj, *info, true);
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p people counting parsed: cmd=0x%llX, channel=%u, targetCount=%u, "
                          "peopleCount=%u, timestamp=%lld, panoramaLen=%u",
                          m_hUser, lCommand, info->uChannel, info->uTargetCount, info->uPeopleCount,
                          (long long)info->llTimestampMs, info->uPanoramaImgLen);
            INT32 nLen = (INT32)sizeof(*info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
        }
        else if (lCommand == NET_ALARM_REGION_STAY)
        {
            auto info = std::make_unique<NET_AlarmRegionStayInfo_S>();
            SDKConvert::deal(alarmInfoObj, *info, true);
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p region stay parsed: cmd=0x%llX, channel=%u, staySec=%u, "
                          "targetCount=%u, peopleCount=%u, timestamp=%lld, panoramaLen=%u, targetLen=%u",
                          m_hUser, lCommand, info->uChannel, info->uStayDurationSec, info->uTargetCount,
                          info->uPeopleCount, (long long)info->llTimestampMs, info->uPanoramaImgLen,
                          info->uTargetImgLen);
            INT32 nLen = (INT32)sizeof(*info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
        }
        else if (lCommand == NET_ALARM_SHELF_PLACEMENT)
        {
            auto info = std::make_unique<NET_AlarmShelfPlacementInfo_S>();
            SDKConvert::deal(alarmInfoObj, *info, true);
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p shelf placement parsed: cmd=0x%llX, channel=%u, outOfStock=%u, "
                          "misplaced=%u, timestamp=%lld, panoramaLen=%u",
                          m_hUser, lCommand, info->uChannel, info->uOutOfStockCount, info->uMisplacedCount,
                          (long long)info->llTimestampMs, info->uPanoramaImgLen);
            INT32 nLen = (INT32)sizeof(*info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
        }
        else if (nAlarmBase == NET_ALARM_BASE_AI)
        {
            auto info = std::make_unique<NET_AlarmAiObjectInfo_S>();
            SDKConvert::deal(alarmInfoObj, *info, true);
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p ai object parsed: cmd=0x%llX, alarmType=0x%X, channel=%u, object=%s, "
                          "objType=%u, timestamp=%lld, rect=[%d,%d,%d,%d], panoramaLen=%u, imgLen=%u, "
                          "jsonHasPanoramaB64=%d, jsonHasImgDataB64=%d",
                          m_hUser,
                          lCommand,
                          info->uAlarmType,
                          info->uChannel,
                          info->strObjectID,
                          info->uObjectType,
                          (long long)info->llTimestampMs,
                          info->nLeft,
                          info->nTop,
                          info->nRight,
                          info->nBottom,
                          info->uPanoramaImgLen,
                          info->uImgLen,
                          jsonBody.find("PanoramaImgBase64") != std::string::npos ? 1 : 0,
                          jsonBody.find("ImgDataBase64") != std::string::npos ? 1 : 0);
            INT32 nLen = (INT32)sizeof(*info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
        }
        else if (nAlarmBase == NET_ALARM_BASE_CAPTURE)
        {
            auto info = std::make_unique<NET_AlarmCaptureInfo_S>();
            SDKConvert::deal(alarmInfoObj, *info, true);
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p capture parsed: cmd=0x%llX, alarmType=0x%X, "
                          "channel=%u, captureType=%u, timestamp=%lld, panorama=%ux%u/%u, cropCount=%u, "
                          "faceAttrs={male=%d,age=%d,glasses=%d,beard=%d,mask=%d,emotion=%d}, "
                          "jsonHasPanoramaB64=%d, jsonHasCropB64=%d",
                          m_hUser,
                          lCommand,
                          info->uAlarmType,
                          info->uChannel,
                          info->uCaptureType,
                          (long long)info->llTimestampMs,
                          info->uPanoramaWidth,
                          info->uPanoramaHeight,
                          info->stPanoramaImg.uDataLen,
                          info->uCropCount,
                          info->stExtraInfo.bMale,
                          info->stExtraInfo.nAgeLabel,
                          info->stExtraInfo.bGlasses,
                          info->stExtraInfo.bBeard,
                          info->stExtraInfo.bMask,
                          info->stExtraInfo.nEmotionLabel,
                          jsonBody.find("PanoramaImgBase64") != std::string::npos ? 1 : 0,
                          jsonBody.find("\"ImgBase64\"") != std::string::npos ? 1 : 0);
            INT32 nLen = (INT32)sizeof(*info);
            /* 图片指针仅保证在本次回调执行期间有效，避免回调方保存悬空指针。 */
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
            ReleaseCaptureImages(*info);
        }
        else if (nAlarmBase == NET_ALARM_BASE_TRAFFIC)
        {
            NET_AlarmPlateInfo_S info = {0};
            SDKConvert::deal(alarmInfoObj, info, true);
            INT32 nLen = (INT32)sizeof(info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)&info, &nLen, m_pAlarmUserData);
        }
        else if (nAlarmBase == NET_ALARM_BASE_EXCEPTION)
        {
            NET_AlarmExceptionInfo_S info = {0};
            SDKConvert::deal(alarmInfoObj, info, true);
            INT32 nLen = (INT32)sizeof(info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)&info, &nLen, m_pAlarmUserData);
        }
        else if (nAlarmBase == NET_ALARM_BASE_STATISTICS)
        {
            auto info = std::make_unique<NET_AlarmStatisticsInfo_S>();
            SDKConvert::deal(alarmInfoObj, *info, true);
            INT32 nLen = (INT32)sizeof(*info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
        }
        /* 课堂统计子段（0x6200/0x6201/0x6202）*/
        else if (nAlarmBase == NET_ALARM_CLASSROOM_STATS_BASE)
        {
            if (lCommand == NET_ALARM_CLASSROOM_STATS_COUNTERS)
            {
                auto info = std::make_unique<NET_ClassroomStatsCounters_S>();
                SDKConvert::deal(alarmInfoObj, *info, true);
                NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p classroom counters parsed: cmd=0x%llX, magic=0x%X, "
                              "msgType=%u, seq=%u, channel=%u, present=%d, expected=%d, flags=0x%X",
                              m_hUser, lCommand, info->stHead.u32Magic,
                              (unsigned)info->stHead.u16MsgType, info->stHead.u32MsgSeq,
                              info->stHead.u32Channel, info->nPresentNum, info->nExpectedNum,
                              info->stHead.u32Flags);
                INT32 nLen = (INT32)sizeof(*info);
                m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
            }
            else if (lCommand == NET_ALARM_CLASSROOM_STATS_SEGMENTS)
            {
                auto info = std::make_unique<NET_ClassroomStatsSegments_S>();
                SDKConvert::deal(alarmInfoObj, *info, true);
                INT32 nLen = (INT32)sizeof(*info);
                m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
            }
            else if (lCommand == NET_ALARM_CLASSROOM_STATS_ALERTS)
            {
                auto info = std::make_unique<NET_ClassroomStatsAlerts_S>();
                SDKConvert::deal(alarmInfoObj, *info, true);
                INT32 nLen = (INT32)sizeof(*info);
                m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)info.get(), &nLen, m_pAlarmUserData);
            }
        }
        else if (lCommand == NET_NOTICE_DOWNLOAD_RECORD_PROGRESS)
        {
            NET_RecordDownloadProgress_S info = {0};
            SDKConvert::deal(alarmInfoObj, info, true);
            INT32 nLen = (INT32)sizeof(info);
            m_fnAlarmCallback(lCommand, &alarmer, (CHAR*)&info, &nLen, m_pAlarmUserData);
        }
        else
        {
            std::vector<char> tmp(jsonBody.begin(), jsonBody.end());
            tmp.push_back('\0'); // ensure C-string
            INT32 nLen = (INT32)(tmp.size() - 1);
            m_fnAlarmCallback(lCommand, &alarmer, tmp.data(), &nLen, m_pAlarmUserData);
        }

        Json::deinit(root);
        return true;
    };

    int nLoopCount = 0;
    m_bAlarmLoopExited = false;
    while(m_bRunning)
    {
        nLoopCount++;
        auto stTpBeforeConnect = std::chrono::steady_clock::now();

        // 在锁内重建 m_pClient，防止与 Stop()/HealthMonitor 并发访问
        // 使用 shared_ptr：HealthMonitor 重建 m_pClient 后，旧 AlarmLoop 持有的
        // localClient 仍能保持旧 Client 存活，避免 use-after-free
        std::shared_ptr<httplib::Client> localClient;
        {
            std::lock_guard<std::timed_mutex> lk(m_stClientMutex);
            m_pClient = std::make_shared<httplib::Client>(m_strHost, m_nPort);
            m_pClient->set_digest_auth(m_strUsername.c_str(), m_strPassword.c_str());
            /* connection timeout 必须设：缺省时建连可挂 127s 且持 socket_mutex_；
             * read 30s 缩短假死窗口（HealthMonitor 60s 仍兜底） */
            m_pClient->set_connection_timeout(5);
            m_pClient->set_read_timeout(30);
            m_pClient->set_keep_alive(true);
            localClient = m_pClient;  // 保持本地引用，防止 HealthMonitor 替换 m_pClient 后析构
        }

        // 重置连接健康计数器
        m_nReceivedHeartbeatCount = 0;
        m_nReceivedAlarmCount = 0;
        m_bFirstDataReceived = false;
        m_stLastStatisticTime = std::chrono::steady_clock::time_point{};
        m_stConnectionStartTime = std::chrono::steady_clock::now();
        m_stLastAlarmTime = std::chrono::steady_clock::now();
        // 更新时间戳，防止健康监控线程误判为假死
        m_lLastDataTimeMilliseconds.store(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());

        // 每次重连时读取最新的 sessionId（ReconnectLoop 登录后会通过 UpdateSessionId 更新）
        std::string currentSessionId;
        {
            std::lock_guard<std::mutex> lk(m_stSessionIdMutex);
            currentSessionId = m_strSessionId;
        }

        m_nReconnectCount++;
        std::string url = std::string(NET_API_PATH_ALARMEVENT_LISTEN) + "?session_id=" + currentSessionId;
        NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p [CONNECT #%d] url=%s, host=%s:%d",
                      m_hUser, m_nReconnectCount.load(), url.c_str(), m_strHost.c_str(), m_nPort);

        bool bGot401 = false;  // 标记是否收到 401 响应
        auto res = localClient->Get(url.c_str(), [&](const httplib::Response& response)
        {
            NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p [RESPONSE] status=%d, ct=%s",
                          m_hUser, response.status,
                          response.get_header_value("Content-Type").c_str());
            if (response.status == 401) {
                bGot401 = true;  // 记录 401，后续将触发重新登录
                return false;    // 不读取响应体，httplib 会设置 err=Canceled(7)
            }
            if (response.status != 200) return false;
            // HTTP 200 响应到达说明连接已建立，更新活跃时间戳防止 HealthMonitor 误判
            m_lLastDataTimeMilliseconds.store(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count());
            std::string ct = response.get_header_value("Content-Type");
            auto pos = ct.find("boundary=");
            if (pos != std::string::npos) {
                boundary = "--" + ct.substr(pos + 9);
            }
            return true;
        }, [&](const char* pstrData, size_t uLen)
        {
            if (!m_bRunning) return false;

            auto stTpNow = std::chrono::steady_clock::now();
            m_lLastDataTimeMilliseconds.store(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    stTpNow.time_since_epoch()).count());
            m_bFirstDataReceived = true;  // 收到任何数据都标记连接正常

            buffer.append(pstrData, uLen);

            // 每 60 秒输出一次数据接收统计（防止日志刷屏）
            auto statElapsed = std::chrono::duration_cast<std::chrono::seconds>(
                stTpNow - m_stLastStatisticTime).count();
            if (m_stLastStatisticTime == std::chrono::steady_clock::time_point{} || statElapsed >= 60) {
                NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p [DATA] buffer=%zu bytes, hb=%d, alarms=%d",
                              m_hUser, buffer.size(),
                              m_nReceivedHeartbeatCount.load(), m_nReceivedAlarmCount.load());
                m_stLastStatisticTime = stTpNow;
            }

            if (boundary.empty()) return true;
            while (true)
            {
                size_t uBoundPos = buffer.find(boundary);
                if (uBoundPos == std::string::npos)
                {
                    if (buffer.size() > boundary.size())
                    {
                        buffer.erase(0, buffer.size() - boundary.size());
                    }
                    break;
                }

                if (uBoundPos > 0)
                {
                    buffer.erase(0, uBoundPos);
                    continue;
                }

                if (buffer.size() < boundary.size() + 2)
                {
                    break;
                }

                if (buffer.compare(boundary.size(), 2, "--") == 0)
                {
                    buffer.erase(0, boundary.size() + 2);
                    break;
                }

                if (buffer.compare(boundary.size(), 2, "\r\n") != 0)
                {
                    buffer.erase(0, boundary.size());
                    continue;
                }

                const size_t uHeadersStart = boundary.size() + 2;
                const size_t uHeaderEnd = buffer.find("\r\n\r\n", uHeadersStart);
                if (uHeaderEnd == std::string::npos)
                {
                    break;
                }

                std::string headers = buffer.substr(uHeadersStart, uHeaderEnd - uHeadersStart);
                const size_t bodyStart = uHeaderEnd + 4;
                size_t uContentLength = 0;
                size_t uConsumeEnd = std::string::npos;
                std::string body;

                if (ParseContentLength(headers, uContentLength))
                {
                    if (uContentLength > buffer.size() - bodyStart)
                    {
                        break;
                    }

                    body = buffer.substr(bodyStart, uContentLength);
                    uConsumeEnd = bodyStart + uContentLength;
                    if (buffer.size() >= uConsumeEnd + 2 && buffer.compare(uConsumeEnd, 2, "\r\n") == 0)
                    {
                        uConsumeEnd += 2;
                    }
                }
                else
                {
                    size_t uNextBoundPos = buffer.find(boundary, bodyStart);
                    if (uNextBoundPos == std::string::npos)
                    {
                        if (!ContainsNoCase(headers, "application/json"))
                        {
                            break;
                        }

                        body = buffer.substr(bodyStart);
                        TrimTrailingCrlf(body);
                        if (!IsCompleteJsonBody(body))
                        {
                            break;
                        }
                        uConsumeEnd = buffer.size();
                    }
                    else
                    {
                        body = buffer.substr(bodyStart, uNextBoundPos - bodyStart);
                        TrimTrailingCrlf(body);
                        uConsumeEnd = uNextBoundPos;
                    }
                }

             /* JSON数据 */
                if (ContainsNoCase(headers, "application/json"))
                {
                    if (!dispatch_alarm(body)) {
                        // 回调要求当前 AlarmListen 断开。
                        return false;
                    }
                }
                /* 图片数据 */
                else if (ContainsNoCase(headers, "image"))
                {
                    // 忽略：不依赖 multipart 附件
                }

                if (uConsumeEnd == std::string::npos)
                {
                    break;
                }
                buffer.erase(0, uConsumeEnd);
            }
            return true;
        });

        if (!m_bRunning) break;

        // 长连接断开，记录详细状态
        auto lConnDuration = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - m_stConnectionStartTime).count();
        auto lTotalElapsed = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - stTpBeforeConnect).count();

        if (res) {
            if (res->status == NET_HTTP_RESP_CODE_UNAUTHORIZED || res->status == 401)
            {
                NETSDK_LOG_MESSAGE_ERROR("[DIAG-ALARM] User-%p [DISCONNECT] 401 Unauthorized: conn=%llds, "
                              "hb=%d, alarms=%d, triggering re-login",
                              m_hUser, (long long)lConnDuration,
                              m_nReceivedHeartbeatCount.load(), m_nReceivedAlarmCount.load());
                if (m_bSessionExpiredCbEnabled.load() && m_fnSessionExpiredCallback) m_fnSessionExpiredCallback();
                break; // 退出循环，由上层重新登录后重启 AlarmListen
            }
            // 其他 HTTP 错误（500/503 等）
            NETSDK_LOG_MESSAGE_WARN("[DIAG-ALARM] User-%p [DISCONNECT] HTTP status=%d: conn=%llds, "
                          "hb=%d, alarms=%d",
                          m_hUser, res->status, (long long)lConnDuration,
                          m_nReceivedHeartbeatCount.load(), m_nReceivedAlarmCount.load());
        } else {
            // no response: 服务端关闭了 TCP 连接、网络中断、或 read_timeout 超时
            auto enErr = res.error();

            // 读取当前 session 信息
            std::string currentSessionIdLog;
            {
                std::lock_guard<std::mutex> lk(m_stSessionIdMutex);
                currentSessionIdLog = m_strSessionId;
            }

            // err=7(Canceled) 且之前收到过 401，识别为 session 过期，触发重新登录
            if (bGot401) {
                NETSDK_LOG_MESSAGE_ERROR("[DIAG-ALARM] User-%p [DISCONNECT] 401 Unauthorized (Canceled): "
                              "conn=%llds, hb=%d, alarms=%d, session=%s, triggering re-login",
                              m_hUser, (long long)lConnDuration,
                              m_nReceivedHeartbeatCount.load(), m_nReceivedAlarmCount.load(), currentSessionIdLog.c_str());
                if (m_bSessionExpiredCbEnabled.load() && m_fnSessionExpiredCallback) m_fnSessionExpiredCallback();
                break; // 退出循环，由上层重新登录后重启 AlarmListen
            }

            NETSDK_LOG_MESSAGE_WARN("[DIAG-ALARM] User-%p [DISCONNECT] No response (err=%d): "
                          "conn=%llds, total=%llds, hb=%d, alarms=%d, session=%s, reconnecting...",
                          m_hUser, (int)enErr, (long long)lConnDuration, (long long)lTotalElapsed,
                          m_nReceivedHeartbeatCount.load(), m_nReceivedAlarmCount.load(), currentSessionIdLog.c_str());
        }

        // 清空缓冲区，避免脏数据
        buffer.clear();
        boundary.clear();

        // 统一等 0.5 秒再重连；Stop() 置 m_bRunning=false 后 notify 立即唤醒
        {
            std::unique_lock<std::mutex> lk(m_stWaitMutex);
            m_cvLoopWait.wait_for(lk, std::chrono::milliseconds(500),
                                  [this]() { return !m_bRunning.load(); });
        }
    }
    m_bAlarmLoopExited = true;
    /* 通知 Stop()：AlarmLoop 已退出，可直接 join */
    m_cvExit.notify_all();
    NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p AlarmLoop EXIT: totalLoops=%d, totalReconnects=%d",
                  m_hUser, nLoopCount, m_nReconnectCount.load());
}

/**
 * @brief 健康监控线程
 * @details 定时检查AlarmLoop是否收到数据，检测连接假死（read_timeout失效导致永久阻塞），
 *          超过阈值时强制中断并通知上层触发重新登录
 */
void CAlarmListener::HealthMonitorLoop()
{
    /* 自持：超时 detach 后对象可能随会话销毁，须活到本函数返回 */
    std::shared_ptr<CAlarmListener> pSelf;
    try
    {
        pSelf = shared_from_this();
    }
    catch (const std::bad_weak_ptr &)
    {
        /* 非 shared_ptr 管理时退化为依赖调用方持有引用 */
    }

    NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p HealthMonitor started: checkInterval=5s, "
                  "timeoutInitial=30s, timeoutDataLoss=60s",
                  m_hUser);

    while (m_bHealthMonitorRunning.load()) {
        /* 等待一个监控周期（5 秒）；Stop() 置标志后 notify 立即退出，不再按 1 秒切片轮询 */
        {
            std::unique_lock<std::mutex> lk(m_stWaitMutex);
            m_cvHealth.wait_for(lk, std::chrono::seconds(5),
                                [this]() { return !m_bHealthMonitorRunning.load(); });
        }
        if (!m_bHealthMonitorRunning.load()) break;

        auto lNowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        auto lLastMs = m_lLastDataTimeMilliseconds.load();
        auto lElapsedSec = (lLastMs > 0) ? (lNowMs - lLastMs) / 1000 : 0;

        // 分级超时：未收过数据 30s，数据中断 60s
        int64_t lTimeoutSec = m_bFirstDataReceived.load() ? 60 : 30;

        if (lLastMs > 0 && lElapsedSec > lTimeoutSec) {
            NETSDK_LOG_MESSAGE_ERROR("[DIAG-ALARM] User-%p [HEALTH] NO DATA for %llds (threshold=%llds, "
                          "hadData=%d). Connection is STUCK in recv(). "
                          "Requesting AlarmListen reconnect with the current session.",
                          m_hUser, (long long)lElapsedSec, (long long)lTimeoutSec,
                          (int)m_bFirstDataReceived.load());

            // 仅中断当前 AlarmListen。AlarmLoop 的外层循环会使用同一 m_strSessionId
            // 重建长连接；无数据不等于登录 session 已失效，不能触发 Basic/Login。
            {
                /* 异步中断，理由同 Stop()：监控线程自身不能被阻塞的 stop() 拖死 */
                std::shared_ptr<httplib::Client> pClientToStop;
                {
                    std::unique_lock<std::timed_mutex> lk(m_stClientMutex, std::defer_lock);
                    if (lk.try_lock_for(std::chrono::milliseconds(200)))
                    {
                        pClientToStop = m_pClient;
                    }
                }
                if (pClientToStop)
                {
                    std::thread([pClientToStop]() { pClientToStop->stop(); }).detach();
                }
            }

            // 防止当前 Get() 尚未退出时每个监控周期重复触发恢复。
            // 若 stop() 生效，AlarmLoop 很快会进入下一轮连接并刷新该时间戳。
            m_lLastDataTimeMilliseconds.store(lNowMs);
        }
    }
    m_bHealthMonitorExited = true;
    /* 通知 Stop()：健康监控线程已退出，可直接 join */
    m_cvExit.notify_all();
    NETSDK_LOG_MESSAGE_INFO("[DIAG-ALARM] User-%p HealthMonitor EXIT", m_hUser);
}
