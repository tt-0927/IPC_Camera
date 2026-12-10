/**
 * @FilePath     : event_linkage_dict.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-04-15 16:29:58
 * @LastEditors  : qinjt@kfb.cn
 * @LastEditTime : 2026-12-01 16:11:53
 * @Description  : 事件联动字典与协议映射基础实现
 */

#include "event_linkage_dict.h"

#include "event_define.h"
#include "time_utils.h"

#ifdef ENABLE_TVSDK_SRC
#include "control_manage.h"
#include "NetTVSDKServer.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <limits>
#include <new>
#include <vector>
#endif

#ifdef ENABLE_TVSDK_SRC
namespace
{
/* TVSDK告警推送耗时告警阈值(ms)，超过说明推送链路阻塞了事件联动线程 */
constexpr long long TVSDK_PUSH_WARN_MS = 50;

/**
 * @brief   : 从上下文属性中读取整数值
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 * @param    {std::string} &strKey 属性键
 * @param    {int} nDefault 默认值
 * @return   {int} 属性整数值
 */
int get_context_attr_int(const EventTriggerContext_S &stContext, const std::string &strKey, int nDefault)
{
    const auto it = stContext.mapAttrs.find(strKey);
    if (it == stContext.mapAttrs.end())
    {
        return nDefault;
    }

    return std::atoi(it->second.c_str());
}

long long get_context_timestamp_ms(const EventTriggerContext_S &stContext)
{
    if (stContext.llTimestamp > 0)
    {
        return stContext.llTimestamp;
    }

    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

/**
 * @brief   : 将 IPC JPEG 数据复制到新 SDK 的固定容量图片字段
 * @details : 新 SDK 不再使用 V2 指针图片结构，调用方必须保证长度字段与实际复制字节一致。
 */
template <size_t N>
UINT32 copy_tvsdk_image(BYTE (&byDst)[N], const std::vector<unsigned char> &vecJpeg)
{
    if (vecJpeg.empty())
    {
        return 0;
    }

    const size_t nCopyLen = std::min(vecJpeg.size(), N);
    if (nCopyLen != vecJpeg.size())
    {
        dlog_warn("TVSDK告警图片超过新协议字段上限: source[%zu], limit[%zu]", vecJpeg.size(), N);
    }

    std::memcpy(byDst, vecJpeg.data(), nCopyLen);
    return static_cast<UINT32>(nCopyLen);
}

template <size_t N>
UINT32 copy_tvsdk_image(BYTE (&byDst)[N], const EventTvSdkImage_S &stImage)
{
    return copy_tvsdk_image(byDst, stImage.vecJpeg);
}

/**
 * @brief 将内存中的 JPEG 图片复制到 V1 固定长度图片字段
 * @details V1 接口不接收指针，只接收结构体内的图片数组；图片超过协议上限时拒绝发送，避免产生损坏 JPEG。
 */
bool fill_v1_panorama_image(const EventTvSdkImage_S &stImage,
                            BYTE *pDst,
                            size_t nCapacity,
                            UINT32 &nImageLen)
{
    nImageLen = 0;
    if (stImage.vecJpeg.empty())
    {
        return true;
    }

    if (!pDst || stImage.vecJpeg.size() > nCapacity ||
        stImage.vecJpeg.size() > static_cast<size_t>(std::numeric_limits<UINT32>::max()))
    {
        dlog_warn("V1告警全景图超出协议容量: size[%zu], capacity[%zu]",
                  stImage.vecJpeg.size(), nCapacity);
        return false;
    }

    std::memcpy(pDst, stImage.vecJpeg.data(), stImage.vecJpeg.size());
    nImageLen = static_cast<UINT32>(stImage.vecJpeg.size());
    return true;
}

template <size_t N>
void copy_tvsdk_string(CHAR (&szDst)[N], const std::string &strSrc)
{
    if (N == 0)
    {
        return;
    }

    strncpy(szDst, strSrc.c_str(), N - 1);
    szDst[N - 1] = '\0';
}

/**
 * @brief   : 读取本地 JPEG 文件到动态图片容器
 * @details : 人脸比对图片没有事件上下文二进制缓存，读取后由调用处复制到新 SDK 固定图片字段。
 */
void load_tvsdk_image_file(const std::string &strPath, std::vector<unsigned char> &vecImage)
{
    vecImage.clear();
    if (strPath.empty())
    {
        return;
    }

    std::ifstream file(strPath.c_str(), std::ios::binary | std::ios::ate);
    if (!file.is_open())
    {
        dlog_warn("TVSDK人脸比对图片打开失败: %s", strPath.c_str());
        return;
    }

    const std::streamoff nSize = file.tellg();
    if (nSize <= 0)
    {
        return;
    }
    try
    {
        vecImage.resize(static_cast<size_t>(nSize));
        file.seekg(0, std::ios::beg);
        file.read(reinterpret_cast<char *>(vecImage.data()), nSize);
        if (!file)
        {
            vecImage.clear();
            dlog_warn("TVSDK人脸比对图片读取失败: %s", strPath.c_str());
            return;
        }
    }
    catch (const std::bad_alloc &e)
    {
        vecImage.clear();
        dlog_warn("TVSDK人脸比对图片内存分配失败: %s, reason[%s]", strPath.c_str(), e.what());
        return;
    }

}

/**
 * @brief   : 获取普通事件对应的 TVSDK 告警命令
 * @param    {Event::Type_E} enEventType 事件类型
 * @return   {UINT32} TVSDK 告警命令，0 表示不支持
 */
UINT32 get_basic_alarm_type(Event::Type_E enEventType)
{
    switch (enEventType)
    {
    case Event::Type_E::MOTION_DETECT:    return NET_ALARM_MOTION_DETECT;
    case Event::Type_E::OCCLUSION_DETECT: return NET_ALARM_OCCLUSION;
    case Event::Type_E::ANOMALY_ALARM:    return NET_ALARM_ANOMALY;
    case Event::Type_E::ALARM_INPUT:      return NET_ALARM_INPUT;
    case Event::Type_E::PIR_ALARM:        return NET_ALARM_PIR;
    default:                              return 0;
    }
}

/**
 * @brief   : 获取周界事件对应的 TVSDK 告警命令
 * @param    {Event::Type_E} enEventType 事件类型
 * @return   {UINT32} TVSDK 告警命令，0 表示不支持
 */
UINT32 get_rule_alarm_type(Event::Type_E enEventType)
{
    switch (enEventType)
    {
    case Event::Type_E::LINE_CROSSING:     return NET_ALARM_LINE_CROSSING;
    case Event::Type_E::INTRUSION:         return NET_ALARM_INTRUSION;
    case Event::Type_E::ENTER_REGION:      return NET_ALARM_ENTER_REGION;
    case Event::Type_E::LEAVE_REGION:      return NET_ALARM_LEAVE_REGION;
    case Event::Type_E::OBJECT_REMOVAL:    return NET_ALARM_OBJECT_REMOVAL;
    case Event::Type_E::UNATTENDED_OBJECT: return NET_ALARM_UNATTENDED_OBJECT;
    /* 平安校园：周界事件，与越界/入侵同走规则类载荷（含 ruleID/区域框/全景图） */
    case Event::Type_E::KEY_AREA_ABNORMAL_STAY: return NET_ALARM_KEY_AREA_ABNORMAL_STAY;
    case Event::Type_E::DANGER_ZONE_STAY:       return NET_ALARM_DANGER_ZONE_STAY;
    case Event::Type_E::DANGER_ZONE_APPROACH:   return NET_ALARM_DANGER_ZONE_APPROACH;
    case Event::Type_E::KITCHEN_UNRELATED_PERSON_ENTRY: return NET_ALARM_KITCHEN_UNRELATED_PERSON;
    case Event::Type_E::ACCESS_CONTROL_ABNORMAL_PASSAGE: return NET_ALARM_ACCESS_CONTROL_ABNORMAL;
    case Event::Type_E::ROOFTOP_STAY:                    return NET_ALARM_ROOFTOP_STAY;
    
    default:                               return 0;
    }
}

/**
 * @brief   : 获取异常事件对应的 TVSDK 告警命令
 * @param    {Event::Type_E} enEventType 事件类型
 * @return   {UINT32} TVSDK 告警命令，0 表示不支持
 */
UINT32 get_exception_alarm_type(Event::Type_E enEventType)
{
    switch (enEventType)
    {
    case Event::Type_E::DISK_FULL:         return NET_ALARM_DISK_FULL;
    case Event::Type_E::DISK_ERROR:        return NET_ALARM_DISK_ERROR;
    case Event::Type_E::NET_BROKEN:        return NET_ALARM_NET_BROKEN;
    case Event::Type_E::IP_CONFLICT:       return NET_ALARM_IP_CONFLICT;
    case Event::Type_E::ILLEGAL_ACCESS:    return NET_ALARM_ANOMALY;
    default:                               return 0;
    }
}

/**
 * @brief   : 获取多区域触发类事件对应的 TVSDK 告警命令
 * @param    {Event::Type_E} enEventType 事件类型
 * @return   {UINT32} TVSDK 告警命令，0 表示该事件不走多区域触发结构
 * @note     明火离人与排队拥堵沿用原有命令码，只是载荷换成区域触发结构体，
 *           因此 NVR 与 IPC 必须同版本升级，旧版 NVR 会把同一命令码按 AI 目标结构解析
 */
UINT32 get_region_trigger_alarm_type(Event::Type_E enEventType)
{
    switch (enEventType)
    {
    case Event::Type_E::OPEN_FLAME_LEAVE: return NET_ALARM_OPEN_FLAME_LEAVE;
    case Event::Type_E::QUEUE_CROWDING:   return NET_ALARM_QUEUE_CROWDING;
    default:                              return 0;
    }
}

/**
 * @brief   : 获取 AI 目标事件对应的 TVSDK 告警命令
 * @param    {Event::Type_E} enEventType 事件类型
 * @return   {UINT32} TVSDK 告警命令，0 表示不支持
 */
UINT32 get_ai_object_alarm_type(Event::Type_E enEventType)
{
    switch (enEventType)
    {
    case Event::Type_E::LOITERING_DETECT:             return NET_ALARM_LOITERING;
    case Event::Type_E::PARKING_DETECT:               return NET_ALARM_PARKING_DETECT;
    case Event::Type_E::LONG_TIME_STAY:               return NET_ALARM_LONG_TIME_STAY;
    case Event::Type_E::FACE_DETECT:                  return NET_ALARM_FACE_DETECT;
    // case Event::Type_E::FACE_RECOGNITION:             return NET_ALARM_FACE_CAPTURE;
    // case Event::Type_E::FACE_CAPTURE:                 return NET_ALARM_FACE_CAPTURE;
    case Event::Type_E::CROWD_GATHERING:              return NET_ALARM_CROWD_GATHERING;
    case Event::Type_E::SLEEP_ON_DUTY:                return NET_ALARM_SLEEP_ON_DUTY;
    case Event::Type_E::LEAVE_POST:                   return NET_ALARM_LEAVE_POST;
    case Event::Type_E::PERSON_FALL_DOWN:             return NET_ALARM_PERSON_FALL;
    case Event::Type_E::FENCE_CLIMBING:               return NET_ALARM_FENCE_CLIMBING;
    case Event::Type_E::CLIMB_DETECTION:              return NET_ALARM_CLIMB_DETECTION;
    case Event::Type_E::SMOKING:                      return NET_ALARM_SMOKING;
    case Event::Type_E::PHONE_USAGE:                  return NET_ALARM_PHONE_USAGE;
    case Event::Type_E::SMOKE_FIRE:                   return NET_ALARM_SMOKE_FIRE;
    case Event::Type_E::OPEN_FLAME:                   return NET_ALARM_OPEN_FLAME;
    case Event::Type_E::MANHOLE_COVER_ABNORMAL:       return NET_ALARM_MANHOLE_COVER_ABNORMAL;
    case Event::Type_E::BARE_SOIL:                    return NET_ALARM_BARE_SOIL;
    case Event::Type_E::CHANNEL_OCCUPATION:           return NET_ALARM_CHANNEL_OCCUPATION;
    //case Event::Type_E::SOCIAL_RELATIONSHIP_ANALYSIS: return NET_ALARM_SOCIAL_RELATIONSHIP;
    case Event::Type_E::FIGHT_DETECTION:              return NET_ALARM_FIGHT_DETECTION;
    case Event::Type_E::FIRE_EQUIPMENT_ABNORMAL:      return NET_ALARM_FIRE_EQUIPMENT_ABNORMAL;
    case Event::Type_E::MOUSE_INFESTATION:            return NET_ALARM_MOUSE_INFESTATION;
    case Event::Type_E::KITCHEN_CLOTHING_COMPLIANCE:  return NET_ALARM_KITCHEN_CLOTHING;
    case Event::Type_E::PET_RECOGNITION:              return NET_ALARM_PET_RECOGNITION;
    #if defined(CAP_TV3881TJY_CLASSROOM_CONFIG) && CAP_TV3881TJY_CLASSROOM_CONFIG
    case Event::Type_E::CLASSROOM_GUIDING:             return NET_ALARM_CLASSROOM_GUIDING;
    case Event::Type_E::CLASSROOM_INTERACT:            return NET_ALARM_CLASSROOM_INTERACT;
    #endif
    case Event::Type_E::HOLE_PROTECTION_BAR:          return NET_ALARM_HOLE_PROTECTION_BAR;
    case Event::Type_E::PEDESTRIAN_INTRUSION:         return NET_ALARM_PEDESTRIAN_INTRUSION;
    case Event::Type_E::PERSON_TRIP:                  return NET_ALARM_PERSON_TRIP;
    case Event::Type_E::SAFETY_HELMET:                return NET_ALARM_HELMET_MISSING;
    case Event::Type_E::REFLECTIVE_CLOTHING:          return NET_ALARM_NO_REFLECTIVE_VEST;
    case Event::Type_E::HIGH_ALTITUDE_SEATBELT:       return NET_ALARM_HIGH_ALTITUDE_SEATBELT;
    case Event::Type_E::CONSTRUCTION_OCCUPY_ROAD:     return NET_ALARM_CONSTRUCTION_OCCUPY_ROAD;
    case Event::Type_E::EMERGENCY_LANE_OCCUPANCY:     return NET_ALARM_EMERGENCY_LANE_OCCUPANCY;
    case Event::Type_E::REVERSE_DIRECTION:            return NET_ALARM_REVERSE_DIRECTION;
    case Event::Type_E::NON_MOTOR_VEHICLE_INTRUSION:  return NET_ALARM_NON_MOTOR_VEHICLE_INTRUSION;
    case Event::Type_E::ROAD_PONDING:                 return NET_ALARM_ROAD_PONDING;
    case Event::Type_E::CONGESTION:                   return NET_ALARM_CONGESTION;
    case Event::Type_E::ILLEGAL_LANE_CHANGE:          return NET_ALARM_ILLEGAL_LANE_CHANGE;
    case Event::Type_E::ELECTRIC_VEHICLE_IN_ELEVATOR: return NET_ALARM_ELECTRIC_VEHICLE_IN_ELEVATOR;
    case Event::Type_E::GARBAGE_EXPOSURE:             return NET_ALARM_GARBAGE_EXPOSURE;
    case Event::Type_E::GARBAGE_OVERFLOW:             return NET_ALARM_GARBAGE_OVERFLOW;
    case Event::Type_E::SCENE_CHANGE:                 return NET_ALARM_SCENE_CHANGE;
    case Event::Type_E::AUDIO_ANOMALY:                return NET_ALARM_AUDIO_ANOMALY;
    case Event::Type_E::AUDIO_SUDDEN_RISE:            return NET_ALARM_AUDIO_SUDDEN_RISE;
    case Event::Type_E::AUDIO_SUDDEN_DROP:            return NET_ALARM_AUDIO_SUDDEN_DROP;
    default:                                          return 0;
    }
}

#if CAP_SCENE_SMART_RETAIL
/**
 * @brief   : 获取智慧零售场景事件对应的 TVSDK 告警命令
 * @param    {Event::Type_E} enEventType 事件类型
 * @return   {UINT32} TVSDK 告警命令，0 表示该事件不走智慧零售专用结构
 * @note     五个事件各用专用结构体承载推送内容，客流热力与吧台卫生沿用原有命令码，
 *           只是载荷不再是 AI 目标结构，因此 NVR 与 IPC 必须同版本升级
 */
UINT32 get_retail_scene_alarm_type(Event::Type_E enEventType)
{
    switch (enEventType)
    {
    case Event::Type_E::FLOW_HEAT_STATISTICS: return NET_ALARM_FLOW_HEAT_STATISTICS;
    case Event::Type_E::BAR_COUNTER_HYGIENE:  return NET_ALARM_BAR_COUNTER_HYGIENE;
    case Event::Type_E::PEOPLE_COUNTING:      return NET_ALARM_PEOPLE_COUNTING;
    case Event::Type_E::REGION_STAY:          return NET_ALARM_REGION_STAY;
    case Event::Type_E::SHELF_PLACEMENT:      return NET_ALARM_SHELF_PLACEMENT;
    default:                                  return 0;
    }
}
#endif

/**
 * @brief   : 获取车牌识别事件对应的 TVSDK 告警命令
 * @param    {Event::Type_E} enEventType 事件类型
 * @return   {UINT32} TVSDK 告警命令，0 表示不支持
 */
UINT32 get_plate_alarm_type(Event::Type_E enEventType)
{
    switch (enEventType)
    {
    case Event::Type_E::PLATE_NUMBER:                 return NET_ALARM_PLATE_RECOGNITION;
    default:                                          return 0;
    }
}

/**
 * @brief   : 判断是否是统计类事件
 * @param    {Event::Type_E} enEventType 事件类型
 * @return   {bool} true：统计类事件 false：非统计类事件
 */
bool is_statistics_event(Event::Type_E enEventType)
{
    switch (enEventType)
    {
#if CAP_AI_PEOPLE_STATISTICS
    case Event::Type_E::PEOPLE_FLOW_STATISTICS:
    case Event::Type_E::PEOPLE_DENSITY_DETECTION:
        return true;
#endif
    default:
        return false;
    }
}

/**
 * @brief   : 推送普通 TVSDK 告警
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 * @param    {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 */
void push_basic_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    const long long llPushStartMs = TimeUtils_NS::get_currentTimestampMs();

    /* 新 SDK 的图片字段内嵌在告警结构中，使用堆内存避免事件线程栈承载 1 MiB 报文。 */
    std::unique_ptr<NET_AlarmBasicInfo_S> pInfo(new NET_AlarmBasicInfo_S());
    NET_AlarmBasicInfo_S &stInfo = *pInfo;
    stInfo.uAlarmType = dwAlarmType;
    stInfo.llTimestampMs = get_context_timestamp_ms(stContext);

    if (stContext.nChnId >= 0 && stContext.nChnId < NET_MAX_ALARM_IN_NUM)
    {
        pInfo->byChannel[stContext.nChnId] = 1;
    }

    const EventTvSdkImage_S &stPanoramaImage =
        stContext.stPanoramaImage.vecJpeg.empty() && stContext.pTvSdkPayload
            ? stContext.pTvSdkPayload->stPanoramaImage
            : stContext.stPanoramaImage;
    stInfo.uPanoramaImgLen = copy_tvsdk_image(stInfo.byPanoramaImg, stPanoramaImage);

    const int nRet = ControlManage::instance()->tvsdk_push_alarm(
        static_cast<int>(stInfo.uAlarmType), pInfo.get(), sizeof(stInfo));
    if (nRet < 0)
    {
        dlog_warn("TVSDK推送普通告警失败: cmd[0x%x] ret[%d]", stInfo.uAlarmType, nRet);
    }
    else
    {
        dlog_info("TVSDK推送普通告警成功: cmd[0x%x] timestamp[%lld]",
                  stInfo.uAlarmType,
                  static_cast<long long>(stInfo.llTimestampMs));
    }

    /*
     * perf: 告警推送耗时探针。超过阈值说明TVSDK链路（含1MB结构拷贝）影响事件线程，
     * 结合RTSP丢帧日志可判断卡顿是否与TVSDK推送相关。
     */
    const long long llPushCostMs = TimeUtils_NS::get_currentTimestampMs() - llPushStartMs;
    if (llPushCostMs > TVSDK_PUSH_WARN_MS)
    {
        dlog_warn("TVSDK告警推送耗时过长: cmd[0x%x] cost[%lldms]",
                  pInfo->uAlarmType,
                  llPushCostMs);
    }
}

/**
 * @brief   : 推送周界 TVSDK 告警
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 * @param    {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 */
void push_rule_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    std::unique_ptr<NET_AlarmRuleInfo_S> pInfo(new NET_AlarmRuleInfo_S());
    NET_AlarmRuleInfo_S &stInfo = *pInfo;
    stInfo.uAlarmType = dwAlarmType;
    stInfo.uChannel = static_cast<UINT32>(stContext.nChnId < 0 ? 0 : stContext.nChnId);
    stInfo.uRuleID = static_cast<UINT32>(std::max(0, get_context_attr_int(stContext, "rule_id", 0)));
    stInfo.uRuleType = stInfo.uAlarmType;
    stInfo.uTargetID = static_cast<UINT32>(std::max(0, stContext.nTargetId));
    stInfo.uObjectType = static_cast<UINT32>(std::max(0, stContext.nObjectType));
    stInfo.fConfidence = stContext.fConfidence;
    stInfo.nLeft = stContext.nLeft;
    stInfo.nTop = stContext.nTop;
    stInfo.nRight = stContext.nRight;
    stInfo.nBottom = stContext.nBottom;
    stInfo.llTimestampMs = get_context_timestamp_ms(stContext);

