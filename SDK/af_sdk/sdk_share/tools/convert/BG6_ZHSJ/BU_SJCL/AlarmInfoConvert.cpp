// 禁用 Windows 的 min/max 宏
#define NOMINMAX
// 然后才是您的兼容性代码
#ifdef _MSC_VER
    #ifndef __func__
        #define __func__ __FUNCTION__
    #endif
    #pragma warning(disable: 4244)
    #pragma warning(disable: 4800)
#endif

#include "AlarmInfoConvert.h"
#include "Base64Util.h"
#include "SDKConvert.h"

#include <algorithm>
#include <vector>
#include <sstream>
#include <iomanip>
#include <cstring>
#include <string>
#include <limits>
#include <new>

/*
 * 功能：转换检测目标，全选在 JSON 中使用 [0]，数量表示具体目标种类数。
 * param [in,out] pRootJson：规则 JSON 对象。
 * param [in,out] nCount：结构体中的检测目标数量。
 * param [in,out] anTargets：结构体中的具体检测目标数组。
 * param [in] bOutStruct：true 表示 JSON 转结构体。
 * return：无。
 */
static void convert_detection_targets(Json::Object *pRootJson, INT32 &nCount,
                                      INT32 (&anTargets)[8], bool bOutStruct)
{
    SDKConvert::CSDKConvert stConvert(bOutStruct);
    if (bOutStruct)
    {
        stConvert.field(pRootJson, "DetectionTargetCount", nCount);
        stConvert.field_array(pRootJson, "DetectionTarget", anTargets, nCount, 8);
        Json::Object *pArray = Json::get(pRootJson, "DetectionTarget");
        const int nSize = Json::Array::size(pArray);
        for (int i = 0; i < nSize && i < 8; ++i)
        {
            int nTarget = -1;
            Json::Object *pItem = Json::Array::get(pArray, i);
            if (pItem)
            {
                Json::Value::get(pItem, nTarget);
            }
            if (nTarget == NET_TARGET_ALL)
            {
                /* 全选标记展开后再交给回调，避免数量大于 JSON 数组长度时读取残留值。 */
                std::fill(anTargets, anTargets + 8, 0);
                anTargets[0] = NET_TARGET_HUMAN;
                anTargets[1] = NET_TARGET_VEHICLE;
                anTargets[2] = NET_TARGET_OTHER;
                nCount = 3;
                return;
            }
        }
        return;
    }

    bool bAll = false;
    bool bHuman = false;
    bool bVehicle = false;
    bool bOther = false;
    for (int i = 0; i < nCount && i < 8; ++i)
    {
        bAll = bAll || (anTargets[i] == NET_TARGET_ALL);
        bHuman = bHuman || (anTargets[i] == NET_TARGET_HUMAN);
        bVehicle = bVehicle || (anTargets[i] == NET_TARGET_VEHICLE);
        bOther = bOther || (anTargets[i] == NET_TARGET_OTHER);
    }
    if (bAll || (bHuman && bVehicle && bOther))
    {
        int nConcreteCount = 3;
        INT32 nAllTarget = NET_TARGET_ALL;
        stConvert.field(pRootJson, "DetectionTargetCount", nConcreteCount);
        stConvert.field_array(pRootJson, "DetectionTarget", &nAllTarget, 1, 1);
        return;
    }
    stConvert.field(pRootJson, "DetectionTargetCount", nCount);
    stConvert.field_array(pRootJson, "DetectionTarget", anTargets, nCount, 8);
}

void SDKConvert::deal(Json::Object* pRootJson, NET_Alarmer_S& stAlarmInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);

    // 处理序列号 (BYTE数组转字符串)
    if (bOutStruct)
    {
        // JSON转结构体：字符串转BYTE数组
        std::string serialNumberStr;
        convert.field(pRootJson, "SerialNumber", serialNumberStr);
        size_t uCopyLen = std::min(serialNumberStr.size(), static_cast<size_t>(NET_LEN_64));
        memcpy(stAlarmInfo.strSerialNumber, serialNumberStr.c_str(), uCopyLen);
        if (uCopyLen < NET_LEN_64)
        {
            stAlarmInfo.strSerialNumber[uCopyLen] = '\0';
        }
    }
    else
    {
        // 结构体转JSON：BYTE数组转字符串
        std::string serialNumberStr(reinterpret_cast<const char*>(stAlarmInfo.strSerialNumber), NET_LEN_64);
        // 去除末尾的空字符
        size_t uLen = strnlen(serialNumberStr.c_str(), NET_LEN_64);
        serialNumberStr.resize(uLen);
        Json::add(pRootJson, "SerialNumber", serialNumberStr);
    }

    // 处理设备名称 (CHAR数组)
    convert.field(pRootJson, "DeviceName", stAlarmInfo.strDeviceName);

    // 处理MAC地址 (BYTE数组转字符串，格式: XX:XX:XX:XX:XX:XX)
    if (bOutStruct)
    {
        // JSON转结构体：字符串转BYTE数组
        std::string macAddrStr;
        convert.field(pRootJson, "MacAddress", macAddrStr);
        // 解析MAC地址字符串 "XX:XX:XX:XX:XX:XX" 或 "XX-XX-XX-XX-XX-XX"
        std::string delimiter = ":";
        if (macAddrStr.find('-') != std::string::npos)
        {
            delimiter = "-";
        }

        std::stringstream ss(macAddrStr);
        std::string byteStr;
        int nIdx = 0;
        while (std::getline(ss, byteStr, delimiter[0]) && nIdx < NET_LEN_6)
        {
            unsigned int uByteVal = 0;
            std::stringstream hexStream(byteStr);
            hexStream >> std::hex >> uByteVal;
            stAlarmInfo.byMacAddr[nIdx++] = static_cast<BYTE>(uByteVal & 0xFF);
        }
        // 填充剩余的字节为0
        while (nIdx < NET_LEN_6)
        {
            stAlarmInfo.byMacAddr[nIdx++] = 0;
        }
    }
    else
    {
        // 结构体转JSON：BYTE数组转MAC地址字符串
        std::ostringstream oss;
        for (int i = 0; i < NET_LEN_6; ++i)
        {
            if (i > 0) oss << ":";
            oss << std::hex << std::setfill('0') << std::setw(2)
                << static_cast<unsigned int>(stAlarmInfo.byMacAddr[i]);
        }
        Json::add(pRootJson, "MacAddress", oss.str());
    }

    // 处理IP地址 (CHAR数组)
    convert.field(pRootJson, "DeviceIP", stAlarmInfo.strDeviceIP);
}

namespace
{
template <size_t N>
void ByteArrayField(Json::Object* pRootJson, const std::string& strKey, BYTE (&byArr)[N], bool bOutStruct)
{
    if (!pRootJson) return;

    if (bOutStruct)
    {
        std::vector<int> vecInts;
        Json::Object* pArr = Json::get(pRootJson, strKey);
        if (pArr)
        {
            Json::Array::get(pArr, vecInts);
        }
        for (size_t i = 0; i < N; ++i)
        {
            int nVal = (i < vecInts.size()) ? vecInts[i] : 0;
            if (nVal < 0) nVal = 0;
            if (nVal > 255) nVal = 255;
            byArr[i] = static_cast<BYTE>(nVal);
        }
    }
    else
    {
        Json::Object* pArr = Json::Array::init();
        for (size_t i = 0; i < N; ++i)
        {
            Json::Array::add(pArr, static_cast<int>(byArr[i]));
        }
        Json::add(pRootJson, strKey, pArr);
    }
}

template <size_t N>
void CharArrayField(Json::Object* pRootJson, const std::string& strKey, char (&strArr)[N], bool bOutStruct)
{
    if (!pRootJson) return;
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, strKey, strArr);
}

template <size_t N>
void ImageBase64Field(Json::Object* pRootJson,
                      const std::string& strKey,
                      BYTE (&byArr)[N],
                      UINT32& uLen,
                      bool bOutStruct)
{
    if (!pRootJson) return;

    if (bOutStruct)
    {
        std::string strB64;
        if (Json::get(pRootJson, strKey, strB64) && !strB64.empty())
        {
            std::vector<unsigned char> vecDecoded;
            if (SDKConvert::Base64Decode(strB64, vecDecoded))
            {
                size_t uCopyLen = std::min(vecDecoded.size(), static_cast<size_t>(N));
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
    if (uImageLen > static_cast<UINT32>(N))
    {
        uImageLen = static_cast<UINT32>(N);
    }
    if (uImageLen > 0)
    {
        std::string strB64 = SDKConvert::Base64Encode(reinterpret_cast<const unsigned char*>(byArr),
                                                   static_cast<size_t>(uImageLen));
        Json::add(pRootJson, strKey, strB64);
    }
}

/* 指针图片不能使用固定数组转换，输入方向由转换器分配，客户端回调结束后释放。 */
void ImageBufferBase64Field(Json::Object* pRootJson,
                            const std::string& strKey,
                            NET_ImageBuffer_S& stImage,
                            bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    if (bOutStruct)
    {
        stImage.pData = nullptr;
        stImage.uDataLen = 0;

        std::string strB64;
        if (!Json::get(pRootJson, strKey, strB64) || strB64.empty())
        {
            return;
        }

        std::vector<unsigned char> vecDecoded;
        if (!SDKConvert::Base64Decode(strB64, vecDecoded) || vecDecoded.empty() ||
            vecDecoded.size() > static_cast<size_t>(std::numeric_limits<UINT32>::max()))
        {
            return;
        }

        BYTE* pbyData = new (std::nothrow) BYTE[vecDecoded.size()];
        if (!pbyData)
        {
            return;
        }

        std::memcpy(pbyData, vecDecoded.data(), vecDecoded.size());
        stImage.pData = pbyData;
        stImage.uDataLen = static_cast<UINT32>(vecDecoded.size());
        return;
    }

    if (stImage.pData && stImage.uDataLen > 0)
    {
        const std::string strB64 = SDKConvert::Base64Encode(
            reinterpret_cast<const unsigned char*>(stImage.pData), stImage.uDataLen);
        Json::add(pRootJson, strKey, strB64);
    }
}

void CapturePolygonField(Json::Object* pRootJson,
                         const std::string& strKey,
                         NET_CapturePolygon_S& stPolygon,
                         bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    if (bOutStruct)
    {
        Json::Object* pPolygon = Json::get(pRootJson, strKey);
        if (!pPolygon)
        {
            return;
        }

        UINT32 uPointCount = 0;
        Json::get(pPolygon, "PointCount", uPointCount);
        const UINT32 uMaxPointCount = NET_CAPTURE_REGION_POINT_MAX_NUM;
        const UINT32 uXCount = static_cast<UINT32>(Json::Array::size(Json::get(pPolygon, "PointX")));
        const UINT32 uYCount = static_cast<UINT32>(Json::Array::size(Json::get(pPolygon, "PointY")));
        uPointCount = std::min(uPointCount, uMaxPointCount);
        uPointCount = std::min(uPointCount, std::min(uXCount, uYCount));

        Json::Object* pXs = Json::get(pPolygon, "PointX");
        Json::Object* pYs = Json::get(pPolygon, "PointY");
        for (UINT32 i = 0; i < uPointCount; ++i)
        {
            Json::Object* pX = Json::Array::get(pXs, static_cast<int>(i));
            Json::Object* pY = Json::Array::get(pYs, static_cast<int>(i));
            if (pX && pY)
            {
                double dX = 0.0;
                double dY = 0.0;
                Json::Value::get(pX, dX);
                Json::Value::get(pY, dY);
                stPolygon.afPointX[i] = static_cast<FLOAT>(dX);
                stPolygon.afPointY[i] = static_cast<FLOAT>(dY);
            }
        }
        stPolygon.uPointCount = uPointCount;
        return;
    }

    const UINT32 uPointCount = std::min(stPolygon.uPointCount,
                                       static_cast<UINT32>(NET_CAPTURE_REGION_POINT_MAX_NUM));
    Json::Object* pPolygon = Json::init();
    Json::Object* pXs = Json::Array::init();
    Json::Object* pYs = Json::Array::init();
    if (!pPolygon || !pXs || !pYs)
    {
        if (pPolygon)
        {
            Json::deinit(pPolygon);
        }
        if (pXs)
        {
            Json::deinit(pXs);
        }
        if (pYs)
        {
            Json::deinit(pYs);
        }
        return;
    }

    Json::add(pPolygon, "PointCount", uPointCount);
    for (UINT32 i = 0; i < uPointCount; ++i)
    {
        Json::Array::add(pXs, stPolygon.afPointX[i]);
        Json::Array::add(pYs, stPolygon.afPointY[i]);
    }
    Json::add(pPolygon, "PointX", pXs);
    Json::add(pPolygon, "PointY", pYs);
    Json::add(pRootJson, strKey, pPolygon);
}

void CaptureExtraInfoField(Json::Object* pRootJson,
                           NET_CaptureExtraInfo_S& stExtra,
                           bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Male", stExtra.bMale);
    convert.field(pRootJson, "AgeLabel", stExtra.nAgeLabel);
    convert.field(pRootJson, "Glasses", stExtra.bGlasses);
    convert.field(pRootJson, "Beard", stExtra.bBeard);
    convert.field(pRootJson, "Mask", stExtra.bMask);
    convert.field(pRootJson, "EmotionLabel", stExtra.nEmotionLabel);
    convert.field(pRootJson, "FaceExpression", stExtra.nFaceExpression);
    convert.field(pRootJson, "Bag", stExtra.bBag);
    convert.field(pRootJson, "TopColorLabel", stExtra.nTopColorLabel);
    convert.field(pRootJson, "BottomColorLabel", stExtra.nBottomColorLabel);
    convert.field(pRootJson, "VehicleType", stExtra.nVehicleType);
    convert.field(pRootJson, "VehicleColor", stExtra.nVehicleColor);
    CharArrayField(pRootJson, "VehicleBrand", stExtra.strVehicleBrand, bOutStruct);
    CharArrayField(pRootJson, "LicensePlateNumber", stExtra.strLicensePlateNumber, bOutStruct);
    CharArrayField(pRootJson, "Timestamp", stExtra.strTimestamp, bOutStruct);
    CapturePolygonField(pRootJson, "TargetRegion", stExtra.stTargetRegion, bOutStruct);
}
} // namespace

void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmBasicInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "AlarmInputNumber", (int&)stInfo.uAlarmInputNumber);

    ByteArrayField(pRootJson, "AlarmOutputNumber", stInfo.byAlarmOutputNumber, bOutStruct);
    ByteArrayField(pRootJson, "AlarmRelateChannel", stInfo.byAlarmRelateChannel, bOutStruct);
    ByteArrayField(pRootJson, "Channel", stInfo.byChannel, bOutStruct);
    ByteArrayField(pRootJson, "DiskNumber", stInfo.byDiskNumber, bOutStruct);
    convert.field(pRootJson, "PanoramaImgLen", (int&)stInfo.uPanoramaImgLen);
    ImageBase64Field(pRootJson, "PanoramaImgBase64", stInfo.byPanoramaImg, stInfo.uPanoramaImgLen, bOutStruct);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);
}

