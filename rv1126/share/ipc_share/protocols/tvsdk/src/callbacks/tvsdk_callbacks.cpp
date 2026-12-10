/**
 * @FilePath     : tvsdk_callbacks.cpp
 * @Date         : 原始创建日期未记录
 * @Author       : 原作者未记录；本次修改：Codex
 * @修改记录     : 2026-09-08，四类智能事件设置回调返回实际业务处理结果。
 * @Description  : TVSDK 回调实现与注册（使用 action_code.h 命令码对接 control_manage）
 * @FileName     : tvsdk_callbacks.cpp
 * @Change       : 2026-09-08 越界设置保留规则数量和索引，无效参数保留旧值，由事件总开关控制
 * @Change       : 2026-09-08 人员聚集保留规则数量及位置，无效规则回退旧值并返回实际任务结果
 * @Change       : 2026-09-08 统一十六类智能事件的规则回退和业务结果返回，校验 IPC 数量上限
 * @Change       : 2026-10-08 按能力宏适配 246/247，合并人脸配置并保留旧版任务分支。
 * @Change       : 2026-10-10，报警输入预读现有配置并返回业务结果，普通联动开关严格校验。
 * @Change       : 2026-10-10，497/499 的业务范围在设备回调校验，补充时间关系、字符串及通道编号检查。
 * @Change       : 2026-11-24，新增 635~638 破损检测 / 分类包裹分区管理配置的读写回调，按场景能力宏门控。
 * @Change       : 2026-11-24，新增 639~642 库位货物检测 / 空托盘识别配置的读写回调，按智能仓储能力宏门控。
 * @Change       : 2026-11-30，I帧间隔与码率设置补充取值范围校验，越界参数在适配层拦截，避免编码通道重建失败导致码流中断。
 */

#include "tvsdk_callbacks.h"
#include "osd_configure.h"
#include "register_convert.h"

#include <string>
#include <algorithm>
#include <cstring>
#include <cstddef>
#include <set>
#include <vector>
#include <fstream>
#include <chrono>
#include <condition_variable>
#include <ctime>
#include <cstdio>
#include <cmath>
#include <memory>
#include <mutex>
#include <sstream>
#include <limits>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

#include "task_manage.h"
#include "task.h"
#include "dlog.h"
#include "action_code.h"
#include "system_manage.h"
#include "system_define.h"
#include "user_manage.h"
#include "time_manage.h"
#include "network_define.h"
#include "alarm_define.h"
#include "preview_define.h"
#include "preview_manage.h"
#include "Json.h"
#include "convert_interface.h"
#include "video_define.h"
#include "path_define.h"
#include "IpcRet.h"

#include "convert/tvsdk_convert.h"
#include "rtsp_server.h"
#include "upgrade_client.h"
#include "register_manage.h"
#if CAP_LOCAL_STORAGE
/* 本地 SD 存储链路：SD 卡状态查询，能力关闭时状态固定按无卡上报 */
#include "storage_manage.h"
#endif

namespace TvSdkCallbacks
{
static CTaskManage *s_taskManage = nullptr;

static int execute_get_result(int actionCode, const std::string &inJson, std::string &outJson);
static std::string wrap_data_json(const std::string &srcJson);

/* SDK修改密码复用IPC用户更新任务，保持旧密码校验、密码策略及在线会话处理一致。 */
static NET_COMMON_ECODE_E cb_set_user_password(pNET_UserPasswordInfo_S pInfo)
{
    if (pInfo == nullptr || s_taskManage == nullptr)
    {
        return NET_E_NULL_POINT;
    }
    ::User::UserInfo_S stOldInfo;
    stOldInfo.stAccountInfo.account = pInfo->strUserName;
    if (CUserManage::instance()->get_itemInfo(stOldInfo) != OK)
    {
        return NET_E_NO_USER;
    }
    ::User::UpdateInfo_S stUpdateInfo;
    stUpdateInfo.stAccountInfo = stOldInfo.stAccountInfo;
    stUpdateInfo.stNewUserInfo = stOldInfo;
    stUpdateInfo.stAccountInfo.password = pInfo->strOldPassword;
    stUpdateInfo.stNewUserInfo.stAccountInfo.password = pInfo->strNewPassword;
    stUpdateInfo.bCheckPassword = true;
    std::string strResult;
    if (execute_get_result(AC_SET_USER_INFO, wrap_data_json(Convert::to_string(stUpdateInfo)), strResult) != OK)
    {
        return NET_E_SET_CFG_FAILED;
    }
    int nReturn = -1;
    if (!Json::get(strResult.c_str(), "Return", nReturn) || nReturn != OK)
    {
        return NET_E_FAILED;
    }

    /* IPC 用户库更新成功后，同步刷新 TVSDK HTTP 鉴权缓存。 */
    if (!NET_serverSetUserPassword(pInfo->strUserName, pInfo->strNewPassword))
    {
        dlog_error("同步 TVSDK HTTP 鉴权密码失败，用户[%s]", pInfo->strUserName);
        return NET_E_SET_CFG_FAILED;
    }
    return NET_E_SUCCEED;
}

/* 从事件配置文件回填SDK独有的电瓶车参数；业务结构不承载这些字段。 */
static void tvsdk_fill_elevator_sdk_fields(NET_ElectricVehicleInElevatorCfg_S &stConfig)
{
    std::ifstream stFile(EVENT_ELECTRIC_SCOOTER_INFO_FILE);
    if (!stFile.is_open())
    {
        return;
    }
    std::ostringstream stText;
    stText << stFile.rdbuf();
    Json::Object *pRootJson = Json::init(stText.str());
    if (!pRootJson)
    {
        return;
    }
    Json::Object *pRule = Json::get(pRootJson, "Rule");
    if (!pRule)
    {
        Json::deinit(pRootJson);
        return;
    }
    Json::get(pRule, "TimeThreshold", stConfig.nTimeThreshold);
    Json::get(pRule, "PointCount", stConfig.uPointCount);
    if (stConfig.uPointCount > NET_AI_SIMPLE_REGION_POINT_MAX_NUM)
    {
        stConfig.uPointCount = 0;
    }
    Json::Object *pPointX = Json::get(pRule, "PointX");
    Json::Object *pPointY = Json::get(pRule, "PointY");
    for (UINT32 i = 0; i < stConfig.uPointCount; ++i)
    {
        if (!Json::Array::get(pPointX, i) || !Json::Array::get(pPointY, i))
        {
            break;
        }
        double dPointX = 0.0;
        double dPointY = 0.0;
        if (Json::Value::get(Json::Array::get(pPointX, i), dPointX) &&
            Json::Value::get(Json::Array::get(pPointY, i), dPointY))
        {
            stConfig.afPointX[i] = static_cast<FLOAT>(dPointX);
            stConfig.afPointY[i] = static_cast<FLOAT>(dPointY);
        }
    }
    Json::deinit(pRootJson);
}

/* 将SDK独有的电瓶车参数合并回现有事件配置文件。 */
static bool tvsdk_save_elevator_sdk_fields(const NET_ElectricVehicleInElevatorCfg_S &stConfig)
{
    Json::Object *pRootJson = Json::init();
    if (!pRootJson)
    {
        return false;
    }
    std::ifstream stExisting(EVENT_ELECTRIC_SCOOTER_INFO_FILE);
    if (stExisting.is_open())
    {
        std::ostringstream stText;
        stText << stExisting.rdbuf();
        Json::Object *pExisting = Json::init(stText.str());
        if (pExisting)
        {
            Json::deinit(pRootJson);
            pRootJson = pExisting;
        }
    }
    Json::Object *pRule = Json::get(pRootJson, "Rule");
    if (!pRule)
    {
        pRule = Json::init();
        Json::add(pRootJson, "Rule", pRule);
    }
    Json::add(pRule, "TimeThreshold", stConfig.nTimeThreshold);
    Json::add(pRule, "PointCount", static_cast<int>(stConfig.uPointCount));
    Json::Object *pPointX = Json::Array::init();
    Json::Object *pPointY = Json::Array::init();
    for (UINT32 i = 0; i < stConfig.uPointCount; ++i)
    {
        Json::Array::add(pPointX, stConfig.afPointX[i]);
        Json::Array::add(pPointY, stConfig.afPointY[i]);
    }
    Json::add(pRule, "PointX", pPointX);
    Json::add(pRule, "PointY", pPointY);
    std::ofstream stFile(EVENT_ELECTRIC_SCOOTER_INFO_FILE, std::ios::trunc);
    if (!stFile.is_open())
    {
        Json::deinit(pRootJson);
        return false;
    }
    stFile << Json::to_string(pRootJson) << std::endl;
    const bool bSuccess = static_cast<bool>(stFile);
    stFile.close();
    Json::deinit(pRootJson);
    return bSuccess;
}

// 移动侦测 / 遮挡报警 使用的 TVSDK 中间缓存，避免直接在 SDK 传入缓冲区上做复杂写入
static NET_MotionAlarmInfo_S g_tvMotionAlarmInfo;
static NET_TamperAlarmInfo_S g_tvTamperAlarmInfo;
static NET_AudioAnomalyAlarmInfo_S g_tvAudioAnomalyAlarmInfo;

static int execute_get_result(int actionCode, const std::string &inJson, std::string &outJson);
static NET_COMMON_ECODE_E validate_video_resolution(const NET_VideoEncodeOption_S &stConfig);

static const char *kDefaultUpgradeDir = "/opt/course/";
/* 各时间单位上下限与网页端可选范围一致 */
static constexpr UINT32 TVSDK_CAPTURE_INTERVAL_MIN_MILLISECONDS = 1000U;
static constexpr UINT32 TVSDK_CAPTURE_INTERVAL_MIN_DEFAULT = 1U;
static constexpr UINT32 TVSDK_CAPTURE_INTERVAL_MAX_MILLISECONDS = 65536U;
static constexpr UINT32 TVSDK_CAPTURE_INTERVAL_MAX_SECONDS = 65U;
static constexpr UINT32 TVSDK_CAPTURE_INTERVAL_MAX_MINUTES = 10080U;
static constexpr UINT32 TVSDK_CAPTURE_INTERVAL_MAX_HOURS = 168U;
static constexpr UINT32 TVSDK_CAPTURE_INTERVAL_MAX_DAYS = 7U;

/* 预览图像参数取值范围，与 NET_PreviewImageParam_S 的字段定义保持一致。 */
static constexpr INT32 TVSDK_PREVIEW_IMAGE_PARAM_MIN = 0;
static constexpr INT32 TVSDK_PREVIEW_IMAGE_PARAM_MAX = 100;

/* 视频编码数值字段取值范围，与 Video_NS::VideoConfig_S 各字段声明的 min/max 保持一致 */
static constexpr INT32 TVSDK_IFRAME_INTERVAL_MIN = 1;
static constexpr INT32 TVSDK_IFRAME_INTERVAL_MAX = 400;
static constexpr INT32 TVSDK_BITRATE_UPPER_LIMIT_MIN = 256;
static constexpr INT32 TVSDK_BITRATE_UPPER_LIMIT_MAX = 16384;
static constexpr INT32 TVSDK_AVERAGE_BITRATE_MIN = 32;
static constexpr INT32 TVSDK_AVERAGE_BITRATE_MAX = 16384;

static bool is_absolute_path(const std::string &path)
{
    return !path.empty() && path[0] == '/';
}

static bool is_valid_upgrade_path(const std::string &path)
{
    if (path.empty() || path.size() >= NET_FILE_NAME_LEN)
        return false;
    for (char ch : path)
    {
        if (ch == '\r' || ch == '\n')
            return false;
    }
    return true;
}

/* 把绝对路径归一成上传目录下的相对名：DoUpgrade::handle() 会自行拼接 UPLOAD_PATH，
 * 若这里仍传绝对路径，最终会拼成 UPLOAD_PATH + 绝对路径（同一前缀出现两次）。
 * 同时只接受上传目录内的路径，避免拼接后越界访问其它目录。 */
static bool to_upload_relative_path(const std::string &absPath, std::string &relPath)
{
    const std::string strUploadPrefix = UPLOAD_PATH;        /* /opt/course/upload/ */
    const std::string strCoursePrefix = kDefaultUpgradeDir; /* /opt/course/ */

    if (absPath.rfind(strUploadPrefix, 0) == 0)
        relPath = absPath.substr(strUploadPrefix.size());
    else if (absPath.rfind(strCoursePrefix, 0) == 0)
        relPath = absPath.substr(strCoursePrefix.size());
    else
        return false;

    /* 拒绝空名与目录上跳，保证最终仍落在上传目录内 */
    if (relPath.empty() || relPath.find("..") != std::string::npos)
        return false;

    return true;
}

static std::string normalize_upgrade_local_path(const std::string &srcPath)
{
    if (srcPath.empty())
        return std::string(kDefaultUpgradeDir);

    if (srcPath.find("://") != std::string::npos)
        return "";

    if (is_absolute_path(srcPath))
        return srcPath;

    return std::string(kDefaultUpgradeDir) + srcPath;
}

/* 把 {"Return":0,"Data":{...}} 归一化成 {...}，便于 Convert::to_struct 使用 */
static std::string normalize_data_json(const std::string &srcJson)
{
    // 1. 入参为空，直接返回空字符串，而不是原样返回
    if (srcJson.empty())
        return "";

    Json::Object *pRoot = Json::init(srcJson.c_str());
    if (!pRoot)
        return ""; // 2. 解析失败，返回空字符串

    std::string out = ""; // 3. 默认输出为空
    
    // 取出 Data 节点
    Json::Object *pData = Json::get(pRoot, "Data");
    if (pData)
    {
        // 将 Data 节点序列化为字符串
        // 注意：如果想要和你的示例一样有换行缩进，
        // 需要确认你的 Json::to_string 是否有支持格式化的重载，例如 Json::to_string(pData, true)
        out = Json::to_string(pData); 
    }

    // 释放根节点内存
    Json::deinit(pRoot);
    
    return out;
}

/* 严格校验日期时间，避免 strptime 或 mktime 自动归一化非法日期。 */
static bool is_valid_date_time(const char *pDateTime, INT32 nDateFormat)
{
    if (pDateTime == nullptr || nDateFormat < 0 || nDateFormat > 5)
    {
        return false;
    }

    const size_t nDateTimeLength = strnlen(pDateTime, NET_MAX_DATE_STRING_LEN);
    if (nDateTimeLength == 0 || nDateTimeLength >= NET_MAX_DATE_STRING_LEN)
    {
        return false;
    }
    const std::string strDateTime(pDateTime, nDateTimeLength);

    /* strptime 允许部分字段省略，这里先校验 SDK 约定的固定长度和分隔符。 */
    const char chDateSeparator = (nDateFormat == static_cast<INT32>(::System::DateFormat_E::YYYYMMDD) ||
                                  nDateFormat == static_cast<INT32>(::System::DateFormat_E::MMDDYYYY) ||
                                  nDateFormat == static_cast<INT32>(::System::DateFormat_E::DDMMYYYY))
                                     ? '/'
                                     : '-';
    if (strDateTime.size() != 19 || strDateTime[4] != chDateSeparator ||
        strDateTime[7] != chDateSeparator || strDateTime[10] != ' ' ||
        strDateTime[13] != ':' || strDateTime[16] != ':')
    {
        return false;
    }

    const char *pFormat = ::System::to_string(::System::Language::ENGLISH,
                                               static_cast<::System::DateFormat_E>(nDateFormat));
    if (pFormat == nullptr || std::strcmp(pFormat, "Unknown time") == 0)
    {
        return false;
    }

    std::tm stParsedTime = {};
    char *pEnd = strptime(strDateTime.c_str(), pFormat, &stParsedTime);
    if (pEnd == nullptr || *pEnd != '\0' || stParsedTime.tm_year < 70 ||
        stParsedTime.tm_hour < 0 || stParsedTime.tm_hour > 23 ||
        stParsedTime.tm_min < 0 || stParsedTime.tm_min > 59 ||
        stParsedTime.tm_sec < 0 || stParsedTime.tm_sec > 59)
    {
        return false;
    }

    const int nYear = stParsedTime.tm_year;
    const int nMonth = stParsedTime.tm_mon;
    const int nDay = stParsedTime.tm_mday;
    const int nHour = stParsedTime.tm_hour;
    const int nMinute = stParsedTime.tm_min;
    const int nSecond = stParsedTime.tm_sec;
    if (mktime(&stParsedTime) == static_cast<time_t>(-1))
    {
        return false;
    }

    return nYear == stParsedTime.tm_year && nMonth == stParsedTime.tm_mon &&
           nDay == stParsedTime.tm_mday && nHour == stParsedTime.tm_hour &&
           nMinute == stParsedTime.tm_min && nSecond == stParsedTime.tm_sec;
}

/**
 * @brief 校验 SDK 帧率编码是否为 NET_FRAME_RATE_E 的合法成员。
 * @param [in] nFrameRate SDK 帧率编码。
 * @return true 合法；false 非法。
 * @note 未匹配的值在 SdkFrameRateToEnum 中会回退 30fps，必须在校验层提前拒绝。
 */
static bool is_valid_sdk_frame_rate(INT32 nFrameRate)
{
    switch (nFrameRate)
    {
        case NET_FRAME_RATE_ALL:
        case NET_FRAME_RATE_1_16:
        case NET_FRAME_RATE_1_8:
        case NET_FRAME_RATE_1_4:
        case NET_FRAME_RATE_1_2:
        case NET_FRAME_RATE_8_3:
        case NET_FRAME_RATE_1:
        case NET_FRAME_RATE_2:
        case NET_FRAME_RATE_3:
        case NET_FRAME_RATE_4:
        case NET_FRAME_RATE_5:
        case NET_FRAME_RATE_6:
        case NET_FRAME_RATE_7:
        case NET_FRAME_RATE_8:
        case NET_FRAME_RATE_9:
        case NET_FRAME_RATE_10:
        case NET_FRAME_RATE_12:
        case NET_FRAME_RATE_13:
        case NET_FRAME_RATE_14:
        case NET_FRAME_RATE_15:
        case NET_FRAME_RATE_16:
        case NET_FRAME_RATE_17:
        case NET_FRAME_RATE_18:
        case NET_FRAME_RATE_19:
        case NET_FRAME_RATE_20:
        case NET_FRAME_RATE_21:
        case NET_FRAME_RATE_22:
        case NET_FRAME_RATE_23:
        case NET_FRAME_RATE_24:
        case NET_FRAME_RATE_25:
        case NET_FRAME_RATE_26:
        case NET_FRAME_RATE_27:
        case NET_FRAME_RATE_28:
        case NET_FRAME_RATE_29:
        case NET_FRAME_RATE_30:
        case NET_FRAME_RATE_35:
        case NET_FRAME_RATE_40:
        case NET_FRAME_RATE_45:
        case NET_FRAME_RATE_48:
        case NET_FRAME_RATE_50:
        case NET_FRAME_RATE_55:
        case NET_FRAME_RATE_60:
        case NET_FRAME_RATE_100:
        case NET_FRAME_RATE_120:
            return true;
        default:
            return false;
    }
}

/* 校验视频分辨率必须存在于 IPC 当前上报的编码能力列表中，并检查帧率不超过该分辨率上限。 */
static NET_COMMON_ECODE_E validate_video_resolution(const NET_VideoEncodeOption_S &stConfig)
{
    std::string strResult;
    if (execute_get_result(AC_GET_VIDEO_CAPABILITY_SET, "{}", strResult) != 0 || strResult.empty())
    {
        return NET_E_GET_CFG_FAILED;
    }

    int nReturn = -1;
    if (!Json::get(strResult.c_str(), "Return", nReturn) || nReturn != 0)
    {
        return NET_E_GET_CFG_FAILED;
    }

    const std::string strData = normalize_data_json(strResult);
    if (strData.empty())
    {
        return NET_E_GET_CFG_FAILED;
    }

    Video_NS::VideoCapabilitySet_S stCapabilitySet;
    Convert::to_struct(strData, stCapabilitySet);
    const Video_NS::VideoCapability_S *pCapability =
        (stConfig.nId == NET_LIVE_STREAM_INDEX_MAIN) ? &stCapabilitySet.stMain : &stCapabilitySet.stSub;
    if (pCapability == nullptr || pCapability->aResolution.empty())
    {
        return NET_E_GET_CFG_FAILED;
    }

    const size_t nResolutionCount = pCapability->nResolutionNum > 0
                                        ? std::min<size_t>(static_cast<size_t>(pCapability->nResolutionNum),
                                                           pCapability->aResolution.size())
                                        : pCapability->aResolution.size();
    for (size_t nIndex = 0; nIndex < nResolutionCount; ++nIndex)
    {
        int nWidth = 0;
        int nHeight = 0;
        if (std::sscanf(pCapability->aResolution[nIndex].strName.c_str(),
                        "%d*%d", &nWidth, &nHeight) != 2 &&
            std::sscanf(pCapability->aResolution[nIndex].strName.c_str(),
                        "%dx%d", &nWidth, &nHeight) != 2)
        {
            continue;
        }
        if (nWidth == stConfig.stVideoResolution.uWidth &&
            nHeight == stConfig.stVideoResolution.uHeight)
        {
            if (stConfig.enFrameRate == NET_FRAME_RATE_ALL)
            {
                return NET_E_SUCCEED;
            }

            /* 能力集的帧率上限是 FrameRate_E 枚举，需换算成 fps 比较（枚举编号顺序不代表帧率大小）。 */
            Video_NS::VideoConfig_S stCapabilityCfg;
            stCapabilityCfg.enFrameRate = pCapability->aResolution[nIndex].enFrameRateMax;
            const float fMaxFrameRate = stCapabilityCfg.getFrameRateAsFloat();

            Video_NS::VideoConfig_S stRequestCfg;
            TvSdkConvert::ToVideoConfig(stConfig, stRequestCfg);
            const float fRequestFrameRate = stRequestCfg.getFrameRateAsFloat();
            if (fRequestFrameRate > fMaxFrameRate)
            {
                dlog_warn("TVSDK设置视频编码参数失败: 帧率[%.2f]超过分辨率[%d*%d]支持上限[%.2f]",
                          fRequestFrameRate, nWidth, nHeight, fMaxFrameRate);
                return NET_E_INVALID_PARAM;
            }
            return NET_E_SUCCEED;
        }
    }

    return NET_E_INVALID_PARAM;
}

/* 校验抓图参数的枚举值、分辨率和业务允许范围。 */
static bool is_valid_capture_config(const NET_CaptureConfig_S &stConfig)
{
    UINT32 unMaxInterval = 0;
    switch (stConfig.enTimeUnit)
    {
    case NET_CAPTURE_TIME_UNIT_MILLISECONDS:
        unMaxInterval = TVSDK_CAPTURE_INTERVAL_MAX_MILLISECONDS;
        break;
    case NET_CAPTURE_TIME_UNIT_SECONDS:
        unMaxInterval = TVSDK_CAPTURE_INTERVAL_MAX_SECONDS;
        break;
    case NET_CAPTURE_TIME_UNIT_MINUTES:
        unMaxInterval = TVSDK_CAPTURE_INTERVAL_MAX_MINUTES;
        break;
    case NET_CAPTURE_TIME_UNIT_HOURS:
        unMaxInterval = TVSDK_CAPTURE_INTERVAL_MAX_HOURS;
        break;
    case NET_CAPTURE_TIME_UNIT_DAYS:
        unMaxInterval = TVSDK_CAPTURE_INTERVAL_MAX_DAYS;
        break;
    default:
        return false;
    }

    /* 启用字段必须在转换为 IPC bool 前校验，避免非法整数被归一化为 false。 */
    return ((stConfig.bEnable == FALSE) || (stConfig.bEnable == TRUE)) &&
           stConfig.enPictureFormat >= NET_CAPTURE_PICTURE_FORMAT_JPEG &&
           stConfig.enPictureFormat <= NET_CAPTURE_PICTURE_FORMAT_BMP &&
           stConfig.nWidth > 0 && stConfig.nWidth <= 8192 &&
           stConfig.nHeight > 0 && stConfig.nHeight <= 8192 &&
           stConfig.enImageQuality >= NET_CAPTURE_IMAGE_QUALITY_LOW &&
           stConfig.enImageQuality <= NET_CAPTURE_IMAGE_QUALITY_HIGH &&
           stConfig.unInterval > 0 && stConfig.unInterval <= unMaxInterval &&
           stConfig.unNumber >= 1 && stConfig.unNumber <= 120;
}

/* IPC 当前有规则数组的智能事件最多保存四条规则，SDK 较大容量不代表 IPC 支持更多。 */
static constexpr INT32 TVSDK_IPC_RULE_MAX = 4;
static constexpr INT32 TVSDK_EMPTY_REGION_POINTS = 4;
static constexpr INT32 TVSDK_RULE_DEFAULT_SENSITIVITY = 50;
static constexpr INT32 TVSDK_RULE_DEFAULT_TIME = 10;

/**
 * @brief 取得使用 stRule 字段的 SDK 规则数组。
 * @param [in,out] stConfig SDK 智能事件配置。
 * @return 规则数组引用，不复制或压缩数组。
 */
template <typename TConfig>
static auto tvsdk_rule_array(TConfig &stConfig) -> decltype((stConfig.stRule))
{
    return stConfig.stRule;
}

/**
 * @brief 取得人员聚集使用的 SDK 规则数组。
 * @param [in,out] stConfig SDK 人员聚集配置。
 * @return 规则数组引用。
 */
static auto tvsdk_rule_array(NET_CrowdGatheringAlarmInfo_S &stConfig) -> decltype((stConfig.astRule))
{
    return stConfig.astRule;
}

/**
 * @brief 取得停车侦测使用的 SDK 规则数组。
 * @param [in,out] stConfig SDK 停车配置。
 * @return 规则数组引用，实际允许数量另按 IPC 上限校验。
 */
static auto tvsdk_rule_array(NET_ParkingAlarmInfo_S &stConfig) -> decltype((stConfig.astRule))
{
    return stConfig.astRule;
}

/**
 * @brief 根据事件选择时间阈值下限，保留物品遗留和拿取的既有十二秒限制。
 * @param [in] nActionCode 设置配置的 IPC 命令号。
 * @return 该事件允许的最小时间阈值，单位秒。
 */
static INT32 tvsdk_rule_min_time(int nActionCode)
{
    constexpr INT32 TVSDK_OBJECT_MIN_TIME = 12;
    return (nActionCode == AC_SET_UNATTENDED_OBJECT_DETECT_INFO ||
            nActionCode == AC_SET_OBJECT_REMOVAL_DETECT_INFO) ? TVSDK_OBJECT_MIN_TIME : 0;
}

/**
 * @brief 根据事件命令取得时间阈值上限。
 * @param [in] nActionCode 设置配置的 IPC 命令号。
 * @return 允许的最大时间阈值，单位秒。
 */
static INT32 tvsdk_rule_max_time(int nActionCode)
{
    /* 危险区域靠近的停留阈值上限为 10 秒（与网页/IPC 语义一致），其余事件上限 100 秒。 */
    return (nActionCode == AC_SET_LOITERING_DETECT_INFO ||
            nActionCode == AC_SET_DANGER_ZONE_APPROACH_INFO)
               ? 10
               : 100;
}

/**
 * @brief   : 根据事件选择灵敏度下限。
 * @param    {int} nActionCode 设置配置的 IPC 命令号；当前各事件取值一致，保留参数以匹配调用点。
 * @return   {INT32} 该事件允许的最小灵敏度。
 */
static INT32 tvsdk_rule_min_sens(int nActionCode)
{
    (void)nActionCode;
    constexpr INT32 TVSDK_RULE_MIN_SENS = 1;
    return TVSDK_RULE_MIN_SENS;
}

/**
 * @brief   : 根据事件取得灵敏度上限。
 * @param    {int} nActionCode 设置配置的 IPC 命令号；当前各事件取值一致，保留参数以匹配调用点。
 * @return   {INT32} 允许的最大灵敏度。
 */
static INT32 tvsdk_rule_max_sens(int nActionCode)
{
    (void)nActionCode;
    constexpr INT32 TVSDK_RULE_MAX_SENS = 100;
    return TVSDK_RULE_MAX_SENS;
}

/**
 * @brief 校验多边形点数和像素坐标，识别全部为零的未配置区域。
 * @param [in] stRule SDK 多边形规则。
 * @return 点数、坐标合法且存在非零点时返回 true，否则返回 false。
 */
template <typename TRule>
static bool tvsdk_valid_polygon(const TRule &stRule)
{
    /*
     * 点数为 0 表示未配置区域，视为合法（网页端不显示该规则的时间阈值与灵敏度）。
     * 点数为 4 时即使坐标全零也表示规则已配置、仅区域尚未绘制，
     * 网页仍会显示其灵敏度与时间阈值，因此不要求存在非零坐标；
     * 否则已配置的规则会被判为无效并触发回退，连带合法请求整体失败。
     */
    if (stRule.uPointCount == 0)
    {
        return true;
    }

    constexpr INT32 TVSDK_POLYGON_MIN_POINTS = 3;
    const INT32 nCapacity = static_cast<INT32>(sizeof(stRule.afPointX) / sizeof(stRule.afPointX[0]));
    if (stRule.uPointCount < TVSDK_POLYGON_MIN_POINTS || stRule.uPointCount > nCapacity)
    {
        return false;
    }

    for (INT32 nIndex = 0; nIndex < stRule.uPointCount; ++nIndex)
    {
        const Common::PosF_S stPoint(stRule.afPointX[nIndex], stRule.afPointY[nIndex]);
        if (!std::isfinite(stPoint.fX) || !std::isfinite(stPoint.fY) || !stPoint.IsValid())
        {
            return false;
        }
    }
    return true;
}

/**
 * @brief 校验检测目标数量和枚举，不因单条启用字段关闭而忽略参数。
 * @param [in] stRule 含检测目标数组的 SDK 规则。
 * @return 所有检测目标合法时返回 true，否则返回 false。
 */
template <typename TRule>
static bool tvsdk_valid_rule_targets(const TRule &stRule)
{
    const INT32 nCapacity = static_cast<INT32>(sizeof(stRule.auDetectionTarget) / sizeof(stRule.auDetectionTarget[0]));
    if (stRule.uDetectionTargetCount < 0 || stRule.uDetectionTargetCount > nCapacity)
    {
        return false;
    }
    for (INT32 nIndex = 0; nIndex < stRule.uDetectionTargetCount; ++nIndex)
    {
        if (stRule.auDetectionTarget[nIndex] < NET_TARGET_ALL ||
            stRule.auDetectionTarget[nIndex] > NET_TARGET_OTHER)
        {
            return false;
        }
    }
    return true;
}

/**
 * @brief 校验通用多边形规则的区域、灵敏度和时间阈值。
 * @param [in] stRule SDK 区域规则。
 * @param [in] nActionCode 设置配置的 IPC 命令号。
 * @return 参数合法返回 true，否则返回 false。
 */
template <typename TRule>
static bool tvsdk_valid_region_parameters(const TRule &stRule, int nActionCode)
{
    const bool bIgnoreTime = nActionCode == AC_SET_ENTER_REGION_DETECT_INFO ||
                             nActionCode == AC_SET_LEAVE_REGION_DETECT_INFO;
    return tvsdk_valid_polygon(stRule) &&
           stRule.nSensitivity >= tvsdk_rule_min_sens(nActionCode) &&
           stRule.nSensitivity <= tvsdk_rule_max_sens(nActionCode) &&
           (bIgnoreTime || (stRule.nTimeThreshold >= tvsdk_rule_min_time(nActionCode) &&
                            stRule.nTimeThreshold <= tvsdk_rule_max_time(nActionCode)));
}

/**
 * @brief 校验不含检测目标的多边形事件规则。
 * @param [in] stRule SDK 区域规则。
 * @param [in] nActionCode 设置配置的 IPC 命令号。
 * @return 参数合法返回 true，否则返回 false。
 */
template <typename TRule>
static bool tvsdk_valid_event_rule(const TRule &stRule, int nActionCode)
{
    return tvsdk_valid_region_parameters(stRule, nActionCode);
}

/**
 * @brief 校验区域规则及其检测目标数组。
 * @param [in] stRule SDK 区域规则。
 * @param [in] nActionCode 设置配置的 IPC 命令号。
 * @return 参数和检测目标均合法返回 true，否则返回 false。
 */
static bool tvsdk_valid_event_rule(const NET_IntrusionRule_S &stRule, int nActionCode)
{
    return tvsdk_valid_region_parameters(stRule, nActionCode) && tvsdk_valid_rule_targets(stRule);
}

/**
 * @brief 校验区域规则及其检测目标数组。
 * @param [in] stRule SDK 区域规则。
 * @param [in] nActionCode 设置配置的 IPC 命令号。
 * @return 参数和检测目标均合法返回 true，否则返回 false。
 */
static bool tvsdk_valid_event_rule(const NET_LoiteringRule_S &stRule, int nActionCode)
{
    return tvsdk_valid_region_parameters(stRule, nActionCode);
}

/**
 * @brief 校验区域规则及其检测目标数组。
 * @param [in] stRule SDK 区域规则。
 * @param [in] nActionCode 设置配置的 IPC 命令号。
 * @return 参数和检测目标均合法返回 true，否则返回 false。
 */
static bool tvsdk_valid_event_rule(const NET_SmartRegionRule_S &stRule, int nActionCode)
{
    /* 翻越围栏、攀爬识别与排队拥挤没有时间阈值字段，跳过阈值校验。 */
    const bool bIgnoreTime = nActionCode == AC_SET_CLIMB_FENCE_INFO ||
                             nActionCode == AC_SET_CLIMB_DETECTION_INFO ||
                             nActionCode == AC_SET_QUEUE_CROWDING_INFO;
    return tvsdk_valid_polygon(stRule) && stRule.nSensitivity >= 1 && stRule.nSensitivity <= 100 &&
           (bIgnoreTime || (stRule.nTimeThreshold >= tvsdk_rule_min_time(nActionCode) &&
                            stRule.nTimeThreshold <= tvsdk_rule_max_time(nActionCode)));
}

/**
 * @brief 校验人员聚集区域及面积占比。
 * @param [in] stRule SDK 人员聚集规则。
 * @param [in] nActionCode 设置命令号，此规则不使用该参数。
 * @return 区域和占比合法返回 true，否则返回 false。
 */
static bool tvsdk_valid_event_rule(const NET_CrowdGatheringRule_S &stRule, int nActionCode)
{
    (void)nActionCode;
    return tvsdk_valid_polygon(stRule) && stRule.nObjectOccup >= 1 && stRule.nObjectOccup <= 100;
}

/**
 * @brief 校验警戒线端点及灵敏度，坐标保持 IPC 原始像素格式。
 * @param [in] stRule SDK 警戒线规则。
 * @return 端点合法且不重合、灵敏度合法时返回 true，否则返回 false。
 */
template <typename TRule>
static bool tvsdk_valid_line_parameters(const TRule &stRule)
{
    const Common::PosF_S stStart(stRule.fStartPosX, stRule.fStartPosY);
    const Common::PosF_S stEnd(stRule.fEndPosX, stRule.fEndPosY);
    /* 四个端点坐标全零表示用户清空了区域：规则本身已配置，仅区域未绘制。
       此时不要求起终点不重合，否则该规则会被判为无效并触发整条回退，
       连带灵敏度、方向与检测目标一并丢失。 */
    const bool bClearedRegion = (stStart.fX == 0.0F && stStart.fY == 0.0F &&
                                 stEnd.fX == 0.0F && stEnd.fY == 0.0F);
    return std::isfinite(stStart.fX) && std::isfinite(stStart.fY) &&
           std::isfinite(stEnd.fX) && std::isfinite(stEnd.fY) &&
           stStart.IsValid() && stEnd.IsValid() &&
           (bClearedRegion || stStart.fX != stEnd.fX || stStart.fY != stEnd.fY) &&
           stRule.nSensitivity >= 1 && stRule.nSensitivity <= 100;
}

/**
 * @brief 判断智能警戒线是否为全零坐标的空规则占位。
 * @param [in] stRule SDK 智能警戒线规则。
 * @param [out] 无。
 * @return 四个端点坐标均为零返回 true，否则返回 false。
 */
static bool tvsdk_is_empty_smart_line_rule(const NET_SmartLineRule_S &stRule)
{
    return stRule.fStartPosX == 0.0F && stRule.fStartPosY == 0.0F &&
           stRule.fEndPosX == 0.0F && stRule.fEndPosY == 0.0F;
}

/**
 * @brief 校验越界警戒线、方向和检测目标。
 * @param [in] stRule SDK 越界规则。
 * @param [in] nActionCode 设置命令号，此规则不使用该参数。
 * @return 参数合法返回 true，否则返回 false。
 */
static bool tvsdk_valid_event_rule(const NET_BoundaryPlane_S &stRule, int nActionCode)
{
    (void)nActionCode;
    return tvsdk_valid_line_parameters(stRule) && tvsdk_valid_rule_targets(stRule) &&
           stRule.enCrossDirection >= 0 && stRule.enCrossDirection <= 2;
}

/**
 * @brief 校验逆行或违规变道警戒线，两类事件均允许全零坐标表示空规则占位。
 * @param [in] stRule SDK 智能警戒线规则。
 * @param [in] nActionCode 设置配置的 IPC 命令号。
 * @param [out] 无。
 * @return 警戒线或两类事件的空规则占位合法返回 true，否则返回 false。
 */
static bool tvsdk_valid_event_rule(const NET_SmartLineRule_S &stRule, int nActionCode)
{
    const bool bSensitivityValid = stRule.nSensitivity >= 1 && stRule.nSensitivity <= 100;
    const bool bEmptySmartLineRule =
        (nActionCode == AC_SET_ILLEGAL_LANE_INFO || nActionCode == AC_SET_RETROGRADE_INFO) &&
        tvsdk_is_empty_smart_line_rule(stRule);
    if (bEmptySmartLineRule)
    {
        return bSensitivityValid &&
               (nActionCode != AC_SET_RETROGRADE_INFO ||
                stRule.enCrossDirection == Alarm::A_TO_B || stRule.enCrossDirection == Alarm::B_TO_A);
    }

    return tvsdk_valid_line_parameters(stRule) &&
           (nActionCode != AC_SET_RETROGRADE_INFO ||
            stRule.enCrossDirection == Alarm::A_TO_B || stRule.enCrossDirection == Alarm::B_TO_A);
}

/**
 * @brief 初始化未配置的多边形位置，不制造全屏检测区域。
 * @param [out] stRule 四个零坐标点及合法默认阈值组成的空规则。
 * @param [in] nActionCode 设置配置的 IPC 命令号。
 * @return 无。
 */
template <typename TRule>
static void tvsdk_default_event_rule(TRule &stRule, int nActionCode)
{
    stRule = {};
    stRule.uPointCount = TVSDK_EMPTY_REGION_POINTS;
    stRule.nSensitivity = TVSDK_RULE_DEFAULT_SENSITIVITY;
    stRule.nTimeThreshold = std::max(TVSDK_RULE_DEFAULT_TIME, tvsdk_rule_min_time(nActionCode));
}

/**
 * @brief 初始化人员聚集空规则，使用 IPC 默认占比。
 * @param [out] stRule 四个零坐标点及默认占比组成的规则。
 * @param [in] nActionCode 设置命令号，此规则不使用该参数。
 * @return 无。
 */
static void tvsdk_default_event_rule(NET_CrowdGatheringRule_S &stRule, int nActionCode)
{
    (void)nActionCode;
    stRule = {};
    stRule.uPointCount = TVSDK_EMPTY_REGION_POINTS;
    stRule.nObjectOccup = TVSDK_RULE_DEFAULT_SENSITIVITY;
}

/**
 * @brief 初始化空警戒线，保留原规则位置并设置合法默认方向。
 * @param [out] stRule 零坐标警戒线及默认参数。
 * @param [in] nActionCode 设置命令号，此规则不使用该参数。
 * @return 无。
 */
static void tvsdk_default_event_rule(NET_BoundaryPlane_S &stRule, int nActionCode)
{
    (void)nActionCode;
    stRule = {};
    stRule.nSensitivity = TVSDK_RULE_DEFAULT_SENSITIVITY;
    stRule.enCrossDirection = Alarm::A_TO_B;
}

/**
 * @brief 初始化空警戒线，保留原规则位置并设置合法默认方向。
 * @param [out] stRule 零坐标警戒线及默认参数。
 * @param [in] nActionCode 设置命令号，此规则不使用该参数。
 * @return 无。
 */
static void tvsdk_default_event_rule(NET_SmartLineRule_S &stRule, int nActionCode)
{
    (void)nActionCode;
    stRule = {};
    stRule.nSensitivity = TVSDK_RULE_DEFAULT_SENSITIVITY;
    stRule.enCrossDirection = Alarm::A_TO_B;
}

/**
 * @brief 保留请求规则数量和原索引，仅将无效规则回退为旧规则或默认空规则。
 * @param [in] nChannelId SDK 通道编号。
 * @param [in,out] stConfig 请求配置副本，总开关、布防时间和联动配置不变。
 * @param [in] nActionCode 设置配置的 IPC 命令号。
 * @param [in] fnGetConfig 对应事件的获取回调，仅在首次遇到无效规则时调用。
 * @return 处理成功返回 NET_E_SUCCEED，数量非法或读取失败返回对应错误码。
 */
template <typename TConfig, typename TGetConfig>
static NET_COMMON_ECODE_E tvsdk_preserve_event_rules(INT32 nChannelId, TConfig &stConfig,
                                                    int nActionCode, TGetConfig fnGetConfig)
{
    auto &aRules = tvsdk_rule_array(stConfig);
    const INT32 nCapacity = static_cast<INT32>(sizeof(aRules) / sizeof(aRules[0]));
    const INT32 nMaxRules = std::min(TVSDK_IPC_RULE_MAX, nCapacity);
    if (stConfig.uRuleCount < 0 || stConfig.uRuleCount > nMaxRules)
    {
        return NET_E_INVALID_PARAM;
    }
    TConfig stPrevious = {};
    bool bPreviousLoaded = false;
    /* 只要存在参数无效的规则即视为本次设置失败，避免静默成功误导调用方。
       无效规则本身仍按下方逻辑回退为旧值或默认空规则，保证留存配置始终可用。 */
    NET_COMMON_ECODE_E enResult = NET_E_SUCCEED;
    for (INT32 nIndex = 0; nIndex < stConfig.uRuleCount; ++nIndex)
    {
        if (tvsdk_valid_event_rule(aRules[nIndex], nActionCode))
        {
            continue;
        }
        if (!bPreviousLoaded)
        {
            if (fnGetConfig(nChannelId, &stPrevious) != NET_E_SUCCEED ||
                stPrevious.uRuleCount < 0 || stPrevious.uRuleCount > nMaxRules)
            {
                return NET_E_GET_CFG_FAILED;
            }
            bPreviousLoaded = true;
        }
        const auto &aPreviousRules = tvsdk_rule_array(stPrevious);
        if (nIndex < stPrevious.uRuleCount && tvsdk_valid_event_rule(aPreviousRules[nIndex], nActionCode))
        {
            aRules[nIndex] = aPreviousRules[nIndex];
        }
        else
        {
            tvsdk_default_event_rule(aRules[nIndex], nActionCode);
        }
        dlog_warn("TVSDK 事件[%d]规则[%d]参数无效，保留原位置并回退旧值或默认空规则", nActionCode, nIndex);
        enResult = NET_E_INVALID_PARAM;
    }
    return enResult;
}

/*
 * 校验单个布防时间段：小时 0~23、分钟 0~59，且结束时间不得早于开始时间。
 * 参数非法返回 false。
 */
static bool tvsdk_valid_sched_time(const NET_SchedTime_S &stTime)
{
    /* 开始时间范围 [00:00, 23:59]。 */
    if (stTime.nStartHour < 0 || stTime.nStartHour > 23 ||
        stTime.nStartMinute < 0 || stTime.nStartMinute > 59)
    {
        return false;
    }

    /*
     * 结束时间范围 [00:00, 24:00]：IPC 内部以 24:00 表示全天结束
     * （Common::SchedTime_S 默认值即为 00:00-24:00），故 24 时仅在分钟为 0 时合法。
     */
    if (stTime.nEndHour < 0 || stTime.nEndHour > 24 ||
        stTime.nEndMinute < 0 || stTime.nEndMinute > 59 ||
        (stTime.nEndHour == 24 && stTime.nEndMinute != 0))
    {
        return false;
    }

    const INT32 nStartTotalMinutes = stTime.nStartHour * 60 + stTime.nStartMinute;
    const INT32 nEndTotalMinutes = stTime.nEndHour * 60 + stTime.nEndMinute;
    return nEndTotalMinutes >= nStartTotalMinutes;
}

/*
 * 校验布防时间：每天时间段数量需在 0~NET_PLAN_SECTION_NUM 之间，并逐段校验时分范围与起止先后。
 * 超限返回 false，由调用方映射为参数错误；转换层内部的容量截断仅用于防越界，不作为合法设置。
 */
static bool tvsdk_valid_alarm_schedule(const NET_AlarmSchedule_S &stSchedule)
{
    for (INT32 nDay = 0; nDay < NET_ALARM_SCHEDULE_DAY_COUNT; ++nDay)
    {
        const INT32 nSectionCount = stSchedule.uTimeSectionCount[nDay];
        if (nSectionCount < 0 || nSectionCount > NET_PLAN_SECTION_NUM)
        {
            return false;
        }
        for (INT32 nSection = 0; nSection < nSectionCount; ++nSection)
        {
            if (!tvsdk_valid_sched_time(stSchedule.astTimeSection[nDay][nSection]))
            {
                return false;
            }
        }
    }
    return true;
}

/*
 * 校验联动数量不超过 SDK 固定数组容量，避免客户端按数量字段反序列化时越界。
 * TVSDK 只表达报警输出与录像通道，抓拍通道在 IPC 侧无对应数组，不参与校验。
 */
static bool tvsdk_valid_linkage_list(const NET_LinkageList_S &stLinkage)
{
    return stLinkage.uAlarmOutputCount >= 0 && stLinkage.uAlarmOutputCount <= NET_MAX_ALARM_OUT_NUM &&
           stLinkage.uRecordChannelCount >= 0 && stLinkage.uRecordChannelCount <= NET_CHANNEL_MAX;
}

/* 电瓶车进电梯区域配置为固定 4 点，未配置时点数为 0。 */
static constexpr UINT32 TVSDK_ELEVATOR_REGION_POINT_NUM = 4;

/*
 * 校验电瓶车进电梯区域坐标：坐标必须为有限值且在 0~8192 之间。
 * 参数非法返回 false。
 */
static bool tvsdk_valid_elevator_region_points(UINT32 uPointCount, const FLOAT afPointX[], const FLOAT afPointY[])
{
    constexpr FLOAT kElevatorCoordMin = 0.0F;
    constexpr FLOAT kElevatorCoordMax = 8192.0F;
    for (UINT32 uIndex = 0; uIndex < uPointCount; ++uIndex)
    {
        if (!std::isfinite(afPointX[uIndex]) || !std::isfinite(afPointY[uIndex]) ||
            afPointX[uIndex] < kElevatorCoordMin || afPointX[uIndex] > kElevatorCoordMax ||
            afPointY[uIndex] < kElevatorCoordMin || afPointY[uIndex] > kElevatorCoordMax)
        {
            return false;
        }
    }
    return true;
}

/**
 * @brief 校验日夜切换参数，定时模式仅允许当天严格递增的时间区间。
 * @param [in] stConfig SDK 日夜配置，毫秒参与顺序比较，最大时刻为 23:59:59.000。
 * @param [out] 无。
 * @return 参数合法返回 true，越界、定时起止相同或倒序返回 false。
 */
static bool is_valid_daynight_config(const NET_DayNightInfo_S &stConfig)
{
    const auto bValidTime = [](INT32 nHour, INT32 nMinute, INT32 nSecond, INT32 nMilliSecond)
    {
        return nHour >= 0 && nHour <= 23 && nMinute >= 0 && nMinute <= 59 &&
               nSecond >= 0 && nSecond <= 59 && nMilliSecond >= 0 && nMilliSecond <= 999;
    };
    const bool bTimingMode = (stConfig.enDayNightMode == NET_DAYNIGHT_MODE_TIMING);
    if (bTimingMode)
    {
        if (!bValidTime(stConfig.nBeginHour, stConfig.nBeginMinute, stConfig.nBeginSecond, stConfig.nBeginMilliSec) ||
            !bValidTime(stConfig.nEndHour, stConfig.nEndMinute, stConfig.nEndSecond, stConfig.nEndMilliSec))
        {
            return false;
        }
        /* 字段范围校验后换算当天毫秒数，严格按接口要求限制到 23:59:59。 */
        constexpr INT32 TVSDK_DAYNIGHT_MAX_TIME_MS = ((23 * 60 + 59) * 60 + 59) * 1000;
        const INT32 nBeginTimeMs = ((stConfig.nBeginHour * 60 + stConfig.nBeginMinute) * 60 +
                                   stConfig.nBeginSecond) * 1000 + stConfig.nBeginMilliSec;
        const INT32 nEndTimeMs = ((stConfig.nEndHour * 60 + stConfig.nEndMinute) * 60 +
                                 stConfig.nEndSecond) * 1000 + stConfig.nEndMilliSec;
        if (nBeginTimeMs >= nEndTimeMs || nEndTimeMs > TVSDK_DAYNIGHT_MAX_TIME_MS)
        {
            return false;
        }
    }
    return stConfig.enDayNightMode >= NET_DAYNIGHT_MODE_DAY && stConfig.enDayNightMode <= NET_DAYNIGHT_MODE_TIMING &&
           stConfig.nSensitivityLevel >= 1 && stConfig.nSensitivityLevel <= 7 &&
           stConfig.nFilterTime >= 5 && stConfig.nFilterTime <= 120 &&
           stConfig.enLightMode >= NET_LIGHT_BRIGHT_MANUAL && stConfig.enLightMode <= NET_LIGHT_BRIGHT_AUTO &&
           stConfig.enLightType >= NET_LIGHT_TYPE_WHITE && stConfig.enLightType <= NET_LIGHT_TYPE_WHITE_ON_RED_OFF &&
           stConfig.nWhiteLightLevel >= 0 && stConfig.nWhiteLightLevel <= 100 &&
           stConfig.nRedLightLevel >= 0 && stConfig.nRedLightLevel <= 100;
}

/* 校验背光区域、宽动态和强光抑制参数范围。 */
static bool is_valid_backlight_config(const NET_BackLightInfo_S &stConfig)
{
    return stConfig.enBackLightArea >= NET_BACKLIGHT_AREA_CLOSE &&
           stConfig.enBackLightArea <= NET_BACKLIGHT_AREA_CENTER &&
           stConfig.nWdrLevel >= 0 && stConfig.nWdrLevel <= 100 &&
           stConfig.nHlsLevel >= 0 && stConfig.nHlsLevel <= 100;
}

static const Video_NS::VideoConfig_S *FindVideoConfigById(const std::vector<Video_NS::VideoConfig_S> &vecCfg, int nId)
{
    for (const auto &stCfg : vecCfg)
    {
        if (stCfg.nId == nId)
        {
            return &stCfg;
        }
    }

    return nullptr;
}

static bool is_valid_live_stream_id(INT32 nId)
{
    return nId == NET_LIVE_STREAM_INDEX_MAIN || nId == NET_LIVE_STREAM_INDEX_AUX;
}

static bool is_valid_video_type(INT32 enVideoType)
{
    return enVideoType == static_cast<INT32>(Video_NS::VideoType_E::COMPOSITE_STREAM) ||
           enVideoType == static_cast<INT32>(Video_NS::VideoType_E::VIDEO_STREAM);
}

static bool is_valid_video_codec(INT32 enVideoCodec)
{
    return enVideoCodec >= NET_VIDEO_CODE_H264 && enVideoCodec <= NET_VIDEO_CODE_MPEG4;
}

/*
 * @brief 校验码率类型是否受支持。
 * @author Codex
 * @param [in] enBitrateType SDK 传入的码率类型，取值参见 NET_BITRATE_TYPE_E。
 * @return 仅 CBR/VBR 返回 true，其余取值返回 false。
 */
static bool is_valid_bitrate_type(INT32 enBitrateType)
{
    /*
     * 设备侧共享转换层（Convert::deal 处理 VideoConfig_S）的内部 JSON 仅承载 CBR/VBR 两种字符串，
     * 其余取值会被静默降级为 CBR。此处明确拒绝，避免平台设置成功但实际未生效。
     */
    return enBitrateType == NET_BITRATE_TYPE_CBR || enBitrateType == NET_BITRATE_TYPE_VBR;
}

static NET_COMMON_ECODE_E validate_set_stream_cfg(const NET_VideoEncodeOption_S &cfg)
{
    if (!is_valid_live_stream_id(cfg.nId))
    {
        dlog_warn("TVSDK设置视频编码参数失败: 非法码流ID[%d]", cfg.nId);
        return NET_E_INVALID_PARAM;
    }

    if (!is_valid_video_type(cfg.enVideoType))
    {
        dlog_warn("TVSDK设置视频编码参数失败: 非法视频类型[%d], 仅支持0-复合流/1-视频流", cfg.enVideoType);
        return NET_E_INVALID_PARAM;
    }

    if (!is_valid_video_codec(cfg.enVideoCodec))
    {
        dlog_warn("TVSDK设置视频编码参数失败: 非法视频编码[%d]", cfg.enVideoCodec);
        return NET_E_INVALID_PARAM;
    }

    if (!is_valid_bitrate_type(cfg.enBitrateType))
    {
        dlog_warn("TVSDK设置视频编码参数失败: 不支持的码率类型[%d], 仅支持0-CBR/2-VBR", cfg.enBitrateType);
        return NET_E_INVALID_PARAM;
    }

    if (!is_valid_sdk_frame_rate(cfg.enFrameRate))
    {
        dlog_warn("TVSDK设置视频编码参数失败: 非法帧率[%d]", cfg.enFrameRate);
        return NET_E_INVALID_PARAM;
    }

    /*
     * I帧间隔与码率会直接进入 MPP 的码控参数，越界时 ss_mpi_venc_create_chn 返回 ILLEGAL_PARAM
     * （I帧间隔为 0 时为 0xA0088007）；此时设备已先做了编码去初始化，重建失败会使码流长时间中断，
     * 必须在下发前拦截。
     */
    if (cfg.nIFrameInterval < TVSDK_IFRAME_INTERVAL_MIN || cfg.nIFrameInterval > TVSDK_IFRAME_INTERVAL_MAX)
    {
        dlog_warn("TVSDK设置视频编码参数失败: I帧间隔[%d]超出范围[%d, %d]",
                  cfg.nIFrameInterval,
                  TVSDK_IFRAME_INTERVAL_MIN,
                  TVSDK_IFRAME_INTERVAL_MAX);
        return NET_E_INVALID_PARAM;
    }

    if (cfg.nBitrateUpperLimit < TVSDK_BITRATE_UPPER_LIMIT_MIN || cfg.nBitrateUpperLimit > TVSDK_BITRATE_UPPER_LIMIT_MAX)
    {
        dlog_warn("TVSDK设置视频编码参数失败: 码率上限[%d]超出范围[%d, %d]",
                  cfg.nBitrateUpperLimit,
                  TVSDK_BITRATE_UPPER_LIMIT_MIN,
                  TVSDK_BITRATE_UPPER_LIMIT_MAX);
        return NET_E_INVALID_PARAM;
    }

    if (cfg.nAverageBitrate < TVSDK_AVERAGE_BITRATE_MIN || cfg.nAverageBitrate > TVSDK_AVERAGE_BITRATE_MAX)
    {
        dlog_warn("TVSDK设置视频编码参数失败: 平均码率[%d]超出范围[%d, %d]",
                  cfg.nAverageBitrate,
                  TVSDK_AVERAGE_BITRATE_MIN,
                  TVSDK_AVERAGE_BITRATE_MAX);
        return NET_E_INVALID_PARAM;
    }

    const NET_COMMON_ECODE_E nResolutionRet = validate_video_resolution(cfg);
    if (nResolutionRet != NET_E_SUCCEED)
    {
        dlog_warn("TVSDK设置视频编码参数失败: 不支持的分辨率[%d x %d]",
                  cfg.stVideoResolution.uWidth,
                  cfg.stVideoResolution.uHeight);
        return nResolutionRet;
    }

    return NET_E_SUCCEED;
}

static std::string wrap_data_json(const std::string &srcJson)
{
    if (srcJson.empty())
        return "";

    // 1. 解析原始 JSON 字符串为对象
    Json::Object *pConfig = Json::init(srcJson.c_str());
    if (!pConfig)
        return srcJson;

    // 2. 创建一个新的根对象
    Json::Object *pRoot = Json::init(); 
    if (!pRoot) {
        Json::deinit(pConfig);
        return srcJson;
    }

    // 3. 将原始配置对象作为 "Data" 的值添加进去
    // 注意：这里取决于你的库函数名，通常是 add 或 set
    Json::add(pRoot, "Data", pConfig);

    // 4. 序列化为字符串
    std::string out = Json::to_string(pRoot);

    // 5. 释放资源 
    // 注意：如果 Json::add 会接管 pConfig 的内存，则只需释放 pRoot
    Json::deinit(pRoot); 

    return out;
}

static bool json_get_string_alias(Json::Object *pObj, const char *key1, const char *key2, std::string &out)
{
    if (!pObj)
        return false;
    if (key1 && Json::get(pObj, key1, out))
        return true;
    if (key2 && Json::get(pObj, key2, out))
        return true;
    return false;
}

static bool json_get_int_alias(Json::Object *pObj, const char *key1, const char *key2, int &out)
{
    if (!pObj)
        return false;
    if (key1 && Json::get(pObj, key1, out))
        return true;
    if (key2 && Json::get(pObj, key2, out))
        return true;
    return false;
}

static std::string wifi_sta_info_to_json(const Network::WifiStaInfo_S &cfg)
{
    Json::Object *pRoot = Json::init();
    if (!pRoot)
        return "{}";

    Json::add(pRoot, "EnableWifi", cfg.bEnableWifi);
    Json::add(pRoot, "EnableBoost", cfg.bEnableBoost);
    std::string out = Json::to_string(pRoot);
    Json::deinit(pRoot);
    return out;
}

static std::string wifi_sta_connect_to_json(const Network::WifiStaConncet_S &cfg)
{
    Json::Object *pRoot = Json::init();
    if (!pRoot)
        return "{}";

    Json::add(pRoot, "Ssid", cfg.ssid);
    Json::add(pRoot, "Mode", (int)cfg.mode);
    Json::add(pRoot, "IpAddress", cfg.ip_address);
    Json::add(pRoot, "Password", cfg.password);
    Json::add(pRoot, "Pairwise", cfg.pairwise);
    Json::add(pRoot, "WepKeyLen", cfg.wep_key_len);
    Json::add(pRoot, "WepIsHex", cfg.wep_is_hex);
    Json::add(pRoot, "AuthAlg", cfg.auth_alg);

    Json::Object *pWepKeys = Json::Array::init();
    if (pWepKeys)
    {
        for (size_t i = 0; i < cfg.wep_keys.size() && i < 4; ++i)
        {
            Json::Object *pItem = Json::init();
            if (!pItem)
                continue;
            Json::add(pItem, "Index", cfg.wep_keys[i].index);
            Json::add(pItem, "Value", cfg.wep_keys[i].value);
            Json::Array::add(pWepKeys, pItem);
        }
        Json::add(pRoot, "WepKeys", pWepKeys);
    }

    Json::add(pRoot, "EapIdentity", cfg.eap_identity);
    Json::add(pRoot, "EapPassword", cfg.eap_password);
    Json::add(pRoot, "PeapVersion", cfg.peap_version);
    Json::add(pRoot, "Phase2", cfg.phase2);
    Json::add(pRoot, "AnonymousIdentity", cfg.anonymous_identity);
    Json::add(pRoot, "CaCertPath", cfg.ca_cert_path);
    Json::add(pRoot, "PeapLabel", cfg.peap_label);
    Json::add(pRoot, "TlsIdentity", cfg.tls_identity);
    Json::add(pRoot, "PrivateKeyPasswd", cfg.private_key_passwd);
    Json::add(pRoot, "EapolVersion", cfg.eapol_version);
    Json::add(pRoot, "ClientCertPath", cfg.client_cert_path);
    Json::add(pRoot, "PrivateKeyPath", cfg.private_key_path);
    Json::add(pRoot, "CtrlInterface", cfg.ctrl_interface);
    Json::add(pRoot, "InterfaceName", cfg.interface_name);

    

    std::string out = Json::to_string(pRoot);
    Json::deinit(pRoot);
    return out;
}

static std::string config_4g_to_json(const Network::Network_4G_Config_t &cfg)
{
    Json::Object *pRoot = Json::init();
    if (!pRoot)
        return "{}";

    Json::add(pRoot, "Apn", cfg.apn);
    Json::add(pRoot, "UserName", cfg.username);
    Json::add(pRoot, "Password", cfg.password);
    Json::add(pRoot, "CallNumber", cfg.call_number);
    Json::add(pRoot, "Mtu", cfg.mtu);
    Json::add(pRoot, "AuthMode", cfg.auth_mode);
    Json::add(pRoot, "NetworkMode", cfg.network_mode);
    Json::add(pRoot, "DialMode", cfg.dial_mode);

    std::string out = Json::to_string(pRoot);
    Json::deinit(pRoot);
    return out;
}

static bool parse_4g_from_json(const std::string &json, Network::Network_4G_Config_t &cfg)
{
    Json::Object *pRoot = Json::init(json.c_str());
    if (!pRoot)
        return false;

    bool bParsed = false;
    bParsed = json_get_string_alias(pRoot, "Apn", "apn", cfg.apn) || bParsed;
    bParsed = json_get_string_alias(pRoot, "UserName", "username", cfg.username) || bParsed;
    bParsed = json_get_string_alias(pRoot, "Password", "password", cfg.password) || bParsed;
    bParsed = json_get_string_alias(pRoot, "CallNumber", "call_number", cfg.call_number) || bParsed;
    bParsed = json_get_int_alias(pRoot, "Mtu", "mtu", cfg.mtu) || bParsed;
    bParsed = json_get_int_alias(pRoot, "AuthMode", "auth_mode", cfg.auth_mode) || bParsed;
    bParsed = json_get_int_alias(pRoot, "NetworkMode", "network_mode", cfg.network_mode) || bParsed;
    bParsed = json_get_int_alias(pRoot, "DialMode", "dial_mode", cfg.dial_mode) || bParsed;

    Json::deinit(pRoot);
    (void)bParsed;
    return true;
}

static std::string hotspot_to_json(const Network::HotspotConfig &cfg)
{
    Json::Object *pRoot = Json::init();
    if (!pRoot)
        return "{}";

    Json::add(pRoot, "Enabled", cfg.enabled);
    Json::add(pRoot, "Ssid", cfg.ssid);
    Json::add(pRoot, "SecurityMode", cfg.securityMode);
    Json::add(pRoot, "EncryptionType", cfg.encryptionType);
    Json::add(pRoot, "Password", cfg.password);
    Json::add(pRoot, "ConfirmPassword", cfg.confirmPassword);

    std::string out = Json::to_string(pRoot);
    Json::deinit(pRoot);
    return out;
}

static int execute_action_expect_success(int actionCode, const std::string &inJson, std::string *pOutJson = nullptr)
{
    std::string outJson;
    if (execute_get_result(actionCode, inJson, outJson) != 0)
        return -1;

    /* 某些下游动作只返回执行码，不返回 JSON，此时 outJson 为空也视作成功。 */
    if (!outJson.empty())
    {
        int nRet = -1;
        Json::get(outJson.c_str(), "Return", nRet);
        if (nRet != 0)
        {
            dlog_error("[TVSDK][Upgrade] action=%d failed, ret=%d, body=%s", actionCode, nRet, outJson.c_str());
            return -1;
        }
    }

    if (pOutJson)
        *pOutJson = outJson;
    return 0;
}

/* 执行同步任务并提取统一响应中的 Data，避免各配置回调重复处理 Return 字段。 */
static bool execute_get_success_data(int actionCode, const std::string &inJson, std::string &dataJson)
{
    std::string outJson;
    if (execute_get_result(actionCode, inJson, outJson) != 0 || outJson.empty())
    {
        return false;
    }

    int nRet = -1;
    if (!Json::get(outJson.c_str(), "Return", nRet) || nRet != 0)
    {
        dlog_warn("[TVSDK] action=%d get failed, ret=%d, body=%s", actionCode, nRet, outJson.c_str());
        return false;
    }

    dataJson = normalize_data_json(outJson);
    return !dataJson.empty();
}

void set_task_manage(const std::shared_ptr<CTaskManage> &taskManage)
{
    s_taskManage = taskManage ? taskManage.get() : nullptr;
}

void clear_task_manage()
{
    s_taskManage = nullptr;
}

static int execute_get_result_with_ip(int actionCode, const std::string &inJson, std::string &outJson,
                                      const std::string &strIp)
{
    if (!s_taskManage)
        return -1;
    outJson.clear();

    struct ResultState
    {
        std::mutex mtx;
        std::condition_variable cv;
        bool hasResult = false;
        bool expired = false;
        std::string outJson;
    };
    std::shared_ptr<ResultState> state = std::make_shared<ResultState>();

    Task::Info_S stInfo;
    stInfo.strIp = strIp;
    stInfo.data = inJson;
    stInfo.fnResultCallbacks = [state](const void *pData, int nLen, int /*nActionCode*/, void * /*pHandler*/) -> int {
        std::lock_guard<std::mutex> lock(state->mtx);
        if (state->expired)
            return 0;
        if (pData && nLen > 0)
            state->outJson.assign(static_cast<const char *>(pData), static_cast<size_t>(nLen));
        state->hasResult = true;
        state->cv.notify_one();
        return 0;
    };
    if (s_taskManage->execute(actionCode, stInfo) != 0)
        return -1;

    std::unique_lock<std::mutex> lock(state->mtx);
    if (!state->cv.wait_for(lock, std::chrono::milliseconds(5000), [state]() { return state->hasResult; }))
    {
        state->expired = true;
        dlog_warn("[TVSDK] action=%d wait result timeout", actionCode);
        return -1;
    }

    outJson = state->outJson;
    return 0;
}

static int execute_get_result(int actionCode, const std::string &inJson, std::string &outJson)
{
    return execute_get_result_with_ip(actionCode, inJson, outJson, std::string());
}
/*
 * 功能：执行智能事件配置任务，并将业务结果转换为 SDK 错误码。
 * 作者：Codex
 * param [in] nActionCode：设置事件配置的任务命令号。
 * param [in] strConfigJson：未包装的事件配置 JSON 字符串。
 * param [out] 无。
 * return：配置成功返回 NET_E_SUCCEED，参数错误返回 NET_E_INVALID_PARAM，其他失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E tvsdk_set_event_config(int nActionCode, const std::string &strConfigJson,
                                                const std::string &strIp)
{
    std::string strResultJson = {};
    if ((execute_get_result_with_ip(nActionCode, wrap_data_json(strConfigJson), strResultJson, strIp) != 0) ||
        strResultJson.empty())
    {
        return NET_E_SET_CFG_FAILED;
    }

    int nResult = -1;
    Json::get(strResultJson.c_str(), "Return", nResult);
    /* 参数类与区域类错误统一映射为参数错误，其余失败映射为设置失败。 */
    if (nResult == ERR_WEB_PARAM || nResult == ERR_WEB_REGION)
    {
        return NET_E_INVALID_PARAM;
    }
    return (nResult == 0) ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
}

static NET_COMMON_ECODE_E tvsdk_set_event_config(int nActionCode, const std::string &strConfigJson)
{
    return tvsdk_set_event_config(nActionCode, strConfigJson, std::string());
}

/* ---------- GetDeviceInfo：由 SystemManage 填充 ---------- */
static NET_COMMON_ECODE_E cb_get_device_info_impl(pNET_DeviceInfo_S pInfo)
{
    if (!pInfo)
        return NET_E_NULL_POINT;
    ::System::DeviceInfo_S stDeviceInfo;
    if (SystemManage::instance()->get_device_info(stDeviceInfo) != 0)
        return NET_E_GET_CFG_FAILED;
    TvSdkConvert::FillDeviceInfo(stDeviceInfo, *pInfo);
    //pInfo->uChannel = 0;
    return NET_E_SUCCEED;
}

/* ---------- DeviceControl: TVSDK 声光控制 IPC 控制任务 ---------- */
static NET_COMMON_ECODE_E cb_device_control(pNET_DeviceControlInfo_S pCtrlInfo)
{
    if (!pCtrlInfo)
    {
        return NET_E_NULL_POINT;
    }

    if (pCtrlInfo->uSize != sizeof(*pCtrlInfo) || pCtrlInfo->uChannelID <= 0 ||
        pCtrlInfo->uDurationMs < 0 || pCtrlInfo->uDurationMs > 3000000)
    {
        return NET_E_INVALID_PARAM;
    }

    if (pCtrlInfo->uControlType != NET_DEVICE_CTRL_TYPE_ALARM_LIGHT)
    {
        return NET_E_NOT_SUPPORT;
    }

    if (pCtrlInfo->uCommand != NET_ALARM_LIGHT_CTRL_START && pCtrlInfo->uCommand != NET_ALARM_LIGHT_CTRL_STOP && pCtrlInfo->uCommand != NET_ALARM_LIGHT_CTRL_SET_MODE)
    {
        return NET_E_INVALID_PARAM;
    }

#if !CAP_ALARM_IO
    return NET_E_NOT_SUPPORT;
#else
    ::Preview::DeviceControl_S stControl;
    stControl.nChannelId = pCtrlInfo->uChannelID - 1;
    stControl.nControlType = pCtrlInfo->uControlType;
    stControl.nCommand = pCtrlInfo->uCommand;
    stControl.nDurationMs = pCtrlInfo->uDurationMs;
    stControl.nParam1 = pCtrlInfo->uParam1;
    stControl.nParam2 = pCtrlInfo->uParam2;
    stControl.strExt.assign(pCtrlInfo->szExt, strnlen(pCtrlInfo->szExt, sizeof(pCtrlInfo->szExt)));

    std::string outJson;
    if(execute_get_result(AC_DEVICE_CONTROL, wrap_data_json(Convert::to_string(stControl)), outJson) != 0)
    {
        return NET_E_SET_CFG_FAILED;
    }

    int nRet = ERR;
    if(outJson.empty() || !Json::get(outJson.c_str(), "Return", nRet) || nRet != OK)
    {
        dlog_warn("TVSDK声光控制任务失败： return[%d], body[%s]", nRet, outJson.c_str());
        return NET_E_SET_CFG_FAILED;
    }

    return NET_E_SUCCEED;
#endif
}

/* ---------- GetVideoEncodeCap：AC_GET_VIDEO_CAPABILITY_SET ---------- */
static NET_COMMON_ECODE_E cb_get_video_encode_cap(INT32 dwChannelID, pNET_VideoEncodeCap_S pCap)
{
    if (!pCap)
        return NET_E_NULL_POINT;
    memset(pCap, 0, sizeof(NET_VideoEncodeCap_S));
    (void)dwChannelID;

    std::string outJson;
    if (execute_get_result(AC_GET_VIDEO_CAPABILITY_SET, "{}", outJson) != 0 || outJson.empty())
    {
        pCap->uStreamCount = 0;
        return NET_E_SUCCEED;
    }

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    std::string strJson = normalize_data_json(outJson);
    if (strJson.empty())
        return NET_E_GET_CFG_FAILED;

    Video_NS::VideoCapabilitySet_S stCapSet;
    Convert::to_struct(strJson, stCapSet);
    TvSdkConvert::FillVideoEncodeCap(stCapSet, *pCap);
    pCap->uChannel = 0;

    return NET_E_SUCCEED;
}

/* ---------- GetAudioEncodeCap：AC_GET_AUDIO_CAPABILITY_SET ---------- */
static NET_COMMON_ECODE_E cb_get_audio_encode_cap(INT32 dwChannelID, pNET_AudioCap_S pCap)
{
    if (!pCap)
        return NET_E_NULL_POINT;

    memset(pCap, 0, sizeof(NET_AudioCap_S));
    (void)dwChannelID;

    std::string outJson;
    if (execute_get_result(AC_GET_AUDIO_CAPABILITY_SET, "{}", outJson) != 0 || outJson.empty())
        return NET_E_SUCCEED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Audio_NS::AudioCapabilitySet_S stCapSet;
    Convert::to_struct(outJson, stCapSet);
    TvSdkConvert::FillAudioEncodeCap(stCapSet, *pCap);
    pCap->uChannel = 0;

    return NET_E_SUCCEED;
}

/* ---------- GetOsdCap：OSD能力集 ---------- */
static NET_COMMON_ECODE_E cb_get_osd_cap(INT32 dwChannelID, pNET_OsdCap_S pCap)
{
    (void)dwChannelID;
    if (!pCap)
        return NET_E_NULL_POINT;
    memset(pCap, 0, sizeof(NET_OsdCap_S));

    pCap->bSupportOsd = TRUE;
    pCap->bSupportName = TRUE;
    pCap->bSupportTime = TRUE;
    pCap->bSupportWeek = TRUE;
    pCap->bSupportCustomColor = TRUE;
    pCap->udwMaxOsdNum = 4;

    pCap->udwSupportedFontSizeNum = 4;
    pCap->audwSupportedFontSizeList[0] = NET_OSD_FONT_SIZE_ADAPTIVE;
    pCap->audwSupportedFontSizeList[1] = NET_OSD_FONT_SIZE_16;
    pCap->audwSupportedFontSizeList[2] = NET_OSD_FONT_SIZE_32;
    pCap->audwSupportedFontSizeList[3] = NET_OSD_FONT_SIZE_48;

    pCap->udwSupportedDateFormatNum = 9;
    pCap->audwSupportedDateFormatList[0] = NET_OSD_DATE_YYYY_MM_DD;
    pCap->audwSupportedDateFormatList[1] = NET_OSD_DATE_MM_DD_YYYY;
    pCap->audwSupportedDateFormatList[2] = NET_OSD_DATE_DD_MM_YYYY;
    pCap->audwSupportedDateFormatList[3] = NET_OSD_DATE_YYYY_MM_DD_CHN;
    pCap->audwSupportedDateFormatList[4] = NET_OSD_DATE_MM_DD_YYYY_CHN;
    pCap->audwSupportedDateFormatList[5] = NET_OSD_DATE_DD_MM_YYYY_CHN;
    pCap->audwSupportedDateFormatList[6] = NET_OSD_DATE_YYYY_MM_DD_SLASH;
    pCap->audwSupportedDateFormatList[7] = NET_OSD_DATE_MM_DD_YYYY_SLASH;
    pCap->audwSupportedDateFormatList[8] = NET_OSD_DATE_DD_MM_YYYY_SLASH;

    pCap->udwSupportedTimeFormatNum = 2;
    pCap->audwSupportedTimeFormatList[0] = NET_OSD_TIME_FORMAT_24;
    pCap->audwSupportedTimeFormatList[1] = NET_OSD_TIME_FORMAT_12;

    pCap->udwSupportedAlignNum = 6;
    pCap->audwSupportedAlignList[0] = NET_OSD_ALIGN_CUSTOMIZE;
    pCap->audwSupportedAlignList[1] = NET_OSD_ALIGN_CHAR_LEFT;
    pCap->audwSupportedAlignList[2] = NET_OSD_ALIGN_CHAR_RIGHT;
    pCap->audwSupportedAlignList[3] = NET_OSD_ALIGN_ALL_LEFT;
    pCap->audwSupportedAlignList[4] = NET_OSD_ALIGN_ALL_RIGHT;
    pCap->audwSupportedAlignList[5] = NET_OSD_ALIGN_GB_MODE;
    pCap->uChannel = 0;

    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_get_device_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_DeviceBasicInfo_S pOut = (pNET_DeviceBasicInfo_S)lpOutBuffer;

    ::System::DeviceInfo_S stDeviceInfo;
    if (SystemManage::instance()->get_device_info(stDeviceInfo) != 0)
        return NET_E_GET_CFG_FAILED;

    TvSdkConvert::FillDeviceBasicInfo(stDeviceInfo, *pOut);
    /* IPC 不存在逻辑通道，设备基本信息固定返回通道0。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 获取设备基本信息专用回调适配。
 * @details 将按命令注册的设备信息获取逻辑适配到 NET_GET_DEVICECFG 专用回调，
 *          保证 SDK 的通用域和 IPC 的回调注册方式保持兼容。
 * @param [in,out] pInfo 设备基本信息结构体指针，由回调函数填充。
 * @return NET_E_SUCCEED 表示获取成功，其他值表示获取失败。
 */
static NET_COMMON_ECODE_E cb_get_device_basic_info(pNET_DeviceBasicInfo_S pInfo)
{
    const INT32 nNoChannelID = 0;
    return cb_get_device_cfg(nNoChannelID, static_cast<LPVOID>(pInfo));
}

static NET_COMMON_ECODE_E cb_set_device_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    pNET_DeviceBasicInfo_S pIn = (pNET_DeviceBasicInfo_S)lpInBuffer;
    ::System::DeviceInfo_S stDeviceInfo;
    // 先读取当前信息，避免覆盖其他字段
    (void)SystemManage::instance()->get_device_info(stDeviceInfo);
    TvSdkConvert::ToDeviceInfo(*pIn, stDeviceInfo);

    int nRet = SystemManage::instance()->set_device_info(stDeviceInfo);
    return (nRet == 0) ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
}

/**
 * @brief 设置设备基本信息专用回调适配。
 * @details 将按命令注册的设备信息设置逻辑适配到 NET_SET_DEVICECFG 专用回调，
 *          保证 SDK 的通用域和 IPC 的回调注册方式保持兼容。
 *          仅应用可写的设备名称，型号/序列号/固件版本等身份字段保持只读。
 * @param [in] pInfo 设备基本信息结构体指针，仅 strDeviceName 生效。
 * @return NET_E_SUCCEED 表示设置成功，其他值表示设置失败。
 */
static NET_COMMON_ECODE_E cb_set_device_basic_info(pNET_DeviceBasicInfo_S pInfo)
{
    if (!pInfo)
        return NET_E_INVALID_PARAM;

    /* 定长数组可能无终止符，设备名为空时拒绝，避免把设备名清空。 */
    const std::size_t nNameLen = strnlen(pInfo->strDeviceName, sizeof(pInfo->strDeviceName));
    if (nNameLen == 0 || nNameLen >= sizeof(pInfo->strDeviceName))
        return NET_E_INVALID_PARAM;

    /* 只读身份字段（型号/序列号/版本/MAC/厂商/设备类型）不允许修改：请求值非空且与
     * 当前值不一致时直接拒绝，避免"NVR 改了只读字段却返回成功"的假象。 */
    NET_DeviceBasicInfo_S stCurrent{};
    if (cb_get_device_cfg(0, static_cast<LPVOID>(&stCurrent)) != NET_E_SUCCEED)
    {
        dlog_error("TVSDK设置设备基本信息失败: 读取当前设备信息失败");
        return NET_E_GET_CFG_FAILED;
    }
    const auto readonly_changed = [](const CHAR *pField, std::size_t nFieldSize,
                                     const CHAR *pCurrent, std::size_t nCurrentSize) {
        if (!pField || !pCurrent)
            return false;
        const std::size_t nFieldLen = strnlen(pField, nFieldSize);
        /* 空字符串表示调用方未提供该字段，按"不修改"处理。 */
        if (nFieldLen == 0)
            return false;
        const std::size_t nCurrentLen = strnlen(pCurrent, nCurrentSize);
        return nFieldLen != nCurrentLen || std::memcmp(pField, pCurrent, nFieldLen) != 0;
    };
    if (readonly_changed(pInfo->strDevModel, sizeof(pInfo->strDevModel),
                         stCurrent.strDevModel, sizeof(stCurrent.strDevModel)) ||
        readonly_changed(pInfo->strSerialNum, sizeof(pInfo->strSerialNum),
                         stCurrent.strSerialNum, sizeof(stCurrent.strSerialNum)) ||
        readonly_changed(pInfo->strFirmwareVersion, sizeof(pInfo->strFirmwareVersion),
                         stCurrent.strFirmwareVersion, sizeof(stCurrent.strFirmwareVersion)) ||
        readonly_changed(pInfo->strWebVersion, sizeof(pInfo->strWebVersion),
                         stCurrent.strWebVersion, sizeof(stCurrent.strWebVersion)) ||
        readonly_changed(pInfo->strMacAddress, sizeof(pInfo->strMacAddress),
                         stCurrent.strMacAddress, sizeof(stCurrent.strMacAddress)) ||
        readonly_changed(pInfo->strManufacturer, sizeof(pInfo->strManufacturer),
                         stCurrent.strManufacturer, sizeof(stCurrent.strManufacturer)) ||
        readonly_changed(pInfo->strDeviceTypeV2, sizeof(pInfo->strDeviceTypeV2),
                         stCurrent.strDeviceTypeV2, sizeof(stCurrent.strDeviceTypeV2)))
    {
        dlog_warn("TVSDK设置设备基本信息被拒绝: 请求修改只读字段");
        return NET_E_INVALID_PARAM;
    }

    ::System::DeviceInfo_S stDeviceInfo{};
    if (SystemManage::instance()->get_device_info(stDeviceInfo) != 0)
    {
        dlog_error("TVSDK设置设备基本信息失败: 读取当前设备信息失败");
        return NET_E_GET_CFG_FAILED;
    }

    /* 只写设备名称，其余身份字段由 get_device_info 依据编译期信息生成，不接受 SDK 回写。 */
    stDeviceInfo.deviceName.assign(pInfo->strDeviceName, nNameLen);

    const int nRet = SystemManage::instance()->set_device_info(stDeviceInfo);
    if (nRet != 0)
    {
        dlog_error("TVSDK设置设备基本信息失败: 保存设备信息失败, ret=%d", nRet);
        return NET_E_SET_CFG_FAILED;
    }

    dlog_info("TVSDK设置设备基本信息成功: 设备名长度=%zu", nNameLen);
    return NET_E_SUCCEED;
}

/* 其余配置仍通过命令码 + JSON 透传，后续若有 SDK 结构体定义，可按上面的方式继续细化 */

static NET_COMMON_ECODE_E get_cfg_by_action(INT32 dwChannelID, int actionCode, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_NULL_POINT;
    if (!s_taskManage)
        return NET_E_GET_CFG_FAILED;

    std::string outJson;
    if (execute_get_result(actionCode, "{}", outJson) != 0)
        return NET_E_GET_CFG_FAILED;

    size_t len = outJson.size() + 1;
    if (len > NET_LEN_4096)
        return NET_E_NOENOUGH_BUF;
    memcpy(lpOutBuffer, outJson.c_str(), len);
    return NET_E_SUCCEED;
}

/**
 * @brief 校验 SDK 布尔值是否可以转换为 IPC 布尔值。
 * @author ITC
 * @param [in] bValue 待校验的 SDK 布尔值。
 * @return 合法返回 true，否则返回 false。
 */
static bool is_valid_sdk_bool(BOOL bValue)
{
    return bValue == FALSE || bValue == TRUE;
}

/**
 * @brief 校验 SDK 调用方传入的固定长度周布防时间表。
 * @author ITC
 * @param [in] stSchedule 待校验的布防时间表。
 * @return 合法返回 true，否则返回 false。
 */
static bool is_valid_alarm_schedule(const NET_AlarmSchedule_S& stSchedule)
{
    for (INT32 nDay = 0; nDay < NET_ALARM_SCHEDULE_DAY_COUNT; ++nDay)
    {
        const INT32 nSectionCount = stSchedule.uTimeSectionCount[nDay];
        if (nSectionCount < 0 || nSectionCount > NET_PLAN_SECTION_NUM)
        {
            return false;
        }

        for (INT32 nSection = 0; nSection < nSectionCount; ++nSection)
        {
            const NET_SchedTime_S& stTime = stSchedule.astTimeSection[nDay][nSection];
            if (stTime.nStartHour < NET_ALARM_SCHEDULE_HOUR_MIN ||
                stTime.nStartHour > NET_ALARM_SCHEDULE_HOUR_MAX ||
                stTime.nEndHour < NET_ALARM_SCHEDULE_HOUR_MIN ||
                stTime.nEndHour > NET_ALARM_SCHEDULE_HOUR_MAX ||
                stTime.nStartMinute < NET_ALARM_SCHEDULE_MINUTE_MIN ||
                stTime.nStartMinute > NET_ALARM_SCHEDULE_MINUTE_MAX ||
                stTime.nEndMinute < NET_ALARM_SCHEDULE_MINUTE_MIN ||
                stTime.nEndMinute > NET_ALARM_SCHEDULE_MINUTE_MAX ||
                (stTime.nEndHour == NET_ALARM_SCHEDULE_HOUR_MAX && stTime.nEndMinute != 0))
            {
                return false;
            }
        }
    }
    return true;
}

/**
 * @brief 校验联动列表数量、有效目标编号及五项普通联动开关。
 * @author ITC
 * @param [in] stLinkageList 待校验的联动列表。
 * @param [out] 无。
 * @return 合法返回 true，否则返回 false。
 */
static bool is_valid_alarm_linkage(const NET_LinkageList_S& stLinkageList)
{
    if (stLinkageList.uAlarmOutputCount < 0 ||
        stLinkageList.uAlarmOutputCount > NET_MAX_ALARM_OUT_NUM ||
        stLinkageList.uRecordChannelCount < 0 ||
        stLinkageList.uRecordChannelCount > NET_CHANNEL_MAX ||
        stLinkageList.uSnapshotChannelCount < 0 ||
        stLinkageList.uSnapshotChannelCount > NET_CHANNEL_MAX)
    {
        return false;
    }

    for (INT32 nIndex = 0; nIndex < stLinkageList.uAlarmOutputCount; ++nIndex)
    {
        if (stLinkageList.auAlarmOutput[nIndex] < 0 ||
            stLinkageList.auAlarmOutput[nIndex] >= NET_MAX_ALARM_OUT_NUM)
        {
            return false;
        }
    }
    for (INT32 nIndex = 0; nIndex < stLinkageList.uRecordChannelCount; ++nIndex)
    {
        if (stLinkageList.auRecordChannel[nIndex] < 0 ||
            stLinkageList.auRecordChannel[nIndex] >= NET_CHANNEL_MAX)
        {
            return false;
        }
    }
    for (INT32 nIndex = 0; nIndex < stLinkageList.uSnapshotChannelCount; ++nIndex)
    {
        if (stLinkageList.auSnapshotChannel[nIndex] < 0 ||
            stLinkageList.auSnapshotChannel[nIndex] >= NET_CHANNEL_MAX)
        {
            return false;
        }
    }
    const NET_TraditionLinkage_S& stTradition = stLinkageList.stTradition;
    return is_valid_sdk_bool(stTradition.bSendEmail) &&
           is_valid_sdk_bool(stTradition.bUploadToCenter) &&
           is_valid_sdk_bool(stTradition.bUploadSdCard) &&
           is_valid_sdk_bool(stTradition.bSound) &&
           is_valid_sdk_bool(stTradition.bFlashingLight);
}

/**
 * @brief 校验复制到通道列表的元素数量是否在允许范围内。
 * @author ITC
 * @param [in] nCopyToCount 待校验的复制到通道数量。
 * @return 合法返回 true，否则返回 false。
 */
static bool is_valid_alarm_copy_to_count(INT32 nCopyToCount)
{
    return nCopyToCount >= 0 && nCopyToCount <= NET_ALARM_COPY_TO_MAX_NUM;
}

/**
 * @brief 校验 SDK 传入的声音告警配置。
 * @author ITC
 * @param [in] stInfo 待校验的声音告警配置。
 * @return 合法返回 true，否则返回 false。
 */
static bool is_valid_audible_alarm_info(const NET_AudibleAlarmInfo_S& stInfo)
{
    if (stInfo.enSoundType < NET_AUDIBLE_ALARM_SOUND_TYPE_WARNING ||
        stInfo.enSoundType > NET_AUDIBLE_ALARM_SOUND_TYPE_CUSTOM ||
        stInfo.enAlertSound < NET_AUDIBLE_ALARM_ALERT_SOUND_WARNING_ZONE_LEAVE_IMMEDIATELY ||
        stInfo.enAlertSound > NET_AUDIBLE_ALARM_ALERT_SOUND_GENERAL_WARNING_TONE ||
        stInfo.nTimes < NET_AUDIBLE_ALARM_PLAY_TIMES_MIN ||
        stInfo.nTimes > NET_AUDIBLE_ALARM_PLAY_TIMES_MAX ||
        stInfo.nCustomAudioCount < 0 ||
        stInfo.nCustomAudioCount > NET_AUDIBLE_ALARM_CUSTOM_AUDIO_MAX_NUM ||
        !is_valid_alarm_schedule(stInfo.stAlarmSchedule))
    {
        return false;
    }

    for (INT32 nIndex = 0; nIndex < stInfo.nCustomAudioCount; ++nIndex)
    {
        if (!is_valid_sdk_bool(stInfo.astCustomAudios[nIndex].bSelected))
        {
            return false;
        }
    }
    return true;
}

/* 自定义音频归档目录的路径长度，用于校验文件名长度是否会使 strPath 溢出。 */
static constexpr size_t TVSDK_CUSTOM_AUDIO_ARCHIVE_DIR_LEN = sizeof(CUSTOM_AUDIO_CONFIG_PATH) - 1;
/* 自定义音频文件名允许的最大长度，保证归档后完整路径能放入 NET_ALARM_CUSTOM_AUDIO_PATH_LEN。 */
static constexpr size_t TVSDK_CUSTOM_AUDIO_FILE_NAME_MAX_LEN =
    NET_ALARM_CUSTOM_AUDIO_PATH_LEN - TVSDK_CUSTOM_AUDIO_ARCHIVE_DIR_LEN - 1;

/**
 * @brief 校验 SDK 传入的声音告警自定义音频编辑请求。
 * @author ITC
 * @param [in] stInfo 待校验的自定义音频编辑请求。
 * @return 合法返回 true，否则返回 false。
 */
static bool is_valid_audible_alarm_custom_edit_info(const NET_AudibleAlarmCustomOperation_S& stInfo)
{
    if (stInfo.enCustomType < NET_AUDIBLE_ALARM_CUSTOM_OP_EDIT ||
        stInfo.enCustomType > NET_AUDIBLE_ALARM_CUSTOM_OP_DELETE ||
        !is_valid_sdk_bool(stInfo.nEnable))
    {
        return false;
    }

    return true;
}

/**
 * @brief 校验 SDK 传入的声音告警自定义音频新增请求。
 * @author ITC
 * @param [in] stInfo 待校验的自定义音频新增请求。
 * @return 合法返回 true，否则返回 false。
 */
static bool is_valid_audible_alarm_custom_add_info(const NET_AudibleAlarmCustomOperation_S& stInfo)
{
    if (!is_valid_sdk_bool(stInfo.nEnable))
    {
        return false;
    }

    /* 新增操作必须携带已上传的文件名，且归档后的完整路径要能放入 strPath。 */
    const size_t nFileNameLen = strnlen(stInfo.strFileName, sizeof(stInfo.strFileName));
    if (nFileNameLen == 0 || nFileNameLen > TVSDK_CUSTOM_AUDIO_FILE_NAME_MAX_LEN)
    {
        return false;
    }

    return true;
}

/**
 * 功能：校验报警输入输出的有效时间段关系，允许结束点为 24:00。
 * param [in] stSchedule：待校验的时间表。
 * param [out]：无。
 * return：时分合法且每段开始早于结束时返回 true。
 */
static bool is_valid_alarm_io_schedule(const NET_AlarmSchedule_S& stSchedule)
{
    if (!is_valid_alarm_schedule(stSchedule))
    {
        return false;
    }
    for (INT32 nDay = 0; nDay < NET_ALARM_SCHEDULE_DAY_COUNT; ++nDay)
    {
        for (INT32 nSection = 0; nSection < stSchedule.uTimeSectionCount[nDay]; ++nSection)
        {
            const NET_SchedTime_S& stTime = stSchedule.astTimeSection[nDay][nSection];
            if (stTime.nStartHour >= NET_ALARM_SCHEDULE_HOUR_MAX ||
                (stTime.nEndHour == NET_ALARM_SCHEDULE_HOUR_MAX && stTime.nEndMinute != 0) ||
                stTime.nStartHour > stTime.nEndHour ||
                (stTime.nStartHour == stTime.nEndHour && stTime.nStartMinute > stTime.nEndMinute))
            {
                return false;
            }
        }
    }
    return true;
}

/**
 * 功能：校验报警输入输出的复制目标编号，先检查数量再访问固定数组。
 * param [in] nCount：复制目标数量。
 * param [in] aCopyTo：复制目标编号数组。
 * param [in] nChannelCapacity：对应输入或输出通道编号上限。
 * param [out]：无。
 * return：数量和有效元素均合法时返回 true。
 */
static bool is_valid_alarm_io_copy_to(INT32 nCount,
                                      const INT32 (&aCopyTo)[NET_ALARM_COPY_TO_MAX_NUM],
                                      INT32 nChannelCapacity)
{
    if (!is_valid_alarm_copy_to_count(nCount))
    {
        return false;
    }
    for (INT32 nIndex = 0; nIndex < nCount; ++nIndex)
    {
        if (aCopyTo[nIndex] < 0 || aCopyTo[nIndex] >= nChannelCapacity)
        {
            return false;
        }
    }
    return true;
}

/**
 * 功能：在设备回调内校验报警输入业务参数，防止非法值进入 IPC 转换。
 * param [in] stInfo：待校验的一路报警输入结构。
 * param [out]：无。
 * return：全部合法返回 true，否则返回 false。
 */
static bool is_valid_alarm_input_info(const NET_AlarmInputInfo_S& stInfo)
{
    return stInfo.nAlarmNumber >= 0 && stInfo.nAlarmNumber < NET_MAX_ALARM_IN_NUM &&
           std::memchr(stInfo.strAlarmAddress, '\0', sizeof(stInfo.strAlarmAddress)) != nullptr &&
           std::memchr(stInfo.strAlarmName, '\0', sizeof(stInfo.strAlarmName)) != nullptr &&
           is_valid_sdk_bool(stInfo.bNormallyOpen) &&
           (stInfo.nDealType == NET_ALARM_INPUT_DEAL_TYPE_DISABLED ||
            stInfo.nDealType == NET_ALARM_INPUT_DEAL_TYPE_ENABLED) &&
           is_valid_alarm_io_schedule(stInfo.stAlarmSchedule) &&
           is_valid_alarm_linkage(stInfo.stLinkageList) &&
           is_valid_alarm_io_copy_to(stInfo.nCopyToCount, stInfo.anCopyTo, NET_MAX_ALARM_IN_NUM);
}

/**
 * @brief 校验 SDK 传入的一路报警输出配置。
 * @author ITC
 * @param [in] stInfo 待校验的报警输出配置。
 * @param [out] 无。
 * @return 合法返回 true，否则返回 false。
 */
static bool is_valid_alarm_output_info(const NET_AlarmOutputInfo_S& stInfo)
{
    return stInfo.nAlarmNumber >= 0 && stInfo.nAlarmNumber < NET_MAX_ALARM_OUT_NUM &&
           std::memchr(stInfo.strAlarmAddress, '\0', sizeof(stInfo.strAlarmAddress)) != nullptr &&
           std::memchr(stInfo.strAlarmName, '\0', sizeof(stInfo.strAlarmName)) != nullptr &&
           stInfo.nDelayTime >= 0 &&
           stInfo.enState >= NET_ALARM_OUTPUT_STATE_OFF &&
           stInfo.enState <= NET_ALARM_OUTPUT_STATE_HUMAN_ON &&
           is_valid_alarm_io_schedule(stInfo.stAlarmSchedule) &&
           is_valid_alarm_io_copy_to(stInfo.nCopyToCount, stInfo.anCopyTo, NET_MAX_ALARM_OUT_NUM);
}

/**
 * @brief 校验 SDK 传入的闪光灯告警配置。
 * @author ITC
 * @param [in] stInfo 待校验的闪光灯告警配置。
 * @return 合法返回 true，否则返回 false。
 */
static bool is_valid_flashing_light_alarm_info(const NET_FlashingLightAlarmInfo_S& stInfo)
{
    return stInfo.nFlashTime >= NET_FLASHING_LIGHT_ALARM_TIME_MIN &&
           stInfo.nFlashTime <= NET_FLASHING_LIGHT_ALARM_TIME_MAX &&
           stInfo.enFlashFrequency >= NET_FLASHING_LIGHT_FREQUENCY_STEADY_ON &&
           stInfo.enFlashFrequency <= NET_FLASHING_LIGHT_FREQUENCY_HIGH &&
           is_valid_alarm_schedule(stInfo.stAlarmSchedule) &&
           is_valid_alarm_copy_to_count(stInfo.nCopyToCount);
}

/**
 * @brief 校验 SDK 传入的 PIR 告警配置。
 * @author ITC
 * @param [in] stInfo 待校验的 PIR 告警配置。
 * @return 合法返回 true，否则返回 false。
 */
static bool is_valid_pir_alarm_info(const NET_PirAlarmInfo_S& stInfo)
{
    return is_valid_sdk_bool(stInfo.bEnable) &&
           is_valid_alarm_schedule(stInfo.stAlarmSchedule) &&
           is_valid_alarm_linkage(stInfo.stLinkageList) &&
           is_valid_alarm_copy_to_count(stInfo.nCopyToCount);
}

/**
 * @brief 获取并转换 SDK 服务端所需的 SD 卡物理状态。
 * @author ITC
 * @param [in] nChannelId 设备通道标识。SD 卡状态为设备级信息，本参数不参与查询。
 * @param [out] pOutBuffer 输出的 NET_SdCardStatus_S 状态结构体缓冲区。
 * @return 成功返回 NET_E_SUCCEED；否则返回配置获取失败码。
 */
static NET_COMMON_ECODE_E cb_get_sd_card_status(INT32 nChannelId, LPVOID pOutBuffer)
{
    (void)nChannelId;
    if (!pOutBuffer)
    {
        return NET_E_INVALID_PARAM;
    }

    pNET_SdCardStatus_S pSdCardStatus = static_cast<pNET_SdCardStatus_S>(pOutBuffer);
    *pSdCardStatus = {};

#if !CAP_LOCAL_STORAGE
    /* 本地存储已裁剪：设备无 SD 卡槽，状态固定按无卡上报。 */
    pSdCardStatus->nStatus = NET_SD_CARD_STATUS_UNPLUGGED;
    pSdCardStatus->bReady = FALSE;
    pSdCardStatus->uChannel = 0;
    return NET_E_SUCCEED;
#else
    std::string strOutJson;
    if (execute_get_result(AC_GET_SD_CARD_STATUS, "{}", strOutJson) != 0 || strOutJson.empty())
    {
        return NET_E_GET_CFG_FAILED;
    }

    int nTaskResult = ERR;
    if (!Json::get(strOutJson.c_str(), "Return", nTaskResult) || nTaskResult != OK)
    {
        return NET_E_GET_CFG_FAILED;
    }

    const std::string strDataJson = normalize_data_json(strOutJson);
    if (strDataJson.empty())
    {
        return NET_E_GET_CFG_FAILED;
    }

    Json::Object *pDataJson = Json::init(strDataJson.c_str());
    if (!pDataJson)
    {
        return NET_E_GET_CFG_FAILED;
    }

    int nStatus = NET_SD_CARD_STATUS_UNPLUGGED;
    bool bReady = false;
    const bool bHasStatus = Json::get(pDataJson, "Status", nStatus);
    const bool bHasStatusText = Json::get(pDataJson,
                                          "StatusText",
                                          sizeof(pSdCardStatus->strStatusText),
                                          pSdCardStatus->strStatusText);
    const bool bHasReady = Json::get(pDataJson, "Ready", bReady);
    Json::deinit(pDataJson);

    if (!bHasStatus || !bHasStatusText || !bHasReady)
    {
        return NET_E_GET_CFG_FAILED;
    }

    pSdCardStatus->nStatus = nStatus;
    pSdCardStatus->bReady = bReady ? TRUE : FALSE;
    pSdCardStatus->uChannel = 0;
    return NET_E_SUCCEED;
#endif /* CAP_LOCAL_STORAGE */
}

/**
 * @brief 查询设备注册信息，复用注册管理器带锁的快照接口。
 * @param [in] nChannelId 设备级查询，不参与通道筛选。
 * @param [out] pOutBuffer 接收 NET_RegisterInfo_S 的缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数或业务查询失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_register_info(INT32 nChannelId, LPVOID pOutBuffer)
{
    (void)nChannelId;
    if (pOutBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }

    NET_RegisterInfo_S *pInfo = static_cast<NET_RegisterInfo_S *>(pOutBuffer);
    *pInfo = {};
    Register::RegisterInfo_S stRegisterInfo{};
    /* 仅在管理器内部复制时持锁，字段转换和返回日志不持有业务锁。 */
    const IpcRet_E enRet = CRegisterManage::instance()->get_register_info(stRegisterInfo);
    if (enRet != OK)
    {
        dlog_error("TVSDK获取注册信息失败: command[%d], ret[%d]", NET_GET_REGISTERINFO, enRet);
        return NET_E_GET_CFG_FAILED;
    }
    TvSdkConvert::FillRegisterInfo(stRegisterInfo, *pInfo);
    /* 注册码属于设备授权信息，不写入查询日志。 */
    dlog_info("TVSDK获取注册信息成功: command[%d], action_time[%d], usable_minutes[%lld]",
              NET_GET_REGISTERINFO, static_cast<int>(pInfo->enActionTime),
              static_cast<long long>(pInfo->nUsableTimer));
    return NET_E_SUCCEED;
}

/**
 * @brief 设置设备注册码，复用网页的注册任务进行校验、生成有效期并保存配置。
 * @param [in] nChannelId 设备级操作，不参与通道筛选。
 * @param [in] pInBuffer NET_RegisterInfo_S 请求；只有注册码参与设置。
 * @param [out] 无。
 * @return 校验和保存成功返回 NET_E_SUCCEED，参数错误返回 NET_E_INVALID_PARAM，其他失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_register_info(INT32 nChannelId, LPVOID pInBuffer)
{
    (void)nChannelId;
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }

    const NET_RegisterInfo_S *pInfo = static_cast<const NET_RegisterInfo_S *>(pInBuffer);
    Register::ConfigRegisterEg_S stConfig{};
    if (!TvSdkConvert::ToRegisterConfig(*pInfo, stConfig))
    {
        return NET_E_INVALID_PARAM;
    }

    /* 不直接写授权文件；复用网页任务及注册管理器的校验、锁和保存流程。 */
    std::string strResultJson;
    if (execute_get_result(AC_SET_REGISTRATION_CODE, wrap_data_json(Convert::to_string(stConfig)),
                           strResultJson) != OK)
    {
        dlog_error("TVSDK设置注册码任务执行失败: command[%d]", NET_SET_REGISTERINFO);
        return NET_E_SET_CFG_FAILED;
    }

    int nBusinessRet = ERR;
    if (strResultJson.empty() || !Json::get(strResultJson.c_str(), "Return", nBusinessRet))
    {
        dlog_error("TVSDK设置注册码任务未返回有效结果: command[%d]", NET_SET_REGISTERINFO);
        return NET_E_SET_CFG_FAILED;
    }
    /* 只打印结果，不重复记录注册码；重复授权和已永久激活不冒充设置成功。 */
    if (nBusinessRet != OK)
    {
        dlog_error("TVSDK设置注册码失败: command[%d], ret[%d]", NET_SET_REGISTERINFO, nBusinessRet);
        if ((nBusinessRet == ERR_REGISTER_FAULT) || (nBusinessRet == ERR_REGISTER_CODE_FAULT) ||
            (nBusinessRet == ERR_REGISTER_MACHINE_FAULT))
        {
            return NET_E_INVALID_PARAM;
        }
        return NET_E_SET_CFG_FAILED;
    }
    dlog_info("TVSDK设置注册码成功: command[%d]", NET_SET_REGISTERINFO);
    return NET_E_SUCCEED;
}

/**
 * @brief 查找业务 SD 卡目录的实际块设备和文件系统，避免把根文件系统当作 SD 卡。
 * @param [in] 无。
 * @param [out] strDevice SD 卡挂载设备路径。
 * @param [out] strFileType 挂载文件系统类型。
 * @return 找到返回 true；未挂载或读取失败返回 false，由调用方报告查询失败。
 */
#if CAP_LOCAL_STORAGE
static bool tvsdk_get_sd_mount_info(std::string &strDevice, std::string &strFileType)
{
    strDevice.clear();
    strFileType.clear();
    /* 使用各请求独立的流对象，避免非重入的挂载表接口共享静态缓冲区。 */
    std::ifstream stMounts("/proc/self/mounts");
    if (!stMounts.is_open())
    {
        return false;
    }
    std::string strLine;
    while (std::getline(stMounts, strLine))
    {
        std::istringstream stLine(strLine);
        std::string strMountDevice;
        std::string strMountPoint;
        std::string strMountType;
        if (!(stLine >> strMountDevice >> strMountPoint >> strMountType))
        {
            continue;
        }
        if ((strMountPoint == SD_CARD_MOUNT_PATH) && (strMountDevice.find("/dev/mmcblk") == 0))
        {
            strDevice = strMountDevice;
            strFileType = strMountType;
            return true;
        }
    }
    return false;
}
#endif /* CAP_LOCAL_STORAGE：/proc/mounts 枚举仅宏开侧使用，宏关侧无卡可枚举 */

/**
 * @brief 将当前 SD 卡作为设备存储返回，容量来自同一挂载目录描述符。
 * @param [in] 无。
 * @param [out] pInfo SDK 设备存储信息，设备级通道号固定为零。
 * @return 查询成功返回 NET_E_SUCCEED，参数、挂载或容量读取失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_device_storage_info(pNET_DeviceStorageInfo_S pInfo)
{
    if (pInfo == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    *pInfo = {};
    static constexpr INT32 TVSDK_STORAGE_STATUS_UNPLUGGED = 1;
#if CAP_LOCAL_STORAGE
    static constexpr INT32 TVSDK_STORAGE_STATUS_NORMAL = 0;
    static constexpr INT32 TVSDK_STORAGE_STATUS_ERROR = -1;
    static constexpr INT32 TVSDK_STORAGE_STATUS_FORMATTING = 2;
    static constexpr INT32 TVSDK_STORAGE_STATUS_INITIALIZING = 3;
#endif

    DeviceStorageSnapshot_S stSnapshot{};
#if CAP_LOCAL_STORAGE
    const SD_CARD_STATUS_E enStatus = CStorageManage::instance()->get_SdCardStatus();
    stSnapshot.nDiskCount = (enStatus == UNPLUG) ? 0 : 1;
    /* 504 正常状态为零；493 的正常状态为三，两者不能直接照搬。 */
    switch (enStatus)
    {
        case NORMAL:
            stSnapshot.nDiskStatus = TVSDK_STORAGE_STATUS_NORMAL;
            break;
        case UNPLUG:
            stSnapshot.nDiskStatus = TVSDK_STORAGE_STATUS_UNPLUGGED;
            break;
        case FORMATING:
            stSnapshot.nDiskStatus = TVSDK_STORAGE_STATUS_FORMATTING;
            break;
        case INSERT:
            stSnapshot.nDiskStatus = TVSDK_STORAGE_STATUS_INITIALIZING;
            break;
        case WRITE_ERROR:
            stSnapshot.nDiskStatus = TVSDK_STORAGE_STATUS_ERROR;
            break;
        default:
            dlog_error("TVSDK获取存储信息失败: SD卡状态无效[%d]", static_cast<int>(enStatus));
            return NET_E_GET_CFG_FAILED;
    }

    /* 未就绪状态只返回真实状态和零容量，不读取尚未挂载或格式化中的目录。 */
    if (enStatus == NORMAL)
    {
        std::string strDevice;
        std::string strFileType;
        if (!tvsdk_get_sd_mount_info(strDevice, strFileType))
        {
            dlog_error("TVSDK获取存储信息失败: SD卡未挂载到[%s]", SD_CARD_MOUNT_PATH);
            return NET_E_GET_CFG_FAILED;
        }
        std::snprintf(stSnapshot.strFileType, sizeof(stSnapshot.strFileType), "%s", strFileType.c_str());

        /* 复用已有描述符封装，所有返回分支都会自动关闭文件描述符。 */
        StorageManage_NS::FileDescriptor stDirectory(open(SD_CARD_MOUNT_PATH,
                                                        O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        struct stat stDeviceStat{};
        struct stat stDirectoryStat{};
        struct statvfs stCapacity{};
        if ((stDirectory.get() < 0) || (stat(strDevice.c_str(), &stDeviceStat) != 0) ||
            (fstat(stDirectory.get(), &stDirectoryStat) != 0))
        {
            dlog_error("TVSDK获取存储信息失败: 无法读取挂载设备[%s], errno[%d]", strDevice.c_str(), errno);
            return NET_E_GET_CFG_FAILED;
        }
        /* 校验目录所在设备，防止检查挂载表后发生卸载而误读根分区容量。 */
        if (!S_ISBLK(stDeviceStat.st_mode) || (stDirectoryStat.st_dev != stDeviceStat.st_rdev))
        {
            dlog_error("TVSDK获取存储信息失败: 挂载目录与SD卡设备不一致[%s]", strDevice.c_str());
            return NET_E_GET_CFG_FAILED;
        }
        if (fstatvfs(stDirectory.get(), &stCapacity) != 0)
        {
            dlog_error("TVSDK获取存储容量失败: device[%s], errno[%d]", strDevice.c_str(), errno);
            return NET_E_GET_CFG_FAILED;
        }

        const unsigned long long uBlockBytes = (stCapacity.f_frsize != 0) ? stCapacity.f_frsize : stCapacity.f_bsize;
        const unsigned long long uTotalBlocks = stCapacity.f_blocks;
        const unsigned long long uAvailableBlocks = std::min<unsigned long long>(stCapacity.f_bavail, uTotalBlocks);
        if ((uBlockBytes == 0) || (uTotalBlocks == 0) ||
            (uTotalBlocks > (std::numeric_limits<unsigned long long>::max() / uBlockBytes)))
        {
            dlog_error("TVSDK获取存储容量失败: 文件系统块大小或数量无效");
            return NET_E_GET_CFG_FAILED;
        }
        /* 使用六十四位乘法，避免三十二位设备查询大容量 SD 卡时溢出。 */
        stSnapshot.uTotalBytes = uTotalBlocks * uBlockBytes;
        stSnapshot.uAvailableBytes = uAvailableBlocks * uBlockBytes;
        stSnapshot.uUsedBytes = stSnapshot.uTotalBytes - stSnapshot.uAvailableBytes;

        /* 轻存储配额与分类占用：复用存储管理模块的同一口径，保证与网页「轻存储」页数值一致。 */
        StorageManage_NS::StorageManage_S stStorageManage;
        if (CStorageManage::instance()->get_storageManage_param(stStorageManage) == 0)
        {
            std::snprintf(stSnapshot.strCaptureSpace, sizeof(stSnapshot.strCaptureSpace), "%s",
                          stStorageManage.strCaptureSpace.c_str());
            std::snprintf(stSnapshot.strCaptureRemainingSpace, sizeof(stSnapshot.strCaptureRemainingSpace), "%s",
                          stStorageManage.strCaptureRemainingSpace.c_str());
            std::snprintf(stSnapshot.strRecordSpace, sizeof(stSnapshot.strRecordSpace), "%s",
                          stStorageManage.strRecordSpace.c_str());
            std::snprintf(stSnapshot.strRecordRemainingSpace, sizeof(stSnapshot.strRecordRemainingSpace), "%s",
                          stStorageManage.strRecordRemainingSpace.c_str());
            stSnapshot.nCaptureQuotaPercentage = stStorageManage.nCaptureQuotaPercentage;
            stSnapshot.nRecordQuotaPercentage = stStorageManage.nRecordQuotaPercentage;
            stSnapshot.nStorageTime = stStorageManage.nStorageTime;
        }
        else
        {
            dlog_warn("TVSDK获取存储信息: 读取轻存储配额失败，分类容量返回空值");
        }
    }
#else
    /* 本地存储已裁剪：设备无 SD 卡槽，固定按无卡上报（无磁盘、零容量）。 */
    stSnapshot.nDiskCount = 0;
    stSnapshot.nDiskStatus = TVSDK_STORAGE_STATUS_UNPLUGGED;
#endif

    TvSdkConvert::FillDeviceStorageInfo(stSnapshot, *pInfo);
    dlog_info("TVSDK获取存储信息成功: command[%d], count[%d], status[%d], total[%s], available[%s], filesystem[%s]",
              NET_GET_STORAGE_INFO, pInfo->nHardDiskCount, pInfo->nHardDiskStatus,
              pInfo->strDiskTotal, pInfo->strDiskAvailable, pInfo->strDiskFileType);
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E set_cfg_by_action(INT32 dwChannelID, int actionCode, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_NULL_POINT;
    if (!s_taskManage)
        return NET_E_SET_CFG_FAILED;

    Task::Info_S stInfo;
    stInfo.data = std::string(static_cast<const char *>(lpInBuffer));
    int nRet = s_taskManage->execute(actionCode, stInfo);
    return (nRet == 0) ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
}
static NET_COMMON_ECODE_E cb_get_ntp_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_NULL_POINT;

    std::string outJson;
    if (execute_get_result(AC_GET_TIME_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    std::string strJson = normalize_data_json(outJson);
    if (strJson.empty())
        return NET_E_GET_CFG_FAILED;

    ::System::TimeInfo_S stTimeInfo;
    Convert::to_struct(strJson, stTimeInfo);
    TvSdkConvert::FillSystemNtpInfo(stTimeInfo, *(pNET_SystemNtpInfo_S)lpOutBuffer);
    ((pNET_SystemNtpInfo_S)lpOutBuffer)->uChannel = 0;
    return NET_E_SUCCEED;
}
static NET_COMMON_ECODE_E cb_set_ntp_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_NULL_POINT;
    if (!s_taskManage)
        return NET_E_SET_CFG_FAILED;

    const NET_SystemNtpInfo_S *pIn = (const NET_SystemNtpInfo_S *)lpInBuffer;
    const size_t nDateTimeLength = strnlen(pIn->strDateTime, sizeof(pIn->strDateTime));
    if (nDateTimeLength > 0 &&
        !is_valid_date_time(pIn->strDateTime, pIn->enDateFormat))
    {
        dlog_warn("TVSDK设置NTP参数失败: 手动同步日期时间格式无效");
        return NET_E_INVALID_PARAM;
    }
    /* 设备侧没有独立的计算机时间来源，"与计算机同步"必须由调用方同时给出
     * 手动校时标志和计算机当前时间；缺任一项都只会静默失败，直接返回参数错误。 */
    if (pIn->bIsSyncWithComputer == TRUE &&
        (pIn->bManualSync != TRUE || nDateTimeLength == 0))
    {
        dlog_warn("TVSDK设置NTP参数失败: 与计算机同步缺少手动校时标志或日期时间");
        return NET_E_INVALID_PARAM;
    }
    ::System::TimeInfo_S stTimeInfo;
    TvSdkConvert::ToTimeInfo(*pIn, stTimeInfo);
    if (stTimeInfo.bManualSync)
    {
        /* 手动校时时关闭 NTP，避免校准后的时间立即被自动校时覆盖。 */
        stTimeInfo.bEnableNTPSync = false;
    }

    return tvsdk_set_event_config(AC_SET_TIME_INFO, Convert::to_string(stTimeInfo));
}

/**
 * @brief 处理 NVR 直接下发的系统时间设置请求。
 * @param [in] dwChannelID SDK 通道号，单通道 IPC 当前不使用该参数。
 * @param [in] lpInBuffer 指向 NET_SystemTime_S 的输入缓冲区。
 * @return 设置成功返回 NET_E_SUCCEED，否则返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_system_time(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_NULL_POINT;
    }
    if (!s_taskManage)
    {
        return NET_E_SET_CFG_FAILED;
    }

    const NET_SystemTime_S *pIn = static_cast<const NET_SystemTime_S *>(lpInBuffer);
    if (!is_valid_date_time(pIn->strDateTime,
                            static_cast<INT32>(::System::DateFormat_E::YYYY_MM_DD)))
    {
        return NET_E_INVALID_PARAM;
    }

    ::System::TimeInfo_S stTimeInfo;
    CTimeManage::instance()->get_time_info(stTimeInfo);
    stTimeInfo.enDateFormat = ::System::DateFormat_E::YYYY_MM_DD;
    stTimeInfo.bManualSync = true;
    stTimeInfo.bEnableNTPSync = false;
    stTimeInfo.strDateTime.assign(pIn->strDateTime,
                                  strnlen(pIn->strDateTime, sizeof(pIn->strDateTime)));

    return tvsdk_set_event_config(AC_SET_TIME_INFO, Convert::to_string(stTimeInfo));
}

static NET_COMMON_ECODE_E cb_get_stream_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_VideoEncodeOption_S pOut = (pNET_VideoEncodeOption_S)lpOutBuffer;

    std::string outJson;
    if (execute_get_result(AC_GET_VIDEO_CONFIG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    std::string strJson = normalize_data_json(outJson);
    if (strJson.empty())
        return NET_E_GET_CFG_FAILED;

    std::vector<Video_NS::VideoConfig_S> vecCfg;
    Convert::to_struct(strJson, vecCfg);

    /* 根据调用方传入的码流ID选择主码流或子码流，避免始终返回主码流。 */
    const Video_NS::VideoConfig_S *pSelectedCfg = FindVideoConfigById(vecCfg, pOut->nId);
    if (!pSelectedCfg)
        return NET_E_GET_CFG_FAILED;

    TvSdkConvert::FillVideoEncodeOption(*pSelectedCfg, *pOut);
    return NET_E_SUCCEED;
}
static NET_COMMON_ECODE_E cb_set_stream_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_VideoEncodeOption_S *pIn = (const NET_VideoEncodeOption_S *)lpInBuffer;
    NET_COMMON_ECODE_E nValid = validate_set_stream_cfg(*pIn);
    if (nValid != NET_E_SUCCEED)
        return nValid;

    Video_NS::VideoConfig_S stCfg;
    TvSdkConvert::ToVideoConfig(*pIn, stCfg);

    return tvsdk_set_event_config(AC_SET_VIDEO_CONFIG, Convert::to_string(stCfg));
}
static NET_COMMON_ECODE_E cb_get_osd_cap_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_VideoOsdCfg_S pOut = (pNET_VideoOsdCfg_S)lpOutBuffer;

    std::string outJson;
    if (execute_get_result(AC_GET_OSD_CONFIG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    std::string strJson = normalize_data_json(outJson);
    if (strJson.empty())
        return NET_E_GET_CFG_FAILED;

    Osd::OsdConfig_S stCfg;
    stCfg.clear();
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillOsdConfig(stCfg, *pOut);
    //pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_osd_cap_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_VideoOsdCfg_S *pIn = (const NET_VideoOsdCfg_S *)lpInBuffer;
    Osd::OsdConfig_S stCfg;
    TvSdkConvert::ToOsdConfig(*pIn, stCfg);

    return tvsdk_set_event_config(AC_SET_OSD_CONFIG, Convert::to_string(stCfg));
}
static NET_COMMON_ECODE_E cb_get_image_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_ImageSetting_S pOut = (pNET_ImageSetting_S)lpOutBuffer;
    std::memset(pOut, 0, sizeof(*pOut));

    std::string outJson;
    if (execute_get_result(AC_GET_VIDEO_EFFECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    std::string strJson = normalize_data_json(outJson);
    if (strJson.empty())
        return NET_E_GET_CFG_FAILED;

    ISP::ImageParam_S stCfg;
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillImageSetting(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}
static NET_COMMON_ECODE_E cb_set_image_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_ImageSetting_S *pIn = (const NET_ImageSetting_S *)lpInBuffer;
    /* 契约范围统一为 [0,100]：越界值不再交给 ISP 层静默裁剪，直接返回参数错误。 */
    if (pIn->nBrightness > 100 || pIn->nContrast > 100 ||
        pIn->nSaturation > 100 || pIn->nSharpness > 100)
    {
        dlog_warn("TVSDK设置图像配置失败: 参数越界 brightness[%u] contrast[%u] saturation[%u] sharpness[%u]",
                  pIn->nBrightness, pIn->nContrast, pIn->nSaturation, pIn->nSharpness);
        return NET_E_INVALID_PARAM;
    }
    ISP::ImageParam_S stCfg;
    TvSdkConvert::ToImageParam(*pIn, stCfg);

    return tvsdk_set_event_config(AC_SET_VIDEO_EFFECT_INFO, Convert::to_string(stCfg));
}
static NET_COMMON_ECODE_E cb_get_network_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_NetworkCfgList_S pOut = static_cast<pNET_NetworkCfgList_S>(lpOutBuffer);
    std::memset(pOut, 0, sizeof(*pOut));

    std::string outJson;
    if (execute_get_result(AC_GET_NETWORK_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    /* 获取网络配置时先提取统一响应中的 Data 节点，避免结构体保留默认地址。 */
    const std::string strNetworkJson = normalize_data_json(outJson);
    if (strNetworkJson.empty())
    {
        dlog_error("获取网络配置响应缺少 Data 节点：%s", outJson.c_str());
        return NET_E_GET_CFG_FAILED;
    }

    Network::Info_S stNetInfo{};
    Convert::to_struct(strNetworkJson, stNetInfo);
    pOut->uNetworkCount = 1;
    TvSdkConvert::FillNetworkCfg(stNetInfo, pOut->stNets[0]);
    pOut->stNets[0].uChannel = 0;
    return NET_E_SUCCEED;
}
static NET_COMMON_ECODE_E cb_set_network_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_NetworkCfgList_S *pIn = static_cast<const NET_NetworkCfgList_S *>(lpInBuffer);
    if (pIn->uNetworkCount != 1)
    {
        dlog_error("设置网络配置的网口数量无效：count[%u]，IPC仅支持1个网口",
                   pIn->uNetworkCount);
        return NET_E_INVALID_PARAM;
    }

    Network::Info_S stNetInfo{};
    TvSdkConvert::ToNetworkInfo(pIn->stNets[0], stNetInfo);

    /* 同步等待 IPC 网络设置任务返回；任务框架从 Data 节点取业务参数。 */
    std::string strResultJson;
    if (execute_get_result(AC_SET_NETWORK_INFO,
                           wrap_data_json(Convert::to_string(stNetInfo)),
                           strResultJson) != OK || strResultJson.empty())
    {
        dlog_error("TVSDK网络配置设置任务执行失败：action[%d]", AC_SET_NETWORK_INFO);
        return NET_E_SET_CFG_FAILED;
    }

    int nReturn = ERR;
    if (!Json::get(strResultJson.c_str(), "Return", nReturn))
    {
        dlog_error("TVSDK网络配置设置任务未返回有效业务结果：%s", strResultJson.c_str());
        return NET_E_SET_CFG_FAILED;
    }

    dlog_info("TVSDK网络配置业务返回值：action[%d], ipc_ret[%d]", AC_SET_NETWORK_INFO, nReturn);

    /* OK 表示 IPC 已即时生效，OK_SETNETWORK_AND_REBOOT 表示 IPC 判定需要重启后生效。 */
    if (nReturn != OK && nReturn != IpcRet_E::OK_SETNETWORK_AND_REBOOT)
    {
        dlog_error("TVSDK网络配置设置失败：action[%d], ipc_ret[%d]", AC_SET_NETWORK_INFO, nReturn);
        return NET_E_SET_CFG_FAILED;
    }

    /* 配置已保存，启动延时重启；重启由独立线程执行，不影响本次 SDK 响应返回。 */
    dlog_info("TVSDK网络配置设置成功，准备重启设备：action[%d], ipc_ret[%d]",
              AC_SET_NETWORK_INFO, nReturn);
    if (SystemManage::instance()->system_reboot([](int) {}) != OK)
    {
        dlog_error("TVSDK网络配置重启任务启动失败：action[%d], ipc_ret[%d]",
                   AC_SET_NETWORK_INFO, nReturn);
        return NET_E_SET_CFG_FAILED;
    }

    return NET_E_SUCCEED;
}

int apply_discovery_network(const tagNET_PoeNetworkConfig *pConfig)
{
    if (!pConfig || !s_taskManage)
        return NET_E_INVALID_PARAM;

    if (pConfig->szTargetIP[0] == '\0' || pConfig->szSubnetMask[0] == '\0' ||
        (pConfig->bSetGateway == TRUE && pConfig->szGateway[0] == '\0'))
    {
        dlog_error("组播改网参数无效：目标IP[%s] 子网掩码[%s] 网关[%s]",
                   pConfig->szTargetIP,
                   pConfig->szSubnetMask,
                   pConfig->szGateway);
        return NET_E_INVALID_PARAM;
    }

    std::string outJson;
    if (execute_get_result(AC_GET_NETWORK_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    /* GET 网络配置返回的是统一响应，必须先提取 Data 节点再转换网络结构体。 */
    const std::string strNetworkJson = normalize_data_json(outJson);
    if (strNetworkJson.empty())
    {
        dlog_error("组播改网获取网络配置缺少 Data 节点：%s", outJson.c_str());
        return NET_E_GET_CFG_FAILED;
    }

    Network::Info_S stNetworkInfo{};
    Convert::to_struct(strNetworkJson, stNetworkInfo);
    stNetworkInfo.stIp.bEnableDhcp = (pConfig->bIPv4DHCP == TRUE);
    stNetworkInfo.stIp.ipv4Ip = pConfig->szTargetIP;
    stNetworkInfo.stIp.ipv4Mask = pConfig->szSubnetMask;
    if (pConfig->bSetGateway == TRUE)
        stNetworkInfo.stIp.ipv4Gateway = pConfig->szGateway;

    dlog_info("组播改网准备设置：网卡[%s] IP[%s] 掩码[%s] 网关[%s] DHCP[%d]",
              stNetworkInfo.stIp.netName.c_str(),
              stNetworkInfo.stIp.ipv4Ip.c_str(),
              stNetworkInfo.stIp.ipv4Mask.c_str(),
              stNetworkInfo.stIp.ipv4Gateway.c_str(),
              stNetworkInfo.stIp.bEnableDhcp ? 1 : 0);

    Task::Info_S stInfo;
    /* 任务框架会从 Data 节点提取任务参数，设置网络时必须使用统一包装格式。 */
    stInfo.data = wrap_data_json(Convert::to_string(stNetworkInfo));
    std::string setResult;
    if (execute_get_result(AC_SET_NETWORK_INFO, stInfo.data, setResult) != 0 || setResult.empty())
        return NET_E_SET_CFG_FAILED;

    nRet = -1;
    Json::get(setResult.c_str(), "Return", nRet);
    if (nRet != 0 && nRet != IpcRet_E::OK_SETNETWORK_AND_REBOOT)
        return NET_E_SET_CFG_FAILED;

    /* 网络配置已保存且需要重启时，启动设备延时重启流程。 */
    if (nRet == IpcRet_E::OK_SETNETWORK_AND_REBOOT)
    {
        const int nRebootRet = SystemManage::instance()->system_reboot([](int) {});
        if (nRebootRet != 0)
            return NET_E_SET_CFG_FAILED;
    }

    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_config_wifi_sta(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_WifiStaCfg_S *pIn = (const NET_WifiStaCfg_S *)lpInBuffer;
    Network::WifiStaInfo_S stCfg;
    TvSdkConvert::ToWifiStaInfo(*pIn, stCfg);

    return tvsdk_set_event_config(AC_SET_CONFIG_WIFI_STA, wifi_sta_info_to_json(stCfg));
}

static NET_COMMON_ECODE_E cb_connect_wifi_sta(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_WifiStaConnect_S *pIn = (const NET_WifiStaConnect_S *)lpInBuffer;
    Network::WifiStaConncet_S stCfg;
    TvSdkConvert::ToWifiStaConnect(*pIn, stCfg);

    return tvsdk_set_event_config(AC_CONNECT_WIFI_STA, wifi_sta_connect_to_json(stCfg));
}

static NET_COMMON_ECODE_E cb_disconnect_wifi_sta(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    (void)lpInBuffer;

    return tvsdk_set_event_config(AC_DISCONNECT_WIFI_STA, "{}");
}

static NET_COMMON_ECODE_E cb_get_4g_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_4GInfo_S pOut = (pNET_4GInfo_S)lpOutBuffer;
    std::string outJson;
    if (execute_get_result(AC_GET_4G_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Network::Network_4G_Config_t stCfg;
    std::string dataJson = normalize_data_json(outJson);
    if (dataJson.empty())
        dataJson = outJson;
    (void)parse_4g_from_json(dataJson, stCfg);

    TvSdkConvert::Fill4GInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_4g_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_4GInfo_S *pIn = (const NET_4GInfo_S *)lpInBuffer;
    Network::Network_4G_Config_t stCfg;
    TvSdkConvert::To4GConfig(*pIn, stCfg);

    return tvsdk_set_event_config(AC_SET_4G_INFO, config_4g_to_json(stCfg));
}

static NET_COMMON_ECODE_E cb_set_hotspot_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_HotspotInfo_S *pIn = (const NET_HotspotInfo_S *)lpInBuffer;
    Network::HotspotConfig stCfg;
    TvSdkConvert::ToHotspotConfig(*pIn, stCfg);

    return tvsdk_set_event_config(AC_SET_HOTSPOT_INFO, hotspot_to_json(stCfg));
}

static NET_COMMON_ECODE_E cb_get_preview_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_PreviewInfo_S pOut = (pNET_PreviewInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_PREVIEW_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Preview::PreviewInfo_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillPreviewInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/*
 * 功能：设置预览图像参数，并向 SDK 返回实际业务处理结果。
 * param [in] dwChannelID：通道号，单通道 IPC 不使用。
 * param [in] lpInBuffer：SDK 预览配置。
 * param [out] 无。
 * return：成功、参数无效或配置失败的 SDK 错误码。
 */
static NET_COMMON_ECODE_E cb_set_preview_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_PreviewInfo_S *pIn = static_cast<const NET_PreviewInfo_S *>(lpInBuffer);

    /*
     * 预览图像参数取值范围为 [0,100]。
     * ISP 层对超范围值做静默裁剪，这里前置校验以保证非法参数返回明确错误。
     */
    const NET_PreviewImageParam_S &stImageParam = pIn->stImageParam;
    if (stImageParam.nBrightness < TVSDK_PREVIEW_IMAGE_PARAM_MIN ||
        stImageParam.nBrightness > TVSDK_PREVIEW_IMAGE_PARAM_MAX ||
        stImageParam.nContrast < TVSDK_PREVIEW_IMAGE_PARAM_MIN ||
        stImageParam.nContrast > TVSDK_PREVIEW_IMAGE_PARAM_MAX ||
        stImageParam.nSaturation < TVSDK_PREVIEW_IMAGE_PARAM_MIN ||
        stImageParam.nSaturation > TVSDK_PREVIEW_IMAGE_PARAM_MAX ||
        stImageParam.nSharpness < TVSDK_PREVIEW_IMAGE_PARAM_MIN ||
        stImageParam.nSharpness > TVSDK_PREVIEW_IMAGE_PARAM_MAX)
    {
        dlog_warn("TVSDK 预览图像参数超出范围: brightness[%d] contrast[%d] saturation[%d] sharpness[%d]",
                  stImageParam.nBrightness,
                  stImageParam.nContrast,
                  stImageParam.nSaturation,
                  stImageParam.nSharpness);
        return NET_E_INVALID_PARAM;
    }

    Preview::PreviewInfo_S stCfg = {};
    TvSdkConvert::ToPreviewInfo(*pIn, stCfg);
    const std::string strInJson = wrap_data_json(Convert::to_string(stCfg));
    std::string strResultJson = {};
    if ((execute_get_result(AC_SET_PREVIEW_INFO, strInJson, strResultJson) != 0) || strResultJson.empty())
    {
        return NET_E_SET_CFG_FAILED;
    }

    /* 任务已分发不等于配置生效，必须检查任务返回的业务错误码。 */
    int nResult = -1;
    Json::get(strResultJson.c_str(), "Return", nResult);
    if (nResult == ERR_WEB_PARAM)
    {
        return NET_E_INVALID_PARAM;
    }
    return (nResult == 0) ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
}

static NET_COMMON_ECODE_E cb_get_privacy_mask_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_PrivacyMaskCfg_S pOut = (pNET_PrivacyMaskCfg_S)lpOutBuffer;

    std::string outJson;
    if (execute_get_result(AC_GET_SHELTER_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    std::string strJson = normalize_data_json(outJson);
    if (strJson.empty())
        return NET_E_GET_CFG_FAILED;

    Osd::CoverConfig_S stCfg;
    stCfg.clear();
    stCfg.vecCoverAttr.clear();
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillPrivacyMaskCfg(stCfg, COsdConfigure::instance()->get_cover_max_area_count(), *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}
static NET_COMMON_ECODE_E cb_set_privacy_mask_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_PrivacyMaskCfg_S *pIn = (const NET_PrivacyMaskCfg_S *)lpInBuffer;
    Osd::CoverConfig_S stCfg;
    const size_t maxAreaCount = COsdConfigure::instance()->get_cover_max_area_count();
    if (!TvSdkConvert::ToPrivacyMaskCfg(*pIn, maxAreaCount, stCfg))
    {
        dlog_warn("TVSDK隐私遮盖区域数非法, request:%d, max:%zu", pIn->uAreaCount, maxAreaCount);
        return NET_E_INVALID_PARAM;
    }

    return tvsdk_set_event_config(AC_SET_SHELTER_INFO, Convert::to_string(stCfg));
}
static NET_COMMON_ECODE_E cb_get_tamper_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_TamperAlarmInfo_S pOut = (pNET_TamperAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AG_GET_HIDE_ALARM_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::HideAlarm_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillTamperAlarmInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}
static NET_COMMON_ECODE_E cb_set_tamper_alarm(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_TamperAlarmInfo_S *pIn = static_cast<const NET_TamperAlarmInfo_S *>(lpInBuffer);

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置也不下发算法。
     * 灵敏度按低/中/高三档（0/1/2）对外，IPC 侧 3 为最高档、0 为关闭档不使用。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->uSensitivity < 0 || pIn->uSensitivity > 2 ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 遮挡报警参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), static_cast<int>(pIn->uSensitivity));
        return NET_E_INVALID_PARAM;
    }

    Alarm::HideAlarm_S stCfg;
    TvSdkConvert::ToHideAlarm(*pIn, stCfg);

    /* 解析任务 Return：参数类错误映射为 NET_E_INVALID_PARAM，其它失败映射为设置失败。 */
    return tvsdk_set_event_config(AG_SET_HIDE_ALARM_INFO, Convert::to_string(stCfg));
}

static NET_COMMON_ECODE_E cb_get_motion_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_MotionAlarmInfo_S pOut = (pNET_MotionAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_MOTION_DETECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::MotionDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);

    // 使用全局中间变量填充 TVSDK 结构体，再 memcpy 到 SDK 缓冲区
    std::memset(&g_tvMotionAlarmInfo, 0, sizeof(g_tvMotionAlarmInfo));
    TvSdkConvert::FillMotionAlarmInfo(stCfg, g_tvMotionAlarmInfo);
    g_tvMotionAlarmInfo.uChannel = 0;
    std::memcpy(pOut, &g_tvMotionAlarmInfo, sizeof(g_tvMotionAlarmInfo));
    return NET_E_SUCCEED;
}
static NET_COMMON_ECODE_E cb_set_motion_alarm(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_MotionAlarmInfo_S *pIn = static_cast<const NET_MotionAlarmInfo_S *>(lpInBuffer);

    /* 专家模式区域数量在回调入口校验，超出 IPC 设备能力时不下发业务层。 */
    if (pIn->stExpertMode.uRegionCount < 0 || pIn->stExpertMode.uRegionCount > MOTION_EXPERT_AREA_MAX)
    {
        dlog_warn("TVSDK 移动侦测专家模式区域数量非法: count[%d] max[%d]",
                  pIn->stExpertMode.uRegionCount, MOTION_EXPERT_AREA_MAX);
        return NET_E_INVALID_PARAM;
    }

    /*
     * 先读取当前配置再覆盖 TVSDK 可表达字段：
     * TVSDK 结构体无法表达 tradition 联动（声音、闪光灯、上传中心等），
     * 直接新建配置会把这些字段重置为默认值。
     */
    Alarm::MotionDetection_S stCfg;
    std::string strCurrentJson;
    if (!execute_get_success_data(AC_GET_MOTION_DETECT_INFO, "{}", strCurrentJson))
    {
        dlog_error("TVSDK 移动侦测设置前读取当前配置失败");
        return NET_E_GET_CFG_FAILED;
    }
    Convert::to_struct(strCurrentJson, stCfg);

    TvSdkConvert::ToMotionDetection(*pIn, stCfg);

    /* 复用事件配置设置路径，返回真实业务结果而不是任务入队结果。 */
    return tvsdk_set_event_config(AC_SET_MOTION_DETECT_INFO, Convert::to_string(stCfg));

}

static NET_COMMON_ECODE_E cb_get_cross_line_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_CrossLineAlarmInfo_S pOut = (pNET_CrossLineAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_LINE_CROSSING_DETECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::BoundaryDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillCrossLineAlarmInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}
/**
 * @brief 保存越界侦测配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_CrossLineAlarmInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_cross_line_alarm(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_CrossLineAlarmInfo_S *pConfig = static_cast<const NET_CrossLineAlarmInfo_S *>(pInBuffer);
    NET_CrossLineAlarmInfo_S stNormalized = *pConfig;
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_LINE_CROSSING_DETECT_INFO, cb_get_cross_line_alarm);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::BoundaryDetection_S stConfig = {};
    TvSdkConvert::ToBoundaryDetection(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_LINE_CROSSING_DETECT_INFO, Convert::to_string(stConfig));
}
static NET_COMMON_ECODE_E cb_get_intrusion_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_IntrusionAlarmInfo_S pOut = (pNET_IntrusionAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_REGIONAL_INTRUSION_DETECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::FieldDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillIntrusionAlarmInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}
/**
 * @brief 保存区域入侵配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_IntrusionAlarmInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_intrusion_alarm(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_IntrusionAlarmInfo_S *pConfig = static_cast<const NET_IntrusionAlarmInfo_S *>(pInBuffer);
    NET_IntrusionAlarmInfo_S stNormalized = *pConfig;
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_REGIONAL_INTRUSION_DETECT_INFO, cb_get_intrusion_alarm);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::FieldDetection_S stConfig = {};
    TvSdkConvert::ToFieldDetection(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_REGIONAL_INTRUSION_DETECT_INFO, Convert::to_string(stConfig));
}
/*-----------------------------------获取/设置徘徊侦测-------------------------------------*/
static NET_COMMON_ECODE_E cb_get_loitering_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_LoiteringAlarmInfo_S pOut = (pNET_LoiteringAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_LOITERING_DETECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::LoiteringDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillLoiteringAlarmInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}
/**
 * @brief 保存徘徊侦测配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_LoiteringAlarmInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_loitering_alarm(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_LoiteringAlarmInfo_S *pConfig = static_cast<const NET_LoiteringAlarmInfo_S *>(pInBuffer);
    NET_LoiteringAlarmInfo_S stNormalized = *pConfig;

    /*
     * 数值字段在规则回退之前校验：开关、规则数量、布防时间、联动数量。
     * 越界直接返回参数错误，避免被回退逻辑替换为旧值后仍返回成功。
     */
    if ((stNormalized.bEnable != 0 && stNormalized.bEnable != 1) ||
        stNormalized.uRuleCount < 0 || stNormalized.uRuleCount > TVSDK_IPC_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(stNormalized.stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(stNormalized.stLinkageList))
    {
        dlog_warn("TVSDK 徘徊侦测参数非法: enable[%d] ruleCount[%d]",
                  static_cast<int>(stNormalized.bEnable), stNormalized.uRuleCount);
        return NET_E_INVALID_PARAM;
    }

    /* 逐条校验灵敏度、时间阈值、点数与坐标；空区域与未配置区域不在此拦截，保持既有兼容语义。 */
    for (INT32 nIndex = 0; nIndex < stNormalized.uRuleCount; ++nIndex)
    {
        const NET_LoiteringRule_S &stRule = stNormalized.stRule[nIndex];
        const INT32 nPointCapacity = static_cast<INT32>(sizeof(stRule.afPointX) / sizeof(stRule.afPointX[0]));
        if (stRule.uPointCount < 0 || stRule.uPointCount > nPointCapacity ||
            stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_LOITERING_DETECT_INFO) ||
            stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_LOITERING_DETECT_INFO) ||
            stRule.nTimeThreshold < tvsdk_rule_min_time(AC_SET_LOITERING_DETECT_INFO) ||
            stRule.nTimeThreshold > tvsdk_rule_max_time(AC_SET_LOITERING_DETECT_INFO))
        {
            dlog_warn("TVSDK 徘徊侦测规则[%d]参数非法: pointCount[%d] sensitivity[%d] timeThreshold[%d]",
                      nIndex, stRule.uPointCount, stRule.nSensitivity, stRule.nTimeThreshold);
            return NET_E_INVALID_PARAM;
        }
        for (INT32 nPoint = 0; nPoint < stRule.uPointCount; ++nPoint)
        {
            if (!std::isfinite(stRule.afPointX[nPoint]) || !std::isfinite(stRule.afPointY[nPoint]))
            {
                dlog_warn("TVSDK 徘徊侦测规则[%d]坐标非有限值", nIndex);
                return NET_E_INVALID_PARAM;
            }
        }
    }
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_LOITERING_DETECT_INFO, cb_get_loitering_alarm);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::LoiteringDetection_S stConfig = {};
    TvSdkConvert::ToLoiteringDetection(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_LOITERING_DETECT_INFO, Convert::to_string(stConfig));
}

/* ---------- Get/SetSceneChangeAlarm：AC_GET/SET_SCENE_CHANGE_DETECT_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_scene_change_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_SceneChangeAlarmInfo_S pOut = (pNET_SceneChangeAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_SCENE_CHANGE_DETECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::SceneChange_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillSceneChangeAlarmInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_scene_change_alarm(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_SceneChangeAlarmInfo_S *pIn = static_cast<const NET_SceneChangeAlarmInfo_S *>(lpInBuffer);

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置也不刷新事件总览。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < 1 || pIn->nSensitivity > 100 ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 场景变更侦测参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::SceneChange_S stCfg;
    TvSdkConvert::ToSceneChange(*pIn, stCfg);

    /* 解析任务 Return：参数类错误映射为 NET_E_INVALID_PARAM，其它失败映射为设置失败。 */
    return tvsdk_set_event_config(AC_SET_SCENE_CHANGE_DETECT_INFO, Convert::to_string(stCfg));
}

/* ---------- Get/SetCrowdGatheringAlarm：AC_GET/SET_CROWD_GATHERING_DETECT_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_crowd_gathering_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_CrowdGatheringAlarmInfo_S pOut = (pNET_CrowdGatheringAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    // 添加日志1：检查 execute_get_result 返回
    int nExecResult = execute_get_result(AC_GET_CROWD_GATHERING_DETECT_INFO, "{}", outJson);
    dlog_info("DEBUG: execute_get_result={%d}, outJson.size()={%d}", nExecResult, outJson.size());

    if (nExecResult != 0 || outJson.empty())
    {
        dlog_error("DEBUG: execute_get_result failed, outJson={%s}", outJson.c_str());
        return NET_E_GET_CFG_FAILED;
    }

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::CrowdGathering_S stCfg;
    strJson = normalize_data_json(outJson);
    // 添加日志2：检查 normalize 后的 JSON
    dlog_info("DEBUG: normalize后的JSON={%s}", strJson.c_str());

    Convert::to_struct(strJson, stCfg);
    dlog_info("DEBUG: stCfg address=%p, bEnable=%d, aRule.size()=%zu",
      (void*)&stCfg, stCfg.bEnable, stCfg.aRule.size());

    // 添加日志3：检查转换后的结构体
    dlog_info("DEBUG: stCfg.bEnable={%d}, stCfg.aRule.size()={%d}", stCfg.bEnable, stCfg.aRule.size());

    // 添加日志4：检查每个规则的详细内容
    for (size_t i = 0; i < stCfg.aRule.size(); ++i) {
        dlog_info("DEBUG: Rule[{%d}]: ObjectOccup={%d}, Region.PointNum={%d}",
            i, stCfg.aRule[i].nObjectOccup, stCfg.aRule[i].stRegion.nPointNum);
    }

    TvSdkConvert::FillCrowdGatheringAlarmInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    dlog_info("DEBUG: pOut address=%p, dwRuleCount=%u", (void*)pOut, pOut->uRuleCount);
    dlog_info("DEBUG: pOut->uRuleCount={%d}", pOut->uRuleCount);

    return NET_E_SUCCEED;
}

/**
 * @brief 保存人员聚集配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_CrowdGatheringAlarmInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_crowd_gathering_alarm(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_CrowdGatheringAlarmInfo_S *pConfig = static_cast<const NET_CrowdGatheringAlarmInfo_S *>(pInBuffer);
    NET_CrowdGatheringAlarmInfo_S stNormalized = *pConfig;

    /*
     * 数值字段在规则回退之前校验：开关、规则数量、布防时间、联动数量。
     * 越界直接返回参数错误，避免被回退逻辑替换为旧值后仍返回成功。
     */
    if ((stNormalized.bEnable != 0 && stNormalized.bEnable != 1) ||
        stNormalized.uRuleCount < 0 || stNormalized.uRuleCount > TVSDK_IPC_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(stNormalized.stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(stNormalized.stLinkageList))
    {
        dlog_warn("TVSDK 人员聚集侦测参数非法: enable[%d] ruleCount[%d]",
                  static_cast<int>(stNormalized.bEnable), stNormalized.uRuleCount);
        return NET_E_INVALID_PARAM;
    }

    /* 逐条校验人体面积占比、点数与坐标；空区域与未配置区域不在此拦截，保持既有兼容语义。 */
    for (INT32 nIndex = 0; nIndex < stNormalized.uRuleCount; ++nIndex)
    {
        const NET_CrowdGatheringRule_S &stRule = stNormalized.astRule[nIndex];
        const INT32 nPointCapacity = static_cast<INT32>(sizeof(stRule.afPointX) / sizeof(stRule.afPointX[0]));
        if (stRule.uPointCount < 0 || stRule.uPointCount > nPointCapacity ||
            stRule.nObjectOccup < 1 || stRule.nObjectOccup > 100)
        {
            dlog_warn("TVSDK 人员聚集侦测规则[%d]参数非法: pointCount[%d] objectOccup[%d]",
                      nIndex, stRule.uPointCount, stRule.nObjectOccup);
            return NET_E_INVALID_PARAM;
        }
        for (INT32 nPoint = 0; nPoint < stRule.uPointCount; ++nPoint)
        {
            if (!std::isfinite(stRule.afPointX[nPoint]) || !std::isfinite(stRule.afPointY[nPoint]))
            {
                dlog_warn("TVSDK 人员聚集侦测规则[%d]坐标非有限值", nIndex);
                return NET_E_INVALID_PARAM;
            }
        }
    }

    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_CROWD_GATHERING_DETECT_INFO, cb_get_crowd_gathering_alarm);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::CrowdGathering_S stConfig = {};
    TvSdkConvert::ToCrowdGathering(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_CROWD_GATHERING_DETECT_INFO, Convert::to_string(stConfig));
}
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
static NET_COMMON_ECODE_E cb_get_smoke_fire_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_SmokeFireCfg_S pOut = (pNET_SmokeFireCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_SMOKE_FIRE_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::SmokeFireDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillSmokeFireCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_smoke_fire_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_SmokeFireCfg_S *pIn = (const NET_SmokeFireCfg_S *)lpInBuffer;

    Alarm::SmokeFireDetection_S stCfg;
    TvSdkConvert::ToSmokeFire(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_SMOKE_FIRE_CFG, inJson);
}
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
/* ---------- Get/SetGarbageExposureCfg：AC_GET/SET_GARBAGE_EXPOSURE_DETECT_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_garbage_exposure_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_GarbageExposureCfg_S pOut = (pNET_GarbageExposureCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_GARBAGE_EXPOSURE_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;


    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::GarbageExposureDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillGarbageExposureCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_garbage_exposure_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_GarbageExposureCfg_S *pIn = static_cast<const NET_GarbageExposureCfg_S *>(lpInBuffer);

    /*
     * 开关、灵敏度、区域、布防时间与联动在转换前校验，非法参数不写配置也不刷新事件总览。
     * 区域未配置（点数为 0）时沿用既有兼容语义，配置了区域则按多边形口径校验点数与坐标。
     */
    const bool bRegionValid = (pIn->stRule.uPointCount == 0) || tvsdk_valid_polygon(pIn->stRule);
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < 1 || pIn->stRule.nSensitivity > 100 ||
        !bRegionValid ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 垃圾暴露检测参数非法: enable[%d] sensitivity[%d] pointCount[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity, pIn->stRule.uPointCount);
        return NET_E_INVALID_PARAM;
    }

    Alarm::GarbageExposureDetection_S stCfg;
    TvSdkConvert::ToGarbageExposure(*pIn, stCfg);

    /* 解析任务 Return：参数类错误映射为 NET_E_INVALID_PARAM，其它失败映射为设置失败。 */
    return tvsdk_set_event_config(AC_SET_GARBAGE_EXPOSURE_CFG, Convert::to_string(stCfg));
}
/* ---------- Get/SetGarbageOverflowCfg：AC_GET/SET_GARBAGE_OVERFLOW_DETECT_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_garbage_overflow_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_GarbageOverflowCfg_S pOut = (pNET_GarbageOverflowCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_GARBAGE_OVERFLOW_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::GarbageOverflowDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillGarbageOverflowCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_garbage_overflow_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_GarbageOverflowCfg_S *pIn = (const NET_GarbageOverflowCfg_S *)lpInBuffer;

    Alarm::GarbageOverflowDetection_S stCfg;
    TvSdkConvert::ToGarbageOverflow(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_GARBAGE_OVERFLOW_CFG, inJson);
}
#endif

#ifdef SCENE_INTELLIGENCE
static NET_COMMON_ECODE_E cb_get_manhole_cover_abnormal_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_ManholeCoverAbnormalCfg_S pOut = (pNET_ManholeCoverAbnormalCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_MANHOLE_COVER_ABNORMAL_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::ManholeCoverAbnormalDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillManholeCoverAbnormalCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_manhole_cover_abnormal_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_ManholeCoverAbnormalCfg_S *pIn = static_cast<const NET_ManholeCoverAbnormalCfg_S *>(lpInBuffer);

    /*
     * 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置也不刷新事件总览。
     * IPC 业务不处理该事件的区域字段，因此此处不对区域做校验。
     */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < 1 || pIn->stRule.nSensitivity > 100 ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 井盖异常检测参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::ManholeCoverAbnormalDetection_S stCfg;
    TvSdkConvert::ToManholeCoverAbnormal(*pIn, stCfg);

    /* 解析任务 Return：参数类错误映射为 NET_E_INVALID_PARAM，其它失败映射为设置失败。 */
    return tvsdk_set_event_config(AC_SET_MANHOLE_COVER_ABNORMAL_CFG, Convert::to_string(stCfg));
}

static NET_COMMON_ECODE_E cb_get_sleep_on_duty_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_SleepOnDutyCfg_S pOut = (pNET_SleepOnDutyCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_SLEEP_ON_DUTY_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::SleepOnDutyDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillSleepOnDutyCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_sleep_on_duty_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_SleepOnDutyCfg_S *pIn = (const NET_SleepOnDutyCfg_S *)lpInBuffer;

    Alarm::SleepOnDutyDetection_S stCfg;
    TvSdkConvert::ToSleepOnDuty(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_SLEEP_ON_DUTY_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_electric_vehicle_in_elevator_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_ElectricVehicleInElevatorCfg_S pOut = (pNET_ElectricVehicleInElevatorCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_ELECTRIC_VEHICLE_IN_ELEVATOR_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::ElectricScooterDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillElectricVehicleInElevatorCfg(stCfg, *pOut);
    tvsdk_fill_elevator_sdk_fields(*pOut);
    /* IPC 为单通道设备，通道号固定填 0，与其它事件回调保持一致。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_electric_vehicle_in_elevator_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_ElectricVehicleInElevatorCfg_S *pIn = static_cast<const NET_ElectricVehicleInElevatorCfg_S *>(lpInBuffer);

    /*
     * 开关、灵敏度、时间阈值、区域点数与坐标、布防时间、联动数量在转换前校验。
     * 区域未配置时允许点数为 0；配置了区域则必须为 4 个点且坐标在 0~8192 之间。
     */
    const bool bRegionValid =
        (pIn->uPointCount == 0) ||
        (pIn->uPointCount == TVSDK_ELEVATOR_REGION_POINT_NUM &&
         tvsdk_valid_elevator_region_points(pIn->uPointCount, pIn->afPointX, pIn->afPointY));
    if (dwChannelID < 0 ||
        (pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < 1 || pIn->stRule.nSensitivity > 100 ||
        pIn->nTimeThreshold < 0 || pIn->nTimeThreshold > 10 ||
        pIn->uPointCount > NET_AI_SIMPLE_REGION_POINT_MAX_NUM ||
        !bRegionValid ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 电瓶车进电梯参数非法: enable[%d] sensitivity[%d] timeThreshold[%d] pointCount[%u]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity, pIn->nTimeThreshold, pIn->uPointCount);
        return NET_E_INVALID_PARAM;
    }

    Alarm::ElectricScooterDetection_S stCfg;
    TvSdkConvert::ToElectricVehicleInElevator(*pIn, stCfg);
    const NET_COMMON_ECODE_E enResult =
        tvsdk_set_event_config(AC_SET_ELECTRIC_VEHICLE_IN_ELEVATOR_CFG, Convert::to_string(stCfg));
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    return tvsdk_save_elevator_sdk_fields(*pIn) ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
}

static NET_COMMON_ECODE_E cb_get_person_fall_down_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_PersonFallDownCfg_S pOut = (pNET_PersonFallDownCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_PERSON_FALL_DOWN_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::PersonFallDownDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillPersonFallDownCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_person_fall_down_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_PersonFallDownCfg_S *pIn = (const NET_PersonFallDownCfg_S *)lpInBuffer;

    Alarm::PersonFallDownDetection_S stCfg;
    TvSdkConvert::ToPersonFallDown(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_PERSON_FALL_DOWN_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_construction_occupy_road_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_ConstructionOccupyRoadCfg_S pOut = (pNET_ConstructionOccupyRoadCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_CONSTRUCTION_OCCUPY_ROAD_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::ConstructionEncroachmentRoadDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillConstructionOccupyRoadCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_construction_occupy_road_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_ConstructionOccupyRoadCfg_S *pIn = (const NET_ConstructionOccupyRoadCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_CONSTRUCTION_OCCUPY_ROAD_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_CONSTRUCTION_OCCUPY_ROAD_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 施工占道识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::ConstructionEncroachmentRoadDetection_S stCfg;
    TvSdkConvert::ToConstructionOccupyRoad(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_CONSTRUCTION_OCCUPY_ROAD_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_congestion_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_CongestionCfg_S pOut = (pNET_CongestionCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_CONGESTION_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::CongestionDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillCongestionCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_congestion_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_CongestionCfg_S *pIn = (const NET_CongestionCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_CONGESTION_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_CONGESTION_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 拥堵识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::CongestionDetection_S stCfg;
    TvSdkConvert::ToCongestion(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_CONGESTION_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_license_plate_recognition_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_LicensePlateRecognitionCfg_S pOut = (pNET_LicensePlateRecognitionCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_LICENSE_PLATE_RECOGNITION_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::LicensePlateCognitionDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillLicensePlateRecognitionCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_license_plate_recognition_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_LicensePlateRecognitionCfg_S *pIn = (const NET_LicensePlateRecognitionCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_LICENSE_PLATE_RECOGNITION_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_LICENSE_PLATE_RECOGNITION_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 车牌识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::LicensePlateCognitionDetection_S stCfg;
    TvSdkConvert::ToLicensePlateRecognition(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_LICENSE_PLATE_RECOGNITION_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_high_altitude_seatbelt_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_HighAltitudeSeatbeltCfg_S pOut = (pNET_HighAltitudeSeatbeltCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_HIGH_ALTITUDE_SEATBELT_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::HighAltitudeSeatbeltDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillHighAltitudeSeatbeltCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_high_altitude_seatbelt_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_HighAltitudeSeatbeltCfg_S *pIn = (const NET_HighAltitudeSeatbeltCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_HIGH_ALTITUDE_SEATBELT_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_HIGH_ALTITUDE_SEATBELT_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 高空安全带识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::HighAltitudeSeatbeltDetection_S stCfg;
    TvSdkConvert::ToHighAltitudeSeatbelt(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_HIGH_ALTITUDE_SEATBELT_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_safety_helmet_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_SafetyHelmetCfg_S pOut = (pNET_SafetyHelmetCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_SAFETY_HELMET_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::SafetyHelmetDection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillSafetyHelmetCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_safety_helmet_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_SafetyHelmetCfg_S *pIn = (const NET_SafetyHelmetCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_SAFETY_HELMET_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_SAFETY_HELMET_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 安全帽识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::SafetyHelmetDection_S stCfg;
    TvSdkConvert::ToSafetyHelmet(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_SAFETY_HELMET_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_person_fall_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_PersonFallCfg_S pOut = (pNET_PersonFallCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_PERSON_FALL_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::TripDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillPersonFallCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_person_fall_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_PersonFallCfg_S *pIn = (const NET_PersonFallCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_PERSON_FALL_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_PERSON_FALL_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 摔倒识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::TripDetection_S stCfg;
    TvSdkConvert::ToPersonFall(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_PERSON_FALL_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_phone_usage_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_PhoneUsageCfg_S pOut = (pNET_PhoneUsageCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_PHONE_USAGE_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::PhoneUsageDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillPhoneUsageCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_phone_usage_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_PhoneUsageCfg_S *pIn = (const NET_PhoneUsageCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_PHONE_USAGE_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_PHONE_USAGE_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 玩手机识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::PhoneUsageDetection_S stCfg;
    TvSdkConvert::ToPhoneUsage(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_PHONE_USAGE_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_smoking_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_SmokingCfg_S pOut = (pNET_SmokingCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_SMOKING_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::SmokingDection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillSmokingCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_smoking_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_SmokingCfg_S *pIn = (const NET_SmokingCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_SMOKING_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_SMOKING_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 抽烟识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::SmokingDection_S stCfg;
    TvSdkConvert::ToSmoking(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_SMOKING_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_open_flame_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_OpenFlameCfg_S pOut = (pNET_OpenFlameCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_OPEN_FLAME_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::OpenFlameDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillOpenFlameCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_open_flame_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_OpenFlameCfg_S *pIn = (const NET_OpenFlameCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_OPEN_FLAME_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_OPEN_FLAME_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 明火识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::OpenFlameDetection_S stCfg;
    TvSdkConvert::ToOpenFlame(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_OPEN_FLAME_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_bare_soil_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_BareSoilCfg_S pOut = (pNET_BareSoilCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_BARE_SOIL_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::BareSoiletDection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillBareSoilCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_bare_soil_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_BareSoilCfg_S *pIn = (const NET_BareSoilCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_BARE_SOIL_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_BARE_SOIL_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 黄土裸露识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::BareSoiletDection_S stCfg;
    TvSdkConvert::ToBareSoil(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_BARE_SOIL_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_hole_protection_bar_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_HoleProtectionBarCfg_S pOut = (pNET_HoleProtectionBarCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_HOLE_PROTECTION_BAR_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::HoleProtectionBarDection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillHoleProtectionBarCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_hole_protection_bar_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_HoleProtectionBarCfg_S *pIn = (const NET_HoleProtectionBarCfg_S *)lpInBuffer;

    Alarm::HoleProtectionBarDection_S stCfg;
    TvSdkConvert::ToHoleProtectionBar(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_HOLE_PROTECTION_BAR_CFG, inJson);
}

static NET_COMMON_ECODE_E cb_get_reflective_clothing_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_ReflectiveClothingCfg_S pOut = (pNET_ReflectiveClothingCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_REFLECTIVE_CLOTHING_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::ReflectiveClothingDection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillReflectiveClothingCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_reflective_clothing_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_ReflectiveClothingCfg_S *pIn = (const NET_ReflectiveClothingCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_REFLECTIVE_CLOTHING_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_REFLECTIVE_CLOTHING_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 反光衣识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::ReflectiveClothingDection_S stCfg;
    TvSdkConvert::ToReflectiveClothing(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_REFLECTIVE_CLOTHING_CFG, inJson);
}
#endif

static NET_COMMON_ECODE_E cb_get_pet_recognition_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_PetRecognitionInfo_S pOut = (pNET_PetRecognitionInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_PET_RECOGNITION_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::PetRecognition_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillPetRecognitionInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_pet_recognition_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_PetRecognitionInfo_S *pIn = (const NET_PetRecognitionInfo_S *)lpInBuffer;

    if (pIn->nSensitivity < 1 || pIn->nSensitivity > 100)
    {
        return NET_E_INVALID_PARAM;
    }

    Alarm::PetRecognition_S stCfg;
    TvSdkConvert::ToPetRecognition(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_PET_RECOGNITION_INFO, inJson);
}

#if CAP_SCENE_INDUSTRIAL_PARK_EXHIBITION || CAP_SCENE_SMART_WAREHOUSING
/**
 * @brief 读取破损检测配置并转换为 SDK 结构。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [out] lpOutBuffer 指向 NET_DamageDetectCfg_S 的输出缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数或读取失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_damage_detect_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_DamageDetectCfg_S pOut = (pNET_DamageDetectCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_DAMAGE_DETECT_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::DamageDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillDamageDetectCfg(stCfg, *pOut);
    /* IPC 为单通道设备，通道号固定填 0，与其它事件回调保持一致。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 校验并保存破损检测配置。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [in] lpInBuffer 指向 NET_DamageDetectCfg_S 的配置缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数非法返回 NET_E_INVALID_PARAM，保存失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_damage_detect_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_DamageDetectCfg_S *pIn = (const NET_DamageDetectCfg_S *)lpInBuffer;

    /* 开关、灵敏度、区域、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < tvsdk_rule_min_sens(AC_SET_DAMAGE_DETECT_CFG) ||
        pIn->nSensitivity > tvsdk_rule_max_sens(AC_SET_DAMAGE_DETECT_CFG) ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 破损检测参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::DamageDetection_S stCfg;
    TvSdkConvert::ToDamageDetect(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_DAMAGE_DETECT_CFG, inJson);
}
#endif

#if CAP_SCENE_INDUSTRIAL_PARK_EXHIBITION
/**
 * @brief 读取分类包裹分区管理配置并转换为 SDK 结构。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [out] lpOutBuffer 指向 NET_PackageZoneCfg_S 的输出缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数或读取失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_package_zone_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_PackageZoneCfg_S pOut = (pNET_PackageZoneCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_PACKAGE_ZONE_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::PackageZoneDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillPackageZoneCfg(stCfg, *pOut);
    /* IPC 为单通道设备，通道号固定填 0，与其它事件回调保持一致。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 校验并保存分类包裹分区管理配置。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [in] lpInBuffer 指向 NET_PackageZoneCfg_S 的配置缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数非法返回 NET_E_INVALID_PARAM，保存失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_package_zone_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_PackageZoneCfg_S *pIn = (const NET_PackageZoneCfg_S *)lpInBuffer;

    /* 开关、灵敏度、区域、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < tvsdk_rule_min_sens(AC_SET_PACKAGE_ZONE_CFG) ||
        pIn->nSensitivity > tvsdk_rule_max_sens(AC_SET_PACKAGE_ZONE_CFG) ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 分类包裹分区管理参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::PackageZoneDetection_S stCfg;
    TvSdkConvert::ToPackageZone(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_PACKAGE_ZONE_CFG, inJson);
}
#endif

#if CAP_SCENE_SMART_WAREHOUSING
/**
 * @brief 读取库位货物检测配置并转换为 SDK 结构。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [out] lpOutBuffer 指向 NET_StorageSlotGoodsCfg_S 的输出缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数或读取失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_storage_slot_goods_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_StorageSlotGoodsCfg_S pOut = (pNET_StorageSlotGoodsCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_STORAGE_SLOT_GOODS_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::StorageSlotGoodsDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillStorageSlotGoodsCfg(stCfg, *pOut);
    /* IPC 为单通道设备，通道号固定填 0，与其它事件回调保持一致。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 校验并保存库位货物检测配置。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [in] lpInBuffer 指向 NET_StorageSlotGoodsCfg_S 的配置缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数非法返回 NET_E_INVALID_PARAM，保存失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_storage_slot_goods_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_StorageSlotGoodsCfg_S *pIn = (const NET_StorageSlotGoodsCfg_S *)lpInBuffer;

    /* 开关、灵敏度、区域、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < tvsdk_rule_min_sens(AC_SET_STORAGE_SLOT_GOODS_CFG) ||
        pIn->nSensitivity > tvsdk_rule_max_sens(AC_SET_STORAGE_SLOT_GOODS_CFG) ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 库位货物检测参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::StorageSlotGoodsDetection_S stCfg;
    TvSdkConvert::ToStorageSlotGoods(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_STORAGE_SLOT_GOODS_CFG, inJson);
}

/**
 * @brief 读取空托盘识别配置并转换为 SDK 结构。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [out] lpOutBuffer 指向 NET_EmptyPalletCfg_S 的输出缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数或读取失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_empty_pallet_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_EmptyPalletCfg_S pOut = (pNET_EmptyPalletCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_EMPTY_PALLET_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::EmptyPalletDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillEmptyPalletCfg(stCfg, *pOut);
    /* IPC 为单通道设备，通道号固定填 0，与其它事件回调保持一致。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 校验并保存空托盘识别配置。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [in] lpInBuffer 指向 NET_EmptyPalletCfg_S 的配置缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数非法返回 NET_E_INVALID_PARAM，保存失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_empty_pallet_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_EmptyPalletCfg_S *pIn = (const NET_EmptyPalletCfg_S *)lpInBuffer;

    /* 开关、灵敏度、区域、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < tvsdk_rule_min_sens(AC_SET_EMPTY_PALLET_CFG) ||
        pIn->nSensitivity > tvsdk_rule_max_sens(AC_SET_EMPTY_PALLET_CFG) ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 空托盘识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::EmptyPalletDetection_S stCfg;
    TvSdkConvert::ToEmptyPallet(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_EMPTY_PALLET_CFG, inJson);
}

/**
 * @brief 读取工服识别配置并转换为 SDK 结构。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [out] lpOutBuffer 指向 NET_WorkUniformCfg_S 的输出缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数或读取失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_work_uniform_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_WorkUniformCfg_S pOut = (pNET_WorkUniformCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_WORK_UNIFORM_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::WorkUniformDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillWorkUniformCfg(stCfg, *pOut);
    /* IPC 为单通道设备，通道号固定填 0，与其它事件回调保持一致。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 校验并保存工服识别配置。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [in] lpInBuffer 指向 NET_WorkUniformCfg_S 的配置缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数非法返回 NET_E_INVALID_PARAM，保存失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_work_uniform_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_WorkUniformCfg_S *pIn = (const NET_WorkUniformCfg_S *)lpInBuffer;

    /* 开关、灵敏度、区域、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < tvsdk_rule_min_sens(AC_SET_WORK_UNIFORM_CFG) ||
        pIn->nSensitivity > tvsdk_rule_max_sens(AC_SET_WORK_UNIFORM_CFG) ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 工服识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::WorkUniformDetection_S stCfg;
    TvSdkConvert::ToWorkUniform(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_WORK_UNIFORM_CFG, inJson);
}
#endif

#if CAP_SCENE_SMART_RETAIL
/**
 * @brief 读取客流热力统计配置并转换为 SDK 结构。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [out] lpOutBuffer 指向 NET_FlowHeatStatisticsCfg_S 的输出缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数或读取失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_flow_heat_statistics_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_FlowHeatStatisticsCfg_S pOut = (pNET_FlowHeatStatisticsCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_FLOW_HEAT_STATISTICS_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::FlowHeatStatisticsDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillFlowHeatStatisticsCfg(stCfg, *pOut);
    /* IPC 为单通道设备，通道号固定填 0，与其它事件回调保持一致。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 校验并保存客流热力统计配置。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [in] lpInBuffer 指向 NET_FlowHeatStatisticsCfg_S 的配置缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数非法返回 NET_E_INVALID_PARAM，保存失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_flow_heat_statistics_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_FlowHeatStatisticsCfg_S *pIn = (const NET_FlowHeatStatisticsCfg_S *)lpInBuffer;

    /* 开关、灵敏度、识别框、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < tvsdk_rule_min_sens(AC_SET_FLOW_HEAT_STATISTICS_CFG) ||
        pIn->nSensitivity > tvsdk_rule_max_sens(AC_SET_FLOW_HEAT_STATISTICS_CFG) ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 客流热力统计参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::FlowHeatStatisticsDetection_S stCfg;
    TvSdkConvert::ToFlowHeatStatistics(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_FLOW_HEAT_STATISTICS_CFG, inJson);
}

/**
 * @brief 读取吧台卫生情况检查配置并转换为 SDK 结构。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [out] lpOutBuffer 指向 NET_BarCounterHygieneCfg_S 的输出缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数或读取失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_bar_counter_hygiene_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_BarCounterHygieneCfg_S pOut = (pNET_BarCounterHygieneCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_BAR_COUNTER_HYGIENE_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::BarCounterHygieneDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillBarCounterHygieneCfg(stCfg, *pOut);
    /* IPC 为单通道设备，通道号固定填 0，与其它事件回调保持一致。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 校验并保存吧台卫生情况检查配置。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [in] lpInBuffer 指向 NET_BarCounterHygieneCfg_S 的配置缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数非法返回 NET_E_INVALID_PARAM，保存失败返回 NET_E_SET_CFG_FAILED。
 * @note 区域数量超过 NET_BAR_COUNTER_HYGIENE_RULE_MAX 或任一区域多边形非法时整体拒绝，
 *       避免平台下发的部分区域被静默丢弃。
 */
static NET_COMMON_ECODE_E cb_set_bar_counter_hygiene_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_BarCounterHygieneCfg_S *pIn = (const NET_BarCounterHygieneCfg_S *)lpInBuffer;

    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < tvsdk_rule_min_sens(AC_SET_BAR_COUNTER_HYGIENE_CFG) ||
        pIn->nSensitivity > tvsdk_rule_max_sens(AC_SET_BAR_COUNTER_HYGIENE_CFG) ||
        pIn->nRuleCount < 0 || pIn->nRuleCount > NET_BAR_COUNTER_HYGIENE_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 吧台卫生情况检查参数非法: enable[%d] sensitivity[%d] ruleCount[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity, pIn->nRuleCount);
        return NET_E_INVALID_PARAM;
    }

    for (INT32 nIndex = 0; nIndex < pIn->nRuleCount; ++nIndex)
    {
        if (!tvsdk_valid_polygon(pIn->stRule[nIndex]))
        {
            dlog_warn("TVSDK 吧台卫生情况检查区域非法: index[%d]", nIndex);
            return NET_E_INVALID_PARAM;
        }
    }

    Alarm::BarCounterHygieneDetection_S stCfg;
    TvSdkConvert::ToBarCounterHygiene(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_BAR_COUNTER_HYGIENE_CFG, inJson);
}

/**
 * @brief 读取人员计数配置并转换为 SDK 结构。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [out] lpOutBuffer 指向 NET_PeopleCountingCfg_S 的输出缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数或读取失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_people_counting_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_PeopleCountingCfg_S pOut = (pNET_PeopleCountingCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_PEOPLE_COUNTING_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::PeopleCountingDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillPeopleCountingCfg(stCfg, *pOut);
    /* IPC 为单通道设备，通道号固定填 0，与其它事件回调保持一致。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 校验并保存人员计数配置。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [in] lpInBuffer 指向 NET_PeopleCountingCfg_S 的配置缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数非法返回 NET_E_INVALID_PARAM，保存失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_people_counting_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_PeopleCountingCfg_S *pIn = (const NET_PeopleCountingCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < tvsdk_rule_min_sens(AC_SET_PEOPLE_COUNTING_CFG) ||
        pIn->nSensitivity > tvsdk_rule_max_sens(AC_SET_PEOPLE_COUNTING_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 人员计数参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::PeopleCountingDetection_S stCfg;
    TvSdkConvert::ToPeopleCounting(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_PEOPLE_COUNTING_CFG, inJson);
}

/**
 * @brief 读取区域停留识别配置并转换为 SDK 结构。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [out] lpOutBuffer 指向 NET_RegionStayCfg_S 的输出缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数或读取失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_region_stay_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_RegionStayCfg_S pOut = (pNET_RegionStayCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_REGION_STAY_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::RegionStayDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillRegionStayCfg(stCfg, *pOut);
    /* IPC 为单通道设备，通道号固定填 0，与其它事件回调保持一致。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 校验并保存区域停留识别配置。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [in] lpInBuffer 指向 NET_RegionStayCfg_S 的配置缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数非法返回 NET_E_INVALID_PARAM，保存失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_region_stay_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_RegionStayCfg_S *pIn = (const NET_RegionStayCfg_S *)lpInBuffer;

    /* 开关、灵敏度、识别框、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < tvsdk_rule_min_sens(AC_SET_REGION_STAY_CFG) ||
        pIn->nSensitivity > tvsdk_rule_max_sens(AC_SET_REGION_STAY_CFG) ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 区域停留识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::RegionStayDetection_S stCfg;
    TvSdkConvert::ToRegionStay(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_REGION_STAY_CFG, inJson);
}

/**
 * @brief 读取货架摆放识别配置并转换为 SDK 结构。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [out] lpOutBuffer 指向 NET_ShelfPlacementCfg_S 的输出缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数或读取失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_shelf_placement_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_ShelfPlacementCfg_S pOut = (pNET_ShelfPlacementCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_SHELF_PLACEMENT_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::ShelfPlacementDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillShelfPlacementCfg(stCfg, *pOut);
    /* IPC 为单通道设备，通道号固定填 0，与其它事件回调保持一致。 */
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 校验并保存货架摆放识别配置。
 * @author ITC
 * @param [in] dwChannelID SDK 通道编号，IPC 单通道设备忽略。
 * @param [in] lpInBuffer 指向 NET_ShelfPlacementCfg_S 的配置缓冲区。
 * @return 成功返回 NET_E_SUCCEED，参数非法返回 NET_E_INVALID_PARAM，保存失败返回 NET_E_SET_CFG_FAILED。
 * @note 区域数量超过 NET_SHELF_PLACEMENT_RULE_MAX 或任一区域多边形非法时整体拒绝，
 *       避免平台下发的部分区域被静默丢弃。
 */
static NET_COMMON_ECODE_E cb_set_shelf_placement_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_ShelfPlacementCfg_S *pIn = (const NET_ShelfPlacementCfg_S *)lpInBuffer;

    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < tvsdk_rule_min_sens(AC_SET_SHELF_PLACEMENT_CFG) ||
        pIn->nSensitivity > tvsdk_rule_max_sens(AC_SET_SHELF_PLACEMENT_CFG) ||
        pIn->nRuleCount < 0 || pIn->nRuleCount > NET_SHELF_PLACEMENT_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 货架摆放识别参数非法: enable[%d] sensitivity[%d] ruleCount[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity, pIn->nRuleCount);
        return NET_E_INVALID_PARAM;
    }

    for (INT32 nIndex = 0; nIndex < pIn->nRuleCount; ++nIndex)
    {
        if (!tvsdk_valid_polygon(pIn->stRule[nIndex]))
        {
            dlog_warn("TVSDK 货架摆放识别区域非法: index[%d]", nIndex);
            return NET_E_INVALID_PARAM;
        }
    }

    Alarm::ShelfPlacementDetection_S stCfg;
    TvSdkConvert::ToShelfPlacement(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_SHELF_PLACEMENT_CFG, inJson);
}
#endif

#ifdef SCENE_INTELLIGENCE
static NET_COMMON_ECODE_E cb_get_climb_fence_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_ClimbFenceInfo_S pOut = (pNET_ClimbFenceInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_CLIMB_FENCE_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::FenceClimbingDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillClimbFenceInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 保存翻越围栏配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_ClimbFenceInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_climb_fence_info(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_ClimbFenceInfo_S *pConfig = static_cast<const NET_ClimbFenceInfo_S *>(pInBuffer);
    NET_ClimbFenceInfo_S stNormalized = *pConfig;
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_CLIMB_FENCE_INFO, cb_get_climb_fence_info);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    for (INT32 nIndex = 0; nIndex < stNormalized.uRuleCount; ++nIndex)
    {
        stNormalized.stRule[nIndex].nTimeThreshold = 0;
    }
    Alarm::FenceClimbingDetection_S stConfig = {};
    TvSdkConvert::ToClimbFence(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_CLIMB_FENCE_INFO, Convert::to_string(stConfig));
}

static NET_COMMON_ECODE_E cb_get_dimission_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_DimissionInfo_S pOut = (pNET_DimissionInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_DIMISSION_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::LeavePostDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillDimissionInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 保存离岗识别配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_DimissionInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_dimission_info(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_DimissionInfo_S *pConfig = static_cast<const NET_DimissionInfo_S *>(pInBuffer);
    NET_DimissionInfo_S stNormalized = *pConfig;
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_DIMISSION_INFO, cb_get_dimission_info);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::LeavePostDetection_S stConfig = {};
    TvSdkConvert::ToDimission(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_DIMISSION_INFO, Convert::to_string(stConfig));
}

static NET_COMMON_ECODE_E cb_get_illegal_lane_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_IllegalLaneInfo_S pOut = (pNET_IllegalLaneInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_ILLEGAL_LANE_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::IllegalLaneChangeDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillIllegalLaneInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 保存违规变道配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_IllegalLaneInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_illegal_lane_info(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_IllegalLaneInfo_S *pConfig = static_cast<const NET_IllegalLaneInfo_S *>(pInBuffer);
    NET_IllegalLaneInfo_S stNormalized = *pConfig;
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_ILLEGAL_LANE_INFO, cb_get_illegal_lane_info);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::IllegalLaneChangeDetection_S stConfig = {};
    TvSdkConvert::ToIllegalLane(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_ILLEGAL_LANE_INFO, Convert::to_string(stConfig));
}

static NET_COMMON_ECODE_E cb_get_retrograde_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_RetrogradeInfo_S pOut = (pNET_RetrogradeInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_RETROGRADE_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::DrivingAgainstTrafficDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillRetrogradeInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 保存逆行识别配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_RetrogradeInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_retrograde_info(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_RetrogradeInfo_S *pConfig = static_cast<const NET_RetrogradeInfo_S *>(pInBuffer);
    /* 在规则回退处理前记录原始输入，避免将回退后的值误判为客户端参数。 */
    dlog_info("[DIAG-RETROGRADE] SDK输入: channel=%d, enable=%d, rules=%d",
              nChannelId, pConfig->bEnable, pConfig->uRuleCount);
    for (INT32 nIndex = 0; nIndex < pConfig->uRuleCount && nIndex < TVSDK_IPC_RULE_MAX; ++nIndex)
    {
        dlog_info("[DIAG-RETROGRADE] SDK规则: index=%d, enable=%d",
                  nIndex, pConfig->stRule[nIndex].bEnable);
    }
    for (INT32 nDay = 0; nDay < NET_ALARM_SCHEDULE_DAY_COUNT; ++nDay)
    {
        const INT32 nCount = pConfig->stAlarmSchedule.uTimeSectionCount[nDay];
        dlog_info("[DIAG-RETROGRADE] SDK布防: day=%d, count=%d", nDay, nCount);
        for (INT32 nSection = 0; nSection < nCount && nSection < NET_PLAN_SECTION_NUM; ++nSection)
        {
            const NET_SchedTime_S &stTime = pConfig->stAlarmSchedule.astTimeSection[nDay][nSection];
            dlog_info("[DIAG-RETROGRADE] SDK时间: day=%d, section=%d, start=%d:%d, end=%d:%d",
                      nDay, nSection, stTime.nStartHour, stTime.nStartMinute,
                      stTime.nEndHour, stTime.nEndMinute);
        }
    }
    NET_RetrogradeInfo_S stNormalized = *pConfig;
    /* 保留逆行的专用方向校验：有效警戒线和空规则占位都不能请求双向。 */
    if (stNormalized.uRuleCount >= 0 && stNormalized.uRuleCount <= TVSDK_IPC_RULE_MAX)
    {
        for (INT32 nIndex = 0; nIndex < stNormalized.uRuleCount; ++nIndex)
        {
            const NET_SmartLineRule_S &stRule = stNormalized.stRule[nIndex];
            if (stRule.enCrossDirection != Alarm::A_TO_B && stRule.enCrossDirection != Alarm::B_TO_A)
            {
                return NET_E_INVALID_PARAM;
            }
        }
    }
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_RETROGRADE_INFO, cb_get_retrograde_info);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::DrivingAgainstTrafficDetection_S stConfig = {};
    TvSdkConvert::ToRetrograde(stNormalized, stConfig);
    dlog_info("[DIAG-RETROGRADE] 转换后IPC配置=%s", Convert::to_string(stConfig).c_str());
    return tvsdk_set_event_config(AC_SET_RETROGRADE_INFO, Convert::to_string(stConfig));
}

static NET_COMMON_ECODE_E cb_get_nonmotor_vehicle_intrusion_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_NonmotorVehicleIntrusionInfo_S pOut = (pNET_NonmotorVehicleIntrusionInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_NONMOROT_VEHIINTRU_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::NonMotorVehicleIntrusionDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillNonmotorVehicleIntrusionInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 保存非机动车闯入配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_NonmotorVehicleIntrusionInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_nonmotor_vehicle_intrusion_info(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_NonmotorVehicleIntrusionInfo_S *pConfig = static_cast<const NET_NonmotorVehicleIntrusionInfo_S *>(pInBuffer);
    NET_NonmotorVehicleIntrusionInfo_S stNormalized = *pConfig;
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_NONMOROT_VEHIINTRU_INFO, cb_get_nonmotor_vehicle_intrusion_info);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::NonMotorVehicleIntrusionDetection_S stConfig = {};
    TvSdkConvert::ToNonmotorVehicleIntrusion(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_NONMOROT_VEHIINTRU_INFO, Convert::to_string(stConfig));
}

static NET_COMMON_ECODE_E cb_get_occupation_emergency_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_OccupationEmergencyInfo_S pOut = (pNET_OccupationEmergencyInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_OCCUPATION_EMERGENCY_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::EmergencyLaneOccupancyDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillOccupationEmergencyInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 保存应急车道占用配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_OccupationEmergencyInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_occupation_emergency_info(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_OccupationEmergencyInfo_S *pConfig = static_cast<const NET_OccupationEmergencyInfo_S *>(pInBuffer);
    NET_OccupationEmergencyInfo_S stNormalized = *pConfig;
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_OCCUPATION_EMERGENCY_INFO, cb_get_occupation_emergency_info);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::EmergencyLaneOccupancyDetection_S stConfig = {};
    TvSdkConvert::ToOccupationEmergency(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_OCCUPATION_EMERGENCY_INFO, Convert::to_string(stConfig));
}

static NET_COMMON_ECODE_E cb_get_pedestrian_intrusion_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_PedestrianIntrusionInfo_S pOut = (pNET_PedestrianIntrusionInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_PEDESTRAN_INTRUSION_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::PedestrianIntrusionDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillPedestrianIntrusionInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 保存行人闯入配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_PedestrianIntrusionInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_pedestrian_intrusion_info(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_PedestrianIntrusionInfo_S *pConfig = static_cast<const NET_PedestrianIntrusionInfo_S *>(pInBuffer);
    NET_PedestrianIntrusionInfo_S stNormalized = *pConfig;
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_PEDESTRAN_INTRUSION_INFO, cb_get_pedestrian_intrusion_info);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::PedestrianIntrusionDetection_S stConfig = {};
    TvSdkConvert::ToPedestrianIntrusion(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_PEDESTRAN_INTRUSION_INFO, Convert::to_string(stConfig));
}

// static NET_COMMON_ECODE_E cb_get_smoke_fire_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
// {
//     (void)dwChannelID;
//     if (!lpOutBuffer)
//         return NET_E_INVALID_PARAM;
//     pNET_SmokeFireCfg_S pOut = (pNET_SmokeFireCfg_S)lpOutBuffer;

//     std::string outJson;
//     std::string strJson;
//     if (execute_get_result(AC_GET_SMOKE_FIRE_CFG, "{}", outJson) != 0 || outJson.empty())
//         return NET_E_GET_CFG_FAILED;

//     int nRet = -1;
//     Json::get(outJson.c_str(), "Return", nRet);
//     if (nRet != 0)
//         return NET_E_GET_CFG_FAILED;

//     Alarm::SmokeFireDetection_S stCfg;
//     strJson = normalize_data_json(outJson);
//     Convert::to_struct(strJson, stCfg);
//     TvSdkConvert::FillSmokeFireCfg(stCfg, *pOut);
//     pOut->uChannel = 0;
//     return NET_E_SUCCEED;
// }

// static NET_COMMON_ECODE_E cb_set_smoke_fire_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
// {
//     (void)dwChannelID;
//     if (!lpInBuffer)
//         return NET_E_INVALID_PARAM;
//     const NET_SmokeFireCfg_S *pIn = (const NET_SmokeFireCfg_S *)lpInBuffer;

//     Alarm::SmokeFireDetection_S stCfg;
//     TvSdkConvert::ToSmokeFire(*pIn, stCfg);
//     std::string inJson = Convert::to_string(stCfg);
//     Task::Info_S stInfo;
//     stInfo.data = wrap_data_json(inJson);
//     int nExec = s_taskManage ? s_taskManage->execute(AC_SET_SMOKE_FIRE_CFG, stInfo) : -1;
//     return (nExec == 0) ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
// }

static NET_COMMON_ECODE_E cb_get_road_ponding_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_RoadPondingCfg_S pOut = (pNET_RoadPondingCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_ROAD_PONDING_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::RoadPondingDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillRoadPondingCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_road_ponding_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_RoadPondingCfg_S *pIn = (const NET_RoadPondingCfg_S *)lpInBuffer;

    /* 开关、灵敏度、布防时间与联动在转换前校验，非法参数不写配置。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->stRule.nSensitivity < tvsdk_rule_min_sens(AC_SET_ROAD_PONDING_CFG) ||
        pIn->stRule.nSensitivity > tvsdk_rule_max_sens(AC_SET_ROAD_PONDING_CFG) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 道路积水识别参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::RoadPondingDetection_S stCfg;
    TvSdkConvert::ToRoadPonding(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_ROAD_PONDING_CFG, inJson);
}

/* ===================== 平安校园事件（2798~2815） ===================== */

/* ---------- 通道占用：AC_GET/SET_CHANNEL_OCCUPATION_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_channel_occupation_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_ChannelOccupationInfo_S pOut = (pNET_ChannelOccupationInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_CHANNEL_OCCUPATION_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::ChannelOccupation_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillChannelOccupationInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_channel_occupation_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_ChannelOccupationInfo_S *pIn = (const NET_ChannelOccupationInfo_S *)lpInBuffer;

    /* 通道占用为单区域配置，IPC 要求区域至少三个有效点，灵敏度仅支持 0/1/2 三档。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < 0 || pIn->nSensitivity > 2 ||
        pIn->stRegion.uPointCount < 3 ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 通道占用参数非法: enable[%d] sensitivity[%d] points[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity, pIn->stRegion.uPointCount);
        return NET_E_INVALID_PARAM;
    }

    Alarm::ChannelOccupation_S stCfg = {};
    TvSdkConvert::ToChannelOccupation(*pIn, stCfg);
    return tvsdk_set_event_config(AC_SET_CHANNEL_OCCUPATION_INFO, Convert::to_string(stCfg));
}

/* ---------- 攀爬识别：AC_GET/SET_CLIMB_DETECTION_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_climb_detection_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_ClimbDetectionInfo_S pOut = (pNET_ClimbDetectionInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_CLIMB_DETECTION_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::ClimbDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillClimbDetectionInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_climb_detection_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_ClimbDetectionInfo_S *pIn = (const NET_ClimbDetectionInfo_S *)lpInBuffer;
    NET_ClimbDetectionInfo_S stNormalized = *pIn;

    if ((stNormalized.bEnable != 0 && stNormalized.bEnable != 1) ||
        stNormalized.uRuleCount < 0 || stNormalized.uRuleCount > TVSDK_IPC_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(stNormalized.stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(stNormalized.stLinkageList))
    {
        dlog_warn("TVSDK 攀爬识别参数非法: enable[%d] rules[%d]",
                  static_cast<int>(stNormalized.bEnable), stNormalized.uRuleCount);
        return NET_E_INVALID_PARAM;
    }
    /* IPC 侧对每条攀爬规则要求至少三个有效点，与网页校验一致。 */
    for (INT32 nIndex = 0; nIndex < stNormalized.uRuleCount; ++nIndex)
    {
        if (stNormalized.stRule[nIndex].uPointCount < 3)
        {
            dlog_warn("TVSDK 攀爬识别规则[%d]区域点数不足: points[%d]",
                      nIndex, stNormalized.stRule[nIndex].uPointCount);
            return NET_E_INVALID_PARAM;
        }
    }

    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        dwChannelID, stNormalized, AC_SET_CLIMB_DETECTION_INFO, cb_get_climb_detection_info);
    if (enResult != NET_E_SUCCEED)
        return enResult;

    /* 攀爬识别无时间阈值，统一清零后再转换。 */
    for (INT32 nIndex = 0; nIndex < stNormalized.uRuleCount; ++nIndex)
    {
        stNormalized.stRule[nIndex].nTimeThreshold = 0;
    }
    Alarm::ClimbDetection_S stCfg = {};
    TvSdkConvert::ToClimbDetection(stNormalized, stCfg);
    return tvsdk_set_event_config(AC_SET_CLIMB_DETECTION_INFO, Convert::to_string(stCfg));
}

/* ---------- 危险区域靠近：AC_GET/SET_DANGER_ZONE_APPROACH_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_danger_zone_approach_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_DangerZoneApproachInfo_S pOut = (pNET_DangerZoneApproachInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_DANGER_ZONE_APPROACH_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::DangerZoneApproach_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillDangerZoneApproachInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_danger_zone_approach_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_DangerZoneApproachInfo_S *pIn = (const NET_DangerZoneApproachInfo_S *)lpInBuffer;
    NET_DangerZoneApproachInfo_S stNormalized = *pIn;

    if ((stNormalized.bEnable != 0 && stNormalized.bEnable != 1) ||
        stNormalized.uRuleCount < 0 || stNormalized.uRuleCount > TVSDK_IPC_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(stNormalized.stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(stNormalized.stLinkageList))
    {
        dlog_warn("TVSDK 危险区域靠近参数非法: enable[%d] rules[%d]",
                  static_cast<int>(stNormalized.bEnable), stNormalized.uRuleCount);
        return NET_E_INVALID_PARAM;
    }

    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        dwChannelID, stNormalized, AC_SET_DANGER_ZONE_APPROACH_INFO, cb_get_danger_zone_approach_info);
    if (enResult != NET_E_SUCCEED)
        return enResult;

    Alarm::DangerZoneApproach_S stCfg = {};
    TvSdkConvert::ToDangerZoneApproach(stNormalized, stCfg);
    return tvsdk_set_event_config(AC_SET_DANGER_ZONE_APPROACH_INFO, Convert::to_string(stCfg));
}

/* ---------- 长时间滞留：AC_GET/SET_LONG_TIME_STAY_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_long_time_stay_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_LongTimeStayInfo_S pOut = (pNET_LongTimeStayInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_LONG_TIME_STAY_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::LongTimeStayDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillLongTimeStayInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_long_time_stay_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_LongTimeStayInfo_S *pIn = (const NET_LongTimeStayInfo_S *)lpInBuffer;
    NET_LongTimeStayInfo_S stNormalized = *pIn;

    if ((stNormalized.bEnable != 0 && stNormalized.bEnable != 1) ||
        stNormalized.uRuleCount < 0 || stNormalized.uRuleCount > TVSDK_IPC_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(stNormalized.stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(stNormalized.stLinkageList))
    {
        dlog_warn("TVSDK 长时间滞留参数非法: enable[%d] rules[%d]",
                  static_cast<int>(stNormalized.bEnable), stNormalized.uRuleCount);
        return NET_E_INVALID_PARAM;
    }

    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        dwChannelID, stNormalized, AC_SET_LONG_TIME_STAY_INFO, cb_get_long_time_stay_info);
    if (enResult != NET_E_SUCCEED)
        return enResult;

    Alarm::LongTimeStayDetection_S stCfg = {};
    TvSdkConvert::ToLongTimeStay(stNormalized, stCfg);
    return tvsdk_set_event_config(AC_SET_LONG_TIME_STAY_INFO, Convert::to_string(stCfg));
}

/* ---------- 危险区域滞留：AC_GET/SET_DANGER_ZONE_STAY_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_danger_zone_stay_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_DangerZoneStayInfo_S pOut = (pNET_DangerZoneStayInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_DANGER_ZONE_STAY_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::DangerZoneStayDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillDangerZoneStayInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_danger_zone_stay_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_DangerZoneStayInfo_S *pIn = (const NET_DangerZoneStayInfo_S *)lpInBuffer;
    NET_DangerZoneStayInfo_S stNormalized = *pIn;

    if ((stNormalized.bEnable != 0 && stNormalized.bEnable != 1) ||
        stNormalized.uRuleCount < 0 || stNormalized.uRuleCount > TVSDK_IPC_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(stNormalized.stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(stNormalized.stLinkageList))
    {
        dlog_warn("TVSDK 危险区域滞留参数非法: enable[%d] rules[%d]",
                  static_cast<int>(stNormalized.bEnable), stNormalized.uRuleCount);
        return NET_E_INVALID_PARAM;
    }

    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        dwChannelID, stNormalized, AC_SET_DANGER_ZONE_STAY_INFO, cb_get_danger_zone_stay_info);
    if (enResult != NET_E_SUCCEED)
        return enResult;

    Alarm::DangerZoneStayDetection_S stCfg = {};
    TvSdkConvert::ToDangerZoneStay(stNormalized, stCfg);
    return tvsdk_set_event_config(AC_SET_DANGER_ZONE_STAY_INFO, Convert::to_string(stCfg));
}

/* ---------- 重点区域异常滞留：AC_GET/SET_KEY_AREA_ABNORMAL_STAY_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_key_area_abnormal_stay_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_KeyAreaAbnormalStayInfo_S pOut = (pNET_KeyAreaAbnormalStayInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_KEY_AREA_ABNORMAL_STAY_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::KeyAreaAbnormalStayDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillKeyAreaAbnormalStayInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_key_area_abnormal_stay_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_KeyAreaAbnormalStayInfo_S *pIn = (const NET_KeyAreaAbnormalStayInfo_S *)lpInBuffer;
    NET_KeyAreaAbnormalStayInfo_S stNormalized = *pIn;

    if ((stNormalized.bEnable != 0 && stNormalized.bEnable != 1) ||
        stNormalized.uRuleCount < 0 || stNormalized.uRuleCount > TVSDK_IPC_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(stNormalized.stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(stNormalized.stLinkageList))
    {
        dlog_warn("TVSDK 重点区域异常滞留参数非法: enable[%d] rules[%d]",
                  static_cast<int>(stNormalized.bEnable), stNormalized.uRuleCount);
        return NET_E_INVALID_PARAM;
    }

    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        dwChannelID, stNormalized, AC_SET_KEY_AREA_ABNORMAL_STAY_INFO, cb_get_key_area_abnormal_stay_info);
    if (enResult != NET_E_SUCCEED)
        return enResult;

    Alarm::KeyAreaAbnormalStayDetection_S stCfg = {};
    TvSdkConvert::ToKeyAreaAbnormalStay(stNormalized, stCfg);
    return tvsdk_set_event_config(AC_SET_KEY_AREA_ABNORMAL_STAY_INFO, Convert::to_string(stCfg));
}

/* ---------- 明火离人：AC_GET/SET_OPEN_FLAME_LEAVE_CFG ---------- */
static NET_COMMON_ECODE_E cb_get_open_flame_leave_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_OpenFlameLeaveInfo_S pOut = (pNET_OpenFlameLeaveInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_OPEN_FLAME_LEAVE_CFG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::OpenFlameLeaveDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillOpenFlameLeaveInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_open_flame_leave_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_OpenFlameLeaveInfo_S *pIn = (const NET_OpenFlameLeaveInfo_S *)lpInBuffer;
    NET_OpenFlameLeaveInfo_S stNormalized = *pIn;

    /* 开关、规则数量、布防与联动先校验，逐条规则的区域、灵敏度与离人时间由
       tvsdk_preserve_event_rules 校验，无效规则回退旧值或默认空规则。 */
    if ((stNormalized.bEnable != 0 && stNormalized.bEnable != 1) ||
        stNormalized.uRuleCount < 0 || stNormalized.uRuleCount > TVSDK_IPC_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(stNormalized.stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(stNormalized.stLinkageList))
    {
        dlog_warn("TVSDK 明火离人参数非法: enable[%d] rules[%d]",
                  static_cast<int>(stNormalized.bEnable), stNormalized.uRuleCount);
        return NET_E_INVALID_PARAM;
    }

    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        dwChannelID, stNormalized, AC_SET_OPEN_FLAME_LEAVE_CFG, cb_get_open_flame_leave_info);
    if (enResult != NET_E_SUCCEED)
        return enResult;

    Alarm::OpenFlameLeaveDetection_S stCfg = {};
    TvSdkConvert::ToOpenFlameLeave(stNormalized, stCfg);
    return tvsdk_set_event_config(AC_SET_OPEN_FLAME_LEAVE_CFG, Convert::to_string(stCfg));
}/* 排队拥挤 */
/**
 * @brief 获取排队拥挤配置。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [out] lpOutBuffer 输出 NET_QueueCrowdingInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 入参为空；NET_E_GET_CFG_FAILED 读取或解析失败。
 */
static NET_COMMON_ECODE_E cb_get_queue_crowding_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string outJson;
    if (!execute_get_success_data(AC_GET_QUEUE_CROWDING_INFO, "{}", outJson))
        return NET_E_GET_CFG_FAILED;

    Alarm::QueueCrowdingDetection_S stCfg = {};
    Convert::to_struct(outJson, stCfg);
    TvSdkConvert::FillQueueCrowdingInfo(stCfg, *(pNET_QueueCrowdingInfo_S)lpOutBuffer);
    return NET_E_SUCCEED;
}

/**
 * @brief 设置排队拥挤配置，校验通过后同步下发并落盘。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [in] lpInBuffer 输入 NET_QueueCrowdingInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 参数非法；NET_E_SET_CFG_FAILED 下发失败。
 */
static NET_COMMON_ECODE_E cb_set_queue_crowding_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_QueueCrowdingInfo_S *pIn = (const NET_QueueCrowdingInfo_S *)lpInBuffer;
    NET_QueueCrowdingInfo_S stNormalized = *pIn;

    /* 开关、规则数量、布防与联动先校验，逐条规则的区域与面积占比由
       tvsdk_preserve_event_rules 校验，无效规则回退旧值或默认空规则。 */
    if ((stNormalized.bEnable != 0 && stNormalized.bEnable != 1) ||
        stNormalized.uRuleCount < 0 || stNormalized.uRuleCount > TVSDK_IPC_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(stNormalized.stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(stNormalized.stLinkageList))
    {
        dlog_warn("TVSDK 排队拥挤参数非法: enable[%d] rules[%d]",
                  static_cast<int>(stNormalized.bEnable), stNormalized.uRuleCount);
        return NET_E_INVALID_PARAM;
    }

    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        dwChannelID, stNormalized, AC_SET_QUEUE_CROWDING_INFO, cb_get_queue_crowding_info);
    if (enResult != NET_E_SUCCEED)
        return enResult;

    Alarm::QueueCrowdingDetection_S stCfg = {};
    TvSdkConvert::ToQueueCrowding(stNormalized, stCfg);
    return tvsdk_set_event_config(AC_SET_QUEUE_CROWDING_INFO, Convert::to_string(stCfg));
}

/* 后厨无关人员进入（IPC 侧无区域） */
/**
 * @brief 获取后厨无关人员进入配置。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [out] lpOutBuffer 输出 NET_KitchenUnrelatedPersonInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 入参为空；NET_E_GET_CFG_FAILED 读取或解析失败。
 */
static NET_COMMON_ECODE_E cb_get_kitchen_unrelated_person_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string outJson;
    if (!execute_get_success_data(AC_GET_KITCHEN_UNRELATED_PERSON_ENTRY_INFO, "{}", outJson))
        return NET_E_GET_CFG_FAILED;

    Alarm::KitchenUnrelatedPersonEntry_S stCfg = {};
    Convert::to_struct(outJson, stCfg);
    TvSdkConvert::FillKitchenUnrelatedPersonInfo(stCfg, *(pNET_KitchenUnrelatedPersonInfo_S)lpOutBuffer);
    return NET_E_SUCCEED;
}

/**
 * @brief 设置后厨无关人员进入配置，校验通过后同步下发并落盘。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [in] lpInBuffer 输入 NET_KitchenUnrelatedPersonInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 参数非法；NET_E_SET_CFG_FAILED 下发失败。
 */
static NET_COMMON_ECODE_E cb_set_kitchen_unrelated_person_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_KitchenUnrelatedPersonInfo_S *pIn = (const NET_KitchenUnrelatedPersonInfo_S *)lpInBuffer;

    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < 1 || pIn->nSensitivity > 100 ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 后厨无关人员进入参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::KitchenUnrelatedPersonEntry_S stCfg = {};
    TvSdkConvert::ToKitchenUnrelatedPerson(*pIn, stCfg);
    return tvsdk_set_event_config(AC_SET_KITCHEN_UNRELATED_PERSON_ENTRY_INFO, Convert::to_string(stCfg));
}

/* 门禁异常通行 */
/**
 * @brief 获取门禁异常通行配置。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [out] lpOutBuffer 输出 NET_AccessControlAbnormalInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 入参为空；NET_E_GET_CFG_FAILED 读取或解析失败。
 */
static NET_COMMON_ECODE_E cb_get_access_control_abnormal_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string outJson;
    if (!execute_get_success_data(AC_GET_ACCESS_CONTROL_ABNORMAL_PASSAGE_INFO, "{}", outJson))
        return NET_E_GET_CFG_FAILED;

    Alarm::AccessControlAbnormalPassage_S stCfg = {};
    Convert::to_struct(outJson, stCfg);
    TvSdkConvert::FillAccessControlAbnormalInfo(stCfg, *(pNET_AccessControlAbnormalInfo_S)lpOutBuffer);
    return NET_E_SUCCEED;
}

/**
 * @brief 设置门禁异常通行配置，校验通过后同步下发并落盘。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [in] lpInBuffer 输入 NET_AccessControlAbnormalInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 参数非法；NET_E_SET_CFG_FAILED 下发失败。
 */
static NET_COMMON_ECODE_E cb_set_access_control_abnormal_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_AccessControlAbnormalInfo_S *pIn = (const NET_AccessControlAbnormalInfo_S *)lpInBuffer;

    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < 1 || pIn->nSensitivity > 100 ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 门禁异常通行参数非法: enable[%d] sensitivity[%d] points[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity, pIn->stRegion.uPointCount);
        return NET_E_INVALID_PARAM;
    }

    Alarm::AccessControlAbnormalPassage_S stCfg = {};
    TvSdkConvert::ToAccessControlAbnormal(*pIn, stCfg);
    return tvsdk_set_event_config(AC_SET_ACCESS_CONTROL_ABNORMAL_PASSAGE_INFO, Convert::to_string(stCfg));
}

/* 社交关系分析（IPC 侧无区域） */
/**
 * @brief 获取社交关系分析配置。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [out] lpOutBuffer 输出 NET_SocialRelationshipInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 入参为空；NET_E_GET_CFG_FAILED 读取或解析失败。
 */
static NET_COMMON_ECODE_E cb_get_social_relationship_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string outJson;
    if (!execute_get_success_data(AC_GET_SOCIAL_RELATIONSHIP_ANALYSIS_INFO, "{}", outJson))
        return NET_E_GET_CFG_FAILED;

    Alarm::SocialRelationshipAnalysis_S stCfg = {};
    Convert::to_struct(outJson, stCfg);
    TvSdkConvert::FillSocialRelationshipInfo(stCfg, *(pNET_SocialRelationshipInfo_S)lpOutBuffer);
    return NET_E_SUCCEED;
}

/**
 * @brief 设置社交关系分析配置，校验通过后同步下发并落盘。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [in] lpInBuffer 输入 NET_SocialRelationshipInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 参数非法；NET_E_SET_CFG_FAILED 下发失败。
 */
static NET_COMMON_ECODE_E cb_set_social_relationship_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_SocialRelationshipInfo_S *pIn = (const NET_SocialRelationshipInfo_S *)lpInBuffer;

    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < 1 || pIn->nSensitivity > 100 ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 社交关系分析参数非法: enable[%d] sensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::SocialRelationshipAnalysis_S stCfg = {};
    TvSdkConvert::ToSocialRelationship(*pIn, stCfg);
    return tvsdk_set_event_config(AC_SET_SOCIAL_RELATIONSHIP_ANALYSIS_INFO, Convert::to_string(stCfg));
}

/* 后厨穿戴规范 */
/**
 * @brief 获取后厨穿戴规范配置。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [out] lpOutBuffer 输出 NET_KitchenClothingInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 入参为空；NET_E_GET_CFG_FAILED 读取或解析失败。
 */
static NET_COMMON_ECODE_E cb_get_kitchen_clothing_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string outJson;
    if (!execute_get_success_data(AC_GET_KITCHEN_CLOTHING_COMPLIANCE_INFO, "{}", outJson))
        return NET_E_GET_CFG_FAILED;

    Alarm::KitchenClothingCompliance_S stCfg = {};
    Convert::to_struct(outJson, stCfg);
    TvSdkConvert::FillKitchenClothingInfo(stCfg, *(pNET_KitchenClothingInfo_S)lpOutBuffer);
    return NET_E_SUCCEED;
}

/**
 * @brief 设置后厨穿戴规范配置，校验通过后同步下发并落盘。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [in] lpInBuffer 输入 NET_KitchenClothingInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 参数非法；NET_E_SET_CFG_FAILED 下发失败。
 */
static NET_COMMON_ECODE_E cb_set_kitchen_clothing_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_KitchenClothingInfo_S *pIn = (const NET_KitchenClothingInfo_S *)lpInBuffer;

    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < 1 || pIn->nSensitivity > 100 ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 后厨穿戴规范参数非法: enable[%d] sensitivity[%d] points[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity, pIn->stRegion.uPointCount);
        return NET_E_INVALID_PARAM;
    }

    Alarm::KitchenClothingCompliance_S stCfg = {};
    TvSdkConvert::ToKitchenClothing(*pIn, stCfg);
    return tvsdk_set_event_config(AC_SET_KITCHEN_CLOTHING_COMPLIANCE_INFO, Convert::to_string(stCfg));
}

/* 消防设施异常 */
/**
 * @brief 获取消防设施异常配置。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [out] lpOutBuffer 输出 NET_FireEquipmentAbnormalInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 入参为空；NET_E_GET_CFG_FAILED 读取或解析失败。
 */
static NET_COMMON_ECODE_E cb_get_fire_equipment_abnormal_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string outJson;
    if (!execute_get_success_data(AC_GET_FIRE_EQUIPMENT_ABNORMAL_CFG, "{}", outJson))
        return NET_E_GET_CFG_FAILED;

    Alarm::FireEquipmentAbnormalDetection_S stCfg = {};
    Convert::to_struct(outJson, stCfg);
    TvSdkConvert::FillFireEquipmentAbnormalInfo(stCfg, *(pNET_FireEquipmentAbnormalInfo_S)lpOutBuffer);
    return NET_E_SUCCEED;
}

/**
 * @brief 设置消防设施异常配置，校验通过后同步下发并落盘。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [in] lpInBuffer 输入 NET_FireEquipmentAbnormalInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 参数非法；NET_E_SET_CFG_FAILED 下发失败。
 */
static NET_COMMON_ECODE_E cb_set_fire_equipment_abnormal_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_FireEquipmentAbnormalInfo_S *pIn = (const NET_FireEquipmentAbnormalInfo_S *)lpInBuffer;

    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < 1 || pIn->nSensitivity > 100 ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 消防设施异常参数非法: enable[%d] sensitivity[%d] points[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity, pIn->stRegion.uPointCount);
        return NET_E_INVALID_PARAM;
    }

    Alarm::FireEquipmentAbnormalDetection_S stCfg = {};
    TvSdkConvert::ToFireEquipmentAbnormal(*pIn, stCfg);
    return tvsdk_set_event_config(AC_SET_FIRE_EQUIPMENT_ABNORMAL_CFG, Convert::to_string(stCfg));
}

/* 打架斗殴（额外校验持续时间阈值） */
/**
 * @brief 获取打架斗殴配置。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [out] lpOutBuffer 输出 NET_FightDetectionInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 入参为空；NET_E_GET_CFG_FAILED 读取或解析失败。
 */
static NET_COMMON_ECODE_E cb_get_fight_detection_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string outJson;
    if (!execute_get_success_data(AC_GET_FIGHT_DETECTION_CFG, "{}", outJson))
        return NET_E_GET_CFG_FAILED;

    Alarm::FightDetection_S stCfg = {};
    Convert::to_struct(outJson, stCfg);
    TvSdkConvert::FillFightDetectionInfo(stCfg, *(pNET_FightDetectionInfo_S)lpOutBuffer);
    return NET_E_SUCCEED;
}

/**
 * @brief 设置打架斗殴配置，校验通过后同步下发并落盘。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [in] lpInBuffer 输入 NET_FightDetectionInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 参数非法；NET_E_SET_CFG_FAILED 下发失败。
 */
static NET_COMMON_ECODE_E cb_set_fight_detection_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_FightDetectionInfo_S *pIn = (const NET_FightDetectionInfo_S *)lpInBuffer;

    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < 1 || pIn->nSensitivity > 100 ||
        pIn->nTimeThreshold < tvsdk_rule_min_time(AC_SET_FIGHT_DETECTION_CFG) ||
        pIn->nTimeThreshold > tvsdk_rule_max_time(AC_SET_FIGHT_DETECTION_CFG) ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 打架斗殴参数非法: enable[%d] sensitivity[%d] time[%d] points[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity,
                  pIn->nTimeThreshold, pIn->stRegion.uPointCount);
        return NET_E_INVALID_PARAM;
    }

    Alarm::FightDetection_S stCfg = {};
    TvSdkConvert::ToFightDetection(*pIn, stCfg);
    return tvsdk_set_event_config(AC_SET_FIGHT_DETECTION_CFG, Convert::to_string(stCfg));
}

/* 鼠患识别 */
/**
 * @brief 获取鼠患识别配置。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [out] lpOutBuffer 输出 NET_MouseDetectionInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 入参为空；NET_E_GET_CFG_FAILED 读取或解析失败。
 */
static NET_COMMON_ECODE_E cb_get_mouse_detection_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string outJson;
    if (!execute_get_success_data(AC_GET_MOUSE_DETECTION_INFO, "{}", outJson))
        return NET_E_GET_CFG_FAILED;

    Alarm::MouseDetection_S stCfg = {};
    Convert::to_struct(outJson, stCfg);
    TvSdkConvert::FillMouseDetectionInfo(stCfg, *(NET_MouseDetectionInfo_S *)lpOutBuffer);
    return NET_E_SUCCEED;
}

/**
 * @brief 设置鼠患识别配置，校验通过后同步下发并落盘。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [in] lpInBuffer 输入 NET_MouseDetectionInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 参数非法；NET_E_SET_CFG_FAILED 下发失败。
 */
static NET_COMMON_ECODE_E cb_set_mouse_detection_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_MouseDetectionInfo_S *pIn = (const NET_MouseDetectionInfo_S *)lpInBuffer;

    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        pIn->nSensitivity < 1 || pIn->nSensitivity > 100 ||
        !tvsdk_valid_polygon(pIn->stRegion) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 鼠患识别参数非法: enable[%d] sensitivity[%d] points[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nSensitivity, pIn->stRegion.uPointCount);
        return NET_E_INVALID_PARAM;
    }

    Alarm::MouseDetection_S stCfg = {};
    TvSdkConvert::ToMouseDetection(*pIn, stCfg);
    return tvsdk_set_event_config(AC_SET_MOUSE_DETECTION_INFO, Convert::to_string(stCfg));
}

/* 天台滞留 */
/**
 * @brief 获取天台滞留配置。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [out] lpOutBuffer 输出 NET_RooftopStayInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 入参为空；NET_E_GET_CFG_FAILED 读取或解析失败。
 */
static NET_COMMON_ECODE_E cb_get_rooftop_stay_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string outJson;
    if (!execute_get_success_data(AC_GET_ROOFTOP_STAY_INFO, "{}", outJson))
        return NET_E_GET_CFG_FAILED;

    Alarm::RooftopStayDetection_S stCfg = {};
    Convert::to_struct(outJson, stCfg);
    TvSdkConvert::FillRooftopStayInfo(stCfg, *(NET_RooftopStayInfo_S *)lpOutBuffer);
    return NET_E_SUCCEED;
}

/**
 * @brief 设置天台滞留配置，校验通过后同步下发并落盘。
 * @param [in] dwChannelID 通道号，IPC 单通道设备忽略该参数。
 * @param [in] lpInBuffer 输入 NET_RooftopStayInfo_S。
 * @return NET_E_SUCCEED 成功；NET_E_INVALID_PARAM 参数非法；NET_E_SET_CFG_FAILED 下发失败。
 */
static NET_COMMON_ECODE_E cb_set_rooftop_stay_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_RooftopStayInfo_S *pIn = (const NET_RooftopStayInfo_S *)lpInBuffer;

    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        !tvsdk_valid_event_rule(pIn->stRule, AC_SET_ROOFTOP_STAY_INFO) ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 天台滞留参数非法: enable[%d] sensitivity[%d] time[%d] points[%d]",
                  static_cast<int>(pIn->bEnable), pIn->stRule.nSensitivity,
                  pIn->stRule.nTimeThreshold, pIn->stRule.uPointCount);
        return NET_E_INVALID_PARAM;
    }

    Alarm::RooftopStayDetection_S stCfg = {};
    TvSdkConvert::ToRooftopStay(*pIn, stCfg);
    return tvsdk_set_event_config(AC_SET_ROOFTOP_STAY_INFO, Convert::to_string(stCfg));
}
#endif

#if CAP_AI_PEOPLE_STATISTICS
/* ---------- Get/SetPeopleFlowStatisticsCfg：AC_GET/SET_PEOPLE_FLOW_STATISTICS_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_people_flow_statistics_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_PeopleFlowStatisticsCfg_S pOut = (pNET_PeopleFlowStatisticsCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_PEOPLE_FLOW_STATISTICS_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::PeopleFlowStatistics_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillPeopleFlowStatisticsCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_people_flow_statistics_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_PeopleFlowStatisticsCfg_S *pIn = (const NET_PeopleFlowStatisticsCfg_S *)lpInBuffer;

    Alarm::PeopleFlowStatistics_S stCfg;
    TvSdkConvert::ToPeopleFlowStatistics(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_PEOPLE_FLOW_STATISTICS_INFO, inJson);
}

static NET_COMMON_ECODE_E cb_reset_people_flow_statistics(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    (void)lpInBuffer;
    return tvsdk_set_event_config(AC_CLEAR_PEOPLE_FLOW_STATISTICS_RESULT, "{}");
}

/* ---------- Get/SetPeopleDensityDetectionCfg：AC_GET/SET_PEOPLE_DENSITY_DETECTION_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_people_density_detection_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_PeopleDensityDetectionCfg_S pOut = (pNET_PeopleDensityDetectionCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_PEOPLE_DENSITY_DETECTION_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::PeopleDensityDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillPeopleDensityDetectionCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_people_density_detection_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    const NET_PeopleDensityDetectionCfg_S *pIn = (const NET_PeopleDensityDetectionCfg_S *)lpInBuffer;

    Alarm::PeopleDensityDetection_S stCfg;
    TvSdkConvert::ToPeopleDensityDetection(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_PEOPLE_DENSITY_DETECTION_INFO, inJson);
}

#endif

/* ---------- Get/SetParkingDetectAlarm：AC_GET/SET_PARKING_DETECT_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_parking_detect_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_ParkingAlarmInfo_S pOut = (pNET_ParkingAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_PARKING_DETECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::ParkingDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillParkingDetectAlarmInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 保存停车侦测配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_ParkingAlarmInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_parking_detect_alarm(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_ParkingAlarmInfo_S *pConfig = static_cast<const NET_ParkingAlarmInfo_S *>(pInBuffer);
    NET_ParkingAlarmInfo_S stNormalized = *pConfig;

    /*
     * 数值字段在规则回退之前校验：开关、规则数量、布防时间、联动数量。
     * 规则数量按 IPC 实际能力 TVSDK_IPC_RULE_MAX 限制，不采用 SDK 数组容量。
     */
    if ((stNormalized.bEnable != 0 && stNormalized.bEnable != 1) ||
        stNormalized.uRuleCount < 0 || stNormalized.uRuleCount > TVSDK_IPC_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(stNormalized.stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(stNormalized.stLinkageList))
    {
        dlog_warn("TVSDK 停车侦测参数非法: enable[%d] ruleCount[%d]",
                  static_cast<int>(stNormalized.bEnable), stNormalized.uRuleCount);
        return NET_E_INVALID_PARAM;
    }

    /* 逐条校验灵敏度、时间阈值、点数与坐标；空区域与未配置区域不在此拦截，保持既有兼容语义。 */
    for (INT32 nIndex = 0; nIndex < stNormalized.uRuleCount; ++nIndex)
    {
        const NET_ParkingRule_S &stRule = stNormalized.astRule[nIndex];
        const INT32 nPointCapacity = static_cast<INT32>(sizeof(stRule.afPointX) / sizeof(stRule.afPointX[0]));
        if (stRule.uPointCount < 0 || stRule.uPointCount > nPointCapacity ||
            stRule.nSensitivity < 1 || stRule.nSensitivity > 100 ||
            stRule.nTimeThreshold < tvsdk_rule_min_time(AC_SET_PARKING_DETECT_INFO) ||
            stRule.nTimeThreshold > tvsdk_rule_max_time(AC_SET_PARKING_DETECT_INFO))
        {
            dlog_warn("TVSDK 停车侦测规则[%d]参数非法: pointCount[%d] sensitivity[%d] timeThreshold[%d]",
                      nIndex, stRule.uPointCount, stRule.nSensitivity, stRule.nTimeThreshold);
            return NET_E_INVALID_PARAM;
        }
        for (INT32 nPoint = 0; nPoint < stRule.uPointCount; ++nPoint)
        {
            if (!std::isfinite(stRule.afPointX[nPoint]) || !std::isfinite(stRule.afPointY[nPoint]))
            {
                dlog_warn("TVSDK 停车侦测规则[%d]坐标非有限值", nIndex);
                return NET_E_INVALID_PARAM;
            }
        }
    }

    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_PARKING_DETECT_INFO, cb_get_parking_detect_alarm);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::ParkingDetection_S stConfig = {};
    TvSdkConvert::ToParkingDetection(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_PARKING_DETECT_INFO, Convert::to_string(stConfig));
}

/* ---------- Get/SetUnattendedObjectAlarm：AC_GET/SET_UNATTENDED_OBJECT_DETECT_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_unattended_object_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_UnattendedObjectAlarmInfo_S pOut = (pNET_UnattendedObjectAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_UNATTENDED_OBJECT_DETECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::UnattendedObject_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillUnattendedObjectAlarmInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_unattended_object_alarm(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_UnattendedObjectAlarmInfo_S *pConfig = static_cast<const NET_UnattendedObjectAlarmInfo_S *>(pInBuffer);
    constexpr INT32 TVSDK_OBJECT_MIN_SENSITIVITY = 1;
    constexpr INT32 TVSDK_OBJECT_MAX_SENSITIVITY = 100;
    const INT32 nRuleCapacity = static_cast<INT32>(sizeof(pConfig->stRule) / sizeof(pConfig->stRule[0]));
    const INT32 nMaxRules = std::min(TVSDK_IPC_RULE_MAX, nRuleCapacity);
    if ((pConfig->uRuleCount < 0) || (pConfig->uRuleCount > nMaxRules))
    {
        return NET_E_INVALID_PARAM;
    }
    const INT32 nMinTime = tvsdk_rule_min_time(AC_SET_UNATTENDED_OBJECT_DETECT_INFO);
    const INT32 nMaxTime = tvsdk_rule_max_time(AC_SET_UNATTENDED_OBJECT_DETECT_INFO);
    /* 在读取旧规则和执行设置任务之前校验全部数值参数，防止非法输入被旧值覆盖后误报成功。 */
    for (INT32 nIndex = 0; nIndex < pConfig->uRuleCount; ++nIndex)
    {
        const NET_UnattendedObjectRule_S &stRule = pConfig->stRule[nIndex];
        if ((stRule.nSensitivity < TVSDK_OBJECT_MIN_SENSITIVITY) ||
            (stRule.nSensitivity > TVSDK_OBJECT_MAX_SENSITIVITY) ||
            (stRule.nTimeThreshold < nMinTime) || (stRule.nTimeThreshold > nMaxTime))
        {
            dlog_warn("TVSDK 物品遗留规则[%d]参数无效：灵敏度[%d]允许[%d,%d]，时间阈值[%d]允许[%d,%d]，拒绝设置",
                      nIndex, stRule.nSensitivity, TVSDK_OBJECT_MIN_SENSITIVITY,
                      TVSDK_OBJECT_MAX_SENSITIVITY, stRule.nTimeThreshold, nMinTime, nMaxTime);
            return NET_E_INVALID_PARAM;
        }
    }
    NET_UnattendedObjectAlarmInfo_S stNormalized = *pConfig;
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_UNATTENDED_OBJECT_DETECT_INFO, cb_get_unattended_object_alarm);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::UnattendedObject_S stConfig = {};
    TvSdkConvert::ToUnattendedObject(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_UNATTENDED_OBJECT_DETECT_INFO, Convert::to_string(stConfig));
}

/* ---------- Get/SetObjectRemovalAlarm：AC_GET/SET_OBJECT_REMOVAL_DETECT_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_object_removal_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_ObjectRemovalAlarmInfo_S pOut = (pNET_ObjectRemovalAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_OBJECT_REMOVAL_DETECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::ObjectRemoval_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillObjectRemovalAlarmInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 保存物品拿取配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_ObjectRemovalAlarmInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_object_removal_alarm(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_ObjectRemovalAlarmInfo_S *pConfig = static_cast<const NET_ObjectRemovalAlarmInfo_S *>(pInBuffer);
    NET_ObjectRemovalAlarmInfo_S stNormalized = *pConfig;
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_OBJECT_REMOVAL_DETECT_INFO, cb_get_object_removal_alarm);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::ObjectRemoval_S stConfig = {};
    TvSdkConvert::ToObjectRemoval(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_OBJECT_REMOVAL_DETECT_INFO, Convert::to_string(stConfig));
}

/* ---------- Get/SetAudioAnomalyAlarm：AC_GET/SET_AUDIO_ANOMALY_DETECT_INFO ---------- */
static NET_COMMON_ECODE_E cb_get_audio_anomaly_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_AudioAnomalyAlarmInfo_S pOut = (pNET_AudioAnomalyAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_AUDIO_ANOMALY_DETECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::AudioAnomaly_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);

    std::memset(&g_tvAudioAnomalyAlarmInfo, 0, sizeof(g_tvAudioAnomalyAlarmInfo));
    TvSdkConvert::FillAudioAnomalyAlarmInfo(stCfg, g_tvAudioAnomalyAlarmInfo);
    g_tvAudioAnomalyAlarmInfo.uChannel = 0;
    std::memcpy(pOut, &g_tvAudioAnomalyAlarmInfo, sizeof(g_tvAudioAnomalyAlarmInfo));
    return NET_E_SUCCEED;
}

/**
 * @brief 获取音频异常侦测实时音量。
 * @author ITC
 * @param [in] nChannelId 请求通道标识，当前 IPC 仅使用单通道。
 * @param [out] pOutBuffer 指向 NET_AudioAnomalyCurrentDb_S 的输出缓冲区。
 * @return 获取成功返回 NET_E_SUCCEED；参数非法或获取失败时返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_audio_anomaly_current_db(INT32 nChannelId, LPVOID pOutBuffer)
{
    (void)nChannelId;
    if (!pOutBuffer)
    {
        return NET_E_INVALID_PARAM;
    }

    pNET_AudioAnomalyCurrentDb_S pCurrentDbInfo =
        static_cast<pNET_AudioAnomalyCurrentDb_S>(pOutBuffer);
    std::memset(pCurrentDbInfo, 0, sizeof(*pCurrentDbInfo));

    std::string strResultJson;
    if ((execute_get_result(AC_GET_AUDIO_ANOMALY_DETECT_CURRENT_DB, wrap_data_json("{}"), strResultJson) != 0) ||
        strResultJson.empty())
    {
        return NET_E_GET_CFG_FAILED;
    }

    int nResult = -1;
    Json::get(strResultJson.c_str(), "Return", nResult);
    if (nResult != 0)
    {
        return NET_E_GET_CFG_FAILED;
    }

    const std::string strCurrentDbJson = normalize_data_json(strResultJson);
    Json::Object *pCurrentDbJson = Json::init(strCurrentDbJson.c_str());
    if (!pCurrentDbJson)
    {
        return NET_E_GET_CFG_FAILED;
    }

    const bool bParsed = Json::get(pCurrentDbJson, "CurrentDb", pCurrentDbInfo->fCurrentDb);
    Json::deinit(pCurrentDbJson);
    if (!bParsed)
    {
        return NET_E_GET_CFG_FAILED;
    }

    pCurrentDbInfo->bValid = TRUE;
    pCurrentDbInfo->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_audio_anomaly_alarm(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_AudioAnomalyAlarmInfo_S *pIn = static_cast<const NET_AudioAnomalyAlarmInfo_S *>(lpInBuffer);

    /* 开关、灵敏度、阈值、布防时间与联动在转换前校验，非法参数不写配置也不刷新事件总览。 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        (pIn->bAudioInputAnomaly != 0 && pIn->bAudioInputAnomaly != 1) ||
        (pIn->bUpEnable != 0 && pIn->bUpEnable != 1) ||
        (pIn->bDownEnable != 0 && pIn->bDownEnable != 1) ||
        pIn->nUpSensitivity < 1 || pIn->nUpSensitivity > 100 ||
        pIn->nUpThreshold < 1 || pIn->nUpThreshold > 100 ||
        pIn->nDownSensitivity < 1 || pIn->nDownSensitivity > 100 ||
        !tvsdk_valid_alarm_schedule(pIn->stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(pIn->stLinkageList))
    {
        dlog_warn("TVSDK 音频异常侦测参数非法: enable[%d] upSensitivity[%d] upThreshold[%d] downSensitivity[%d]",
                  static_cast<int>(pIn->bEnable), pIn->nUpSensitivity, pIn->nUpThreshold, pIn->nDownSensitivity);
        return NET_E_INVALID_PARAM;
    }

    Alarm::AudioAnomaly_S stCfg;
    TvSdkConvert::ToAudioAnomaly(*pIn, stCfg);

    /* 解析任务 Return：参数类错误映射为 NET_E_INVALID_PARAM，其它失败映射为设置失败。 */
    return tvsdk_set_event_config(AC_SET_AUDIO_ANOMALY_DETECT_INFO, Convert::to_string(stCfg));
}

/**
 * @brief 执行 IPC 获取命令并提取告警配置数据。
 * @author ITC
 * @param [in] nActionCode IPC 获取命令号。
 * @param [out] strDataJson 获取成功后返回的 Data JSON 字符串。
 * @return 成功返回 NET_E_SUCCEED，否则返回获取配置失败码。
 */
static NET_COMMON_ECODE_E get_alarm_config_data(INT32 nActionCode, std::string& strDataJson)
{
    std::string strResultJson;
    if (execute_get_result(nActionCode, "{}", strResultJson) != 0 || strResultJson.empty())
    {
        return NET_E_GET_CFG_FAILED;
    }

    INT32 nTaskResult = ERR;
    Json::get(strResultJson.c_str(), "Return", nTaskResult);
    if (nTaskResult != OK)
    {
        return NET_E_GET_CFG_FAILED;
    }

    strDataJson = normalize_data_json(strResultJson);
    return strDataJson.empty() ? NET_E_GET_CFG_FAILED : NET_E_SUCCEED;
}

/**
 * @brief 执行 IPC 设置命令以保存告警配置数据。
 * @author ITC
 * @param [in] nActionCode IPC 设置命令号。
 * @param [in] strDataJson 待设置的 Data JSON 字符串。
 * @return 成功返回 NET_E_SUCCEED，否则返回设置配置失败码。
 */
static NET_COMMON_ECODE_E set_alarm_config_data(INT32 nActionCode, const std::string& strDataJson)
{
    if (!s_taskManage || strDataJson.empty())
    {
        return NET_E_SET_CFG_FAILED;
    }

    return tvsdk_set_event_config(nActionCode, strDataJson);
}
/**
 * @brief 获取 IPC 的声音告警配置。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与查询。
 * @param [out] pOutBuffer 用于接收 NET_AudibleAlarmInfo_S 配置的缓冲区。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E cb_get_audible_alarm_info(INT32 nChannelId, LPVOID pOutBuffer)
{
    (void)nChannelId;
    if (!pOutBuffer)
    {
        return NET_E_NULL_POINT;
    }

    pNET_AudibleAlarmInfo_S pOutput = static_cast<pNET_AudibleAlarmInfo_S>(pOutBuffer);
    std::memset(pOutput, 0, sizeof(*pOutput));
    std::string strDataJson;
    const NET_COMMON_ECODE_E enResult = get_alarm_config_data(AC_GET_AUDIBLE_ALARM_INFO, strDataJson);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }

    Alarm::SoundOutputAlarm_S stAlarmInfo;
    Convert::to_struct(strDataJson, stAlarmInfo);
    TvSdkConvert::FillAudibleAlarmInfo(stAlarmInfo, *pOutput);
    //pOutput->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 设置 IPC 的声音告警配置。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与设置。
 * @param [in] pInBuffer 指向 NET_AudibleAlarmInfo_S 配置的输入缓冲区。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E cb_set_audible_alarm_info(INT32 nChannelId, LPVOID pInBuffer)
{
    (void)nChannelId;
    if (!pInBuffer)
    {
        return NET_E_NULL_POINT;
    }

    const pNET_AudibleAlarmInfo_S pInput = static_cast<pNET_AudibleAlarmInfo_S>(pInBuffer);
    if (!is_valid_audible_alarm_info(*pInput))
    {
        return NET_E_INVALID_PARAM;
    }

    Alarm::SoundOutputAlarm_S stAlarmInfo;
    TvSdkConvert::ToAudibleAlarm(*pInput, stAlarmInfo);
    std::string strDataJson = Convert::to_string(stAlarmInfo);
    return set_alarm_config_data(AC_SET_AUDIBLE_ALARM_INFO, strDataJson);
}

/**
 * @brief 获取 IPC 的声音告警自定义音频列表。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与查询。
 * @param [out] pOutBuffer 用于接收 NET_AudibleAlarmCustomAudioList_S 的缓冲区。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E cb_get_audible_alarm_custom_info(INT32 nChannelId, LPVOID pOutBuffer)
{
    (void)nChannelId;
    if (!pOutBuffer)
    {
        return NET_E_NULL_POINT;
    }

    pNET_AudibleAlarmCustomAudioList_S pOutput = static_cast<pNET_AudibleAlarmCustomAudioList_S>(pOutBuffer);
    std::memset(pOutput, 0, sizeof(*pOutput));

    std::string strDataJson;
    const NET_COMMON_ECODE_E enResult = get_alarm_config_data(AC_GET_AUDIO_CUSTOM_INFO, strDataJson);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }

    std::vector<Alarm::CustomAudio_S> stAudioList;
    Convert::to_struct(strDataJson, stAudioList);
    TvSdkConvert::FillAudibleAlarmCustomList(stAudioList, *pOutput);
    return NET_E_SUCCEED;
}

/**
 * @brief 编辑、试听、删除 IPC 的声音告警自定义音频。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与设置。
 * @param [in] pInBuffer 指向 NET_AudibleAlarmCustomOperation_S 的输入缓冲区。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E cb_edit_audible_alarm_custom_info(INT32 nChannelId, LPVOID pInBuffer)
{
    (void)nChannelId;
    if (!pInBuffer)
    {
        return NET_E_NULL_POINT;
    }

    const pNET_AudibleAlarmCustomOperation_S pInput = static_cast<pNET_AudibleAlarmCustomOperation_S>(pInBuffer);
    if (!is_valid_audible_alarm_custom_edit_info(*pInput))
    {
        return NET_E_INVALID_PARAM;
    }

    Alarm::CustomOperation_S stOperation;
    TvSdkConvert::ToAudibleAlarmCustomOperation(*pInput, stOperation);
    const std::string strDataJson = Convert::to_string(stOperation);
    return set_alarm_config_data(AC_EDIT_AUDIO_CUSTOM_INFO, strDataJson);
}

/**
 * @brief 新增 IPC 的声音告警自定义音频。
 * @details 由 IPC 业务把已上传的文件从上传目录归档到配置目录，并写入声音告警配置。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与设置。
 * @param [in] pInBuffer 指向 NET_AudibleAlarmCustomOperation_S 的输入缓冲区。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E cb_add_audible_alarm_custom_info(INT32 nChannelId, LPVOID pInBuffer)
{
    (void)nChannelId;
    if (!pInBuffer)
    {
        return NET_E_NULL_POINT;
    }

    const pNET_AudibleAlarmCustomOperation_S pInput = static_cast<pNET_AudibleAlarmCustomOperation_S>(pInBuffer);
    if (!is_valid_audible_alarm_custom_add_info(*pInput))
    {
        return NET_E_INVALID_PARAM;
    }

    Alarm::CustomOperation_S stOperation;
    TvSdkConvert::ToAudibleAlarmCustomOperation(*pInput, stOperation);
    const std::string strDataJson = Convert::to_string(stOperation);
    return set_alarm_config_data(AC_SET_AUDIO_CUSTOM_INFO, strDataJson);
}

/**
 * @brief 获取 IPC 的全部报警输入配置。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与查询。
 * @param [out] pOutBuffer 用于接收 NET_AlarmInputInfoList_S 配置的缓冲区。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E cb_get_alarm_input_info(INT32 nChannelId, LPVOID pOutBuffer)
{
    (void)nChannelId;
    if (!pOutBuffer)
    {
        return NET_E_NULL_POINT;
    }

    pNET_AlarmInputInfoList_S pOutput = static_cast<pNET_AlarmInputInfoList_S>(pOutBuffer);
    std::memset(pOutput, 0, sizeof(*pOutput));
    std::string strDataJson;
    const NET_COMMON_ECODE_E enResult = get_alarm_config_data(AC_GET_ALARM_INPUT_INFO, strDataJson);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }

    std::set<Alarm::IoInputInfo_S> stAlarmInputs;
    Convert::to_struct(strDataJson, stAlarmInputs);
    TvSdkConvert::FillAlarmInputInfoList(stAlarmInputs, *pOutput);
    //pOutput->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 设置 IPC 的一路报警输入配置。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与设置。
 * @param [in] pInBuffer 指向 NET_AlarmInputInfo_S 配置的输入缓冲区。
 * @return 保存成功返回 NET_E_SUCCEED，参数错误返回 NET_E_INVALID_PARAM，不支持返回 NET_E_NOT_SUPPORT，其余失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_alarm_input_info(INT32 nChannelId, LPVOID pInBuffer)
{
    (void)nChannelId;
    if (!pInBuffer)
    {
        return NET_E_NULL_POINT;
    }

    const pNET_AlarmInputInfo_S pInput = static_cast<pNET_AlarmInputInfo_S>(pInBuffer);
    if (!is_valid_alarm_input_info(*pInput))
    {
        return NET_E_INVALID_PARAM;
    }

    /* 预读对应通道，仅覆盖 SDK 暴露字段，保留全景图、目标图等 IPC 私有联动。 */
    std::string strCurrentJson;
    if (get_alarm_config_data(AC_GET_ALARM_INPUT_INFO, strCurrentJson) != NET_E_SUCCEED)
    {
        return NET_E_SET_CFG_FAILED;
    }
    std::set<Alarm::IoInputInfo_S> stCurrentInputs;
    Convert::to_struct(strCurrentJson, stCurrentInputs);
    const auto itCurrent = std::find_if(stCurrentInputs.begin(), stCurrentInputs.end(),
        [pInput](const Alarm::IoInputInfo_S& stInput)
        {
            return stInput.nIoNumer == pInput->nAlarmNumber;
        });
    if (itCurrent == stCurrentInputs.end())
    {
        return NET_E_INVALID_PARAM;
    }
    Alarm::IoInputInfo_S stAlarmInput = *itCurrent;
    TvSdkConvert::ToAlarmInputInfo(*pInput, stAlarmInput);
    std::string strDataJson = Convert::to_string(stAlarmInput);
    std::string strResult;
    if (execute_get_result(AC_SET_ALARM_INPUT_INFO, wrap_data_json(strDataJson), strResult) != OK)
    {
        return NET_E_SET_CFG_FAILED;
    }
    int nResult = ERR;
    if (strResult.empty() || !Json::get(strResult.c_str(), "Return", nResult))
    {
        return NET_E_SET_CFG_FAILED;
    }
    if (nResult == ERR_PARAM || nResult == ERR_WEB_PARAM)
    {
        return NET_E_INVALID_PARAM;
    }
    if (nResult == ERR_WEB_NOT_SUPPORT)
    {
        return NET_E_NOT_SUPPORT;
    }
    return nResult == OK ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
}

/**
 * @brief 获取 IPC 的全部报警输出配置。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与查询。
 * @param [out] pOutBuffer 用于接收 NET_AlarmOutputInfoList_S 配置的缓冲区。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E cb_get_alarm_output_info(INT32 nChannelId, LPVOID pOutBuffer)
{
    (void)nChannelId;
    if (!pOutBuffer)
    {
        return NET_E_NULL_POINT;
    }

    pNET_AlarmOutputInfoList_S pOutput = static_cast<pNET_AlarmOutputInfoList_S>(pOutBuffer);
    std::memset(pOutput, 0, sizeof(*pOutput));
    std::string strDataJson;
    const NET_COMMON_ECODE_E enResult = get_alarm_config_data(AC_GET_ALARM_OUTPUT_INFO, strDataJson);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }

    std::set<Alarm::IoOutputInfo_S> stAlarmOutputs;
    Convert::to_struct(strDataJson, stAlarmOutputs);
    TvSdkConvert::FillAlarmOutputInfoList(stAlarmOutputs, *pOutput);
    //pOutput->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 设置 IPC 的一路报警输出配置。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与设置。
 * @param [in] pInBuffer 指向 NET_AlarmOutputInfo_S 配置的输入缓冲区。
 * @return IPC 保存成功返回 NET_E_SUCCEED，参数错误返回 NET_E_INVALID_PARAM，不支持返回 NET_E_NOT_SUPPORT，其余失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_alarm_output_info(INT32 nChannelId, LPVOID pInBuffer)
{
    (void)nChannelId;
    if (!pInBuffer)
    {
        return NET_E_NULL_POINT;
    }

    const pNET_AlarmOutputInfo_S pInput = static_cast<pNET_AlarmOutputInfo_S>(pInBuffer);
    if (!is_valid_alarm_output_info(*pInput))
    {
        return NET_E_INVALID_PARAM;
    }

    Alarm::IoOutputInfo_S stAlarmOutput{};
    TvSdkConvert::ToAlarmOutputInfo(*pInput, stAlarmOutput);
    std::string strDataJson = Convert::to_string(stAlarmOutput);
    std::string strResult;
    if (execute_get_result(AC_SET_ALARM_OUTPUT_INFO, wrap_data_json(strDataJson), strResult) != OK)
    {
        return NET_E_SET_CFG_FAILED;
    }
    int nResult = ERR;
    if (strResult.empty() || !Json::get(strResult.c_str(), "Return", nResult))
    {
        return NET_E_SET_CFG_FAILED;
    }
    if (nResult == ERR_PARAM || nResult == ERR_WEB_PARAM)
    {
        return NET_E_INVALID_PARAM;
    }
    if (nResult == ERR_WEB_NOT_SUPPORT)
    {
        return NET_E_NOT_SUPPORT;
    }
    return nResult == OK ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
}

/**
 * @brief 获取 IPC 的闪光灯告警配置。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与查询。
 * @param [out] pOutBuffer 用于接收 NET_FlashingLightAlarmInfo_S 配置的缓冲区。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E cb_get_flashing_light_alarm_info(INT32 nChannelId, LPVOID pOutBuffer)
{
    (void)nChannelId;
    if (!pOutBuffer)
    {
        return NET_E_NULL_POINT;
    }

    pNET_FlashingLightAlarmInfo_S pOutput = static_cast<pNET_FlashingLightAlarmInfo_S>(pOutBuffer);
    std::memset(pOutput, 0, sizeof(*pOutput));
    std::string strDataJson;
    const NET_COMMON_ECODE_E enResult = get_alarm_config_data(AC_GET_FLASHING_LIGHT_ALARM_INFO, strDataJson);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }

    Alarm::FlashInfo_S stAlarmInfo;
    Convert::to_struct(strDataJson, stAlarmInfo);
    TvSdkConvert::FillFlashingLightAlarmInfo(stAlarmInfo, *pOutput);
    //pOutput->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 设置 IPC 的闪光灯告警配置。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与设置。
 * @param [in] pInBuffer 指向 NET_FlashingLightAlarmInfo_S 配置的输入缓冲区。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E cb_set_flashing_light_alarm_info(INT32 nChannelId, LPVOID pInBuffer)
{
    (void)nChannelId;
    if (!pInBuffer)
    {
        return NET_E_NULL_POINT;
    }

    const pNET_FlashingLightAlarmInfo_S pInput = static_cast<pNET_FlashingLightAlarmInfo_S>(pInBuffer);
    if (!is_valid_flashing_light_alarm_info(*pInput))
    {
        return NET_E_INVALID_PARAM;
    }

    Alarm::FlashInfo_S stAlarmInfo;
    TvSdkConvert::ToFlashingLightAlarm(*pInput, stAlarmInfo);
    std::string strDataJson = Convert::to_string(stAlarmInfo);
    return set_alarm_config_data(AC_SET_FLASHING_LIGHT_ALARM_INFO, strDataJson);
}

/**
 * @brief 汇总当前编译单元的 PIR 结构布局及七天布防时间，只读访问配置。
 * @param [in] stInfo 当前请求对应的 PIR 配置。
 * @param [out] 无。
 * @return 返回诊断文本，时间段读取数量限制在实际数组容量内。
 */
static std::string build_pir_schedule_diagnostic(const NET_PirAlarmInfo_S& stInfo)
{
    const NET_AlarmSchedule_S& stSchedule = stInfo.stAlarmSchedule;
    const size_t uDayCount = sizeof(stSchedule.astTimeSection) / sizeof(stSchedule.astTimeSection[0]);
    const size_t uSectionMax = sizeof(stSchedule.astTimeSection[0]) / sizeof(stSchedule.astTimeSection[0][0]);
    /* 使用请求内的局部缓冲区汇总数据，避免逐天日志被限流或与其他请求交错。 */
    std::ostringstream stText;
    stText << "config=" << static_cast<const void*>(&stInfo)
           << " pir_size=" << sizeof(NET_PirAlarmInfo_S)
           << " sched_size=" << sizeof(NET_AlarmSchedule_S)
           << " time_size=" << sizeof(NET_SchedTime_S)
           << " day_stride=" << sizeof(stSchedule.astTimeSection[0])
           << " days=" << uDayCount << " sections=" << uSectionMax
           << " sched_offset=" << offsetof(NET_PirAlarmInfo_S, stAlarmSchedule)
           << " array_offset=" << offsetof(NET_AlarmSchedule_S, astTimeSection)
           << " end_hour_offset=" << offsetof(NET_SchedTime_S, nEndHour);
    for (size_t uDay = 0; uDay < uDayCount; ++uDay)
    {
        const INT32 nRawCount = stSchedule.uTimeSectionCount[uDay];
        const INT32 nReadCount = std::max<INT32>(0, std::min<INT32>(nRawCount, static_cast<INT32>(uSectionMax)));
        stText << " | day=" << uDay << " count=" << nRawCount;
        for (INT32 nSection = 0; nSection < nReadCount; ++nSection)
        {
            const NET_SchedTime_S& stTime = stSchedule.astTimeSection[uDay][nSection];
            stText << " section=" << nSection
                   << " time=" << stTime.nStartHour << ':' << stTime.nStartMinute
                   << "->" << stTime.nEndHour << ':' << stTime.nEndMinute;
        }
    }
    return stText.str();
}

/**
 * @brief 获取 IPC 的 PIR 告警配置。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与查询。
 * @param [out] pOutBuffer 用于接收 NET_PirAlarmInfo_S 配置的缓冲区。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E cb_get_pir_alarm_info(INT32 nChannelId, LPVOID pOutBuffer)
{
    (void)nChannelId;
    if (!pOutBuffer)
    {
        return NET_E_NULL_POINT;
    }

    pNET_PirAlarmInfo_S pOutput = static_cast<pNET_PirAlarmInfo_S>(pOutBuffer);
    std::memset(pOutput, 0, sizeof(*pOutput));
    std::string strDataJson;
    const NET_COMMON_ECODE_E enResult = get_alarm_config_data(AC_GET_PIR_ALARM_INFO, strDataJson);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }

    Alarm::PirAlarmInfo_S stAlarmInfo;
    Convert::to_struct(strDataJson, stAlarmInfo);
    TvSdkConvert::FillPirAlarmInfo(stAlarmInfo, *pOutput);
    /* 获取缓冲区回填完成后才读取数据，避免在回调入口打印未初始化输出。 */
    const std::string strDiagnostic = build_pir_schedule_diagnostic(*pOutput);
    dlog_info("[PIR-SCHED][IPC_GET_READY] channel=%d %s", nChannelId, strDiagnostic.c_str());
    //pOutput->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 设置 IPC 的 PIR 告警配置。
 * @author ITC
 * @param [in] nChannelId 设备通道标识，本配置为设备级配置，不参与设置。
 * @param [in] pInBuffer 指向 NET_PirAlarmInfo_S 配置的输入缓冲区。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E cb_set_pir_alarm_info(INT32 nChannelId, LPVOID pInBuffer)
{
    (void)nChannelId;
    if (!pInBuffer)
    {
        return NET_E_NULL_POINT;
    }

    const pNET_PirAlarmInfo_S pInput = static_cast<pNET_PirAlarmInfo_S>(pInBuffer);
    /* 在校验和 IPC 数据转换之前记录 SDK 原始输入，不改变设置结果。 */
    const std::string strDiagnostic = build_pir_schedule_diagnostic(*pInput);
    dlog_info("[PIR-SCHED][IPC_SET_ENTRY] channel=%d %s", nChannelId, strDiagnostic.c_str());
    if (!is_valid_pir_alarm_info(*pInput))
    {
        return NET_E_INVALID_PARAM;
    }

    Alarm::PirAlarmInfo_S stAlarmInfo;
    TvSdkConvert::ToPirAlarmInfo(*pInput, stAlarmInfo);
    std::string strDataJson = Convert::to_string(stAlarmInfo);
    return set_alarm_config_data(AC_SET_PIR_ALARM_INFO, strDataJson);
}

/*
 * 获取指定通道和码流的 RTSP 地址。
 *
 * @param [in,out] pInfo 输入通道号和码流索引，输出对应的 RTSP 地址。
 * @return 成功返回 NET_E_SUCCEED，参数无效或地址获取失败时返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_get_rtsp_url(pNET_RtspUrlInfo_S pInfo)
{
    if (!pInfo)
    {
        return NET_E_INVALID_PARAM;
    }

    const INT32 nChannelId = pInfo->uChannel;
    const INT32 nStreamIndex = pInfo->uStreamIndex;
    std::memset(pInfo, 0, sizeof(*pInfo));
    pInfo->uChannel = nChannelId;
    pInfo->uStreamIndex = nStreamIndex;

    INT32 nRtspChannel = -1;
    switch (nStreamIndex)
    {
    case NET_LIVE_STREAM_INDEX_MAIN:
        nRtspChannel = RTSP_CHN_MAIN;
        break;
    case NET_LIVE_STREAM_INDEX_AUX:
        nRtspChannel = RTSP_CHN_SUB;
        break;
    default:
        dlog_error("GetRtspUrl不支持的码流索引 channel:%d stream:%d", nChannelId, nStreamIndex);
        return NET_E_INVALID_PARAM;
    }

    dlog_info("GetRtspUrl请求 channel:%d stream:%d 映射rtspChn:%d",
              nChannelId,
              nStreamIndex,
              nRtspChannel);

    const char *pRtspUrl = CRtspServer::instance()->getRtspUrl(nRtspChannel, false);
    if (!pRtspUrl || pRtspUrl[0] == '\0')
    {
        dlog_error("GetRtspUrl获取失败 channel:%d stream:%d rtspChn:%d",
                   nChannelId,
                   nStreamIndex,
                   nRtspChannel);
        return NET_E_GET_CFG_FAILED;
    }

    std::strncpy(pInfo->szRtspUrl, pRtspUrl, sizeof(pInfo->szRtspUrl) - 1);
    pInfo->szRtspUrl[sizeof(pInfo->szRtspUrl) - 1] = '\0';
    return NET_E_SUCCEED;
}

/* --------------------------- 获取升级状态 --------------------------- */

static NET_COMMON_ECODE_E cb_get_upgrade_status(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_UpgradeStatus_S pOut = (pNET_UpgradeStatus_S)lpOutBuffer;
    std::string outJson;
    if (execute_get_result(AC_GET_UPGRADE_STATUS, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    ::System::UpgradeStatus_S stCfg;
    const std::string strJson = normalize_data_json(outJson);
    if (strJson.empty())
        return NET_E_GET_CFG_FAILED;
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillUpgradeStatus(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/* --------------------------- 设置升级包路径后进行升级 --------------------------- */

static NET_COMMON_ECODE_E cb_set_upgrade(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    if (!s_taskManage)
        return NET_E_SET_CFG_FAILED;

    const NET_UpgradeInfo_S *pIn = (const NET_UpgradeInfo_S *)lpInBuffer;
    ::System::UpgradeInfo_S stCfg;
    TvSdkConvert::ToUpgradeInfo(*pIn, stCfg);
    const std::string reqPath = stCfg.strUpgradePath;
    stCfg.strUpgradePath = normalize_upgrade_local_path(stCfg.strUpgradePath);
    if (reqPath.empty())
        dlog_info("[TVSDK][Upgrade] request path empty, use default dir=%s", kDefaultUpgradeDir);
    if (!is_valid_upgrade_path(stCfg.strUpgradePath))
    {
        dlog_warn("[TVSDK][Upgrade] invalid path");
        return NET_E_INVALID_PARAM;
    }

    const std::string strLocalPath = stCfg.strUpgradePath;
    std::string strRelativePath;
    if (!to_upload_relative_path(strLocalPath, strRelativePath))
    {
        dlog_warn("[TVSDK][Upgrade] path outside upload dir, reject: %s", strLocalPath.c_str());
        return NET_E_INVALID_PARAM;
    }
    stCfg.strUpgradePath = strRelativePath;
    dlog_info("[TVSDK][Upgrade] recv local-path=%s, exec-name=%s",
              strLocalPath.c_str(), stCfg.strUpgradePath.c_str());

    return tvsdk_set_event_config(AC_DO_UPGRADE, Convert::to_string(stCfg));
}

/* --------------------------- 获取升级包版本 --------------------------- */

static NET_COMMON_ECODE_E cb_get_upgrade_version(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    /* 本命令语义为「获取设备升级版本信息」，直接取设备当前固件版本。
       原先经 AC_CHECK_UPGRADE 查询，但该命令的 Task 是「检查是否有新版本」的占位实现，
       恒返回 ERR_CHECK_UPGRADE(-35)，此处会因 Return 非零而判定失败并返回获取配置失败。 */
    pNET_UpgradeVersion_S pOut = (pNET_UpgradeVersion_S)lpOutBuffer;
    ::System::DeviceInfo_S stDeviceInfo;
    if (SystemManage::instance()->get_device_info(stDeviceInfo) != 0)
        return NET_E_GET_CFG_FAILED;

    ::System::UpgradeVersion_S stCfg;
    stCfg.strVersion = stDeviceInfo.systemVersion;
    TvSdkConvert::FillUpgradeVersion(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/* --------------------------- 获取抓图计划信息 --------------------------- */

static NET_COMMON_ECODE_E cb_get_capture_plan_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_CapturePlanInfo_S pOut = (pNET_CapturePlanInfo_S)lpOutBuffer;
    std::string outJson;
    if (execute_get_result(AC_GET_CAPTURE_PLAN_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Capture_NS::CapturePlan_S stCfg;
    const std::string strJson = normalize_data_json(outJson);
    if (strJson.empty())
        return NET_E_GET_CFG_FAILED;
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillCapturePlan(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/* --------------------------- 设置抓图计划信息 --------------------------- */

/*
 * @brief 校验抓图计划的时间段是否合法。
 * @param [in] stPlan SDK 传入的抓图计划。
 * @return 每个已配置时间段的开始时间均早于结束时间时返回 true。
 */
static bool is_valid_capture_plan(const NET_CapturePlanInfo_S &stPlan)
{
    for (size_t i = 0; i < NET_PLAN_DAY_NUM_AWEEK; ++i)
    {
        const NET_CaptureDaySchedule_S &stDay = stPlan.astDaySchedules[i];
        size_t unTimeCount = stDay.udwTimeCount;
        if (unTimeCount > NET_PLAN_TIME_SECTION_NUM_ADAY)
        {
            unTimeCount = NET_PLAN_TIME_SECTION_NUM_ADAY;
        }

        for (size_t j = 0; j < unTimeCount; ++j)
        {
            if (stDay.astTimes[j].nStartTime >= stDay.astTimes[j].nEndTime)
            {
                return false;
            }
        }
    }
    return true;
}

static NET_COMMON_ECODE_E cb_set_capture_plan_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_CapturePlanInfo_S *pIn = (const NET_CapturePlanInfo_S *)lpInBuffer;
    if (!is_valid_capture_plan(*pIn))
    {
        dlog_warn("TVSDK设置抓图计划被拒绝：开始时间必须小于结束时间");
        return NET_E_INVALID_PARAM;
    }

    Capture_NS::CapturePlan_S stCfg;
    TvSdkConvert::ToCapturePlan(*pIn, stCfg);

    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_CAPTURE_PLAN_INFO, inJson);
}

/* --------------------------- 获取抓图参数信息 --------------------------- */

static NET_COMMON_ECODE_E cb_get_capture_param_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_CaptureParamInfo_S pOut = (pNET_CaptureParamInfo_S)lpOutBuffer;
    std::string outJson;
    if (execute_get_result(AC_GET_CAPTURE_PARAM_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Capture_NS::CaptureParam_S stCfg;
    const std::string strJson = normalize_data_json(outJson);
    if (strJson.empty())
        return NET_E_GET_CFG_FAILED;
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillCaptureParam(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/* --------------------------- 设置抓图参数信息 --------------------------- */

/*
 * @brief 读取设备当前抓图参数，供设置前比对只读字段。
 * @author Codex
 * @param [out] stOut 接收当前抓图参数。
 * @return 成功返回 NET_E_SUCCEED，否则返回相应错误码。
 */
static NET_COMMON_ECODE_E get_current_capture_param(NET_CaptureParamInfo_S &stOut)
{
    std::string outJson;
    if (execute_get_result(AC_GET_CAPTURE_PARAM_INFO, "{}", outJson) != 0 || outJson.empty())
    {
        return NET_E_GET_CFG_FAILED;
    }

    int nRet = -1;
    if (!Json::get(outJson.c_str(), "Return", nRet) || nRet != 0)
    {
        return NET_E_GET_CFG_FAILED;
    }

    Capture_NS::CaptureParam_S stCfg;
    const std::string strJson = normalize_data_json(outJson);
    if (strJson.empty())
    {
        return NET_E_GET_CFG_FAILED;
    }
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillCaptureParam(stCfg, stOut);
    stOut.uChannel = 0;
    return NET_E_SUCCEED;
}

/*
 * @brief 比对 SDK 传入与设备当前的只读抓图字段。
 * @author Codex
 * @param [in] stIn SDK 传入的抓图配置。
 * @param [in] stCurrent 设备当前抓图配置。
 * @return 只读字段（图片格式/分辨率/图片质量）完全一致返回 true，否则返回 false。
 */
static bool is_capture_readonly_fields_unchanged(const NET_CaptureConfig_S &stIn,
                                                 const NET_CaptureConfig_S &stCurrent)
{
    return stIn.enPictureFormat == stCurrent.enPictureFormat &&
           stIn.nWidth == stCurrent.nWidth &&
           stIn.nHeight == stCurrent.nHeight &&
           stIn.enImageQuality == stCurrent.enImageQuality;
}

/*
 * @brief 校验抓图参数并等待任务的真实设置结果。
 * @author Codex
 * @param [in] dwChannelID 请求通道号，IPC 不使用该字段。
 * @param [in] lpInBuffer SDK 抓图参数结构体，只读借用。
 * @param [out] 无。
 * @return 参数错误返回 NET_E_INVALID_PARAM，成功返回 NET_E_SUCCEED，其他失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_capture_param_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }

    const NET_CaptureParamInfo_S *pIn = static_cast<const NET_CaptureParamInfo_S *>(lpInBuffer);
    if (!is_valid_capture_config(pIn->stCaptureTimingConfig) ||
        !is_valid_capture_config(pIn->stCaptureEventConfig))
    {
        return NET_E_INVALID_PARAM;
    }

    /* 图片格式、分辨率与图片质量由设备侧固定，不接受 SDK 修改：
     * 与设备当前值不一致时直接拒绝，避免 NVR 覆盖设备侧参数。 */
    NET_CaptureParamInfo_S stCurrent = {};
    const NET_COMMON_ECODE_E enCurrentRet = get_current_capture_param(stCurrent);
    if (enCurrentRet != NET_E_SUCCEED)
    {
        dlog_warn("TVSDK设置抓图参数前读取当前配置失败: ret[%d]", enCurrentRet);
        return enCurrentRet;
    }
    if (!is_capture_readonly_fields_unchanged(pIn->stCaptureTimingConfig, stCurrent.stCaptureTimingConfig) ||
        !is_capture_readonly_fields_unchanged(pIn->stCaptureEventConfig, stCurrent.stCaptureEventConfig))
    {
        dlog_warn("TVSDK设置抓图参数被拒绝：图片格式/分辨率/图片质量不允许修改");
        return NET_E_INVALID_PARAM;
    }

    Capture_NS::CaptureParam_S stCfg = {};
    TvSdkConvert::ToCaptureParam(*pIn, stCfg);

    /* 读取任务的业务结果，避免把任务执行完成误报为配置设置成功。 */
    std::string strResult = {};
    const std::string strRequest = wrap_data_json(Convert::to_string(stCfg));
    if ((execute_get_result(AC_SET_CAPTURE_PARAM_INFO, strRequest, strResult) != 0) || strResult.empty())
    {
        return NET_E_SET_CFG_FAILED;
    }
    int nResult = ERR;
    if (!Json::get(strResult.c_str(), "Return", nResult))
    {
        return NET_E_SET_CFG_FAILED;
    }
    if (nResult == ERR_WEB_PARAM)
    {
        return NET_E_INVALID_PARAM;
    }
    return (nResult == 0) ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
}

/* --------------------------- 设置抓图参数信息 --------------------------- */

typedef struct _IspPayload_S_
{
    bool bAllScene;
    ISP::AllSceneParams_S stAllScene;
    ISP::SceneParams_S stScene;
} IspPayload_S;

/* --------------------------- ISP相关信息 --------------------------- */

static NET_COMMON_ECODE_E cb_get_exposure_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_ExposureInfo_S pOut = (pNET_ExposureInfo_S)lpOutBuffer;
    std::string strJson;
    std::string outJson;
    if (execute_get_result(AC_GET_EXPOSURE_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if(nRet != 0)
        return NET_E_GET_CFG_FAILED;
    ISP::ExposureAttr_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillExposureInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_exposure_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    
    const NET_ExposureInfo_S *pIn = (const NET_ExposureInfo_S *)lpInBuffer;
    ISP::ExposureAttr_S stCfg;
    TvSdkConvert::ToExposureAttr(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_EXPOSURE_INFO, Convert::to_string(stCfg));
}

static NET_COMMON_ECODE_E cb_get_daynight_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_DayNightInfo_S pOut = (pNET_DayNightInfo_S)lpOutBuffer;
    std::string strJson;
    std::string outJson;
    if (execute_get_result(AC_GET_DAY_NIGHT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    
    Json::get(outJson.c_str(), "Return", nRet);
    if(nRet != 0)
        return NET_E_GET_CFG_FAILED;
    ISP::DayNightAttr_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillDayNightInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 设置日夜转换配置，等待 IPC 业务结果，禁止将任务入队成功误报为保存成功。
 * @param [in] dwChannelID SDK 通道号，当前设备使用单通道配置。
 * @param [in] lpInBuffer NET_DayNightInfo_S 配置指针。
 * @param [out] 无。
 * @return 保存成功返回 NET_E_SUCCEED，参数非法返回 NET_E_INVALID_PARAM，其余失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_daynight_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }
    
    const NET_DayNightInfo_S *pIn = (const NET_DayNightInfo_S *)lpInBuffer;
    if (!is_valid_daynight_config(*pIn))
    {
        return NET_E_INVALID_PARAM;
    }
    ISP::DayNightAttr_S stCfg;
    TvSdkConvert::ToDayNightAttr(*pIn, stCfg);
    std::string strResultJson = {};
    if (execute_get_result(AC_SET_DAY_NIGHT_INFO, wrap_data_json(Convert::to_string(stCfg)), strResultJson) != OK ||
        strResultJson.empty())
    {
        return NET_E_SET_CFG_FAILED;
    }
    int nResult = -1;
    if (!Json::get(strResultJson.c_str(), "Return", nResult))
    {
        return NET_E_SET_CFG_FAILED;
    }
    if (nResult == ERR_PARAM || nResult == ERR_WEB_PARAM)
    {
        return NET_E_INVALID_PARAM;
    }
    return (nResult == OK) ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
}

static NET_COMMON_ECODE_E cb_get_backlight_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_BackLightInfo_S pOut = (pNET_BackLightInfo_S)lpOutBuffer;
    std::string strJson;
    std::string outJson;
    if (execute_get_result(AC_GET_BACK_LIGHT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    
    Json::get(outJson.c_str(), "Return", nRet);
    if(nRet != 0)
        return NET_E_GET_CFG_FAILED;
    ISP::BackLightArrt_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillBackLightInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_backlight_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    
    const NET_BackLightInfo_S *pIn = (const NET_BackLightInfo_S *)lpInBuffer;
    if (!is_valid_backlight_config(*pIn))
    {
        return NET_E_INVALID_PARAM;
    }
    ISP::BackLightArrt_S stCfg;
    TvSdkConvert::ToBackLightAttr(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_BACK_LIGHT_INFO, Convert::to_string(stCfg));
}

static NET_COMMON_ECODE_E cb_get_denoise_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_DenoiseInfo_S pOut = (pNET_DenoiseInfo_S)lpOutBuffer;
    std::string strJson;
    std::string outJson;
    if (execute_get_result(AC_GET_NOISE_REMOVE_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    
    Json::get(outJson.c_str(), "Return", nRet);
    if(nRet != 0)
        return NET_E_GET_CFG_FAILED;
    ISP::DnrAttr_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillDenoiseInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_denoise_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    
    const NET_DenoiseInfo_S *pIn = (const NET_DenoiseInfo_S *)lpInBuffer;
    ISP::DnrAttr_S stCfg;
    TvSdkConvert::ToDnrAttr(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_NOISE_REMOVE_INFO, Convert::to_string(stCfg));
}

static NET_COMMON_ECODE_E cb_get_whitebalance_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_WhiteBalanceInfo_S pOut = (pNET_WhiteBalanceInfo_S)lpOutBuffer;
    std::string strJson;
    std::string outJson;
    if (execute_get_result(AC_GET_WHITE_BALANCE_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    
    Json::get(outJson.c_str(), "Return", nRet);
    if(nRet != 0)
        return NET_E_GET_CFG_FAILED;
    ISP::AwbAttr_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillWhiteBalanceInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_whitebalance_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;
    
    const NET_WhiteBalanceInfo_S *pIn = (const NET_WhiteBalanceInfo_S *)lpInBuffer;
    ISP::AwbAttr_S stCfg;
    TvSdkConvert::ToAwbAttr(*pIn, stCfg);
    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_WHITE_BALANCE_INFO, inJson);
}

#if CAP_AUDIO_OUTPUT
static NET_COMMON_ECODE_E cb_set_talkback_state(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_TalkbackStateInfo_S *pIn = (const NET_TalkbackStateInfo_S *)lpInBuffer;
    Preview::IntercomInfo_S stCfg;
    TvSdkConvert::ToIntercomInfo(*pIn, stCfg);
    if (stCfg.bEnable && stCfg.strUrl.empty())
        stCfg.strSdp = "tvsdk_voicecom";
    if (!stCfg.bEnable && stCfg.strLocalIp.empty())
    {
        // TVSDK VoiceCom 关闭请求可能不携带 LocalIp，补当前对讲IP以通过 preview 的归属校验。
        stCfg.strLocalIp = CPreviewManage::instance()->get_intercom_ip();
    }

    return tvsdk_set_event_config(AC_SET_INTERCOM_INFO, Convert::to_string(stCfg), stCfg.strLocalIp);
}

static NET_COMMON_ECODE_E cb_set_talkback_to_stream(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_TalkbackStreamInfo_S *pIn = (const NET_TalkbackStreamInfo_S *)lpInBuffer;
    Replay::Stream::Info_S stCfg;
    TvSdkConvert::ToReplayStreamInfo(*pIn, stCfg);

    return tvsdk_set_event_config(AC_TO_STREAM_TALKBACK, Convert::to_string(stCfg));
}

static NET_COMMON_ECODE_E cb_get_talkback_from_stream(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_TalkbackStreamInfo_S pOut = (pNET_TalkbackStreamInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_FROM_STREAM_TALKBACK, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Replay::Stream::Info_S stCfg;
    strJson = normalize_data_json(outJson);
    if (strJson.empty())
        return NET_E_GET_CFG_FAILED;
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillTalkbackStreamInfo(stCfg, *pOut);
    //pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_replay_talkback(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_ReplayTalkbackInfo_S *pIn = (const NET_ReplayTalkbackInfo_S *)lpInBuffer;
    Replay::Stream::ReplayRtpInfo_S stCfg;
    TvSdkConvert::ToReplayRtpInfo(*pIn, stCfg);

    return tvsdk_set_event_config(AC_REPLAY_TALKBACK, Convert::to_string(stCfg));
}

#endif /* CAP_AUDIO_OUTPUT */
/*-----------------------------------获取/设置音频配置-------------------------------------*/
static NET_COMMON_ECODE_E cb_get_audio_cfg(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_AudioCfg_S pOut = (pNET_AudioCfg_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_AUDIO_CONFIG, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Audio_NS::AudioConfig_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillAudioCfg(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}
static NET_COMMON_ECODE_E cb_set_audio_cfg(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_AudioCfg_S *pIn = (const NET_AudioCfg_S *)lpInBuffer;

    /* 校验枚举值范围，防止非法值被 toString 的 default 分支静默映射为合法值 */
    if (pIn->enInputType < (INT32)Audio_NS::AudioInputType_E::MICIN ||
        pIn->enInputType > (INT32)Audio_NS::AudioInputType_E::LINEIN)
    {
        dlog_error("音频输入类型[%d]超出范围[0,%d]", pIn->enInputType, (INT32)Audio_NS::AudioInputType_E::LINEIN);
        return NET_E_INVALID_PARAM;
    }
    if (pIn->enOutputType < (INT32)Audio_NS::AudioOutputType_E::SPEAKER ||
        pIn->enOutputType > (INT32)Audio_NS::AudioOutputType_E::MUTE)
    {
        dlog_error("音频输出类型[%d]超出范围[0,%d]", pIn->enOutputType, (INT32)Audio_NS::AudioOutputType_E::MUTE);
        return NET_E_INVALID_PARAM;
    }
    if (pIn->enFormat < (INT32)Audio_NS::AudioFormat_E::G722_1 ||
        pIn->enFormat > (INT32)Audio_NS::AudioFormat_E::MP3)
    {
        dlog_error("音频格式[%d]超出范围[0,%d]", pIn->enFormat, (INT32)Audio_NS::AudioFormat_E::MP3);
        return NET_E_INVALID_PARAM;
    }
    if (pIn->u32InputVolume > 100)
    {
        dlog_error("输入音量[%u]超出范围[0,100]", pIn->u32InputVolume);
        return NET_E_INVALID_PARAM;
    }
    if (pIn->u32OutputVolume > 100)
    {
        dlog_error("输出音量[%u]超出范围[0,100]", pIn->u32OutputVolume);
        return NET_E_INVALID_PARAM;
    }

    Audio_NS::AudioConfig_S stCfg;
    TvSdkConvert::ToAudioConfig(*pIn, stCfg);

    std::string inJson = Convert::to_string(stCfg);
    return tvsdk_set_event_config(AC_SET_AUDIO_CONFIG, inJson);
}

/*-----------------------------------获取/设置进入区域侦测-------------------------------------*/
static NET_COMMON_ECODE_E cb_get_enter_region_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_EnterRegionAlarmInfo_S pOut = (pNET_EnterRegionAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_ENTER_REGION_DETECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::EntranceDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillEnterRegionAlarmInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}
/**
 * @brief 保存进入区域配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_EnterRegionAlarmInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_enter_region_alarm(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_EnterRegionAlarmInfo_S *pConfig = static_cast<const NET_EnterRegionAlarmInfo_S *>(pInBuffer);
    NET_EnterRegionAlarmInfo_S stNormalized = *pConfig;

    /*
     * 数值字段在规则回退之前校验：开关、规则数量、布防时间、联动数量。
     * 进入区域不使用时间阈值，此处不校验该字段。
     */
    if ((stNormalized.bEnable != 0 && stNormalized.bEnable != 1) ||
        stNormalized.uRuleCount < 0 || stNormalized.uRuleCount > TVSDK_IPC_RULE_MAX ||
        !tvsdk_valid_alarm_schedule(stNormalized.stAlarmSchedule) ||
        !tvsdk_valid_linkage_list(stNormalized.stLinkageList))
    {
        dlog_warn("TVSDK 进入区域侦测参数非法: enable[%d] ruleCount[%d]",
                  static_cast<int>(stNormalized.bEnable), stNormalized.uRuleCount);
        return NET_E_INVALID_PARAM;
    }

    /* 逐条校验灵敏度、检测目标、点数与坐标；空区域与未配置区域不在此拦截，保持既有兼容语义。 */
    for (INT32 nIndex = 0; nIndex < stNormalized.uRuleCount; ++nIndex)
    {
        const NET_IntrusionRule_S &stRule = stNormalized.stRule[nIndex];
        const INT32 nPointCapacity = static_cast<INT32>(sizeof(stRule.afPointX) / sizeof(stRule.afPointX[0]));
        if (stRule.uPointCount < 0 || stRule.uPointCount > nPointCapacity ||
            stRule.nSensitivity < 1 || stRule.nSensitivity > 100 ||
            !tvsdk_valid_rule_targets(stRule))
        {
            dlog_warn("TVSDK 进入区域侦测规则[%d]参数非法: pointCount[%d] sensitivity[%d] targetCount[%d]",
                      nIndex, stRule.uPointCount, stRule.nSensitivity, stRule.uDetectionTargetCount);
            return NET_E_INVALID_PARAM;
        }
        for (INT32 nPoint = 0; nPoint < stRule.uPointCount; ++nPoint)
        {
            if (!std::isfinite(stRule.afPointX[nPoint]) || !std::isfinite(stRule.afPointY[nPoint]))
            {
                dlog_warn("TVSDK 进入区域侦测规则[%d]坐标非有限值", nIndex);
                return NET_E_INVALID_PARAM;
            }
        }
    }

    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_ENTER_REGION_DETECT_INFO, cb_get_enter_region_alarm);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::EntranceDetection_S stConfig = {};
    TvSdkConvert::ToEntranceDetection(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_ENTER_REGION_DETECT_INFO, Convert::to_string(stConfig));
}
static NET_COMMON_ECODE_E cb_get_leave_region_alarm(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;
    pNET_LeaveRegionAlarmInfo_S pOut = (pNET_LeaveRegionAlarmInfo_S)lpOutBuffer;

    std::string outJson;
    std::string strJson;
    if (execute_get_result(AC_GET_LEAVE_REGION_DETECT_INFO, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    Alarm::ExitingDetection_S stCfg;
    strJson = normalize_data_json(outJson);
    Convert::to_struct(strJson, stCfg);
    TvSdkConvert::FillLeaveRegionAlarmInfo(stCfg, *pOut);
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}
/*-----------------------------------获取/设置离开区域侦测-------------------------------------*/
/**
 * @brief 保存离开区域配置，保留规则数量及位置，无效规则回退旧值或默认空规则。
 * @author ITC
 * @param [in] nChannelId SDK 通道编号。
 * @param [in] pInBuffer 指向 NET_LeaveRegionAlarmInfo_S 的配置缓冲区。
 * @param [out] 无。
 * @return 成功返回 NET_E_SUCCEED，数量、读取或业务处理失败返回对应错误码。
 */
static NET_COMMON_ECODE_E cb_set_leave_region_alarm(INT32 nChannelId, LPVOID pInBuffer)
{
    if (pInBuffer == nullptr)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_LeaveRegionAlarmInfo_S *pConfig = static_cast<const NET_LeaveRegionAlarmInfo_S *>(pInBuffer);
    NET_LeaveRegionAlarmInfo_S stNormalized = *pConfig;
    const NET_COMMON_ECODE_E enResult = tvsdk_preserve_event_rules(
        nChannelId, stNormalized, AC_SET_LEAVE_REGION_DETECT_INFO, cb_get_leave_region_alarm);
    if (enResult != NET_E_SUCCEED)
    {
        return enResult;
    }
    Alarm::ExitingDetection_S stConfig = {};
    TvSdkConvert::ToExitingDetection(stNormalized, stConfig);
    return tvsdk_set_event_config(AC_SET_LEAVE_REGION_DETECT_INFO, Convert::to_string(stConfig));
}

/**
 * @brief 获取旧版人脸抓拍配置，新人脸能力使用合并配置作为唯一数据源。
 * @param [in] dwChannelID SDK 通道号，沿用 IPC 单通道处理方式。
 * @param [out] lpOutBuffer TVSDK 人脸抓拍结构体。
 * @return 成功返回 NET_E_SUCCEED，空缓冲区或任务失败返回对应错误。
 */
static NET_COMMON_ECODE_E cb_get_face_capture_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
    {
        return NET_E_INVALID_PARAM;
    }
    NET_FaceCaptureInfo_S *pOut = static_cast<NET_FaceCaptureInfo_S *>(lpOutBuffer);

#if CAP_AI_FACE_RECOGNITION
    const int nGetActionCode = AC_GET_FACE_RECOGNITION_INFO;
#else
    const int nGetActionCode = AC_GET_FACE_CAPTURE_INFO;
#endif
    std::string strJson;
    if (!execute_get_success_data(nGetActionCode, "{}", strJson))
    {
        return NET_E_GET_CFG_FAILED;
    }
#if CAP_AI_FACE_RECOGNITION
    Alarm::FaceRecognition_S stFaceRecognitionConfig;
    Convert::to_struct(strJson, stFaceRecognitionConfig);
    TvSdkConvert::FillFaceCaptureInfo(stFaceRecognitionConfig, *pOut);
    dlog_info("TVSDK人脸抓拍获取: action[%d], enable[%d], capture[%d], attribute[%d], dynamic[%d]",
              nGetActionCode, stFaceRecognitionConfig.bEnable, stFaceRecognitionConfig.bCaptureEnable,
              stFaceRecognitionConfig.bAttributeAnalysisEnable, stFaceRecognitionConfig.bDynamicAnalysisEnable);
#else
    Alarm::FaceCapture_S stCaptureConfig;
    Convert::to_struct(strJson, stCaptureConfig);
    TvSdkConvert::FillFaceCaptureInfo(stCaptureConfig, *pOut);
    /* 旧版抓拍链路没有总开关语义，bCaptureEnable 同取抓拍开关 */
    pOut->bCaptureEnable = stCaptureConfig.bEnable ? TRUE : FALSE;
#endif
    pOut->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * @brief 设置旧版人脸抓拍配置，新人脸能力先读取当前配置并保留协议未暴露的开关。
 * @param [in] dwChannelID SDK通道号，沿用单通道设备处理方式。
 * @param [in] lpInBuffer 人脸抓拍配置结构体。
 * @param [out] 无
 * @return 设置成功返回NET_E_SUCCEED，参数错误或业务失败返回对应SDK错误。
 */
static NET_COMMON_ECODE_E cb_set_face_capture_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }
    const NET_FaceCaptureInfo_S *pIn = static_cast<const NET_FaceCaptureInfo_S *>(lpInBuffer);
    /* 人脸识别各开关只接受 0/1 */
    if ((pIn->bEnable != 0 && pIn->bEnable != 1) ||
        (pIn->bCaptureEnable != 0 && pIn->bCaptureEnable != 1) ||
        (pIn->bAttributeAnalysisEnable != 0 && pIn->bAttributeAnalysisEnable != 1) ||
        (pIn->bDynamicAnalysisEnable != 0 && pIn->bDynamicAnalysisEnable != 1) ||
        (pIn->bFaceExpressionEnable != 0 && pIn->bFaceExpressionEnable != 1))
    {
        dlog_warn("TVSDK 人脸识别开关非法: enable[%d] capture[%d] attribute[%d] dynamic[%d] expression[%d]",
                  static_cast<int>(pIn->bEnable), static_cast<int>(pIn->bCaptureEnable),
                  static_cast<int>(pIn->bAttributeAnalysisEnable),
                  static_cast<int>(pIn->bDynamicAnalysisEnable),
                  static_cast<int>(pIn->bFaceExpressionEnable));
        return NET_E_INVALID_PARAM;
    }
#if CAP_AI_FACE_RECOGNITION
    const int nSetActionCode = AC_SET_FACE_RECOGNITION_INFO;
    std::string strCurrentJson;
    if (!execute_get_success_data(AC_GET_FACE_RECOGNITION_INFO, "{}", strCurrentJson))
    {
        dlog_error("TVSDK人脸抓拍设置前获取合并人脸配置失败");
        return NET_E_GET_CFG_FAILED;
    }
    Alarm::FaceRecognition_S stCurrentConfig;
    Convert::to_struct(strCurrentJson, stCurrentConfig);
    Alarm::FaceRecognition_S stUpdatedConfig;
    /* 沿用同步配置任务的读改写路径，不自动启用总开关，也不改变网页专属的分析开关。 */
    TvSdkConvert::ToFaceRecognition(*pIn, stCurrentConfig, stUpdatedConfig);
    const std::string strConfigJson = Convert::to_string(stUpdatedConfig);
#else
    const int nSetActionCode = AC_SET_FACE_CAPTURE_INFO;
    Alarm::FaceCapture_S stCaptureConfig;
    TvSdkConvert::ToFaceCapture(*pIn, stCaptureConfig);
    /* 旧版抓拍链路没有人脸识别总开关语义：Enable 或 CaptureEnable 任一为 1
     * 都视为开启抓拍，兼容只发 Enable 的旧 NVR 与发 CaptureEnable 的新 NVR。 */
    stCaptureConfig.bEnable = (pIn->bEnable == TRUE) || (pIn->bCaptureEnable == TRUE);
    const std::string strConfigJson = Convert::to_string(stCaptureConfig);
#endif
    std::string strResult;
    if (execute_get_result(nSetActionCode, wrap_data_json(strConfigJson), strResult) != 0)
    {
        dlog_error("TVSDK人脸抓拍设置任务执行失败: action[%d]", nSetActionCode);
        return NET_E_SET_CFG_FAILED;
    }
    int nRet = ERR;
    if (strResult.empty() || !Json::get(strResult.c_str(), "Return", nRet))
    {
        dlog_error("TVSDK人脸抓拍设置任务未返回有效业务结果");
        return NET_E_SET_CFG_FAILED;
    }
    if (nRet != OK)
    {
        dlog_warn("TVSDK人脸抓拍设置失败: action[%d], ipc_ret[%d]", nSetActionCode, nRet);
        return (nRet == ERR_WEB_PARAM || nRet == ERR_WEB_REGION)
                   ? NET_E_INVALID_PARAM : NET_E_SET_CFG_FAILED;
    }
#if CAP_AI_FACE_RECOGNITION
    dlog_info("TVSDK人脸抓拍设置成功: action[%d], enable[%d], capture[%d], attribute[%d], dynamic[%d]",
              nSetActionCode, stUpdatedConfig.bEnable, stUpdatedConfig.bCaptureEnable,
              stUpdatedConfig.bAttributeAnalysisEnable, stUpdatedConfig.bDynamicAnalysisEnable);
#endif
    return NET_E_SUCCEED;
}

/* 人脸抓拍叠加配置仍使用原 IPC 任务码，仅将 SDK ABI 迁移为 NET_* 命名。 */
static NET_COMMON_ECODE_E cb_get_face_capture_overlay_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
    {
        return NET_E_INVALID_PARAM;
    }

    std::string outJson;
    if (execute_get_result(AC_GET_FACE_CAPTURE_OVERLAY_INFO_INFO, "{}", outJson) != 0 || outJson.empty())
    {
        return NET_E_GET_CFG_FAILED;
    }

    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
    {
        return NET_E_GET_CFG_FAILED;
    }

    Alarm::OverlayInfo_S stCfg;
    Convert::to_struct(normalize_data_json(outJson), stCfg);
    TvSdkConvert::FillFaceCaptureOverlayInfo(stCfg,
        *static_cast<pNET_FaceCaptureOverlayInfo_S>(lpOutBuffer));
    //static_cast<pNET_FaceCaptureOverlayInfo_S>(lpOutBuffer)->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_face_capture_overlay_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }

    Alarm::OverlayInfo_S stCfg;
    TvSdkConvert::ToFaceCaptureOverlayInfo(
        *static_cast<const NET_FaceCaptureOverlayInfo_S *>(lpInBuffer), stCfg);
    return tvsdk_set_event_config(AC_SET_FACE_CAPTURE_OVERLAY_INFO_INFO, Convert::to_string(stCfg));
}


/* ---------- 安全服务与日志（465-472） ---------- */
static NET_COMMON_ECODE_E cb_get_security_services_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string dataJson;
    if (!execute_get_success_data(AC_GET_SECURITY_SERVICES_INFO, "{}", dataJson))
        return NET_E_GET_CFG_FAILED;

    System::SecurityServices_S stConfig;
    Convert::to_struct(dataJson, stConfig);
    TvSdkConvert::FillSecurityServicesInfo(stConfig,
                                           *static_cast<pNET_SecurityServicesInfo_S>(lpOutBuffer));
    static_cast<pNET_SecurityServicesInfo_S>(lpOutBuffer)->uChannel = 0;
    return NET_E_SUCCEED;
}

/**
 * 功能：校验安全服务可写参数，保留 IPC 当前 SSH 只读状态，并返回实际设置结果。
 * param [in] dwChannelID：协议通道号，当前安全服务配置为设备级配置。
 * param [in] lpInBuffer：NET_SecurityServicesInfo_S 配置指针，开关仅允许 FALSE 或 TRUE，SSH 时间状态忽略。
 * param [out]：无。
 * return：成功返回 NET_E_SUCCEED，非法参数返回 NET_E_INVALID_PARAM，任务失败返回 NET_E_SET_CFG_FAILED。
 */
static NET_COMMON_ECODE_E cb_set_security_services_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
    {
        return NET_E_INVALID_PARAM;
    }

    const NET_SecurityServicesInfo_S &stInput =
        *static_cast<const NET_SecurityServicesInfo_S *>(lpInBuffer);
    /* SDK 开关为整数，必须在转换为 IPC bool 前拒绝非法值，避免被静默转换成禁用。
       锁定时长在 IPC 侧是 LockDuration_E 枚举，越界值会使解锁时间计算落空并导致账号锁定失效。 */
    if ((stInput.stLoginLock.bIllegalLoginEnable != FALSE && stInput.stLoginLock.bIllegalLoginEnable != TRUE) ||
        (stInput.stPwdPolicy.bPwdSecurityLevelEnable != FALSE && stInput.stPwdPolicy.bPwdSecurityLevelEnable != TRUE) ||
        (stInput.stPwdPolicy.bAllowLowLevelPwdLogin != FALSE && stInput.stPwdPolicy.bAllowLowLevelPwdLogin != TRUE) ||
        (stInput.stSshAdmin.bSshEnable != FALSE && stInput.stSshAdmin.bSshEnable != TRUE) ||
        stInput.stLoginLock.nCheckInterval < NET_SECURITY_LOGIN_CHECK_INTERVAL_MIN_MINUTES ||
        stInput.stLoginLock.nCheckInterval > NET_SECURITY_LOGIN_CHECK_INTERVAL_MAX_MINUTES ||
        stInput.stLoginLock.nMaxErrorTimes < NET_SECURITY_LOGIN_MAX_ERROR_TIMES_MIN ||
        stInput.stLoginLock.nMaxErrorTimes > NET_SECURITY_LOGIN_MAX_ERROR_TIMES_MAX ||
        stInput.stLoginLock.nLockDuration < NET_LOCK_DURATION_MIN ||
        stInput.stLoginLock.nLockDuration > NET_LOCK_DURATION_MAX)
    {
        dlog_warn("TVSDK安全服务设置参数无效: interval[%d], max_error_times[%d], lock_duration[%d]",
                  stInput.stLoginLock.nCheckInterval, stInput.stLoginLock.nMaxErrorTimes,
                  stInput.stLoginLock.nLockDuration);
        return NET_E_INVALID_PARAM;
    }

    /* 必须先读取当前状态，避免 SSH 已运行时因默认空时间覆盖真实启动时间。 */
    std::string strCurrentJson;
    if (!execute_get_success_data(AC_GET_SECURITY_SERVICES_INFO, "{}", strCurrentJson))
    {
        return NET_E_SET_CFG_FAILED;
    }
    System::SecurityServices_S stConfig{};
    Convert::to_struct(strCurrentJson, stConfig);
    TvSdkConvert::ToSecurityServicesInfo(stInput, stConfig);
    std::string strResult;
    if (execute_get_result(AC_SET_SECURITY_SERVICES_INFO,
                           wrap_data_json(Convert::to_string(stConfig)), strResult) != 0)
    {
        return NET_E_SET_CFG_FAILED;
    }
    int nResult = ERR;
    if (strResult.empty() || !Json::get(strResult.c_str(), "Return", nResult))
    {
        return NET_E_SET_CFG_FAILED;
    }
    if (nResult == ERR_PARAM || nResult == ERR_WEB_PARAM)
    {
        return NET_E_INVALID_PARAM;
    }
    return (nResult == OK) ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
}

static NET_COMMON_ECODE_E cb_get_ssh_countdown(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string dataJson;
    if (!execute_get_success_data(AC_GET_SSH_COUNTDOWN, "{}", dataJson))
        return NET_E_GET_CFG_FAILED;

    System::SshCountdown_S stCountdown;
    Convert::to_struct(dataJson, stCountdown);
    TvSdkConvert::FillSshCountdownInfo(stCountdown,
                                       *static_cast<pNET_SshCountdownInfo_S>(lpOutBuffer));
    static_cast<pNET_SshCountdownInfo_S>(lpOutBuffer)->uChannel = 0;
    return NET_E_SUCCEED;
}

/*
 * 查询和导出共用相同的入参/出参 ABI；区别只在 IPC ActionCode，
 * 由 actionCode 分别路由至 AC_FIND_LOG 和 AC_EXPORT_LOG。
 */
static NET_COMMON_ECODE_E cb_find_log_impl(INT32 dwChannelID, LPVOID lpOutBuffer, int actionCode)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_LogList_S pOut = static_cast<pNET_LogList_S>(lpOutBuffer);
    Log::RetrievalCond_S stCond;
    Common::PageInfo_S stPage;
    TvSdkConvert::ToLogListRequest(*pOut, stCond, stPage);

    std::string dataJson;
    if (!execute_get_success_data(actionCode, wrap_data_json(Convert::to_string(stCond, stPage)), dataJson))
        return NET_E_GET_CFG_FAILED;

    std::vector<Log::Info_S> logInfos;
    Convert::to_struct(dataJson, logInfos, stPage);
    TvSdkConvert::FillLogList(stCond, stPage, logInfos, *pOut);
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_find_log(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    return cb_find_log_impl(dwChannelID, lpOutBuffer, AC_FIND_LOG);
}

static NET_COMMON_ECODE_E cb_export_log(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    return cb_find_log_impl(dwChannelID, lpOutBuffer, AC_EXPORT_LOG);
}

static NET_COMMON_ECODE_E cb_get_log_server(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string dataJson;
    if (!execute_get_success_data(AC_GET_LOG_SERVER, "{}", dataJson))
        return NET_E_GET_CFG_FAILED;

    System::LogServerInfo_S stConfig;
    Convert::to_struct(dataJson, stConfig);
    TvSdkConvert::FillLogServerInfo(stConfig,
                                    *static_cast<pNET_LogServerInfo_S>(lpOutBuffer));
    static_cast<pNET_LogServerInfo_S>(lpOutBuffer)->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_log_server(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    /* SDK ABI 没有 bLogUpload 字段，先读取现有配置后覆盖可见字段，避免意外关闭上传。 */
    System::LogServerInfo_S stConfig;
    std::string dataJson;
    if (!execute_get_success_data(AC_GET_LOG_SERVER, "{}", dataJson))
        return NET_E_GET_CFG_FAILED;
    Convert::to_struct(dataJson, stConfig);
    TvSdkConvert::ToLogServerInfo(*static_cast<const NET_LogServerInfo_S *>(lpInBuffer), stConfig);

    return execute_action_expect_success(AC_SET_LOG_SERVER,
                                         wrap_data_json(Convert::to_string(stConfig))) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
}

static NET_COMMON_ECODE_E cb_test_log_server(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    System::LogServerInfo_S stConfig;
    TvSdkConvert::ToLogServerInfo(*static_cast<const NET_LogServerInfo_S *>(lpInBuffer), stConfig);
    return execute_action_expect_success(AC_TEST_LOG_SERVER,
                                         wrap_data_json(Convert::to_string(stConfig))) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
}

/* ---------- 录像控制、计划、检索与下载（473-481） ---------- */
static NET_COMMON_ECODE_E cb_control_record_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    Record_NS::Info_S stRecord;
    TvSdkConvert::ToRecordInfo(*static_cast<const NET_RecordInfo_S *>(lpInBuffer), stRecord);
    return execute_action_expect_success(AC_SET_HUMAN_RECORD,
                                         wrap_data_json(Convert::to_string(stRecord))) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
}

static NET_COMMON_ECODE_E cb_get_record_status(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string dataJson;
    if (!execute_get_success_data(AC_GET_RECORD_STATUS, "{}", dataJson))
        return NET_E_GET_CFG_FAILED;

    Record_NS::RecordStatusInfo_S stStatus;
    Convert::to_struct(dataJson, stStatus);
    TvSdkConvert::FillRecordStatusInfo(stStatus,
                                       *static_cast<pNET_RecordStatusInfo_S>(lpOutBuffer));
    static_cast<pNET_RecordStatusInfo_S>(lpOutBuffer)->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_get_record_schedule(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string dataJson;
    if (!execute_get_success_data(AC_GET_RECORD_SCHEDULE, "{}", dataJson))
        return NET_E_GET_CFG_FAILED;

    Record_NS::Schedule_S stSchedule;
    Convert::to_struct(dataJson, stSchedule);
    TvSdkConvert::FillRecordSchedule(stSchedule,
                                     *static_cast<pNET_RecordSchedule_S>(lpOutBuffer));
    static_cast<pNET_RecordSchedule_S>(lpOutBuffer)->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_record_schedule(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    Record_NS::Schedule_S stSchedule;
    TvSdkConvert::ToRecordSchedule(*static_cast<const NET_RecordSchedule_S *>(lpInBuffer), stSchedule);
    return execute_action_expect_success(AC_SET_RECORD_SCHEDULE,
                                         wrap_data_json(Convert::to_string(stSchedule))) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
}

static NET_COMMON_ECODE_E cb_get_record_advanced_param(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    std::string dataJson;
    if (!execute_get_success_data(AC_GET_RECORD_ADVANCED_PARAM, "{}", dataJson))
        return NET_E_GET_CFG_FAILED;

    Record_NS::AdvancedParam_S stParam;
    Convert::to_struct(dataJson, stParam);
    TvSdkConvert::FillRecordAdvancedParam(stParam,
                                          *static_cast<pNET_RecordAdvancedParam_S>(lpOutBuffer));
    static_cast<pNET_RecordAdvancedParam_S>(lpOutBuffer)->uChannel = 0;
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_set_record_advanced_param(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    Record_NS::AdvancedParam_S stParam;
    TvSdkConvert::ToRecordAdvancedParam(*static_cast<const NET_RecordAdvancedParam_S *>(lpInBuffer), stParam);
    return execute_action_expect_success(AC_SET_RECORD_ADVANCED_PARAM,
                                         wrap_data_json(Convert::to_string(stParam))) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
}

static NET_COMMON_ECODE_E cb_find_record_file_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    pNET_RecordFileList_S pOut = static_cast<pNET_RecordFileList_S>(lpOutBuffer);
    Record_NS::Find_S stFind;
    TvSdkConvert::ToRecordFind(*pOut, stFind);

    std::string dataJson;
    if (!execute_get_success_data(AC_FIND_RECORD_FILE_INFO,
                                  wrap_data_json(Convert::to_string(stFind)), dataJson))
        return NET_E_GET_CFG_FAILED;

    std::vector<Record_NS::FindResult_S> results;
    Convert::to_struct(dataJson, results);
    TvSdkConvert::FillRecordFileList(stFind, results, *pOut);
    return NET_E_SUCCEED;
}

static NET_COMMON_ECODE_E cb_download_record_file(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    std::vector<Record_NS::DownloadInfo_S> downloads;
    TvSdkConvert::ToRecordDownloadList(*static_cast<const NET_RecordDownloadList_S *>(lpInBuffer), downloads);
    if (downloads.empty())
        return NET_E_INVALID_PARAM;

    /* 下载任务只负责受理；实际进度由 CTvSdkServer 订阅任务总线后以 481 异步上报。 */
    return execute_action_expect_success(AC_DOWNLOAD_RECORD_FILE,
                                         wrap_data_json(Convert::to_string(downloads))) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
}

/* ---------- 人脸比对、目标库与人脸人员信息（482-490） ---------- */
static NET_COMMON_ECODE_E cb_set_face_compare_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

#if !CAP_AI_FACE_COMPARE
    return NET_E_CMD_NOT_SUPPORT;
#else
    /* 该 ABI 未携带关联库，读取当前配置后仅覆盖 SDK 可配置字段。 */
    Alarm::FaceCompare_S stConfig;
    std::string dataJson;
    if (!execute_get_success_data(AC_GET_FACE_COMPARE_INFO, "{}", dataJson))
        return NET_E_GET_CFG_FAILED;
    Convert::to_struct(dataJson, stConfig);
    TvSdkConvert::ToFaceCompareInfo(*static_cast<const NET_FaceCompareInfo_S *>(lpInBuffer), stConfig);

    return execute_action_expect_success(AC_SET_FACE_COMPARE_INFO,
                                         wrap_data_json(Convert::to_string(stConfig))) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
#endif
}

static NET_COMMON_ECODE_E cb_add_target_lib(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

#if !CAP_AI_FACE_COMPARE
    return NET_E_CMD_NOT_SUPPORT;
#else
    Event::FaceLibInfo_S stInfo;
    TvSdkConvert::ToFaceLibInfo(*static_cast<const NET_FaceLibInfo_S *>(lpInBuffer), stInfo);
    if (stInfo.strFaceLibName.empty())
        return NET_E_INVALID_PARAM;

    return execute_action_expect_success(AC_ADD_TARGET_LIB,
                                         wrap_data_json(Convert::to_string(stInfo))) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
#endif
}

static NET_COMMON_ECODE_E cb_del_target_lib(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

#if !CAP_AI_FACE_COMPARE
    return NET_E_CMD_NOT_SUPPORT;
#else
    Event::FaceLibInfo_S stInfo;
    TvSdkConvert::ToFaceLibInfo(*static_cast<const NET_FaceLibInfo_S *>(lpInBuffer), stInfo);
    if (stInfo.strFaceLibName.empty())
        return NET_E_INVALID_PARAM;

    return execute_action_expect_success(AC_DEL_TARGET_LIB,
                                         wrap_data_json(Convert::to_string(stInfo))) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
#endif
}

static NET_COMMON_ECODE_E cb_set_target_lib(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

#if !CAP_AI_FACE_COMPARE
    return NET_E_CMD_NOT_SUPPORT;
#else
    Event::FaceLibInfo_S stInfo;
    TvSdkConvert::ToFaceLibInfo(*static_cast<const NET_FaceLibInfo_S *>(lpInBuffer), stInfo);
    if (stInfo.strFaceLibName.empty())
        return NET_E_INVALID_PARAM;

    /* 内部重命名动作要求 old/new 两个库名；公开 ABI 只携带新名称，旧名称取当前关联库。 */
    Alarm::FaceCompare_S stFaceCompare;
    std::string dataJson;
    if (!execute_get_success_data(AC_GET_FACE_COMPARE_INFO, "{}", dataJson))
        return NET_E_GET_CFG_FAILED;
    Convert::to_struct(dataJson, stFaceCompare);
    if (stFaceCompare.TargetLibInfos.LibId.empty())
        return NET_E_INVALID_PARAM;

    Json::Object *pRoot = Json::init();
    if (!pRoot)
        return NET_E_SET_CFG_FAILED;
    Json::add(pRoot, "LibId_old", stFaceCompare.TargetLibInfos.LibId);
    Json::add(pRoot, "LibId_new", stInfo.strFaceLibName);
    const std::string requestJson = Json::to_string(pRoot);
    Json::deinit(pRoot);

    return execute_action_expect_success(AC_SET_TARGET_LIB, wrap_data_json(requestJson)) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
#endif
}

static NET_COMMON_ECODE_E cb_get_target_lib(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

#if !CAP_AI_FACE_COMPARE
    return NET_E_CMD_NOT_SUPPORT;
#else
    std::string dataJson;
    if (!execute_get_success_data(AC_GET_TARGET_LIB, wrap_data_json("{}"), dataJson))
        return NET_E_GET_CFG_FAILED;

    std::vector<Event::FaceLibInfo_S> targetLibs;
    Convert::to_struct(dataJson, targetLibs);
    TvSdkConvert::FillFaceLibList(targetLibs, *static_cast<pNET_FaceLibList_S>(lpOutBuffer));
    //static_cast<pNET_FaceLibList_S>(lpOutBuffer)->uChannel = 0;
    return NET_E_SUCCEED;
#endif
}

static NET_COMMON_ECODE_E cb_add_face_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

#if !CAP_AI_FACE_COMPARE
    return NET_E_CMD_NOT_SUPPORT;
#else
    Event::FaceInfo_S stInfo;
    TvSdkConvert::ToFaceInfo(*static_cast<const NET_FaceInfo_S *>(lpInBuffer), stInfo);
    if (stInfo.strFaceLibName.empty())
        return NET_E_INVALID_PARAM;

    std::string resultJson;
    if (execute_action_expect_success(AC_ADD_FACE_INFO,
                                      wrap_data_json(Convert::to_string(stInfo)),
                                      &resultJson) != 0)
        return NET_E_SET_CFG_FAILED;

    const std::string dataJson = normalize_data_json(resultJson);
    int nRet = 0;
    if (!dataJson.empty() && Json::get(dataJson.c_str(), "nRet", nRet) && nRet != 0)
        return NET_E_SET_CFG_FAILED;
    return NET_E_SUCCEED;
#endif
}

static NET_COMMON_ECODE_E cb_del_face_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

#if !CAP_AI_FACE_COMPARE
    return NET_E_CMD_NOT_SUPPORT;
#else
    Event::FaceIdInfo_S stInfo;
    TvSdkConvert::ToFaceIdInfo(*static_cast<const NET_FaceIdInfo_S *>(lpInBuffer), stInfo);
    if (stInfo.ids.empty())
        return NET_E_INVALID_PARAM;

    return execute_action_expect_success(AC_DEL_FACE_INFO,
                                         wrap_data_json(Convert::to_string(stInfo))) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
#endif
}

static NET_COMMON_ECODE_E cb_set_face_info(INT32 dwChannelID, LPVOID lpInBuffer)
{
    (void)dwChannelID;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

#if !CAP_AI_FACE_COMPARE
    return NET_E_CMD_NOT_SUPPORT;
#else
    Event::FaceInfo_S stInfo;
    TvSdkConvert::ToFaceInfo(*static_cast<const NET_FaceInfo_S *>(lpInBuffer), stInfo);
    if (stInfo.nId < 0)
        return NET_E_INVALID_PARAM;

    return execute_action_expect_success(AC_SET_FACE_INFO,
                                         wrap_data_json(Convert::to_string(stInfo))) == 0
               ? NET_E_SUCCEED
               : NET_E_SET_CFG_FAILED;
#endif
}

static NET_COMMON_ECODE_E cb_get_face_info(INT32 dwChannelID, LPVOID lpOutBuffer)
{
    (void)dwChannelID;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

#if !CAP_AI_FACE_COMPARE
    return NET_E_CMD_NOT_SUPPORT;
#else
    /* NET_FaceInfoList_S 仅承载结果，当前 SDK 协议没有独立检索条件，默认查询全部。 */
    Event::FaceFind_S stFind;
    std::string dataJson;
    if (!execute_get_success_data(AC_GET_FACE_INFO,
                                  wrap_data_json(Convert::to_string(stFind)), dataJson))
        return NET_E_GET_CFG_FAILED;

    std::vector<Event::FaceInfo_S> faceInfos;
    Convert::to_struct(dataJson, faceInfos);
    TvSdkConvert::FillFaceInfoList(faceInfos, *static_cast<pNET_FaceInfoList_S>(lpOutBuffer));
    //static_cast<pNET_FaceInfoList_S>(lpOutBuffer)->uChannel = 0;
    return NET_E_SUCCEED;
#endif
}

/*
 * 获取回放播放地址：把 SDK 的通道与起止时间转成任务入参，
 * 由任务层按 SD 卡状态与录像分片拼出 HTTP 拉流地址后回填 szUrl。
 */
static NET_COMMON_ECODE_E cb_get_replay_url(pNET_ReplayUrlInfo_S pInfo)
{
    if (pInfo == nullptr)
    {
        return NET_E_NULL_POINT;
    }

    /* 通道与起止时间由调用方填充 */
    Replay::Stream::Info_S stReq;
    stReq.nChnId = pInfo->uChannel;
    stReq.startTime = pInfo->szStartTime;
    stReq.endTime = pInfo->szEndTime;

    std::string strOutJson;
    if (execute_get_result(AC_GET_REPLAY_MEDIA_INFO,
                           wrap_data_json(Convert::to_string(stReq)),
                           strOutJson) != 0 ||
        strOutJson.empty())
    {
        return NET_E_GET_CFG_FAILED;
    }

    int nReturn = -1;
    Json::get(strOutJson.c_str(), "Return", nReturn);
    if (nReturn != 0)
    {
        return NET_E_GET_CFG_FAILED;
    }

    /* 任务结果中的 Filename 即拼好的回放地址 */
    Replay::Stream::Info_S stResp;
    const std::string strDataJson = normalize_data_json(strOutJson);
    Convert::to_struct(strDataJson, stResp);
    if (stResp.filename.empty())
    {
        return NET_E_FILE_NO_EXIST;
    }

    std::strncpy(pInfo->szUrl, stResp.filename.c_str(), sizeof(pInfo->szUrl) - 1);
    pInfo->szUrl[sizeof(pInfo->szUrl) - 1] = '\0';
    return NET_E_SUCCEED;
}

#if defined(CAP_TV3881TJY_CLASSROOM_CONFIG) && CAP_TV3881TJY_CLASSROOM_CONFIG
/* ---------- 通用配置获取回调：按命令码分发无专用回调的命令 ----------
   讲台状态查询（NET_GET_CLASSROOM_PODIUM_STATE=632）经此通用回调下发：平台收到学生机
   0x3060/0x3061 后主动查询教师机讲台，empty⇒指导成立、occupied⇒互动成立。 */
static NET_COMMON_ECODE_E cb_get_dev_config(INT32 dwChannelID, INT32 dwCommand, LPVOID lpOutBuffer)
{
    if (NET_GET_CLASSROOM_PODIUM_STATE != dwCommand &&
        NET_GET_CLASSROOM_COURSE_INFO != dwCommand)
        return NET_E_NOT_SUPPORT;
    if (!lpOutBuffer)
        return NET_E_INVALID_PARAM;

    /* 课程/名单读回（634）：把设备落档的课程 JSON 原样填回信封 */
    if (NET_GET_CLASSROOM_COURSE_INFO == dwCommand)
    {
        pNET_ClassroomCourseInfo_S pOut = (pNET_ClassroomCourseInfo_S)lpOutBuffer;
        std::memset(pOut, 0, sizeof(*pOut));
        pOut->uChannel = (UINT32)dwChannelID;
        std::string outJson;
        if (execute_get_result(AC_CLASSROOM_GET_COURSE_INFO, "{}", outJson) != 0 || outJson.empty())
            return NET_E_GET_CFG_FAILED;
        int nRet = -1;
        Json::get(outJson.c_str(), "Return", nRet);
        if (nRet != 0)
            return NET_E_GET_CFG_FAILED;
        const std::string strData = normalize_data_json(outJson);
        /* 信封定长（预编译库 ABI 钉死 NET_CLASSROOM_COURSE_JSON_MAX，不可扩）：toJson 会比下发原文
           多出 valid/recv_ms/student_count 等元字段，满员名单（256 学生 + 照片地址）可能
           多出 valid/recv_ms/student_count/device_role 等元字段，满员名单（256 学生 + 照片地址）可能
           SET 收得下、读回却超信封。超了宁可诚实报失败，也不 strncpy 静默截断成半截坏 JSON 让平台
           解析错。 */
        if (strData.size() >= NET_CLASSROOM_COURSE_JSON_MAX)
        {
            dlog_error("classroom course: 读回 JSON %zuB 超信封 %d，诚实报失败不截断（课程身份见 statusJson）",
                       strData.size(), NET_CLASSROOM_COURSE_JSON_MAX);
            return NET_E_GET_CFG_FAILED;
        }
        std::strncpy(pOut->strCourseJson, strData.c_str(), NET_CLASSROOM_COURSE_JSON_MAX - 1);
        std::strncpy(pOut->szCourseJson, strData.c_str(), NET_CLASSROOM_COURSE_JSON_MAX - 1);
        return NET_E_SUCCEED;
    }

    pNET_ClassroomPodiumState_S pOut = (pNET_ClassroomPodiumState_S)lpOutBuffer;
    std::memset(pOut, 0, sizeof(*pOut));
    pOut->uChannel = (UINT32)dwChannelID;

    std::string outJson;
    if (execute_get_result(AC_CLASSROOM_GET_PODIUM_STATE, "{}", outJson) != 0 || outJson.empty())
        return NET_E_GET_CFG_FAILED;
    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    if (nRet != 0)
        return NET_E_GET_CFG_FAILED;

    const std::string strData = normalize_data_json(outJson);
    Json::Object *pRoot = Json::init(strData.c_str());
    if (!pRoot)
        return NET_E_GET_CFG_FAILED;

    std::string strState;
    std::string strReason;
    long long llAgeMs = -1;
    Json::get(pRoot, "state", strState);
    Json::get(pRoot, "reason", strReason);
    Json::get(pRoot, "age_ms", llAgeMs);
    Json::deinit(pRoot);

    if ("empty" == strState)
        pOut->nState = NET_CLASSROOM_PODIUM_EMPTY;
    else if ("occupied" == strState)
        pOut->nState = NET_CLASSROOM_PODIUM_OCCUPIED;
    else
        pOut->nState = NET_CLASSROOM_PODIUM_UNKNOWN;
    pOut->llAgeMs = (INT64)llAgeMs;
    std::strncpy(pOut->strReason, strReason.c_str(), sizeof(pOut->strReason) - 1);
    std::strncpy(pOut->szReason, strReason.c_str(), sizeof(pOut->szReason) - 1);
    return NET_E_SUCCEED;
}

/* 课程/名单下发（633 SET）：平台课前把课程与花名册推到设备落档。
   输入缓冲只读：按 null 结尾 bounded 取 JSON（不 memset 输入），交给课堂任务链
   （AC 2954 → SetCourseInfo → 网关 → 引擎落档）。缺 course_id/名单超限/学生缺 id
   等由存储层校验拒绝，这里只看任务 Return。**不分机型**：同一份报文教师机/学生机
   都接受，信封与 JSON 均不再带 device_role（信封 nDeviceRole 删除）；机型由设备配置决定，落档时按本机角色
   只留所需名单。照片地址只落档不取（考勤暂缓）。 */
   （AC 2954 → SetCourseInfo → 网关 → 引擎落档）。角色不符/缺 course_id 等由
   存储层校验拒绝，这里只看任务 Return。照片地址只落档不取（考勤暂缓）。 */
static NET_COMMON_ECODE_E cb_set_dev_config(INT32 dwChannelID, INT32 dwCommand, LPVOID lpInBuffer)
{
    if (NET_SET_CLASSROOM_COURSE_INFO != dwCommand)
        return NET_E_NOT_SUPPORT;
    if (!lpInBuffer)
        return NET_E_INVALID_PARAM;

    const NET_ClassroomCourseInfo_S *pIn = (const NET_ClassroomCourseInfo_S *)lpInBuffer;
    const char *pszJson = pIn->strCourseJson;
    const char *pszJson = pIn->szCourseJson;
    size_t nLen = 0;
    while (nLen < NET_CLASSROOM_COURSE_JSON_MAX && '\0' != pszJson[nLen])
        ++nLen;
    const std::string strJson(pszJson, nLen);

    std::string outJson;
    if (execute_get_result(AC_CLASSROOM_SET_COURSE_INFO, strJson, outJson) != 0 || outJson.empty())
        return NET_E_SET_CFG_FAILED;
    int nRet = -1;
    Json::get(outJson.c_str(), "Return", nRet);
    return (0 == nRet) ? NET_E_SUCCEED : NET_E_SET_CFG_FAILED;
}
#endif

void register_all()
{
#if defined(CAP_TV3881TJY_CLASSROOM_CONFIG) && CAP_TV3881TJY_CLASSROOM_CONFIG
    /* 讲台状态查询走通用 GetDevConfig 回调 */
    NET_serverRegisterGetDevConfigCb(cb_get_dev_config);
    /* 课程/名单下发走通用 SetDevConfig 回调（633），与 634 读回同一条任务链 */
    if (!NET_serverRegisterSetDevConfigCb(cb_set_dev_config))
    {
        dlog_error("TVSDK注册课程下发回调失败: command[%d]", NET_SET_CLASSROOM_COURSE_INFO);
    }
#endif
    NET_serverRegisterGetDeviceInfoCb(cb_get_device_info_impl);
    NET_serverRegisterDeviceControlCb(cb_device_control);
    NET_serverRegisterGetVideoEncodeCapCb(cb_get_video_encode_cap);
    NET_serverRegisterGetAudioEncodeCapCb(cb_get_audio_encode_cap);
    NET_serverRegisterGetOsdCapCb(cb_get_osd_cap);
    NET_serverRegisterGetDeviceBasicInfoCb(cb_get_device_basic_info);
    if (!NET_serverRegisterGetDeviceStorageInfoCb(cb_get_device_storage_info))
    {
        dlog_error("TVSDK注册设备存储信息回调失败: command[%d]", NET_GET_STORAGE_INFO);
    }
    if (!NET_serverRegisterGetRegisterInfoCb(cb_get_register_info))
    {
        dlog_error("TVSDK注册设备注册信息回调失败: command[%d]", NET_GET_REGISTERINFO);
    }
    if (!NET_serverRegisterSetRegisterInfoCb(cb_set_register_info))
    {
        dlog_error("TVSDK注册设备注册码设置回调失败: command[%d]", NET_SET_REGISTERINFO);
    }
    NET_serverRegisterGetDeviceConfigCb(cb_get_device_cfg);
    NET_serverRegisterSetDeviceConfigCb(cb_set_device_cfg);
    /* 注册命令101使用的设备基本信息设置专用回调。 */
    if (!NET_serverRegisterSetDeviceBasicInfoCb(cb_set_device_basic_info))
    {
        dlog_error("TVSDK注册设备基本信息设置回调失败: command[%d]",
                   NET_SET_DEVICECFG);
    }
    NET_serverRegisterSetUserPasswordCb(cb_set_user_password);
    NET_serverRegisterGetNtpConfigCb(cb_get_ntp_cfg);
    NET_serverRegisterSetNtpConfigCb(cb_set_ntp_cfg);
    NET_serverRegisterSetSystemTimeCb(cb_set_system_time);
    NET_serverRegisterGetSdCardStatusCb(cb_get_sd_card_status);
    NET_serverRegisterGetStreamConfigCb(cb_get_stream_cfg);
    NET_serverRegisterSetStreamConfigCb(cb_set_stream_cfg);
    NET_serverRegisterGetRtspUrlCb(cb_get_rtsp_url);
    NET_serverRegisterGetOsdCapConfigCb(cb_get_osd_cap_cfg);
    NET_serverRegisterSetOsdCapConfigCb(cb_set_osd_cap_cfg);

    NET_serverRegisterGetImageConfigCb(cb_get_image_cfg);
    NET_serverRegisterSetImageConfigCb(cb_set_image_cfg);
    NET_serverRegisterGetNetworkConfigCb(cb_get_network_cfg);
    NET_serverRegisterSetNetworkConfigCb(cb_set_network_cfg);

    /* 安全服务、日志及录像接口。481 为异步通知，在 CTvSdkServer 中桥接，不注册请求回调。 */
    NET_serverRegisterGetSecurityServicesInfoCb(cb_get_security_services_info);
    NET_serverRegisterSetSecurityServicesInfoCb(cb_set_security_services_info);
    NET_serverRegisterGetSshCountdownCb(cb_get_ssh_countdown);
    NET_serverRegisterFindLogCb(cb_find_log);
    NET_serverRegisterExportLogCb(cb_export_log);
    NET_serverRegisterGetLogServerCb(cb_get_log_server);
    NET_serverRegisterSetLogServerCb(cb_set_log_server);
    NET_serverRegisterTestLogServerCb(cb_test_log_server);
    NET_serverRegisterControlRecordInfoCb(cb_control_record_info);
    NET_serverRegisterGetRecordStatusCb(cb_get_record_status);
    NET_serverRegisterGetPrivacyMaskConfigCb(cb_get_privacy_mask_cfg);
    NET_serverRegisterSetPrivacyMaskConfigCb(cb_set_privacy_mask_cfg);
    NET_serverRegisterGetPreviewInfoCb(cb_get_preview_info);
    NET_serverRegisterSetPreviewInfoCb(cb_set_preview_info);
    NET_serverRegisterGetTamperAlarmCb(cb_get_tamper_alarm);
    NET_serverRegisterSetTamperAlarmCb(cb_set_tamper_alarm);
    NET_serverRegisterGetMotionAlarmCb(cb_get_motion_alarm);
    NET_serverRegisterSetMotionAlarmCb(cb_set_motion_alarm);
    NET_serverRegisterGetSceneChangeAlarmCb(cb_get_scene_change_alarm);
    NET_serverRegisterSetSceneChangeAlarmCb(cb_set_scene_change_alarm);
    NET_serverRegisterGetCrowGatheringAlarmCb(cb_get_crowd_gathering_alarm);
    NET_serverRegisterSetCrowGatheringAlarmCb(cb_set_crowd_gathering_alarm);
    NET_serverRegisterGetCrossLineAlarmCb(cb_get_cross_line_alarm);
    NET_serverRegisterSetCrossLineAlarmCb(cb_set_cross_line_alarm);

#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
    NET_serverRegisterGetGarbageExposureConfigCb(cb_get_garbage_exposure_cfg);
    NET_serverRegisterSetGarbageExposureConfigCb(cb_set_garbage_exposure_cfg);
    NET_serverRegisterGetGarbageOverflowConfigCb(cb_get_garbage_overflow_cfg);
    NET_serverRegisterSetGarbageOverflowConfigCb(cb_set_garbage_overflow_cfg);
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
    NET_serverRegisterGetSmokeFireConfigCb(cb_get_smoke_fire_cfg);
    NET_serverRegisterSetSmokeFireConfigCb(cb_set_smoke_fire_cfg);
#endif
#ifdef SCENE_INTELLIGENCE
    NET_serverRegisterGetManholeCoverAbnormalConfigCb(cb_get_manhole_cover_abnormal_cfg);
    NET_serverRegisterSetManholeCoverAbnormalConfigCb(cb_set_manhole_cover_abnormal_cfg);
    NET_serverRegisterGetSleepOnDutyConfigCb(cb_get_sleep_on_duty_cfg);
    NET_serverRegisterSetSleepOnDutyConfigCb(cb_set_sleep_on_duty_cfg);
    NET_serverRegisterGetElectricVehicleInElevatorConfigCb(cb_get_electric_vehicle_in_elevator_cfg);
    NET_serverRegisterSetElectricVehicleInElevatorConfigCb(cb_set_electric_vehicle_in_elevator_cfg);
    NET_serverRegisterGetPersonFallDownConfigCb(cb_get_person_fall_down_cfg);
    NET_serverRegisterSetPersonFallDownConfigCb(cb_set_person_fall_down_cfg);
    NET_serverRegisterGetConstructionOccupyRoadConfigCb(cb_get_construction_occupy_road_cfg);
    NET_serverRegisterSetConstructionOccupyRoadConfigCb(cb_set_construction_occupy_road_cfg);
    NET_serverRegisterGetCongestionConfigCb(cb_get_congestion_cfg);
    NET_serverRegisterSetCongestionConfigCb(cb_set_congestion_cfg);
    NET_serverRegisterGetLicensePlateRecognitionConfigCb(cb_get_license_plate_recognition_cfg);
    NET_serverRegisterSetLicensePlateRecognitionConfigCb(cb_set_license_plate_recognition_cfg);
    NET_serverRegisterGetHighAltitudeSeatbeltConfigCb(cb_get_high_altitude_seatbelt_cfg);
    NET_serverRegisterSetHighAltitudeSeatbeltConfigCb(cb_set_high_altitude_seatbelt_cfg);
    NET_serverRegisterGetSafetyHelmetConfigCb(cb_get_safety_helmet_cfg);
    NET_serverRegisterSetSafetyHelmetConfigCb(cb_set_safety_helmet_cfg);
    NET_serverRegisterGetPersonFallConfigCb(cb_get_person_fall_cfg);
    NET_serverRegisterSetPersonFallConfigCb(cb_set_person_fall_cfg);
    NET_serverRegisterGetPhoneUsageConfigCb(cb_get_phone_usage_cfg);
    NET_serverRegisterSetPhoneUsageConfigCb(cb_set_phone_usage_cfg);
    NET_serverRegisterGetSmokingConfigCb(cb_get_smoking_cfg);
    NET_serverRegisterSetSmokingConfigCb(cb_set_smoking_cfg);
    NET_serverRegisterGetOpenFlameConfigCb(cb_get_open_flame_cfg);
    NET_serverRegisterSetOpenFlameConfigCb(cb_set_open_flame_cfg);
    NET_serverRegisterGetBareSoilConfigCb(cb_get_bare_soil_cfg);
    NET_serverRegisterSetBareSoilConfigCb(cb_set_bare_soil_cfg);
    NET_serverRegisterGetHoleProtectionBarConfigCb(cb_get_hole_protection_bar_cfg);
    NET_serverRegisterSetHoleProtectionBarConfigCb(cb_set_hole_protection_bar_cfg);
    NET_serverRegisterGetReflectiveClothingConfigCb(cb_get_reflective_clothing_cfg);
    NET_serverRegisterSetReflectiveClothingConfigCb(cb_set_reflective_clothing_cfg);
#endif

    NET_serverRegisterGetPetRecognitionInfoCb(cb_get_pet_recognition_info);
    NET_serverRegisterSetPetRecognitionInfoCb(cb_set_pet_recognition_info);
#if CAP_SCENE_INDUSTRIAL_PARK_EXHIBITION || CAP_SCENE_SMART_WAREHOUSING
    NET_serverRegisterGetDamageDetectConfigCb(cb_get_damage_detect_cfg);
    NET_serverRegisterSetDamageDetectConfigCb(cb_set_damage_detect_cfg);
#endif
#if CAP_SCENE_INDUSTRIAL_PARK_EXHIBITION
    NET_serverRegisterGetPackageZoneConfigCb(cb_get_package_zone_cfg);
    NET_serverRegisterSetPackageZoneConfigCb(cb_set_package_zone_cfg);
#endif
#if CAP_SCENE_SMART_WAREHOUSING
    NET_serverRegisterGetStorageSlotGoodsConfigCb(cb_get_storage_slot_goods_cfg);
    NET_serverRegisterSetStorageSlotGoodsConfigCb(cb_set_storage_slot_goods_cfg);
    NET_serverRegisterGetEmptyPalletConfigCb(cb_get_empty_pallet_cfg);
    NET_serverRegisterSetEmptyPalletConfigCb(cb_set_empty_pallet_cfg);
    NET_serverRegisterGetWorkUniformConfigCb(cb_get_work_uniform_cfg);
    NET_serverRegisterSetWorkUniformConfigCb(cb_set_work_uniform_cfg);
#endif
#if CAP_SCENE_SMART_RETAIL
    NET_serverRegisterGetFlowHeatStatisticsConfigCb(cb_get_flow_heat_statistics_cfg);
    NET_serverRegisterSetFlowHeatStatisticsConfigCb(cb_set_flow_heat_statistics_cfg);
    NET_serverRegisterGetBarCounterHygieneConfigCb(cb_get_bar_counter_hygiene_cfg);
    NET_serverRegisterSetBarCounterHygieneConfigCb(cb_set_bar_counter_hygiene_cfg);
    NET_serverRegisterGetPeopleCountingConfigCb(cb_get_people_counting_cfg);
    NET_serverRegisterSetPeopleCountingConfigCb(cb_set_people_counting_cfg);
    NET_serverRegisterGetRegionStayConfigCb(cb_get_region_stay_cfg);
    NET_serverRegisterSetRegionStayConfigCb(cb_set_region_stay_cfg);
    NET_serverRegisterGetShelfPlacementConfigCb(cb_get_shelf_placement_cfg);
    NET_serverRegisterSetShelfPlacementConfigCb(cb_set_shelf_placement_cfg);
#endif
#ifdef SCENE_INTELLIGENCE
    NET_serverRegisterGetClimbFenceInfoCb(cb_get_climb_fence_info);
    NET_serverRegisterSetClimbFenceInfoCb(cb_set_climb_fence_info);
    NET_serverRegisterGetDimissionInfoCb(cb_get_dimission_info);
    NET_serverRegisterSetDimissionInfoCb(cb_set_dimission_info);
    NET_serverRegisterGetIllegalLaneInfoCb(cb_get_illegal_lane_info);
    NET_serverRegisterSetIllegalLaneInfoCb(cb_set_illegal_lane_info);
    NET_serverRegisterGetRetrogradeInfoCb(cb_get_retrograde_info);
    NET_serverRegisterSetRetrogradeInfoCb(cb_set_retrograde_info);
    NET_serverRegisterGetNonmotorVehicleIntrusionInfoCb(cb_get_nonmotor_vehicle_intrusion_info);
    NET_serverRegisterSetNonmotorVehicleIntrusionInfoCb(cb_set_nonmotor_vehicle_intrusion_info);
    NET_serverRegisterGetOccupationEmergencyInfoCb(cb_get_occupation_emergency_info);
    NET_serverRegisterSetOccupationEmergencyInfoCb(cb_set_occupation_emergency_info);
    NET_serverRegisterGetPedestrianIntrusionInfoCb(cb_get_pedestrian_intrusion_info);
    NET_serverRegisterSetPedestrianIntrusionInfoCb(cb_set_pedestrian_intrusion_info);
    // NET_serverRegisterGetSmokeFireConfigCb(cb_get_smoke_fire_cfg);
    // NET_serverRegisterSetSmokeFireConfigCb(cb_set_smoke_fire_cfg);
    NET_serverRegisterGetRoadPondingConfigCb(cb_get_road_ponding_cfg);
    NET_serverRegisterSetRoadPondingConfigCb(cb_set_road_ponding_cfg);

    /* 平安校园事件（SDK 命令码 600~613 / IPC 2798~2815） */
    NET_serverRegisterGetChannelOccupationInfoCb(cb_get_channel_occupation_info);
    NET_serverRegisterSetChannelOccupationInfoCb(cb_set_channel_occupation_info);
    NET_serverRegisterGetClimbDetectionInfoCb(cb_get_climb_detection_info);
    NET_serverRegisterSetClimbDetectionInfoCb(cb_set_climb_detection_info);
    NET_serverRegisterGetDangerZoneApproachInfoCb(cb_get_danger_zone_approach_info);
    NET_serverRegisterSetDangerZoneApproachInfoCb(cb_set_danger_zone_approach_info);
    NET_serverRegisterGetLongTimeStayInfoCb(cb_get_long_time_stay_info);
    NET_serverRegisterSetLongTimeStayInfoCb(cb_set_long_time_stay_info);
    NET_serverRegisterGetDangerZoneStayInfoCb(cb_get_danger_zone_stay_info);
    NET_serverRegisterSetDangerZoneStayInfoCb(cb_set_danger_zone_stay_info);
    NET_serverRegisterGetKeyAreaAbnormalStayInfoCb(cb_get_key_area_abnormal_stay_info);
    NET_serverRegisterSetKeyAreaAbnormalStayInfoCb(cb_set_key_area_abnormal_stay_info);
    NET_serverRegisterGetOpenFlameLeaveInfoCb(cb_get_open_flame_leave_info);
    NET_serverRegisterSetOpenFlameLeaveInfoCb(cb_set_open_flame_leave_info);
    NET_serverRegisterGetQueueCrowdingInfoCb(cb_get_queue_crowding_info);
    NET_serverRegisterSetQueueCrowdingInfoCb(cb_set_queue_crowding_info);
    NET_serverRegisterGetKitchenUnrelatedPersonInfoCb(cb_get_kitchen_unrelated_person_info);
    NET_serverRegisterSetKitchenUnrelatedPersonInfoCb(cb_set_kitchen_unrelated_person_info);
    NET_serverRegisterGetAccessControlAbnormalInfoCb(cb_get_access_control_abnormal_info);
    NET_serverRegisterSetAccessControlAbnormalInfoCb(cb_set_access_control_abnormal_info);
    NET_serverRegisterGetSocialRelationshipInfoCb(cb_get_social_relationship_info);
    NET_serverRegisterSetSocialRelationshipInfoCb(cb_set_social_relationship_info);
    NET_serverRegisterGetKitchenClothingInfoCb(cb_get_kitchen_clothing_info);
    NET_serverRegisterSetKitchenClothingInfoCb(cb_set_kitchen_clothing_info);
    NET_serverRegisterGetFireEquipmentAbnormalInfoCb(cb_get_fire_equipment_abnormal_info);
    NET_serverRegisterSetFireEquipmentAbnormalInfoCb(cb_set_fire_equipment_abnormal_info);
    NET_serverRegisterGetFightDetectionInfoCb(cb_get_fight_detection_info);
    NET_serverRegisterSetFightDetectionInfoCb(cb_set_fight_detection_info);
    NET_serverRegisterGetMouseDetectionInfoCb(cb_get_mouse_detection_info);
    NET_serverRegisterSetMouseDetectionInfoCb(cb_set_mouse_detection_info);
    NET_serverRegisterGetRooftopStayInfoCb(cb_get_rooftop_stay_info);
    NET_serverRegisterSetRooftopStayInfoCb(cb_set_rooftop_stay_info);
#endif

#if CAP_AI_PEOPLE_STATISTICS
    NET_serverRegisterGetPeopleFlowStatisticsConfigCb(cb_get_people_flow_statistics_cfg);
    NET_serverRegisterSetPeopleFlowStatisticsConfigCb(cb_set_people_flow_statistics_cfg);
    NET_serverRegisterResetPeopleFlowStatisticsCb(cb_reset_people_flow_statistics);
    NET_serverRegisterGetPeopleDensityDetectionConfigCb(cb_get_people_density_detection_cfg);
    NET_serverRegisterSetPeopleDensityDetectionConfigCb(cb_set_people_density_detection_cfg);
#endif

#if defined(CAP_TV3881TJY_CLASSROOM_CONFIG) && CAP_TV3881TJY_CLASSROOM_CONFIG
    /* 讲台状态查询走通用 GetDevConfig 回调 */
    NET_serverRegisterGetDevConfigCb(cb_get_dev_config);
    /* 课程/名单下发走通用 SetDevConfig 回调（633），与 634 读回同一条任务链 */
    if (!NET_serverRegisterSetDevConfigCb(cb_set_dev_config))
    {
        dlog_error("TVSDK注册课程下发回调失败: command[%d]", NET_SET_CLASSROOM_COURSE_INFO);
    }
#endif

    NET_serverRegisterGetIntrusionAlarmCb(cb_get_intrusion_alarm);
    NET_serverRegisterSetIntrusionAlarmCb(cb_set_intrusion_alarm);
    NET_serverRegisterGetLoiteringAlarmCb(cb_get_loitering_alarm);
    NET_serverRegisterSetLoiteringAlarmCb(cb_set_loitering_alarm);
    NET_serverRegisterGetAudioAnomalyAlarmCb(cb_get_audio_anomaly_alarm);
    NET_serverRegisterSetAudioAnomalyAlarmCb(cb_set_audio_anomaly_alarm);
    NET_serverRegisterGetAudioAnomalyCurrentDbCb(cb_get_audio_anomaly_current_db);

    NET_serverRegisterGetAudibleAlarmInfoCb(cb_get_audible_alarm_info);
    NET_serverRegisterSetAudibleAlarmInfoCb(cb_set_audible_alarm_info);
    NET_serverRegisterGetAudibleAlarmCustomInfoCb(cb_get_audible_alarm_custom_info);
    NET_serverRegisterEditAudibleAlarmCustomInfoCb(cb_edit_audible_alarm_custom_info);
    NET_serverRegisterAddAudibleAlarmCustomInfoCb(cb_add_audible_alarm_custom_info);
    NET_serverRegisterGetAlarmInputInfoCb(cb_get_alarm_input_info);
    NET_serverRegisterSetAlarmInputInfoCb(cb_set_alarm_input_info);
    NET_serverRegisterGetAlarmOutputInfoCb(cb_get_alarm_output_info);
    NET_serverRegisterSetAlarmOutputInfoCb(cb_set_alarm_output_info);
    NET_serverRegisterGetFlashingLightAlarmInfoCb(cb_get_flashing_light_alarm_info);
    NET_serverRegisterSetFlashingLightAlarmInfoCb(cb_set_flashing_light_alarm_info);
    NET_serverRegisterGetPirAlarmInfoCb(cb_get_pir_alarm_info);
    NET_serverRegisterSetPirAlarmInfoCb(cb_set_pir_alarm_info);
    NET_serverRegisterGetRecordScheduleCb(cb_get_record_schedule);
    NET_serverRegisterSetRecordScheduleCb(cb_set_record_schedule);
    NET_serverRegisterGetRecordAdvancedParamCb(cb_get_record_advanced_param);
    NET_serverRegisterSetRecordAdvancedParamCb(cb_set_record_advanced_param);
    NET_serverRegisterFindRecordFileInfoCb(cb_find_record_file_info);
    NET_serverRegisterDownloadRecordFileCb(cb_download_record_file);

    NET_serverRegisterGetParkingAlarmCb(cb_get_parking_detect_alarm);
    NET_serverRegisterSetParkingAlarmCb(cb_set_parking_detect_alarm);
    NET_serverRegisterGetUnattendedObjectAlarmCb(cb_get_unattended_object_alarm);
    NET_serverRegisterSetUnattendedObjectAlarmCb(cb_set_unattended_object_alarm);
    NET_serverRegisterGetObjectRemovalAlarmCb(cb_get_object_removal_alarm);
    NET_serverRegisterSetObjectRemovalAlarmCb(cb_set_object_removal_alarm);

    NET_serverRegisterGetUpgradeStatusCb(cb_get_upgrade_status);
    NET_serverRegisterSetUpgradeCb(cb_set_upgrade);
    NET_serverRegisterGetUpgradeVersionCb(cb_get_upgrade_version);

    NET_serverRegisterGetCapturePlanInfoCb(cb_get_capture_plan_info);
    NET_serverRegisterSetCapturePlanInfoCb(cb_set_capture_plan_info);
    NET_serverRegisterGetCaptureParamInfoCb(cb_get_capture_param_info);
    NET_serverRegisterSetCaptureParamInfoCb(cb_set_capture_param_info);

    NET_serverRegisterGetExposureInfoCb(cb_get_exposure_info);
    NET_serverRegisterSetExposureInfoCb(cb_set_exposure_info);
    NET_serverRegisterGetDayNightInfoCb(cb_get_daynight_info);
    NET_serverRegisterSetDayNightInfoCb(cb_set_daynight_info);
    NET_serverRegisterGetBackLightInfoCb(cb_get_backlight_info);
    NET_serverRegisterSetBackLightInfoCb(cb_set_backlight_info);
    NET_serverRegisterGetDenoiseInfoCb(cb_get_denoise_info);
    NET_serverRegisterSetDenoiseInfoCb(cb_set_denoise_info);
    NET_serverRegisterGetWhiteBalanceInfoCb(cb_get_whitebalance_info);
    NET_serverRegisterSetWhiteBalanceInfoCb(cb_set_whitebalance_info);
    
#if CAP_AUDIO_OUTPUT
    NET_serverRegisterSetTalkbackStateCb(cb_set_talkback_state);
    NET_serverRegisterSetTalkbackToStreamCb(cb_set_talkback_to_stream);
    NET_serverRegisterGetTalkbackFromStreamCb(cb_get_talkback_from_stream);
    NET_serverRegisterSetReplayTalkbackCb(cb_set_replay_talkback);
#endif /* CAP_AUDIO_OUTPUT */
    NET_serverRegisterGetReplayUrlCb(cb_get_replay_url);

    NET_serverRegisterGetAudioConfigCb(cb_get_audio_cfg);
    NET_serverRegisterSetAudioConfigCb(cb_set_audio_cfg);
    NET_serverRegisterGetEnterRegionAlarmCb(cb_get_enter_region_alarm);
    NET_serverRegisterSetEnterRegionAlarmCb(cb_set_enter_region_alarm);
    NET_serverRegisterGetLeaveRegionAlarmCb(cb_get_leave_region_alarm);
    NET_serverRegisterSetLeaveRegionAlarmCb(cb_set_leave_region_alarm);

    NET_serverRegisterGetFaceCaptureInfoCb(cb_get_face_capture_info);
    NET_serverRegisterSetFaceCaptureInfoCb(cb_set_face_capture_info);
    //NET_serverRegisterGetFaceCaptureOverlayInfoCb(cb_get_face_capture_overlay_info);
    //NET_serverRegisterSetFaceCaptureOverlayInfoCb(cb_set_face_capture_overlay_info);

    /* 人脸库和人员信息动作在未编译人脸算法能力时由对应回调返回“不支持”。 */
    NET_serverRegisterSetFaceCompareInfoCb(cb_set_face_compare_info);
    NET_serverRegisterAddTargetLibCb(cb_add_target_lib);
    NET_serverRegisterDelTargetLibCb(cb_del_target_lib);
    NET_serverRegisterSetTargetLibCb(cb_set_target_lib);
    NET_serverRegisterGetTargetLibCb(cb_get_target_lib);
    NET_serverRegisterAddFaceInfoCb(cb_add_face_info);
    NET_serverRegisterDelFaceInfoCb(cb_del_face_info);
    NET_serverRegisterSetFaceInfoCb(cb_set_face_info);
    NET_serverRegisterGetFaceInfoCb(cb_get_face_info);
}

} // namespace TvSdkCallbacks

