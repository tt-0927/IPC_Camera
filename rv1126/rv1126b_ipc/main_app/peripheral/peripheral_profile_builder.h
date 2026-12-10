/**
 * @FilePath     : peripheral_profile_builder.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-07-22 15:30:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-08-11 13:39:13
 * @Description  : RV1126B外设板级画像构建声明
 */

#pragma once

#include "fill_light_profile.h"
#include "ircut_profile.h"

namespace Rv1126bPeripheralProfileBuilder_NS
{
/**
 * @brief   : 构建RV1126B补光PWM和IR-CUT外设画像
 * @param    {FillLightProfile_S&} stFillLightProfile：补光PWM画像输出
 * @param    {IrCutProfile_S&} stIrCutProfile：IR-CUT画像输出
 * @return   {int} OK：成功，非OK：当前产品能力不兼容
 * @note    : 白光-only机型只建controller 1/channel 0白光画像；TV-3882H（CAP_ISP_IR_SWITCH）
 *            额外建立controller 2/channel 0红外画像与IR-CUT GPIO画像。
 */
int build_profile(FillLightProfile_S &stFillLightProfile, IrCutProfile_S &stIrCutProfile);
} // namespace Rv1126bPeripheralProfileBuilder_NS
