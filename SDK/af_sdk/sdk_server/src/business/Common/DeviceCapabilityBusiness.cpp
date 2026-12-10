/**
 * @file DeviceCapabilityBusiness.cpp
 * @author tianl (tianl@kfb.cn)
 * @date 2025-01-30
 *
 * @brief 设备能力集业务实现
 */

#include "DeviceCapabilityBusiness.h"
#include "NetTVSDKHttpUrl.h"
#ifndef BU_SJGZ_EXCLUDE
#include "BG6_ZHSJ/BU_SJGZ/IpcBusiness.h"
#endif

std::string CDeviceCapabilityBusiness::GetDeviceCapability(const std::string& req_data, const std::string& url_param)
{
    NETSDK_LOG_MESSAGE_DEBUG("GetDeviceCapability url_param: %s", url_param.c_str());

    // 解析URL参数
    int nChannelId = ParseIntParam(url_param, NET_API_PARAM_CHANNEL, NET_API_PARAM_NVRCHN);
    int nCommand = ParseIntParam(url_param, NET_API_PARAM_COMMAND, 0);

    switch (nCommand)
    {
        case NET_CAP_VIDEO_ENCODE:
            return HandleVideoEncode(nChannelId, nCommand);

        // 后续扩展
#ifndef BU_SJGZ_EXCLUDE
        case NET_CAP_OSD:
            return CIpcBusiness::instance()->HandleOsd(nChannelId, nCommand);
#endif
        // case NET_CAP_SMART:
        //     return HandleSmart(nChannelId);
        // case NET_CAP_IMAGE:
        //     return HandleImage(nChannelId);
        case NET_CAP_AUDIO:
             return HandleAudioEncode(nChannelId, nCommand);
        case NET_CAP_SYS:
            return HandleSysCap(nChannelId, nCommand);

        default:
            NETSDK_LOG_MESSAGE_WARN("Unsupported capability nCommand: %d", nCommand);
            return SDKConvert::to_respString(NET_E_CMD_NOT_SUPPORT, nCommand);
    }
}

std::string CDeviceCapabilityBusiness::HandleVideoEncode(int nChannelId, int nCommand)
{
     if (nChannelId < 0)
    {
        NETSDK_LOG_MESSAGE_WARN("HandleVideoEncode: invalid channel=%d", nChannelId);
        return SDKConvert::to_respString(NET_E_INVALID_PARAM, nCommand);
    }

    int nRespCode = NET_E_FAILED;
    NET_VideoEncodeCap_S stCap;
    memset(&stCap, 0, sizeof(NET_VideoEncodeCap_S));

    nRespCode = executeGetVideoEncodeCapCb(nChannelId, &stCap);
    NETSDK_LOG_MESSAGE_INFO("视频编码能力回调结果: channel=%d, ret=%d, streamCount=%d",
                           nChannelId,
                           nRespCode,
                           stCap.uStreamCount);
    for (INT32 nStreamIndex = 0;
         nStreamIndex < stCap.uStreamCount && nStreamIndex < NET_VIDEO_STREAM_MAX;
         ++nStreamIndex)
    {
        const NET_VideoStreamCap_S &stStreamCap = stCap.astStreamCap[nStreamIndex];
        NETSDK_LOG_MESSAGE_INFO("视频码流能力: index=%d, streamType=%d, encodeAbilityNum=%d, encodeTypeNum=%d",
                               nStreamIndex,
                               stStreamCap.uStreamType,
                               stStreamCap.uEncodeAbilityNum,
                               stStreamCap.uEncodeTypeNum);
        for (INT32 nAbilityIndex = 0;
             nAbilityIndex < stStreamCap.uEncodeAbilityNum && nAbilityIndex < NET_VIDEO_ENCODE_TYPE_MAX;
             ++nAbilityIndex)
        {
            const NET_VideoEncodeAbility_S &stAbility = stStreamCap.astEncodeAbility[nAbilityIndex];
            NETSDK_LOG_MESSAGE_INFO("编码复杂度能力: stream=%d, index=%d, codec=%s, codecType=%d, count=%d, values=[%d,%d,%d], default=%u",
                                   nStreamIndex,
                                   nAbilityIndex,
                                   stAbility.strVideoCodec,
                                   stAbility.enVideoCodec,
                                   stAbility.nEncodeComplexityNum,
                                   stAbility.anEncodeComplexity[0],
                                   stAbility.anEncodeComplexity[1],
                                   stAbility.anEncodeComplexity[2],
                                   stAbility.nDefaultComplexity);
        }
    }
    if (nRespCode != NET_E_SUCCEED)
    {
        NETSDK_LOG_MESSAGE_DEBUG("视频编码能力集回调执行失败! ret=%d", nRespCode);
    }

    return SDKConvert::to_respString(nRespCode, nCommand, nChannelId, stCap);
}

std::string CDeviceCapabilityBusiness::HandleAudioEncode(int nChannelId, int nCommand)
{
    if (nChannelId < 0)
    {
        NETSDK_LOG_MESSAGE_WARN("HandleAudioEncode: invalid channel=%d", nChannelId);
        return SDKConvert::to_respString(NET_E_INVALID_PARAM, nCommand);
    }

    int nRespCode = NET_E_FAILED;
    NET_AudioCap_S stCap;
    memset(&stCap, 0, sizeof(NET_AudioCap_S));

    nRespCode = executeGetAudioCapCb(nChannelId, &stCap);
    if (nRespCode != NET_E_SUCCEED)
    {
        NETSDK_LOG_MESSAGE_DEBUG("音频编码能力集回调执行失败! ret=%d", nRespCode);
    }

    return SDKConvert::to_respString(nRespCode, nCommand, nChannelId, stCap);
}

std::string CDeviceCapabilityBusiness::HandleSysCap(int nChannelId, int nCommand)
{
    if (nChannelId < 0)
    {
        NETSDK_LOG_MESSAGE_WARN("HandleSysCap: invalid channel=%d", nChannelId);
        return SDKConvert::to_respString(NET_E_INVALID_PARAM, nCommand);
    }

    int nRespCode = NET_E_FAILED;
    NET_SysCapability_S stCap;
    memset(&stCap, 0, sizeof(NET_SysCapability_S));

    nRespCode = executeGetSysCapCb(nChannelId, &stCap);
    if (nRespCode != NET_E_SUCCEED)
    {
        NETSDK_LOG_MESSAGE_DEBUG("系统通用能力集回调执行失败! ret=%d", nRespCode);
    }

    return SDKConvert::to_respString(nRespCode, nCommand, nChannelId, stCap);
}