    const EventTvSdkImage_S &stPanoramaImage =
        stContext.stPanoramaImage.vecJpeg.empty() && stContext.pTvSdkPayload
            ? stContext.pTvSdkPayload->stPanoramaImage
            : stContext.stPanoramaImage;

    stInfo.uPanoramaImgLen = copy_tvsdk_image(stInfo.byPanoramaImg, stPanoramaImage);
    stInfo.uTargetImgLen = copy_tvsdk_image(stInfo.byTargetImg, stContext.stTargetImage);

    dlog_info("TVSDK周界告警内容: cmd[0x%x], event[%d], chn[%u], rule[%u], target[%u], objType[%u], timestamp[%lld], "
              "rect[%d,%d,%d,%d], contextPanorama[%zu], contextTarget[%zu], payload[%d], "
              "sendPanorama[%u], sendTarget[%u], structSize[%zu]",
              stInfo.uAlarmType,
              static_cast<int>(stContext.enEventType),
              stInfo.uChannel,
              stInfo.uRuleID,
              stInfo.uTargetID,
              stInfo.uObjectType,
              static_cast<long long>(stInfo.llTimestampMs),
              stInfo.nLeft,
              stInfo.nTop,
              stInfo.nRight,
              stInfo.nBottom,
              stContext.stPanoramaImage.vecJpeg.size(),
              stContext.stTargetImage.vecJpeg.size(),
              stContext.pTvSdkPayload ? 1 : 0,
              stInfo.uPanoramaImgLen,
              stInfo.uTargetImgLen,
              sizeof(stInfo));

