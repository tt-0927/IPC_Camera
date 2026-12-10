/**
 * @FilePath     : event_gat1400_reporter.h
 * @Author       : zhengxh@kfb.cn
 * @Date         : 2026-11-09
 * @Description  : 事件联动 GAT1400 Images 上报入口
 */

#pragma once

#include "event_linkage_types.h"

namespace EventLinkageDict
{
/**
 * @brief   : 使用完整事件上下文推送 GAT1400 Images 上报（复用 TVSDK 链路已编码图片）
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 * @return   {void}
 */
void push_gat1400_event_alarm(const EventTriggerContext_S &stContext);
}
