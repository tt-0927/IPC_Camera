/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/sub_detectors/passage_count_sub_detector.cpp
 * @Date         : 2026-12-04
 * @Description  : 行人进出计数子检测器实现（复用 PMNM 人框与 Tracker，跨线计数，人流统计上报）
 */

#include "passage_count_sub_detector.hpp"

#if CAP_AI_PEOPLE_STATISTICS

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <unistd.h>

#include "dlog.h"
#include "event_configure.h"
#include "pmnm_detect.hpp"
#include "share_data.h"
#include "video_define.h"

namespace
{
/* 轨迹超时（无人更新后保留时长） */
constexpr int64_t TRACK_TTL_MS = 5000;
/* 单目标计数冷却，防止线附近抖动和 ID 切换重复计数 */
constexpr int64_t COUNT_COOLDOWN_MS = 1000;
/* TVSDK 统计协议单次上报目标快照上限 */
constexpr size_t MAX_REPORT_TARGETS = 2;
/* 默认上报周期（秒） */
constexpr uint32_t DEFAULT_REPORT_INTERVAL_SEC = 60;
/* 线侧判定距离阈值（像素） */
constexpr float SIDE_EPSILON_PX = 0.5f;

int64_t steady_now_ms()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

int64_t system_now_ms()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::tm to_local_tm(int64_t llWallMs)
{
    const std::time_t nowSeconds = static_cast<std::time_t>(llWallMs / 1000);
    std::tm stLocalTime{};
    localtime_r(&nowSeconds, &stLocalTime);
    return stLocalTime;
}

int64_t day_key(const std::tm &stLocalTime)
{
    return static_cast<int64_t>(stLocalTime.tm_year) * 1000 + stLocalTime.tm_yday;
}

bool is_reset_time_reached(const std::tm &stLocalTime, const Common::Time_S &stResetTime)
{
    const int nNowSeconds = stLocalTime.tm_hour * 3600 + stLocalTime.tm_min * 60 + stLocalTime.tm_sec;
    const int nResetSeconds = stResetTime.nHour * 3600 + stResetTime.nMinute * 60 + stResetTime.nSecond;
    return nNowSeconds >= nResetSeconds;
}

float clamp_sensitivity(unsigned int nSensitivity)
{
    const int nSens = std::max(1, std::min(100, static_cast<int>(nSensitivity)));
    return static_cast<float>(nSens);
}
} // namespace

CPassageCountSubDetector::CPassageCountSubDetector() = default;

CPassageCountSubDetector::~CPassageCountSubDetector() = default;

void CPassageCountSubDetector::updateConfig(bool bEnable)
{
    Alarm::PeopleFlowStatistics_S stCfg;
    CEventConfigure::instance()->get_configure(stCfg);

    std::lock_guard<std::mutex> lock(m_mutex);

    m_stCfg = stCfg;

    /* 总开关或业务开关关闭：停止统计并清空运行态 */
    if (!bEnable || !stCfg.bEnable)
    {
        m_bEnable = false;
        m_mapTracks.clear();
        m_vecPendingTargets.clear();
        m_nEnterCount = 0;
        m_nLeaveCount = 0;
        m_nCurrentStay = 0;
        m_llLastReportMs = 0;
        dlog_info("PASSAGE_COUNT_SUB: 统计未启用");
        return;
    }

    /* 规则线有效性：两点不重合且非全零 */
    const Common::PosF_S &stStart = stCfg.stRuleLine.stStartPos;
    const Common::PosF_S &stEnd = stCfg.stRuleLine.stEndPos;
    const bool bLineValid = !(stStart.fX == stEnd.fX && stStart.fY == stEnd.fY) &&
                            !(stStart.fX == 0.0f && stStart.fY == 0.0f) &&
                            !(stEnd.fX == 0.0f && stEnd.fY == 0.0f);
    if (!bLineValid)
    {
        m_bEnable = false;
        m_mapTracks.clear();
        m_vecPendingTargets.clear();
        dlog_warn("PASSAGE_COUNT_SUB: 规则线无效，统计不启用");
        return;
    }

    /* 灵敏度反向映射置信度门槛：灵敏度越高门槛越低 */
    m_fConfidenceThreshold = 1.0f - clamp_sensitivity(stCfg.nSensitivity) / 100.0f;

    /* 配置更新后清空轨迹，避免旧轨迹按新线判定；统计累计保留 */
    m_mapTracks.clear();
    m_vecPendingTargets.clear();
    m_llLastReportMs = 0;

    /* 配置坐标为 1920x1080，配置时一次性转换到 AI 帧坐标 */
    buildGeometry();

    m_bEnable = true;

    dlog_info("PASSAGE_COUNT_SUB: 配置更新 方向[%d] 灵敏度[%u] 上报间隔[%u]s 区域点数[%u]",
              static_cast<int>(stCfg.stRuleLine.enDirection),
              stCfg.nSensitivity,
              stCfg.nReportInterval,
              stCfg.stDetectRegion.nPointNum);
}

