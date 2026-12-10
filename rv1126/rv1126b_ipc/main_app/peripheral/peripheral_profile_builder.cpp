/**
 * @FilePath     : peripheral_profile_builder.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-07-22 15:30:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-08-11 13:43:07
 * @Description  : RV1126B外设板级画像构建实现
 */

#include "peripheral_profile_builder.h"

#include "IpcRet.h"

namespace
{
/* 白光PWM接线：所有RV1126B产品共用controller 1/channel 0。 */
constexpr unsigned int WHITE_LIGHT_PWM_CONTROLLER = 1U;
constexpr unsigned int WHITE_LIGHT_PWM_CHANNEL = 0U;

#if CAP_ISP_IR_SWITCH && !CAP_LIGHT_WHITE_ONLY
/* TV-3882H：白光/红外PWM周期与亮度映射完全对齐白光-only机型，满亮度=100%占空比。 */
/* info: 板级资料的10000ns周期为测试示例；20000ns对应50kHz，灯板驱动兼容性以实机验证为准。 */
constexpr unsigned int IR_MODEL_PWM_PERIOD_NS = 20000U;
constexpr unsigned int IR_MODEL_DUTY_STEP = 200U;
constexpr unsigned int IR_MODEL_DUTY_MAX = 20000U;
/* 红外PWM接线：controller 2/channel 0，仅TV-3882H申请。 */
constexpr unsigned int INFRARED_LIGHT_PWM_CONTROLLER = 2U;
constexpr unsigned int INFRARED_LIGHT_PWM_CHANNEL = 0U;
/* IR-CUT GPIO与电平来自板级资料；空闲电平与脉冲时间为临时值，待3882H器件实测修正。 */
constexpr unsigned int IRCUT_GPIO_PIN1 = 210U;
constexpr unsigned int IRCUT_GPIO_PIN2 = 211U;
constexpr unsigned int IRCUT_DAY_PIN1_VALUE = 0U;
constexpr unsigned int IRCUT_DAY_PIN2_VALUE = 1U;
constexpr unsigned int IRCUT_NIGHT_PIN1_VALUE = 1U;
constexpr unsigned int IRCUT_NIGHT_PIN2_VALUE = 0U;
constexpr unsigned int IRCUT_IDLE_VALUE = 0U;
constexpr unsigned int IRCUT_PULSE_HOLD_MS = 1000U;
#else
/* 白光-only机型：沿用历史20000ns周期与全量程亮度映射。 */
constexpr unsigned int WHITE_ONLY_PWM_PERIOD_NS = 20000U;
constexpr unsigned int WHITE_ONLY_DUTY_OFFSET = 0U;
constexpr unsigned int WHITE_ONLY_DUTY_STEP = 200U;
constexpr unsigned int WHITE_ONLY_DUTY_MAX = 20000U;
#endif

#if CAP_LIGHT_WHITE_ONLY && !CAP_ISP_IR_SWITCH
/**
 * @brief   : 填充白光-only机型PWM画像
 * @param    {FillLightProfile_S&} stProfile：补光画像输出
 * @return   {void}
 */
void build_white_only_profile(FillLightProfile_S &stProfile)
{
    /* RV1126B白光-only产品红外画像保持默认值，使共享驱动拒绝所有红外请求。 */
    stProfile.bInfraredSupported = false;
    stProfile.stWhite.nController = WHITE_LIGHT_PWM_CONTROLLER;
    stProfile.stWhite.nChannel = WHITE_LIGHT_PWM_CHANNEL;
    stProfile.stWhite.nPeriod = WHITE_ONLY_PWM_PERIOD_NS;
    stProfile.stWhite.nDutyOffset = WHITE_ONLY_DUTY_OFFSET;
    stProfile.stWhite.nDutyStep = WHITE_ONLY_DUTY_STEP;
    stProfile.stWhite.nDutyMax = WHITE_ONLY_DUTY_MAX;
    /* info: 切换白光前等待20毫秒，给PWM输出和灯珠驱动留下稳定时间。 */
    stProfile.nMutualExclusionSettleMs = 20U;
}
#endif

#if CAP_ISP_IR_SWITCH && !CAP_LIGHT_WHITE_ONLY
/**
 * @brief   : 填充TV-3882H白光+红外PWM与IR-CUT画像
 * @param    {FillLightProfile_S&} stProfile：补光画像输出
 * @param    {IrCutProfile_S&} stIrCutProfile：IR-CUT画像输出
 * @return   {void}
 */
void build_ir_support_profile(FillLightProfile_S &stProfile, IrCutProfile_S &stIrCutProfile)
{
    /* 白光与红外互斥切换由共享驱动执行，不同时点亮两路补光。 */
    stProfile.bInfraredSupported = true;
    stProfile.stWhite.nController = WHITE_LIGHT_PWM_CONTROLLER;
    stProfile.stWhite.nChannel = WHITE_LIGHT_PWM_CHANNEL;
    stProfile.stWhite.nPeriod = IR_MODEL_PWM_PERIOD_NS;
    stProfile.stWhite.nDutyOffset = 0U;
    stProfile.stWhite.nDutyStep = IR_MODEL_DUTY_STEP;
    stProfile.stWhite.nDutyMax = IR_MODEL_DUTY_MAX;
    stProfile.stInfrared.nController = INFRARED_LIGHT_PWM_CONTROLLER;
    stProfile.stInfrared.nChannel = INFRARED_LIGHT_PWM_CHANNEL;
    stProfile.stInfrared.nPeriod = IR_MODEL_PWM_PERIOD_NS;
    stProfile.stInfrared.nDutyOffset = 0U;
    stProfile.stInfrared.nDutyStep = IR_MODEL_DUTY_STEP;
    stProfile.stInfrared.nDutyMax = IR_MODEL_DUTY_MAX;
    stProfile.nMutualExclusionSettleMs = 20U;

    /* IR-CUT：DAY=210:0/211:1，NIGHT=210:1/211:0，脉冲结束恢复空闲电平。 */
    stIrCutProfile.bSupported = true;
    stIrCutProfile.nGpioPin1 = IRCUT_GPIO_PIN1;
    stIrCutProfile.nGpioPin2 = IRCUT_GPIO_PIN2;
    stIrCutProfile.nDayPin1Value = IRCUT_DAY_PIN1_VALUE;
    stIrCutProfile.nDayPin2Value = IRCUT_DAY_PIN2_VALUE;
    stIrCutProfile.nNightPin1Value = IRCUT_NIGHT_PIN1_VALUE;
    stIrCutProfile.nNightPin2Value = IRCUT_NIGHT_PIN2_VALUE;
    stIrCutProfile.nIdleValue = IRCUT_IDLE_VALUE;
    stIrCutProfile.nPulseHoldMs = IRCUT_PULSE_HOLD_MS;
}
#endif
} // namespace

namespace Rv1126bPeripheralProfileBuilder_NS
{
int build_profile(FillLightProfile_S &stFillLightProfile, IrCutProfile_S &stIrCutProfile)
{
    /* 先清空输出，失败重试时不能沿用上一次可能更宽的硬件画像。 */
    stFillLightProfile = FillLightProfile_S();
    stIrCutProfile = IrCutProfile_S();
#if CAP_ISP_IR_SWITCH && !CAP_LIGHT_WHITE_ONLY
    /* done: TV-3882H开放红外controller 2/channel 0与IR-CUT GPIO 210/211。 */
    build_ir_support_profile(stFillLightProfile, stIrCutProfile);
    return OK;
#elif CAP_LIGHT_WHITE_ONLY && !CAP_ISP_IR_SWITCH
    /* done: 白光-only画像通过宏门禁，共享驱动只能看到白光controller 1/channel 0。 */
    build_white_only_profile(stFillLightProfile);
    return OK;
#else
    /* ! 能力宏组合非法：禁止启动，避免误写红外或IR-CUT。 */
    return ERR_UNSUPPORT;
#endif
}
} // namespace Rv1126bPeripheralProfileBuilder_NS