    const int nRet = ControlManage::instance()->tvsdk_push_alarm(
        static_cast<int>(stInfo.uAlarmType), pInfo.get(), sizeof(stInfo));
    if (nRet < 0)
    {
        dlog_warn("TVSDK推送周界告警失败: cmd[0x%x] ret[%d]", stInfo.uAlarmType, nRet);
    }
    else
    {
        dlog_info("TVSDK推送周界告警成功: cmd[0x%x]", stInfo.uAlarmType);
    }
}

/**
 * @brief   : 推送 AI 目标 TVSDK 告警
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 * @param    {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 */
void push_ai_object_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    std::unique_ptr<NET_AlarmAiObjectInfo_S> pInfo(new NET_AlarmAiObjectInfo_S());
    NET_AlarmAiObjectInfo_S &stInfo = *pInfo;
    stInfo.uAlarmType = dwAlarmType;
    stInfo.uChannel = static_cast<UINT32>(stContext.nChnId < 0 ? 0 : stContext.nChnId);
    stInfo.uObjectType = static_cast<UINT32>(std::max(0, stContext.nObjectType));
    stInfo.fConfidence = stContext.fConfidence;
    stInfo.nLeft = stContext.nLeft;
    stInfo.nTop = stContext.nTop;
    stInfo.nRight = stContext.nRight;
    stInfo.nBottom = stContext.nBottom;
    /* strObjectID：默认按框架旧行为取目标 ID；调用方给了覆盖串（课堂班级级触发器的
       ev_seq 对账键）就用它——那类事件没有具体目标，nTargetId 恒 -1 没有信息量 */
    if (!stContext.strObjectId.empty())
    {
        copy_tvsdk_string(stInfo.strObjectID, stContext.strObjectId);
    }
    else
    {
        copy_tvsdk_string(stInfo.strObjectID, std::to_string(stContext.nTargetId));
    }
    stInfo.llTimestampMs = get_context_timestamp_ms(stContext);

    const EventTvSdkImage_S &stPanoramaImage =
        stContext.stPanoramaImage.vecJpeg.empty() && stContext.pTvSdkPayload
            ? stContext.pTvSdkPayload->stPanoramaImage
            : stContext.stPanoramaImage;

    stInfo.uPanoramaImgLen = copy_tvsdk_image(stInfo.byPanoramaImg, stPanoramaImage);
    stInfo.uImgLen = copy_tvsdk_image(stInfo.byImgData, stContext.stTargetImage);

    dlog_info("TVSDK AI目标告警内容: cmd[0x%x], event[%d], chn[%u], target[%d], objType[%u], timestamp[%lld], "
              "rect[%d,%d,%d,%d], contextPanorama[%zu], contextTarget[%zu], payload[%d], "
              "sendPanorama[%u], sendTarget[%u], structSize[%zu]",
              stInfo.uAlarmType,
              static_cast<int>(stContext.enEventType),
              stInfo.uChannel,
              stContext.nTargetId,
              stInfo.uObjectType,
              static_cast<long long>(stInfo.llTimestampMs),
              stInfo.nLeft,
              stInfo.nTop,
              stInfo.nRight,
              stInfo.nBottom,
              stContext.stPanoramaImage.vecJpeg.size(),
              stContext.stTargetImage.vecJpeg.size(),
              stContext.pTvSdkPayload ? 1 : 0,
              stInfo.uPanoramaImgLen,
              stInfo.uImgLen,
              sizeof(stInfo));

    const int nRet = ControlManage::instance()->tvsdk_push_alarm(
        static_cast<int>(stInfo.uAlarmType), pInfo.get(), sizeof(stInfo));
    if (nRet < 0)
    {
        dlog_warn("TVSDK推送AI目标告警失败: cmd[0x%x] ret[%d]", stInfo.uAlarmType, nRet);
    }
    else
    {
        dlog_info("TVSDK推送AI目标告警成功: cmd[0x%x]", stInfo.uAlarmType);
    }
}

/**
 * @brief   : 推送多区域触发 TVSDK 告警
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 * @param    {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 * @note     只上报本帧触发的区域：人数取触发项计数，不做人数统计的事件保持 0；
 *           区域几何沿用配置侧的原始坐标，NVR 可直接用配置坐标绘制覆盖层
 */
void push_region_trigger_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    std::unique_ptr<NET_AlarmRegionTriggerInfo_S> pInfo(new NET_AlarmRegionTriggerInfo_S());
    NET_AlarmRegionTriggerInfo_S &stInfo = *pInfo;
    stInfo.uAlarmType = dwAlarmType;
    stInfo.uChannel = static_cast<UINT32>(stContext.nChnId < 0 ? 0 : stContext.nChnId);
    stInfo.uObjectType = static_cast<UINT32>(std::max(0, stContext.nObjectType));
    stInfo.fConfidence = stContext.fConfidence;
    stInfo.nLeft = stContext.nLeft;
    stInfo.nTop = stContext.nTop;
    stInfo.nRight = stContext.nRight;
    stInfo.nBottom = stContext.nBottom;
    copy_tvsdk_string(stInfo.strObjectID, std::to_string(stContext.nTargetId));
    stInfo.llTimestampMs = get_context_timestamp_ms(stContext);

    const EventTvSdkRegionTriggerPayload_S *pstRegionPayload =
        (stContext.pTvSdkPayload && stContext.pTvSdkPayload->enType == EventTvSdkPayloadType_E::REGION_TRIGGER)
            ? &stContext.pTvSdkPayload->stRegionTrigger
            : nullptr;
    if (pstRegionPayload != nullptr)
    {
        const size_t nRegionCount = std::min(pstRegionPayload->vecRegions.size(),
                                             static_cast<size_t>(NET_ALARM_REGION_MAX_NUM));
        stInfo.uRegionCount = static_cast<UINT32>(nRegionCount);
        for (size_t nRegionIdx = 0; nRegionIdx < nRegionCount; ++nRegionIdx)
        {
            const EventTvSdkRegionItem_S &stSrc = pstRegionPayload->vecRegions[nRegionIdx];
            NET_AlarmRegionItem_S &stDst = stInfo.stRegions[nRegionIdx];
            stDst.uRuleID = static_cast<UINT32>(std::max(0, stSrc.nRuleId));
            stDst.uPeopleCount = stSrc.nPeopleCount;

            const size_t nPointCount = std::min(stSrc.vecPoints.size(),
                                                static_cast<size_t>(NET_AI_SIMPLE_REGION_POINT_MAX_NUM));
            stDst.uPointCount = static_cast<UINT32>(nPointCount);
            for (size_t nPointIdx = 0; nPointIdx < nPointCount; ++nPointIdx)
            {
                stDst.afPointX[nPointIdx] = stSrc.vecPoints[nPointIdx].fX;
                stDst.afPointY[nPointIdx] = stSrc.vecPoints[nPointIdx].fY;
            }
        }
    }

    const EventTvSdkImage_S &stPanoramaImage =
        stContext.stPanoramaImage.vecJpeg.empty() && stContext.pTvSdkPayload
            ? stContext.pTvSdkPayload->stPanoramaImage
            : stContext.stPanoramaImage;

    stInfo.uPanoramaImgLen = copy_tvsdk_image(stInfo.byPanoramaImg, stPanoramaImage);
    stInfo.uImgLen = copy_tvsdk_image(stInfo.byImgData, stContext.stTargetImage);

    dlog_info("TVSDK区域触发告警内容: cmd[0x%x], event[%d], chn[%u], 区域数[%u], objType[%u], timestamp[%lld], "
              "全景[%u], 特写[%u], structSize[%zu]",
              stInfo.uAlarmType,
              static_cast<int>(stContext.enEventType),
              stInfo.uChannel,
              stInfo.uRegionCount,
              stInfo.uObjectType,
              static_cast<long long>(stInfo.llTimestampMs),
              stInfo.uPanoramaImgLen,
              stInfo.uImgLen,
              sizeof(stInfo));

    const int nRet = ControlManage::instance()->tvsdk_push_alarm(
        static_cast<int>(stInfo.uAlarmType), pInfo.get(), sizeof(stInfo));
    if (nRet < 0)
    {
        dlog_warn("TVSDK推送区域触发告警失败: cmd[0x%x] ret[%d]", stInfo.uAlarmType, nRet);
    }
    else
    {
        dlog_info("TVSDK推送区域触发告警成功: cmd[0x%x]", stInfo.uAlarmType);
    }
}