void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmRuleInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    convert.field(pRootJson, "RuleID", (int&)stInfo.uRuleID);
    convert.field(pRootJson, "RuleType", (int&)stInfo.uRuleType);
    CharArrayField(pRootJson, "RuleName", stInfo.strRuleName, bOutStruct);
    convert.field(pRootJson, "TargetID", (int&)stInfo.uTargetID);
    convert.field(pRootJson, "ObjectType", (int&)stInfo.uObjectType);
    convert.field(pRootJson, "Confidence", stInfo.fConfidence);
    convert.field(pRootJson, "Left", (int&)stInfo.nLeft);
    convert.field(pRootJson, "Top", (int&)stInfo.nTop);
    convert.field(pRootJson, "Right", (int&)stInfo.nRight);
    convert.field(pRootJson, "Bottom", (int&)stInfo.nBottom);
    convert.field(pRootJson, "PanoramaImgLen", (int&)stInfo.uPanoramaImgLen);
    ImageBase64Field(pRootJson, "PanoramaImgBase64", stInfo.byPanoramaImg, stInfo.uPanoramaImgLen, bOutStruct);
    convert.field(pRootJson, "TargetImgLen", (int&)stInfo.uTargetImgLen);
    ImageBase64Field(pRootJson, "TargetImgBase64", stInfo.byTargetImg, stInfo.uTargetImgLen, bOutStruct);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);
}

void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmAiObjectInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    convert.field(pRootJson, "ObjectType", (int&)stInfo.uObjectType);
    convert.field(pRootJson, "Confidence", stInfo.fConfidence);
    convert.field(pRootJson, "Left", (int&)stInfo.nLeft);
    convert.field(pRootJson, "Top", (int&)stInfo.nTop);
    convert.field(pRootJson, "Right", (int&)stInfo.nRight);
    convert.field(pRootJson, "Bottom", (int&)stInfo.nBottom);
    CharArrayField(pRootJson, "ObjectID", stInfo.strObjectID, bOutStruct);
    convert.field(pRootJson, "PanoramaImgLen", (int&)stInfo.uPanoramaImgLen);
    ImageBase64Field(pRootJson, "PanoramaImgBase64", stInfo.byPanoramaImg, stInfo.uPanoramaImgLen, bOutStruct);
    convert.field(pRootJson, "ImgLen", (int&)stInfo.uImgLen);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);

    ImageBase64Field(pRootJson, "ImgDataBase64", stInfo.byImgData, stInfo.uImgLen, bOutStruct);
}

void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmFaceCompareInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);
    convert.field(pRootJson, "EventId", stInfo.nEventId);
    convert.field(pRootJson, "CompareResult", stInfo.nCompResult);
    convert.field(pRootJson, "Similarity", stInfo.nSimilarity);
    convert.field(pRootJson, "FaceID", stInfo.nFaceId);
    CharArrayField(pRootJson, "FaceName", stInfo.strFaceName, bOutStruct);
    CharArrayField(pRootJson, "FaceLibName", stInfo.strFaceLibName, bOutStruct);
    CharArrayField(pRootJson, "LibFacePath", stInfo.strLibFacePath, bOutStruct);
    CharArrayField(pRootJson, "CapFacePath", stInfo.strCapFacePath, bOutStruct);
    CharArrayField(pRootJson, "CapImagePath", stInfo.strCapImagePath, bOutStruct);
    convert.field(pRootJson, "LibFaceImgLen", (int&)stInfo.uLibFaceImgLen);
    convert.field(pRootJson, "CapFaceImgLen", (int&)stInfo.uCapFaceImgLen);
    ImageBase64Field(pRootJson, "LibFaceImgBase64", stInfo.byLibFaceImg, stInfo.uLibFaceImgLen, bOutStruct);
    ImageBase64Field(pRootJson, "CapFaceImgBase64", stInfo.byCapFaceImg, stInfo.uCapFaceImgLen, bOutStruct);
}

void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmPlateInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    CharArrayField(pRootJson, "PlateNumber", stInfo.strPlateNumber, bOutStruct);
    convert.field(pRootJson, "PlateColor", (int&)stInfo.uPlateColor);
    convert.field(pRootJson, "VehicleType", (int&)stInfo.uVehicleType);
    convert.field(pRootJson, "Confidence", stInfo.fConfidence);
    convert.field(pRootJson, "Speed", (int&)stInfo.uSpeed);
    convert.field(pRootJson, "LaneNo", (int&)stInfo.uLaneNo);
    convert.field(pRootJson, "PlateImgLen", (int&)stInfo.uPlateImgLen);

    if (bOutStruct)
    {
        std::string strB64;
        if (Json::get(pRootJson, "PlateImgBase64", strB64) && !strB64.empty())
        {
            std::vector<unsigned char> vecDecoded;
            if (SDKConvert::Base64Decode(strB64, vecDecoded))
            {
                size_t uCopyLen = std::min(vecDecoded.size(), (size_t)NET_VEH_PLATE_IMAGE_LEN);
                if (uCopyLen > 0)
                {
                    std::memcpy(stInfo.byPlateImg, vecDecoded.data(), uCopyLen);
                }
                stInfo.uPlateImgLen = (UINT32)uCopyLen;
            }
        }
    }
    else
    {
        UINT32 uLen = stInfo.uPlateImgLen;
        if (uLen > (UINT32)NET_VEH_PLATE_IMAGE_LEN) uLen = (UINT32)NET_VEH_PLATE_IMAGE_LEN;
        if (uLen > 0)
        {
            std::string strB64 = SDKConvert::Base64Encode((const unsigned char*)stInfo.byPlateImg, (size_t)uLen);
            Json::add(pRootJson, "PlateImgBase64", strB64);
        }
    }
}

void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmExceptionInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    convert.field(pRootJson, "DiskNo", (int&)stInfo.uDiskNo);
    convert.field(pRootJson, "Status", (int&)stInfo.uStatus);
}

void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmStatisticsTarget_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "TrackID", stInfo.nTrackID);
    convert.field(pRootJson, "RuleID", (int&)stInfo.uRuleID);
    convert.field(pRootJson, "SnapshotType", (int&)stInfo.uSnapshotType);
    convert.field(pRootJson, "Left", (int&)stInfo.nLeft);
    convert.field(pRootJson, "Top", (int&)stInfo.nTop);
    convert.field(pRootJson, "Right", (int&)stInfo.nRight);
    convert.field(pRootJson, "Bottom", (int&)stInfo.nBottom);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);
    convert.field(pRootJson, "Direction", stInfo.nDirection);

    ImageBase64Field(pRootJson, "ImgDataBase64", stInfo.byImgData, stInfo.uImgLen, bOutStruct);
}

void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmStatisticsInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    convert.field(pRootJson, "StatisticsType", (int&)stInfo.uStatisticsType);
    convert.field(pRootJson, "RuleID", (int&)stInfo.uRuleID);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);
    convert.field(pRootJson, "ReportSeq", (int&)stInfo.uReportSeq);
    convert.field(pRootJson, "EnterCount", (int&)stInfo.uEnterCount);
    convert.field(pRootJson, "LeaveCount", (int&)stInfo.uLeaveCount);
    convert.field(pRootJson, "TotalCount", (int&)stInfo.uTotalCount);
    convert.field(pRootJson, "CurrentPeopleCount", (int&)stInfo.uCurrentPeopleCount);
    convert.field(pRootJson, "AverageStayTimeSec", (int&)stInfo.uAverageStayTimeSec);
    convert.field(pRootJson, "TargetCount", (int&)stInfo.uTargetCount);

    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "Targets");
        int nSize = Json::Array::size(pArray);
        UINT32 uCount = stInfo.uTargetCount;
        if (uCount == 0 || uCount > (UINT32)nSize)
        {
            uCount = (UINT32)nSize;
        }
        if (uCount > NET_ALARM_STATISTICS_TARGET_MAX_NUM)
        {
            uCount = NET_ALARM_STATISTICS_TARGET_MAX_NUM;
        }

        for (UINT32 i = 0; i < uCount; ++i)
        {
            Json::Object* pItem = Json::Array::get(pArray, (int)i);
            SDKConvert::deal(pItem, stInfo.stTargets[i], true);
        }
        stInfo.uTargetCount = uCount;
    }
    else
    {
        Json::Object* pArray = Json::Array::init();
        UINT32 uCount = stInfo.uTargetCount;
        if (uCount > NET_ALARM_STATISTICS_TARGET_MAX_NUM)
        {
            uCount = NET_ALARM_STATISTICS_TARGET_MAX_NUM;
        }

        for (UINT32 i = 0; i < uCount; ++i)
        {
            Json::Object* pItem = Json::init();
            SDKConvert::deal(pItem, stInfo.stTargets[i], false);
            Json::Array::add(pArray, pItem);
        }
        Json::add(pRootJson, "Targets", pArray);
    }

    if (bOutStruct)
    {
        std::string strB64;
        if (Json::get(pRootJson, "PanoramaImgBase64", strB64) && !strB64.empty())
        {
            std::vector<unsigned char> vecDecoded;
            if (SDKConvert::Base64Decode(strB64, vecDecoded))
            {
                size_t uCopyLen = std::min(vecDecoded.size(), (size_t)NET_PIC_DATA_MAX_LEN);
                if (uCopyLen > 0)
                {
                    std::memcpy(stInfo.byPanoramaImg, vecDecoded.data(), uCopyLen);
                }
                stInfo.uPanoramaImgLen = (UINT32)uCopyLen;
            }
        }
    }
    else
    {
        UINT32 uLen = stInfo.uPanoramaImgLen;
        if (uLen > (UINT32)NET_PIC_DATA_MAX_LEN) uLen = (UINT32)NET_PIC_DATA_MAX_LEN;
        if (uLen > 0)
        {
            std::string strB64 = SDKConvert::Base64Encode((const unsigned char*)stInfo.byPanoramaImg, (size_t)uLen);
            Json::add(pRootJson, "PanoramaImgBase64", strB64);
        }
    }
}

