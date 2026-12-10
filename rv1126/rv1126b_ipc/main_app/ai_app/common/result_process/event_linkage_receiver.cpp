/*
 * @Author: zhengxh
 * @Date: 2026-11-04
 * @Description: 检测结果→事件联动上报接收器实现
 */

#include "event_linkage_receiver.hpp"

#include <algorithm>

#include "common_process.h" /* encode_mat_to_tvsdk_image, cropTargetImage */
#include "share_data.h"     /* JPEG_QUALITY_PANORAMA, JPEG_QUALITY_TARGET */

/**
 * @brief   : 构造函数
 * @param    {Event::Type_E} enEventType 上报事件类型
 * @param    {int} nCooldownSeconds 冷却期时长（秒）
 */
CEventLinkageReceiver::CEventLinkageReceiver(Event::Type_E enEventType, int nCooldownSeconds)
    : m_enEventType(enEventType), m_stateMachine(nCooldownSeconds)
{
}

/**
 * @brief   : 帧结果入口
 * @param    {FrameDetectResult_S} &stResult 单帧检测结果
 */
void CEventLinkageReceiver::onResult(const FrameDetectResult_S &stResult)
{
    EventTriggerContext_S stContext;
    stContext.enEventType = m_enEventType;
    stContext.nChnId = stResult.stFrame.nChannelId;
    stContext.llTimestamp = stResult.stFrame.llTimestamp;

    /* 通用判定：存在检测目标即报警 */
    const DetectedTarget_S *pstBest = pickBestTarget(stResult);
    if (pstBest != nullptr)
    {
        fillTargetContext(*pstBest, stContext);
        encodeImages(stResult, *pstBest, stContext);
    }

    m_stateMachine.handleAlarmState(pstBest != nullptr, stContext);
}

/**
 * @brief   : 取置信度最高的检测目标，无目标返回空
 * @param    {FrameDetectResult_S} &stResult 单帧检测结果
 * @return   {const DetectedTarget_S*} 最优目标
 */
const DetectedTarget_S *CEventLinkageReceiver::pickBestTarget(const FrameDetectResult_S &stResult)
{
    const DetectedTarget_S *pstBest = nullptr;
    for (const auto &stTarget : stResult.vstTargets)
    {
        if (pstBest == nullptr || stTarget.fConfidence > pstBest->fConfidence)
        {
            pstBest = &stTarget;
        }
    }
    return pstBest;
}

/**
 * @brief   : 填充目标字段（框坐标/置信度/跟踪ID）
 * @param    {DetectedTarget_S} &stTarget 检测目标
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 */
void CEventLinkageReceiver::fillTargetContext(const DetectedTarget_S &stTarget, EventTriggerContext_S &stContext)
{
    stContext.nLeft = std::max(0, static_cast<int>(stTarget.fX1));
    stContext.nTop = std::max(0, static_cast<int>(stTarget.fY1));
    stContext.nRight = std::max(0, static_cast<int>(stTarget.fX2));
    stContext.nBottom = std::max(0, static_cast<int>(stTarget.fY2));
    stContext.fConfidence = stTarget.fConfidence;
    stContext.nTargetId = stTarget.nTrackId;
    stContext.nObjectType = stTarget.nObjectType;
}

/**
 * @brief   : 编码全景图与目标特写图，编码失败不阻断告警上报
 * @param    {FrameDetectResult_S} &stResult 单帧检测结果
 * @param    {DetectedTarget_S} &stTarget 最优目标
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 */
void CEventLinkageReceiver::encodeImages(const FrameDetectResult_S &stResult, const DetectedTarget_S &stTarget,
                                         EventTriggerContext_S &stContext)
{
    const cv::Mat &matPanorama = stResult.stFrame.matPanoramaImage;
    if (matPanorama.empty())
    {
        return;
    }

    encode_mat_to_tvsdk_image(matPanorama, stContext.stPanoramaImage, JPEG_QUALITY_PANORAMA);

    cv::Mat matTarget;
    const cv::Rect2f stRect(stTarget.fX1, stTarget.fY1, stTarget.fX2 - stTarget.fX1, stTarget.fY2 - stTarget.fY1);
    if (cropTargetImage(matPanorama, stRect, matPanorama.size(), cv::Size(640, 640), matTarget))
    {
        encode_mat_to_tvsdk_image(matTarget, stContext.stTargetImage, JPEG_QUALITY_TARGET);
    }
}