/**
 * @brief   : 推送异常 TVSDK 告警
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 * @param    {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 */
void push_exception_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    NET_AlarmExceptionInfo_S stInfo;
    memset(&stInfo, 0, sizeof(stInfo));
    stInfo.uAlarmType = dwAlarmType;
    stInfo.uChannel = static_cast<UINT32>(stContext.nChnId < 0 ? 0 : stContext.nChnId);
    stInfo.uDiskNo = 0;
    stInfo.uStatus = 1;
    int nRet = ControlManage::instance()->tvsdk_push_alarm(static_cast<int>(stInfo.uAlarmType), &stInfo, sizeof(stInfo));
    if (nRet < 0)
    {
        dlog_warn("TVSDK推送异常告警失败: cmd[0x%x] ret[%d]", stInfo.uAlarmType, nRet);
    }
    else
    {
        dlog_info("TVSDK推送异常告警成功: cmd[0x%x]", stInfo.uAlarmType);
    }
}

/**
 * @brief   : 推送人脸比对 TVSDK 告警
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 * @return   {void}
 */
void push_face_compare_alarm(const EventTriggerContext_S &stContext)
{
    if (!stContext.pTvSdkPayload || stContext.pTvSdkPayload->enType != EventTvSdkPayloadType_E::FACE_COMPARE)
    {
        return;
    }

    const Event::FaceCompareInfo_S &stSrc = stContext.pTvSdkPayload->stFaceCompare.stFaceCompareInfo;
    std::unique_ptr<NET_AlarmFaceCompareInfo_S> pInfo(new NET_AlarmFaceCompareInfo_S());
    NET_AlarmFaceCompareInfo_S &stInfo = *pInfo;

    int nChannel = stContext.nChnId;
    if (nChannel < 0)
    {
        nChannel = stSrc.stInfo.nChnId;
    }
    if (nChannel < 0)
    {
        nChannel = 0;
    }

    stInfo.uAlarmType = NET_ALARM_FACE_COMPARE;
    stInfo.uChannel = static_cast<UINT32>(nChannel);
    stInfo.llTimestampMs = stSrc.stInfo.lTimestamp > 0 ? stSrc.stInfo.lTimestamp : stContext.llTimestamp;
    stInfo.nEventId = stSrc.nEventId;
    stInfo.nCompResult = stSrc.nCompResult;
    stInfo.nSimilarity = stSrc.nSimilarity;
    stInfo.nFaceId = stSrc.nFaceId;
    copy_tvsdk_string(stInfo.strFaceLibName, stSrc.strFaceLibName);
    copy_tvsdk_string(stInfo.strFaceName, stSrc.strFaceName);
    copy_tvsdk_string(stInfo.strLibFacePath, stSrc.strLibFacePath);
    copy_tvsdk_string(stInfo.strCapFacePath, stSrc.strCapFacePath);
    copy_tvsdk_string(stInfo.strCapImagePath, stSrc.strCapImagePath);

    std::vector<unsigned char> vecLibFaceImage;
    std::vector<unsigned char> vecCapFaceImage;
    load_tvsdk_image_file(stSrc.strLibFacePath, vecLibFaceImage);
    load_tvsdk_image_file(stSrc.strCapFacePath, vecCapFaceImage);
    stInfo.uLibFaceImgLen = copy_tvsdk_image(stInfo.byLibFaceImg, vecLibFaceImage);
    stInfo.uCapFaceImgLen = copy_tvsdk_image(stInfo.byCapFaceImg, vecCapFaceImage);

    dlog_info("TVSDK人脸比对告警填充: cmd[0x%x] 通道[%u] 事件ID[%d] 结果[%d] 相似度[%d] "
              "人脸ID[%d] 库[%s] 名称[%s] 库图长度[%u] 抓拍图长度[%u] buf_len[%zu]",
              stInfo.uAlarmType,
              stInfo.uChannel,
              stInfo.nEventId,
              stInfo.nCompResult,
              stInfo.nSimilarity,
              stInfo.nFaceId,
              stInfo.strFaceLibName,
              stInfo.strFaceName,
              stInfo.uLibFaceImgLen,
              stInfo.uCapFaceImgLen,
              sizeof(stInfo));

    const int nRet = ControlManage::instance()->tvsdk_push_alarm(
        static_cast<int>(stInfo.uAlarmType), pInfo.get(), sizeof(stInfo));
    if (nRet < 0)
    {
        dlog_warn("TVSDK推送人脸比对告警失败: cmd[0x%x] ret[%d]", stInfo.uAlarmType, nRet);
    }
    else
    {
        dlog_info("TVSDK推送人脸比对告警成功: cmd[0x%x]", stInfo.uAlarmType);
    }
}

/**
 * @brief   : 推送车牌识别 TVSDK 告警
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 * @param    {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 */
void push_plate_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    std::unique_ptr<NET_AlarmPlateInfo_S> pInfo(new NET_AlarmPlateInfo_S());
    NET_AlarmPlateInfo_S &stInfo = *pInfo;
    stInfo.uAlarmType = dwAlarmType;
    stInfo.uChannel = static_cast<UINT32>(stContext.nChnId < 0 ? 0 : stContext.nChnId);
    stInfo.fConfidence = stContext.fConfidence;

    if (stContext.pTvSdkPayload && stContext.pTvSdkPayload->enType == EventTvSdkPayloadType_E::PLATE)
    {
        const EventTvSdkPlatePayload_S &stPlatePayload = stContext.pTvSdkPayload->stPlate;
        copy_tvsdk_string(stInfo.strPlateNumber, stPlatePayload.strPlateNumber);
        stInfo.uPlateColor = stPlatePayload.dwPlateColor;
        stInfo.uVehicleType = stPlatePayload.dwVehicleType;
        stInfo.uSpeed = stPlatePayload.dwSpeed;
        stInfo.uLaneNo = stPlatePayload.dwLaneNo;
    }

    stInfo.uPlateImgLen = copy_tvsdk_image(stInfo.byPlateImg, stContext.stTargetImage);

    dlog_info("TVSDK车牌识别告警内容: cmd[0x%x], chn[%u], plate[%s], confidence[%.2f], buf_len[%zu]",
              stInfo.uAlarmType,
              stInfo.uChannel,
              stInfo.strPlateNumber,
              stInfo.fConfidence,
              sizeof(stInfo));

    const int nRet = ControlManage::instance()->tvsdk_push_alarm(
        static_cast<int>(stInfo.uAlarmType), pInfo.get(), sizeof(stInfo));
    if (nRet < 0)
    {
        dlog_warn("TVSDK推送车牌识别告警失败: cmd[0x%x] ret[%d]", stInfo.uAlarmType, nRet);
    }
    else
    {
        dlog_info("TVSDK推送车牌识别告警成功: cmd[0x%x]", stInfo.uAlarmType);
    }
}

/**
 * @brief   : 填充统计类目标快照
 * @param    {EventTvSdkTarget_S} &stSrc 源目标快照
 * @param    {NET_AlarmStatisticsTarget_S} &stDst 目标协议结构
 * @return   {void}
 */
void fill_statistics_target(const EventTvSdkTarget_S &stSrc, NET_AlarmStatisticsTarget_S &stDst)
{
    stDst.nTrackID = stSrc.nTrackId;
    stDst.uRuleID = static_cast<UINT32>(std::max(0, stSrc.nRuleId));
    stDst.uSnapshotType = static_cast<UINT32>(std::max(0, stSrc.nSnapshotType));
    stDst.nLeft = stSrc.nLeft;
    stDst.nTop = stSrc.nTop;
    stDst.nRight = stSrc.nRight;
    stDst.nBottom = stSrc.nBottom;
    stDst.llTimestampMs = stSrc.llTimestampMs;
    stDst.nDirection = stSrc.nDirection;
    stDst.uImgLen = copy_tvsdk_image(stDst.byImgData, stSrc.vecJpeg);
}

/**
 * @brief   : 推送统计类 TVSDK 告警
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 * @return   {void}
 */
void push_statistics_alarm(const EventTriggerContext_S &stContext)
{
    if (!stContext.pTvSdkPayload || stContext.pTvSdkPayload->enType != EventTvSdkPayloadType_E::STATISTICS)
    {
        return;
    }

    const EventTvSdkStatisticsPayload_S &stPayload = stContext.pTvSdkPayload->stStatistics;
    std::unique_ptr<NET_AlarmStatisticsInfo_S> pInfo(new NET_AlarmStatisticsInfo_S());
    NET_AlarmStatisticsInfo_S &stInfo = *pInfo;
    stInfo.uChannel = static_cast<UINT32>(stContext.nChnId < 0 ? 0 : stContext.nChnId);
    stInfo.uRuleID = static_cast<UINT32>(std::max(0, stPayload.nRuleId));
    stInfo.llTimestampMs = stPayload.llTimestampMs > 0 ? stPayload.llTimestampMs : stContext.llTimestamp;
    stInfo.uReportSeq = stPayload.nReportSeq;
    stInfo.uEnterCount = stPayload.nEnterCount;
    stInfo.uLeaveCount = stPayload.nLeaveCount;
    stInfo.uTotalCount = stPayload.nTotalCount;
    stInfo.uCurrentPeopleCount = stPayload.nCurrentPeopleCount;
    stInfo.uAverageStayTimeSec = stPayload.nAverageStayTimeSec;

    if (stPayload.nStatisticsType == static_cast<int>(EventTvSdkStatisticsType_E::PEOPLE_FLOW))
    {
        stInfo.uAlarmType = NET_ALARM_PEOPLE_FLOW_STATISTICS;
        stInfo.uStatisticsType = NET_STATISTICS_TYPE_PEOPLE_FLOW;
    }
    else if (stPayload.nStatisticsType == static_cast<int>(EventTvSdkStatisticsType_E::PEOPLE_DENSITY))
    {
        stInfo.uAlarmType = NET_ALARM_PEOPLE_DENSITY_STATISTICS;
        stInfo.uStatisticsType = NET_STATISTICS_TYPE_PEOPLE_DENSITY;
    }
    else
    {
        return;
    }

    const size_t nTargetCount = std::min(stPayload.vecTargets.size(),
                                         static_cast<size_t>(NET_ALARM_STATISTICS_TARGET_MAX_NUM));
    stInfo.uTargetCount = static_cast<UINT32>(nTargetCount);
    for (size_t i = 0; i < nTargetCount; ++i)
    {
        fill_statistics_target(stPayload.vecTargets[i], stInfo.stTargets[i]);
    }
    stInfo.uPanoramaImgLen = copy_tvsdk_image(stInfo.byPanoramaImg, stPayload.stPanoramaImage);

    dlog_info("TVSDK统计告警填充: cmd[0x%x] 通道[%u] 类型[%u] 规则[%u] 时间戳[%lld] 序号[%u] "
              "进入[%u] 离开[%u] 总数[%u] 当前人数[%u] 平均停留[%u] 目标数[%u] buf_len[%zu]",
              stInfo.uAlarmType,
              stInfo.uChannel,
              stInfo.uStatisticsType,
              stInfo.uRuleID,
              static_cast<long long>(stInfo.llTimestampMs),
              stInfo.uReportSeq,
              stInfo.uEnterCount,
              stInfo.uLeaveCount,
              stInfo.uTotalCount,
              stInfo.uCurrentPeopleCount,
              stInfo.uAverageStayTimeSec,
              stInfo.uTargetCount,
              sizeof(stInfo));
    const int nRet = ControlManage::instance()->tvsdk_push_alarm(
        static_cast<int>(stInfo.uAlarmType), pInfo.get(), sizeof(stInfo));
    if (nRet < 0)
    {
        dlog_warn("TVSDK推送统计告警失败: cmd[0x%x] ret[%d]", stInfo.uAlarmType, nRet);
    }
    else
    {
        dlog_info("TVSDK推送统计告警成功: cmd[0x%x]", stInfo.uAlarmType);
    }
}