/**
 * @brief 在 JSON 与通用抓拍告警结构之间转换。
 * @details 图片通过 Base64 传输，客户端输入方向会分配图片内存，调用方必须在
 *          回调结束后释放 stPanoramaImg 和各裁剪图中的 pData。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmCaptureInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "CaptureType", stInfo.uCaptureType);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);
    convert.field(pRootJson, "PanoramaWidth", stInfo.uPanoramaWidth);
    convert.field(pRootJson, "PanoramaHeight", stInfo.uPanoramaHeight);
    convert.field(pRootJson, "PanoramaImgLen", stInfo.stPanoramaImg.uDataLen);
    ImageBufferBase64Field(pRootJson, "PanoramaImgBase64", stInfo.stPanoramaImg, bOutStruct);

    if (bOutStruct)
    {
        Json::Object* pCrops = Json::get(pRootJson, "Crops");
        const UINT32 uJsonCropCount = pCrops
            ? static_cast<UINT32>(Json::Array::size(pCrops))
            : 0;
        UINT32 uCropCount = stInfo.uCropCount;
        if (uCropCount == 0 || uCropCount > uJsonCropCount)
        {
            uCropCount = uJsonCropCount;
        }
        uCropCount = std::min(uCropCount, static_cast<UINT32>(NET_CAPTURE_CROP_MAX_NUM));

        for (UINT32 i = 0; i < uCropCount; ++i)
        {
            Json::Object* pCrop = Json::Array::get(pCrops, static_cast<int>(i));
            if (!pCrop)
            {
                continue;
            }

            NET_CropImage_S& stCrop = stInfo.stCropImages[i];
            convert.field(pCrop, "CropX", stCrop.uCropX);
            convert.field(pCrop, "CropY", stCrop.uCropY);
            convert.field(pCrop, "CropWidth", stCrop.uCropWidth);
            convert.field(pCrop, "CropHeight", stCrop.uCropHeight);
            convert.field(pCrop, "TargetType", stCrop.uTargetType);
            convert.field(pCrop, "Confidence", stCrop.fConfidence);
            convert.field(pCrop, "TrackID", stCrop.nTrackID);
            convert.field(pCrop, "ImgLen", stCrop.stImage.uDataLen);
            ImageBufferBase64Field(pCrop, "ImgBase64", stCrop.stImage, true);
        }
        stInfo.uCropCount = uCropCount;
    }
    else
    {
        stInfo.uCropCount = std::min(stInfo.uCropCount,
                                     static_cast<UINT32>(NET_CAPTURE_CROP_MAX_NUM));
        convert.field(pRootJson, "CropCount", stInfo.uCropCount);
        Json::Object* pCrops = Json::Array::init();
        if (pCrops)
        {
            for (UINT32 i = 0; i < stInfo.uCropCount; ++i)
            {
                NET_CropImage_S& stCrop = stInfo.stCropImages[i];
                Json::Object* pCrop = Json::init();
                if (!pCrop)
                {
                    continue;
                }
                convert.field(pCrop, "CropX", stCrop.uCropX);
                convert.field(pCrop, "CropY", stCrop.uCropY);
                convert.field(pCrop, "CropWidth", stCrop.uCropWidth);
                convert.field(pCrop, "CropHeight", stCrop.uCropHeight);
                convert.field(pCrop, "TargetType", stCrop.uTargetType);
                convert.field(pCrop, "Confidence", stCrop.fConfidence);
                convert.field(pCrop, "TrackID", stCrop.nTrackID);
                convert.field(pCrop, "ImgLen", stCrop.stImage.uDataLen);
                ImageBufferBase64Field(pCrop, "ImgBase64", stCrop.stImage, false);
                Json::Array::add(pCrops, pCrop);
            }
            Json::add(pRootJson, "Crops", pCrops);
        }
    }

    Json::Object* pExtra = Json::get(pRootJson, "ExtraInfo");
    if (bOutStruct)
    {
        if (pExtra)
        {
            CaptureExtraInfoField(pExtra, stInfo.stExtraInfo, true);
        }
    }
    else
    {
        pExtra = Json::init();
        if (pExtra)
        {
            CaptureExtraInfoField(pExtra, stInfo.stExtraInfo, false);
            Json::add(pRootJson, "ExtraInfo", pExtra);
        }
    }
}

/* ==================== 从 DeviceInfoConvert 搬运: 录像/报警/AI/NVR ==================== */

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


/**
 * @brief 告警联动通道数组转换参数。
 */
typedef struct AlarmCopyToConvertParam_S
{
    const char* pJsonKey;
    INT32& nCopyToCount;
    INT32* pCopyTo;
    INT32 nCapacity;
    bool bOutStruct;
} AlarmCopyToConvertParam_S;

/**
 * @brief 将数组元素数量限制在 SDK 二进制接口定义的最大容量内。
 * @author ITC
 * @param [in] nCount 待限制的数组元素数量。
 * @param [in] nMaximum 数组允许的最大元素数量。
 * @return 返回位于零和 nMaximum 之间的元素数量。
 */
static INT32 clamp_alarm_config_count(INT32 nCount, INT32 nMaximum)
{
    if (nCount < 0)
    {
        return 0;
    }
    if (nCount > nMaximum)
    {
        return nMaximum;
    }
    return nCount;
}

/**
 * @brief 在 JSON 与 SDK 固定长度联动通道数组之间转换。
 * @author ITC
 * @param [in,out] pRootJson 根据 stConvertParam.bOutStruct 作为源或目标 JSON 对象。
 * @param [in,out] stConvertParam 固定长度联动通道数组的转换参数。
 * @return 无。
 */
static void deal_alarm_copy_to(Json::Object* pRootJson,
                               AlarmCopyToConvertParam_S& stConvertParam)
{
    if (!pRootJson || !stConvertParam.pJsonKey || !stConvertParam.pCopyTo ||
        stConvertParam.nCapacity <= 0)
    {
        return;
    }

    if (stConvertParam.bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, stConvertParam.pJsonKey);
        const INT32 nArrayCount = pArray ? (INT32)Json::Array::size(pArray) : 0;
        stConvertParam.nCopyToCount = clamp_alarm_config_count(nArrayCount,
                                                                stConvertParam.nCapacity);
        for (INT32 nIndex = 0; nIndex < stConvertParam.nCopyToCount; ++nIndex)
        {
            Json::Object* pItem = Json::Array::get(pArray, nIndex);
            if (pItem)
            {
                Json::Value::get(pItem, stConvertParam.pCopyTo[nIndex]);
            }
        }
        return;
    }

    stConvertParam.nCopyToCount = clamp_alarm_config_count(stConvertParam.nCopyToCount,
                                                            stConvertParam.nCapacity);
    Json::Object* pArray = Json::Array::init();
    if (!pArray)
    {
        return;
    }
    for (INT32 nIndex = 0; nIndex < stConvertParam.nCopyToCount; ++nIndex)
    {
        Json::Array::add(pArray, stConvertParam.pCopyTo[nIndex]);
    }
    Json::add(pRootJson, stConvertParam.pJsonKey, pArray);
}

