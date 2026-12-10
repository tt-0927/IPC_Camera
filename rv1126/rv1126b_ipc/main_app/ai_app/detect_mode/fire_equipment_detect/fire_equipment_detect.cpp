/**
 * @file fire_equipment_detect.cpp
 * @author xushou (xushou@kfb.cn)
 * @date 2025-11-12
 *
 * @brief 消防设施异常检测
 */
#include "fire_equipment_detect.hpp"
#include "algo_stream_deal.h"
#include "StatisticsTimer.hpp"
#include "SaveImage.hpp"

/* 数据队列 */
#define QUEUE_MAX (2)

CFireEquipmentDetect::CFireEquipmentDetect()
    : m_dateQueue(QUEUE_MAX)
{
    m_bRunning.store(true);
    m_thread = std::thread(&CFireEquipmentDetect::run, this);
}

CFireEquipmentDetect::~CFireEquipmentDetect()
{
    m_bRunning.store(false);
    m_condition.notify_all();
    MediaData_S stMediaData;
    m_dateQueue.pushOrReplace(stMediaData);
    if (m_thread.joinable())
    {
        m_thread.join();
    }
    m_alarmStateMachine.endAlarmImmediately(Event::Type::FIRE_EQUIPMENT_ABNORMAL);
    unInit();
}

void CFireEquipmentDetect::resetAlarmRuntime()
{
    m_alarmActive = false;
    m_alarmActiveStart = {};
    m_hasAbnormalStableStart = false;
    m_abnormalStableStart = {};
    m_loggedStableSeconds = 0;
    m_freezeBgUntil = {};
}

void CFireEquipmentDetect::invalidateBackground()
{
    m_backgroundFrame.release();
    m_lastBgUpdateTime = std::chrono::steady_clock::now();
    m_freezeBgUntil = {};
}

void CFireEquipmentDetect::rebuildBackgroundFromFrame(const cv::Mat& currentFrame,
                                                     const std::chrono::steady_clock::time_point& now)
{
    m_backgroundFrame = currentFrame.clone();
    m_lastBgUpdateTime = now;
    m_freezeBgUntil = {};
}

static void FireEquipmentPrintArea(const std::vector<::Event::Point_S>& area)
{
    std::cout << "当前区域包含 " << area.size() << " 个点：" << std::endl;
    for (size_t pointIdx = 0; pointIdx < area.size(); ++pointIdx) {
        const ::Event::Point_S& point = area[pointIdx];
        std::cout << "  点 " << pointIdx << "：(nX=" << point.nX << ", nY=" << point.nY << ")" << std::endl;
    }
    std::cout << "-------------------------" << std::endl;
}

void CFireEquipmentDetect::recvMediaData(MediaData_S stMediaData)
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_stAlgoFireEquipmentCfg.bEnable)
        {
            dlog_debug("ai_app: 消防设施异常检测-开关未启用");
            return;
        }
    }
    if (m_RecvManager.handleEvent(stMediaData.stMediaParam.nChannel))
    {
        if (m_dateQueue.size() >= QUEUE_MAX)
        {
            dlog_error("消防设施异常检测-数据队列满了 [%d]", m_dateQueue.size());
        }
        m_dateQueue.pushOrReplace(stMediaData);
    }
}

void CFireEquipmentDetect::setAlgoEnCfg(const Event::AlgorithmConfig &stAlgoConfig)
{
    const bool bEnableNew = stAlgoConfig.nEnFireEquipmentAbnormal != 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stAlgoFireEquipmentCfg.bEnable = stAlgoConfig.nEnFireEquipmentAbnormal;

        m_bRuleValid = false;
        m_stRuleInfo = Event::RuleInfo();
        m_alarmStateMachine.endAlarmImmediately(Event::Type::FIRE_EQUIPMENT_ABNORMAL);
        if (bEnableNew)
        {
            m_alarmStateMachine.reset();
        }
        resetAlarmRuntime();
        invalidateBackground();
    }

    /* setAlgoParamCfg 内部加锁，必须先释放 m_mutex，避免同线程重复加锁死锁 */
    if (bEnableNew)
    {
        Alarm::FireEquipmentAbnormalDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }
}