#if CAP_SCENE_SMART_RETAIL
/**
 * @brief   : 取智慧零售告警使用的全景图
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {EventTriggerContext_S} &stContext 事件触发上下文
 * @return   {const EventTvSdkImage_S &} 上下文图片可用时返回上下文图片，否则取负载内的全景图
 */
const EventTvSdkImage_S &get_retail_panorama_image(const EventTriggerContext_S &stContext)
{
    if (!stContext.stPanoramaImage.vecJpeg.empty() || !stContext.pTvSdkPayload)
    {
        return stContext.stPanoramaImage;
    }

    return stContext.pTvSdkPayload->stPanoramaImage;
}

/**
 * @brief   : 取智慧零售事件的总数
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {EventTriggerContext_S} &stContext 事件触发上下文
 * @param   {UINT32} uFallback 上下文未携带总数时使用的兜底值
 * @return   {UINT32} 上下文属性 count 为正时取该值，否则取兜底值
 * @note     设备侧计数可能超过单次上报的目标明细上限，总数与明细数因此可能不等
 */
UINT32 get_retail_total_count(const EventTriggerContext_S &stContext, UINT32 uFallback)
{
    const int nContextCount = get_context_attr_int(stContext, "count", -1);
    return nContextCount > 0 ? static_cast<UINT32>(nContextCount) : uFallback;
}

/**
 * @brief   : 填充单个智慧零售目标明细
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {EventTvSdkRetailTarget_S} &stSrc 内部负载目标
 * @param   {NET_AlarmRetailTarget_S} &stDst 协议目标
 * @return   {void}
 */
void fill_retail_target(const EventTvSdkRetailTarget_S &stSrc, NET_AlarmRetailTarget_S &stDst)
{
    stDst.uObjectType = stSrc.nObjectType;
    stDst.fConfidence = stSrc.fConfidence;
    stDst.nLeft = stSrc.nLeft;
    stDst.nTop = stSrc.nTop;
    stDst.nRight = stSrc.nRight;
    stDst.nBottom = stSrc.nBottom;
    stDst.nTrackId = stSrc.nTrackId;
}

/**
 * @brief   : 批量填充智慧零售目标明细
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {std::vector<EventTvSdkRetailTarget_S>} &vecTargets 内部负载目标列表
 * @param   {NET_AlarmRetailTarget_S} (&astDst)[NET_ALARM_RETAIL_TARGET_MAX_NUM] 协议目标数组
 * @return   {UINT32} 实际写入条数，超出协议数组上限的明细被丢弃
 */
UINT32 fill_retail_targets(const std::vector<EventTvSdkRetailTarget_S> &vecTargets,
                           NET_AlarmRetailTarget_S (&astDst)[NET_ALARM_RETAIL_TARGET_MAX_NUM])
{
    const size_t nCount = std::min(vecTargets.size(),
                                   static_cast<size_t>(NET_ALARM_RETAIL_TARGET_MAX_NUM));
    if (nCount != vecTargets.size())
    {
        dlog_warn("智慧零售目标明细超出协议上限: source[%zu], limit[%d]", vecTargets.size(),
                  NET_ALARM_RETAIL_TARGET_MAX_NUM);
    }

    for (size_t nIndex = 0; nIndex < nCount; ++nIndex)
    {
        fill_retail_target(vecTargets[nIndex], astDst[nIndex]);
    }
    return static_cast<UINT32>(nCount);
}

/**
 * @brief   : 填充单个智慧零售区域明细
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {EventTvSdkRetailRegion_S} &stSrc 内部负载区域
 * @param   {NET_AlarmRetailRegion_S} &stDst 协议区域
 * @return   {void}
 */
void fill_retail_region(const EventTvSdkRetailRegion_S &stSrc, NET_AlarmRetailRegion_S &stDst)
{
    stDst.uRuleID = static_cast<UINT32>(std::max(0, stSrc.nRuleId));
    copy_tvsdk_string(stDst.strCategory, stSrc.strCategory);

    const size_t nPointCount = std::min(stSrc.vecPoints.size(),
                                        static_cast<size_t>(NET_AI_SIMPLE_REGION_POINT_MAX_NUM));
    stDst.uPointCount = static_cast<UINT32>(nPointCount);
    for (size_t nPointIdx = 0; nPointIdx < nPointCount; ++nPointIdx)
    {
        stDst.afPointX[nPointIdx] = stSrc.vecPoints[nPointIdx].fX;
        stDst.afPointY[nPointIdx] = stSrc.vecPoints[nPointIdx].fY;
    }
}

/**
 * @brief   : 批量填充智慧零售区域明细
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {std::vector<EventTvSdkRetailRegion_S>} &vecRegions 内部负载区域列表
 * @param   {NET_AlarmRetailRegion_S} (&astDst)[NET_ALARM_REGION_MAX_NUM] 协议区域数组
 * @return   {UINT32} 实际写入条数，超出协议数组上限的区域被丢弃
 */
UINT32 fill_retail_regions(const std::vector<EventTvSdkRetailRegion_S> &vecRegions,
                           NET_AlarmRetailRegion_S (&astDst)[NET_ALARM_REGION_MAX_NUM])
{
    const size_t nCount = std::min(vecRegions.size(), static_cast<size_t>(NET_ALARM_REGION_MAX_NUM));
    if (nCount != vecRegions.size())
    {
        dlog_warn("智慧零售区域明细超出协议上限: source[%zu], limit[%d]", vecRegions.size(),
                  NET_ALARM_REGION_MAX_NUM);
    }

    for (size_t nIndex = 0; nIndex < nCount; ++nIndex)
    {
        fill_retail_region(vecRegions[nIndex], astDst[nIndex]);
    }
    return static_cast<UINT32>(nCount);
}

/**
 * @brief   : 推送智慧零售告警并统一记录结果
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {UINT32} dwAlarmType TVSDK 告警命令
 * @param   {const void *} pData 报文首地址
 * @param   {size_t} nSize 报文字节数
 * @param   {const char *} pstrName 事件中文名，仅用于日志
 * @return   {void}
 */
void submit_retail_alarm(UINT32 dwAlarmType, const void *pData, size_t nSize, const char *pstrName)
{
    const int nRet = ControlManage::instance()->tvsdk_push_alarm(
        static_cast<int>(dwAlarmType), pData, static_cast<int>(nSize));
    if (nRet < 0)
    {
        dlog_warn("TVSDK推送%s告警失败: cmd[0x%x] ret[%d]", pstrName, dwAlarmType, nRet);
    }
    else
    {
        dlog_info("TVSDK推送%s告警成功: cmd[0x%x]", pstrName, dwAlarmType);
    }
}

/**
 * @brief   : 推送人员计数 TVSDK 告警(0x3047)
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {EventTriggerContext_S} &stContext 事件触发上下文
 * @param   {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 * @note     负载类型不匹配时不推送，避免把其它事件的载荷按人员计数结构解析
 */
void push_people_counting_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    const EventTvSdkPeopleCountingPayload_S *pstPayload =
        (stContext.pTvSdkPayload &&
         stContext.pTvSdkPayload->enType == EventTvSdkPayloadType_E::RETAIL_PEOPLE_COUNTING)
            ? &stContext.pTvSdkPayload->stPeopleCounting
            : nullptr;
    if (pstPayload == nullptr)
    {
        dlog_warn("TVSDK人员计数告警缺少负载: event[%d]", static_cast<int>(stContext.enEventType));
        return;
    }

    std::unique_ptr<NET_AlarmPeopleCountingInfo_S> pInfo(new NET_AlarmPeopleCountingInfo_S());
    NET_AlarmPeopleCountingInfo_S &stInfo = *pInfo;
    stInfo.uAlarmType = dwAlarmType;
    stInfo.uChannel = static_cast<UINT32>(stContext.nChnId < 0 ? 0 : stContext.nChnId);
    stInfo.llTimestampMs = pstPayload->llTimestampMs > 0 ? pstPayload->llTimestampMs
                                                         : get_context_timestamp_ms(stContext);
    stInfo.uTargetCount = fill_retail_targets(pstPayload->vecTargets, stInfo.stTargets);
    stInfo.uPeopleCount = get_retail_total_count(stContext, stInfo.uTargetCount);
    stInfo.uPanoramaImgLen = copy_tvsdk_image(stInfo.byPanoramaImg, get_retail_panorama_image(stContext));

    dlog_info("TVSDK人员计数告警内容: cmd[0x%x], chn[%u], 目标数[%u], 人数[%u], timestamp[%lld], 全景[%u], "
              "structSize[%zu]",
              stInfo.uAlarmType, stInfo.uChannel, stInfo.uTargetCount, stInfo.uPeopleCount,
              static_cast<long long>(stInfo.llTimestampMs), stInfo.uPanoramaImgLen, sizeof(stInfo));

    submit_retail_alarm(stInfo.uAlarmType, pInfo.get(), sizeof(stInfo), "人员计数");
}