void CPassageCountSubDetector::clearStatistics()
{
    std::lock_guard<std::mutex> lock(m_mutex);

    m_mapTracks.clear();
    m_vecPendingTargets.clear();
    m_nEnterCount = 0;
    m_nLeaveCount = 0;
    m_nCurrentStay = 0;
    m_llLastReportMs = 0;

    dlog_info("PASSAGE_COUNT_SUB: 统计结果已清零");
}

int CPassageCountSubDetector::process(const cv::Mat &rgbMat,
                                      const std::vector<std::vector<TrackedTarget_S>> &vecTrackedByClass,
                                      int nChannel)
{
    if (rgbMat.empty())
    {
        return 0;
    }

    const int64_t llMonoMs = steady_now_ms();
    const int64_t llWallMs = system_now_ms();

    std::lock_guard<std::mutex> lock(m_mutex);

    if (!m_bEnable)
    {
        return 0;
    }

    maybeTimedReset(llWallMs);

    /* 仅处理行人类别（外层下标即 PMNM 类别，0=人） */
    static const std::vector<TrackedTarget_S> s_vecEmpty;
    const std::vector<TrackedTarget_S> &vecPersons =
        (vecTrackedByClass.size() > static_cast<size_t>(PMNM_CLASS_PERSON)) ? vecTrackedByClass[PMNM_CLASS_PERSON] : s_vecEmpty;

    bool bForceReport = false;
    size_t nValidPerson = 0;
    const bool bVerbose = (access("/printPassageCount", F_OK) == 0);

    for (const auto &stTarget : vecPersons)
    {
        /* 无稳定跟踪 ID 或置信度不足的目标不参与计数 */
        if (stTarget.nTrackId < 0 || stTarget.fConfidence < m_fConfidenceThreshold)
        {
            if (bVerbose)
            {
                dlog_info("PASSAGE_COUNT_SUB: 跳过目标 track[%d] conf[%.2f] 阈值[%.2f]",
                          stTarget.nTrackId, stTarget.fConfidence, m_fConfidenceThreshold);
            }
            continue;
        }
        ++nValidPerson;

        /* 脚点：框底边中点，贴地更稳定 */
        const cv::Point2f stFoot((stTarget.fX1 + stTarget.fX2) * 0.5f, stTarget.fY2);
        const int nSide = sideOf(stFoot, m_stLineStart, m_stLineEnd);

        TrackState_S &stState = m_mapTracks[stTarget.nTrackId];

        /* 首帧只建立轨迹 */
        if (!stState.bHasLast)
        {
            stState.stLastFoot = stFoot;
            stState.nLastSide = nSide;
            stState.bHasLast = true;
            stState.llLastUpdateMs = llMonoMs;
            if (bVerbose)
            {
                dlog_info("PASSAGE_COUNT_SUB: 新建轨迹 track[%d] conf[%.2f] foot[%.0f,%.0f] side[%d]",
                          stTarget.nTrackId, stTarget.fConfidence, stFoot.x, stFoot.y, nSide);
            }
            continue;
        }

        /* 区域过滤：配置了有效区域时，跨线前后任一帧脚点在区域内即参与计数，
           避免脚点恰好落在门口区域边界上导致漏计 */
        bool bInsideRegion = true;
        if (!m_vecRegionPts.empty())
        {
            bInsideRegion = cv::pointPolygonTest(m_vecRegionPts, stFoot, false) >= 0 ||
                            cv::pointPolygonTest(m_vecRegionPts, stState.stLastFoot, false) >= 0;
        }

        const bool bCrossed = stState.nLastSide != 0 && nSide != 0 && stState.nLastSide != nSide &&
                              segmentsStrictlyIntersect(stState.stLastFoot, stFoot, m_stLineStart, m_stLineEnd);

        if (bVerbose)
        {
            dlog_info("PASSAGE_COUNT_SUB: 轨迹 track[%d] conf[%.2f] foot[%.0f,%.0f] side[%d->%d] 区域[%d] 跨线[%d]",
                      stTarget.nTrackId, stTarget.fConfidence, stFoot.x, stFoot.y,
                      stState.nLastSide, nSide, bInsideRegion ? 1 : 0, bCrossed ? 1 : 0);
        }

        if (bCrossed && !bInsideRegion)
        {
            dlog_debug("PASSAGE_COUNT_SUB: 跨线但脚点不在检测区域 track[%d]", stTarget.nTrackId);
        }
        if (bCrossed && bInsideRegion && llMonoMs < stState.llCooldownUntilMs)
        {
            dlog_debug("PASSAGE_COUNT_SUB: 跨线但计数冷却中 track[%d]", stTarget.nTrackId);
        }

        if (bCrossed && bInsideRegion && llMonoMs >= stState.llCooldownUntilMs)
        {
            /* A->B：上一帧在线的负侧、当前帧在正侧；B->A 反之 */
            const Alarm::CrossDirection_E enCross =
                (stState.nLastSide < 0 && nSide > 0) ? Alarm::CrossDirection_E::A_TO_B
                                                    : Alarm::CrossDirection_E::B_TO_A;

            bool bEnter = false;
            bool bLeave = false;
            switch (m_stCfg.stRuleLine.enDirection)
            {
            case Alarm::CrossDirection_E::A_TO_B:
                bEnter = (enCross == Alarm::CrossDirection_E::A_TO_B);
                break;
            case Alarm::CrossDirection_E::B_TO_A:
                bEnter = (enCross == Alarm::CrossDirection_E::B_TO_A);
                break;
            case Alarm::CrossDirection_E::BOTH_WAYS:
                bEnter = (enCross == Alarm::CrossDirection_E::A_TO_B);
                bLeave = (enCross == Alarm::CrossDirection_E::B_TO_A);
                break;
            default:
                break;
            }

            if (bEnter || bLeave)
            {
                if (bEnter)
                {
                    ++m_nEnterCount;
                }
                else
                {
                    ++m_nLeaveCount;
                }
                m_nCurrentStay = (m_nEnterCount >= m_nLeaveCount) ? (m_nEnterCount - m_nLeaveCount) : 0;

                PendingTarget_S stPending;
                stPending.nTrackId = stTarget.nTrackId;
                stPending.bEnter = bEnter;
                stPending.nDirection = static_cast<int>(enCross);
                stPending.stRect = cv::Rect2f(stTarget.fX1, stTarget.fY1,
                                              stTarget.fX2 - stTarget.fX1, stTarget.fY2 - stTarget.fY1);
                stPending.llTimestampMs = llWallMs;
                m_vecPendingTargets.emplace_back(stPending);

                stState.llCooldownUntilMs = llMonoMs + COUNT_COOLDOWN_MS;
                bForceReport = true;

                dlog_info("PASSAGE_COUNT_SUB: 越线%s 通道[%d] track[%d] 方向[%d] 累计进入[%u] 离开[%u] 滞留[%u]",
                          bEnter ? "进入" : "离开", nChannel, stTarget.nTrackId,
                          static_cast<int>(enCross), m_nEnterCount, m_nLeaveCount, m_nCurrentStay);
            }
        }

        stState.stLastFoot = stFoot;
        stState.nLastSide = nSide;
        stState.llLastUpdateMs = llMonoMs;
    }

    cleanupExpiredTracks(llMonoMs);

    /* 帧诊断：确认检测/跟踪结果是否进入计数子检测器 */
    if (bVerbose || m_llLastDiagMs == 0 || llMonoMs - m_llLastDiagMs >= 5000)
    {
        m_llLastDiagMs = llMonoMs;
        dlog_info("PASSAGE_COUNT_SUB: 帧诊断 人[%zu] 有效[%zu] 轨迹[%zu] 进入[%u] 离开[%u]",
                  vecPersons.size(), nValidPerson, m_mapTracks.size(), m_nEnterCount, m_nLeaveCount);
    }

    emitReport(nChannel, llWallMs, bForceReport);

    return 0;
}

