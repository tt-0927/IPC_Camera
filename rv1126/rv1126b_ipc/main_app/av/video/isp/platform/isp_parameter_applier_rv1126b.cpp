/**
 * @FilePath     : isp_parameter_applier_rv1126b.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-07-22 15:30:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-08-11 13:51:17
 * @Description  : RV1126B ISP参数适配端口实现
 */

#include "isp_parameter_applier_rv1126b.h"

#include "IpcRet.h"
#include "isp_control.h"

int CIspParameterApplierRv1126b::set_runtime_scene_context(ISP::IspRuntimeScene_E enRuntimeScene)
{
    /* step: 先保存共享层明确的运行场景，供参数重放完成钩子校验时序一致性。 */
    switch (enRuntimeScene)
    {
    case ISP::IspRuntimeScene_E::DAY:
    case ISP::IspRuntimeScene_E::NIGHT_WHITE:
    case ISP::IspRuntimeScene_E::NIGHT_LIGHT_OFF:
#if CAP_ISP_IR_SWITCH
    /* TV-3882H红外机型允许红外/智能补光运行场景。 */
    case ISP::IspRuntimeScene_E::NIGHT_IR:
    case ISP::IspRuntimeScene_E::NIGHT_SMART:
#endif
        m_enRuntimeScene = enRuntimeScene;
        return OK;
    default:
        return ERR_UNSUPPORT;
    }
}

int CIspParameterApplierRv1126b::apply_image(const ISP::ImageParam_S &stConfig)
{
    /* note: 参数校验和RK AIQ错误码由共享层/CIspControl负责，本类不复制配置。 */
    return CIspControl::instance()->set_imageParam_attr(stConfig);
}

int CIspParameterApplierRv1126b::apply_exposure(const ISP::ExposureAttr_S &stConfig)
{
    bool bUseWhiteLightTable = false;
#if defined(DEVICE_TV_3882H) && 0
    bUseWhiteLightTable = m_enRuntimeScene == ISP::IspRuntimeScene_E::NIGHT_WHITE;
#endif
    return CIspControl::instance()->set_exposure_attr(stConfig, bUseWhiteLightTable);
}

int CIspParameterApplierRv1126b::apply_backlight(const ISP::BackLightArrt_S &stConfig)
{
    return CIspControl::instance()->set_backLight_attr(stConfig);
}

int CIspParameterApplierRv1126b::apply_awb(const ISP::AwbAttr_S &stConfig)
{
    return CIspControl::instance()->set_awb_attr(stConfig);
}

int CIspParameterApplierRv1126b::apply_nr(const ISP::DnrAttr_S &stConfig)
{
    return CIspControl::instance()->set_nr_attr(stConfig);
}

int CIspParameterApplierRv1126b::apply_mirror(const ISP::VideoAdjust_S &stConfig)
{
    return CIspControl::instance()->set_videoMirror_attr(stConfig);
}

int CIspParameterApplierRv1126b::on_scene_applied(ISP::IspRuntimeScene_E enRuntimeScene)
{
    /* note: 运行场景共用参数映射，但仍必须校验共享层的重放上下文。 */
    switch (enRuntimeScene)
    {
    case ISP::IspRuntimeScene_E::DAY:
    case ISP::IspRuntimeScene_E::NIGHT_WHITE:
    case ISP::IspRuntimeScene_E::NIGHT_LIGHT_OFF:
#if CAP_ISP_IR_SWITCH
    case ISP::IspRuntimeScene_E::NIGHT_IR:
    case ISP::IspRuntimeScene_E::NIGHT_SMART:
#endif
        break;
    default:
        /* 白光-only机型没有红外场景，适配器边界必须拒绝不可达场景。 */
        return ERR_UNSUPPORT;
    }

    /* 参数映射不区分IQ子场景，无Gamma等场景后处理。 */
    return enRuntimeScene == m_enRuntimeScene ? OK : ERR_PARAM;
}
