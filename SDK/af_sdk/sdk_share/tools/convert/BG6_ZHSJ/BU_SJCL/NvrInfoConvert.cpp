/*
 * @FilePath     : sdk_new/sdk_share/tools/convert/BG6_ZHSJ/BU_SJCL/NvrInfoConvert.cpp
 * @Author       : ITC
 * @Date         : 2026-08-21
 * @LastEditors  : qinjt@kfb.cn
 * @LastEditTime : 2026-12-08 09:33:30
 * @Description  : NVR 侧杂项转换
 *                 收口 抓拍/人脸/对讲/人流/AI 分析配置等 NVR 侧非纯报警结构体。
 */

#include "NvrInfoConvert.h"
#include "AlarmInfoConvert.h"
#include "Base64Util.h"
#include "SDKConvert.h"

#include <algorithm>
#include <vector>
#include <cstring>
#include <string>

namespace SDKConvert
{

static UINT32 clamp_time_count(UINT32 uCount)
{
    return (uCount > NET_PLAN_TIME_SECTION_NUM_ADAY) ? NET_PLAN_TIME_SECTION_NUM_ADAY : uCount;
}

static void JsonToFloatArray(Json::Object* pRootJson, const char* pstrKey, FLOAT* pfValues, int nMaxCount)
{
    Json::Object* pArray = Json::get(pRootJson, pstrKey);
    if (!pArray)
    {
        return;
    }

    int nSize = Json::Array::size(pArray);
    for (int i = 0; i < nSize && i < nMaxCount; i++)
    {
        Json::Object* pItem = Json::Array::get(pArray, i);
        if (pItem)
        {
            double dVal = 0.0;
            Json::Value::get(pItem, dVal);
            pfValues[i] = (FLOAT)dVal;
        }
    }
}

static void FloatArrayToJson(Json::Object* pRootJson, const char* pstrKey, const FLOAT* pfValues, int nCount, int nMaxCount)
{
    Json::Object* pArray = Json::Array::init();
    if (nCount > nMaxCount)
    {
        nCount = nMaxCount;
    }
    for (int i = 0; i < nCount; i++)
    {
        Json::Array::add(pArray, static_cast<float>(pfValues[i]));
    }
    Json::add(pRootJson, pstrKey, pArray);
}


/* ===================== 告警抓图相关 ============================== */

void deal(Json::Object *pRootJson, NET_CaptureTime_S &stInfo, bool bOutStruct)
{
    if (!pRootJson)
        return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "StartTime", stInfo.nStartTime);
    convert.field(pRootJson, "EndTime", stInfo.nEndTime);
}


void deal(Json::Object *pRootJson, NET_CaptureDaySchedule_S &stInfo, bool bOutStruct)
{
    if (!pRootJson)
        return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    if (bOutStruct)
        std::memset(&stInfo, 0, sizeof(stInfo));
    convert.field(pRootJson, "DayOfWeek", stInfo.nDayOfWeek);
    convert.field(pRootJson, "TimeCount", stInfo.udwTimeCount);

    if (bOutStruct)
    {
        UINT32 i = 0;
        UINT32 nTimeCount = clamp_time_count(stInfo.udwTimeCount);
        stInfo.udwTimeCount = nTimeCount;
        Json::Object *pTimes = Json::get(pRootJson, "Times");
        if (!pTimes)
            return;

        for (i = 0; i < nTimeCount; ++i)
        {
            std::string strKey = std::to_string(i);
            Json::Object *pTime = Json::get(pTimes, strKey.c_str());
            if (pTime)
                deal(pTime, stInfo.astTimes[i], true);
        }
    }
    else
    {
        UINT32 i = 0;
        UINT32 nTimeCount = clamp_time_count(stInfo.udwTimeCount);
        Json::Object *pTimes = Json::init();
        if (!pTimes)
            return;

        for (i = 0; i < nTimeCount; ++i)
        {
            std::string strKey = std::to_string(i);
            Json::Object *pTime = Json::init();
            if (!pTime)
                continue;
            deal(pTime, stInfo.astTimes[i], false);
            Json::add(pTimes, strKey.c_str(), pTime);
        }
        Json::add(pRootJson, "Times", pTimes);
    }
}


void deal(Json::Object *pRootJson, NET_CapturePlanInfo_S &stInfo, bool bOutStruct)
{
    if (!pRootJson)
        return;

    if (bOutStruct)
    {
        UINT32 i = 0;
        std::memset(&stInfo, 0, sizeof(stInfo));
        Json::Object *pDays = Json::get(pRootJson, "DaySchedules");
        if (!pDays)
            return;

        for (i = 0; i < NET_PLAN_DAY_NUM_AWEEK; ++i)
        {
            std::string strKey = std::to_string(i);
            Json::Object *pDay = Json::get(pDays, strKey.c_str());
            if (pDay)
                SDKConvert::deal(pDay, stInfo.astDaySchedules[i], true);
        }
    }
    else
    {
        UINT32 i = 0;
        Json::Object *pDays = Json::init();
        if (!pDays)
            return;

        for (i = 0; i < NET_PLAN_DAY_NUM_AWEEK; ++i)
        {
            std::string strKey = std::to_string(i);
            Json::Object *pDay = Json::init();
            if (!pDay)
                continue;
            deal(pDay, stInfo.astDaySchedules[i], false);
            Json::add(pDays, strKey.c_str(), pDay);
        }
        Json::add(pRootJson, "DaySchedules", pDays);
    }
}


