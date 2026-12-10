#include "open_flame_leave_processor.hpp"

#include <algorithm>

#include "fire_person_detect.hpp"
#include "share_data.h"
#include "video_define.h"

COpenFlameLeaveProcessor::COpenFlameLeaveProcessor()
    : m_nFrameWidth(PIXEL_WIDTH_AI),
      m_nFrameHeight(PIXEL_HEIGHT_AI)
{
}

void COpenFlameLeaveProcessor::setRules(const Alarm::OpenFlameLeaveDetection_S &stConfig)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_stConfig = stConfig;
    m_vecRuleStartMs.assign(m_stConfig.aRule.size(), 0);
    updateRegions();
}

void COpenFlameLeaveProcessor::setEnabled(bool bEnabled)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_stConfig.bEnable = bEnabled;
    if (!bEnabled)
    {
        std::fill(m_vecRuleStartMs.begin(), m_vecRuleStartMs.end(), 0);
    }
}

bool COpenFlameLeaveProcessor::isEnabled()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_stConfig.bEnable;
}

int COpenFlameLeaveProcessor::process(int64_t llTimestampMs,
                                      const std::vector<DetectedTarget_S> &vecTargets,
                                      std::vector<OpenFlameLeaveResult_S> &vecResults)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    vecResults.clear();

    if (!m_stConfig.bEnable)
    {
        return 0;
    }

    const std::vector<Alarm::OpenFlameLeaveRule_S> &vecRules = m_stConfig.aRule;
    std::vector<bool> vecFireInRegion(vecRules.size(), false);
    std::vector<bool> vecPersonInRegion(vecRules.size(), false);
    std::vector<int> vecHitTargetIndexes(vecRules.size(), -1);

    for (size_t nTargetIndex = 0; nTargetIndex < vecTargets.size(); ++nTargetIndex)
    {
        const DetectedTarget_S &stTarget = vecTargets[nTargetIndex];
        for (size_t i = 0; i < vecRules.size(); ++i)
        {
            if (!m_vecRegionValid[i])
            {
                continue;
            }

            const bool bInFireRegion = stTarget.nLabel == FIRE_PERSON_CLASS_FIRE &&
                                       stTarget.fConfidence > m_vecConfidenceThresholds[i] &&
                                       isPointInRegion((stTarget.fX1 + stTarget.fX2) / 2.0f,
                                                       (stTarget.fY1 + stTarget.fY2) / 2.0f,
                                                       m_vecRegions[i]);
            const bool bInPersonRegion = stTarget.nLabel == FIRE_PERSON_CLASS_PERSON &&
                                         isPointInRegion((stTarget.fX1 + stTarget.fX2) / 2.0f,
                                                         stTarget.fY2, m_vecRegions[i]);

            if (bInFireRegion)
            {
                vecFireInRegion[i] = true;
                if (vecHitTargetIndexes[i] < 0)
                {
                    vecHitTargetIndexes[i] = static_cast<int>(nTargetIndex);
                }
            }
            if (bInPersonRegion)
            {
                vecPersonInRegion[i] = true;
            }
        }
    }

    for (size_t i = 0; i < vecRules.size(); ++i)
    {
        if (!m_vecRegionValid[i] || !vecFireInRegion[i] || vecPersonInRegion[i])
        {
            m_vecRuleStartMs[i] = 0;
            continue;
        }

        if (m_vecRuleStartMs[i] == 0)
        {
            m_vecRuleStartMs[i] = llTimestampMs;
        }

        const int64_t llThresholdMs = static_cast<int64_t>(vecRules[i].nTimeThreshold) * 1000;
        if (llTimestampMs - m_vecRuleStartMs[i] >= llThresholdMs && vecHitTargetIndexes[i] >= 0)
        {
            OpenFlameLeaveResult_S stResult;
            stResult.nRegionId = static_cast<int>(i);
            stResult.llAlarmTimestampMs = llTimestampMs;
            stResult.stRegion = vecRules[i].stRegion;
            stResult.stTarget = vecTargets[static_cast<size_t>(vecHitTargetIndexes[i])];
            vecResults.push_back(stResult);
        }
    }

    return 0;
}

void COpenFlameLeaveProcessor::updateRegions()
{
    const size_t nRuleCount = m_stConfig.aRule.size();
    m_vecRegions.assign(nRuleCount, Alarm::Region_S());
    m_vecRegionValid.assign(nRuleCount, false);
    m_vecConfidenceThresholds.assign(nRuleCount, 0.0f);

    if (m_nFrameWidth <= 0 || m_nFrameHeight <= 0)
    {
        std::fill(m_vecRuleStartMs.begin(), m_vecRuleStartMs.end(), 0);
        return;
    }

    for (size_t i = 0; i < nRuleCount; ++i)
    {
        const Alarm::OpenFlameLeaveRule_S &stRule = m_stConfig.aRule[i];
        m_vecRegions[i] = stRule.stRegion;
        m_vecRegionValid[i] = stRule.stRegion.IsValid() &&
                              m_vecRegions[i].ConvertResolution(PIXEL_WIDTH_1920, PIXEL_HEIGHT_1080,
                                                                m_nFrameWidth, m_nFrameHeight);
        if (m_vecRegionValid[i])
        {
            m_vecConfidenceThresholds[i] = sensitivityToConfidence(stRule.nSensitivity);
        }
        else
        {
            m_vecRuleStartMs[i] = 0;
        }
    }
}

float COpenFlameLeaveProcessor::sensitivityToConfidence(unsigned int nSensitivity)
{
    const int nClampedSensitivity = std::clamp(static_cast<int>(nSensitivity), 1, 100);
    const float fConfidence = 0.9f - (nClampedSensitivity - 1) * (0.9f - 0.2f) / 99.0f;
    return std::clamp(fConfidence, 0.2f, 0.9f);
}

bool COpenFlameLeaveProcessor::isPointInRegion(float fX, float fY, const Alarm::Region_S &stRegion)
{
    const size_t nPointCount = std::min(static_cast<size_t>(stRegion.nPointNum), stRegion.aPoint.size());
    if (nPointCount < 3)
    {
        return false;
    }

    bool bInside = false;
    for (size_t i = 0, j = nPointCount - 1; i < nPointCount; j = i, ++i)
    {
        const Common::PosF_S &stCurrentPoint = stRegion.aPoint[i];
        const Common::PosF_S &stPreviousPoint = stRegion.aPoint[j];
        if (((stCurrentPoint.fY > fY) != (stPreviousPoint.fY > fY)) &&
            (fX < (stPreviousPoint.fX - stCurrentPoint.fX) * (fY - stCurrentPoint.fY) /
                      (stPreviousPoint.fY - stCurrentPoint.fY) + stCurrentPoint.fX))
        {
            bInside = !bInside;
        }
    }

    return bInside;
}
