/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/detect_mode/fire_person_algo_detect/fire_person_algo_detect.cpp
 * @Date         : 2026-10-14
 * @Description  : 烟火识别、明火检测业务实现
 */

#include "fire_person_algo_detect.hpp"
#include "algo_stream_deal.h"
#include "StatisticsTimer.hpp"
#include <unistd.h> /* access */

/* 数据队列 */
#define QUEUE_MAX (2)

CFirePersonAlgoDetect::CFirePersonAlgoDetect()
    : m_dateQueue(QUEUE_MAX)
{
    m_bRunning.store(true);
    m_thread = std::thread(&CFirePersonAlgoDetect::run, this);
}

CFirePersonAlgoDetect::~CFirePersonAlgoDetect()
{
    /* 通知线程停止 */
    m_bRunning.store(false);
    m_condition.notify_all();
    MediaData_S stMediaData;
    m_dateQueue.pushOrReplace(stMediaData);
    if (m_thread.joinable())
    {
        m_thread.join();
    }
    unInit();
}

/* 接受媒体数据 */
void CFirePersonAlgoDetect::recvMediaData(MediaData_S stMediaData)
{
    if (!m_stAlgoSmokeFireCfg.bEnable && !m_stAlgoOpenFlameCfg.bEnable &&
        !m_openFlameLeaveProcessor.isEnabled())
    {
        dlog_debug("ai_app: 烟火识别-开关未启用");
        return;
    }

    m_nChannelId = stMediaData.stMediaParam.nChannel;

    if (m_RecvManager.handleEvent(m_nChannelId))
    {
        if (m_dateQueue.size() >= QUEUE_MAX)
        {
            dlog_error("烟火识别-数据队列满了 [%d]", m_dateQueue.size());
        }
        m_dateQueue.pushOrReplace(stMediaData);
    }
}

float CFirePersonAlgoDetect::sensitivityToConfidence(int sensitivity, float minConfidence, float maxConfidence)
{
    int clampedSens = std::clamp(sensitivity, 1, 100);

    float confidence = maxConfidence - (clampedSens - 1) * (maxConfidence - minConfidence) / (100 - 1);

    confidence = std::clamp(confidence, minConfidence, maxConfidence);

    return confidence;
}

int CFirePersonAlgoDetect::sensitivityToFrames(int sensitivity, int minFrames, int maxFrames)
{
    if (sensitivity <= 0)
        return maxFrames;
    if (sensitivity >= 100)
        return minFrames;

    // 线性映射
    double ratio  = (100.0 - sensitivity) / 100.0;
    int    frames = minFrames + static_cast<int>(ratio * (maxFrames - minFrames));

    return frames;
}

bool CFirePersonAlgoDetect::init()
{
    if (m_pDetector == nullptr)
    {
        m_pDetector = new CFirePersonDetector(FIRE_PERSON_DETECT_MODEL_CONFIG_PATH);
        if (m_pDetector)
        {
            if (m_pDetector->init())
            {
                dlog_debug("ai_app: 烟火识别算法初始化成功, %s", FIRE_PERSON_DETECT_MODEL_CONFIG_PATH);
                return true;
            }
            delete m_pDetector;
            m_pDetector = nullptr;
            dlog_error("ai_app: 烟火识别算法初始化失败");
        }
    }
    return false;
}

bool CFirePersonAlgoDetect::unInit()
{
    if (m_pDetector != nullptr)
    {
        m_pDetector->unInit();
        delete m_pDetector;
        m_pDetector = nullptr;
    }

    return true;
}

/**
 * @brief 更新算法配置参数
 * @param stAlgoConfig
 */