void deal(Json::Object *pRootJson, NET_CaptureConfig_S &stInfo, bool bOutStruct)
{
    if (!pRootJson)
        return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    if (bOutStruct)
    std::memset(&stInfo, 0, sizeof(stInfo));
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "PictureFormat", stInfo.enPictureFormat);
    convert.field(pRootJson, "Width", stInfo.nWidth);
    convert.field(pRootJson, "Height", stInfo.nHeight);
    convert.field(pRootJson, "ImageQuality", stInfo.enImageQuality);
    convert.field(pRootJson, "Interval", stInfo.unInterval);
    convert.field(pRootJson, "TimeUnit", stInfo.enTimeUnit);
    convert.field(pRootJson, "Number", stInfo.unNumber);
}


void deal(Json::Object *pRootJson, NET_CaptureParamInfo_S &stInfo, bool bOutStruct)
{
    if (!pRootJson)
        return;

    if (bOutStruct)
    {
        std::memset(&stInfo, 0, sizeof(stInfo));
        Json::Object *pTimingCfg = Json::get(pRootJson, "CaptureTimingConfig");
        Json::Object *pEventCfg = Json::get(pRootJson, "CaptureEventConfig");
        if (pTimingCfg)
            deal(pTimingCfg, stInfo.stCaptureTimingConfig, true);
        if (pEventCfg)
            deal(pEventCfg, stInfo.stCaptureEventConfig, true);
    }
    else
    {
        Json::Object *pTimingCfg = Json::init();
        Json::Object *pEventCfg = Json::init();
        if (pTimingCfg)
        {
            deal(pTimingCfg, stInfo.stCaptureTimingConfig, false);
            Json::add(pRootJson, "CaptureTimingConfig", pTimingCfg);
        }
        if (pEventCfg)
        {
            deal(pEventCfg, stInfo.stCaptureEventConfig, false);
            Json::add(pRootJson, "CaptureEventConfig", pEventCfg);
        }
    }
}


/* ===================== 对讲相关 ============================== */

void deal(Json::Object* pRootJson, NET_TalkbackStateInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sdp", stInfo.strSdp);
    convert.field(pRootJson, "Url", stInfo.strUrl);
    convert.field(pRootJson, "LocalIp", stInfo.strLocalIP);
}


void deal(Json::Object* pRootJson, NET_TalkbackStreamInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Host", stInfo.strHost);
    convert.field(pRootJson, "Port", stInfo.nPort);
    convert.field(pRootJson, "ChnId", stInfo.nChnId);
    convert.field(pRootJson, "UserId", stInfo.nUserID);
    convert.field(pRootJson, "IsMainStream", stInfo.bMainStream);
    convert.field(pRootJson, "Protocol", stInfo.strProtocol);
    convert.field(pRootJson, "StartTime", stInfo.strStartTime);
    convert.field(pRootJson, "EndTime", stInfo.strEndTime);
    convert.field(pRootJson, "Filename", stInfo.strFileName);
}


void deal(Json::Object* pRootJson, NET_ReplayTalkbackInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "NvrIp", stInfo.strNvrIp);
    convert.field(pRootJson, "RemoteIp", stInfo.strRemoteIp);
    convert.structure(pRootJson, "IpcInfo", stInfo.stIPCInfo);
}


void deal(Json::Object* pRootJson, NET_VoiceComAudioCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Format", stInfo.enFormat);
    convert.field(pRootJson, "SampleRate", stInfo.uSampleRate);
    convert.field(pRootJson, "BitDepth", stInfo.uBitDepth);
    convert.field(pRootJson, "Channels", stInfo.uChannels);
    convert.field(pRootJson, "FrameIntervalMs", stInfo.uFrameIntervalMs);
    convert.field(pRootJson, "FrameBytes", stInfo.uFrameBytes);
    convert.field(pRootJson, "BitRate", stInfo.uBitRate);
    convert.field(pRootJson, "LittleEndian", stInfo.bLittleEndian);
}


/* ===================== 人脸相关 ============================== */

void deal(Json::Object* pRootJson, NET_FaceCaptureRegion_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "PointCount", stInfo.uPointCount);

    if (bOutStruct)
    {
        JsonToFloatArray(pRootJson, "PointX", stInfo.afPointX, 32);
        JsonToFloatArray(pRootJson, "PointY", stInfo.afPointY, 32);
    }
    else
    {
        FloatArrayToJson(pRootJson, "PointX", stInfo.afPointX, stInfo.uPointCount, 32);
        FloatArrayToJson(pRootJson, "PointY", stInfo.afPointY, stInfo.uPointCount, 32);
    }
}


