#pragma once

#include <cstdint>
#include <mutex>
#include <vector>

#include "alarm_define.h"
#include "algorithm_define.hpp"

struct OpenFlameLeaveResult_S
{
    int nRegionId = -1;
    int64_t llAlarmTimestampMs = 0;
    Alarm::Region_S stRegion;
    DetectedTarget_S stTarget;
};

class COpenFlameLeaveProcessor
{
public:
    COpenFlameLeaveProcessor();

    void setRules(const Alarm::OpenFlameLeaveDetection_S &stConfig);
    void setEnabled(bool bEnabled);
    bool isEnabled();
    int process(int64_t llTimestampMs,
                const std::vector<DetectedTarget_S> &vecTargets,
                std::vector<OpenFlameLeaveResult_S> &vecResults);

private:
    void updateRegions();
    static float sensitivityToConfidence(unsigned int nSensitivity);
    static bool isPointInRegion(float fX, float fY, const Alarm::Region_S &stRegion);

    std::mutex m_mutex;
    Alarm::OpenFlameLeaveDetection_S m_stConfig;
    int m_nFrameWidth;
    int m_nFrameHeight;
    std::vector<Alarm::Region_S> m_vecRegions;
    std::vector<bool> m_vecRegionValid;
    std::vector<float> m_vecConfidenceThresholds;
    std::vector<int64_t> m_vecRuleStartMs;
};