/**
 * @brief 在 JSON 与 SDK 自定义声音告警音频信息之间转换。
 * @author ITC
 * @param [in,out] pRootJson 根据 bOutStruct 作为源或目标 JSON 对象。
 * @param [in,out] stInfo 根据 bOutStruct 作为源或目标自定义音频结构体。
 * @param [in] bOutStruct 为 TRUE 时将 JSON 解析到结构体；为 FALSE 时将结构体序列化到 JSON。
 * @return 无。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AudibleAlarmCustomAudio_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert stConvert(bOutStruct);
    stConvert.field(pRootJson, "Selected", stInfo.bSelected);
    stConvert.field(pRootJson, "Name", stInfo.strName);
    stConvert.field(pRootJson, "Path", stInfo.strPath);
}


/**
 * @brief 在 JSON 与 SDK 声音告警配置之间转换。
 * @author ITC
 * @param [in,out] pRootJson 根据 bOutStruct 作为源或目标 JSON 对象。
 * @param [in,out] stInfo 根据 bOutStruct 作为源或目标声音告警配置结构体。
 * @param [in] bOutStruct 为 TRUE 时将 JSON 解析到结构体；为 FALSE 时将结构体序列化到 JSON。
 * @return 无。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AudibleAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert stConvert(bOutStruct);
    stConvert.field(pRootJson, "SoundType", stInfo.enSoundType);
    stConvert.field(pRootJson, "AlertSound", stInfo.enAlertSound);
    stConvert.field(pRootJson, "Times", stInfo.nTimes);
    stConvert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);

    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "CustomAudios");
        const INT32 nArrayCount = pArray ? (INT32)Json::Array::size(pArray) : 0;
        stInfo.nCustomAudioCount = clamp_alarm_config_count(nArrayCount,
                                                             NET_AUDIBLE_ALARM_CUSTOM_AUDIO_MAX_NUM);
        for (INT32 nIndex = 0; nIndex < stInfo.nCustomAudioCount; ++nIndex)
        {
            Json::Object* pItem = Json::Array::get(pArray, nIndex);
            if (pItem)
            {
                deal(pItem, stInfo.astCustomAudios[nIndex], bOutStruct);
            }
        }
        return;
    }

    stInfo.nCustomAudioCount = clamp_alarm_config_count(stInfo.nCustomAudioCount,
                                                         NET_AUDIBLE_ALARM_CUSTOM_AUDIO_MAX_NUM);
    stConvert.field(pRootJson, "CustomAudioCount", stInfo.nCustomAudioCount);
    Json::Object* pArray = Json::Array::init();
    if (!pArray)
    {
        return;
    }
    for (INT32 nIndex = 0; nIndex < stInfo.nCustomAudioCount; ++nIndex)
    {
        Json::Object* pItem = Json::init();
        if (!pItem)
        {
            continue;
        }
        deal(pItem, stInfo.astCustomAudios[nIndex], bOutStruct);
        Json::Array::add(pArray, pItem);
    }
    Json::add(pRootJson, "CustomAudios", pArray);
}

/**
 * @brief 在 JSON 与 SDK 声音告警自定义音频管理请求之间转换。
 * @author ITC
 * @param [in,out] pRootJson 根据 bOutStruct 作为源或目标 JSON 对象。
 * @param [in,out] stInfo 根据 bOutStruct 作为源或目标自定义音频管理请求结构体。
 * @param [in] bOutStruct 为 TRUE 时将 JSON 解析到结构体；为 FALSE 时将结构体序列化到 JSON。
 * @return 无。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AudibleAlarmCustomOperation_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert stConvert(bOutStruct);
    stConvert.field(pRootJson, "Enable", stInfo.nEnable);
    stConvert.field(pRootJson, "CustomType", stInfo.enCustomType);
    stConvert.field(pRootJson, "FileName", stInfo.strFileName);
    stConvert.field(pRootJson, "Name", stInfo.strName);
    stConvert.field(pRootJson, "Path", stInfo.strPath);
}

/**
 * @brief 在 JSON 与 SDK 声音告警自定义音频列表之间转换。
 * @author ITC
 * @param [in,out] pRootJson 根据 bOutStruct 作为源或目标 JSON 对象。
 * @param [in,out] stInfo 根据 bOutStruct 作为源或目标自定义音频列表结构体。
 * @param [in] bOutStruct 为 TRUE 时将 JSON 解析到结构体；为 FALSE 时将结构体序列化到 JSON。
 * @return 无。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AudibleAlarmCustomAudioList_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert stConvert(bOutStruct);

    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "Audios");
        const INT32 nArrayCount = pArray ? (INT32)Json::Array::size(pArray) : 0;
        stInfo.nAudioCount = clamp_alarm_config_count(nArrayCount, NET_AUDIBLE_ALARM_CUSTOM_AUDIO_MAX_NUM);
        for (INT32 nIndex = 0; nIndex < stInfo.nAudioCount; ++nIndex)
        {
            Json::Object* pItem = Json::Array::get(pArray, nIndex);
            if (pItem)
            {
                deal(pItem, stInfo.astAudios[nIndex], bOutStruct);
            }
        }
        return;
    }

    stInfo.nAudioCount = clamp_alarm_config_count(stInfo.nAudioCount, NET_AUDIBLE_ALARM_CUSTOM_AUDIO_MAX_NUM);
    stConvert.field(pRootJson, "AudioCount", stInfo.nAudioCount);
    Json::Object* pArray = Json::Array::init();
    if (!pArray)
    {
        return;
    }
    for (INT32 nIndex = 0; nIndex < stInfo.nAudioCount; ++nIndex)
    {
        Json::Object* pItem = Json::init();
        if (!pItem)
        {
            continue;
        }
        deal(pItem, stInfo.astAudios[nIndex], bOutStruct);
        Json::Array::add(pArray, pItem);
    }
    Json::add(pRootJson, "Audios", pArray);
}

/**
 * @brief 在 JSON 与 SDK 单路报警输入配置之间转换。
 * @author ITC
 * @param [in,out] pRootJson 根据 bOutStruct 作为源或目标 JSON 对象。
 * @param [in,out] stInfo 根据 bOutStruct 作为源或目标报警输入配置结构体。
 * @param [in] bOutStruct 为 TRUE 时将 JSON 解析到结构体；为 FALSE 时将结构体序列化到 JSON。
 * @return 无。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmInputInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert stConvert(bOutStruct);
    stConvert.field(pRootJson, "AlarmNumber", stInfo.nAlarmNumber);
    stConvert.field(pRootJson, "AlarmAddress", stInfo.strAlarmAddress);
    stConvert.field(pRootJson, "AlarmName", stInfo.strAlarmName);
    stConvert.field(pRootJson, "NormallyOpen", stInfo.bNormallyOpen);
    stConvert.field(pRootJson, "DealType", stInfo.nDealType);
    stConvert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    stConvert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
    AlarmCopyToConvertParam_S stCopyToConvertParam = {
        "CopyTo", stInfo.nCopyToCount, stInfo.anCopyTo, NET_ALARM_COPY_TO_MAX_NUM, bOutStruct};
    deal_alarm_copy_to(pRootJson, stCopyToConvertParam);
}


/**
 * @brief 在 JSON 与 SDK 报警输入配置集合之间转换。
 * @author ITC
 * @param [in,out] pRootJson 根据 bOutStruct 作为源或目标 JSON 对象。
 * @param [in,out] stInfo 根据 bOutStruct 作为源或目标报警输入配置集合结构体。
 * @param [in] bOutStruct 为 TRUE 时将 JSON 解析到结构体；为 FALSE 时将结构体序列化到 JSON。
 * @return 无。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmInputInfoList_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert stConvert(bOutStruct);
    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "AlarmInputs");
        const INT32 nArrayCount = pArray ? (INT32)Json::Array::size(pArray) : 0;
        stInfo.nAlarmInputCount = clamp_alarm_config_count(nArrayCount, NET_MAX_ALARM_IN_NUM);
        for (INT32 nIndex = 0; nIndex < stInfo.nAlarmInputCount; ++nIndex)
        {
            Json::Object* pItem = Json::Array::get(pArray, nIndex);
            if (pItem)
            {
                deal(pItem, stInfo.astAlarmInputs[nIndex], bOutStruct);
            }
        }
        return;
    }

    stInfo.nAlarmInputCount = clamp_alarm_config_count(stInfo.nAlarmInputCount,
                                                        NET_MAX_ALARM_IN_NUM);
    stConvert.field(pRootJson, "AlarmInputCount", stInfo.nAlarmInputCount);
    Json::Object* pArray = Json::Array::init();
    if (!pArray)
    {
        return;
    }
    for (INT32 nIndex = 0; nIndex < stInfo.nAlarmInputCount; ++nIndex)
    {
        Json::Object* pItem = Json::init();
        if (!pItem)
        {
            continue;
        }
        deal(pItem, stInfo.astAlarmInputs[nIndex], bOutStruct);
        Json::Array::add(pArray, pItem);
    }
    Json::add(pRootJson, "AlarmInputs", pArray);
}


/**
 * @brief 在 JSON 与 SDK 单路报警输出配置之间转换。
 * @author ITC
 * @param [in,out] pRootJson 根据 bOutStruct 作为源或目标 JSON 对象。
 * @param [in,out] stInfo 根据 bOutStruct 作为源或目标报警输出配置结构体。
 * @param [in] bOutStruct 为 TRUE 时将 JSON 解析到结构体；为 FALSE 时将结构体序列化到 JSON。
 * @return 无。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmOutputInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert stConvert(bOutStruct);
    stConvert.field(pRootJson, "AlarmNumber", stInfo.nAlarmNumber);
    stConvert.field(pRootJson, "AlarmAddress", stInfo.strAlarmAddress);
    stConvert.field(pRootJson, "AlarmName", stInfo.strAlarmName);
    stConvert.field(pRootJson, "DelayTime", stInfo.nDelayTime);
    stConvert.field(pRootJson, "State", stInfo.enState);
    stConvert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    AlarmCopyToConvertParam_S stCopyToConvertParam = {
        "CopyTo", stInfo.nCopyToCount, stInfo.anCopyTo, NET_ALARM_COPY_TO_MAX_NUM, bOutStruct};
    deal_alarm_copy_to(pRootJson, stCopyToConvertParam);
}


/**
 * @brief 在 JSON 与 SDK 报警输出配置集合之间转换。
 * @author ITC
 * @param [in,out] pRootJson 根据 bOutStruct 作为源或目标 JSON 对象。
 * @param [in,out] stInfo 根据 bOutStruct 作为源或目标报警输出配置集合结构体。
 * @param [in] bOutStruct 为 TRUE 时将 JSON 解析到结构体；为 FALSE 时将结构体序列化到 JSON。
 * @return 无。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmOutputInfoList_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert stConvert(bOutStruct);
    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "AlarmOutputs");
        const INT32 nArrayCount = pArray ? (INT32)Json::Array::size(pArray) : 0;
        stInfo.nAlarmOutputCount = clamp_alarm_config_count(nArrayCount,
                                                             NET_MAX_ALARM_OUT_NUM);
        for (INT32 nIndex = 0; nIndex < stInfo.nAlarmOutputCount; ++nIndex)
        {
            Json::Object* pItem = Json::Array::get(pArray, nIndex);
            if (pItem)
            {
                deal(pItem, stInfo.astAlarmOutputs[nIndex], bOutStruct);
            }
        }
        return;
    }

    stInfo.nAlarmOutputCount = clamp_alarm_config_count(stInfo.nAlarmOutputCount,
                                                         NET_MAX_ALARM_OUT_NUM);
    stConvert.field(pRootJson, "AlarmOutputCount", stInfo.nAlarmOutputCount);
    Json::Object* pArray = Json::Array::init();
    if (!pArray)
    {
        return;
    }
    for (INT32 nIndex = 0; nIndex < stInfo.nAlarmOutputCount; ++nIndex)
    {
        Json::Object* pItem = Json::init();
        if (!pItem)
        {
            continue;
        }
        deal(pItem, stInfo.astAlarmOutputs[nIndex], bOutStruct);
        Json::Array::add(pArray, pItem);
    }
    Json::add(pRootJson, "AlarmOutputs", pArray);
}


/**
 * @brief 在 JSON 与 SDK 闪光灯告警配置之间转换。
 * @author ITC
 * @param [in,out] pRootJson 根据 bOutStruct 作为源或目标 JSON 对象。
 * @param [in,out] stInfo 根据 bOutStruct 作为源或目标闪光灯告警配置结构体。
 * @param [in] bOutStruct 为 TRUE 时将 JSON 解析到结构体；为 FALSE 时将结构体序列化到 JSON。
 * @return 无。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_FlashingLightAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert stConvert(bOutStruct);
    stConvert.field(pRootJson, "FlashTime", stInfo.nFlashTime);
    stConvert.field(pRootJson, "FlashFrequency", stInfo.enFlashFrequency);
    stConvert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    AlarmCopyToConvertParam_S stCopyToConvertParam = {
        "CopyTo", stInfo.nCopyToCount, stInfo.anCopyTo, NET_ALARM_COPY_TO_MAX_NUM, bOutStruct};
    deal_alarm_copy_to(pRootJson, stCopyToConvertParam);
}


/**
 * @brief 在 JSON 与 SDK PIR 告警配置之间转换。
 * @author ITC
 * @param [in,out] pRootJson 根据 bOutStruct 作为源或目标 JSON 对象。
 * @param [in,out] stInfo 根据 bOutStruct 作为源或目标 PIR 告警配置结构体。
 * @param [in] bOutStruct 为 TRUE 时将 JSON 解析到结构体；为 FALSE 时将结构体序列化到 JSON。
 * @return 无。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_PirAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert stConvert(bOutStruct);
    stConvert.field(pRootJson, "Enable", stInfo.bEnable);
    stConvert.field(pRootJson, "AlarmName", stInfo.strAlarmName);
    stConvert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    stConvert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
    AlarmCopyToConvertParam_S stCopyToConvertParam = {
        "CopyTo", stInfo.nCopyToCount, stInfo.anCopyTo, NET_ALARM_COPY_TO_MAX_NUM, bOutStruct};
    deal_alarm_copy_to(pRootJson, stCopyToConvertParam);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_LinkageList_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);

    if (bOutStruct)
    {
        convert.field(pRootJson, "AlarmOutputCount", stInfo.uAlarmOutputCount);
        convert.field_array(pRootJson, "AlarmOutput", stInfo.auAlarmOutput,
                           stInfo.uAlarmOutputCount, NET_MAX_ALARM_OUT_NUM);
        convert.field(pRootJson, "RecordChannelCount", stInfo.uRecordChannelCount);
        convert.field_array(pRootJson, "RecordChannel", stInfo.auRecordChannel,
                           stInfo.uRecordChannelCount, NET_CHANNEL_MAX);
        convert.field(pRootJson, "SnapshotChannelCount", stInfo.uSnapshotChannelCount);
        convert.field_array(pRootJson, "SnapshotChannel", stInfo.auSnapshotChannel,
                           stInfo.uSnapshotChannelCount, NET_CHANNEL_MAX);
    }
    else
    {
        convert.field(pRootJson, "AlarmOutputCount", stInfo.uAlarmOutputCount);
        convert.field_array(pRootJson, "AlarmOutput", stInfo.auAlarmOutput,
                           stInfo.uAlarmOutputCount, NET_MAX_ALARM_OUT_NUM);
        convert.field(pRootJson, "RecordChannelCount", stInfo.uRecordChannelCount);
        convert.field_array(pRootJson, "RecordChannel", stInfo.auRecordChannel,
                           stInfo.uRecordChannelCount, NET_CHANNEL_MAX);
        convert.field(pRootJson, "SnapshotChannelCount", stInfo.uSnapshotChannelCount);
        convert.field_array(pRootJson, "SnapshotChannel", stInfo.auSnapshotChannel,
                           stInfo.uSnapshotChannelCount, NET_CHANNEL_MAX);
    }

    /* 常规联动（邮件/上传中心/上传SD卡/声音/闪光报警灯） */
    convert.structure(pRootJson, "Tradition", stInfo.stTradition);
}

void SDKConvert::deal(Json::Object* pRootJson, NET_SoundLightAlarmTrigger_S& stInfo, bool bOutStruct)
{
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

void SDKConvert::deal(Json::Object* pRootJson, NET_TraditionLinkage_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "SendEmail", stInfo.bSendEmail);
    convert.field(pRootJson, "UploadToCenter", stInfo.bUploadToCenter);
    convert.field(pRootJson, "UploadSdCard", stInfo.bUploadSdCard);
    convert.field(pRootJson, "Sound", stInfo.bSound);
    convert.field(pRootJson, "FlashingLight", stInfo.bFlashingLight);
}


/* ==================== 移动侦测相关转换函数 ==================== */