/**
 * @brief   : 推送区域停留识别 TVSDK 告警(0x3048)
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {EventTriggerContext_S} &stContext 事件触发上下文
 * @param   {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 */
void push_region_stay_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    const EventTvSdkRegionStayPayload_S *pstPayload =
        (stContext.pTvSdkPayload && stContext.pTvSdkPayload->enType == EventTvSdkPayloadType_E::RETAIL_REGION_STAY)
            ? &stContext.pTvSdkPayload->stRegionStay
            : nullptr;
    if (pstPayload == nullptr)
    {
        dlog_warn("TVSDK区域停留识别告警缺少负载: event[%d]", static_cast<int>(stContext.enEventType));
        return;
    }

    std::unique_ptr<NET_AlarmRegionStayInfo_S> pInfo(new NET_AlarmRegionStayInfo_S());
    NET_AlarmRegionStayInfo_S &stInfo = *pInfo;
    stInfo.uAlarmType = dwAlarmType;
    stInfo.uChannel = static_cast<UINT32>(stContext.nChnId < 0 ? 0 : stContext.nChnId);
    stInfo.llTimestampMs = pstPayload->llTimestampMs > 0 ? pstPayload->llTimestampMs
                                                         : get_context_timestamp_ms(stContext);
    stInfo.uStayDurationSec = pstPayload->nStayDurationSec;
    stInfo.uTargetCount = fill_retail_targets(pstPayload->vecTargets, stInfo.stTargets);
    stInfo.uPeopleCount = get_retail_total_count(stContext, stInfo.uTargetCount);
    stInfo.uPanoramaImgLen = copy_tvsdk_image(stInfo.byPanoramaImg, get_retail_panorama_image(stContext));

    /* 目标特写优先取上下文图片，上下文没有时取负载内的目标图。 */
    const EventTvSdkImage_S &stTargetImage = stContext.stTargetImage.vecJpeg.empty()
                                                 ? pstPayload->stTargetImage
                                                 : stContext.stTargetImage;
    stInfo.uTargetImgLen = copy_tvsdk_image(stInfo.byTargetImg, stTargetImage);

    dlog_info("TVSDK区域停留识别告警内容: cmd[0x%x], chn[%u], 目标数[%u], 人数[%u], 停留[%u]s, "
              "timestamp[%lld], 全景[%u], 目标图[%u], structSize[%zu]",
              stInfo.uAlarmType, stInfo.uChannel, stInfo.uTargetCount, stInfo.uPeopleCount,
              stInfo.uStayDurationSec, static_cast<long long>(stInfo.llTimestampMs),
              stInfo.uPanoramaImgLen, stInfo.uTargetImgLen, sizeof(stInfo));

    submit_retail_alarm(stInfo.uAlarmType, pInfo.get(), sizeof(stInfo), "区域停留识别");
}

/**
 * @brief   : 推送货架摆放识别 TVSDK 告警(0x3049)
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {EventTriggerContext_S} &stContext 事件触发上下文
 * @param   {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 */
void push_shelf_placement_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    const EventTvSdkShelfPlacementPayload_S *pstPayload =
        (stContext.pTvSdkPayload &&
         stContext.pTvSdkPayload->enType == EventTvSdkPayloadType_E::RETAIL_SHELF_PLACEMENT)
            ? &stContext.pTvSdkPayload->stShelfPlacement
            : nullptr;
    if (pstPayload == nullptr)
    {
        dlog_warn("TVSDK货架摆放识别告警缺少负载: event[%d]", static_cast<int>(stContext.enEventType));
        return;
    }

    std::unique_ptr<NET_AlarmShelfPlacementInfo_S> pInfo(new NET_AlarmShelfPlacementInfo_S());
    NET_AlarmShelfPlacementInfo_S &stInfo = *pInfo;
    stInfo.uAlarmType = dwAlarmType;
    stInfo.uChannel = static_cast<UINT32>(stContext.nChnId < 0 ? 0 : stContext.nChnId);
    stInfo.llTimestampMs = pstPayload->llTimestampMs > 0 ? pstPayload->llTimestampMs
                                                         : get_context_timestamp_ms(stContext);
    stInfo.uOutOfStockCount = fill_retail_regions(pstPayload->vecOutOfStock, stInfo.stOutOfStock);
    stInfo.uMisplacedCount = fill_retail_regions(pstPayload->vecMisplaced, stInfo.stMisplaced);
    stInfo.uPanoramaImgLen = copy_tvsdk_image(stInfo.byPanoramaImg, get_retail_panorama_image(stContext));

    dlog_info("TVSDK货架摆放识别告警内容: cmd[0x%x], chn[%u], 缺货区域[%u], 错摆区域[%u], "
              "timestamp[%lld], 全景[%u], structSize[%zu]",
              stInfo.uAlarmType, stInfo.uChannel, stInfo.uOutOfStockCount, stInfo.uMisplacedCount,
              static_cast<long long>(stInfo.llTimestampMs), stInfo.uPanoramaImgLen, sizeof(stInfo));

    submit_retail_alarm(stInfo.uAlarmType, pInfo.get(), sizeof(stInfo), "货架摆放识别");
}

/**
 * @brief   : 推送客流热力统计 TVSDK 告警(沿用 0x3045，载荷为专用结构)
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {EventTriggerContext_S} &stContext 事件触发上下文
 * @param   {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 */
void push_flow_heat_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    const EventTvSdkFlowHeatPayload_S *pstPayload =
        (stContext.pTvSdkPayload && stContext.pTvSdkPayload->enType == EventTvSdkPayloadType_E::RETAIL_FLOW_HEAT)
            ? &stContext.pTvSdkPayload->stFlowHeat
            : nullptr;
    if (pstPayload == nullptr)
    {
        dlog_warn("TVSDK客流热力统计告警缺少负载: event[%d]", static_cast<int>(stContext.enEventType));
        return;
    }

    std::unique_ptr<NET_AlarmFlowHeatInfo_S> pInfo(new NET_AlarmFlowHeatInfo_S());
    NET_AlarmFlowHeatInfo_S &stInfo = *pInfo;
    stInfo.uAlarmType = dwAlarmType;
    stInfo.uChannel = static_cast<UINT32>(stContext.nChnId < 0 ? 0 : stContext.nChnId);
    stInfo.llTimestampMs = pstPayload->llTimestampMs > 0 ? pstPayload->llTimestampMs
                                                         : get_context_timestamp_ms(stContext);
    stInfo.uTargetCount = fill_retail_targets(pstPayload->vecTargets, stInfo.stTargets);
    stInfo.uPeopleCount = get_retail_total_count(stContext, stInfo.uTargetCount);
    stInfo.uPanoramaImgLen = copy_tvsdk_image(stInfo.byPanoramaImg, get_retail_panorama_image(stContext));

    dlog_info("TVSDK客流热力统计告警内容: cmd[0x%x], chn[%u], 人头明细[%u], 人头数[%u], timestamp[%lld], "
              "全景[%u], structSize[%zu]",
              stInfo.uAlarmType, stInfo.uChannel, stInfo.uTargetCount, stInfo.uPeopleCount,
              static_cast<long long>(stInfo.llTimestampMs), stInfo.uPanoramaImgLen, sizeof(stInfo));

    submit_retail_alarm(stInfo.uAlarmType, pInfo.get(), sizeof(stInfo), "客流热力统计");
}

/**
 * @brief   : 推送吧台卫生情况检查 TVSDK 告警(沿用 0x3046，载荷为专用结构)
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {EventTriggerContext_S} &stContext 事件触发上下文
 * @param   {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 */
void push_bar_counter_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    const EventTvSdkBarCounterPayload_S *pstPayload =
        (stContext.pTvSdkPayload && stContext.pTvSdkPayload->enType == EventTvSdkPayloadType_E::RETAIL_BAR_COUNTER)
            ? &stContext.pTvSdkPayload->stBarCounter
            : nullptr;
    if (pstPayload == nullptr)
    {
        dlog_warn("TVSDK吧台卫生情况检查告警缺少负载: event[%d]", static_cast<int>(stContext.enEventType));
        return;
    }

    std::unique_ptr<NET_AlarmBarCounterInfo_S> pInfo(new NET_AlarmBarCounterInfo_S());
    NET_AlarmBarCounterInfo_S &stInfo = *pInfo;
    stInfo.uAlarmType = dwAlarmType;
    stInfo.uChannel = static_cast<UINT32>(stContext.nChnId < 0 ? 0 : stContext.nChnId);
    stInfo.llTimestampMs = pstPayload->llTimestampMs > 0 ? pstPayload->llTimestampMs
                                                         : get_context_timestamp_ms(stContext);
    stInfo.uRegionCount = fill_retail_regions(pstPayload->vecRegions, stInfo.stRegions);
    stInfo.uTargetCount = fill_retail_targets(pstPayload->vecTargets, stInfo.stTargets);
    stInfo.uPanoramaImgLen = copy_tvsdk_image(stInfo.byPanoramaImg, get_retail_panorama_image(stContext));

    dlog_info("TVSDK吧台卫生情况检查告警内容: cmd[0x%x], chn[%u], 不合格区域[%u], 不合格目标[%u], "
              "timestamp[%lld], 全景[%u], structSize[%zu]",
              stInfo.uAlarmType, stInfo.uChannel, stInfo.uRegionCount, stInfo.uTargetCount,
              static_cast<long long>(stInfo.llTimestampMs), stInfo.uPanoramaImgLen, sizeof(stInfo));

    submit_retail_alarm(stInfo.uAlarmType, pInfo.get(), sizeof(stInfo), "吧台卫生情况检查");
}

/**
 * @brief   : 按事件类型分发智慧零售专用载荷推送
 * @author  qinjt (qinjt@kfb.cn)
 * @param   {EventTriggerContext_S} &stContext 事件触发上下文
 * @param   {UINT32} dwAlarmType TVSDK 告警命令
 * @return   {void}
 * @note     五个事件共用同一命令码区间，只按事件类型选择专用结构体填充
 */
