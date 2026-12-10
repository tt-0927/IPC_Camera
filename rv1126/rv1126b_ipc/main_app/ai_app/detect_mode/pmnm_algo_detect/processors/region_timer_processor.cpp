/**
 * @FilePath     : RV1126b/rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/processors/region_timer_processor.cpp
 * @Date         : 2026-11-9
 * @Description  : 区域计时处理器实现（多类别目标区域内持续停留判定）
 */
#include "region_timer_processor.hpp"

#include <algorithm>
#include <set>

/* 与 Group2 一致：灵敏度越高，置信度门槛越低 */
#define SENS_CONFIDENCE_MAX (0.9f)
#define SENS_CONFIDENCE_MIN (0.1f)

/* 目标消失后的状态保留时长；保留期间不参与触发，再次出现需重新计时 */
#define TARGET_ABSENCE_TIMEOUT_MS (3000)

CRegionTimerProcessor::CRegionTimerProcessor(Event::Type enEventType)
    : m_enEventType(enEventType)
{
}

CRegionTimerProcessor::~CRegionTimerProcessor()
{
}

void CRegionTimerProcessor::setRules(const std::vector<RegionTimerRule_S> &vecRules)
{
    std::vector<RegionTimerRule_S> vecNewRules = vecRules;
    for (size_t i = 0; i < vecNewRules.size(); ++i)
    {
        if (vecNewRules[i].nRuleId < 0)
        {
            vecNewRules[i].nRuleId = static_cast<int>(i);
        }
    }

    std::lock_guard<std::mutex> lock(m_mutexRules);
    m_vecRules = vecNewRules;
}

void CRegionTimerProcessor::reset()
{
    m_mapTargets.clear();
}

float CRegionTimerProcessor::sensitivityToConfidence(unsigned int nSensitivity)
{
    int nClampedSens = std::clamp(static_cast<int>(nSensitivity), 1, 100);
    float fConfidence = SENS_CONFIDENCE_MAX -
                        (nClampedSens - 1) * (SENS_CONFIDENCE_MAX - SENS_CONFIDENCE_MIN) / (100 - 1);
    return std::clamp(fConfidence, SENS_CONFIDENCE_MIN, SENS_CONFIDENCE_MAX);
}

bool CRegionTimerProcessor::isDetectionTargetEnabled(const RegionTimerRule_S &stRule, int nClassId)
{
    return std::find(stRule.vecDetectionTargets.begin(),
                     stRule.vecDetectionTargets.end(), nClassId) != stRule.vecDetectionTargets.end();
}

/* 点是否在多边形内（射线法，点数<3 恒为外） */
bool CRegionTimerProcessor::pointInPolygon(float fX, float fY,
                                         const std::vector<cv::Point2f> &vecPolygon)
{
    if (vecPolygon.size() < 3)
    {
        return false;
    }

    bool bInside = false;
    for (size_t i = 0, j = vecPolygon.size() - 1; i < vecPolygon.size(); j = i, ++i)
    {
        const cv::Point2f &stCur = vecPolygon[i];
        const cv::Point2f &stPre = vecPolygon[j];
        if (((stCur.y > fY) != (stPre.y > fY)) &&
            (fX < (stPre.x - stCur.x) * (fY - stCur.y) / (stPre.y - stCur.y) + stCur.x))
        {
            bInside = !bInside;
        }
    }
    return bInside;
}

int CRegionTimerProcessor::process(
    int64_t nTimestampMs,
    const std::vector<std::vector<TrackedTarget_S>> &vecTrackedByClass,
    std::vector<RegionTimerTrigger_S> &vecTriggers)
{
    vecTriggers.clear();

    /* 规则快照，判定全程不持有配置锁 */
    std::vector<RegionTimerRule_S> vecRules;
    {
        std::lock_guard<std::mutex> lock(m_mutexRules);
        vecRules = m_vecRules;
    }
    if (vecRules.empty())
    {
        m_mapTargets.clear();
        return 0;
    }

    std::set<TargetKey_S> setSeenCurFrame;

    for (size_t nClassIndex = 0; nClassIndex < vecTrackedByClass.size(); ++nClassIndex)
    {
        const int nClassId = static_cast<int>(nClassIndex);
        for (const TrackedTarget_S &stTarget : vecTrackedByClass[nClassIndex])
        {
            if (stTarget.nTrackId < 0)
            {
                continue;
            }

            TargetKey_S stTargetKey;
            stTargetKey.nClassId = nClassId;
            stTargetKey.nTrackId = stTarget.nTrackId;
            setSeenCurFrame.insert(stTargetKey);

            TargetState_S &stTargetState = m_mapTargets[stTargetKey];
            stTargetState.nLastSeenMs = nTimestampMs;

            for (const RegionTimerRule_S &stRule : vecRules)
            {
                if (stRule.vecPolygon.size() < 3 ||
                    !isDetectionTargetEnabled(stRule, nClassId))
                {
                    continue;
                }

                RuleState_S &stRuleState = stTargetState.mapRuleState[stRule.nRuleId];
                const bool bConfidenceValid =
                    stTarget.fConfidence >= sensitivityToConfidence(stRule.nSensitivity);
                const bool bInRegion = pointInPolygon(
                    (stTarget.fX1 + stTarget.fX2) / 2.0f,
                    stTarget.fY2, stRule.vecPolygon);

                if (!bConfidenceValid || !bInRegion)
                {
                    /* 无效目标或离开区域，本轮区域计时重新开始 */
                    stRuleState.bInRegion = false;
                    stRuleState.nEnterMs = 0;
                    continue;
                }

                if (!stRuleState.bInRegion)
                {
                    stRuleState.bInRegion = true;
                    stRuleState.nEnterMs = nTimestampMs;
                }

                const int64_t nDurationMs = std::max<int64_t>(0, nTimestampMs - stRuleState.nEnterMs);
                const int64_t nThresholdMs = static_cast<int64_t>(stRule.nTimeThresholdSec) * 1000;
                if (nDurationMs < nThresholdMs)
                {
                    continue;
                }

                RegionTimerTrigger_S stTrigger;
                stTrigger.enEventType = m_enEventType;
                stTrigger.nRuleId = stRule.nRuleId;
                stTrigger.nTimestampMs = nTimestampMs;
                stTrigger.nClassId = nClassId;
                stTrigger.nTrackId = stTarget.nTrackId;
                stTrigger.fConfidence = stTarget.fConfidence;
                stTrigger.fX1 = stTarget.fX1;
                stTrigger.fY1 = stTarget.fY1;
                stTrigger.fX2 = stTarget.fX2;
                stTrigger.fY2 = stTarget.fY2;
                stTrigger.nDurationMs = nDurationMs;
                vecTriggers.push_back(stTrigger);

                // 触发后复位计时器，实现周期性触发
                stRuleState.nEnterMs = nTimestampMs;
            }
        }
    }

    /* 本帧未出现的目标不参与触发；再次出现时不沿用之前的区域计时 */
    for (auto it = m_mapTargets.begin(); it != m_mapTargets.end();)
    {
        if (nTimestampMs - it->second.nLastSeenMs > TARGET_ABSENCE_TIMEOUT_MS)
        {
            it = m_mapTargets.erase(it);
            continue;
        }

        if (setSeenCurFrame.find(it->first) == setSeenCurFrame.end())
        {
            for (auto &stRulePair : it->second.mapRuleState)
            {
                stRulePair.second.bInRegion = false;
                stRulePair.second.nEnterMs = 0;
            }
        }
        ++it;
    }

    return 0;
}