void CPassageCountSubDetector::buildGeometry()
{
    m_stLineStart = cv::Point2f();
    m_stLineEnd = cv::Point2f();
    m_vecRegionPts.clear();

    /* 规则线：1920x1080 配置坐标转换到 AI 帧坐标 */
    Common::PosF_S stStartPos = m_stCfg.stRuleLine.stStartPos;
    Common::PosF_S stEndPos = m_stCfg.stRuleLine.stEndPos;
    if (!stStartPos.ConvertResolution(PIXEL_WIDTH_1920, PIXEL_HEIGHT_1080, PIXEL_WIDTH_AI, PIXEL_HEIGHT_AI) ||
        !stEndPos.ConvertResolution(PIXEL_WIDTH_1920, PIXEL_HEIGHT_1080, PIXEL_WIDTH_AI, PIXEL_HEIGHT_AI))
    {
        dlog_warn("PASSAGE_COUNT_SUB: 规则线坐标转换失败");
        return;
    }
    m_stLineStart = cv::Point2f(stStartPos.fX, stStartPos.fY);
    m_stLineEnd = cv::Point2f(stEndPos.fX, stEndPos.fY);

    /* 检测区域：同样转换到 AI 帧坐标 */
    Alarm::Region_S stRegion = m_stCfg.stDetectRegion;
    if (stRegion.IsValid() && stRegion.nPointNum >= 3 &&
        stRegion.ConvertResolution(PIXEL_WIDTH_1920, PIXEL_HEIGHT_1080, PIXEL_WIDTH_AI, PIXEL_HEIGHT_AI))
    {
        const size_t nCount = std::min(static_cast<size_t>(stRegion.nPointNum), stRegion.aPoint.size());
        m_vecRegionPts.reserve(nCount);
        for (size_t i = 0; i < nCount; ++i)
        {
            m_vecRegionPts.emplace_back(stRegion.aPoint[i].fX, stRegion.aPoint[i].fY);
        }
    }

    dlog_info("PASSAGE_COUNT_SUB: 几何构建 帧[%dx%d] 线[(%.1f,%.1f)->(%.1f,%.1f)] 区域点数[%zu]",
              PIXEL_WIDTH_AI, PIXEL_HEIGHT_AI,
              m_stLineStart.x, m_stLineStart.y, m_stLineEnd.x, m_stLineEnd.y,
              m_vecRegionPts.size());
}

