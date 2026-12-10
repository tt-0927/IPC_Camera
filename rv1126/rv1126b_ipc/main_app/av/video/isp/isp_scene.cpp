/**
 * @FilePath     : isp_scene.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-07-22 15:30:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-08-11 13:43:07
 * @Description  : RV1126B运行场景资源控制实现
 */

#include "isp_scene.h"

#include "IpcRet.h"
#include "dlog.h"
#include "isp_control.h"

namespace
{
constexpr const char *RK_SCENE_MAIN = "normal";
constexpr const char *RK_SCENE_FULL_COLOR = "day";
#if defined(DEVICE_TV_3882H)
constexpr const char *RK_SCENE_WHITE_LIGHT = "light";
#endif
#if CAP_ISP_IR_SWITCH
constexpr const char *RK_SCENE_NIGHT_IR = "night";
#endif

/**
 * @brief   : 判断是否为RV1126B产品允许的共享运行场景
 * @param    {ISP::IspRuntimeScene_E} enRuntimeScene：待校验场景
 * @return   {bool} true：支持，false：不支持
 */
bool is_supported_runtime_scene(ISP::IspRuntimeScene_E enRuntimeScene)
{
    switch (enRuntimeScene)
    {
    case ISP::IspRuntimeScene_E::DAY:
    case ISP::IspRuntimeScene_E::NIGHT_WHITE:
    case ISP::IspRuntimeScene_E::NIGHT_LIGHT_OFF:
        return true;
#if CAP_ISP_IR_SWITCH
    /* TV-3882H红外补光机型允许红外/智能补光夜间场景。 */
    case ISP::IspRuntimeScene_E::NIGHT_IR:
    case ISP::IspRuntimeScene_E::NIGHT_SMART:
        return true;
#endif
    default:
        return false;
    }
}

/**
 * @brief   : 将共享运行场景映射为RK IQ子场景
 * @param    {ISP::IspRuntimeScene_E} enRuntimeScene：已校验的运行场景
 * @return   {const char*} RK IQ子场景名
 */
const char *to_rk_sub_scene(ISP::IspRuntimeScene_E enRuntimeScene)
{
    switch (enRuntimeScene)
    {
#if defined(DEVICE_TV_3882H)
    /* 仅3882H白光补光时应用专用light IQ。 */
    case ISP::IspRuntimeScene_E::NIGHT_WHITE:
        return RK_SCENE_WHITE_LIGHT;
#endif
#if CAP_ISP_IR_SWITCH
    /* 红外/智能补光及关灯夜间：IR-CUT处于夜间位，使用night IQ。 */
    case ISP::IspRuntimeScene_E::NIGHT_IR:
    case ISP::IspRuntimeScene_E::NIGHT_SMART:
    case ISP::IspRuntimeScene_E::NIGHT_LIGHT_OFF:
        return RK_SCENE_NIGHT_IR;
#endif
    /* DAY及未单独映射的运行场景使用day IQ；非3882H的NIGHT_WHITE保持原映射。 */
    default:
        return RK_SCENE_FULL_COLOR;
    }
}
#if CAP_ISP_IR_SWITCH
/**
 * @brief   : 将共享运行场景映射为RK灰度模式（仅红外机型）
 * @param    {ISP::IspRuntimeScene_E} enRuntimeScene：已校验的运行场景
 * @return   {rk_aiq_gray_mode_t} 灰度模式
 */
rk_aiq_gray_mode_t to_rk_gray_mode(ISP::IspRuntimeScene_E enRuntimeScene)
{
    switch (enRuntimeScene)
    {
    /* 红外/智能补光及关灯夜：IR-CUT处于夜间位，红外光下必须黑白输出避免彩色偏色。 */
    case ISP::IspRuntimeScene_E::NIGHT_IR:
    case ISP::IspRuntimeScene_E::NIGHT_SMART:
    case ISP::IspRuntimeScene_E::NIGHT_LIGHT_OFF:
        return RK_AIQ_GRAY_MODE_ON;
    /* DAY/NIGHT_WHITE白光全彩，保持彩色输出。 */
    default:
        return RK_AIQ_GRAY_MODE_OFF;
    }
}
#endif
} // namespace

CSceneParamManager::~CSceneParamManager()
{
    scene_deinit();
}

bool CSceneParamManager::scene_init(const std::string &strConfigDir)
{
    if (m_bInitialized)
    {
        return true;
    }

    if (CIspControl::instance()->get_aiq_ctx() == nullptr)
    {
        dlog_error("RV1126B场景初始化失败：RK AIQ上下文未就绪, iq_dir:%s", strConfigDir.c_str());
        return false;
    }

    m_bInitialized = true;
    return true;
}

int CSceneParamManager::scene_set_mode(ISP::IspRuntimeScene_E enRuntimeScene)
{
    if (!m_bInitialized)
    {
        return ERR_UNINIT;
    }
    if (!is_supported_runtime_scene(enRuntimeScene))
    {
        return ERR_UNSUPPORT;
    }

    /* memory: 只借用CIspControl的AIQ上下文，场景管理器不负责释放。 */
    rk_aiq_sys_ctx_t *pstAiqContext = CIspControl::instance()->get_aiq_ctx();
    if (pstAiqContext == nullptr)
    {
        return ERR_UNINIT;
    }

    /* step: 按运行场景选择IQ子场景并真实调用RK API，禁止以无动作OK掩盖场景资源失败。 */
    const int nRet = rk_aiq_uapi2_sysctl_switch_scene(pstAiqContext, RK_SCENE_MAIN, to_rk_sub_scene(enRuntimeScene));
    if (nRet != XCAM_RETURN_NO_ERROR)
    {
        dlog_error("RV1126B切换IQ场景失败, runtime_scene:%d, ret:%d", static_cast<int>(enRuntimeScene), nRet);
        return static_cast<int>(nRet);
    }

#if CAP_ISP_IR_SWITCH
    /* step: 红外机型随场景同步灰度模式：本机灯与IR-CUT由业务层自管，AIQ的CPSL联动
     * 无法感知真实灯态，因此显式ON/OFF；IR-CUT处于夜间位的场景切黑白，
     * 退出时切回彩色，每次场景应用都会重设，禁止以无动作OK掩盖灰度切换失败。 */
    const int nGrayRet = rk_aiq_uapi2_setGrayMode(pstAiqContext, to_rk_gray_mode(enRuntimeScene));
    if (nGrayRet != XCAM_RETURN_NO_ERROR)
    {
        dlog_error("RV1126B设置灰度模式失败, runtime_scene:%d, ret:%d", static_cast<int>(enRuntimeScene), nGrayRet);
        return static_cast<int>(nGrayRet);
    }
#endif

    m_enCurrentRuntimeScene = enRuntimeScene;
    return OK;
}

ISP::IspRuntimeScene_E CSceneParamManager::scene_get_mode() const
{
    return m_enCurrentRuntimeScene;
}

bool CSceneParamManager::scene_deinit()
{
    m_bInitialized = false;
    m_enCurrentRuntimeScene = ISP::IspRuntimeScene_E::DAY;
    return true;
}
