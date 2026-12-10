/**
 * @FilePath     : isp_scene.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-07-22 15:30:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-08-11 13:39:13
 * @Description  : RV1126B运行场景资源控制声明
 */

#pragma once

#include <string>

#include "Singleton.h"
#include "isp_runtime_scene.h"

/**
 * @brief RV1126B运行场景资源管理器。
 * @note 白光-only机型各运行场景均调用RK normal/day；TV-3882H的NIGHT_WHITE调用normal/light，
 *       红外/智能补光及关灯夜间场景调用normal/night。IR-CUT处于夜间位的场景同步切灰度，
 *       退出时切回彩色。
 */
class CSceneParamManager : public CSingleton<CSceneParamManager>
{
public:
    /**
     * @brief   : 构造运行场景资源管理器
     * @return  {void}
     */
    CSceneParamManager() = default;
    /**
     * @brief   : 释放运行场景资源管理器
     * @return  {void}
     */
    ~CSceneParamManager();
    friend class CSingleton<CSceneParamManager>;

    /**
     * @brief   : 初始化运行场景资源
     * @param    {const std::string&} strConfigDir：IQ配置目录，仅保留用于接口兼容和日志上下文
     * @return   {bool} true：成功，false：失败
     */
    bool scene_init(const std::string &strConfigDir);
    /**
     * @brief   : 将共享运行场景应用为对应的RK IQ场景
     * @param    {ISP::IspRuntimeScene_E} enRuntimeScene：共享裁决后的运行场景
     * @return   {int} OK：成功，ERR_UNSUPPORT：运行场景不支持，其他：RK调用失败
     * @note    : 白光-only机型的DAY/NIGHT_WHITE/NIGHT_LIGHT_OFF用normal/day；3882H的NIGHT_WHITE用normal/light，
     *             NIGHT_IR/NIGHT_SMART/NIGHT_LIGHT_OFF用normal/night。
     */
    int scene_set_mode(ISP::IspRuntimeScene_E enRuntimeScene);
    /**
     * @brief   : 获取最后一次成功下发的共享运行场景
     * @return   {ISP::IspRuntimeScene_E} 当前运行场景
     */
    ISP::IspRuntimeScene_E scene_get_mode() const;
    /**
     * @brief   : 释放运行场景资源
     * @return   {bool} true：成功，false：失败
     */
    bool scene_deinit();

private:
    /* 当前资源生命周期状态；只有true时才允许调用scene_set_mode。 */
    bool m_bInitialized{ false };
    /* 最后成功下发的共享运行场景；IQ子场景由运行场景映射决定。 */
    ISP::IspRuntimeScene_E m_enCurrentRuntimeScene{ ISP::IspRuntimeScene_E::DAY };
};
