/**
 * @FilePath     : RV1126b/rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/sub_detectors/non_motor_vehicle_intrusion_sub_detector.cpp
 * @Date         : 2026-11-9
 * @Description  : 非机动车闯入检测子检测器实现
 */
#include "non_motor_vehicle_intrusion_sub_detector.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>

#include "alarm_define.h"
#include "dlog.h"
#include "event_configure.h"
#include "gat1400.h"
#include "share_data.h"

CNonMotorVehicleIntrusionSubDetector::CNonMotorVehicleIntrusionSubDetector()
    : m_processor(Event::Type::NON_MOTOR_VEHICLE_INTRUSION)
{
}

CNonMotorVehicleIntrusionSubDetector::~CNonMotorVehicleIntrusionSubDetector()
{
}

void CNonMotorVehicleIntrusionSubDetector::updateConfig(bool bEnable)
{
    Alarm::NonMotorVehicleIntrusionDetection_S stCfg;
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
            stRule.vecDetectionTargets = {2}; /* 仅检测非机动车（类别2） */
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

    dlog_info("NON_MOTOR_VEHICLE_INTRUSION_SUB: 配置更新 启用[%d] 规则数[%zu]",
              bEffectiveEnable, vecRules.size());
}

int CNonMotorVehicleIntrusionSubDetector::process(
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
    stContext.enEventType = Event::Type_E::NON_MOTOR_VEHICLE_INTRUSION;
    stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    if (bTriggered)
    {
        const RegionTimerTrigger_S &stTrigger = vecTriggers.front();
        stContext.nTargetId = stTrigger.nTrackId;
        stContext.nObjectType = 3; /* 非机动车映射到3（与旧代码对齐：0人→1, 1机动车→2, 2非机动车→3） */
        stContext.fConfidence = stTrigger.fConfidence;
        stContext.nLeft = static_cast<int>(stTrigger.fX1);
        stContext.nTop = static_cast<int>(stTrigger.fY1);
        stContext.nRight = static_cast<int>(stTrigger.fX2);
        stContext.nBottom = static_cast<int>(stTrigger.fY2);
        stContext.mapAttrs["rule_id"] = std::to_string(stTrigger.nRuleId);

#ifdef ENABLE_TVSDK_SRC
        /* 全景图 + 目标特写，对齐旧 Group2 非机动车闯入 TVSDK 上报 */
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

        dlog_info("NON_MOTOR_VEHICLE_INTRUSION_SUB: 规则[%d] 类别[%d] 目标[%d] 持续[%lldms]，触发非机动车闯入判定",
                  stTrigger.nRuleId, stTrigger.nClassId, stTrigger.nTrackId,
                  static_cast<long long>(stTrigger.nDurationMs));
    }

    m_stateMachine.handleAlarmState(bTriggered, stContext);

#ifdef ENABLE_GAT1400_SRC
    /* GAT1400：与旧代码一致，仅上传非机动车（类别2） */
    Network::Gat1400Client_S stGatConfig;
    GAT1400::CGAT1400::instance()->getGat1400Config(stGatConfig);
    if (stGatConfig.enableGat1400 &&
        m_uploadStateMachine.handleAlarmState(bTriggered, Event::Type_E::NON_MOTOR_VEHICLE_INTRUSION))
    {
        std::vector<std::pair<int, TrackedTarget_S>> vecUploadTargets;
        if (vecTrackedByClass.size() > 2)
        {
            for (const auto &stTarget : vecTrackedByClass[2])
            {
                vecUploadTargets.emplace_back(2, stTarget);
            }
        }
        pushImageToGat1400(rgbMat, vecUploadTargets);
    }
#endif

    return 0;
}

void CNonMotorVehicleIntrusionSubDetector::pushImageToGat1400(
    const cv::Mat &rgbMat,
    const std::vector<std::pair<int, TrackedTarget_S>> &vecTargets)
{
    if (rgbMat.empty() || vecTargets.empty())
    {
        return;
    }

    /* GAT1400 链路沿用旧实现的 BGR 图像编码 */
    cv::Mat bgrMat;
    cv::cvtColor(rgbMat, bgrMat, cv::COLOR_RGB2BGR);
    if (bgrMat.empty())
    {
        return;
    }

    std::vector<uchar> vecBuffer;
    security_subimage_info_t stImageInfo;
    if (!cv::imencode(".jpg", bgrMat, vecBuffer,
                      std::vector<int>{cv::IMWRITE_JPEG_QUALITY, JPEG_QUALITY_PANORAMA}))
    {
        dlog_debug("NON_MOTOR_VEHICLE_INTRUSION_SUB: gat1400 jpeg 编码失败");
        return;
    }
    if (!vecBuffer.empty())
    {
        stImageInfo.Data.resize(vecBuffer.size());
        memcpy(&(stImageInfo.Data)[0], vecBuffer.data(), vecBuffer.size());
        stImageInfo.FileFormat = "Jpeg";
        stImageInfo.Width      = bgrMat.cols;
        stImageInfo.Height     = bgrMat.rows;
    }

    for (const auto &stPair : vecTargets)
    {
        const TrackedTarget_S &stTarget = stPair.second;
        /* 跟踪结果与上传图像同坐标系，仅限制到图像边界 */
        Common::PosF_S stPosition1{
            std::max(0.0f, std::min(stTarget.fX1, static_cast<float>(bgrMat.cols))),
            std::max(0.0f, std::min(stTarget.fY1, static_cast<float>(bgrMat.rows)))};
        Common::PosF_S stPosition2{
            std::max(0.0f, std::min(stTarget.fX2, static_cast<float>(bgrMat.cols))),
            std::max(0.0f, std::min(stTarget.fY2, static_cast<float>(bgrMat.rows)))};

        if (stPosition2.fX <= stPosition1.fX || stPosition2.fY <= stPosition1.fY)
        {
            continue;
        }

        /* 仅处理非机动车（类别2） */
        security_nonmotorvehicles_t stNonmotors;
        security_nonmotorvehicle_t  stNonmotor;

        stNonmotor.InfoKind = SecurityInfoType::Auto;
        stNonmotor.LeftTopX  = stPosition1.fX;
        stNonmotor.LeftTopY  = stPosition1.fY;
        stNonmotor.RightBtmX = stPosition2.fX;
        stNonmotor.RightBtmY = stPosition2.fY;
        stImageInfo.Type     = IMAGE_TYPE_SCENE;

        stNonmotor.SubImageList.push_back(stImageInfo);
        stNonmotors.push_back(stNonmotor);
        int nStatus = GAT1400::CGAT1400::instance()->uploadNonmotorvehicles(stNonmotors);
        if (nStatus)
        {
            dlog_debug("NON_MOTOR_VEHICLE_INTRUSION_SUB: uploadNonmotorvehicles failed %d", nStatus);
        }
    }
}