void SDKConvert::deal(Json::Object* pRootJson, NET_MotionRegion_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AreaNo", stInfo.nAreaNo);
    convert.field(pRootJson, "RectLeft", stInfo.nRectLeft);
    convert.field(pRootJson, "RectTop", stInfo.nRectTop);
    convert.field(pRootJson, "RectRight", stInfo.nRectRight);
    convert.field(pRootJson, "RectBottom", stInfo.nRectBottom);
    convert.field(pRootJson, "CloseSensitivity", stInfo.nCloseSensitivity);
    convert.field(pRootJson, "DaytimeSensitivity", stInfo.nDaytimeSensitivity);
    convert.field(pRootJson, "NightSensitivity", stInfo.nNightSensitivity);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_MotionExpertMode_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "ExpertDayNightCtrl", stInfo.nExpertDayNightCtrl);
    convert.structure(pRootJson, "DayTime", stInfo.stDayTime);
    convert.field(pRootJson, "RegionCount", stInfo.uRegionCount);

    if (bOutStruct)
    {
        Json::Object* pRegions = Json::get(pRootJson, "Regions");
        if (pRegions)
        {
            int nCount = stInfo.uRegionCount;
            if (nCount > 16) nCount = 16;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRegion = Json::get(pRegions, strKey);
                if (pRegion)
                {
                    deal(pRegion, stInfo.astRegion[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRegions = Json::init();
        int nCount = stInfo.uRegionCount;
        if (nCount > 16) nCount = 16;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRegion = Json::init();
            deal(pRegion, stInfo.astRegion[i], bOutStruct);
            Json::add(pRegions, std::to_string(i).c_str(), pRegion);
        }
        Json::add(pRootJson, "Regions", pRegions);
    }
}


void SDKConvert::deal(Json::Object* pRootJson, NET_MotionNormalMode_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.field(pRootJson, "RegionType", stInfo.nRegionType);
    convert.field(pRootJson, "RectLeft", stInfo.nRectLeft);
    convert.field(pRootJson, "RectTop", stInfo.nRectTop);
    convert.field(pRootJson, "RectRight", stInfo.nRectRight);
    convert.field(pRootJson, "RectBottom", stInfo.nRectBottom);
    convert.field(pRootJson, "GridWidth", stInfo.uGridWidth);
    convert.field(pRootJson, "GridHeight", stInfo.uGridHeight);

    if (bOutStruct)
    {
        Json::Object* pGridArea = Json::get(pRootJson, "GridArea");
        if (pGridArea)
        {
            for (int i = 0; i < 18; i++)
            {
                std::string strRowKey = std::to_string(i);
                Json::Object* pRow = Json::get(pGridArea, strRowKey);
                if (pRow)
                {
                    for (int j = 0; j < 22; j++)
                    {
                        std::string strColKey = std::to_string(j);
                        int nVal = 0;
                        Json::get(pRow, strColKey, nVal);
                        stInfo.abyGridArea[i][j] = (BYTE)nVal;
                    }
                }
            }
        }
    }
    else
    {
        Json::Object* pGridArea = Json::init();
        for (int i = 0; i < 18; i++)
        {
            Json::Object* pRow = Json::init();
            for (int j = 0; j < 22; j++)
            {
                Json::add(pRow, std::to_string(j).c_str(), (int)stInfo.abyGridArea[i][j]);
            }
            Json::add(pGridArea, std::to_string(i).c_str(), pRow);
        }
        Json::add(pRootJson, "GridArea", pGridArea);
    }
}


void SDKConvert::deal(Json::Object* pRootJson, NET_MotionAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "DynamicAnalysisEnable", stInfo.bDynamicAnalysisEnable);
    convert.field(pRootJson, "Mode", stInfo.uMode);
    convert.structure(pRootJson, "NormalMode", stInfo.stNormalMode);
    convert.structure(pRootJson, "ExpertMode", stInfo.stExpertMode);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


/* ==================== 遮挡报警相关转换函数 ==================== */

void SDKConvert::deal(Json::Object* pRootJson, NET_TamperAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.uSensitivity);
    convert.field(pRootJson, "RectLeft", stInfo.nRectLeft);
    convert.field(pRootJson, "RectTop", stInfo.nRectTop);
    convert.field(pRootJson, "RectRight", stInfo.nRectRight);
    convert.field(pRootJson, "RectBottom", stInfo.nRectBottom);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


/* ==================== 越界检测相关转换函数 ==================== */

void SDKConvert::deal(Json::Object* pRootJson, NET_BoundaryPlane_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);

    if (bOutStruct)
    {
        double dVal = 0.0;
        if (Json::get(pRootJson, "StartPosX", dVal))
        {
            stInfo.fStartPosX = (FLOAT)dVal;
        }
        if (Json::get(pRootJson, "StartPosY", dVal))
        {
            stInfo.fStartPosY = (FLOAT)dVal;
        }
        if (Json::get(pRootJson, "EndPosX", dVal))
        {
            stInfo.fEndPosX = (FLOAT)dVal;
        }
        if (Json::get(pRootJson, "EndPosY", dVal))
        {
            stInfo.fEndPosY = (FLOAT)dVal;
        }
    }
    else
    {
        Json::add(pRootJson, "StartPosX", (double)stInfo.fStartPosX);
        Json::add(pRootJson, "StartPosY", (double)stInfo.fStartPosY);
        Json::add(pRootJson, "EndPosX", (double)stInfo.fEndPosX);
        Json::add(pRootJson, "EndPosY", (double)stInfo.fEndPosY);
    }

    convert.field(pRootJson, "CrossDirection", stInfo.enCrossDirection);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert_detection_targets(pRootJson, stInfo.uDetectionTargetCount, stInfo.auDetectionTarget, bOutStruct);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_CrossLineAlarmInfo_S& stInfo, bool bOutStruct)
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


/* ==================== 入侵检测相关转换函数 ==================== */

void SDKConvert::deal(Json::Object* pRootJson, NET_IntrusionRule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "PointCount", stInfo.uPointCount);

    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "PointX");
        if (pArray)
        {
            int nSize = Json::Array::size(pArray);
            for (int i = 0; i < nSize && i < 32; i++)
            {
                Json::Object* pItem = Json::Array::get(pArray, i);
                if (pItem)
                {
                    double dVal = 0.0;
                    Json::Value::get(pItem, dVal);
                    stInfo.afPointX[i] = (FLOAT)dVal;
                }
            }
        }
    }
    else
    {
        Json::Object* pArray = Json::Array::init();
        int nCount = stInfo.uPointCount;
        if (nCount > 32) nCount = 32;
        for (int i = 0; i < nCount; i++)
        {
            Json::Array::add(pArray, static_cast<float>(stInfo.afPointX[i]));
        }
        Json::add(pRootJson, "PointX", pArray);
    }

    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "PointY");
        if (pArray)
        {
            int nSize = Json::Array::size(pArray);
            for (int i = 0; i < nSize && i < 32; i++)
            {
                Json::Object* pItem = Json::Array::get(pArray, i);
                if (pItem)
                {
                    double dVal = 0.0;
                    Json::Value::get(pItem, dVal);
                    stInfo.afPointY[i] = (FLOAT)dVal;
                }
            }
        }
    }
    else
    {
        Json::Object* pArray = Json::Array::init();
        int nCount = stInfo.uPointCount;
        if (nCount > 32) nCount = 32;
        for (int i = 0; i < nCount; i++)
        {
            Json::Array::add(pArray, static_cast<float>(stInfo.afPointY[i]));
        }
        Json::add(pRootJson, "PointY", pArray);
    }

    convert.field(pRootJson, "TimeThreshold", stInfo.nTimeThreshold);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert_detection_targets(pRootJson, stInfo.uDetectionTargetCount, stInfo.auDetectionTarget, bOutStruct);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_IntrusionAlarmInfo_S& stInfo, bool bOutStruct)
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


/* ==================== 徘徊侦测相关转换函数 ==================== */

void SDKConvert::deal(Json::Object* pRootJson, NET_LoiteringRule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "PointCount", stInfo.uPointCount);

    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "PointX");
        if (pArray)
        {
            int nSize = Json::Array::size(pArray);
            for (int i = 0; i < nSize && i < 32; i++)
            {
                Json::Object* pItem = Json::Array::get(pArray, i);
                if (pItem)
                {
                    double dVal = 0.0;
                    Json::Value::get(pItem, dVal);
                    stInfo.afPointX[i] = (FLOAT)dVal;
                }
            }
        }
    }
    else
    {
        Json::Object* pArray = Json::Array::init();
        int nCount = stInfo.uPointCount;
        if (nCount > 32) nCount = 32;
        for (int i = 0; i < nCount; i++)
        {
            Json::Array::add(pArray, static_cast<float>(stInfo.afPointX[i]));
        }
        Json::add(pRootJson, "PointX", pArray);
    }

    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "PointY");
        if (pArray)
        {
            int nSize = Json::Array::size(pArray);
            for (int i = 0; i < nSize && i < 32; i++)
            {
                Json::Object* pItem = Json::Array::get(pArray, i);
                if (pItem)
                {
                    double dVal = 0.0;
                    Json::Value::get(pItem, dVal);
                    stInfo.afPointY[i] = (FLOAT)dVal;
                }
            }
        }
    }
    else
    {
        Json::Object* pArray = Json::Array::init();
        int nCount = stInfo.uPointCount;
        if (nCount > 32) nCount = 32;
        for (int i = 0; i < nCount; i++)
        {
            Json::Array::add(pArray, static_cast<float>(stInfo.afPointY[i]));
        }
        Json::add(pRootJson, "PointY", pArray);
    }

    convert.field(pRootJson, "TimeThreshold", stInfo.nTimeThreshold);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert_detection_targets(pRootJson, stInfo.uDetectionTargetCount, stInfo.auDetectionTarget, bOutStruct);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_LoiteringAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    convert.field(pRootJson, "Mode", stInfo.nMode);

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


void SDKConvert::deal(Json::Object* pRootJson, NET_SceneChangeAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_CrowdGatheringRule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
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

    convert.field(pRootJson, "ObjectOccup", stInfo.nObjectOccup);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_CrowdGatheringAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    convert.field(pRootJson, "Mode", stInfo.nMode);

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
                    deal(pRule, stInfo.astRule[i], bOutStruct);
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
            deal(pRule, stInfo.astRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }

    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_ParkingRule_S& stInfo, bool bOutStruct)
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

    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.field(pRootJson, "TimeThreshold", stInfo.nTimeThreshold);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_ParkingAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    convert.field(pRootJson, "Mode", stInfo.nMode);

    if (bOutStruct)
    {
        Json::Object* pRules = Json::get(pRootJson, "Rules");
        if (pRules)
        {
            int nCount = stInfo.uRuleCount;
            if (nCount > 8) nCount = 8;
            for (int i = 0; i < nCount; i++)
            {
                std::string strKey = std::to_string(i);
                Json::Object* pRule = Json::get(pRules, strKey);
                if (pRule)
                {
                    deal(pRule, stInfo.astRule[i], bOutStruct);
                }
            }
        }
    }
    else
    {
        Json::Object* pRules = Json::init();
        int nCount = stInfo.uRuleCount;
        if (nCount > 8) nCount = 8;
        for (int i = 0; i < nCount; i++)
        {
            Json::Object* pRule = Json::init();
            deal(pRule, stInfo.astRule[i], bOutStruct);
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }

    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_UnattendedObjectRule_S& stInfo, bool bOutStruct)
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

    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.field(pRootJson, "TimeThreshold", stInfo.nTimeThreshold);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_UnattendedObjectAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    convert.field(pRootJson, "Mode", stInfo.nMode);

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


void SDKConvert::deal(Json::Object* pRootJson, NET_ObjectRemovalRule_S& stInfo, bool bOutStruct)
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

    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert.field(pRootJson, "TimeThreshold", stInfo.nTimeThreshold);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_ObjectRemovalAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "RuleCount", stInfo.uRuleCount);
    convert.field(pRootJson, "Mode", stInfo.nMode);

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


/* ===================== 垃圾暴露检测配置 ============================== */
void SDKConvert::deal(Json::Object* pRootJson, NET_GarbageExposureRule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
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
}


void SDKConvert::deal(Json::Object* pRootJson, NET_GarbageExposureCfg_S& stInfo, bool bOutStruct)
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


/* ===================== 垃圾满溢检测配置 ============================== */
void SDKConvert::deal(Json::Object* pRootJson, NET_GarbageOverflowRule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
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
}


void SDKConvert::deal(Json::Object* pRootJson, NET_GarbageOverflowCfg_S& stInfo, bool bOutStruct)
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
    convert.field(pRootJson, "TimeThreshold", stInfo.nTimeThreshold);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