void CFireEquipmentDetect::setAlgoParamCfg(const Alarm::FireEquipmentAbnormalDetection_S &stAlgoCfg,
                                            Event::Type_E enType)
{
    std::lock_guard<std::mutex> lock(m_mutex);

    dlog_debug("ai_app: 设置消防设施异常检测参数");
    m_stAlgoFireEquipmentCfg = stAlgoCfg;
    m_lastBgUpdateTime -= std::chrono::seconds(10);

    /* 灵敏度[1,100] 反向线性映射到阈值系数：灵敏度越高门槛越低(对应旧版 3~12 量级) */
    int nSensitivity = std::clamp(static_cast<int>(m_stAlgoFireEquipmentCfg.stRule.nSensitivity), 1, 100);
    /* 灵敏度 1 -> 12.0，灵敏度 100 -> 3.0，中间线性插值(修复原先整数除法的档位跳变) */
    m_fSensiThrd = 12.0f - (nSensitivity - 1) * (12.0f - 3.0f) / (100 - 1);
    dlog_debug("ai_app: 消防设施异常检测 灵敏度[%d] -> m_fSensiThrd[%.3f]", nSensitivity, m_fSensiThrd);

    convertResolutionAndEnable(m_stAlgoFireEquipmentCfg, Event::Type::FIRE_EQUIPMENT_ABNORMAL);
    /* 参数更新后必须清空旧报警周期；否则沿用旧基准会继续触发 */
    m_alarmStateMachine.endAlarmImmediately(Event::Type::FIRE_EQUIPMENT_ABNORMAL);
    resetAlarmRuntime();
    invalidateBackground();
}

void CFireEquipmentDetect::drawRulesToImage(cv::Mat& inMat)
{
    if (!m_bRuleValid)
    {
        return;
    }
    for (const auto& area : m_stRuleInfo.areas)
    {
        std::vector<cv::Point> polygon;
        for (const auto& point : area)
        {
            polygon.emplace_back(point.nX, point.nY);
        }
        cv::polylines(inMat,
                      polygon,
                      true,
                      cv::Scalar(0, 255, 0),
                      2,
                      cv::LINE_AA);
    }
}

bool CFireEquipmentDetect::init()
{
    dlog_info("消防设施异常检测算法初始化成功");
    return true;
}

bool CFireEquipmentDetect::unInit()
{
    return true;
}