void CFirePersonAlgoDetect::setAlgoEnCfg(const Event::AlgorithmConfig &stAlgoConfig)
{
    m_stAlgoSmokeFireCfg.bEnable = stAlgoConfig.nEnSmokeFire;
    m_stAlgoOpenFlameCfg.bEnable = stAlgoConfig.nEnOpenFlame;
    m_openFlameLeaveProcessor.setEnabled(stAlgoConfig.nEnOpenFlameLeave);

    if (m_stAlgoSmokeFireCfg.bEnable)
    {
        Alarm::SmokeFireDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (m_stAlgoOpenFlameCfg.bEnable)
    {
        Alarm::OpenFlameDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (stAlgoConfig.nEnOpenFlameLeave)
    {
        Alarm::OpenFlameLeaveDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    return;
}

void CFirePersonAlgoDetect::setAlgoParamCfg(const Alarm::SmokeFireDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app: 设置烟火识别检测参数");
    m_stAlgoSmokeFireCfg = stAlgoCfg;
}

void CFirePersonAlgoDetect::setAlgoParamCfg(const Alarm::OpenFlameDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app: 设置明火识别检测参数");
    m_stAlgoOpenFlameCfg = stAlgoCfg;
    return;
}

void CFirePersonAlgoDetect::setAlgoParamCfg(const Alarm::OpenFlameLeaveDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app: 设置明火离人检测参数");
    m_openFlameLeaveProcessor.setRules(stAlgoCfg);
    return;
}

void CFirePersonAlgoDetect::run()
{
    MediaData_S                   stMediaData;
    std::vector<DetectedTarget_S> vecResults;

    while (m_bRunning.load())
    {
        if (m_pDetector == nullptr)
        {
            if (!init())
            {
                dlog_error("ai_app: 烟火识别等待模型初始化");
                /* 延迟等待 1s */
                std::unique_lock<std::mutex> lock(m_mutex);
                m_condition.wait_for(lock, std::chrono::seconds(1), [this] {
                    return !m_bRunning.load();
                });
            }
            continue;
        }

        /* 阻塞获取 */
        m_dateQueue.pop(stMediaData, -1);
        if (stMediaData.nSize == 0)
        {
            /* 数据为空 */
            continue;
        }

        CStatisticsTimer runTime("烟火识别完整耗时");

        /* 送分析 */
        if (stMediaData.pData)
        {
            frameRate("烟火识别-分析数据", 5);

            cv::Mat i420Mat(
                stMediaData.stMediaParam.nVideoHeight * 3 / 2,
                stMediaData.stMediaParam.nVideoWidth,
                CV_8UC1,
                stMediaData.pData.get());

            /* rgb格式转换（全分辨率，letterbox由组件内部处理） */
            cv::Mat rgbMat;
            cv::cvtColor(i420Mat, rgbMat, cv::COLOR_YUV2RGB_NV12);

            if (!rgbMat.empty())
            {
                m_fullRgbMat = rgbMat.clone();
                if (access("/fire_person_debugImage", F_OK) == 0)
                {
                    dlog_debug("============>debugImage");
                    cv::imwrite("/opt/algo/Image/fire_person_debugImage.jpg", rgbMat);
                }

                CFirePersonDetector::InData_S stInData;
                stInData.inMat               = rgbMat;
                stInData.stParam.fBoxThreshold = -1.0f; /* 用json默认阈值 */
                stInData.stParam.fNmsThreshold  = -1.0f;

                /* 分析数据 */
                {
                    CStatisticsTimer runTime("烟火识别算法耗时");
                    if (m_pDetector->process(stInData, vecResults) == 0)
                    {
                        processDetectResult(vecResults);
                    }
                    else
                    {
                        dlog_error("ai_app: 烟火识别推理失败");
                    }
                }
            }
            else
            {
                dlog_error("ai_app: 烟火识别-图片数据为空");
            }
        }
        else
        {
            dlog_error("ai_app: 烟火识别-获取虚拟地址失败");
        }
    }
}

void CFirePersonAlgoDetect::processDetectResult(const std::vector<DetectedTarget_S> &vecResult)
{
    /* OSD 动态框（命中的烟雾/火焰框，原图坐标） */
    std::vector<Common::RectInfo_S> vstRectInfo;

    /* 烟火识别判定 */
    processSmokeFire(vecResult, vstRectInfo);

    /* 明火识别判定 */
    processOpenFlame(vecResult, vstRectInfo);

    /* 明火离人判定（多区域独立计时） */
    processOpenFlameLeave(vecResult, vstRectInfo);

    if (vstRectInfo.size())
    {
        send_detectionResult_to_osd(m_fullRgbMat.cols, m_fullRgbMat.rows, vstRectInfo);
    }

    return;
}

void CFirePersonAlgoDetect::processSmokeFire(const std::vector<DetectedTarget_S> &vecResult,
                                             std::vector<Common::RectInfo_S> &vstRectInfo)
{
    /* 未启用清零计数后不参与判定 */
    if (!m_stAlgoSmokeFireCfg.bEnable)
    {
        m_nSmokeFireFrameCount = 0;
        return;
    }

    /* 烟火识别：烟雾或火焰任一检出即计数 */
    bool  bDetectSmokeFire = false;
    float fSmokeFireConf   = sensitivityToConfidence(m_stAlgoSmokeFireCfg.stRule.nSensitivity);
    const DetectedTarget_S *pstHitTarget = nullptr; /* 首个过阈值烟火目标 */

    for (const auto &stResult : vecResult)
    {
        bool bAccepted = false;

        if (stResult.nLabel == FIRE_PERSON_CLASS_SMOKE)
        {
            if (stResult.fConfidence > fSmokeFireConf)
            {
                bDetectSmokeFire = true;
                bAccepted = true;
            }
        }
        else if (stResult.nLabel == FIRE_PERSON_CLASS_FIRE)
        {
            /* 火焰同时参与烟火与明火识别，阈值各自独立 */
            if (stResult.fConfidence > fSmokeFireConf)
            {
                bDetectSmokeFire = true;
                bAccepted = true;
            }
        }

        if (bAccepted)
        {
            if (pstHitTarget == nullptr)
            {
                pstHitTarget = &stResult;
            }

            Common::RectInfo_S stRectInfo;
            stRectInfo.nX1 = (int)stResult.fX1;
            stRectInfo.nY1 = (int)stResult.fY1;
            stRectInfo.nX2 = (int)stResult.fX2;
            stRectInfo.nY2 = (int)stResult.fY2;
            vstRectInfo.push_back(stRectInfo);
        }
    }

    /* 连续帧判定：检出累加，漏检清零 */
    if (bDetectSmokeFire)
    {
        m_nSmokeFireFrameCount++;
    }
    else
    {
        m_nSmokeFireFrameCount = 0;
    }

    bool bSmokeFireAlarm = m_nSmokeFireFrameCount >= sensitivityToFrames(m_stAlgoSmokeFireCfg.stRule.nSensitivity);

    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
    EventTriggerContext_S stContext;
    stContext.enEventType = Event::Type_E::SMOKE_FIRE;
    stContext.nChnId      = m_nChannelId;
    stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::system_clock::now().time_since_epoch())
                                .count();
    /* 报警帧携带目标框与大小图 烟火目标非人车类型保持未知 */
    if (bSmokeFireAlarm && !m_fullRgbMat.empty())
    {
        if (pstHitTarget != nullptr)
        {
            stContext.fConfidence = pstHitTarget->fConfidence;
            stContext.nLeft   = (int)pstHitTarget->fX1;
            stContext.nTop    = (int)pstHitTarget->fY1;
            stContext.nRight  = (int)pstHitTarget->fX2;
            stContext.nBottom = (int)pstHitTarget->fY2;

            const int nX1 = std::max(0, stContext.nLeft);
            const int nY1 = std::max(0, stContext.nTop);
            const int nX2 = std::min(m_fullRgbMat.cols, stContext.nRight);
            const int nY2 = std::min(m_fullRgbMat.rows, stContext.nBottom);
            if (nX2 > nX1 && nY2 > nY1)
            {
                cv::Mat targetMat = m_fullRgbMat(cv::Rect(nX1, nY1, nX2 - nX1, nY2 - nY1)).clone();
                encode_mat_to_tvsdk_image(targetMat, stContext.stTargetImage, JPEG_QUALITY_TARGET);
            }
        }

        encode_mat_to_tvsdk_image(m_fullRgbMat, stContext.stPanoramaImage, JPEG_QUALITY_PANORAMA);
    }
    m_SmokeFireStateMachine.handleAlarmState(bSmokeFireAlarm, stContext);
#else
    m_SmokeFireStateMachine.handleAlarmState(bSmokeFireAlarm, Event::Type_E::SMOKE_FIRE);
#endif
}

void CFirePersonAlgoDetect::processOpenFlame(const std::vector<DetectedTarget_S> &vecResult,
                                             std::vector<Common::RectInfo_S> &vstRectInfo)
{
    /* 未启用清零计数后不参与判定 */
    if (!m_stAlgoOpenFlameCfg.bEnable)
    {
        m_nFireFrameCount = 0;
        return;
    }

    /* 明火识别：仅火焰 */
    bool  bDetectFire    = false;
    float fOpenFlameConf = sensitivityToConfidence(m_stAlgoOpenFlameCfg.stRule.nSensitivity);
    const DetectedTarget_S *pstHitTarget = nullptr; /* 首个过阈值火焰目标 */

    for (const auto &stResult : vecResult)
    {
        if (stResult.nLabel == FIRE_PERSON_CLASS_FIRE && stResult.fConfidence > fOpenFlameConf)
        {
            bDetectFire = true;
            if (pstHitTarget == nullptr)
            {
                pstHitTarget = &stResult;
            }

            Common::RectInfo_S stRectInfo;
            stRectInfo.nX1 = (int)stResult.fX1;
            stRectInfo.nY1 = (int)stResult.fY1;
            stRectInfo.nX2 = (int)stResult.fX2;
            stRectInfo.nY2 = (int)stResult.fY2;
            vstRectInfo.push_back(stRectInfo);
        }
    }

    /* 连续帧判定：检出累加，漏检清零 */
    if (bDetectFire)
    {
        m_nFireFrameCount++;
    }
    else
    {
        m_nFireFrameCount = 0;
    }

    bool bFireAlarm = m_nFireFrameCount >= sensitivityToFrames(m_stAlgoOpenFlameCfg.stRule.nSensitivity);

    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
    EventTriggerContext_S stContext;
    stContext.enEventType = Event::Type_E::OPEN_FLAME;
    stContext.nChnId      = m_nChannelId;
    stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::system_clock::now().time_since_epoch())
                                .count();
    /* 报警帧携带目标框与大小图 火焰目标非人车类型保持未知 */
    if (bFireAlarm && !m_fullRgbMat.empty())
    {
        if (pstHitTarget != nullptr)
        {
            stContext.fConfidence = pstHitTarget->fConfidence;
            stContext.nLeft   = (int)pstHitTarget->fX1;
            stContext.nTop    = (int)pstHitTarget->fY1;
            stContext.nRight  = (int)pstHitTarget->fX2;
            stContext.nBottom = (int)pstHitTarget->fY2;

            const int nX1 = std::max(0, stContext.nLeft);
            const int nY1 = std::max(0, stContext.nTop);
            const int nX2 = std::min(m_fullRgbMat.cols, stContext.nRight);
            const int nY2 = std::min(m_fullRgbMat.rows, stContext.nBottom);
            if (nX2 > nX1 && nY2 > nY1)
            {
                cv::Mat targetMat = m_fullRgbMat(cv::Rect(nX1, nY1, nX2 - nX1, nY2 - nY1)).clone();
                encode_mat_to_tvsdk_image(targetMat, stContext.stTargetImage, JPEG_QUALITY_TARGET);
            }
        }

        encode_mat_to_tvsdk_image(m_fullRgbMat, stContext.stPanoramaImage, JPEG_QUALITY_PANORAMA);
    }
    m_OpenFlameStateMachine.handleAlarmState(bFireAlarm, stContext);
#else
    m_OpenFlameStateMachine.handleAlarmState(bFireAlarm, Event::Type_E::OPEN_FLAME);
#endif
}

void CFirePersonAlgoDetect::processOpenFlameLeave(const std::vector<DetectedTarget_S> &vecResult,
                                                  std::vector<Common::RectInfo_S> &vstRectInfo)
{
    if (m_fullRgbMat.empty())
    {
        return;
    }

    std::vector<OpenFlameLeaveResult_S> vecResults;
    const int64_t llTimestampMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count();
    m_openFlameLeaveProcessor.process(llTimestampMs, vecResult, vecResults);

    for (const OpenFlameLeaveResult_S &stResult : vecResults)
    {
        Common::RectInfo_S stRectInfo;
        stRectInfo.nX1 = static_cast<int>(stResult.stTarget.fX1);
        stRectInfo.nY1 = static_cast<int>(stResult.stTarget.fY1);
        stRectInfo.nX2 = static_cast<int>(stResult.stTarget.fX2);
        stRectInfo.nY2 = static_cast<int>(stResult.stTarget.fY2);
        vstRectInfo.push_back(stRectInfo);
    }

    const bool bAlarm = !vecResults.empty();
    const OpenFlameLeaveResult_S *pstDecision = bAlarm ? &vecResults.front() : nullptr;
    const DetectedTarget_S *pstHitTarget = pstDecision != nullptr ? &pstDecision->stTarget : nullptr;

#ifdef ENABLE_TVSDK_SRC
    EventTriggerContext_S stContext;
    stContext.enEventType = Event::Type_E::OPEN_FLAME_LEAVE;
    stContext.nChnId      = m_nChannelId;
    stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::system_clock::now().time_since_epoch())
                                .count();

    if (bAlarm)
    {
        std::shared_ptr<EventTvSdkPayload_S> pPayload = std::make_shared<EventTvSdkPayload_S>();
        pPayload->enType = EventTvSdkPayloadType_E::REGION_TRIGGER;
        for (const OpenFlameLeaveResult_S &stResult : vecResults)
        {
            EventTvSdkRegionItem_S stRegionItem;
            stRegionItem.nRuleId = stResult.nRegionId;
            const size_t nPointNum = std::min(static_cast<size_t>(stResult.stRegion.nPointNum),
                                              stResult.stRegion.aPoint.size());
            for (size_t nPointIdx = 0; nPointIdx < nPointNum; ++nPointIdx)
            {
                EventTvSdkRegionPoint_S stPoint;
                stPoint.fX = stResult.stRegion.aPoint[nPointIdx].fX;
                stPoint.fY = stResult.stRegion.aPoint[nPointIdx].fY;
                stRegionItem.vecPoints.push_back(stPoint);
            }
            pPayload->stRegionTrigger.vecRegions.push_back(stRegionItem);
        }
        stContext.pTvSdkPayload = pPayload;

        if (pstHitTarget != nullptr)
        {
            stContext.fConfidence = pstHitTarget->fConfidence;
            stContext.nLeft   = static_cast<int>(pstHitTarget->fX1);
            stContext.nTop    = static_cast<int>(pstHitTarget->fY1);
            stContext.nRight  = static_cast<int>(pstHitTarget->fX2);
            stContext.nBottom = static_cast<int>(pstHitTarget->fY2);

            const int nX1 = std::max(0, stContext.nLeft);
            const int nY1 = std::max(0, stContext.nTop);
            const int nX2 = std::min(m_fullRgbMat.cols, stContext.nRight);
            const int nY2 = std::min(m_fullRgbMat.rows, stContext.nBottom);
            if (nX2 > nX1 && nY2 > nY1)
            {
                cv::Mat targetMat = m_fullRgbMat(cv::Rect(nX1, nY1, nX2 - nX1, nY2 - nY1)).clone();
                encode_mat_to_tvsdk_image(targetMat, stContext.stTargetImage, JPEG_QUALITY_TARGET);
            }
        }

        encode_mat_to_tvsdk_image(m_fullRgbMat, stContext.stPanoramaImage, JPEG_QUALITY_PANORAMA);
    }
    m_OpenFlameLeaveStateMachine.handleAlarmState(bAlarm, stContext);
#else
    m_OpenFlameLeaveStateMachine.handleAlarmState(bAlarm, Event::Type_E::OPEN_FLAME_LEAVE);
#endif
}