/* ===================== 单规则智能检测配置 ============================== */
void SDKConvert::deal(Json::Object* pRootJson, NET_AiSimpleRule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
}


/* ===================== 智能事件配置 ============================== */
void SDKConvert::deal(Json::Object* pRootJson, NET_SmartRegion_S& stInfo, bool bOutStruct)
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


void SDKConvert::deal(Json::Object* pRootJson, NET_SmartRegionRule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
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
    convert.field(pRootJson, "TimeThreshold", stInfo.nTimeThreshold);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
    convert_detection_targets(pRootJson, stInfo.uDetectionTargetCount, stInfo.auDetectionTarget, bOutStruct);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_SmartLineRule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    if (bOutStruct)
    {
        double dVal = 0.0;
        if (Json::get(pRootJson, "StartPosX", dVal))
        {
            stInfo.fStartPosX = (FLOAT)dVal;
        }
        if (Json::get(pRootJson, "StartPosY", dVal))
        {
            stInfo.fStartPosY = (FLOAT)dVal;
        }
        if (Json::get(pRootJson, "EndPosX", dVal))
        {
            stInfo.fEndPosX = (FLOAT)dVal;
        }
        if (Json::get(pRootJson, "EndPosY", dVal))
        {
            stInfo.fEndPosY = (FLOAT)dVal;
        }
    }
    else
    {
        Json::add(pRootJson, "StartPosX", (double)stInfo.fStartPosX);
        Json::add(pRootJson, "StartPosY", (double)stInfo.fStartPosY);
        Json::add(pRootJson, "EndPosX", (double)stInfo.fEndPosX);
        Json::add(pRootJson, "EndPosY", (double)stInfo.fEndPosY);
    }
    convert.field(pRootJson, "CrossDirection", stInfo.enCrossDirection);
    convert.field(pRootJson, "Sensitivity", stInfo.nSensitivity);
}


/* ===================== Audio anomaly alarm config ============================== */
void SDKConvert::deal(Json::Object* pRootJson, NET_AudioAnomalyAlarmInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Channel", stInfo.uChannel);
    convert.field(pRootJson, "Enable", stInfo.bEnable);
    convert.field(pRootJson, "Mode", stInfo.nMode);
    convert.field(pRootJson, "AudioInputAnomaly", stInfo.bAudioInputAnomaly);
    convert.field(pRootJson, "UpEnable", stInfo.bUpEnable);
    convert.field(pRootJson, "UpSensitivity", stInfo.nUpSensitivity);
    convert.field(pRootJson, "UpThreshold", stInfo.nUpThreshold);
    convert.field(pRootJson, "DownEnable", stInfo.bDownEnable);
    convert.field(pRootJson, "DownSensitivity", stInfo.nDownSensitivity);
    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/**
 * @brief 转换音频异常侦测实时音量信息。
 * @author ITC
 * @param [in,out] pRootJson JSON 数据对象。
 * @param [in,out] stInfo 音频异常侦测实时音量结构体。
 * @param [in] bOutStruct 为 true 时将 JSON 转换为结构体，否则将结构体转换为 JSON。
 * @return 无。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AudioAnomalyCurrentDb_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Valid", stInfo.bValid);
    convert.field(pRootJson, "CurrentDb", stInfo.fCurrentDb);
}

void SDKConvert::deal(Json::Object* pRootJson, NET_EnterRegionAlarmInfo_S& stInfo, bool bOutStruct)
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
                    stInfo.stRule[i].nTimeThreshold = 0;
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
            Json::remove(pRule, "TimeThreshold");
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }

    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_LeaveRegionAlarmInfo_S& stInfo, bool bOutStruct)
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
                    stInfo.stRule[i].nTimeThreshold = 0;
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
            Json::remove(pRule, "TimeThreshold");
            Json::add(pRules, std::to_string(i).c_str(), pRule);
        }
        Json::add(pRootJson, "Rules", pRules);
    }

    convert.structure(pRootJson, "AlarmSchedule", stInfo.stAlarmSchedule);
    convert.structure(pRootJson, "LinkageList", stInfo.stLinkageList);
}

/* ==================== 布防时间和联动相关转换函数 ==================== */

void SDKConvert::deal(Json::Object* pRootJson, NET_SchedTime_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "StartHour", stInfo.nStartHour);
    convert.field(pRootJson, "StartMinute", stInfo.nStartMinute);
    convert.field(pRootJson, "EndHour", stInfo.nEndHour);
    convert.field(pRootJson, "EndMinute", stInfo.nEndMinute);
}


void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmSchedule_S& stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    SDKConvert::CSDKConvert convert(bOutStruct);

    // 处理每天的时间段数量
    if (bOutStruct)
    {
        // JSON -> 结构体
        Json::Object* pTimeSectionCount = Json::get(pRootJson, "TimeSectionCount");
        if (pTimeSectionCount)
        {
            for (int day = 0; day < 7; day++)
            {
                std::string strKey = std::to_string(day);
                int nCount = 0;
                Json::get(pTimeSectionCount, strKey, nCount);
                stInfo.uTimeSectionCount[day] = nCount;
            }
        }

        // 处理每天的时间段数组
        Json::Object* pTimeSections = Json::get(pRootJson, "TimeSections");
        if (pTimeSections)
        {
            for (int day = 0; day < 7; day++)
            {
                std::string strDayKey = std::to_string(day);
                Json::Object* pDaySections = Json::get(pTimeSections, strDayKey);
                if (pDaySections)
                {
                    int nCount = stInfo.uTimeSectionCount[day];
                    if (nCount > NET_PLAN_SECTION_NUM) nCount = NET_PLAN_SECTION_NUM;

                    for (int i = 0; i < nCount; i++)
                    {
                        std::string strIdxKey = std::to_string(i);
                        Json::Object* pTimeItem = Json::get(pDaySections, strIdxKey);
                        if (pTimeItem)
                        {
                            deal(pTimeItem, stInfo.astTimeSection[day][i], bOutStruct);
                        }
                    }
                }
            }
        }
    }
    else
    {
        // 结构体 -> JSON
        Json::Object* pTimeSectionCount = Json::init();
        for (int day = 0; day < 7; day++)
        {
            Json::add(pTimeSectionCount, std::to_string(day).c_str(), stInfo.uTimeSectionCount[day]);
        }
        Json::add(pRootJson, "TimeSectionCount", pTimeSectionCount);

        Json::Object* pTimeSections = Json::init();
        for (int day = 0; day < 7; day++)
        {
            int nCount = stInfo.uTimeSectionCount[day];
            if (nCount > NET_PLAN_SECTION_NUM) nCount = NET_PLAN_SECTION_NUM;

            Json::Object* pDaySections = Json::init();
            for (int i = 0; i < nCount; i++)
            {
                Json::Object* pTimeItem = Json::init();
                deal(pTimeItem, stInfo.astTimeSection[day][i], bOutStruct);
                Json::add(pDaySections, std::to_string(i).c_str(), pTimeItem);
            }
            Json::add(pTimeSections, std::to_string(day).c_str(), pDaySections);
        }
        Json::add(pRootJson, "TimeSections", pTimeSections);
    }
}
/* ==================== 课堂 AI 分析统计报文（0x62xx 子段） ==================== */

/**
 * @brief 双向转换三类报文共用的头部字段
 * @param [in,out] pRootJson 目标 JSON 对象
 * @param [in,out] stHead 报文头
 * @param [in] bOutStruct true 表示 JSON 转结构体，false 表示结构体转 JSON
 * @return 无
 */
static void classroom_stats_head_fields(Json::Object *pRootJson, NET_ClassroomStatsHead_S &stHead,
                                        bool bOutStruct)
{
    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "Magic", stHead.u32Magic);
    /* UINT16 没有对应的 field 重载，统一经 int 中转，两个方向都安全 */
    int nVersion = static_cast<int>(stHead.u16Version);
    int nMsgType = static_cast<int>(stHead.u16MsgType);
    convert.field(pRootJson, "Version", nVersion);
    convert.field(pRootJson, "MsgType", nMsgType);
    stHead.u16Version = static_cast<UINT16>(nVersion);
    stHead.u16MsgType = static_cast<UINT16>(nMsgType);
    convert.field(pRootJson, "MsgSeq", stHead.u32MsgSeq);
    convert.field(pRootJson, "PayloadLen", stHead.u32PayloadLen);
    convert.field(pRootJson, "Flags", stHead.u32Flags);
    convert.field(pRootJson, "Channel", stHead.u32Channel);
    convert.field(pRootJson, "SessionId", stHead.llSessionId);
    convert.field(pRootJson, "SessionWallMs", stHead.llSessionWallMs);
    convert.field(pRootJson, "WallMs", stHead.llWallMs);
    convert.field(pRootJson, "MonoMs", stHead.llMonoMs);
    convert.field(pRootJson, "DeviceRole", stHead.nDeviceRole);
}

/**
 * @brief 输出 int32 定长数组
 * @param [in,out] pRootJson 目标 JSON 对象
 * @param [in] pszKey JSON 键名
 * @param [in] pValues 数组首地址
 * @param [in] nCount 元素个数
 * @return 无
 */
static void classroom_int_array(Json::Object *pRootJson, const char *pszKey, const INT32 *pValues, int nCount)
{
    if (!pRootJson || !pszKey || !pValues || nCount <= 0)
    {
        return;
    }
    Json::add(pRootJson, pszKey, Json::Array::init(reinterpret_cast<const int *>(pValues), nCount));
}

/**
 * @brief 输出 int64 定长数组（毫秒时长，单节课量级远小于 INT32 上限）
 * @param [in,out] pRootJson 目标 JSON 对象
 * @param [in] pszKey JSON 键名
 * @param [in] pValues 数组首地址
 * @param [in] nCount 元素个数
 * @return 无
 */
static void classroom_ms_array(Json::Object *pRootJson, const char *pszKey, const INT64 *pValues, int nCount)
{
    if (!pRootJson || !pszKey || !pValues || nCount <= 0)
    {
        return;
    }
    Json::Object *pArray = Json::Array::init();
    if (!pArray)
    {
        return;
    }
    for (int i = 0; i < nCount; ++i)
    {
        Json::Array::add(pArray, static_cast<int>(pValues[i]));
    }
    Json::add(pRootJson, pszKey, pArray);
}

/**
 * @brief 从 JSON 读回 int32 定长数组，缺省元素保持调用方预置值
 * @param [in] pRootJson 源 JSON 对象
 * @param [in] pszKey JSON 键名
 * @param [out] pValues 数组首地址
 * @param [in] nCount 数组容量
 * @return 无
 */
static void classroom_int_array_read(Json::Object *pRootJson, const char *pszKey,
                                     INT32 *pValues, int nCount)
{
    if (!pRootJson || !pszKey || !pValues || nCount <= 0)
    {
        return;
    }
    Json::Object *pArray = Json::get(pRootJson, pszKey);
    const int nSize = Json::Array::size(pArray);
    for (int i = 0; i < nSize && i < nCount; ++i)
    {
        Json::Object *pItem = Json::Array::get(pArray, i);
        if (!pItem)
        {
            continue;
        }
        int nValue = 0;
        Json::Value::get(pItem, nValue);
        pValues[i] = static_cast<INT32>(nValue);
    }
}

/**
 * @brief 从 JSON 读回 int64 定长数组（毫秒量级 < 2^53，double 中转可精确还原）
 * @param [in] pRootJson 源 JSON 对象
 * @param [in] pszKey JSON 键名
 * @param [out] pValues 数组首地址
 * @param [in] nCount 数组容量
 * @return 无
 */
static void classroom_ms_array_read(Json::Object *pRootJson, const char *pszKey,
                                    INT64 *pValues, int nCount)
{
    if (!pRootJson || !pszKey || !pValues || nCount <= 0)
    {
        return;
    }
    Json::Object *pArray = Json::get(pRootJson, pszKey);
    const int nSize = Json::Array::size(pArray);
    for (int i = 0; i < nSize && i < nCount; ++i)
    {
        Json::Object *pItem = Json::Array::get(pArray, i);
        if (!pItem)
        {
            continue;
        }
        double dValue = 0.0;
        Json::Value::get(pItem, dValue);
        pValues[i] = static_cast<INT64>(dValue);
    }
}

