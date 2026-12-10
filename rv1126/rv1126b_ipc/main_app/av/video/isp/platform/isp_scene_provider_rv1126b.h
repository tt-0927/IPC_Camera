/**
 * @FilePath     : isp_scene_provider_rv1126b.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-07-22 15:30:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-08-11 13:39:13
 * @Description  : RV1126B ISP场景适配端口声明
 */

#pragma once

#include "isp_platform_adapters.h"

/**
 * @brief RV1126B ISP场景适配端口。
 * @note 适配器只转发共享场景生命周期；IQ场景由场景管理器映射，3882H的NIGHT_WHITE调用normal/light，
 *       其他场景按机型映射；本类不直接控制白光或IR-CUT。
 */
class CIspSceneProviderRv1126b : public IIspSceneProvider
{
public:
    /**
     * @brief   : 构造RV1126B场景适配器
     * @return   {void}
     */
    CIspSceneProviderRv1126b() = default;
    /**
     * @brief   : 销毁RV1126B场景适配器
     * @return   {void}
     */
    ~CIspSceneProviderRv1126b() override = default;

    /**
     * @brief   : 初始化RK场景资源管理器
     * @return   {int} OK：成功，非OK：RK AIQ尚未就绪
     */
    int init() override;
    /**
     * @brief   : 释放RK场景资源管理器
     * @return   {int} OK：成功，非OK：释放失败
     */
    int deinit() override;
    /**
     * @brief   : 应用共享运行场景
     * @param    {ISP::IspRuntimeScene_E} enRuntimeScene：待应用的共享运行场景
     * @return   {int} OK：成功，非OK：场景非法或RK IQ切换失败
     * @note    : IQ子场景映射由CSceneParamManager按机型和运行场景决定。
     */
    int apply_scene(ISP::IspRuntimeScene_E enRuntimeScene) override;
};