void deal(Json::Object* pRootJson, NET_FaceCaptureRule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);

    convert.field(pRootJson, "ShieldRegionCount", stInfo.uShieldRegionCount);
    if (bOutStruct)
    {
        Json::Object* pShieldRegions = Json::get(pRootJson, "ShieldRegion");
        if (pShieldRegions)
        {
            int nCount = stInfo.uShieldRegionCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRegion = Json::get(pShieldRegions, strKey);
                if (pRegion)
                {
                    deal(pRegion, stInfo.astShieldRegion[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pShieldRegions = Json::init();
        int nCount = stInfo.uShieldRegionCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRegion = Json::init();
            deal(pRegion, stInfo.astShieldRegion[i], bOutStruct);
            Json::add(pShieldRegions, std::to_string(i).c_str(), pRegion);
        }
        Json::add(pRootJson, "ShieldRegion", pShieldRegions);
    }

    convert.field(pRootJson, "MinIpdRectLeft", stInfo.nMinIpdRectLeft);
    convert.field(pRootJson, "MinIpdRectTop", stInfo.nMinIpdRectTop);
    convert.field(pRootJson, "MinIpdRectRight", stInfo.nMinIpdRectRight);
    convert.field(pRootJson, "MinIpdRectBottom", stInfo.nMinIpdRectBottom);
    convert.field(pRootJson, "MinWidth", stInfo.nMinWidth);
    convert.field(pRootJson, "MinHeight", stInfo.nMinHeight);
    convert.field(pRootJson, "MaxWidth", stInfo.nMaxWidth);
    convert.field(pRootJson, "MaxHeight", stInfo.nMaxHeight);
    convert.field(pRootJson, "Interval", stInfo.nInterval);
}


void deal(Json::Object* pRootJson, NET_FaceCaptureInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "CaptureEnable", stInfo.bCaptureEnable);
    convert.field(pRootJson, "AttributeAnalysisEnable", stInfo.bAttributeAnalysisEnable);
    convert.field(pRootJson, "DynamicAnalysisEnable", stInfo.bDynamicAnalysisEnable);
    convert.field(pRootJson, "FaceExpressionEnable", stInfo.bFaceExpressionEnable);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_FaceCompareInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageSuccessMode", stInfo.stLinkageListSuccess);
    convert.structure(pRootJson, "LinkageFailMode", stInfo.stLinkageListFail);
}


void deal(Json::Object* pRootJson, NET_FaceLibInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "LibId", stInfo.strFaceLibName);          /* 原名(添加/删除/修改共用, Add/Del 使用) */
    convert.field(pRootJson, "LibId_new", stInfo.strFaceLibNameNew);   /* 修改目标库(重命名)新名 */
    convert.field(pRootJson, "TotalFace", stInfo.nTotalFace);
    convert.field(pRootJson, "NormalNum", stInfo.nNormalNum);
    convert.field(pRootJson, "AbnormalNum", stInfo.nAbnormalNum);
}


void deal(Json::Object* pRootJson, NET_FaceLibList_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "TargetLibCount", stInfo.nTargetLibCount);
    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "TargetLibInfos");
        int nSize = Json::Array::size(pArray);
        if (nSize > NET_FACE_LIB_MAX_NUM)
        {
            nSize = NET_FACE_LIB_MAX_NUM;
        }
        stInfo.nTargetLibCount = nSize;
        for (int i = 0; i < nSize; ++i)
        {
            Json::Object* pItem = Json::Array::get(pArray, i);
            if (pItem)
            {
                deal(pItem, stInfo.astTargetLibInfos[i], bOutStruct);
            }
        }
    }
    else
    {
        Json::Object* pArray = Json::Array::init();
        int nCount = stInfo.nTargetLibCount;
        if (nCount > NET_FACE_LIB_MAX_NUM)
        {
            nCount = NET_FACE_LIB_MAX_NUM;
        }
        for (int i = 0; i < nCount; ++i)
        {
            Json::Object* pItem = Json::init();
            deal(pItem, stInfo.astTargetLibInfos[i], bOutStruct);
            Json::Array::add(pArray, pItem);
        }
        Json::add(pRootJson, "TargetLibInfos", pArray);
    }
}


void deal(Json::Object* pRootJson, NET_FaceIdInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "IdCount", stInfo.nIdCount);
    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "Ids");
        int nSize = Json::Array::size(pArray);
        if (nSize > NET_FACE_ID_MAX_NUM)
        {
            nSize = NET_FACE_ID_MAX_NUM;
        }
        stInfo.nIdCount = nSize;
        for (int i = 0; i < nSize; ++i)
        {
            Json::Object* pItem = Json::Array::get(pArray, i);
            if (pItem)
            {
                Json::Value::get(pItem, stInfo.anIds[i]);
            }
        }
    }
    else
    {
        Json::Object* pArray = Json::Array::init();
        int nCount = stInfo.nIdCount;
        if (nCount > NET_FACE_ID_MAX_NUM)
        {
            nCount = NET_FACE_ID_MAX_NUM;
        }
        if (nCount < 0)
        {
            nCount = 0;
        }
        for (int i = 0; i < nCount; ++i)
        {
            Json::Array::add(pArray, stInfo.anIds[i]);
        }
        Json::add(pRootJson, "Ids", pArray);
    }
}