void CFireEquipmentDetect::run()
{
    MediaData_S stMediaData;

    constexpr auto maxAlarmDuration = std::chrono::milliseconds(2500);

    cv::Mat currentFrame;
    cv::Mat grayPrev, grayCurrent;
    cv::Mat diff, mask;
    std::vector<cv::Point> polygon;
    double lastS1Percent = 0.0;
    double lastSTRate = 0.0;
    double lastAreaRatio = 0.0;
    bool lastRegionDominant = false;

    while (m_bRunning.load())
    {
        m_dateQueue.pop(stMediaData, -1);
        std::unique_lock<std::mutex> lock(m_mutex);
        if (!m_bRuleValid || stMediaData.nSize == 0)
        {
            continue;
        }

        CStatisticsTimer runTime("消防设施异常检测完整耗时");

        cv::Mat nv12Mat(
            stMediaData.stMediaParam.nVideoHeight * 3 / 2,
            stMediaData.stMediaParam.nVideoWidth,
            CV_8UC1,
            stMediaData.pData.get());

        cv::Mat rgbMat;
        cv::cvtColor(nv12Mat, rgbMat, cv::COLOR_YUV2BGR_NV12);
        if (1)
        {
            frameRate("消防设施异常检测-分析数据", 5);

            currentFrame = rgbMat.clone();

            if (!currentFrame.empty())
            {
                {
                    if (m_backgroundFrame.empty())
                    {
                        m_backgroundFrame = currentFrame.clone(); // 保存背景帧（第一次拍的画面）
                        continue;
                    }

                    /*转灰度图*/
                    cv::cvtColor(m_backgroundFrame, grayPrev, cv::COLOR_BGR2GRAY);
                    cv::cvtColor(currentFrame, grayCurrent, cv::COLOR_BGR2GRAY);

                    cv::absdiff(grayPrev, grayCurrent, diff);//计算两帧的差异，在diff 里：没变化的地方是黑色，变化的地方是白色

                    cv::threshold(diff, diff, 30, 255, cv::THRESH_BINARY);//二值化

                    cv::GaussianBlur(diff, diff, cv::Size(3, 3), 0.5);//高斯模糊

                    /*计算全图变化总和*/
                    double ST = cv::sum(diff)[0];

                    auto now = std::chrono::steady_clock::now();
                    auto timeSinceLastUpdate = std::chrono::duration_cast<std::chrono::seconds>(now - m_lastBgUpdateTime).count();

                    bool freezeBg = false;
                    if (m_stRuleInfo.enType == Event::Type::FIRE_EQUIPMENT_ABNORMAL && m_stAlgoFireEquipmentCfg.bEnable)
                    {
                        if (m_freezeBgUntil != std::chrono::steady_clock::time_point{} && now < m_freezeBgUntil)
                        {
                            freezeBg = true;
                        }
                    }

                    if (timeSinceLastUpdate > 10 && !freezeBg && !m_alarmActive)
                    {
                        m_backgroundFrame = currentFrame.clone();
                        m_lastBgUpdateTime = now;
                        if (access("/testPrint", F_OK) == 0) { dlog_debug("ai_app: 消防设施异常检测: 背景帧已更新"); }
                        continue;
                    }

                    {
                        double stRate = ST / (diff.rows * diff.cols * 255 + 1e-5); //检查全局场景变化（摄像头晃动/光线突变）
                        /* 报警期间保持检测基准，避免补光变化提前结束事件 */
                        if (stRate > 0.30 && !m_alarmActive)
                        {
                            m_backgroundFrame = currentFrame.clone();// 更新背景
                            m_lastBgUpdateTime = now;
                            m_freezeBgUntil = {};
                            m_hasAbnormalStableStart = false;
                            m_abnormalStableStart = {};
                            m_loggedStableSeconds = 0;
                            if (access("/testPrint", F_OK) == 0) { dlog_debug("ai_app: 消防设施异常检测: 全局场景变化,更新背景"); }
                            continue;
                        }
                    }

                    bool bFrameAbnormal = false;
                    for (const auto& area : m_stRuleInfo.areas)
                    {
                        if (access("/testPrint", F_OK) == 0)
                        {
                            dlog_debug("==============打印当前区域=================");
                            FireEquipmentPrintArea(area);
                            drawRulesToImage(currentFrame);
                            Modules_NS::saveImage(currentFrame, "/mnt/fire_equipment_test");
                        }

                        polygon.clear();
                        for (const auto& point : area)
                        {
                            polygon.emplace_back(point.nX, point.nY);
                        }

                        if (mask.size() != diff.size() || mask.type() != CV_8U)
                        {
                            mask.create(diff.size(), CV_8U);
                        }
                        mask.setTo(0);
                        cv::fillPoly(mask, polygon, cv::Scalar(255));

                        /* bitwise_and 不会清零 mask 外的旧数据，复用缓冲会把上一帧/旧区域的差异永久累加进 S1，导致重建背景后仍误判；mean(diff, mask) 只统计当前帧 ROI 内像素 */
                        const double roiMean = cv::mean(diff, mask)[0];

                        double ST_rate = ST / (diff.rows * diff.cols * 255 + 1e-5);
                        double S1_rate = roiMean / 255.0;

                        float fObjDiffThrd = (ST_rate > 0.001) ? static_cast<float>((S1_rate / (ST_rate + 1e-5))) : 0.0f;
                        float areaRatio = cv::countNonZero(mask) / (float)(diff.rows * diff.cols);

                        if (m_stRuleInfo.enType == Event::Type::FIRE_EQUIPMENT_ABNORMAL && m_stAlgoFireEquipmentCfg.bEnable)
                        {
                            /* 区域内变化像素占比(%) */
                            double s1Percent = S1_rate * 100.0;
                            /* 灵敏度映射出的变化阈值(%)：灵敏度越高阈值越小，越容易触发(范围3~12) */
                            float fChangeThrd = std::clamp(m_fSensiThrd, 3.0f, 12.0f);

                            bool bRegionDominant = (ST_rate <= 0.001)
                                ? (s1Percent > fChangeThrd)
                                : (fObjDiffThrd >= 0.45f);

                            bool bRegionAbnormal;
                            if (areaRatio < 0.5f)
                            {
                                bRegionAbnormal = (s1Percent > fChangeThrd)
                                               && bRegionDominant
                                               && ((S1_rate - ST_rate) > 0.01);
                            }
                            else
                            {
                                bRegionAbnormal = (s1Percent > fChangeThrd)
                                               && bRegionDominant
                                               && (ST_rate < 0.25);
                            }

                            if (bRegionAbnormal)
                            {
                                bFrameAbnormal = true;
                                lastS1Percent = s1Percent;
                                lastSTRate = ST_rate;
                                lastAreaRatio = areaRatio;
                                lastRegionDominant = bRegionDominant;
                                /* 异常期间冻结背景 30s(每帧续期)，防止异常状态被背景吸收 */
                                m_freezeBgUntil = now + std::chrono::seconds(30);
                            }
                        }
                    }

                    bool bFrameAlarm = false;
                    if (bFrameAbnormal)
                    {
                        if (!m_hasAbnormalStableStart)
                        {
                            m_abnormalStableStart = now;
                            m_hasAbnormalStableStart = true;
                        }
                        const auto stableDuration = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_abnormalStableStart).count();
                        const int stableSeconds = static_cast<int>(stableDuration / 1000);
                        if (stableSeconds > m_loggedStableSeconds)
                        {
                            dlog_info("ai_app: 消防设施异常持续%ds, S1[%.2f%%], ST[%.4f%%], area[%.2f%%], dominant[%d]",
                                      stableSeconds,
                                      lastS1Percent,
                                      lastSTRate * 100.0,
                                      lastAreaRatio * 100.0,
                                      static_cast<int>(lastRegionDominant));
                            m_loggedStableSeconds = stableSeconds;
                        }
                        bFrameAlarm = stableDuration >= m_nLeaveTimeThrd;
                    }
                    else
                    {
                        m_hasAbnormalStableStart = false;
                        m_abnormalStableStart = {};
                        m_loggedStableSeconds = 0;
                    }

                    /* 异常恢复后必须把 false 交给状态机，不能在这里用 alarmActive 锁存。 */
#ifdef ENABLE_TVSDK_SRC
                    {
                        const bool bWasAlarmActive = m_alarmActive;
                        const bool bAlarmTimeout = m_alarmActive && m_alarmActiveStart != std::chrono::steady_clock::time_point{} &&
                            (now - m_alarmActiveStart) >= maxAlarmDuration;
                        EventTriggerContext_S stCtx;
                        stCtx.enEventType = Event::Type::FIRE_EQUIPMENT_ABNORMAL;
                        stCtx.nChnId = stMediaData.stMediaParam.nChannel;
                        stCtx.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch()).count();
                        /* 区域变化类无目标框 仅带整帧大图 */
                        if (!bAlarmTimeout && bFrameAlarm && !currentFrame.empty())
                        {
                            const bool bEncoded = encode_mat_to_tvsdk_image(currentFrame, stCtx.stPanoramaImage, JPEG_QUALITY_PANORAMA, false);
                            dlog_info("消防设施异常报警帧上下文图片编码: result[%d], size[%u]",
                                      static_cast<int>(bEncoded),
                                      static_cast<unsigned int>(stCtx.stPanoramaImage.vecJpeg.size()));
                        }
                        if (bAlarmTimeout)
                        {
                            m_alarmStateMachine.endAlarmImmediately(stCtx);
                            m_alarmActive = false;
                            dlog_info("ai_app: 消防设施异常事件持续超时(%lldms), 强制结束",
                                      static_cast<long long>(
                                          std::chrono::duration_cast<std::chrono::milliseconds>(
                                              now - m_alarmActiveStart).count()));
                        }
                        else
                        {
                            m_alarmActive = m_alarmStateMachine.handleAlarmState(bFrameAlarm, stCtx);
                        }

                        if (bWasAlarmActive && !m_alarmActive)
                        {
                            /* 事件结束时以当前帧重建基准，避免静态变化在冷却后重复触发 */
                            resetAlarmRuntime();
                            rebuildBackgroundFromFrame(currentFrame, now);
                            if (access("/testPrint", F_OK) == 0)
                            {
                                dlog_debug("ai_app: 消防设施异常事件结束,更新检测基准");
                            }
                        }
                        else if (!bWasAlarmActive && m_alarmActive)
                        {
                            m_alarmActiveStart = now;
                        }
                    }
#else
                    {
                        const bool bWasAlarmActive = m_alarmActive;     //记录这一帧处理前报警是否出于激活状态
                        const bool bAlarmTimeout = m_alarmActive && m_alarmActiveStart != std::chrono::steady_clock::time_point{} &&
                            (now - m_alarmActiveStart) >= maxAlarmDuration;     //判断持续时间是否超时：已激活、必须已经被设置过

                        if (bAlarmTimeout)
                        {
                            m_alarmStateMachine.endAlarmImmediately(Event::Type::FIRE_EQUIPMENT_ABNORMAL);
                            m_alarmActive = false;
                        }
                        else
                        {
                            m_alarmActive = m_alarmStateMachine.handleAlarmState(bFrameAlarm, Event::Type::FIRE_EQUIPMENT_ABNORMAL);
                        }

                        if (bWasAlarmActive && !m_alarmActive)
                        {
                            resetAlarmRuntime();
                            rebuildBackgroundFromFrame(currentFrame, now);
                        }
                        else if (!bWasAlarmActive && m_alarmActive)
                        {
                            m_alarmActiveStart = now;
                        }
                    }
#endif
                }
            }
            else
            {
                dlog_error("ai_app: 图片数据为空");
            }
        }
        else
        {
            dlog_error("ai_app: 消防设施异常检测-获取虚拟地址失败");
        }
    }
}