void push_retail_scene_alarm(const EventTriggerContext_S &stContext, UINT32 dwAlarmType)
{
    switch (stContext.enEventType)
    {
    case Event::Type_E::PEOPLE_COUNTING:
        push_people_counting_alarm(stContext, dwAlarmType);
        break;
    case Event::Type_E::REGION_STAY:
        push_region_stay_alarm(stContext, dwAlarmType);
        break;
    case Event::Type_E::SHELF_PLACEMENT:
        push_shelf_placement_alarm(stContext, dwAlarmType);
        break;
    case Event::Type_E::FLOW_HEAT_STATISTICS:
        push_flow_heat_alarm(stContext, dwAlarmType);
        break;
    case Event::Type_E::BAR_COUNTER_HYGIENE:
        push_bar_counter_alarm(stContext, dwAlarmType);
        break;
    default:
        dlog_warn("TVSDK智慧零售告警事件未支持: event[%d]", static_cast<int>(stContext.enEventType));
        break;
    }
}
#endif
} // namespace
#endif

namespace
{
    /* 事件名双语表：context 落库语言跟随 4009 设置的设备语言 */
    struct EventNameEntry
    {
        Event::Type_E enType;
        const char *pCnName;
        const char *pEnName;
    };

    const EventNameEntry s_eventNameTable[] = {
        {Event::Type_E::MOTION_DETECT, "移动侦测", "Motion detection"},
        {Event::Type_E::OCCLUSION_DETECT, "遮挡侦测", "Occlusion detection"},
        {Event::Type_E::ANOMALY_ALARM, "异常报警", "Abnormal alarm"},
        {Event::Type_E::DISK_FULL, "异常报警-硬盘满", "Abnormal alarm - disk full"},
        {Event::Type_E::DISK_ERROR, "异常报警-硬盘错误", "Abnormal alarm - disk error"},
        {Event::Type_E::NET_BROKEN, "异常报警-网络断开", "Abnormal alarm - network disconnected"},
        {Event::Type_E::IP_CONFLICT, "异常报警-IP冲突", "Abnormal alarm - IP conflict"},
        {Event::Type_E::ILLEGAL_ACCESS, "异常报警-非法访问", "Abnormal alarm - illegal access"},
        {Event::Type_E::RECORD_ABNORMAL, "异常报警-录像异常", "Abnormal alarm - record abnormal"},
        {Event::Type_E::HARDWARE_ABNORMAL, "异常报警-配件版异常", "Abnormal alarm - accessory board abnormal"},
        {Event::Type_E::IP_CHANNEL_CONFLICT, "异常报警-IP通道冲突", "Abnormal alarm - IP channel conflict"},
        {Event::Type_E::STREAM_RESOLUTION_LIMIT, "异常报警-子码流分辨率/码率超限", "Abnormal alarm - sub-stream resolution/bitrate exceeded"},
        {Event::Type_E::VIDEO_SIGNAL_LOSS, "异常报警-视频信号丢失", "Abnormal alarm - video signal loss"},
        {Event::Type_E::AUDIO_ALARM, "声音报警", "Audio alarm"},
        {Event::Type_E::ALARM_INPUT, "报警输入", "Alarm input"},
        {Event::Type_E::PIR_ALARM, "PIR红外感应报警", "PIR alarm"},
        {Event::Type_E::MANUAL_SOUND_LIGHT_ALARM, "手动声光报警", "Manual sound-light alarm"},
        {Event::Type_E::LINE_CROSSING, "越界侦测", "Line crossing detection"},
        {Event::Type_E::INTRUSION, "区域入侵", "Region intrusion"},
        {Event::Type_E::ENTER_REGION, "进入区域", "Enter region"},
        {Event::Type_E::LEAVE_REGION, "离开区域", "Leave region"},
        {Event::Type_E::AUDIO_ANOMALY, "音频异常侦测", "Audio anomaly detection"},
        {Event::Type_E::AUDIO_SUDDEN_RISE, "音频异常侦测-声强陡升检测", "Audio anomaly detection - sudden rise"},
        {Event::Type_E::AUDIO_SUDDEN_DROP, "音频异常侦测-声强陡降检测", "Audio anomaly detection - sudden drop"},
        {Event::Type_E::SCENE_CHANGE, "场景变更", "Scene change"},
        {Event::Type_E::FACE_DETECT, "人脸侦测", "Face detection"},
        {Event::Type_E::FACE_RECOGNITION, "人脸识别", "Face recognition"},
        {Event::Type_E::LOITERING_DETECT, "徘徊侦测", "Loitering detection"},
        {Event::Type_E::CROWD_GATHERING, "人员聚集", "Crowd gathering"},
        {Event::Type_E::PARKING_DETECT, "停车侦测", "Parking detection"},
        {Event::Type_E::UNATTENDED_OBJECT, "物品遗留", "Unattended object"},
        {Event::Type_E::OBJECT_REMOVAL, "物品拿取", "Object removal"},
        {Event::Type_E::PET_RECOGNITION, "宠物识别", "Pet recognition"},
#if CAP_AI_PET_LEASH
        {Event::Type_E::PET_LEASH, "人宠共存识别", "Pet leash detection"},
#endif
#if CAP_SCENE_SMART_WAREHOUSING
        {Event::Type_E::WORK_UNIFORM, "工服识别", "Work uniform detection"},
        {Event::Type_E::STORAGE_SLOT_GOODS, "库位货物检测", "Storage slot goods detection"},
        {Event::Type_E::EMPTY_PALLET, "空托盘识别", "Empty pallet detection"},
#endif
#if CAP_SCENE_SMART_RETAIL
        {Event::Type_E::FLOW_HEAT_STATISTICS, "客流热力统计", "Flow heat statistics"},
        {Event::Type_E::BAR_COUNTER_HYGIENE, "吧台卫生情况检查", "Bar counter hygiene detection"},
        {Event::Type_E::PEOPLE_COUNTING, "人员计数", "People counting"},
        {Event::Type_E::REGION_STAY, "区域停留识别", "Region stay detection"},
        {Event::Type_E::SHELF_PLACEMENT, "货架摆放识别", "Shelf placement detection"},
#endif
        {Event::Type_E::FACE_CAPTURE, "人脸抓拍", "Face capture"},
        {Event::Type_E::FACE_COMPARE_SUCCESS, "人脸比对事件触发，抓拍人脸与目标库匹配", "Face comparison triggered, captured face matched library"},
        {Event::Type_E::FACE_COMPARE_FAIL, "人脸比对事件触发，抓拍人脸与目标库不匹配", "Face comparison triggered, captured face not matched"},
#ifdef SCENE_INTELLIGENCE
        {Event::Type_E::SLEEP_ON_DUTY, "睡岗识别", "Sleep on duty detection"},
        {Event::Type_E::LEAVE_POST, "离岗识别", "Leave post detection"},
        {Event::Type_E::ELECTRIC_VEHICLE_IN_ELEVATOR, "电瓶车进电梯识别", "E-bike in elevator detection"},
        {Event::Type_E::PERSON_FALL_DOWN, "人员倒地识别", "Person fall detection"},
        {Event::Type_E::FENCE_CLIMBING, "翻越围栏识别", "Fence climbing detection"},
        {Event::Type_E::SMOKING, "抽烟识别", "Smoking detection"},
        {Event::Type_E::PHONE_USAGE, "玩手机识别", "Phone usage detection"},
        {Event::Type_E::OPEN_FLAME, "明火识别", "Open flame detection"},
        {Event::Type_E::MANHOLE_COVER_ABNORMAL, "井盖异常检测", "Manhole cover abnormal detection"},
        {Event::Type_E::BARE_SOIL, "黄土裸露识别", "Bare soil detection"},
        {Event::Type_E::HOLE_PROTECTION_BAR, "洞口防护栏识别", "Hole protection bar detection"},
        {Event::Type_E::PEDESTRIAN_INTRUSION, "行人闯入识别", "Pedestrian intrusion detection"},
        {Event::Type_E::PERSON_TRIP, "摔倒识别", "Trip and fall detection"},
        {Event::Type_E::SAFETY_HELMET, "安全帽识别", "Safety helmet detection"},
        {Event::Type_E::REFLECTIVE_CLOTHING, "反光衣识别", "Reflective clothing detection"},
        {Event::Type_E::HIGH_ALTITUDE_SEATBELT, "高空安全带识别", "High-altitude seatbelt detection"},
        {Event::Type_E::CONSTRUCTION_OCCUPY_ROAD, "施工占道识别", "Construction road occupation detection"},
        {Event::Type_E::EMERGENCY_LANE_OCCUPANCY, "应急车道占用识别", "Emergency lane occupation detection"},
        {Event::Type_E::REVERSE_DIRECTION, "逆行识别", "Reverse direction detection"},
        {Event::Type_E::NON_MOTOR_VEHICLE_INTRUSION, "非机动车闯入识别", "Non-motor vehicle intrusion detection"},
        {Event::Type_E::ROAD_PONDING, "道路积水识别", "Road ponding detection"},
        {Event::Type_E::CONGESTION, "拥堵识别", "Congestion detection"},
        {Event::Type_E::ILLEGAL_PARKING, "违规停车识别", "Illegal parking detection"},
        {Event::Type_E::ILLEGAL_LANE_CHANGE, "违规变道识别", "Illegal lane change detection"},
        {Event::Type_E::PLATE_NUMBER, "车牌识别", "Plate number recognition"},
        {Event::Type_E::PEDESTRIAN_ATTRIBUTE, "行人属性识别", "Pedestrian attribute recognition"},
        {Event::Type_E::MOTORVEHICLE_ATTRIBUTE, "机动车属性识别", "Motor vehicle attribute recognition"},
        {Event::Type_E::NONMOTORVEHICLE_ATTRIBUTE, "非机动车属性识别", "Non-motor vehicle attribute recognition"},
        {Event::Type_E::CHANNEL_OCCUPATION, "通道占用", "Channel occupation"},
        {Event::Type_E::CLIMB_DETECTION, "攀爬识别", "Climbing detection"},
        {Event::Type_E::DANGER_ZONE_APPROACH, "危险区域靠近", "Danger zone approach"},
        {Event::Type_E::LONG_TIME_STAY, "长时间滞留", "Long-time stay"},
        {Event::Type_E::DANGER_ZONE_STAY, "危险区域滞留", "Danger zone stay"},
        {Event::Type_E::KEY_AREA_ABNORMAL_STAY, "重点区域异常滞留", "Key area abnormal stay"},
        {Event::Type_E::ROOFTOP_STAY, "天台滞留", "Rooftop stay"},
        {Event::Type_E::OPEN_FLAME_LEAVE, "明火离人识别", "Open flame with person leaving detection"},
        {Event::Type_E::FIRE_EQUIPMENT_ABNORMAL, "消防设施异常", "Fire equipment abnormal"},
        {Event::Type_E::KITCHEN_UNRELATED_PERSON_ENTRY, "后厨无关人员进入", "Unrelated person entering kitchen"},
        {Event::Type_E::ACCESS_CONTROL_ABNORMAL_PASSAGE, "门禁异常通行", "Access control abnormal passage"},
        {Event::Type_E::SOCIAL_RELATIONSHIP_ANALYSIS, "社交关系分析", "Social relationship analysis"},
        {Event::Type_E::KITCHEN_CLOTHING_COMPLIANCE, "后厨穿戴规范", "Kitchen clothing compliance"},
        {Event::Type_E::FIGHT_DETECTION, "打架斗殴", "Fight detection"},
        {Event::Type_E::MOUSE_INFESTATION, "鼠患识别", "Mouse infestation"},
        {Event::Type_E::QUEUE_CROWDING, "排队拥堵", "Queue crowding"},
    #ifdef CAP_SCENE_SAFE_CAMPUS
        {Event::Type_E::KITCHEN_CLEANING_CLOTHING_COMPLIANCE, "后厨清洗穿戴规范", "Kitchen cleaning clothing compliance"},
        {Event::Type_E::CORRIDOR_CROWDING, "楼道拥挤", "Corridor crowding"},
    #endif
#endif
    #if defined(CAP_TV3881TJY_CLASSROOM_CONFIG) && CAP_TV3881TJY_CLASSROOM_CONFIG
        {Event::Type_E::CLASSROOM_GUIDING, "课堂-教师指导", "Classroom teacher guiding"},
        {Event::Type_E::CLASSROOM_INTERACT, "课堂-师生互动", "Classroom teacher-student interaction"},
    #endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
        {Event::Type_E::SMOKE_FIRE, "烟火识别", "Smoke and fire detection"},
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
        {Event::Type_E::GARBAGE_EXPOSURE, "垃圾暴露识别", "Garbage exposure detection"},
        {Event::Type_E::GARBAGE_OVERFLOW, "垃圾满溢识别", "Garbage overflow detection"},
        {Event::Type_E::GARBAGE_STATION_SNAPSHOT, "垃圾站抓图识别", "Garbage station snapshot"},
#endif
#if CAP_AI_PEOPLE_STATISTICS
        {Event::Type_E::PEOPLE_FLOW_STATISTICS, "人流统计", "People flow statistics"},
        {Event::Type_E::PEOPLE_DENSITY_DETECTION, "人员密度检测", "People density detection"},
        {Event::Type_E::PEOPLE_FLOW_STAY_NORMAL, "人流统计-滞留人数普通报警", "People flow statistics - stay normal alarm"},
        {Event::Type_E::PEOPLE_FLOW_STAY_MEDIUM, "人流统计-滞留人数中度报警", "People flow statistics - stay medium alarm"},
        {Event::Type_E::PEOPLE_FLOW_STAY_SEVERE, "人流统计-滞留人数严重报警", "People flow statistics - stay severe alarm"},
        {Event::Type_E::PEOPLE_DENSITY_NORMAL, "人员密度检测-普通报警", "People density detection - normal alarm"},
        {Event::Type_E::PEOPLE_DENSITY_MEDIUM, "人员密度检测-中度报警", "People density detection - medium alarm"},
        {Event::Type_E::PEOPLE_DENSITY_SEVERE, "人员密度检测-严重报警", "People density detection - severe alarm"},
#endif
#ifdef SCENE_INTELLIGENT_ANALYSIS
        {Event::Type_E::IMAGE_ANALYSIS, "AI图像分析", "AI image analysis"},
        {Event::Type_E::TEXT_PRESET, "AI文本预设任务", "AI text preset task"},
        {Event::Type_E::REAL_ALARM, "AI实时预警", "AI real-time alarm"},
#endif
    };
} // namespace

