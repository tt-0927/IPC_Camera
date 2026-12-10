/**
 * @file DeviceCapabilityBusiness.h
 * @author tianl (tianl@kfb.cn)
 * @date 2025-01-30
 *
 * @brief 设备能力集业务 - 统一入口，按nCommand分发
 */

#pragma once
#include <string>
#include <functional>

#include "NetTVCapabilityCbExecute.h"
/* 能力集 Convert 位于 sdk_share 公共转换层（只依赖 Json + 接口头，永不裁剪），
   Common 能力集业务保持全量引入：视频/音频/系统能力集不属于 SJGZ 部门业务 */
#include "BG6_ZHSJ/BU_SJGZ/CapabilityInfoConvert.h"
#include "SDKConvert.h"
#include "NetSdkLog.h"
#include "Singleton.h"
#include "UrlParamUtils.h"

class CDeviceCapabilityBusiness : public CSingleton<CDeviceCapabilityBusiness>
{
    CDeviceCapabilityBusiness()
    {

    }
public:

    ~CDeviceCapabilityBusiness()
    {

    }
    friend class CSingleton<CDeviceCapabilityBusiness>;

public:

    /**
     * @brief 获取设备能力集 - 统一入口
     * @param req_data 请求数据(JSON)
     * @param url_param URL参数字符串
     * @return JSON响应字符串
     */
    std::string GetDeviceCapability(const std::string& req_data, const std::string& url_param);

private:
    /**
     * @brief 处理视频编码能力集 (NET_CAP_VIDEO_ENCODE)
     */
    std::string HandleVideoEncode(int nChannelId, int nCommand);

    /**
     * @brief 处理音频编码能力集 (NET_CAP_AUDIO)
     */
    std::string HandleAudioEncode(int nChannelId, int nCommand);

    /**
     * @brief 处理系统通用能力集 (NET_CAP_SYS)
     */
    std::string HandleSysCap(int nChannelId, int nCommand);

};
