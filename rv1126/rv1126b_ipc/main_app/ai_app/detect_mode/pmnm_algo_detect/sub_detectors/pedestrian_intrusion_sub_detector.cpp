/**
 * @FilePath     : RV1126b/rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/sub_detectors/pedestrian_intrusion_sub_detector.cpp
 * @Date         : 2026-11-10
 * @Description  : 行人闯入检测子检测器实现（复用 CRegionTimerProcessor，仅检测人目标）
 */
#include "pedestrian_intrusion_sub_detector.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>

#include "alarm_define.h"
#include "dlog.h"
#include "event_configure.h"
#include "share_data.h"

CPedestrianIntrusionSubDetector::CPedestrianIntrusionSubDetector()
    : m_processor(Event::Type::PEDESTRIAN_INTRUSION)
{
}

CPedestrianIntrusionSubDetector::~CPedestrianIntrusionSubDetector()
{
}

void CPedestrianIntrusionSubDetector::updateConfig(bool bEnable)
{
    Alarm::PedestrianIntrusionDetection_S stCfg;
    CEventConfigure::instance()->get_configure(stCfg);
    const bool bEffectiveEnable = bEnable && stCfg.bEnable;

    std::vector<RegionTimerRule_S> vecRules;
    if (bEffectiveEnable)
    {
        for (size_t i = 0; i < stCfg.aRule.size(); ++i)
        {
            const auto &stAlarmRule = stCfg.aRule[i];
            const auto &stRegion = stAlarmRule.stRegion;
            if (!stRegion.IsValid() || stRegion.aPoint.empty())
            {
                continue;
            }

            const size_t nPointCount = std::min(static_cast<size_t>(stRegion.nPointNum),
                                                stRegion.aPoint.size());
            bool bHasNonZeroPoint = false;
            for (size_t nPointIndex = 0; nPointIndex < nPointCount; ++nPointIndex)
            {
                const Common::PosF_S &stPoint = stRegion.aPoint[nPointIndex];
                if (stPoint.fX != 0.0f || stPoint.fY != 0.0f)
                {
                    bHasNonZeroPoint = true;
                    break;
                }
            }
            if (!bHasNonZeroPoint)
            {
                continue;
            }

            RegionTimerRule_S stRule;
            stRule.nRuleId = static_cast<int>(i);
            stRule.nTimeThresholdSec = stAlarmRule.nTimeThreshold;
            stRule.nSensitivity = stAlarmRule.nSensitivity;
            stRule.vecDetectionTargets = {0}; /* 仅检测人（类别0） */
            for (size_t nPointIndex = 0; nPointIndex < nPointCount; ++nPointIndex)
            {
                const Common::PosF_S &stPoint = stRegion.aPoint[nPointIndex];
                stRule.vecPolygon.emplace_back(
                    stPoint.fX * PIXEL_WIDTH_AI / 1920.0f,
                    stPoint.fY * PIXEL_HEIGHT_AI / 1080.0f);
            }
            vecRules.push_back(stRule);
        }
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_processor.reset();
        m_processor.setRules(vecRules);
        m_bEnable = bEffectiveEnable;
    }

    dlog_info("PEDESTRIAN_INTRUSION_SUB: 配置更新 启用[%d] 规则数[%zu]",
              bEffectiveEnable, vecRules.size());
}

int CPedestrianIntrusionSubDetector::process(
    const cv::Mat &rgbMat,
    const std::vector<std::vector<TrackedTarget_S>> &vecTrackedByClass,
    int nChannel)
{
    std::vector<RegionTimerTrigger_S> vecTriggers;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_bEnable)
        {
            const int64_t nProcessTsMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            m_processor.process(nProcessTsMs, vecTrackedByClass, vecTriggers);
        }
    }

    const bool bTriggered = !vecTriggers.empty();
    EventTriggerContext_S stContext;
    stContext.nChnId = nChannel;
    stContext.enEventType = Event::Type_E::PEDESTRIAN_INTRUSION;
    stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    if (bTriggered)
    {
        const RegionTimerTrigger_S &stTrigger = vecTriggers.front();
        stContext.nTargetId = stTrigger.nTrackId;
        stContext.nObjectType = 1; /* 人映射到1（0人→1） */
        stContext.fConfidence = stTrigger.fConfidence;
        stContext.nLeft = static_cast<int>(stTrigger.fX1);
        stContext.nTop = static_cast<int>(stTrigger.fY1);
        stContext.nRight = static_cast<int>(stTrigger.fX2);
        stContext.nBottom = static_cast<int>(stTrigger.fY2);
        stContext.mapAttrs["rule_id"] = std::to_string(stTrigger.nRuleId);

#ifdef ENABLE_TVSDK_SRC
        if (!rgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(rgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }

            const int nX1 = std::max(0, static_cast<int>(stTrigger.fX1));
            const int nY1 = std::max(0, static_cast<int>(stTrigger.fY1));
            const int nX2 = std::min(rgbMat.cols, static_cast<int>(stTrigger.fX2));
            const int nY2 = std::min(rgbMat.rows, static_cast<int>(stTrigger.fY2));
            if (nX2 > nX1 && nY2 > nY1)
            {
                cv::Mat targetMat = rgbMat(cv::Rect(nX1, nY1, nX2 - nX1, nY2 - nY1)).clone();
                EventTvSdkImage_S stTarget;
                if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET))
                {
                    stContext.stTargetImage = std::move(stTarget);
                }
            }
        }
#endif

        dlog_info("PEDESTRIAN_INTRUSION_SUB: 规则[%d] 目标[%d] 持续[%lldms]，触发行人闯入判定",
                  stTrigger.nRuleId, stTrigger.nTrackId,
                  static_cast<long long>(stTrigger.nDurationMs));
    }

    m_stateMachine.handleAlarmState(bTriggered, stContext);

    return 0;
}
