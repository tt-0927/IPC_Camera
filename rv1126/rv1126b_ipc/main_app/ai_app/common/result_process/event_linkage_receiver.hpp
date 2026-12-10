/*
 * @Author: zhengxh
 * @Date: 2026-11-04
 * @Description: 检测结果→事件联动上报接收器（内含报警状态机）
 */

#pragma once

#include "result_dispatcher.hpp"
#include "alarm_state_machine.hpp"
#include "algorithm_define.hpp" /* FrameDetectResult_S */

/**
 * @brief 检测结果→事件联动通用上报接收器
 * @note  通用判定：存在检测目标即报警，取置信度最高目标填充字段并编码图，
 *        经报警状态机边缘判定后上报联动；
 *        坐标契约：vstTargets 必须为 stFrame.matPanoramaImage 坐标系
 */
class CEventLinkageReceiver : public CDetectResultReceiver<FrameDetectResult_S>
{
public:
    /**
     * @brief   : 构造函数
     * @param    {Event::Type_E} enEventType 上报事件类型
     * @param    {int} nCooldownSeconds 冷却期时长（秒）
     */
    explicit CEventLinkageReceiver(Event::Type_E enEventType, int nCooldownSeconds = EVENT_COOLDOWN_SECONDS);

    /**
     * @brief   : 帧结果入口
     * @param    {FrameDetectResult_S} &stResult 单帧检测结果
     */
    void onResult(const FrameDetectResult_S &stResult) final;

private:
    /**
     * @brief   : 取置信度最高的检测目标，无目标返回空
     * @param    {FrameDetectResult_S} &stResult 单帧检测结果
     * @return   {const DetectedTarget_S*} 最优目标
     */
    static const DetectedTarget_S *pickBestTarget(const FrameDetectResult_S &stResult);

    /**
     * @brief   : 填充目标字段（框坐标/置信度/跟踪ID）
     * @param    {DetectedTarget_S} &stTarget 检测目标
     * @param    {EventTriggerContext_S} &stContext 事件触发上下文
     */
    static void fillTargetContext(const DetectedTarget_S &stTarget, EventTriggerContext_S &stContext);

    /**
     * @brief   : 编码全景图与目标特写图，编码失败不阻断告警上报
     * @param    {FrameDetectResult_S} &stResult 单帧检测结果
     * @param    {DetectedTarget_S} &stTarget 最优目标
     * @param    {EventTriggerContext_S} &stContext 事件触发上下文
     */
    static void encodeImages(const FrameDetectResult_S &stResult, const DetectedTarget_S &stTarget,
                             EventTriggerContext_S &stContext);

    Event::Type_E m_enEventType;       /* 上报事件类型 */
    CAlarmStateMachine m_stateMachine; /* 报警边缘状态机 */
};