template<typename T>
void CFireEquipmentDetect::convertResolutionAndEnable(T &stConfig, Event::Type enType)
{
    m_bRuleValid = false;
    m_stRuleInfo = Event::RuleInfo();

    auto &rule = stConfig.stRule;
    Event::RuleInfo stRule;
    std::vector<::Event::Point_S> area;

    if (!rule.stRegion.IsValid())
    {
        dlog_debug("当前多边形区域无效");
        stConfig.bEnable = false;
        return;
    }

    bool bVaildPoint = false;
    for (int i = 0; i < 4; ++i)
    {
        const auto& point = rule.stRegion.aPoint[i];
        if (point.fX != 0 || point.fY != 0)
        {
            bVaildPoint = true;
            dlog_debug("当前多边形区域有效");
            break;
        }
    }
    if (!bVaildPoint)
    {
        dlog_debug("当前多边形区域无效");
        stConfig.bEnable = false;
        return;
    }

    stRule.bEnable = true;
    rule.stRegion.ConvertResolution(PIXEL_WIDTH_1920, PIXEL_HEIGHT_1080, m_nWidth, m_nHeight);

    stRule.enType = enType;
    stRule.nSensitivity = rule.nSensitivity;
    dlog_debug("ai_app:  当前规则获取到 灵敏度[%d] ", rule.nSensitivity);
    for (auto &pos : rule.stRegion.aPoint)
    {
        ::Event::Point_S stPoint;
        stPoint.nX = pos.fX;
        stPoint.nY = pos.fY;
        area.push_back(stPoint);
    }
    stRule.areas.push_back(area);

    m_stRuleInfo = stRule;
    m_bRuleValid = true;
    stConfig.bEnable = true;
}