void SDKConvert::deal(Json::Object *pRootJson, NET_ClassroomStatsCounters_S &stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    classroom_stats_head_fields(pRootJson, stInfo.stHead, bOutStruct);

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "PresentNum", stInfo.nPresentNum);
    convert.field(pRootJson, "NamedNum", stInfo.nNamedNum);
    convert.field(pRootJson, "ExpectedNum", stInfo.nExpectedNum);
    convert.field(pRootJson, "AbsentNum", stInfo.nAbsentNum);
    convert.field(pRootJson, "AttendFlags", stInfo.u32Flags);
    convert.field(pRootJson, "ClassStartWallMs", stInfo.llClassStartWallMs);
    convert.field(pRootJson, "PersonMax", stInfo.nPersonMax);
    convert.field(pRootJson, "PersonNum", stInfo.nPersonNum);
    convert.field(pRootJson, "StudentNum", stInfo.nStudentNum);
    convert.field(pRootJson, "TeacherNum", stInfo.nTeacherNum);
    convert.field(pRootJson, "StuEvidence", stInfo.nStuEvidence);
    convert.field(pRootJson, "LeftMid", stInfo.nLeftMid);
    convert.field(pRootJson, "StuAttentionPct", stInfo.nStuAttentionPct);
    convert.field(pRootJson, "DisciplinePct", stInfo.nDisciplinePct);
    convert.field(pRootJson, "GatherNum", stInfo.nGatherNum);
    convert.field(pRootJson, "DeskLeanNum", stInfo.nDeskLeanNum);
    convert.field(pRootJson, "PatrolAgeSec", stInfo.nPatrolAgeSec);
    convert.field(pRootJson, "AlertActiveMask", stInfo.u32AlertActiveMask);

    if (bOutStruct)
    {
        classroom_int_array_read(pRootJson, "ActionBegin", stInfo.nActionBegin, 6);
        classroom_int_array_read(pRootJson, "ExprBegin", stInfo.nExprBegin, 7);
        classroom_int_array_read(pRootJson, "TeachBegin", stInfo.nTeachBegin, 5);
        classroom_int_array_read(pRootJson, "StudyBegin", stInfo.nStudyBegin, 5);
        classroom_int_array_read(pRootJson, "AlertBegin", stInfo.nAlertBegin,
                                 NET_CLASSROOM_STATS_ALERT_NUM);
        classroom_ms_array_read(pRootJson, "TeachActiveMs", stInfo.llTeachActiveMs, 5);
        classroom_ms_array_read(pRootJson, "StudyActiveMs", stInfo.llStudyActiveMs, 5);
    }
    else
    {
        classroom_int_array(pRootJson, "ActionBegin", stInfo.nActionBegin, 6);
        classroom_int_array(pRootJson, "ExprBegin", stInfo.nExprBegin, 7);
        classroom_int_array(pRootJson, "TeachBegin", stInfo.nTeachBegin, 5);
        classroom_int_array(pRootJson, "StudyBegin", stInfo.nStudyBegin, 5);
        classroom_int_array(pRootJson, "AlertBegin", stInfo.nAlertBegin,
                            NET_CLASSROOM_STATS_ALERT_NUM);
        classroom_ms_array(pRootJson, "TeachActiveMs", stInfo.llTeachActiveMs, 5);
        classroom_ms_array(pRootJson, "StudyActiveMs", stInfo.llStudyActiveMs, 5);
    }
}

void SDKConvert::deal(Json::Object *pRootJson, NET_ClassroomStatsSegments_S &stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    classroom_stats_head_fields(pRootJson, stInfo.stHead, bOutStruct);
    SDKConvert::CSDKConvert convert(bOutStruct);

    if (bOutStruct)
    {
        Json::Object *pItems = Json::get(pRootJson, "Items");
        const UINT32 uJsonCount = pItems ? static_cast<UINT32>(Json::Array::size(pItems)) : 0;
        UINT32 uCount = stInfo.u32Count;
        if (0 == uCount || uCount > uJsonCount)
        {
            uCount = uJsonCount;
        }
        if (uCount > NET_CLASSROOM_STATS_SEG_MAX)
        {
            uCount = NET_CLASSROOM_STATS_SEG_MAX;
        }

        for (UINT32 i = 0; i < uCount; ++i)
        {
            Json::Object *pItem = Json::Array::get(pItems, static_cast<int>(i));
            if (!pItem)
            {
                continue;
            }
            NET_ClassroomSegItem_S stItem = stInfo.arrItems[i];
            int nKind = static_cast<int>(stItem.u8Kind);
            int nPhase = static_cast<int>(stItem.u8Phase);
            int nBehavior = static_cast<int>(stItem.u16Behavior);
            convert.field(pItem, "Kind", nKind);
            convert.field(pItem, "Phase", nPhase);
            convert.field(pItem, "Behavior", nBehavior);
            stItem.u8Kind = static_cast<BYTE>(nKind);
            stItem.u8Phase = static_cast<BYTE>(nPhase);
            stItem.u16Behavior = static_cast<UINT16>(nBehavior);
            convert.field(pItem, "PersonID", stItem.nPersonID);
            convert.field(pItem, "SeatID", stItem.nSeatID);
            convert.field(pItem, "ExprClass", stItem.nExprClass);
            convert.field(pItem, "BeginWallMs", stItem.llBeginWallMs);
            convert.field(pItem, "EndWallMs", stItem.llEndWallMs);
            convert.field(pItem, "DurationMs", stItem.llDurationMs);
            convert.field(pItem, "EventSeq", stItem.llEventSeq);
            stInfo.arrItems[i] = stItem;
        }
        stInfo.u32Count = uCount;
    }
    else
    {
        UINT32 uCount = stInfo.u32Count;
        if (uCount > NET_CLASSROOM_STATS_SEG_MAX)
        {
            uCount = NET_CLASSROOM_STATS_SEG_MAX;
        }
        Json::add(pRootJson, "Count", uCount);
        Json::Object *pItems = Json::Array::init();
        if (!pItems)
        {
            return;
        }
        for (UINT32 i = 0; i < uCount; ++i)
        {
            NET_ClassroomSegItem_S stItem = stInfo.arrItems[i];
            Json::Object *pItem = Json::init();
            if (!pItem)
            {
                continue;
            }
            int nKind = static_cast<int>(stItem.u8Kind);
            int nPhase = static_cast<int>(stItem.u8Phase);
            int nBehavior = static_cast<int>(stItem.u16Behavior);
            convert.field(pItem, "Kind", nKind);
            convert.field(pItem, "Phase", nPhase);
            convert.field(pItem, "Behavior", nBehavior);
            convert.field(pItem, "PersonID", stItem.nPersonID);
            convert.field(pItem, "SeatID", stItem.nSeatID);
            convert.field(pItem, "ExprClass", stItem.nExprClass);
            convert.field(pItem, "BeginWallMs", stItem.llBeginWallMs);
            convert.field(pItem, "EndWallMs", stItem.llEndWallMs);
            convert.field(pItem, "DurationMs", stItem.llDurationMs);
            convert.field(pItem, "EventSeq", stItem.llEventSeq);
            Json::Array::add(pItems, pItem);
        }
        Json::add(pRootJson, "Items", pItems);
    }
}

void SDKConvert::deal(Json::Object *pRootJson, NET_ClassroomStatsAlerts_S &stInfo, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }
    classroom_stats_head_fields(pRootJson, stInfo.stHead, bOutStruct);
    SDKConvert::CSDKConvert convert(bOutStruct);

    if (bOutStruct)
    {
        Json::Object *pItems = Json::get(pRootJson, "Items");
        const UINT32 uJsonCount = pItems ? static_cast<UINT32>(Json::Array::size(pItems)) : 0;
        UINT32 uCount = stInfo.u32Count;
        if (0 == uCount || uCount > uJsonCount)
        {
            uCount = uJsonCount;
        }
        if (uCount > NET_CLASSROOM_STATS_ALERT_MAX)
        {
            uCount = NET_CLASSROOM_STATS_ALERT_MAX;
        }

        for (UINT32 i = 0; i < uCount; ++i)
        {
            Json::Object *pItem = Json::Array::get(pItems, static_cast<int>(i));
            if (!pItem)
            {
                continue;
            }
            NET_ClassroomAlertItem_S stItem = stInfo.arrItems[i];
            int nType = static_cast<int>(stItem.u16Type);
            int nPhase = static_cast<int>(stItem.u16Phase);
            convert.field(pItem, "Type", nType);
            convert.field(pItem, "Phase", nPhase);
            stItem.u16Type = static_cast<UINT16>(nType);
            stItem.u16Phase = static_cast<UINT16>(nPhase);
            convert.field(pItem, "Value", stItem.nValue);
            convert.field(pItem, "WallMs", stItem.llWallMs);
            convert.field(pItem, "BeginWallMs", stItem.llBeginWallMs);
            convert.field(pItem, "DurationMs", stItem.llDurationMs);
            convert.field(pItem, "EventSeq", stItem.llEventSeq);
            stInfo.arrItems[i] = stItem;
        }
        stInfo.u32Count = uCount;
    }
    else
    {
        UINT32 uCount = stInfo.u32Count;
        if (uCount > NET_CLASSROOM_STATS_ALERT_MAX)
        {
            uCount = NET_CLASSROOM_STATS_ALERT_MAX;
        }
        Json::add(pRootJson, "Count", uCount);
        Json::Object *pItems = Json::Array::init();
        if (!pItems)
        {
            return;
        }
        for (UINT32 i = 0; i < uCount; ++i)
        {
            NET_ClassroomAlertItem_S stItem = stInfo.arrItems[i];
            Json::Object *pItem = Json::init();
            if (!pItem)
            {
                continue;
            }
            int nType = static_cast<int>(stItem.u16Type);
            int nPhase = static_cast<int>(stItem.u16Phase);
            convert.field(pItem, "Type", nType);
            convert.field(pItem, "Phase", nPhase);
            convert.field(pItem, "Value", stItem.nValue);
            convert.field(pItem, "WallMs", stItem.llWallMs);
            convert.field(pItem, "BeginWallMs", stItem.llBeginWallMs);
            convert.field(pItem, "DurationMs", stItem.llDurationMs);
            convert.field(pItem, "EventSeq", stItem.llEventSeq);
            Json::Array::add(pItems, pItem);
        }
        Json::add(pRootJson, "Items", pItems);
    }
}

/**
 * @brief 在 JSON 与多区域触发告警的区域明细结构之间转换。
 * @details 区域顶点按 PointX/PointY 两个浮点数组传输，顶点数由 PointCount 给出。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmRegionItem_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "RuleID", (int&)stInfo.uRuleID);
    convert.field(pRootJson, "PeopleCount", (int&)stInfo.uPeopleCount);
    convert.field(pRootJson, "PointCount", (int&)stInfo.uPointCount);

    if (bOutStruct)
    {
        JsonToFloatArray(pRootJson, "PointX", stInfo.afPointX, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
        JsonToFloatArray(pRootJson, "PointY", stInfo.afPointY, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
    }
    else
    {
        FloatArrayToJson(pRootJson, "PointX", stInfo.afPointX, (int)stInfo.uPointCount, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
        FloatArrayToJson(pRootJson, "PointY", stInfo.afPointY, (int)stInfo.uPointCount, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
    }
}

/**
 * @brief 在 JSON 与多区域触发告警结构之间转换。
 * @details 只上报本次触发的区域，Regions 数组元素与 stRegions 一一对应；
 *          图片通过 Base64 传输，客户端输入方向会分配图片内存，调用方必须在回调结束后释放。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmRegionTriggerInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    convert.field(pRootJson, "RegionCount", (int&)stInfo.uRegionCount);
    convert.field(pRootJson, "ObjectType", (int&)stInfo.uObjectType);
    convert.field(pRootJson, "Confidence", stInfo.fConfidence);
    convert.field(pRootJson, "Left", (int&)stInfo.nLeft);
    convert.field(pRootJson, "Top", (int&)stInfo.nTop);
    convert.field(pRootJson, "Right", (int&)stInfo.nRight);
    convert.field(pRootJson, "Bottom", (int&)stInfo.nBottom);
    CharArrayField(pRootJson, "ObjectID", stInfo.strObjectID, bOutStruct);
    convert.field(pRootJson, "PanoramaImgLen", (int&)stInfo.uPanoramaImgLen);
    ImageBase64Field(pRootJson, "PanoramaImgBase64", stInfo.byPanoramaImg, stInfo.uPanoramaImgLen, bOutStruct);
    convert.field(pRootJson, "ImgLen", (int&)stInfo.uImgLen);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);

    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, "Regions");
        int nSize = Json::Array::size(pArray);
        UINT32 uCount = stInfo.uRegionCount;
        if (uCount == 0 || uCount > (UINT32)nSize)
        {
            uCount = (UINT32)nSize;
        }
        if (uCount > NET_ALARM_REGION_MAX_NUM)
        {
            uCount = NET_ALARM_REGION_MAX_NUM;
        }

        for (UINT32 i = 0; i < uCount; ++i)
        {
            Json::Object* pItem = Json::Array::get(pArray, (int)i);
            SDKConvert::deal(pItem, stInfo.stRegions[i], true);
        }
        stInfo.uRegionCount = uCount;
    }
    else
    {
        Json::Object* pArray = Json::Array::init();
        UINT32 uCount = stInfo.uRegionCount;
        if (uCount > NET_ALARM_REGION_MAX_NUM)
        {
            uCount = NET_ALARM_REGION_MAX_NUM;
        }

        for (UINT32 i = 0; i < uCount; ++i)
        {
            Json::Object* pItem = Json::init();
            SDKConvert::deal(pItem, stInfo.stRegions[i], false);
            Json::Array::add(pArray, pItem);
        }
        Json::add(pRootJson, "Regions", pArray);
    }

    ImageBase64Field(pRootJson, "ImgDataBase64", stInfo.byImgData, stInfo.uImgLen, bOutStruct);
}

/**
 * @brief 智慧零售目标明细数组在 JSON 与结构体数组之间双向转换
 * @details 数量按 JSON 实际元素数与结构体名额收敛，超出 NET_ALARM_RETAIL_TARGET_MAX_NUM
 *          的部分双向都截断，避免越界写。
 * @param [in,out] pRootJson 目标 JSON 对象
 * @param [in] strKey 数组在 JSON 中的键名
 * @param [in,out] pstTargets 目标明细数组
 * @param [in,out] uCount 明细数量
 * @param [in] bOutStruct true=JSON 转结构体，false=结构体转 JSON
 * @return 无
 */