std::string EventLinkageDict::get_event_name(System::Language_E enLanguage, Event::Type_E enType)
{
    for (const EventNameEntry &entry : s_eventNameTable)
    {
        if (entry.enType == enType)
        {
            return System::Language_E::ENGLISH == enLanguage ? entry.pEnName : entry.pCnName;
        }
    }

    return System::Language_E::ENGLISH == enLanguage ? "Unknown event" : "未知事件";
}

std::string EventLinkageDict::get_event_name(Event::Type_E enType)
{
    /* 兼容旧调用方：dlog调试与联动上报链路仍取中文 */
    return get_event_name(System::Language_E::SIMP_CHINESE, enType);
}

std::string EventLinkageDict::get_email_event_name(System::Language_E enLanguage, Event::Type_E enType)
{
    const bool bEnglish = (System::Language_E::ENGLISH == enLanguage);
    switch (enType)
    {
    case Event::Type_E::FACE_CAPTURE:
        return bEnglish ? "Face Capture" : "人脸抓拍";
    case Event::Type_E::FACE_COMPARE_SUCCESS:
        return bEnglish ? "Face Matched" : "人脸比对成功";
    case Event::Type_E::FACE_COMPARE_FAIL:
        return bEnglish ? "Face Not Matched" : "人脸比对失败";
    default:
        /* 其余事件沿用统一事件名，避免邮件与日志出现两套叫法 */
        return get_event_name(enLanguage, enType);
    }
}


void EventLinkageDict::push_tvsdk_event_alarm(Event::Type_E enEventType, bool bEventEnded, int nChnId)
{
    EventTriggerContext_S stContext;
    stContext.enEventType = enEventType;
    stContext.bEventEnded = bEventEnded;
    stContext.nChnId = nChnId;
    push_tvsdk_event_alarm(stContext);
}

void EventLinkageDict::push_tvsdk_event_alarm(const EventTriggerContext_S &stContext)
{
#ifndef ENABLE_TVSDK_SRC
    (void)stContext;
    return;
#else
    if (stContext.bEventEnded || ControlManage::instance()->tvsdk_get_client_count() <= 0)
    {
        return;
    }

    if (stContext.enEventType == Event::Type_E::FACE_COMPARE ||
        stContext.enEventType == Event::Type_E::FACE_COMPARE_SUCCESS ||
        stContext.enEventType == Event::Type_E::FACE_COMPARE_FAIL)
    {
        push_face_compare_alarm(stContext);
        return;
    }

    const UINT32 dwBasicAlarmType = get_basic_alarm_type(stContext.enEventType);
    if (dwBasicAlarmType != 0)
    {
        push_basic_alarm(stContext, dwBasicAlarmType);
        return;
    }

    const UINT32 dwRuleAlarmType = get_rule_alarm_type(stContext.enEventType);
    if (dwRuleAlarmType != 0)
    {
        push_rule_alarm(stContext, dwRuleAlarmType);
        return;
    }

    const UINT32 dwExceptionAlarmType = get_exception_alarm_type(stContext.enEventType);
    if (dwExceptionAlarmType != 0)
    {
        push_exception_alarm(stContext, dwExceptionAlarmType);
        return;
    }

    const UINT32 dwRegionTriggerAlarmType = get_region_trigger_alarm_type(stContext.enEventType);
    if (dwRegionTriggerAlarmType != 0)
    {
        push_region_trigger_alarm(stContext, dwRegionTriggerAlarmType);
        return;
    }

#if CAP_SCENE_SMART_RETAIL
    /* 智慧零售五个事件用专用载荷，优先于 AI 目标类分支，否则会被按通用结构解析 */
    const UINT32 dwRetailAlarmType = get_retail_scene_alarm_type(stContext.enEventType);
    if (dwRetailAlarmType != 0)
    {
        push_retail_scene_alarm(stContext, dwRetailAlarmType);
        return;
    }
#endif

    const UINT32 dwAiObjectAlarmType = get_ai_object_alarm_type(stContext.enEventType);
    if (dwAiObjectAlarmType != 0)
    {
        push_ai_object_alarm(stContext, dwAiObjectAlarmType);
        return;
    }

    const UINT32 dwPlateAlarmType = get_plate_alarm_type(stContext.enEventType);
    if (dwPlateAlarmType != 0)
    {
        push_plate_alarm(stContext, dwPlateAlarmType);
        return;
    }

    if (is_statistics_event(stContext.enEventType))
    {
        push_statistics_alarm(stContext);
    }
#endif
}

int EventLinkageDict::tvsdk_client_count()
{
#ifndef ENABLE_TVSDK_SRC
    return -1;
#else
    return ControlManage::instance()->tvsdk_get_client_count();
#endif
}

#if defined(CAP_TV3881TJY_CLASSROOM_CONFIG) && CAP_TV3881TJY_CLASSROOM_CONFIG
int EventLinkageDict::push_tvsdk_classroom_stats_alarm(int lCommand, const void *pData, int dwBufLen)
{
#ifndef ENABLE_TVSDK_SRC
    (void)lCommand;
    (void)pData;
    (void)dwBufLen;
    return -1;
#else
    if (nullptr == pData || dwBufLen <= 0)
    {
        dlog_warn("[课堂统计推送] 参数非法: cmd[0x%x] len[%d]", lCommand, dwBufLen);
        return -1;
    }
    /* 客户端闸与告警门同一口径：没有 TVSDK 客户端时不上送（调用方另有 ready() 预检，
       这里再判一次是因为"两扇门之间客户端可能掉线"——重复判的成本是一次计数读取） */
    /* 没有 TVSDK 客户端时不上送（调用方另有 ready() 预检，这里再判一次防掉线） */
    if (ControlManage::instance()->tvsdk_get_client_count() <= 0)
    {
        return -1;
    }

    const int nRet = ControlManage::instance()->tvsdk_push_alarm(lCommand, pData, dwBufLen);
    if (nRet < 0)
    {
        dlog_warn("[课堂统计推送] 失败: cmd[0x%x] len[%d] ret[%d]", lCommand, dwBufLen, nRet);
    }
    else
    {
        /* 计数/段/预警三类报文的节奏差一个量级（10s vs 2s），成功行按类各一条就够定位，
           不打内容明细——那个在对接文档里，且每 2s 一行会淹没问题行 */
        dlog_info("[课堂统计推送] 成功: cmd[0x%x] len[%d]", lCommand, dwBufLen);
    }
    return nRet;
#endif
}
#endif