void deal(Json::Object* pRootJson, NET_FaceInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Id", stInfo.nId);
    convert.field(pRootJson, "LibId", stInfo.strFaceLibName);
    convert.field(pRootJson, "Name", stInfo.strName);
    convert.field(pRootJson, "PhoneNum", stInfo.strPhoneNum);
    convert.field(pRootJson, "PicPath", stInfo.strPicPath);
    convert.field(pRootJson, "PicType", stInfo.strPicType);
    convert.field(pRootJson, "PicSize", stInfo.nPicSize);
    convert.field(pRootJson, "PicDate", stInfo.strPicDate);
    convert.field(pRootJson, "ModelState", stInfo.nModelState);
    convert.field(pRootJson, "RatingLevel", stInfo.nRatingLevel);
}


void deal(Json::Object* pRootJson, NET_FaceInfoList_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "LibId", stInfo.strFaceLibName);
    convert.field(pRootJson, "FaceInfoCount", stInfo.nFaceInfoCount);
    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "FaceInfos");
        int nSize = Json::Array::size(pArray);
        if (nSize > NET_FACE_INFO_MAX_NUM)
        {
            nSize = NET_FACE_INFO_MAX_NUM;
        }
        stInfo.nFaceInfoCount = nSize;
        for (int i = 0; i < nSize; ++i)
        {
            Json::Object* pItem = Json::Array::get(pArray, i);
            if (pItem)
            {
                deal(pItem, stInfo.astFaceInfos[i], bOutStruct);
            }
        }
    }
    else
    {
        Json::Object* pArray = Json::Array::init();
        int nCount = stInfo.nFaceInfoCount;
        if (nCount > NET_FACE_INFO_MAX_NUM)
        {
            nCount = NET_FACE_INFO_MAX_NUM;
        }
        for (int i = 0; i < nCount; ++i)
        {
            Json::Object* pItem = Json::init();
            deal(pItem, stInfo.astFaceInfos[i], bOutStruct);
            Json::Array::add(pArray, pItem);
        }
        Json::add(pRootJson, "FaceInfos", pArray);
    }
}


/* ===================== 人流统计规则线 ============================== */
void deal(Json::Object* pRootJson, NET_PeopleFlowRuleLine_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "StartPointX", stInfo.fStartPointX);
    convert.field(pRootJson, "StartPointY", stInfo.fStartPointY);
    convert.field(pRootJson, "EndPointX", stInfo.fEndPointX);
    convert.field(pRootJson, "EndPointY", stInfo.fEndPointY);
    convert.field(pRootJson, "Direction", stInfo.nDirection);
}


/* ===================== 单档人数报警配置 ============================== */
void deal(Json::Object* pRootJson, NET_PeopleAlarmRule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Threshold", stInfo.nThreshold);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


/* ===================== 三级人数报警配置 ============================== */
void deal(Json::Object* pRootJson, NET_PeopleAlarmConfig_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.structure(pRootJson, "Normal", stInfo.stNormal);
    convert.structure(pRootJson, "Medium", stInfo.stMedium);
    convert.structure(pRootJson, "Severe", stInfo.stSevere);
}


/* ===================== 定时清零配置 ============================== */
void deal(Json::Object* pRootJson, NET_StatisticsResetConfig_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Hour", stInfo.nHour);
    convert.field(pRootJson, "Minute", stInfo.nMinute);
}


/* ===================== 人流统计配置 ============================== */
void deal(Json::Object* pRootJson, NET_PeopleFlowStatisticsCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "RuleLine", stInfo.stRuleLine);
    convert.field(pRootJson, "PointCount", stInfo.uPointCount);

    if (bOutStruct)
    {
        JsonToFloatArray(pRootJson, "PointX", stInfo.afPointX, 32);
        JsonToFloatArray(pRootJson, "PointY", stInfo.afPointY, 32);
    }
    else
    {
        FloatArrayToJson(pRootJson, "PointX", stInfo.afPointX, stInfo.uPointCount, 32);
        FloatArrayToJson(pRootJson, "PointY", stInfo.afPointY, stInfo.uPointCount, 32);
    }

    convert.field(pRootJson, "ReportInterval", stInfo.nReportInterval);
    convert.field(pRootJson, "StatisticsType", stInfo.enStatisticsType);
    convert.structure(pRootJson, "TimedReset", stInfo.stTimedReset);
    convert.structure(pRootJson, "StayAlarm", stInfo.stStayAlarm);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
}


/* ===================== 人员密度检测配置 ============================== */
void deal(Json::Object* pRootJson, NET_PeopleDensityDetectionCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.field(pRootJson, "PointCount", stInfo.uPointCount);

    if (bOutStruct)
    {
        JsonToFloatArray(pRootJson, "PointX", stInfo.afPointX, 32);
        JsonToFloatArray(pRootJson, "PointY", stInfo.afPointY, 32);
    }
    else
    {
        FloatArrayToJson(pRootJson, "PointX", stInfo.afPointX, stInfo.uPointCount, 32);
        FloatArrayToJson(pRootJson, "PointY", stInfo.afPointY, stInfo.uPointCount, 32);
    }

    convert.field(pRootJson, "ReportInterval", stInfo.nReportInterval);
    convert.structure(pRootJson, "DensityAlarm", stInfo.stDensityAlarm);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
}