void CPassageCountSubDetector::cleanupExpiredTracks(int64_t llMonoMs)
{
    for (auto it = m_mapTracks.begin(); it != m_mapTracks.end();)
    {
        if (llMonoMs - it->second.llLastUpdateMs > TRACK_TTL_MS)
        {
            it = m_mapTracks.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

void CPassageCountSubDetector::maybeTimedReset(int64_t llWallMs)
{
    if (!m_stCfg.stTimedReset.bEnable)
    {
        return;
    }

    const std::tm stLocalTime = to_local_tm(llWallMs);
    const int64_t llDayKey = day_key(stLocalTime);
    if (m_llLastResetDay == llDayKey || !is_reset_time_reached(stLocalTime, m_stCfg.stTimedReset.stExecuteTime))
    {
        return;
    }

    m_nEnterCount = 0;
    m_nLeaveCount = 0;
    m_nCurrentStay = 0;
    m_vecPendingTargets.clear();
    m_llLastReportMs = 0;
    m_llLastResetDay = llDayKey;

    dlog_info("PASSAGE_COUNT_SUB: 定时清零完成 day_key[%lld]", static_cast<long long>(llDayKey));
}

void CPassageCountSubDetector::emitReport(int nChannel, int64_t llWallMs, bool bForce)
{
    const uint32_t nIntervalSec =
        (m_stCfg.nReportInterval > 0U) ? m_stCfg.nReportInterval : DEFAULT_REPORT_INTERVAL_SEC;
    const int64_t llIntervalMs = static_cast<int64_t>(nIntervalSec) * 1000;

    /* 首帧只建立计时基线 */
    if (m_llLastReportMs <= 0)
    {
        m_llLastReportMs = llWallMs;
        if (!bForce)
        {
            return;
        }
    }

    const bool bPeriodic = (llWallMs - m_llLastReportMs) >= llIntervalMs;
    if (!bForce && !bPeriodic)
    {
        return;
    }

    EventStatistics_NS::Report_S stReport;
    stReport.enStatisticsType = EventStatistics_NS::StatisticsType_E::PEOPLE_FLOW;
    stReport.enEventType = Event::Type_E::PEOPLE_FLOW_STATISTICS;
    stReport.enAlarmEventType = Event::Type_E::PEOPLE_FLOW_STATISTICS;
    stReport.nChnId = nChannel;
    stReport.nRuleId = 0;
    stReport.llFrameTimestampMs = llWallMs;
    stReport.nReportSeq = ++m_nReportSeq;
    stReport.nEnterCount = m_nEnterCount;
    stReport.nLeaveCount = m_nLeaveCount;
    stReport.nTotalCount = m_nEnterCount + m_nLeaveCount;
    stReport.nCurrentPeopleCount = m_nCurrentStay;

    const size_t nTargetCount = std::min(m_vecPendingTargets.size(), MAX_REPORT_TARGETS);
    stReport.vecTargets.reserve(nTargetCount);
    for (size_t i = 0; i < nTargetCount; ++i)
    {
        const PendingTarget_S &stPending = m_vecPendingTargets[i];

        EventStatistics_NS::TargetSnapshot_S stSnapshot;
        stSnapshot.nTrackId = stPending.nTrackId;
        stSnapshot.nRuleId = 0;
        stSnapshot.enSnapshotType = stPending.bEnter ? EventStatistics_NS::SnapshotType_E::ENTER
                                                     : EventStatistics_NS::SnapshotType_E::LEAVE;
        stSnapshot.stRect.nX1 = static_cast<int>(stPending.stRect.x);
        stSnapshot.stRect.nY1 = static_cast<int>(stPending.stRect.y);
        stSnapshot.stRect.nX2 = static_cast<int>(stPending.stRect.x + stPending.stRect.width);
        stSnapshot.stRect.nY2 = static_cast<int>(stPending.stRect.y + stPending.stRect.height);
        stSnapshot.llTimestampMs = stPending.llTimestampMs;
        stSnapshot.nDirection = stPending.nDirection;
        stReport.vecTargets.emplace_back(stSnapshot);
    }

    m_reporter.report(stReport);

    m_llLastReportMs = llWallMs;
    m_vecPendingTargets.clear();

    dlog_info("PASSAGE_COUNT_SUB: 统计上报 通道[%d] seq[%u] 进入[%u] 离开[%u] 总计[%u] 滞留[%u] 目标数[%zu] 强制[%d]",
              nChannel, stReport.nReportSeq, stReport.nEnterCount, stReport.nLeaveCount,
              stReport.nTotalCount, stReport.nCurrentPeopleCount, stReport.vecTargets.size(),
              bForce ? 1 : 0);
}

float CPassageCountSubDetector::crossValue(const cv::Point2f &stA, const cv::Point2f &stB, const cv::Point2f &stP)
{    return (stB.x - stA.x) * (stP.y - stA.y) - (stB.y - stA.y) * (stP.x - stA.x);

}

int CPassageCountSubDetector::sideOf(const cv::Point2f &stP, const cv::Point2f &stA, const cv::Point2f &stB)
{
    const cv::Point2f stDir = stB - stA;
    const float fLength = std::sqrt(stDir.x * stDir.x + stDir.y * stDir.y);
    if (fLength <= 1e-3f)
    {
        return 0;
    }

    /* 叉积除以线长得到点到线的有符号像素距离 */
    const float fDistance = crossValue(stA, stB, stP) / fLength;
    if (fDistance > SIDE_EPSILON_PX)
    {
        return 1;
    }
    if (fDistance < -SIDE_EPSILON_PX)
    {
        return -1;
    }
    return 0;
}

bool CPassageCountSubDetector::segmentsStrictlyIntersect(const cv::Point2f &p1, const cv::Point2f &p2,
                                                         const cv::Point2f &p3, const cv::Point2f &p4)
{
    /* 包围盒快速排除 */
    if (std::max(p1.x, p2.x) < std::min(p3.x, p4.x) || std::max(p3.x, p4.x) < std::min(p1.x, p2.x) ||
        std::max(p1.y, p2.y) < std::min(p3.y, p4.y) || std::max(p3.y, p4.y) < std::min(p1.y, p2.y))
    {
        return false;
    }

    const float d1 = crossValue(p3, p4, p1);
    const float d2 = crossValue(p3, p4, p2);
    const float d3 = crossValue(p1, p2, p3);
    const float d4 = crossValue(p1, p2, p4);

    /* 仅严格跨越（端点恰在线上不算），与 side epsilon 口径一致 */
    return ((d1 > 0.0f && d2 < 0.0f) || (d1 < 0.0f && d2 > 0.0f)) &&
           ((d3 > 0.0f && d4 < 0.0f) || (d3 < 0.0f && d4 > 0.0f));
}

#endif // CAP_AI_PEOPLE_STATISTICS