static void DealRetailTargetArray(Json::Object* pRootJson, const std::string& strKey,
                                  NET_AlarmRetailTarget_S* pstTargets, UINT32& uCount, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, strKey);
        int nSize = Json::Array::size(pArray);
        UINT32 uTake = uCount;
        if (uTake == 0 || uTake > (UINT32)nSize)
        {
            uTake = (UINT32)nSize;
        }
        if (uTake > NET_ALARM_RETAIL_TARGET_MAX_NUM)
        {
            uTake = NET_ALARM_RETAIL_TARGET_MAX_NUM;
        }

        for (UINT32 i = 0; i < uTake; ++i)
        {
            Json::Object* pItem = Json::Array::get(pArray, (int)i);
            SDKConvert::deal(pItem, pstTargets[i], true);
        }
        uCount = uTake;
    }
    else
    {
        Json::Object* pArray = Json::Array::init();
        UINT32 uTake = uCount;
        if (uTake > NET_ALARM_RETAIL_TARGET_MAX_NUM)
        {
            uTake = NET_ALARM_RETAIL_TARGET_MAX_NUM;
        }

        for (UINT32 i = 0; i < uTake; ++i)
        {
            Json::Object* pItem = Json::init();
            SDKConvert::deal(pItem, pstTargets[i], false);
            Json::Array::add(pArray, pItem);
        }
        Json::add(pRootJson, strKey, pArray);
    }
}

/**
 * @brief 智慧零售区域明细数组在 JSON 与结构体数组之间双向转换
 * @details 与目标明细数组同构，数量上限为 NET_ALARM_REGION_MAX_NUM。
 * @param [in,out] pRootJson 目标 JSON 对象
 * @param [in] strKey 数组在 JSON 中的键名
 * @param [in,out] pstRegions 区域明细数组
 * @param [in,out] uCount 明细数量
 * @param [in] bOutStruct true=JSON 转结构体，false=结构体转 JSON
 * @return 无
 */
static void DealRetailRegionArray(Json::Object* pRootJson, const std::string& strKey,
                                  NET_AlarmRetailRegion_S* pstRegions, UINT32& uCount, bool bOutStruct)
{
    if (!pRootJson)
    {
        return;
    }

    if (bOutStruct)
    {
        Json::Object* pArray = Json::get(pRootJson, strKey);
        int nSize = Json::Array::size(pArray);
        UINT32 uTake = uCount;
        if (uTake == 0 || uTake > (UINT32)nSize)
        {
            uTake = (UINT32)nSize;
        }
        if (uTake > NET_ALARM_REGION_MAX_NUM)
        {
            uTake = NET_ALARM_REGION_MAX_NUM;
        }

        for (UINT32 i = 0; i < uTake; ++i)
        {
            Json::Object* pItem = Json::Array::get(pArray, (int)i);
            SDKConvert::deal(pItem, pstRegions[i], true);
        }
        uCount = uTake;
    }
    else
    {
        Json::Object* pArray = Json::Array::init();
        UINT32 uTake = uCount;
        if (uTake > NET_ALARM_REGION_MAX_NUM)
        {
            uTake = NET_ALARM_REGION_MAX_NUM;
        }

        for (UINT32 i = 0; i < uTake; ++i)
        {
            Json::Object* pItem = Json::init();
            SDKConvert::deal(pItem, pstRegions[i], false);
            Json::Array::add(pArray, pItem);
        }
        Json::add(pRootJson, strKey, pArray);
    }
}

/**
 * @brief 智慧零售场景单个目标明细（类别、置信度、识别框）转 JSON
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmRetailTarget_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "ObjectType", (int&)stInfo.uObjectType);
    convert.field(pRootJson, "Confidence", stInfo.fConfidence);
    convert.field(pRootJson, "Left", stInfo.nLeft);
    convert.field(pRootJson, "Top", stInfo.nTop);
    convert.field(pRootJson, "Right", stInfo.nRight);
    convert.field(pRootJson, "Bottom", stInfo.nBottom);
    convert.field(pRootJson, "TrackId", stInfo.nTrackId);
}

/**
 * @brief 智慧零售场景单个区域明细（区域 id、区域坐标、文字类目）转 JSON
 * @details 区域顶点按 PointX/PointY 两个浮点数组传输，顶点数由 PointCount 给出。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmRetailRegion_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "RuleID", (int&)stInfo.uRuleID);
    convert.field(pRootJson, "PointCount", (int&)stInfo.uPointCount);
    CharArrayField(pRootJson, "Category", stInfo.strCategory, bOutStruct);

    if (bOutStruct)
    {
        JsonToFloatArray(pRootJson, "PointX", stInfo.afPointX, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
        JsonToFloatArray(pRootJson, "PointY", stInfo.afPointY, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
    }
    else
    {
        FloatArrayToJson(pRootJson, "PointX", stInfo.afPointX, (int)stInfo.uPointCount, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
        FloatArrayToJson(pRootJson, "PointY", stInfo.afPointY, (int)stInfo.uPointCount, NET_AI_SIMPLE_REGION_POINT_MAX_NUM);
    }
}

/**
 * @brief 人员计数告警报文（0x3047）转 JSON
 * @details 目标明细走 Targets 数组，全景图走 Base64；TargetCount 为本次携带的明细数量，
 *          PeopleCount 为画面内人员总数。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmPeopleCountingInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    convert.field(pRootJson, "TargetCount", (int&)stInfo.uTargetCount);
    convert.field(pRootJson, "PeopleCount", (int&)stInfo.uPeopleCount);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);
    convert.field(pRootJson, "PanoramaImgLen", (int&)stInfo.uPanoramaImgLen);

    DealRetailTargetArray(pRootJson, "Targets", stInfo.stTargets, stInfo.uTargetCount, bOutStruct);

    ImageBase64Field(pRootJson, "PanoramaImgBase64", stInfo.byPanoramaImg, stInfo.uPanoramaImgLen, bOutStruct);
}

/**
 * @brief 区域停留识别告警报文（0x3048）转 JSON
 * @details 在人员计数载荷基础上多出 StayDurationSec 与目标特写 TargetImgBase64。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmRegionStayInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    convert.field(pRootJson, "StayDurationSec", (int&)stInfo.uStayDurationSec);
    convert.field(pRootJson, "TargetCount", (int&)stInfo.uTargetCount);
    convert.field(pRootJson, "PeopleCount", (int&)stInfo.uPeopleCount);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);
    convert.field(pRootJson, "PanoramaImgLen", (int&)stInfo.uPanoramaImgLen);
    convert.field(pRootJson, "TargetImgLen", (int&)stInfo.uTargetImgLen);

    DealRetailTargetArray(pRootJson, "Targets", stInfo.stTargets, stInfo.uTargetCount, bOutStruct);

    ImageBase64Field(pRootJson, "PanoramaImgBase64", stInfo.byPanoramaImg, stInfo.uPanoramaImgLen, bOutStruct);
    ImageBase64Field(pRootJson, "TargetImgBase64", stInfo.byTargetImg, stInfo.uTargetImgLen, bOutStruct);
}

/**
 * @brief 货架摆放识别告警报文（0x3049）转 JSON
 * @details 缺货清单 OutOfStock 与摆放错误清单 Misplaced 分别成表，区域明细带缺货/错误类别。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmShelfPlacementInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    convert.field(pRootJson, "OutOfStockCount", (int&)stInfo.uOutOfStockCount);
    convert.field(pRootJson, "MisplacedCount", (int&)stInfo.uMisplacedCount);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);
    convert.field(pRootJson, "PanoramaImgLen", (int&)stInfo.uPanoramaImgLen);

    DealRetailRegionArray(pRootJson, "OutOfStock", stInfo.stOutOfStock, stInfo.uOutOfStockCount, bOutStruct);
    DealRetailRegionArray(pRootJson, "Misplaced", stInfo.stMisplaced, stInfo.uMisplacedCount, bOutStruct);

    ImageBase64Field(pRootJson, "PanoramaImgBase64", stInfo.byPanoramaImg, stInfo.uPanoramaImgLen, bOutStruct);
}

/**
 * @brief 客流热力统计告警报文（0x3045）转 JSON
 * @details 字段与人员计数一致，差别在统计口径；命令码沿用 0x3045，载荷已改为专用体。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmFlowHeatInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    convert.field(pRootJson, "TargetCount", (int&)stInfo.uTargetCount);
    convert.field(pRootJson, "PeopleCount", (int&)stInfo.uPeopleCount);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);
    convert.field(pRootJson, "PanoramaImgLen", (int&)stInfo.uPanoramaImgLen);

    DealRetailTargetArray(pRootJson, "Targets", stInfo.stTargets, stInfo.uTargetCount, bOutStruct);

    ImageBase64Field(pRootJson, "PanoramaImgBase64", stInfo.byPanoramaImg, stInfo.uPanoramaImgLen, bOutStruct);
}

/**
 * @brief 吧台卫生情况检查告警报文（0x3046）转 JSON
 * @details 不合格区域 Regions 与不合格目标 Targets 分别成表；命令码沿用 0x3046，载荷已改为专用体。
 */
void SDKConvert::deal(Json::Object* pRootJson, NET_AlarmBarCounterInfo_S& stInfo, bool bOutStruct)
{
    if (!pRootJson) return;

    SDKConvert::CSDKConvert convert(bOutStruct);
    convert.field(pRootJson, "AlarmType", (int&)stInfo.uAlarmType);
    convert.field(pRootJson, "Channel", (int&)stInfo.uChannel);
    convert.field(pRootJson, "RegionCount", (int&)stInfo.uRegionCount);
    convert.field(pRootJson, "TargetCount", (int&)stInfo.uTargetCount);
    convert.field(pRootJson, "TimestampMs", stInfo.llTimestampMs);
    convert.field(pRootJson, "PanoramaImgLen", (int&)stInfo.uPanoramaImgLen);

    DealRetailRegionArray(pRootJson, "Regions", stInfo.stRegions, stInfo.uRegionCount, bOutStruct);
    DealRetailTargetArray(pRootJson, "Targets", stInfo.stTargets, stInfo.uTargetCount, bOutStruct);

    ImageBase64Field(pRootJson, "PanoramaImgBase64", stInfo.byPanoramaImg, stInfo.uPanoramaImgLen, bOutStruct);
}