void deal(Json::Object* pRootJson, NET_ManholeCoverAbnormalCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_SleepOnDutyCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_ElectricVehicleInElevatorCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    Json::Object *pRule = Json::get(pRootJson, "Rule");
    if (bOutStruct)
    {
        if (pRule)
        {
            convert.field(pRule, "TimeThreshold", stInfo.nTimeThreshold);
            convert.field(pRule, "PointCount", stInfo.uPointCount);
            JsonToFloatArray(pRule, "PointX", stInfo.afPointX, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
            JsonToFloatArray(pRule, "PointY", stInfo.afPointY, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
            convert.structure(pRule, stInfo.stRule);
        }
    }
    else
    {
        pRule = Json::init();
        convert.field(pRule, "TimeThreshold", stInfo.nTimeThreshold);
        convert.field(pRule, "PointCount", stInfo.uPointCount);
        FloatArrayToJson(pRule, "PointX", stInfo.afPointX, stInfo.uPointCount, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
        FloatArrayToJson(pRule, "PointY", stInfo.afPointY, stInfo.uPointCount, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
        convert.structure(pRule, stInfo.stRule);
        Json::add(pRootJson, "Rule", pRule);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_PersonFallDownCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
    
    if (bOutStruct)
    {
        convert.field(pRootJson, "PointCount", stInfo.uPointCount);
        JsonToFloatArray(pRootJson, "PointX", stInfo.afPointX, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
        JsonToFloatArray(pRootJson, "PointY", stInfo.afPointY, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
    }
    else
    {
        convert.field(pRootJson, "PointCount", stInfo.uPointCount);
        FloatArrayToJson(pRootJson, "PointX", stInfo.afPointX, stInfo.uPointCount, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
        FloatArrayToJson(pRootJson, "PointY", stInfo.afPointY, stInfo.uPointCount, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
    }
}


void deal(Json::Object* pRootJson, NET_ConstructionOccupyRoadCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_CongestionCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_LicensePlateRecognitionCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_HighAltitudeSeatbeltCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_SafetyHelmetCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_PersonFallCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_PhoneUsageCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_SmokingCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_OpenFlameCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_BareSoilCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_HoleProtectionBarCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_ReflectiveClothingCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_PetRecognitionInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "DynamicAnalysisEnable", stInfo.bDynamicAnalysisEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_FlowHeatStatisticsCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_BarCounterHygieneRegion_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Name", stInfo.strName);
    convert.field(pRootJson, "PointCount", stInfo.uPointCount);
    if (bOutStruct)
    {
        JsonToFloatArray(pRootJson, "PointX", stInfo.afPointX, 32);
        JsonToFloatArray(pRootJson, "PointY", stInfo.afPointY, 32);
    }
    else
    {
        FloatArrayToJson(pRootJson, "PointX", stInfo.afPointX, stInfo.uPointCount, 32);
        FloatArrayToJson(pRootJson, "PointY", stInfo.afPointY, stInfo.uPointCount, 32);
    }
}

void deal(Json::Object* pRootJson, NET_BarCounterHygieneCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.field(pRootJson, "RuleCount", stInfo.nRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            INT32 nCount = stInfo.nRuleCount;
            if (nCount > NET_BAR_COUNTER_HYGIENE_RULE_MAX)
            {
                nCount = NET_BAR_COUNTER_HYGIENE_RULE_MAX;
            }
            for (INT32 i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        INT32 nCount = stInfo.nRuleCount;
        if (nCount > NET_BAR_COUNTER_HYGIENE_RULE_MAX)
        {
            nCount = NET_BAR_COUNTER_HYGIENE_RULE_MAX;
        }
        for (INT32 i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            std::string strKey = std::to_string(i);
            Json::add(pRules, strKey.c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_PeopleCountingCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_RegionStayCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_DamageDetectCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "DynamicAnalysisEnable", stInfo.bDynamicAnalysisEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_PackageZoneCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "DynamicAnalysisEnable", stInfo.bDynamicAnalysisEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_ShelfPlacementRule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Name", stInfo.strName);
    convert.field(pRootJson, "PointCount", stInfo.uPointCount);
    if (bOutStruct)
    {
        JsonToFloatArray(pRootJson, "PointX", stInfo.afPointX, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
        JsonToFloatArray(pRootJson, "PointY", stInfo.afPointY, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
    }
    else
    {
        FloatArrayToJson(pRootJson, "PointX", stInfo.afPointX, stInfo.uPointCount, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
        FloatArrayToJson(pRootJson, "PointY", stInfo.afPointY, stInfo.uPointCount, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
    }
}

void deal(Json::Object* pRootJson, NET_ShelfPlacementCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "DynamicAnalysisEnable", stInfo.bDynamicAnalysisEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.field(pRootJson, "RuleCount", stInfo.nRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            INT32 nCount = stInfo.nRuleCount;
            if (nCount > NET_SHELF_PLACEMENT_RULE_MAX)
            {
                nCount = NET_SHELF_PLACEMENT_RULE_MAX;
            }
            for (INT32 i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        INT32 nCount = stInfo.nRuleCount;
        if (nCount > NET_SHELF_PLACEMENT_RULE_MAX)
        {
            nCount = NET_SHELF_PLACEMENT_RULE_MAX;
        }
        for (INT32 i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            std::string strKey = std::to_string(i);
            Json::add(pRules, strKey.c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_StorageSlotGoodsCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "DynamicAnalysisEnable", stInfo.bDynamicAnalysisEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_EmptyPalletCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "DynamicAnalysisEnable", stInfo.bDynamicAnalysisEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_WorkUniformCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "DynamicAnalysisEnable", stInfo.bDynamicAnalysisEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}



void deal(Json::Object* pRootJson, NET_ClimbFenceInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_DimissionInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_IllegalLaneInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_RetrogradeInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_NonmotorVehicleIntrusionInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_OccupationEmergencyInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_PedestrianIntrusionInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_SmokeFireCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_RoadPondingCfg_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void deal(Json::Object* pRootJson, NET_FaceCaptureOverlayInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "DeviceID", stInfo.nDeviceID);
    convert.field(pRootJson, "MonitoryPointInfo", stInfo.strMonitoryPointInfo);
    convert.field(pRootJson, "OverlayDeviceID", stInfo.bOverlayDeviceID);
    convert.field(pRootJson, "OverlayCaptureTime", stInfo.bOverlayCaptureTime);
    convert.field(pRootJson, "OverlayMonitoryPointInfo", stInfo.bOverlayMonitoryPointInfo);
    convert.field(pRootJson, "FontColor", stInfo.enFontColor);
    convert.field(pRootJson, "FontColorStr", stInfo.strFontColor);
}


/* ===== 设备状态/通道名/透明通道/串口 ===== */

void deal(Json::Object* pRootJson, NET_DeviceStatusInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "nCpuUsage", stInfo.nCpuUsage);
    convert.field(pRootJson, "nMemoryUsage", stInfo.nMemoryUsage);
    convert.field(pRootJson, "nDiskCount", stInfo.nDiskCount);
    convert.field(pRootJson, "nAbnormalDiskCount", stInfo.nAbnormalDiskCount);
    convert.field(pRootJson, "nChannelCount", stInfo.nChannelCount);
    convert.field(pRootJson, "nOnlineChannelCount", stInfo.nOnlineChannelCount);
    convert.field(pRootJson, "nNetworkCount", stInfo.nNetworkCount);
    
    /* nNetworkStatus 数组序列化 */
    if (bOutStruct)
    {
        std::vector<int> vec;
        Json::Object* pArr = Json::get(pRootJson, "nNetworkStatus");
        if (pArr) Json::Array::get(pArr, vec);
        for (int i = 0; i < 4; ++i)
            stInfo.nNetworkStatus[i] = (i < (int)vec.size()) ? vec[i] : 0;
    }
    else
    {
        Json::Object* pArr = Json::Array::init();
        for (int i = 0; i < stInfo.nNetworkCount && i < 4; ++i)
            Json::Array::add(pArr, stInfo.nNetworkStatus[i]);
        Json::add(pRootJson, "nNetworkStatus", pArr);
    }
    
    convert.field(pRootJson, "nRecordStatus", stInfo.nRecordStatus);
}

void deal(Json::Object* pRootJson, NET_ChannelNameInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "uChannel", stInfo.uChannel);
    convert.field(pRootJson, "szChannelName", stInfo.strChannelName);
}

void deal(Json::Object* pRootJson, NET_TransparentChannel_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "nChannelIndex", stInfo.nChannelIndex);
    convert.field(pRootJson, "nSerialPortIndex", stInfo.nSerialPortIndex);
    convert.field(pRootJson, "nBaudRate", stInfo.nBaudRate);
}

void deal(Json::Object* pRootJson, NET_TransparentData_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "nChannelIndex", stInfo.nChannelIndex);
    convert.field(pRootJson, "uDataLen", stInfo.uDataLen);
    /* byData 按字符串往返 */
    if (bOutStruct)
    {
        std::string strData;
        if (Json::get(pRootJson, "byData", strData))
        {
            size_t copyLen = (std::min)(strData.size(), sizeof(stInfo.byData));
            std::memcpy(stInfo.byData, strData.c_str(), copyLen);
            stInfo.uDataLen = static_cast<UINT32>(copyLen);
        }
    }
    else
    {
        UINT32 uDataLen = (std::min)(stInfo.uDataLen, static_cast<UINT32>(sizeof(stInfo.byData)));
        if (uDataLen > 0)
        {
            std::string strData(reinterpret_cast<const char*>(stInfo.byData), uDataLen);
            Json::add(pRootJson, "byData", strData);
        }
    }
}

void deal(Json::Object* pRootJson, NET_SerialPortParam_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "nPortIndex", stInfo.nPortIndex);
    convert.field(pRootJson, "nBaudRate", stInfo.nBaudRate);
    convert.field(pRootJson, "nDataBits", stInfo.nDataBits);
    convert.field(pRootJson, "nStopBits", stInfo.nStopBits);
    convert.field(pRootJson, "nParity", stInfo.nParity);
    convert.field(pRootJson, "nFlowControl", stInfo.nFlowControl);
}

void deal(Json::Object* pRootJson, NET_SerialData_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "nPortIndex", stInfo.nPortIndex);
    convert.field(pRootJson, "uDataLen", stInfo.uDataLen);
    /* byData 按字符串往返 */
    if (bOutStruct)
    {
        std::string strData;
        if (Json::get(pRootJson, "byData", strData))
        {
            size_t copyLen = (std::min)(strData.size(), sizeof(stInfo.byData));
            std::memcpy(stInfo.byData, strData.c_str(), copyLen);
            stInfo.uDataLen = static_cast<UINT32>(copyLen);
        }
    }
    else
    {
        UINT32 uDataLen = (std::min)(stInfo.uDataLen, static_cast<UINT32>(sizeof(stInfo.byData)));
        if (uDataLen > 0)
        {
            std::string strData(reinterpret_cast<const char*>(stInfo.byData), uDataLen);
            Json::add(pRootJson, "byData", strData);
        }
    }
}

/* ===================== 抓图 / 录像锁定 / 强制I帧（580~584） ============================== */

/* 抓图图片数据按 Base64 编码往返：固定 1MB 数组 + 实际长度字段。
 * 输出（结构→JSON）只编码实际长度范围内的字节，避免传输 1MB 空数据。
 * 输入（JSON→结构）按 Base64 解码后拷贝，长度截断到数组容量。 */
static void CapturePicBase64Field(Json::Object* pRootJson,
                                  const std::string& strKey,
                                  BYTE (&byArr)[NET_PIC_DATA_MAX_LEN],
                                  UINT32& uLen,
                                  bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    if (bOutStruct)
    {
        uLen = 0;
        std::string strB64;
        if (Json::get(pRootJson, strKey, strB64) && !strB64.empty())
        {
            std::vector<unsigned char> vecDecoded;
            if (SDKConvert::Base64Decode(strB64, vecDecoded))
            {
                size_t uCopyLen = (std::min)(vecDecoded.size(),
                                            static_cast<size_t>(NET_PIC_DATA_MAX_LEN));
                if (uCopyLen > 0)
                {
                    std::memcpy(byArr, vecDecoded.data(), uCopyLen);
                }
                uLen = static_cast<UINT32>(uCopyLen);
            }
        }
        return;
    }

    UINT32 uImageLen = uLen;
    if (uImageLen > static_cast<UINT32>(NET_PIC_DATA_MAX_LEN))
    {
        uImageLen = static_cast<UINT32>(NET_PIC_DATA_MAX_LEN);
    }
    if (uImageLen > 0)
    {
        std::string strB64 = SDKConvert::Base64Encode(
            reinterpret_cast<const unsigned char*>(byArr),
            static_cast<size_t>(uImageLen));
        Json::add(pRootJson, strKey, strB64);
    }
}

void deal(Json::Object* pRootJson, NET_CapturePictureInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.nChannel);
    convert.field(pRootJson, "StreamType", stInfo.nStreamType);
    convert.field(pRootJson, "PicFormat", stInfo.nPicFormat);
    convert.field(pRootJson, "OutputType", stInfo.nOutputType);
    convert.field(pRootJson, "ImageQuality", stInfo.nImageQuality);
    convert.field(pRootJson, "FilePath", stInfo.strFilePath);
    /* 图片数据最后处理：依赖 uPicLen，且只在内存输出模式下有效 */
    if (!bOutStruct && stInfo.nOutputType == NET_CAPTURE_OUTPUT_MEMORY)
    {
        CapturePicBase64Field(pRootJson, "PicDataBase64",
                              stInfo.abyPicData, stInfo.uPicLen, bOutStruct);
    }
    else if (bOutStruct)
    {
        CapturePicBase64Field(pRootJson, "PicDataBase64",
                              stInfo.abyPicData, stInfo.uPicLen, bOutStruct);
    }
    convert.field(pRootJson, "PicLen", stInfo.uPicLen);
}

void deal(Json::Object* pRootJson, NET_RecordLockInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.nChannel);
    convert.field(pRootJson, "StartTime", stInfo.strStartTime);
    convert.field(pRootJson, "EndTime", stInfo.strEndTime);
    convert.field(pRootJson, "FileName", stInfo.strFileName);
    convert.field(pRootJson, "LockStatus", stInfo.nLockStatus);
}

void deal(Json::Object* pRootJson, NET_ForceKeyFrameInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.nChannel);
    convert.field(pRootJson, "StreamType", stInfo.nStreamType);
    convert.field(pRootJson, "StreamId", stInfo.strStreamId);
    convert.field(pRootJson, "Result", stInfo.nResult);
    convert.field(pRootJson, "StreamUrl", stInfo.strStreamUrl);
}

/* ---- 平安校园：单区域 + 三档灵敏度事件 ---- */
void deal(Json::Object* pRootJson, NET_ChannelOccupationInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/**
 * @brief 排队拥挤配置的 JSON 双向序列化。
 * @param [in,out] pRootJson JSON 根对象。
 * @param [in,out] stInfo 排队拥挤配置。
 * @param [in] bOutStruct true 表示 JSON 转结构体，false 表示结构体转 JSON。
 * @return 无。
 * @note 多区域事件：条数在 RuleCount，各条规则按下标放在 Rules 对象内。
 */
void deal(Json::Object* pRootJson, NET_QueueCrowdingInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/**
 * @brief 后厨无关人员进入配置的 JSON 双向序列化（无区域字段）。
 * @param [in,out] pRootJson JSON 根对象。
 * @param [in,out] stInfo 后厨无关人员进入配置。
 * @param [in] bOutStruct true 表示结构体转 JSON，false 表示 JSON 转结构体。
 * @return 无。
 */
void deal(Json::Object* pRootJson, NET_KitchenUnrelatedPersonInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/**
 * @brief 门禁异常通行配置的 JSON 双向序列化。
 * @param [in,out] pRootJson JSON 根对象。
 * @param [in,out] stInfo 门禁异常通行配置。
 * @param [in] bOutStruct true 表示结构体转 JSON，false 表示 JSON 转结构体。
 * @return 无。
 */
void deal(Json::Object* pRootJson, NET_AccessControlAbnormalInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/**
 * @brief 社交关系分析配置的 JSON 双向序列化（无区域字段）。
 * @param [in,out] pRootJson JSON 根对象。
 * @param [in,out] stInfo 社交关系分析配置。
 * @param [in] bOutStruct true 表示结构体转 JSON，false 表示 JSON 转结构体。
 * @return 无。
 */
void deal(Json::Object* pRootJson, NET_SocialRelationshipInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/**
 * @brief 后厨穿戴规范配置的 JSON 双向序列化。
 * @param [in,out] pRootJson JSON 根对象。
 * @param [in,out] stInfo 后厨穿戴规范配置。
 * @param [in] bOutStruct true 表示结构体转 JSON，false 表示 JSON 转结构体。
 * @return 无。
 */
void deal(Json::Object* pRootJson, NET_KitchenClothingInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/**
 * @brief 消防设施异常配置的 JSON 双向序列化。
 * @param [in,out] pRootJson JSON 根对象。
 * @param [in,out] stInfo 消防设施异常配置。
 * @param [in] bOutStruct true 表示结构体转 JSON，false 表示 JSON 转结构体。
 * @return 无。
 */
void deal(Json::Object* pRootJson, NET_FireEquipmentAbnormalInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/**
 * @brief 打架斗殴配置的 JSON 双向序列化（含时间阈值）。
 * @param [in,out] pRootJson JSON 根对象。
 * @param [in,out] stInfo 打架斗殴配置。
 * @param [in] bOutStruct true 表示结构体转 JSON，false 表示 JSON 转结构体。
 * @return 无。
 */
void deal(Json::Object* pRootJson, NET_FightDetectionInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.field(pRootJson, "TimeThreshold", stInfo.nTimeThreshold);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/**
 * @brief 鼠患识别配置的 JSON 双向序列化。
 * @param [in,out] pRootJson JSON 根对象。
 * @param [in,out] stInfo 鼠患识别配置。
 * @param [in] bOutStruct true 表示结构体转 JSON，false 表示 JSON 转结构体。
 * @return 无。
 */
void deal(Json::Object* pRootJson, NET_MouseDetectionInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.structure(pRootJson, "Region", stInfo.stRegion);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/* ---- 平安校园：多区域规则事件（RuleCount + Rules[0..3]） ---- */
void deal(Json::Object* pRootJson, NET_ClimbDetectionInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_DangerZoneApproachInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_LongTimeStayInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_DangerZoneStayInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_KeyAreaAbnormalStayInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/* ---- 平安校园：区域规则事件（含单区域与多区域） ---- */
/**
 * @brief 明火离人配置的 JSON 双向序列化。
 * @param [in,out] pRootJson JSON 根对象。
 * @param [in,out] stInfo 明火离人配置。
 * @param [in] bOutStruct true 表示 JSON 转结构体，false 表示结构体转 JSON。
 * @return 无。
 * @note 多区域事件：条数在 RuleCount，各条规则按下标放在 Rules 对象内，不再使用单对象 Rule。
 */
void deal(Json::Object* pRootJson, NET_OpenFlameLeaveInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 4) nCount = 4;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.stRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 4) nCount = 4;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.stRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_RooftopStayInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.structure(pRootJson, "Rule", stInfo.stRule);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void deal(Json::Object* pRootJson, NET_ClassroomPodiumState_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "State", stInfo.nState);
    long long llAgeMs = static_cast<long long>(stInfo.llAgeMs);
    convert.field(pRootJson, "AgeMs", llAgeMs);
    stInfo.llAgeMs = static_cast<INT64>(llAgeMs);
    convert.field(pRootJson, "Reason", stInfo.strReason);
    convert.field(pRootJson, "Reason", stInfo.szReason);
}

void deal(Json::Object* pRootJson, NET_ClassroomCourseInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "DeviceRole", stInfo.nDeviceRole);
    convert.field(pRootJson, "CourseJson", stInfo.strCourseJson);
}
    convert.field(pRootJson, "CourseJson", stInfo.szCourseJson);
}

}
