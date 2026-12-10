/**
 * @FilePath     : event_task.cpp
 * @Author       : huangjunda
 * @Date         : 2025-04-29 09:54:27
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:04
 * @Description  : 事件任务：智能事件开关、事件资源与模型依赖检查、事件配置读写
 * @修改记录     : 2026-09-08，Codex，逆行识别仅允许两个单向方向。
 */

#include "event_task.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include "convert_interface.h"
#include "path_define.h"
#include "event_define.h"
#include "event_manage.h"
#include "event_alarm.h"
#include "IpcRet.h"
#include "event_resource.h"
#include "event_configure.h"
#include "event_abnormal_detector.h"
#include "event_linkage.h"
#ifdef SCENE_INTELLIGENT_ANALYSIS
#include "event_vlm_manage.hpp"
#endif
#if CAP_AI_GARBAGE_DETECT
#include "event_linkage_dict.h"
#include "platform_manager.h"
#include "time_utils.h"
#endif

#include "log_handler.h"
#if CAP_ALGO_MODEL
#include "algo_model.h"
#endif

#if CAP_LOCAL_STORAGE
/* 回放播放地址：SD 卡状态、本机 IP 与录像文件查找 */
#include "posix_fs.h"
#include "storage_manage.h"
#include "network_manage.h"
#include "replay_define.h"
#include "find_record_file.h"
#endif

/* 写操作日志（本文件智能事件配置 handler 共用）：操作者 + 子类型即可定位一条操作记录。
 * 操作日志不随 CAP_LOCAL_STORAGE 裁剪，宏外的 42 处调用要求定义无条件存在。 */
static void write_event_operation_log(const std::string &strUser, const std::string &strUserIp, Log::Action_E enAction)
{
    Log::Info_S stLogInfo;
    stLogInfo.nType = Log::OPERATION;
    stLogInfo.user = strUser;
    stLogInfo.host = strUserIp;
    stLogInfo.nAction = enAction;
    LogHandler::instance()->write(stLogInfo);
}

#define ERR_EVENT_RESOURCE_CONFLICT -305

/* 人脸抓拍间隔采用实际秒数，范围与网页下拉选项保持一致。 */
static constexpr int EVENT_FACE_CAPTURE_INTERVAL_MIN_SECONDS = 1;
static constexpr int EVENT_FACE_CAPTURE_INTERVAL_MAX_SECONDS = 10;

/**
 * @brief   : 辅助函数：将AlgorithmConfig转换为SmartEventEnableStatus用于资源检查
 */
static void helper_convert_to_status(const Event::AlgorithmConfig_S& algo, Event::SmartEventEnableStatus_S& status) {
    status.bLineCrossing = algo.nEnLineCrossing;
    status.bIntrusion = algo.nEnIntrusion;
    status.bEnterRegion = algo.nEnEnterRegion;
    status.bLeaveRegion = algo.nEnLeaveRegion;
    status.bLoiteringDetect = algo.nEnLoiteringDetect;
    status.bCrowdGathering = algo.nEnCrowdGathering;
    status.bQueueCrowding = algo.nEnQueueCrowding;
    status.bParkingDetect = algo.nEnParkingDetect;
    status.bAudioAnomaly = algo.nEnAudioAnomaly;
    status.bSceneChange = algo.nEnSceneChange;
    status.bUnattendedObject = algo.nEnUnattendedObject;
    status.bObjectRemoval = algo.nEnObjectRemoval;
#if CAP_AI_FACE_RECOGNITION
    status.bFaceRecognition = algo.nEnFaceRecognition;
#else
    status.bFaceDetect = algo.nEnFaceDetect;
    status.bFaceCapture = algo.nEnFaceCapture;
#endif
    status.bPetRecognition = algo.nEnPetRecognition;
#if CAP_AI_PET_LEASH
    status.bPetLeash = algo.nEnPetLeash;
#endif
    status.bFaceCompare = algo.nEnFaceCompare;
    #ifdef SCENE_INTELLIGENCE
    status.bSleepOnDuty = algo.nEnSleepOnDuty;
    status.bLeavePost = algo.nEnLeavePost;
    status.bElectricVehicleInElevator = algo.nEnElectricVehicleInElevator;
    status.bPersonFallDown = algo.nEnPersonFallDown;
    status.bFenceClimbing = algo.nEnFenceClimbing;
    status.bTrip = algo.nEnTrip;
    status.bSmoking = algo.nEnSmoking;
    status.bPhoneUsage = algo.nEnPhoneUsage;
    // status.bSmokeFire = algo.nEnSmokeFire;
    status.bOpenFlame = algo.nEnOpenFlame;
    status.bManholeCoverAbnormal = algo.nEnManholeCoverAbnormal;
    status.bBareSoil = algo.nEnBareSoil;
    status.bHoleProtectionBar = algo.nEnHoleProtectionBar;
    status.bPedestrianIntrusion = algo.nEnPedestrianIntrusion;
    status.bSafetyHelmet = algo.nEnSafetyHelmet;
    status.bReflectiveClothing = algo.nEnReflectiveClothing;
    status.bHighAltitudeSeatbelt = algo.nEnHighAltitudeSeatbelt;
    status.bConstructionOccupyRoad = algo.nEnConstructionOccupyRoad;
    status.bEmergencyLaneOccupancy = algo.nEnEmergencyLaneOccupancy;
    status.bReverseDirection = algo.nEnReverseDirection;
    status.bNonMotorVehicleIntrusion = algo.nEnNonMotorVehicleIntrusion;
    status.bRoadPonding = algo.nEnRoadPonding;
    status.bCongestion = algo.nEnCongestion;
    status.bIllegalParking = algo.nEnIllegalParking;
    status.bIllegalLaneChange = algo.nEnIllegalLaneChange;
    status.bPlateNumber = algo.nPlateNumber;
    status.bPedestrianAttribute = algo.nEnPedestrianAttribute;
    status.bMotorVehicleAttribute = algo.nEnMotorVehicleAttribute;
    status.bNonMotorVehicleAttribute = algo.nEnNonMotorVehicleAttribute;
    status.bChannelOccupation = algo.nChannelOccupation;
    status.bClimbDetection = algo.nClimbDetection;
    status.bDangerZoneApproach = algo.nDangerZoneApproach;
    status.bLongTimeStay = algo.nLongTimeStay;
    status.bDangerZoneStay = algo.nDangerZoneStay;
    status.bKeyAreaAbnormalStay = algo.nKeyAreaAbnormalStay;
    status.bRooftopStay = algo.nRooftopStay;
    status.bKitchenUnrelatedPersonEntry = algo.nKitchenUnrelatedPersonEntry;
    status.bAccessControlAbnormalPassage = algo.nAccessControlAbnormalPassage;
    status.bSocialRelationshipAnalysis = algo.nSocialRelationshipAnalysis;
    status.bKitchenClothingCompliance = algo.nKitchenClothingCompliance;
    status.bMouseDetection = algo.nMouseDetection;
#ifdef CAP_SCENE_SAFE_CAMPUS
    status.bKitchenCleaningClothingCompliance = algo.nKitchenCleaningClothingCompliance;
    status.bCorridorCrowding = algo.nCorridorCrowding;
#endif
    #endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
    status.bSmokeFire = algo.nEnSmokeFire;
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
    status.bGarbageExposure = algo.nEnGarbageExposure;
    status.bGarbageOverflow = algo.nEnGarbageOverflow;
#endif

#if CAP_AI_PEOPLE_STATISTICS
    status.bPeopleFlowStatistics = algo.nEnPeopleFlowStatistics;
    status.bPeopleDensityDetection = algo.nEnPeopleDensityDetection;
#endif
}

/**
 * @brief   : 获取事件类型名称（用于调试打印）
 */
static const char* get_event_type_name(Event::Type_E type) {
    switch (type) {
        case Event::Type::LINE_CROSSING: return "LINE_CROSSING";
        case Event::Type::INTRUSION: return "INTRUSION";
        case Event::Type::ENTER_REGION: return "ENTER_REGION";
        case Event::Type::LEAVE_REGION: return "LEAVE_REGION";
        case Event::Type::LOITERING_DETECT: return "LOITERING_DETECT";
        case Event::Type::CROWD_GATHERING: return "CROWD_GATHERING";
        case Event::Type::QUEUE_CROWDING: return "QUEUE_CROWDING";
        case Event::Type::PARKING_DETECT: return "PARKING_DETECT";
        case Event::Type::AUDIO_ANOMALY: return "AUDIO_ANOMALY";
        case Event::Type::SCENE_CHANGE: return "SCENE_CHANGE";
        case Event::Type::UNATTENDED_OBJECT: return "UNATTENDED_OBJECT";
        case Event::Type::OBJECT_REMOVAL: return "OBJECT_REMOVAL";
        case Event::Type::FACE_DETECT: return "FACE_DETECT";
        case Event::Type::FACE_RECOGNITION: return "FACE_RECOGNITION";
        case Event::Type::PET_RECOGNITION: return "PET_RECOGNITION";
#if CAP_AI_PET_LEASH
        case Event::Type::PET_LEASH: return "PET_LEASH";
#endif
        case Event::Type::FACE_LIB: return "FACE_LIB";
        case Event::Type::FACE_CAPTURE: return "FACE_CAPTURE";

#ifdef SCENE_INTELLIGENCE
        case Event::Type::PEDESTRIAN_ATTRIBUTE: return "PEDESTRIAN_ATTRIBUTE";
        case Event::Type::MOTORVEHICLE_ATTRIBUTE: return "MOTORVEHICLE_ATTRIBUTE";
        case Event::Type::NONMOTORVEHICLE_ATTRIBUTE: return "NONMOTORVEHICLE_ATTRIBUTE";
#endif

#if CAP_AI_PEOPLE_STATISTICS
        case Event::Type::PEOPLE_FLOW_STATISTICS: return "PEOPLE_FLOW_STATISTICS";
        case Event::Type::PEOPLE_DENSITY_DETECTION: return "PEOPLE_DENSITY_DETECTION";
#endif

        case Event::Type::FACE_COMPARE: return "FACE_COMPARE";
        case Event::Type::SMOKE_FIRE: return "SMOKE_FIRE";
        case Event::Type::CHANNEL_OCCUPATION: return "CHANNEL_OCCUPATION";
        case Event::Type::CLIMB_DETECTION: return "CLIMB_DETECTION";
        case Event::Type::DANGER_ZONE_APPROACH: return "DANGER_ZONE_APPROACH";
        case Event::Type::KITCHEN_UNRELATED_PERSON_ENTRY: return "KITCHEN_UNRELATED_PERSON_ENTRY";
        case Event::Type::ACCESS_CONTROL_ABNORMAL_PASSAGE: return "ACCESS_CONTROL_ABNORMAL_PASSAGE";
        case Event::Type::SOCIAL_RELATIONSHIP_ANALYSIS: return "SOCIAL_RELATIONSHIP_ANALYSIS";
        case Event::Type::MOUSE_INFESTATION: return "MOUSE_INFESTATION";
        case Event::Type::KITCHEN_CLOTHING_COMPLIANCE: return "KITCHEN_CLOTHING_COMPLIANCE";
#ifdef CAP_SCENE_SAFE_CAMPUS
        case Event::Type::KITCHEN_CLEANING_CLOTHING_COMPLIANCE: return "KITCHEN_CLEANING_CLOTHING_COMPLIANCE";
        case Event::Type::CORRIDOR_CROWDING: return "CORRIDOR_CROWDING";
#endif
        default: return "UNKNOWN";
    }
}

#if CAP_AI_PEOPLE_STATISTICS
/**
 * @brief   : 检查三级人数告警阈值配置
 * @param    {PopulationAlarmConfig_S} &stAlarmCfg：三级人数告警配置
 * @return   {bool} true：合法 false：非法
 */
static bool check_population_alarm_thresholds(const Alarm::PopulationAlarmConfig_S &stAlarmCfg)
{
    if (stAlarmCfg.stNormal.nThreshold == 0 ||
        stAlarmCfg.stMedium.nThreshold == 0 ||
        stAlarmCfg.stSevere.nThreshold == 0)
    {
        return false;
    }

    if (stAlarmCfg.stNormal.nThreshold > stAlarmCfg.stMedium.nThreshold ||
        stAlarmCfg.stMedium.nThreshold > stAlarmCfg.stSevere.nThreshold)
    {
        return false;
    }

    return true;
}
#endif

/**
 * @brief   : 检查智能事件资源冲突
 * @param    {Event::Type_E} enable_type 要启用的事件类型
 * @param    {bool} bEnable 是否启用
 * @return   {int} 0：成功 非0：失败（资源冲突）
 */
/* bCheckOnly 只校验资源；bSyncOnly 跳过重复禁用详细配置，旧调用保持原行为。 */
static int check_analytics_resource(const Event::Type_E enable_type, const bool bEnable, const bool bCheckOnly = false, const bool bSyncOnly = false) {
    dlog_debug("[check_analytics_resource] 开始检查事件类型: %s (%d), 启用状态: %s", 
               get_event_type_name(enable_type), (int)enable_type, bEnable ? "启用" : "禁用");

    // 使用与 GetSmartEventEnableStatus 相同的方式获取智能事件启用状态
    Event::SmartEventEnableStatus_S oldStatus;
    const int nReadResult = CEventConfigure::instance()->get_configure(oldStatus);
    if ((bCheckOnly || bSyncOnly || enable_type == Event::Type::LEAVE_POST) && nReadResult != 0)
    {
        return nReadResult;
    }
    
    dlog_debug("[check_analytics_resource] 当前智能事件启用状态 - 越界侦测:%d, 区域入侵:%d, 进入区域:%d, 离开区域:%d, "
               "徘徊侦测:%d, 人员聚集:%d, 停车侦测:%d, 音频异常:%d, 场景变更:%d, "
               "物品遗留:%d, 物品拿取:%d, 人脸侦测:%d, 宠物识别:%d, 人脸抓拍:%d,人脸比对:%d",
               oldStatus.bLineCrossing, oldStatus.bIntrusion, oldStatus.bEnterRegion, 
               oldStatus.bLeaveRegion, oldStatus.bLoiteringDetect, oldStatus.bCrowdGathering,
               oldStatus.bParkingDetect, oldStatus.bAudioAnomaly, oldStatus.bSceneChange,
               oldStatus.bUnattendedObject, oldStatus.bObjectRemoval, oldStatus.bFaceDetect,
               oldStatus.bPetRecognition, oldStatus.bFaceCapture,oldStatus.bFaceCompare);
    
    // 检查是否已经处于目标状态
    bool already_in_target_state = false;
    switch (enable_type) {
#ifdef SCENE_INTELLIGENCE
        case Event::Type::LEAVE_POST: already_in_target_state = (oldStatus.bLeavePost == bEnable); break;
        case Event::Type::FENCE_CLIMBING: already_in_target_state = (oldStatus.bFenceClimbing == bEnable); break;
        case Event::Type::ILLEGAL_LANE_CHANGE: already_in_target_state = (oldStatus.bIllegalLaneChange == bEnable); break;
        case Event::Type::REVERSE_DIRECTION: already_in_target_state = (oldStatus.bReverseDirection == bEnable); break;
        case Event::Type::NON_MOTOR_VEHICLE_INTRUSION: already_in_target_state = (oldStatus.bNonMotorVehicleIntrusion == bEnable); break;
        case Event::Type::EMERGENCY_LANE_OCCUPANCY: already_in_target_state = (oldStatus.bEmergencyLaneOccupancy == bEnable); break;
        case Event::Type::PEDESTRIAN_INTRUSION: already_in_target_state = (oldStatus.bPedestrianIntrusion == bEnable); break;
        // case Event::Type::SMOKE_FIRE: already_in_target_state = (oldStatus.bSmokeFire == bEnable); break;
        case Event::Type::ROAD_PONDING: already_in_target_state = (oldStatus.bRoadPonding == bEnable); break;
        case Event::Type::MANHOLE_COVER_ABNORMAL: already_in_target_state = (oldStatus.bManholeCoverAbnormal == bEnable); break;
        case Event::Type::SLEEP_ON_DUTY: already_in_target_state = (oldStatus.bSleepOnDuty == bEnable); break;
        case Event::Type::ELECTRIC_VEHICLE_IN_ELEVATOR: already_in_target_state = (oldStatus.bElectricVehicleInElevator == bEnable); break;
        case Event::Type::PERSON_FALL_DOWN: already_in_target_state = (oldStatus.bPersonFallDown == bEnable); break;
        case Event::Type::CONSTRUCTION_OCCUPY_ROAD: already_in_target_state = (oldStatus.bConstructionOccupyRoad == bEnable); break;
        case Event::Type::CONGESTION: already_in_target_state = (oldStatus.bCongestion == bEnable); break;
        case Event::Type::PLATE_NUMBER: already_in_target_state = (oldStatus.bPlateNumber == bEnable); break;
        case Event::Type::PEDESTRIAN_ATTRIBUTE: already_in_target_state = (oldStatus.bPedestrianAttribute == bEnable); break;
        case Event::Type::MOTORVEHICLE_ATTRIBUTE: already_in_target_state = (oldStatus.bMotorVehicleAttribute == bEnable); break;
        case Event::Type::NONMOTORVEHICLE_ATTRIBUTE: already_in_target_state = (oldStatus.bNonMotorVehicleAttribute == bEnable); break;
        case Event::Type::HIGH_ALTITUDE_SEATBELT: already_in_target_state = (oldStatus.bHighAltitudeSeatbelt == bEnable); break;
        case Event::Type::SAFETY_HELMET: already_in_target_state = (oldStatus.bSafetyHelmet == bEnable); break;
        case Event::Type::PERSON_TRIP: already_in_target_state = (oldStatus.bTrip == bEnable); break;
        case Event::Type::PHONE_USAGE: already_in_target_state = (oldStatus.bPhoneUsage == bEnable); break;
        case Event::Type::SMOKING: already_in_target_state = (oldStatus.bSmoking == bEnable); break;
        case Event::Type::OPEN_FLAME: already_in_target_state = (oldStatus.bOpenFlame == bEnable); break;
        case Event::Type::BARE_SOIL: already_in_target_state = (oldStatus.bBareSoil == bEnable); break;
        case Event::Type::HOLE_PROTECTION_BAR: already_in_target_state = (oldStatus.bHoleProtectionBar == bEnable); break;
        case Event::Type::REFLECTIVE_CLOTHING: already_in_target_state = (oldStatus.bReflectiveClothing == bEnable); break;
        case Event::Type::CHANNEL_OCCUPATION: already_in_target_state = (oldStatus.bChannelOccupation == bEnable); break;
        case Event::Type::CLIMB_DETECTION: already_in_target_state = (oldStatus.bClimbDetection == bEnable); break;
        case Event::Type::DANGER_ZONE_APPROACH: already_in_target_state = (oldStatus.bDangerZoneApproach == bEnable); break;
        case Event::Type::LONG_TIME_STAY: already_in_target_state = (oldStatus.bLongTimeStay == bEnable); break;
        case Event::Type::DANGER_ZONE_STAY: already_in_target_state = (oldStatus.bDangerZoneStay == bEnable); break;
        case Event::Type::KEY_AREA_ABNORMAL_STAY: already_in_target_state = (oldStatus.bKeyAreaAbnormalStay == bEnable); break;
        case Event::Type::ROOFTOP_STAY: already_in_target_state = (oldStatus.bRooftopStay == bEnable); break;
        case Event::Type::KITCHEN_UNRELATED_PERSON_ENTRY: already_in_target_state = (oldStatus.bKitchenUnrelatedPersonEntry == bEnable); break;
        case Event::Type::ACCESS_CONTROL_ABNORMAL_PASSAGE: already_in_target_state = (oldStatus.bAccessControlAbnormalPassage == bEnable); break;
        case Event::Type::SOCIAL_RELATIONSHIP_ANALYSIS: already_in_target_state = (oldStatus.bSocialRelationshipAnalysis == bEnable); break;
        case Event::Type::KITCHEN_CLOTHING_COMPLIANCE: already_in_target_state = (oldStatus.bKitchenClothingCompliance == bEnable); break;
#ifdef CAP_SCENE_SAFE_CAMPUS
        case Event::Type::KITCHEN_CLEANING_CLOTHING_COMPLIANCE: already_in_target_state = (oldStatus.bKitchenCleaningClothingCompliance == bEnable); break;
        case Event::Type::CORRIDOR_CROWDING: already_in_target_state = (oldStatus.bCorridorCrowding == bEnable); break;
#endif
        case Event::Type::FIGHT_DETECTION: already_in_target_state = (oldStatus.bFightDetection == bEnable); break;
        case Event::Type::MOUSE_INFESTATION: already_in_target_state = (oldStatus.bMouseDetection == bEnable); break;
        case Event::Type::OPEN_FLAME_LEAVE: already_in_target_state = (oldStatus.bOpenFlameLeave == bEnable); break;
        case Event::Type::FIRE_EQUIPMENT_ABNORMAL: already_in_target_state = (oldStatus.bFireEquipmentAbnormal == bEnable); break;
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
        case Event::Type::SMOKE_FIRE: already_in_target_state = (oldStatus.bSmokeFire == bEnable); break;
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
        case Event::Type::GARBAGE_EXPOSURE: already_in_target_state = (oldStatus.bGarbageExposure == bEnable); break;
        case Event::Type::GARBAGE_OVERFLOW: already_in_target_state = (oldStatus.bGarbageOverflow == bEnable); break;
#endif
        case Event::Type::LINE_CROSSING: already_in_target_state = (oldStatus.bLineCrossing == bEnable); break;
        case Event::Type::INTRUSION: already_in_target_state = (oldStatus.bIntrusion == bEnable); break;
        case Event::Type::ENTER_REGION: already_in_target_state = (oldStatus.bEnterRegion == bEnable); break;
        case Event::Type::LEAVE_REGION: already_in_target_state = (oldStatus.bLeaveRegion == bEnable); break;
        case Event::Type::LOITERING_DETECT: already_in_target_state = (oldStatus.bLoiteringDetect == bEnable); break;
        case Event::Type::CROWD_GATHERING: already_in_target_state = (oldStatus.bCrowdGathering == bEnable); break;
        case Event::Type::QUEUE_CROWDING: already_in_target_state = (oldStatus.bQueueCrowding == bEnable); break;
        case Event::Type::PARKING_DETECT: already_in_target_state = (oldStatus.bParkingDetect == bEnable); break;
        case Event::Type::AUDIO_ANOMALY: already_in_target_state = (oldStatus.bAudioAnomaly == bEnable); break;
        case Event::Type::SCENE_CHANGE: already_in_target_state = (oldStatus.bSceneChange == bEnable); break;
        case Event::Type::UNATTENDED_OBJECT: already_in_target_state = (oldStatus.bUnattendedObject == bEnable); break;
        case Event::Type::OBJECT_REMOVAL: already_in_target_state = (oldStatus.bObjectRemoval == bEnable); break;
        case Event::Type::FACE_DETECT: already_in_target_state = (oldStatus.bFaceDetect == bEnable); break;
        case Event::Type::FACE_RECOGNITION: already_in_target_state = (oldStatus.bFaceRecognition == bEnable); break;
        case Event::Type::PET_RECOGNITION: already_in_target_state = (oldStatus.bPetRecognition == bEnable); break;
#if CAP_AI_PET_LEASH
        case Event::Type::PET_LEASH: already_in_target_state = (oldStatus.bPetLeash == bEnable); break;
#endif
        case Event::Type::FACE_LIB: already_in_target_state = (oldStatus.bFaceLib == bEnable); break;
        case Event::Type::FACE_CAPTURE: already_in_target_state = (oldStatus.bFaceCapture == bEnable); break;
#if CAP_AI_PEOPLE_STATISTICS
        case Event::Type::PEOPLE_FLOW_STATISTICS: already_in_target_state = (oldStatus.bPeopleFlowStatistics == bEnable); break;
        case Event::Type::PEOPLE_DENSITY_DETECTION: already_in_target_state = (oldStatus.bPeopleDensityDetection == bEnable); break;
#endif

        case Event::Type::FACE_COMPARE: already_in_target_state = (oldStatus.bFaceCompare == bEnable); break;

        default: break; 
    }
    
    if (already_in_target_state) {
        dlog_debug("[check_analytics_resource] 事件 %s 已经处于目标状态 (%s)，无需更新", 
                   get_event_type_name(enable_type), bEnable ? "启用" : "禁用");
        return 0;
    }

    // 如果是启用事件，需要检查资源冲突
    if (bEnable) {
        // 使用与 GetSmartEventEnableStatus 相同的方式获取可启用事件列表
        std::vector<Event::Type_E> aCanEnableEvent;
        int ret = CEventResource::instance()->get_canEventResource_rules(oldStatus, aCanEnableEvent);
        if ((bCheckOnly || bSyncOnly || enable_type == Event::Type::LEAVE_POST) && ret != 0)
        {
            return ret;
        }
        
        dlog_debug("[check_analytics_resource] 资源规则查询返回: %d, 可启用事件数量: %zu", ret, aCanEnableEvent.size());
        if (aCanEnableEvent.size() > 0) {
            dlog_debug("[check_analytics_resource] 可启用的事件列表:");
            for (size_t i = 0; i < aCanEnableEvent.size(); i++) {
                dlog_debug("[check_analytics_resource]   [%zu] %s (%d)", i, get_event_type_name(aCanEnableEvent[i]), (int)aCanEnableEvent[i]);
            }
        }
        
        bool can_enable = false;
        for (const auto& ev : aCanEnableEvent) {
            if (ev == enable_type) {
                can_enable = true;
                break;
            }
        }
        
        if (!can_enable) {
            dlog_error("[check_analytics_resource] 资源冲突！事件类型: %s (%d) 无法启用，当前已启用的事件与目标事件存在资源冲突", 
                       get_event_type_name(enable_type), (int)enable_type);
            return ERR_EVENT_RESOURCE_CONFLICT; // 返回参数错误，表示资源冲突
        }
        
        dlog_debug("[check_analytics_resource] 事件 %s 在可启用列表中，资源检查通过", get_event_type_name(enable_type));

#if CAP_ALGO_MODEL
        /* 与 4033 同一套预检：新开启的事件缺模型时拒绝 */
        Event::SmartEventEnableStatus_S stPreNew = oldStatus;
        if (AlgoModel_NS::setEventEnabled(stPreNew, (int)enable_type, bEnable))
        {
            AlgoModel_NS::MissingList_S stMissing;
            const int nPreRet = AlgoModel_NS::precheck(oldStatus, stPreNew, stMissing);
            if (nPreRet != OK)
            {
                dlog_error("[check_analytics_resource] 事件 %s 缺少模型依赖（%d）",
                           get_event_type_name(enable_type), nPreRet);
                return nPreRet;
            }
        }
#endif
    } else {
        dlog_debug("[check_analytics_resource] 禁用事件，直接允许");
    }

    if (bCheckOnly)
    {
        return 0;
    }

    // 创建新状态并更新对应事件的状态
    Event::SmartEventEnableStatus_S newStatus = oldStatus;
    switch (enable_type) {
#ifdef SCENE_INTELLIGENCE
        case Event::Type::LEAVE_POST: newStatus.bLeavePost = bEnable; break;
        case Event::Type::FENCE_CLIMBING: newStatus.bFenceClimbing = bEnable; break;
        case Event::Type::ILLEGAL_LANE_CHANGE: newStatus.bIllegalLaneChange = bEnable; break;
        case Event::Type::REVERSE_DIRECTION: newStatus.bReverseDirection = bEnable; break;
        case Event::Type::NON_MOTOR_VEHICLE_INTRUSION: newStatus.bNonMotorVehicleIntrusion = bEnable; break;
        case Event::Type::EMERGENCY_LANE_OCCUPANCY: newStatus.bEmergencyLaneOccupancy = bEnable; break;
        case Event::Type::PEDESTRIAN_INTRUSION: newStatus.bPedestrianIntrusion = bEnable; break;
        // case Event::Type::SMOKE_FIRE: newStatus.bSmokeFire = bEnable; break;
        case Event::Type::ROAD_PONDING: newStatus.bRoadPonding = bEnable; break;
        case Event::Type::MANHOLE_COVER_ABNORMAL: newStatus.bManholeCoverAbnormal = bEnable; break;
        case Event::Type::SLEEP_ON_DUTY: newStatus.bSleepOnDuty = bEnable; break;
        case Event::Type::ELECTRIC_VEHICLE_IN_ELEVATOR: newStatus.bElectricVehicleInElevator = bEnable; break;
        case Event::Type::PERSON_FALL_DOWN: newStatus.bPersonFallDown = bEnable; break;
        case Event::Type::CONSTRUCTION_OCCUPY_ROAD: newStatus.bConstructionOccupyRoad = bEnable; break;
        case Event::Type::CONGESTION: newStatus.bCongestion = bEnable; break;
        case Event::Type::PLATE_NUMBER: newStatus.bPlateNumber = bEnable; break;
        case Event::Type::PEDESTRIAN_ATTRIBUTE: newStatus.bPedestrianAttribute = bEnable; break;
        case Event::Type::MOTORVEHICLE_ATTRIBUTE: newStatus.bMotorVehicleAttribute = bEnable; break;
        case Event::Type::NONMOTORVEHICLE_ATTRIBUTE: newStatus.bNonMotorVehicleAttribute = bEnable; break;
        case Event::Type::HIGH_ALTITUDE_SEATBELT: newStatus.bHighAltitudeSeatbelt = bEnable; break;
        case Event::Type::SAFETY_HELMET: newStatus.bSafetyHelmet = bEnable; break;
        case Event::Type::PERSON_TRIP: newStatus.bTrip = bEnable; break;
        case Event::Type::PHONE_USAGE: newStatus.bPhoneUsage = bEnable; break;
        case Event::Type::SMOKING: newStatus.bSmoking = bEnable; break;
        case Event::Type::OPEN_FLAME: newStatus.bOpenFlame = bEnable; break;
        case Event::Type::BARE_SOIL: newStatus.bBareSoil = bEnable; break;
        case Event::Type::HOLE_PROTECTION_BAR: newStatus.bHoleProtectionBar = bEnable; break;
        case Event::Type::REFLECTIVE_CLOTHING: newStatus.bReflectiveClothing = bEnable; break;
        case Event::Type::CHANNEL_OCCUPATION: newStatus.bChannelOccupation = bEnable; break;
        case Event::Type::CLIMB_DETECTION: newStatus.bClimbDetection = bEnable; break;
        case Event::Type::DANGER_ZONE_APPROACH: newStatus.bDangerZoneApproach = bEnable; break;
        case Event::Type::LONG_TIME_STAY: newStatus.bLongTimeStay = bEnable; break;
        case Event::Type::DANGER_ZONE_STAY: newStatus.bDangerZoneStay = bEnable; break;
        case Event::Type::KEY_AREA_ABNORMAL_STAY: newStatus.bKeyAreaAbnormalStay = bEnable; break;
        case Event::Type::ROOFTOP_STAY: newStatus.bRooftopStay = bEnable; break;
        case Event::Type::KITCHEN_UNRELATED_PERSON_ENTRY: newStatus.bKitchenUnrelatedPersonEntry = bEnable; break;
        case Event::Type::ACCESS_CONTROL_ABNORMAL_PASSAGE: newStatus.bAccessControlAbnormalPassage = bEnable; break;
        case Event::Type::SOCIAL_RELATIONSHIP_ANALYSIS: newStatus.bSocialRelationshipAnalysis = bEnable; break;
        case Event::Type::KITCHEN_CLOTHING_COMPLIANCE: newStatus.bKitchenClothingCompliance = bEnable; break;
#ifdef CAP_SCENE_SAFE_CAMPUS
        case Event::Type::KITCHEN_CLEANING_CLOTHING_COMPLIANCE: newStatus.bKitchenCleaningClothingCompliance = bEnable; break;
        case Event::Type::CORRIDOR_CROWDING: newStatus.bCorridorCrowding = bEnable; break;
#endif
        case Event::Type::FIGHT_DETECTION: newStatus.bFightDetection = bEnable; break;
        case Event::Type::MOUSE_INFESTATION: newStatus.bMouseDetection = bEnable; break;
        case Event::Type::OPEN_FLAME_LEAVE: newStatus.bOpenFlameLeave = bEnable; break;
        case Event::Type::FIRE_EQUIPMENT_ABNORMAL: newStatus.bFireEquipmentAbnormal = bEnable; break;
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
        case Event::Type::SMOKE_FIRE: newStatus.bSmokeFire = bEnable; break;
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
        case Event::Type::GARBAGE_EXPOSURE: newStatus.bGarbageExposure = bEnable; break;
        case Event::Type::GARBAGE_OVERFLOW: newStatus.bGarbageOverflow = bEnable; break;
#endif
        case Event::Type::LINE_CROSSING: newStatus.bLineCrossing = bEnable; break;
        case Event::Type::INTRUSION: newStatus.bIntrusion = bEnable; break;
        case Event::Type::ENTER_REGION: newStatus.bEnterRegion = bEnable; break;
        case Event::Type::LEAVE_REGION: newStatus.bLeaveRegion = bEnable; break;
        case Event::Type::LOITERING_DETECT: newStatus.bLoiteringDetect = bEnable; break;
        case Event::Type::CROWD_GATHERING: newStatus.bCrowdGathering = bEnable; break;
        case Event::Type::QUEUE_CROWDING: newStatus.bQueueCrowding = bEnable; break;
        case Event::Type::PARKING_DETECT: newStatus.bParkingDetect = bEnable; break;
        case Event::Type::AUDIO_ANOMALY: newStatus.bAudioAnomaly = bEnable; break;
        case Event::Type::SCENE_CHANGE: newStatus.bSceneChange = bEnable; break;
        case Event::Type::UNATTENDED_OBJECT: newStatus.bUnattendedObject = bEnable; break;
        case Event::Type::OBJECT_REMOVAL: newStatus.bObjectRemoval = bEnable; break;
        case Event::Type::FACE_DETECT: newStatus.bFaceDetect = bEnable; break;
        case Event::Type::FACE_RECOGNITION: newStatus.bFaceRecognition = bEnable; break;
        case Event::Type::PET_RECOGNITION: newStatus.bPetRecognition = bEnable; break;
#if CAP_AI_PET_LEASH
        case Event::Type::PET_LEASH: newStatus.bPetLeash = bEnable; break;
#endif
        case Event::Type::FACE_LIB: newStatus.bFaceLib = bEnable; break;
        case Event::Type::FACE_CAPTURE: newStatus.bFaceCapture = bEnable; break;

#if CAP_AI_PEOPLE_STATISTICS
        case Event::Type::PEOPLE_FLOW_STATISTICS: newStatus.bPeopleFlowStatistics = bEnable; break;
        case Event::Type::PEOPLE_DENSITY_DETECTION: newStatus.bPeopleDensityDetection = bEnable; break;
#endif
#if CAP_SCENE_SMART_RETAIL
        /* 智能零售：各事件自身页面保存后同步总览状态，与其它智能事件一致 */
        case Event::Type::SHELF_PLACEMENT: newStatus.bShelfPlacement = bEnable; break;
        case Event::Type::FLOW_HEAT_STATISTICS: newStatus.bFlowHeatStatistics = bEnable; break;
        case Event::Type::BAR_COUNTER_HYGIENE: newStatus.bBarCounterHygiene = bEnable; break;
        case Event::Type::PEOPLE_COUNTING: newStatus.bPeopleCounting = bEnable; break;
        case Event::Type::REGION_STAY: newStatus.bRegionStay = bEnable; break;
#endif
        case Event::Type::FACE_COMPARE: newStatus.bFaceCompare = bEnable; break;
        default: break; 
    }

    // 保存新的智能事件启用状态配置
    int ret = CEventConfigure::instance()->set_configure(newStatus);
    if (ret != 0) {
        dlog_error("[check_analytics_resource] 保存智能事件启用状态失败，错误码: %d", ret);
        return ret;
    }
    
    dlog_debug("[check_analytics_resource] 已同步更新事件资源，事件 %s 状态设置为: %s", 
               get_event_type_name(enable_type), bEnable ? "启用" : "禁用");

    // 检查是否有事件被禁用，并更新其具体配置（参考 SetSmartEventEnableStatus 的逻辑）
    if (!bEnable && !bSyncOnly) {
        CEventResource::instance()->update_event_configurations_on_disable(oldStatus, newStatus);
        dlog_debug("[check_analytics_resource] 已调用 update_event_configurations_on_disable 更新禁用事件的配置");
    }

    return 0;
}

#if CAP_SCENE_INDUSTRIAL_PARK_EXHIBITION || CAP_SCENE_SMART_WAREHOUSING || CAP_SCENE_SMART_RETAIL
template <typename TConfig>
static int save_switch_only_event_config(const Event::Type_E enEventType, const TConfig &stInfo)
{
    TConfig stPrevious;
    int nRet = CEventConfigure::instance()->get_configure(stPrevious);
    if (nRet != 0)
    {
        return nRet;
    }

    Alarm::EventSchedule_S stPreviousSchedule;
    stPreviousSchedule.enEventType = enEventType;
    if (CEventConfigure::instance()->get_configure(stPreviousSchedule) != 0)
    {
        stPreviousSchedule.bStatus = stPrevious.bEnable;
        if (stPrevious.bEnable)
        {
            stPreviousSchedule.defenseTime.assign(7, std::vector<Common::SchedTime_S>(1));
        }
    }

    nRet = CEventConfigure::instance()->set_configure(stInfo);
    if (nRet != 0)
    {
        return nRet;
    }

    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = enEventType;
    stEventSchedule.bStatus = stInfo.bEnable;
    if (stInfo.bEnable)
    {
        stEventSchedule.defenseTime.assign(7, std::vector<Common::SchedTime_S>(1));
    }
    nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    if (nRet != 0)
    {
        const int nConfigRestore = CEventConfigure::instance()->set_configure(stPrevious);
        const int nScheduleRestore = CEventConfigure::instance()->set_configure(stPreviousSchedule);
        dlog_error("开关型事件配置保存失败: event=%d, ret=%d, restore_config=%d, restore_schedule=%d",
                   static_cast<int>(enEventType), nRet, nConfigRestore, nScheduleRestore);
    }

    CEventManage::instance()->update_event_schedule();
    return nRet;
}
#endif

#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
/*
 * 功能：参数校验后保存场景事件并同步网页总览状态，失败时尝试恢复。
 * param [in] enEventType：事件类型；stInfo：已校验的详细配置。
 * param [out] 无。
 * return：成功为零，失败为资源或配置接口错误码。
 * 说明：沿用配置管理器并发模型，不提供跨配置原子事务或写盘成功保证。
 */
template <typename TConfig>
static int save_scene_event_config(const Event::Type_E enEventType, const TConfig &stInfo)
{
    /* 先校验，再保存；不能在非法参数或资源冲突时提前勾选总览开关。 */
    int nRet = check_analytics_resource(enEventType, stInfo.bEnable, true);
    if (nRet != 0)
    {
        return nRet;
    }
    TConfig stPrevious;
    nRet = CEventConfigure::instance()->get_configure(stPrevious);
    if (nRet != 0)
    {
        return nRet;
    }
    Alarm::EventSchedule_S stPreviousSchedule;
    stPreviousSchedule.enEventType = enEventType;
    nRet = CEventConfigure::instance()->get_configure(stPreviousSchedule);
    if (nRet != 0)
    {
        /* 没有独立计划时，以旧详细配置恢复对应计划。 */
        stPreviousSchedule.bStatus = stPrevious.bEnable;
        stPreviousSchedule.defenseTime = stPrevious.aAlarmTime;
    }
    nRet = CEventConfigure::instance()->set_configure(stInfo);
    if (nRet != 0)
    {
        return nRet;
    }

    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = enEventType;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    if (nRet == 0)
    {
        /* 重新读取总览状态，只更新当前事件字段，并再次检查资源。 */
        nRet = check_analytics_resource(enEventType, stInfo.bEnable, false, true);
    }
    if (nRet != 0)
    {
        const int nConfigRestore = CEventConfigure::instance()->set_configure(stPrevious);
        const int nScheduleRestore = CEventConfigure::instance()->set_configure(stPreviousSchedule);
        dlog_error("智能事件配置同步失败: event=%d, ret=%d, restore_config=%d, restore_schedule=%d",
                   static_cast<int>(enEventType), nRet, nConfigRestore, nScheduleRestore);
    }
    CEventManage::instance()->update_event_schedule();
    return nRet;
}
#endif

/* 获取普通事件启用状态 */
void Task::Event::GetOrdinaryEventEnableStatus::handle()
{
    ::Event::AlgorithmConfig_S stAlgorithmConfig;
    int nRet = CEventConfigure::instance()->get_configure(stAlgorithmConfig);
    if (nRet != 0)
    {
        dlog_error("获取普通事件启用状态失败，错误码: %d", nRet);
        result(nRet);
        return;
    }

    ::Event::OrdinaryEventEnableStatus_S stInfo;
    stInfo.bMotionDetect = stAlgorithmConfig.nEnMotionDetect != 0;
    stInfo.bOcclusionDetect = stAlgorithmConfig.nEnOcclusionDetect != 0;
    stInfo.bAnomalyAlarm = stAlgorithmConfig.nEnAnomalyAlarm != 0;
    stInfo.bAudioAlarm = stAlgorithmConfig.nEnAudioAlarm != 0;
    stInfo.bAlarmInput = stAlgorithmConfig.nEnAlarmInput != 0;
    stInfo.bAlarmOutput = stAlgorithmConfig.nEnAlarmOutput != 0;
    stInfo.bFlashAlarm = stAlgorithmConfig.nEnFlashAlarm != 0;
    stInfo.bPIRAlarm = stAlgorithmConfig.nEnPIRAlarm != 0;
    result(Convert::to_string(stInfo));
}
/**
 * @brief   : 普通事件
 */
/* 获取移动侦测信息 */
void Task::Event::GetMotionDetectionInfo::handle()
{
    Alarm::MotionDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置移动侦测信息 */
void Task::Event::SetMotionDetectionInfo::handle()
{
    Alarm::MotionDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    if (stInfo.stMotionNormalMode.nSensitivity < 0 || stInfo.stMotionNormalMode.nSensitivity > 100)
    {
        dlog_error("设置移动侦测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }

    /* 普通模式区域参数有效性判断 */
    if (stInfo.stMotionNormalMode.nRegionType)
    {
        if (!mpark::holds_alternative<Alarm::MotionNormalMode_S::AreaGrid>(stInfo.stMotionNormalMode.varRegion))
        {
            dlog_error("设置移动侦测网格区域参数错误");
            result(ERR_WEB_PARAM);
            return;
        }

        auto &grid = mpark::get<Alarm::MotionNormalMode_S::AreaGrid>(stInfo.stMotionNormalMode.varRegion);
        if (grid.size() < GRID_HEIGHT_DEFAULT)
        {
            dlog_error("设置移动侦测信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        else
        {
            for (auto &AreaGrid : grid)
            {
                if (AreaGrid.size() < GRID_WIDTH_DEFAULT)
                {
                    dlog_error("设置移动侦测信息参数错误");
                    result(ERR_WEB_PARAM);
                    return;
                }
            }
        }
    }
    else
    {
        if (!mpark::holds_alternative<Common::Rect_S>(stInfo.stMotionNormalMode.varRegion))
        {
            dlog_error("设置移动侦测矩形区域参数错误");
            result(ERR_WEB_PARAM);
            return;
        }

        const auto &rect = mpark::get<Common::Rect_S>(stInfo.stMotionNormalMode.varRegion);
        if (!rect.IsValid() || rect.isEmpty())
        {
            dlog_error("设置移动侦测信息区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }

    /* 专家模式区域数量上限校验，覆盖网页接口、内部 ActionCode、MQTT 与 TVSDK 全部入口。 */
    if (stInfo.stMotionExpertMode.vstMotionRegion.size() > MOTION_EXPERT_AREA_MAX)
    {
        dlog_error("设置移动侦测专家模式区域数量超限: size[%zu] max[%d]",
                   stInfo.stMotionExpertMode.vstMotionRegion.size(), MOTION_EXPERT_AREA_MAX);
        result(ERR_WEB_PARAM);
        return;
    }

    /* 区域编号唯一性校验，避免重复编号绕过数量限制并占用固定槽位。 */
    std::set<unsigned int> sAreaNoSet;
    for (const auto &region : stInfo.stMotionExpertMode.vstMotionRegion)
    {
        if (!sAreaNoSet.insert(region.nAreaNo).second)
        {
            dlog_error("设置移动侦测专家模式区域编号重复: areaNo[%u]", region.nAreaNo);
            result(ERR_WEB_PARAM);
            return;
        }
    }

    for (auto &region : stInfo.stMotionExpertMode.vstMotionRegion)
    {
        if (region.nAreaNo < 1 || region.nAreaNo > MOTION_EXPERT_AREA_MAX ||
            region.nCloseSensitivity < 1 || region.nCloseSensitivity > 100 ||
            region.nDaytimeSensitivity < 1 || region.nDaytimeSensitivity > 100 ||
            region.nNightSensitivity < 1 || region.nNightSensitivity > 100)
        {
            dlog_error("设置移动侦测信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!region.stRect.IsValid())
        {
            dlog_error("设置移动侦测信息区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::MOTION_DETECT;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置移动侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_MOTION);
    }
    result(nRet);
}

/* 获取遮挡报警参数 */
void Task::Event::GetHideAlarmInfo::handle()
{
    Alarm::HideAlarm_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置遮挡报警参数 */
void Task::Event::SetHideAlarmInfo::handle()
{
    Alarm::HideAlarm_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    if (stInfo.nSensitivity < 0 || stInfo.nSensitivity > 3)
    {
        dlog_error("设置遮挡报警参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!stInfo.stRect.IsValid())
    {
        dlog_error("设置遮挡报警参数的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }

    const int nConfigRet = CEventConfigure::instance()->set_configure(stInfo);
    if (nConfigRet != OK)
    {
        result(nConfigRet);
        return;
    }

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::OCCLUSION_DETECT;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置遮挡报警 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_OCCLUSION);
    }
    result(nRet);
}

/* 获取异常报警参数 */
void Task::Event::GetAbnormalAlarmInfo::handle()
{
	Alarm::AbnormalDetection_S stInfo;
	Convert::to_struct(m_taskData, stInfo);
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置异常报警参数 */
void Task::Event::SetAbnormalAlarmInfo::handle()
{
    ::Alarm::AbnormalDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 持久化配置到文件 */
    int nRet = CEventConfigure::instance()->set_configure(stInfo);
    if (nRet != OK)
    {
        dlog_error("保存异常报警配置失败: 类型=%d, 错误码=%d", static_cast<int>(stInfo.enAbnormalType), nRet);
        result(nRet);
        return;
    }

    /* 将联动配置同步到异常检测器，检测线程不受影响持续运行 */
    CAbnormalDetector::instance()->update_linkage_config(stInfo.enAbnormalType, stInfo.stLinkageList);


    /* 操作日志-远程配置异常报警 */
    write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_ANOMALY);
    result(OK);
}

/* 获取声音报警参数 */
void Task::Event::GetAudioAlarmInfo::handle()
{
    Alarm::SoundOutputAlarm_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));

}

/* 设置声音报警参数 */
void Task::Event::SetAudioAlarmInfo::handle()
{
    Alarm::SoundOutputAlarm_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 参数有效性判断 */
    if (stInfo.nTimes < 1 || stInfo.nTimes > 50)
    {
        dlog_error("设置声音报警信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::AUDIO_ALARM;
    stEventSchedule.bStatus = true;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置声音报警输出 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_AUDIO_ALARM_OUTPUT);
    }
    result(nRet);
}

/* 编辑声音报警自定义音频信息 */
void Task::Event::EditAudioAlarmCustomInfo::handle()
{
    Alarm::CustomOperation_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    int nRet = CEventAlarm::instance()->edit_audioAlarmCustom_info(stInfo);

    if (nRet == OK)
    {
        /* 操作日志-远程配置声音报警输出 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_AUDIO_ALARM_OUTPUT);
    }
    result(nRet);
}

/* 获取声音报警自定义音频信息 */
void Task::Event::GetAudioAlarmCustomInfo::handle()
{
    std::vector<Alarm::CustomAudio_S> customAudioList;
    int nRet = CEventAlarm::instance()->get_audioAlarmCustom_info(customAudioList);
    if (nRet == 0)
    {
        result(Convert::to_string(customAudioList));
    }
    else
    {
        result(nRet);
    }
}

/* 设置声音报警自定义音频信息 */
void Task::Event::SetAudioAlarmCustomInfo::handle()
{
    Alarm::CustomOperation_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    int nRet = CEventAlarm::instance()->set_audioAlarmCustom_info(stInfo);

    if (nRet == OK)
    {
        /* 操作日志-远程配置声音报警输出 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_AUDIO_ALARM_OUTPUT);
    }
    result(nRet);
}

/* 获取报警输入参数 */
void Task::Event::GetIoInputInfo::handle()
{
    std::set<::Alarm::IoInputInfo_S> stInfo;
    int nRet = CEventAlarm::instance()->get_alarm(stInfo);
    if (nRet < 0)
    {
        result(nRet);
        return;
    }
    result(Convert::to_string(stInfo));
}

/* 设置报警输入参数 */
void Task::Event::SetIoInputInfo::handle()
{
    ::Alarm::IoInputInfo_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    int nRet = CEventAlarm::instance()->set_alarm(stInfo);
    if (nRet != OK)
    {
        result(nRet);
        return;
    }

    /* 判断是否启用：如果状态为ON或有布防时间设置，则认为启用 */
    bool bEnabled = (stInfo.nDealType == 1) || 
    std::any_of(stInfo.aAlarmTime.begin(), stInfo.aAlarmTime.end(),
                [](const std::vector<Common::SchedTime_S>& daySchedule) {
                    return !daySchedule.empty();
                });
    
    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::ALARM_INPUT;
    stEventSchedule.bStatus = bEnabled;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置报警输入 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_ALARM_INPUT);
    }
    result(nRet);
}

/* 获取报警输出参数 */
void Task::Event::GetIoOutputInfo::handle()
{
    std::set<::Alarm::IoOutputInfo_S> stInfo;
    int nRet = CEventAlarm::instance()->get_alarm(stInfo);
    if (nRet < 0)
    {
        result(nRet);
        return;
    }
    result(Convert::to_string(stInfo));
}

/* 设置报警输出参数 */
void Task::Event::SetIoOutputInfo::handle()
{
    ::Alarm::IoOutputInfo_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    int nRet = CEventAlarm::instance()->set_alarm(stInfo);
    if (nRet < 0)
    {
        result(nRet);
        return;
    }

    /* 判断是否启用：如果状态为ON或有布防时间设置，则认为启用 */
    bool bEnabled = (stInfo.enState == Alarm::IoOutputState_E::ON) ||
                    std::any_of(stInfo.aAlarmTime.begin(),
                                stInfo.aAlarmTime.end(),
                                [](const std::vector<Common::SchedTime_S>& daySchedule)
                                {
                                    return !daySchedule.empty();
                                });

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::ALARM_OUTPUT;
    stEventSchedule.bStatus = bEnabled;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置报警输出 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_ALARM_OUTPUT);
    }
    result(nRet);
}

/* 获取闪光报警参数 */
void Task::Event::GetFlashAlarmInfo::handle()
{
    Alarm::FlashInfo_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
 
}

/* 设置闪光报警参数 */
void Task::Event::SetFlashAlarmInfo::handle()
{
    Alarm::FlashInfo_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    if (stInfo.nFlashTime < 1 || stInfo.nFlashTime > 300 ||
        stInfo.enFalshFrequency < Alarm::FlashFrequency_E::FLASH_STEADY_ON ||
        stInfo.enFalshFrequency > Alarm::FlashFrequency_E::FLASH_HIGH_FREQ)
    {
        dlog_error("设置闪光报警参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::FLASH_ALARM;
    stEventSchedule.bStatus = true;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置闪光报警灯输出 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_FLASH_ALARM);
    }
    result(nRet);
}

/**
 * @brief 触发手动声光报警联动事件。
 * @author ITC
 * @param [in] m_taskData NVR 下发的手动声光报警联动配置。
 * @param [out] 无。
 * @return 无。处理结果通过任务响应返回。
 */
void Task::Event::TriggerSoundLightAlarm::handle()
{
    Alarm::LinkageList_S stLinkageList;
    Convert::to_struct(m_taskData, stLinkageList);

    if (CEventConfigure::instance()->set_configure(stLinkageList) != OK)
    {
        dlog_error("保存手动声光报警联动配置失败");
        result(ERR);
        return;
    }

    EventTriggerContext_S stContext;
    stContext.enEventType = ::Event::Type_E::MANUAL_SOUND_LIGHT_ALARM;

    if (!CEventLinkage::instance()->handleEvent(stContext))
    {
        dlog_error("触发手动声光报警联动事件失败");
        result(ERR);
        return;
    }

    /* 该事件为瞬时事件，补发结束状态以完成事件生命周期并释放事件状态。 */
    stContext.bEventEnded = true;
    if (!CEventLinkage::instance()->handleEvent(stContext))
    {
        dlog_error("结束手动声光报警联动事件失败");
        result(ERR);
        return;
    }

    result(OK);
}

/* 获取PIR参数 */
void Task::Event::GetPirAlarmInfo::handle()
{
    Alarm::PirAlarmInfo_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
 
}

/* 设置PIR参数 */
void Task::Event::SetPirAlarmInfo::handle()
{
    Alarm::PirAlarmInfo_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::PIR_ALARM;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置 PIR 报警 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_PIR);
    }
    result(nRet);
}

 /**
 * @brief   : 周界事件
 */

 /* 获取越界侦测参数 */
void Task::Event::GetBoundaryDetectionInfo::handle()
{
    Alarm::BoundaryDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));

}

/* 设置越界侦测参数 */
void Task::Event::SetBoundaryDetectionInfo::handle()
{
    Alarm::BoundaryDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::LINE_CROSSING, stInfo.bEnable);
    if (ret != 0) 
    {
        result(ret);
        return;
    }
    /* 参数有效性判断 */
    for (auto &rule : stInfo.aRule)
    {
        /* 坐标有效性判断 */
        if (!rule.stStartPos.IsValid())
        {
            dlog_error("设置越界侦测参数的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
        /* 判断每个区域的起始点和终点是否反了，我们规定，左边的点都是起始点,如果横坐标相同，上方的点为起始点 */
        bool bSwap = false;
        if (rule.stStartPos.fX == rule.stEndPos.fX)
        {
            if (rule.stStartPos.fY > rule.stEndPos.fY)
            {
                bSwap = true;
            }
        }
        else if (rule.stStartPos.fX > rule.stEndPos.fX)
        {
            bSwap = true;
        }
        if (bSwap)
        {
            /* 对调点坐标 */
            Common::PosF_S stTmpPos = rule.stStartPos;
            rule.stStartPos = rule.stEndPos;
            rule.stEndPos = stTmpPos;
        }
    }
    const int nConfigRet = CEventConfigure::instance()->set_configure(stInfo);
    if (nConfigRet != OK)
    {
        result(nConfigRet);
        return;
    }

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::LINE_CROSSING;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置越界侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_LINE_CROSSING);
    }
    result(nRet);
}

 /* 获取区域入侵参数 */
void Task::Event::GetFieldDetectionInfo::handle()
{
    Alarm::FieldDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
 
}

/* 设置区域入侵参数 */
void Task::Event::SetFieldDetectionInfo::handle()
{
    Alarm::FieldDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::INTRUSION, stInfo.bEnable);
    if (ret != 0) 
    {
        result(ret);
        return;
    }
    /* 参数有效性判断 */
    for (auto &rule : stInfo.aRule)
    {
        if (rule.nTimeThreshold < 0 || rule.nTimeThreshold > 100 || rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置区域入侵参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置区域入侵参数的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    const int nConfigRet = CEventConfigure::instance()->set_configure(stInfo);
    if (nConfigRet != OK)
    {
        result(nConfigRet);
        return;
    }

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::INTRUSION;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置区域入侵侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_INTRUSION);
    }
    result(nRet);
}

/* 获取进入区域参数 */
void Task::Event::GetEnterRegionDetectInfo::handle()
{
    Alarm::EntranceDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置进入区域参数 */
void Task::Event::SetEnterRegionDetectInfo::handle()
{
    Alarm::EntranceDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::ENTER_REGION, stInfo.bEnable);
    if (ret != 0) 
    {
        result(ret);
        return;
    }
    /* 参数有效性判断 */
    for (auto &rule : stInfo.aRule)
    {
        if (rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置进入区域参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置进入区域参数的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::ENTER_REGION;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置进入区域侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_ENTER_REGION);
    }
    result(nRet);
}

/* 获取离开区域参数 */
void Task::Event::GetLeaveRegionDetectInfo::handle()
{
    Alarm::ExitingDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置离开区域参数 */
void Task::Event::SetLeaveRegionDetectInfo::handle()
{
    Alarm::ExitingDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::LEAVE_REGION, stInfo.bEnable);
    if (ret != 0) 
    {
        result(ret);
        return;
    }
    /* 参数有效性判断 */
    for (auto &rule : stInfo.aRule)
    {
        if (rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置离开区域参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置离开区域参数的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::LEAVE_REGION;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置离开区域侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_LEAVE_REGION);
    }
    result(nRet);
}

/**
 * @brief   : smart事件
 */

/* 获取音频异常侦测信息 */
void Task::Event::GetAudioAnomalyInfo::handle()
{
    Alarm::AudioAnomaly_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置音频异常侦测信息 */
void Task::Event::SetAudioAnomalyInfo::handle()
{
    Alarm::AudioAnomaly_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::AUDIO_ANOMALY, stInfo.bEnable);
    if (ret != 0) {
        result(ret);
        return;
    }
    /* 参数有效性判断 */
    if (stInfo.nUpSensitivity < 1 || stInfo.nUpSensitivity > 100 || stInfo.nUpThreshold < 1 ||
        stInfo.nUpThreshold > 100 || stInfo.nDownSensitivity < 1 || stInfo.nDownSensitivity > 100)
    {
        dlog_error("设置音频异常侦测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::AUDIO_ANOMALY;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置音频异常侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_AUDIO_ANOMALY);
    }
    result(nRet);
}

/**
 * @brief 获取音频异常侦测实时音量并生成任务响应。
 * @author ITC
 * @return 无。处理结果通过任务响应返回。
 */
void Task::Event::GetAudioAnomalyCurrentDb::handle()
{
    float fCurrentDb = 0.0f;
    CEventManage::instance()->send_algo_controlData(AC_GET_AUDIO_ANOMALY_DETECT_CURRENT_DB,
                                                    m_taskData.c_str(),
                                                    &fCurrentDb);
    Json::Object *pJsonData = Json::init();
    if (pJsonData)
    {
        Json::add(pJsonData, "CurrentDb", fCurrentDb);
    }
    auto data = Json::to_string(pJsonData);
    Json::deinit(pJsonData);
    result(data);
}

/* 获取场景变更侦测信息 */
void Task::Event::GetSceneChangeInfo::handle()
{
    Alarm::SceneChange_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置场景变更侦测信息 */
void Task::Event::SetSceneChangeInfo::handle()
{
    Alarm::SceneChange_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::SCENE_CHANGE, stInfo.bEnable);
    if (ret != 0) {
        result(ret);
        return;
    }
    /* 参数有效性判断 */
    if (stInfo.nSensitivity < 1 || stInfo.nSensitivity > 100)
    {
        dlog_error("设置场景变更侦测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::SCENE_CHANGE;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置场景变更侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_SCENE_CHANGE);
    }
    result(nRet);
}

#if CAP_AI_FACE_RECOGNITION
/* 获取人脸识别配置 */
void Task::Event::GetFaceRecognitionInfo::handle()
{
    Alarm::FaceRecognition_S stInfo;
    int nRet = CEventConfigure::instance()->get_configure(stInfo);
    if (nRet != OK)
    {
        result(nRet);
        return;
    }
    result(Convert::to_string(stInfo));
}

/**
 * 功能：校验并保存合并人脸配置，非法抓拍间隔在修改资源和配置前拒绝。
 * param [in]：无，配置从任务成员 m_taskData 读取。
 * param [out]：无，处理结果通过 result 返回。
 * return：无返回值，抓拍间隔超出 1～10 秒时返回 ERR_WEB_PARAM。
 */
void Task::Event::SetFaceRecognitionInfo::handle()
{
    Alarm::FaceRecognition_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    if (stInfo.stCaptureRule.nInterval < EVENT_FACE_CAPTURE_INTERVAL_MIN_SECONDS ||
        stInfo.stCaptureRule.nInterval > EVENT_FACE_CAPTURE_INTERVAL_MAX_SECONDS)
    {
        dlog_error("设置人脸识别抓拍间隔超出范围[1,10]秒: interval[%d]", stInfo.stCaptureRule.nInterval);
        result(ERR_WEB_PARAM);
        return;
    }

    if (stInfo.nSensitivity < 1 || stInfo.nSensitivity > 100 || stInfo.aAlarmTime.size() != 7)
    {
        result(ERR_WEB_PARAM);
        return;
    }
    if (!stInfo.stRegion.IsValid())
    {
        result(ERR_WEB_REGION);
        return;
    }
    for (const auto &region : stInfo.stCaptureRule.vstShieldedRegion)
    {
        if (!region.IsValid())
        {
            result(ERR_WEB_REGION);
            return;
        }
    }

    const ::Event::Type_E enEventType = ::Event::Type_E::FACE_RECOGNITION;
    ::Event::SmartEventEnableStatus_S stStatus;
    int nRet = CEventConfigure::instance()->get_configure(stStatus);
    if (nRet != OK)
    {
        result(nRet);
        return;
    }

    nRet = check_analytics_resource(enEventType, stInfo.bEnable, true);
    if (nRet != OK)
    {
        result(nRet);
        return;
    }

    Alarm::FaceRecognition_S stPrevious;
    nRet = CEventConfigure::instance()->get_configure(stPrevious);
    if (nRet != OK)
    {
        result(nRet);
        return;
    }
    Alarm::EventSchedule_S stPreviousSchedule;
    stPreviousSchedule.enEventType = enEventType;
    if (CEventConfigure::instance()->get_configure(stPreviousSchedule) != OK)
    {
        stPreviousSchedule.bStatus = stPrevious.bEnable;
        stPreviousSchedule.defenseTime = stPrevious.aAlarmTime;
    }

    nRet = CEventConfigure::instance()->set_configure(stInfo);
    if (nRet != OK)
    {
        result(nRet);
        return;
    }

    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = enEventType;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    if (nRet == OK)
    {
        nRet = check_analytics_resource(enEventType, stInfo.bEnable, false, true);
    }
    if (nRet != OK)
    {
        CEventConfigure::instance()->set_configure(stPrevious);
        CEventConfigure::instance()->set_configure(stPreviousSchedule);
    }
    CEventManage::instance()->update_event_schedule();
    result(nRet);
}
#else
/* 获取人脸侦测信息 */
void Task::Event::GetFaceDetectionInfo::handle()
{
    Alarm::FaceDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置人脸侦测信息 */
void Task::Event::SetFaceDetectionInfo::handle()
{
    Alarm::FaceDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::FACE_DETECT, stInfo.bEnable);
    if (ret != 0) {
        result(ret);
        return;
    }
    /* 参数有效性判断 */
    if (stInfo.nSensitivity < 1 || stInfo.nSensitivity > 100)
    {
        dlog_error("设置人脸侦测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!stInfo.stRegion.IsValid())
    {
        dlog_error("设置人脸侦测信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::FACE_DETECT;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置人脸侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_FACE_DETECT);
    }
    result(nRet);
}

/* 获取人脸抓拍信息 */
void Task::Event::GetFaceCaptureInfo::handle()
{
    Alarm::FaceCapture_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/**
 * 功能：校验并保存旧人脸抓拍配置，非法抓拍间隔在修改资源和配置前拒绝。
 * param [in]：无，配置从任务成员 m_taskData 读取。
 * param [out]：无，处理结果通过 result 返回。
 * return：无返回值，抓拍间隔超出 1～10 秒时返回 ERR_WEB_PARAM。
 */
void Task::Event::SetFaceCaptureInfo::handle()
{
    Alarm::FaceCapture_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    if (stInfo.stRule.nInterval < EVENT_FACE_CAPTURE_INTERVAL_MIN_SECONDS ||
        stInfo.stRule.nInterval > EVENT_FACE_CAPTURE_INTERVAL_MAX_SECONDS)
    {
        dlog_error("设置人脸抓拍间隔超出范围[1,10]秒: interval[%d]", stInfo.stRule.nInterval);
        result(ERR_WEB_PARAM);
        return;
    }
    /* 检查智能事件资源冲突 */
    // int ret = check_analytics_resource(::Event::Type::FACE_CAPTURE, stInfo.bEnable);
    // if (ret != 0) {
    //     result(ret);
    //     return;
    // }
    auto &rule = stInfo.stRule;
    /* 参数有效性判断 */
    if (rule.nSensitivity < 1 || rule.nSensitivity > 100)
    {
        dlog_error("设置人脸抓拍信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!rule.stRegion.IsValid())
    {
        dlog_error("设置人脸抓拍信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    for (auto &region : rule.vstShieldedRegion)
    {
        /* 坐标有效性判断 */
        if (!region.IsValid())
        {
            dlog_error("设置人脸抓拍信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 规则校验通过后才调整智能事件资源，避免非法配置改变事件启用状态。 */
    int nRet = check_analytics_resource(::Event::Type::FACE_CAPTURE, stInfo.bEnable);
    if (nRet != OK)
    {
        result(nRet);
        return;
    }
    nRet = CEventConfigure::instance()->set_configure(stInfo);
    if (nRet != OK)
    {
        dlog_error("保存人脸抓拍配置失败: ret[%d]", nRet);
        result(nRet);
        return;
    }

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::FACE_CAPTURE;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置人脸抓拍 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_FACE_CAPTURE);
    }
    result(nRet);
}
#endif

/* 获取徘徊侦测信息 */
void Task::Event::GetLoiteringDetectionInfo::handle()
{
    Alarm::LoiteringDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置徘徊侦测信息 */
void Task::Event::SetLoiteringDetectionInfo::handle()
{
    Alarm::LoiteringDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::LOITERING_DETECT, stInfo.bEnable);
    if (ret != 0) {
        result(ret);
        return;
    }
    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断：灵敏度 1~100;时间阈值（秒）0~10 */
        if (rule.nTimeThreshold < 0 || rule.nTimeThreshold > 10 || rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置徘徊侦测信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置徘徊侦测信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::LOITERING_DETECT;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置徘徊侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_LOITERING);
    }
    result(nRet);
}

/* 获取人员聚集侦测信息 */
void Task::Event::GetCrowdGatheringInfo::handle()
{
    Alarm::CrowdGathering_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置人员聚集侦测信息 */
void Task::Event::SetCrowdGatheringInfo::handle()
{
    Alarm::CrowdGathering_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::CROWD_GATHERING, stInfo.bEnable);
    if (ret != 0) {
        result(ret);
        return;
    }
    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 */
        if (rule.nObjectOccup < 1 || rule.nObjectOccup > 100)
        {
            dlog_error("设置人员聚集侦测信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置人员聚集侦测信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::CROWD_GATHERING;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置人员聚集侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_CROWD_GATHERING);
    }
    result(nRet);
}

/* 获取停车侦测信息 */
void Task::Event::GetParkDetectionInfo::handle()
{
    Alarm::ParkingDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置停车侦测信息 */
void Task::Event::SetParkDetectionInfo::handle()
{
    Alarm::ParkingDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::PARKING_DETECT, stInfo.bEnable);
    if (ret != 0) {
        result(ret);
        return;
    }
    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 */
        if (rule.nTimeThreshold < 0 || rule.nTimeThreshold > 100 || rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置停车侦测信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置停车侦测信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::PARKING_DETECT;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置停车侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_PARKING);
    }
    result(nRet);
}

/* 获取物品遗留侦测信息 */
void Task::Event::GetUnattendedObjectInfo::handle()
{
    Alarm::UnattendedObject_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置物品遗留侦测信息 */
void Task::Event::SetUnattendedObjectInfo::handle()
{
    Alarm::UnattendedObject_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::UNATTENDED_OBJECT, stInfo.bEnable);
    if (ret != 0) {
        result(ret);
        return;
    }
    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 */
        if (rule.nTimeThreshold < 12 || rule.nTimeThreshold > 100 || rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置物品遗留侦测信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置物品遗留侦测信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::UNATTENDED_OBJECT;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置物品遗留侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_UNATTENDED_OBJECT);
    }
    result(nRet);
}

/* 获取物品拿取侦测信息 */
void Task::Event::GetObjectRemovalInfo::handle()
{
    Alarm::ObjectRemoval_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置物品拿取侦测信息 */
void Task::Event::SetObjectRemovalInfo::handle()
{
    Alarm::ObjectRemoval_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::OBJECT_REMOVAL, stInfo.bEnable);
    if (ret != 0) {
        result(ret);
        return;
    }
    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 */
        if (rule.nTimeThreshold < 12 || rule.nTimeThreshold > 100 || rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置物品拿取侦测信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置物品拿取侦测信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::OBJECT_REMOVAL;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置物品拿取侦测 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_OBJECT_REMOVAL);
    }
    result(nRet);
}

/* 获取宠物识别信息 */
void Task::Event::GetPetRecognitionInfo::handle()
{
    Alarm::PetRecognition_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置宠物识别信息 */
void Task::Event::SetPetRecognitionInfo::handle()
{
    Alarm::PetRecognition_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突 */
    int ret = check_analytics_resource(::Event::Type::PET_RECOGNITION, stInfo.bEnable);
    if (ret != 0) {
        result(ret);
        return;
    }
    /* 参数有效性判断 */
    if (stInfo.nSensitivity < 1 || stInfo.nSensitivity > 100)
    {
        dlog_error("设置宠物识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!stInfo.stRegion.IsValid())
    {
        dlog_error("设置宠物识别信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::PET_RECOGNITION;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置宠物识别 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_PET_RECOGNITION);
    }
    result(nRet);
}

#if CAP_AI_PET_LEASH
/* 获取人宠共存识别信息 */
void Task::Event::GetPetLeashInfo::handle()
{
    Alarm::PetLeash_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置人宠共存识别信息 */
void Task::Event::SetPetLeashInfo::handle()
{
    Alarm::PetLeash_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 检查智能事件资源冲突（本事件为独立事件，不与其它智能事件互斥） */
    int ret = check_analytics_resource(::Event::Type::PET_LEASH, stInfo.bEnable);
    if (ret != 0) {
        result(ret);
        return;
    }
    /* 参数有效性判断 */
    if (stInfo.nSensitivity < 1 || stInfo.nSensitivity > 100)
    {
        dlog_error("设置人宠共存识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!stInfo.stRegion.IsValid())
    {
        dlog_error("设置人宠共存识别信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::PET_LEASH;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置人宠共存识别 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_PET_LEASH);
    }
    result(nRet);
}

#endif
#if CAP_AI_FACE_COMPARE
/*人脸获取比对设置*/
void Task::Event::GetFaceCompareInfo::handle()
{
    Alarm::FaceCompare_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));

}
/*人脸比对设置*/
void Task::Event::SetFaceCompareInfo::handle()
{
    dlog_error("人脸比对设置");
    Alarm::FaceCompare_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    int ret = check_analytics_resource(::Event::Type::FACE_COMPARE, stInfo.bEnable);
    if (ret != 0) {
        result(ret);
        return;
    }
    CEventConfigure::instance()->set_configure(stInfo);

    /* 更新事件布防时间 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::FACE_COMPARE;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置目标比对 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_TARGET_COMPARE_CONFIG);
    }
    result(nRet);
}

#endif

/* 获取人脸抓拍叠加信息 */
void Task::Event::GetFaceCaptureOverlayInfo::handle()
{
    Alarm::OverlayInfo_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置人脸抓拍叠加信息 */
void Task::Event::SetFaceCaptureOverlayInfo::handle()
{
    Alarm::OverlayInfo_S stInfo;
    System::DeviceInfo_S stDeviceInfo;
    Convert::to_struct(m_taskData, stInfo);
    int nRet = CEventConfigure::instance()->set_configure(stInfo);
    if (nRet != 0)
    {
        goto exit;
    }

    /* 同步修改系统设置的设备基本信息中的设备编号 */
    nRet = Convert::read_file(DEVICE_INFO_CONFIG_FILE, stDeviceInfo);
    if (nRet != 0)
    {
        goto exit;
    }
    stDeviceInfo.deviceID = stInfo.nDeviceID;
    nRet = Convert::write_file(DEVICE_INFO_CONFIG_FILE, stDeviceInfo);
    if (nRet != 0)
    {
        goto exit;
    }

exit:

    if (nRet == OK)
    {
        /* 操作日志-远程配置人脸抓拍叠加信息 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_FACE_CAPTURE_OVERLAY);
    }
    result(nRet);
}
#if CAP_AI_FACE_COMPARE
/* 添加目标库  */
void Task::Event::AddTargetLib::handle()
{
    // ::Event::FaceLibInfo_S stTargetLibInfo;
    // Convert::to_struct(m_taskData, stTargetLibInfo);
    // std::string data = Convert::to_string(stTargetLibInfo); 
    int nRet = -1;
    CEventManage::instance()->send_algo_controlData(AC_ADD_TARGET_LIB,
                                                    m_taskData.c_str(),&nRet);
    if(OK == nRet)
    {
        /* 开启人脸库 */
        dlog_debug("添加目标库成功，开启人脸算法");
        std::vector<std::vector<Common::SchedTime_S>> aAlarmTime;
        aAlarmTime.assign(7, std::vector<Common::SchedTime_S>(1));
        Alarm::EventSchedule_S stEventSchedule;
        stEventSchedule.enEventType = ::Event::Type_E::FACE_LIB;
        stEventSchedule.bStatus = true;
        stEventSchedule.defenseTime = aAlarmTime;
        CEventConfigure::instance()->set_configure(stEventSchedule);
        CEventManage::instance()->update_event_schedule();
    }

    if (nRet == OK)
    {
        /* 操作日志-远程创建目标比对库 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CREATE_TARGET_DB);
    }
    result(nRet);
}
/* 删除目标库 */
void Task::Event::DelTargetLib::handle()
{
    // ::Event::FaceLibInfo_S stTargetLibInfo;
    // Convert::to_struct(m_taskData, stTargetLibInfo);
    // std::string data = Convert::to_string(stTargetLibInfo); 
    int nRet = -1;
    CEventManage::instance()->send_algo_controlData(AC_DEL_TARGET_LIB,
                                                    m_taskData.c_str(),&nRet);
    
    if(OK == nRet )
    {
        /* 关闭人脸库 */
        dlog_debug("删除目标库成功，关闭人脸算法");
        std::vector<std::vector<Common::SchedTime_S>> aAlarmTime;
        aAlarmTime.assign(7, std::vector<Common::SchedTime_S>(1));
        Alarm::EventSchedule_S stEventSchedule;
        stEventSchedule.enEventType = ::Event::Type_E::FACE_LIB;
        stEventSchedule.bStatus = false;
        stEventSchedule.defenseTime = aAlarmTime;
        CEventConfigure::instance()->set_configure(stEventSchedule);
        CEventManage::instance()->update_event_schedule();

        Alarm::FaceCompare_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        stInfo.TargetLibInfos.LibId.clear();
        stInfo.TargetLibInfos.Similarity = 0.0f;
        CEventConfigure::instance()->set_configure(stInfo);
    }

    if (nRet == OK)
    {
        /* 操作日志-远程删除目标比对库 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_DEL_TARGET_DB);
    }
    result(nRet);
}
/* 设置目标库 */
void Task::Event::SetTargetLib::handle()
{
    int nRet = 0;
    CEventManage::instance()->send_algo_controlData(AC_SET_TARGET_LIB,
                                                    m_taskData.c_str(),&nRet);
    

    if (nRet == OK)
    {
        /* 操作日志-远程修改目标比对库 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_MODIFY_TARGET_DB);
    }
    result(nRet);
}
/* 获取目标库 */
void Task::Event::GetTargetLib::handle()
{
    
    auto pData = std::make_shared<std::string>();
    CEventManage::instance()->send_algo_controlData(AC_GET_TARGET_LIB,
                                                    m_taskData.c_str(),pData.get());
    
    result(*pData);
}


/* 添加人脸信息 */
void Task::Event::AddFaceInfo::handle()
{
    auto pData = std::make_shared<std::string>();
    CEventManage::instance()->send_algo_controlData(AC_ADD_FACE_INFO,
                                                    m_taskData.c_str(),pData.get());


    /* 操作日志-远程导入目标图片 */
    write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_IMPORT_TARGET_IMG);
    result(*pData);
}
/* 删除人脸信息 */
void Task::Event::DelFaceInfo::handle()
{
    int nRet = 0;
    CEventManage::instance()->send_algo_controlData(AC_DEL_FACE_INFO,
            m_taskData.c_str());


    if (nRet == OK)
    {
        /* 操作日志-远程删除目标图片 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_DEL_TARGET_IMG);
    }
    result(nRet);
}
/* 设置人脸信息 */
void Task::Event::SetFaceInfo::handle()
{
    int nRet = 0;

    CEventManage::instance()->send_algo_controlData(AC_SET_FACE_INFO,
        m_taskData.c_str());

    if (nRet == OK)
    {
        /* 操作日志-远程修改目标图片 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_MODIFY_TARGET_IMG);
    }
    result(nRet);
}
/* 获取人脸信息 */
void Task::Event::GetFaceInfo::handle()
{
    auto pData = std::make_shared<std::string>();
    CEventManage::instance()->send_algo_controlData(AC_GET_FACE_INFO,
        m_taskData.c_str(),
        pData.get());
    result(*pData);
}
/*删除多余人脸图片*/
void Task::Event::DelFaceFile::handle()
{
    int nRet = -1;
    CEventManage::instance()->send_algo_controlData(AC_DEL_FACE_FILE,
        m_taskData.c_str(),
        &nRet);

    if (nRet == OK)
    {
        /* 操作日志-远程删除目标图片 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_DEL_TARGET_IMG);
    }
    result(nRet);
}
#endif
#ifdef SCENE_INTELLIGENT_ANALYSIS
/**
 * @brief   : 场景智能分析
*/

/* 获取画面分析 */
void Task::Event::GetImageAnalysisInfo::handle()
{
    Alarm::LLMImageAnalysis_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);

    /*当输入为预设提问标记时，清空输入文本以便用户重新输入*/
    if (stInfo.strAnalysisInputText == "[*]预设提问") {
        stInfo.strAnalysisInputText.clear();  
    }
    result(Convert::to_string(stInfo));
}


/* 设置画面分析 */
void Task::Event::SetImageAnalysisInfo::handle()
{
    Alarm::LLMImageAnalysis_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    stInfo.stRepeatedConfig.NormalizeWeekdays(); 
    CEventConfigure::instance()->set_configure(stInfo);
    /* 这里只需要设置事件的启用状态，时间控制由定时分析配置处理 */
    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::IMAGE_ANALYSIS;
    stEventSchedule.bStatus = stInfo.bEnable;
    /* 画面分析不使用传统布防时间，留空即可 */
    stEventSchedule.defenseTime.clear();
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);

    /*加载场景智能分析总控制参数*/
    Alarm::LLMAISceneAnalysis_S stAISceneAnalysisCfg;
    CEventConfigure::instance()->get_configure(stAISceneAnalysisCfg);
     
    ::Event::AlgorithmConfig_S AlgoInfo;
    AlgoInfo.nEnAISceneAnalysis = (int)stAISceneAnalysisCfg.bEnable;
    /*用于画面分析-定时分析实时分析*/
    if(stInfo.bEnable && !stInfo.bScheduleEnable)
    {
        AlgoInfo.nEnLLmInference = 1;
        CEventManage::instance()->update_ai_analysis_switch_status(AlgoInfo);
    }
    else
    {
        CEventManage::instance()->update_ai_analysis_schedule();
    }
    result(nRet);
}

/* 画面分析结果返回 ，实际业务层分析后主动返回*/
void Task::Event::RtImageAnalysisInfoResult::handle()
{
    result(OK);
}

/*  推理分析中断停止 */
void Task::Event::CtrlImageAnalysisStop::handle()
{
    Alarm::LLMAISceneAnalysis_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    stInfo.bEnable=true;
    int nRet = CEventConfigure::instance()->set_configure(stInfo);
    CEventManage::instance()->update_event_schedule();
    result(nRet);
}


/* 操作画面分析记录 */
void Task::Event::OperateImageAnalysisRecord::handle()
{
    std::lock_guard<std::mutex> lk(CEventConfigure::instance()->imageAnalysisRecordMutex());
    
    /* 删除推理记录图片视频文件辅助Lambda：从记录中提取所有路径并提交给后台*/
    auto postDeleteTask = [](const std::vector<Alarm::AnalysisRecords_S>& records) {
        std::vector<std::string> paths;
        /*预分配内存优化性能*/
        paths.reserve(records.size() * 2);
        for (const auto& rec : records) {
            if (!rec.strInputImagePath.empty()) paths.push_back(rec.strInputImagePath);
            if (!rec.strVideoPath.empty()) paths.push_back(rec.strVideoPath);
        }
        /*提交给单例清理器*/
        AnalysisFileCleaner::instance().pushTasks(paths);
    };

    Alarm::AnalysisAllRecordIndexItem_S stSrcStruct;
    Alarm::AnalysisAllRecordIndexItem_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 保存分页参数（get_configure 会整体覆写 stInfo，需提前保留） */
    int nSavedPageSize = stInfo.nPageSize;
    std::string strSavedCursor = stInfo.strCursor;
    int nSavedPageIndex = stInfo.nPageIndex;

    /* 获取全部记录*/
    /* 功能：返回所有会话的列表。为了减少数据传输，每个会话只包含第一条记录作为"标题"*/
    if(stInfo.enAnalysisRecordOperate == Alarm::AnalysisRecordOperate_E::GET_ALL_RECORDS)
    {
        CEventConfigure::instance()->get_configure(stInfo);

        if (stInfo.Allrecords.empty()) {
            /*记录为空*/
            result("[]",OK_NOT_EXIST);
           return;
        }

        Alarm::AnalysisAllRecordIndexItem_S stPreview;
        // 手动复制必要的元数据 (Metadata)
        stPreview.total_sessions = stInfo.total_sessions;
        stPreview.current_session_index = stInfo.current_session_index;
        stPreview.enAnalysisRecordOperate = Alarm::AnalysisRecordOperate_E::GET_ALL_RECORDS;
        stPreview.nTotalCount = static_cast<int>(stInfo.Allrecords.size());

        // 遍历源数据，只提取摘要信息
        for (const auto& session : stInfo.Allrecords) {
            Alarm::AnalysisRecordIndexItem_S simpleSession;
            simpleSession.indexKey = session.indexKey; // 复制会话ID

            // 提取该会话的第一条记录作为标题/摘要
            if (!session.records.empty()) {
                simpleSession.records.push_back(session.records.at(0));
            }

            // 将轻量级的会话对象加入预览列表
            stPreview.Allrecords.push_back(simpleSession);
        }

        /* 分页处理：使用前端传入的 saved 参数 */
        if (!strSavedCursor.empty())
        {
            int nPageSize = nSavedPageSize > 0 ? nSavedPageSize : stPreview.nTotalCount;
            auto it = std::find_if(stPreview.Allrecords.begin(), stPreview.Allrecords.end(),
                [&](const Alarm::AnalysisRecordIndexItem_S &s) { return s.indexKey == strSavedCursor; });

            if (it != stPreview.Allrecords.end())
            {
                int nOffset = static_cast<int>(std::distance(stPreview.Allrecords.begin(), it)) + 1;
                if (nOffset >= stPreview.nTotalCount)
                {
                    stPreview.Allrecords.clear();
                }
                else
                {
                    int nEnd = std::min(nOffset + nPageSize, stPreview.nTotalCount);
                    stPreview.bHasMore = (nEnd < stPreview.nTotalCount);
                    std::vector<Alarm::AnalysisRecordIndexItem_S> vstPaged(
                        stPreview.Allrecords.begin() + nOffset,
                        stPreview.Allrecords.begin() + nEnd);
                    stPreview.Allrecords.swap(vstPaged);
                }
            }
            else
            {
                stPreview.Allrecords.clear();
            }
        }
        else if (nSavedPageSize > 0)
        {
            int nStart = nSavedPageIndex * nSavedPageSize;
            if (nStart >= stPreview.nTotalCount)
            {
                stPreview.Allrecords.clear();
            }
            else
            {
                int nEnd = std::min(nStart + nSavedPageSize, stPreview.nTotalCount);
                stPreview.bHasMore = (nEnd < stPreview.nTotalCount);
                std::vector<Alarm::AnalysisRecordIndexItem_S> vstPaged(
                    stPreview.Allrecords.begin() + nStart,
                    stPreview.Allrecords.begin() + nEnd);
                stPreview.Allrecords.swap(vstPaged);
            }
        }

        result(Convert::to_string(stPreview));
    }
    /*获取单个会话的所有记录*/
    else if(stInfo.enAnalysisRecordOperate == Alarm::AnalysisRecordOperate_E::GET_SESSION_ALL_RECORDS)
    {
        int index = stInfo.Operateindex;

        CEventConfigure::instance()->get_configure(stInfo);
        stInfo.enAnalysisRecordOperate = Alarm::AnalysisRecordOperate_E::GET_SESSION_ALL_RECORDS;
         /*记录为空*/
        if (stInfo.Allrecords.empty()) {
            /*记录为空*/
            result("[]",OK_NOT_EXIST);
           return;
        }

         // 检查索引有效性
        if(index < 0 || index >= (int)stInfo.Allrecords.size())
        {
            /*记录为空*/
            result("[]",OK_NOT_EXIST);
            return;
        }

        Alarm::AnalysisRecordIndexItem_S stSession = stInfo.Allrecords.at(index);
        stSession.nTotalCount = static_cast<int>(stSession.records.size());
        stSession.bHasMore = false;

        /* 分页处理：使用前端传入的 saved 参数 */
        if (!strSavedCursor.empty())
        {
            int nPageSize = nSavedPageSize > 0 ? nSavedPageSize : stSession.nTotalCount;
            auto it = std::find_if(stSession.records.begin(), stSession.records.end(),
                [&](const Alarm::AnalysisRecords_S &r) { return r.strId == strSavedCursor; });

            if (it != stSession.records.end())
            {
                int nOffset = static_cast<int>(std::distance(stSession.records.begin(), it)) + 1;
                if (nOffset >= stSession.nTotalCount)
                {
                    stSession.records.clear();
                }
                else
                {
                    int nEnd = std::min(nOffset + nPageSize, stSession.nTotalCount);
                    stSession.bHasMore = (nEnd < stSession.nTotalCount);
                    std::vector<Alarm::AnalysisRecords_S> vstPaged(
                        stSession.records.begin() + nOffset,
                        stSession.records.begin() + nEnd);
                    stSession.records.swap(vstPaged);
                }
            }
            else
            {
                stSession.records.clear();
            }
        }
        else if (nSavedPageSize > 0)
        {
            int nStart = nSavedPageIndex * nSavedPageSize;
            if (nStart >= stSession.nTotalCount)
            {
                stSession.records.clear();
            }
            else
            {
                int nEnd = std::min(nStart + nSavedPageSize, stSession.nTotalCount);
                stSession.bHasMore = (nEnd < stSession.nTotalCount);
                std::vector<Alarm::AnalysisRecords_S> vstPaged(
                    stSession.records.begin() + nStart,
                    stSession.records.begin() + nEnd);
                stSession.records.swap(vstPaged);
            }
        }

        result(Convert::to_string(stSession));
    }
    /* 获取单个会话的单条指定记录*/
    else if(stInfo.enAnalysisRecordOperate == Alarm::AnalysisRecordOperate_E::GET_SESSION_SINGLE_RECORD)
    {

        int index = stInfo.Operateindex;
        int subindex = stInfo.Operatesubindex;

        CEventConfigure::instance()->get_configure(stInfo);
        stInfo.enAnalysisRecordOperate = Alarm::AnalysisRecordOperate_E::GET_SESSION_SINGLE_RECORD;
        /*记录为空*/
        if (stInfo.Allrecords.empty()) {
            /*记录为空*/
            result("[]",OK_NOT_EXIST);
           return;
        } 

        // 检查索引有效性
        if(index < 0 || index >= (int)stInfo.Allrecords.size()) 
        {
            /*记录为空*/
            result("[]",OK_NOT_EXIST);
            return;
        }
        if(subindex < 0 || subindex >= (int)stInfo.Allrecords[index].records.size()) 
        {
            /*记录为空*/
            result("[]",OK_NOT_EXIST);
            return;
        }

        result(Convert::to_string(stInfo.Allrecords.at(index).records.at(subindex)));
    }
    /*  搜索记录*/
    else if(stInfo.enAnalysisRecordOperate == Alarm::AnalysisRecordOperate_E::SEARCH_RECORDS)
    {
        std::string keyword = stInfo.SearchKeyword;
        CEventConfigure::instance()->get_configure(stInfo); 

        if (keyword.empty()) 
        {
            if (stInfo.Allrecords.empty()) {
                /*记录为空*/
                result("[]",OK_NOT_EXIST);
                return;
            }

            Alarm::AnalysisAllRecordIndexItem_S stPreview;
            stPreview.enAnalysisRecordOperate = Alarm::AnalysisRecordOperate_E::GET_ALL_RECORDS;
            stPreview.total_sessions = stInfo.total_sessions;

            // 遍历所有源会话
            for (const auto& session : stInfo.Allrecords) {
                Alarm::AnalysisRecordIndexItem_S simpleSession;
                simpleSession.indexKey = session.indexKey; // 保留会话ID
                
                // 提取该会话的第一条记录作为标题/摘要
                if (!session.records.empty()) {
                    simpleSession.records.push_back(session.records.at(0));
                }
                
                stPreview.Allrecords.push_back(simpleSession);
            }
            
            // 循环结束后统一返回
            result(Convert::to_string(stPreview));
            return;
        }

        // 构造搜索结果容器 (使用 AnalysisAllRecordIndexItem_S 类型)
        Alarm::AnalysisAllRecordIndexItem_S searchResults;
        searchResults.enAnalysisRecordOperate = Alarm::AnalysisRecordOperate_E::SEARCH_RECORDS;
        searchResults.total_sessions = 0; 

        // 遍历所有源会话
        for (const auto& srcSession : stInfo.Allrecords) 
        {
            // 创建一个临时会话容器，用于存放该会话中匹配到的记录
            Alarm::AnalysisRecordIndexItem_S matchedSession;
            matchedSession.indexKey = srcSession.indexKey; 

            // 遍历该会话内的所有记录
            for (const auto& record : srcSession.records) 
            {
                // 简单的子串查找 (同时搜提问和回答)
                if (record.strInputText.find(keyword) != std::string::npos || 
                    record.strOutputText.find(keyword) != std::string::npos) 
                {
                    // 找到了，加入临时会话
                    matchedSession.records.push_back(record);
                }
            }

            // 如果这个会话里有匹配的记录，才把它加入到最终结果列表里
            if (!matchedSession.records.empty()) {
                searchResults.Allrecords.push_back(matchedSession);
            }
        }
        
        // 更新一下匹配到的会话总数
        searchResults.total_sessions = (int)searchResults.Allrecords.size();

        // 返回结果
        if (searchResults.Allrecords.empty()) {
            /*记录为空*/
            result("[]",OK_NOT_EXIST);
        } else {
            result(Convert::to_string(searchResults));
        }
    }
    /* 删除全部记录*/
    else if(stInfo.enAnalysisRecordOperate == Alarm::AnalysisRecordOperate_E::DELETE_ALL_RECORDS)
    {
        CEventConfigure::instance()->get_configure(stSrcStruct);

        /*收集所有待删除的记录 */
        std::vector<Alarm::AnalysisRecords_S> allRecordsBackup;
        for (const auto& session : stSrcStruct.Allrecords) {
            allRecordsBackup.insert(allRecordsBackup.end(), session.records.begin(), session.records.end());
        }

        /* 清空记录*/
        stSrcStruct.Allrecords.clear();
        stSrcStruct.total_sessions = 0;

        /*更新配置*/
        int nRet = CEventConfigure::instance()->set_configure(stSrcStruct);
        result(nRet);

        /*物理文件删除任务给后台*/
        postDeleteTask(allRecordsBackup);

    }
    /*删除单个会话的所有记录*/
    else if(stInfo.enAnalysisRecordOperate == Alarm::AnalysisRecordOperate_E::DELETE_SESSION_ALL_RECORDS)
    {
        CEventConfigure::instance()->get_configure(stSrcStruct);

        if (stInfo.Operateindex >= 0 && stInfo.Operateindex < (int)stSrcStruct.Allrecords.size()) {
            
            /*备份该会话下的记录*/
            std::vector<Alarm::AnalysisRecords_S> sessionRecordsBackup = stSrcStruct.Allrecords[stInfo.Operateindex].records;

            /*从内存中移除会话*/
            stSrcStruct.Allrecords.erase(stSrcStruct.Allrecords.begin() + stInfo.Operateindex);
            stSrcStruct.total_sessions = (int)stSrcStruct.Allrecords.size();

            int nRet = CEventConfigure::instance()->set_configure(stSrcStruct);
            result(nRet);

             /*物理文件删除任务给后台*/
            postDeleteTask(sessionRecordsBackup);
        } 
        else 
        {
            result(ERR);
            return;
        }    
    }
    /* 删除单个会话的单条指定记录，增加DelKeyID关键ID删除*/
    else if(stInfo.enAnalysisRecordOperate == Alarm::AnalysisRecordOperate_E::DELETE_SESSION_SINGLE_RECORD)
    {
        CEventConfigure::instance()->get_configure(stSrcStruct);

        /* 优先级最高：判断 DelKeyID 是否有值 */
        if (!stInfo.DelKeyID.empty())
        {
            bool bFound = false;
            
            /* 遍历所有会话 */
            for (int i = 0; i < (int)stSrcStruct.Allrecords.size(); ++i)
            {
                auto& targetSessionRecords = stSrcStruct.Allrecords[i].records;
                
                /* 遍历当前会话下的所有记录 */
                for (int j = 0; j < (int)targetSessionRecords.size(); ++j)
                {
                    /* 找到匹配的 strId */
                    if (targetSessionRecords[j].strId == stInfo.DelKeyID)
                    {
                        /*备份这一条记录*/
                        std::vector<Alarm::AnalysisRecords_S> singleRecordBackup;
                        singleRecordBackup.push_back(targetSessionRecords[j]);
                        
                        /* 删除记录 */
                        targetSessionRecords.erase(targetSessionRecords.begin() + j);

                        /*如果该会话没有记录了，删除整个会话*/
                        if (targetSessionRecords.empty()) {
                            stSrcStruct.Allrecords.erase(stSrcStruct.Allrecords.begin() + i);
                            stSrcStruct.total_sessions = (int)stSrcStruct.Allrecords.size();
                        }

                        int nRet = CEventConfigure::instance()->set_configure(stSrcStruct);
                        result(nRet);

                        /*物理文件删除任务给后台*/
                        postDeleteTask(singleRecordBackup);

                        bFound = true;
                        break; // 找到并删除后，跳出内层循环
                    }
                }
                
                if (bFound)
                {
                    break; 
                }
            }

            /*  没有找到任何记录，返回错误 */
            if (!bFound)
            {
                result(ERR);
                return;
            }
        }
        else
        {
            /* DelKeyID 无值时 */
            if (stInfo.Operateindex >= 0 && stInfo.Operateindex < (int)stSrcStruct.Allrecords.size() &&
                stInfo.Operatesubindex >= 0 && stInfo.Operatesubindex < (int)stSrcStruct.Allrecords[stInfo.Operateindex].records.size()) 
            {
                auto& targetSessionRecords = stSrcStruct.Allrecords[stInfo.Operateindex].records;
                
                /*备份这一条记录*/
                std::vector<Alarm::AnalysisRecords_S> singleRecordBackup;
                singleRecordBackup.push_back(targetSessionRecords[stInfo.Operatesubindex]);
                
                targetSessionRecords.erase(targetSessionRecords.begin() + stInfo.Operatesubindex);

                /*如果该会话没有记录了，删除整个会话*/
                if (targetSessionRecords.empty()) {
                    stSrcStruct.Allrecords.erase(stSrcStruct.Allrecords.begin() + stInfo.Operateindex);
                    stSrcStruct.total_sessions = (int)stSrcStruct.Allrecords.size();
                }

                int nRet = CEventConfigure::instance()->set_configure(stSrcStruct);
                result(nRet);

                /*物理文件删除任务给后台*/
                postDeleteTask(singleRecordBackup);
            } 
            else 
            {
                result(ERR);
                return;
            }
        }
    }
    //设置会话的索引值，如当前是第二个会话,current_session_index=1
    else if(stInfo.enAnalysisRecordOperate == Alarm::AnalysisRecordOperate_E::SET_CURRENT_SESSION_INDEX)
    {

        int current_index = stInfo.current_session_index;

        CEventConfigure::instance()->get_configure(stSrcStruct);

        // 检查索引有效性
        if(current_index < 0 || current_index > (int)stSrcStruct.Allrecords.size()) 
        {
            result(ERR);
            return;
        }

        /*当前会话的索引*/
        stSrcStruct.current_session_index = current_index;
        /*会话总数*/
        stSrcStruct.total_sessions = (int)stSrcStruct.Allrecords.size();

        int nRet = CEventConfigure::instance()->set_configure(stSrcStruct);
        result(nRet);
    }
}

/* 获取文字预设任务 */
void Task::Event::GetTextPresetTaskInfo::handle()
{
    /* 解析查询过滤条件 */
    Alarm::TextPresetQueryFilter_S stFilter;
    Convert::to_struct(m_taskData, stFilter);
    
    /* 调用管理器查询接口 */
    Alarm::TextPresetTaskManager_S stResult;
    int nRet = CEventVlmManager::instance()->queryTextPresetTasks(stFilter, stResult);
    
    if (nRet == OK)
    {
        result(Convert::to_string(stResult));
    }
    else
    {
        result(nRet);
    }
}

/* 设置文字预设任务 */
void Task::Event::SetTextPresetTaskInfo::handle()
{
    Alarm::TextPreset_S stTaskRequest;
    Convert::to_struct(m_taskData, stTaskRequest);
    
    /* 调用管理器设置接口 */
    int nRet = CEventVlmManager::instance()->setTextPresetTask(stTaskRequest);
    
    result(nRet);
}

/* 获取实时预警推送 */
void Task::Event::GetRealAlarmPushInfo::handle()
{
    /* 解析查询过滤条件 */
    Alarm::RealAlarmPushQueryFilter_S stFilter;
    Convert::to_struct(m_taskData, stFilter);

    dlog_info("接收到实时预警推送查询请求 - 任务名: [%s], 目标: [%s], 条件: [%s], 处理状态: %d", 
    stFilter.strTaskNameFilter.c_str(),
    stFilter.strObjectNameFilter.c_str(), 
    stFilter.strConditionNameFilter.c_str(),
    stFilter.enDealStatusFilter);

    
    /* 调用管理器查询接口 */
    Alarm::RealAlarmPushManager_S stResult;
    int nRet = CEventVlmManager::instance()->queryRealAlarmPushRecords(stFilter, stResult);
    
    if (nRet == OK)
    {
        result(Convert::to_string(stResult));
    }
    else
    {
        result(nRet);
    }
}

/* 获取实时预警推送处理记录 */
void Task::Event::GetRealAlarmProcessInfo::handle()
{
    /* 解析为批量请求格式 */
    Alarm::RealAlarmPushRecord_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 获取所有推送记录 */
    Alarm::RealAlarmPushManager_S stManager;
    int nRet = CEventConfigure::instance()->get_configure(stManager);
    if (nRet != 0)
    {
        dlog_warn("获取实时预警推送配置失败，错误码: %d", nRet);
        result(nRet);
    }

    for (const auto& record : stManager.aPushRecords) 
    {
        if (record.strTaskId == stInfo.strTaskId) {
            auto FoundRecord = record;                       
            result(Convert::to_string(FoundRecord));       
            return;
        }
    }
    result(OK_NOT_EXIST);
}

/* 设置实时预警推送 */
void Task::Event::SetRealAlarmPushInfo::handle()
{
    /* 解析为批量请求格式 */
    Alarm::RealAlarmPushBatchRequest_S stBatchRequest;
    Convert::to_struct(m_taskData, stBatchRequest);

    const char* operationNames[] = {"处理", "删除", "忽视", "设置"};
    const char* opName = (stBatchRequest.enOperationType >= 0 && stBatchRequest.enOperationType <= 3) 
                        ? operationNames[stBatchRequest.enOperationType] : "未知";
    
    bool bIsBatch = stBatchRequest.aTaskIds.size() > 1;
    
    dlog_info("接收到%s实时预警推送%s请求 - 操作类型: %d, 任务数量: %zu", 
             bIsBatch ? "批量" : "单个",
             opName, 
             stBatchRequest.enOperationType, 
             stBatchRequest.aTaskIds.size());
 
    /* 处理自动配置设置操作 */
    if (stBatchRequest.enOperationType == Alarm::PUSH_OP_AUTO)
    {
        result(CEventVlmManager::instance()->setRealAlarmPushAutoConfig(stBatchRequest));
    }
    
    /* 验证请求数据 */
    if (stBatchRequest.aTaskIds.empty())
    {
        dlog_error("任务ID数组为空");
        result(ERR);
        return;
    }
    
    
    /* 调用统一处理接口 */
    Alarm::RealAlarmPushBatchResult_S stBatchResult;
    int nRet = CEventVlmManager::instance()->processRealAlarmPushRecords(stBatchRequest, stBatchResult);

    dlog_error("%s%s失败，错误码: %d", bIsBatch ? "批量" : "单个", opName, nRet);
    result(nRet);

}
#endif

#ifdef SCENE_INTELLIGENCE

#if !defined(CAP_TV3881TJY_EVENT_ALGO) || CAP_TV3881TJY_EVENT_ALGO
void Task::Event::PushFaceCaptureInfo::handle()
{

}

void Task::Event::SetPushFaceCaptureInfo::handle()
{

}

void Task::Event::PushPersonCaptureInfo::handle()
{

}

void Task::Event::PushMotorVehicleCaptureInfo::handle()
{

}

void Task::Event::PushNonMotorVehicleCaptureInfo::handle()
{

}

void Task::Event::GetPersonDetectionInfo::handle()
{
    Alarm::PersonDetection_S stInfo;
    int nRet = CEventConfigure::instance()->get_configure(stInfo);
    if (nRet != OK)
    {
        result(nRet);
        return;
    }
    result(Convert::to_string(stInfo));
}

void Task::Event::SetPersonDetectionInfo::handle()
{
    Alarm::PersonDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    if (stInfo.nSensitivity < 1 || stInfo.nSensitivity > 100 || stInfo.aAlarmTime.size() != 7)
    {
        dlog_error("设置行人识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    if (!stInfo.stRegion.IsValid())
    {
        dlog_error("设置行人识别信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }

    result(save_scene_event_config(::Event::Type_E::PEDESTRIAN_ATTRIBUTE, stInfo));
}

void Task::Event::GetMotorVehicleDetectionInfo::handle()
{
    Alarm::MotorVehicleDetection_S stInfo;
    int nRet = CEventConfigure::instance()->get_configure(stInfo);
    if (nRet != OK)
    {
        result(nRet);
        return;
    }
    result(Convert::to_string(stInfo));
}

void Task::Event::SetMotorVehicleDetectionInfo::handle()
{
    Alarm::MotorVehicleDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    if (stInfo.nSensitivity < 1 || stInfo.nSensitivity > 100 || stInfo.aAlarmTime.size() != 7)
    {
        dlog_error("设置机动车识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    if (!stInfo.stRegion.IsValid())
    {
        dlog_error("设置机动车识别信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }

    result(save_scene_event_config(::Event::Type_E::MOTORVEHICLE_ATTRIBUTE, stInfo));
}

void Task::Event::GetNonMotorVehicleDetectionInfo::handle()
{
    Alarm::NonMotorVehicleDetection_S stInfo;
    int nRet = CEventConfigure::instance()->get_configure(stInfo);
    if (nRet != OK)
    {
        result(nRet);
        return;
    }
    result(Convert::to_string(stInfo));
}

void Task::Event::SetNonMotorVehicleDetectionInfo::handle()
{
    Alarm::NonMotorVehicleDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    if (stInfo.nSensitivity < 1 || stInfo.nSensitivity > 100 || stInfo.aAlarmTime.size() != 7)
    {
        dlog_error("设置非机动车识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    if (!stInfo.stRegion.IsValid())
    {
        dlog_error("设置非机动车识别信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }

    result(save_scene_event_config(::Event::Type_E::NONMOTORVEHICLE_ATTRIBUTE, stInfo));
}

void Task::Event::GetFenceClimbingInfo::handle()
{
    Alarm::FenceClimbingDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetFenceClimbingInfo::handle()
{
    Alarm::FenceClimbingDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 */
        if (rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置翻越围栏信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置翻越围栏信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    int nRet = save_scene_event_config(::Event::Type_E::FENCE_CLIMBING, stInfo);

    if (nRet == OK)
    {
        /* 操作日志-远程配置翻越围栏识别 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_FENCE_CLIMBING);
    }
    result(nRet);
}

void Task::Event::GetLeavePostInfo::handle()
{
    Alarm::LeavePostDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/*
 * 功能：校验离岗配置并同步详细配置、布防计划和智能事件启用状态。
 * param [in] 无显式参数，配置来自 m_taskData。
 * param [out] 通过 result 返回结果。
 * return：无；接口报告失败时尝试恢复详细配置和计划。
 */
void Task::Event::SetLeavePostInfo::handle()
{
    Alarm::LeavePostDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 */
        if (rule.nTimeThreshold < 0 || rule.nTimeThreshold > 100 || rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置离岗识别信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置离岗识别的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 先校验，再保存；不能在非法参数或资源冲突时提前勾选总览开关。 */
    int nRet = check_analytics_resource(::Event::Type_E::LEAVE_POST, stInfo.bEnable, true);
    if (nRet != 0)
    {
        result(nRet);
        return;
    }
    Alarm::LeavePostDetection_S stPrevious;
    nRet = CEventConfigure::instance()->get_configure(stPrevious);
    if (nRet != 0)
    {
        result(nRet);
        return;
    }
    Alarm::EventSchedule_S stPreviousSchedule;
    stPreviousSchedule.enEventType = ::Event::Type_E::LEAVE_POST;
    nRet = CEventConfigure::instance()->get_configure(stPreviousSchedule);
    if (nRet != 0)
    {
        /* 没有独立计划时，以旧详细配置恢复对应计划。 */
        stPreviousSchedule.bStatus = stPrevious.bEnable;
        stPreviousSchedule.defenseTime = stPrevious.aAlarmTime;
    }
    nRet = CEventConfigure::instance()->set_configure(stInfo);
    if (nRet != 0)
    {
        result(nRet);
        return;
    }

    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::LEAVE_POST;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    if (nRet == 0)
    {
        /* 重新读取总览状态，只更新离岗字段，并再次检查资源。 */
        nRet = check_analytics_resource(::Event::Type_E::LEAVE_POST, stInfo.bEnable);
    }
    if (nRet != 0)
    {
        const int nConfigRestore = CEventConfigure::instance()->set_configure(stPrevious);
        const int nScheduleRestore = CEventConfigure::instance()->set_configure(stPreviousSchedule);
        dlog_error("离岗配置同步失败: ret=%d, restore_config=%d, restore_schedule=%d",
                   nRet, nConfigRestore, nScheduleRestore);
    }
    CEventManage::instance()->update_event_schedule();

    if (nRet == OK)
    {
        /* 操作日志-远程配置离岗识别 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_LEAVE_POST);
    }
    result(nRet);
}

void Task::Event::GetIllegalLaneChangeInfo::handle()
{
    Alarm::IllegalLaneChangeDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetIllegalLaneChangeInfo::handle()
{
    Alarm::IllegalLaneChangeDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    for (auto &rule : stInfo.aRule)
    {
        /* 坐标有效性判断 */
        if (!rule.stStartPos.IsValid())
        {
            dlog_error("设置违规变道侦测参数的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }

    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    int nRet = save_scene_event_config(::Event::Type_E::ILLEGAL_LANE_CHANGE, stInfo);
    if (nRet == OK)
    {
        /* 操作日志-远程配置违规变道识别 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_ILLEGAL_LANE_CHANGE);
    }
    result(nRet);

}

void Task::Event::GetReverseDirectionInfo::handle()
{
    Alarm::DrivingAgainstTrafficDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/*
 * 功能：校验并保存逆行识别配置，仅允许 A 到 B 或 B 到 A 的单向检测。
 * 作者：Codex
 * param [in] 无显式参数，配置数据由成员 m_taskData 提供。
 * param [out] 无显式参数，通过 result 回传处理结果。
 * return：无返回值，非法方向通过 result 返回 ERR_WEB_PARAM。
 */
void Task::Event::SetReverseDirectionInfo::handle()
{
    Alarm::DrivingAgainstTrafficDetection_S stInfo = {};
    Convert::to_struct(m_taskData, stInfo);
    dlog_info("[DIAG-RETROGRADE] 任务解析后IPC配置=%s", Convert::to_string(stInfo).c_str());
    /* 仅限制逆行识别，不改变其他事件使用的公共双向枚举。 */
    for (const auto &stRule : stInfo.aRule)
    {
        if ((stRule.enCrossDirection != Alarm::A_TO_B) && (stRule.enCrossDirection != Alarm::B_TO_A))
        {
            dlog_error("设置逆行侦测方向参数错误，仅支持 A 到 B 或 B 到 A");
            result(ERR_WEB_PARAM);
            return;
        }
    }
    /* 参数有效性判断 */
    for (auto &rule : stInfo.aRule)
    {
        /* 坐标有效性判断 */
        if (!rule.stStartPos.IsValid())
        {
            dlog_error("设置逆行侦测参数的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
        /* 判断每个区域的起始点和终点是否反了，我们规定，左边的点都是起始点,如果横坐标相同，上方的点为起始点 */
        bool bSwap = false;
        if (rule.stStartPos.fX == rule.stEndPos.fX)
        {
            if (rule.stStartPos.fY > rule.stEndPos.fY)
            {
                bSwap = true;
            }
        }
        else if (rule.stStartPos.fX > rule.stEndPos.fX)
        {
            bSwap = true;
        }
        if (bSwap)
        {
            /* 对调点坐标 */
            Common::PosF_S stTmpPos = rule.stStartPos;
            rule.stStartPos = rule.stEndPos;
            rule.stEndPos = stTmpPos;
        }
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    int nRet = save_scene_event_config(::Event::Type_E::REVERSE_DIRECTION, stInfo);

    if (nRet == OK)
    {
        /* 操作日志-远程配置逆行识别 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_REVERSE_DIRECTION);
    }
    result(nRet);
}

void Task::Event::GetNonMotorVehicleIntrusionInfo::handle()
{
    Alarm::NonMotorVehicleIntrusionDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetNonMotorVehicleIntrusionInfo::handle()
{
    Alarm::NonMotorVehicleIntrusionDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 */
        if (rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置非机动车闯入信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置非机动车闯入的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    int nRet = save_scene_event_config(::Event::Type_E::NON_MOTOR_VEHICLE_INTRUSION, stInfo);

    if (nRet == OK)
    {
        /* 操作日志-远程配置非机动车闯入识别 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_NON_MOTOR_INTRUSION);
    }
    result(nRet);
}

void Task::Event::GetEmergencyLaneOccupancyInfo::handle()
{
    Alarm::EmergencyLaneOccupancyDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetEmergencyLaneOccupancyInfo::handle()
{
    Alarm::EmergencyLaneOccupancyDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 */
        if (rule.nTimeThreshold < 0 || rule.nTimeThreshold > 100 || rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置应急车道占用信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置应急车道占用侦测信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    int nRet = save_scene_event_config(::Event::Type_E::EMERGENCY_LANE_OCCUPANCY, stInfo);

    if (nRet == OK)
    {
        /* 操作日志-远程配置应急车道占用识别 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_EMERGENCY_LANE);
    }
    result(nRet);
}

void Task::Event::GetPedestrianIntrusionInfo::handle()
{
    Alarm::PedestrianIntrusionDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetPedestrianIntrusionInfo::handle()
{
    Alarm::PedestrianIntrusionDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 */
        if (rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置行人闯入信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置行人闯入的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    int nRet = save_scene_event_config(::Event::Type_E::PEDESTRIAN_INTRUSION, stInfo);

    if (nRet == OK)
    {
        /* 操作日志-远程配置行人闯入识别 */
        write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_PEDESTRIAN_INTRUSION);
    }
    result(nRet);
}

// void Task::Event::GetSmokeFireInfo::handle()
// {
//     Alarm::SmokeFireDetection_S stInfo;
//     CEventConfigure::instance()->get_configure(stInfo);
//     result(Convert::to_string(stInfo));
// }

// void Task::Event::SetSmokeFireInfo::handle()
// {
//     Alarm::SmokeFireDetection_S stInfo;
//     Convert::to_struct(m_taskData, stInfo);
   
//     /* 参数有效性判断 */
//     if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
//     {
//         dlog_error("设置烟火识别信息参数错误");
//         result(ERR_WEB_PARAM);
//         return;
//     }

//     /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
//     result(save_scene_event_config(::Event::Type_E::SMOKE_FIRE, stInfo));
// }

void Task::Event::GetRoadPondingInfo::handle()
{
    Alarm::RoadPondingDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetRoadPondingInfo::handle()
{
    Alarm::RoadPondingDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置道路积水检测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }

    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::ROAD_PONDING, stInfo));
}

void Task::Event::GetManholeCoverAbnormalInfo::handle()
{
    Alarm::ManholeCoverAbnormalDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetManholeCoverAbnormalInfo::handle()
{
    Alarm::ManholeCoverAbnormalDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置井盖异常检测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::MANHOLE_COVER_ABNORMAL, stInfo));
}

void Task::Event::GetSleepOnDutyInfo::handle()
{
    Alarm::SleepOnDutyDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetSleepOnDutyInfo::handle()
{
     Alarm::SleepOnDutyDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置睡岗识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::SLEEP_ON_DUTY, stInfo));
}

void Task::Event::GetElectricVehicleInElevatorInfo::handle()
{
    Alarm::ElectricScooterDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetElectricVehicleInElevatorInfo::handle()
{
    Alarm::ElectricScooterDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置电瓶车识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::ELECTRIC_VEHICLE_IN_ELEVATOR, stInfo));
}

void Task::Event::GetPersonFallDownInfo::handle()
{
    Alarm::PersonFallDownDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetPersonFallDownInfo::handle()
{
    Alarm::PersonFallDownDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置人员倒地识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::PERSON_FALL_DOWN, stInfo));
}

void Task::Event::GetConstructionOccupyRoadInfo::handle()
{
    Alarm::ConstructionEncroachmentRoadDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetConstructionOccupyRoadInfo::handle()
{
    Alarm::ConstructionEncroachmentRoadDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置施工占道识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::CONSTRUCTION_OCCUPY_ROAD, stInfo));
}

void Task::Event::GetCongestionInfo::handle()
{
    Alarm::CongestionDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetCongestionInfo::handle()
{
    Alarm::CongestionDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置拥堵识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }

    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::CONGESTION, stInfo));
}

void Task::Event::GetQueueCrowdingInfo::handle()
{
    Alarm::QueueCrowdingDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetQueueCrowdingInfo::handle()
{
    Alarm::QueueCrowdingDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 规则数量最多4条，占比[1,100] */
    if (stInfo.aRule.empty() || stInfo.aRule.size() > QUEUE_CROWDING_REGION_MAX)
    {
        dlog_error("设置排队拥堵检测规则数量错误: count[%zu]", stInfo.aRule.size());
        result(ERR_WEB_PARAM);
        return;
    }
    for (const Alarm::QueueCrowdingRule_S &rule : stInfo.aRule)
    {
        if (rule.nObjectOccup < 1 || rule.nObjectOccup > 100)
        {
            dlog_error("设置排队拥堵检测信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
    }
    /* 坐标有效性判断 */
    for (const Alarm::QueueCrowdingRule_S &rule : stInfo.aRule)
    {
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置排队拥堵检测信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }

    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::QUEUE_CROWDING, stInfo));
}

void Task::Event::GetLicensePlateRecognitionInfo::handle()
{
    Alarm::LicensePlateCognitionDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetLicensePlateRecognitionInfo::handle()
{   
    Alarm::LicensePlateCognitionDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置车牌识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }

    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::PLATE_NUMBER, stInfo));
}

void Task::Event::GetHighAltitudeSeatbeltInfo::handle()
{
    Alarm::HighAltitudeSeatbeltDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetHighAltitudeSeatbeltInfo::handle()
{
     Alarm::HighAltitudeSeatbeltDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置高空安全带检测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::HIGH_ALTITUDE_SEATBELT, stInfo));
}

void Task::Event::GetSafetyHelmetInfo::handle()
{
     Alarm::SafetyHelmetDection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetSafetyHelmetInfo::handle()
{
    Alarm::SafetyHelmetDection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置安全帽检测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::SAFETY_HELMET, stInfo));
}

void Task::Event::GetPersonFallInfo::handle()
{
    Alarm::TripDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetPersonFallInfo::handle()
{
    Alarm::TripDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置摔倒识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::PERSON_TRIP, stInfo));
}

void Task::Event::GetPhoneUsageInfo::handle()
{
    Alarm::PhoneUsageDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetPhoneUsageInfo::handle()
{
    Alarm::PhoneUsageDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置玩手机识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::PHONE_USAGE, stInfo));
}

void Task::Event::GetSmokingInfo::handle()
{
    Alarm::SmokingDection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetSmokingInfo::handle()
{
    Alarm::SmokingDection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置抽烟识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::SMOKING, stInfo));
}

void Task::Event::GetOpenFlameInfo::handle()
{
    Alarm::OpenFlameDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetOpenFlameInfo::handle()
{
    Alarm::OpenFlameDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置明火识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::OPEN_FLAME, stInfo));
}

void Task::Event::GetBareSoilInfo::handle()
{
     Alarm::BareSoiletDection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetBareSoilInfo::handle()
{
    Alarm::BareSoiletDection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置黄土裸露检测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::BARE_SOIL, stInfo));
}

void Task::Event::GetHoleProtectionBarInfo::handle()
{
    Alarm::HoleProtectionBarDection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetHoleProtectionBarInfo::handle()
{
    Alarm::HoleProtectionBarDection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置洞口防护栏检测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::HOLE_PROTECTION_BAR, stInfo));
}

void Task::Event::GetReflectiveClothingInfo::handle()
{
     Alarm::ReflectiveClothingDection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetReflectiveClothingInfo::handle()
{
    Alarm::ReflectiveClothingDection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置反光衣检测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::REFLECTIVE_CLOTHING, stInfo));
}
#endif /* CAP_TV3881TJY_EVENT_ALGO：事件算法命令处理实现 结束 */
#endif

#if (defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT) && (!defined(CAP_TV3881TJY_EVENT_ALGO) || CAP_TV3881TJY_EVENT_ALGO)
void Task::Event::GetSmokeFireInfo::handle()
{
    Alarm::SmokeFireDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetSmokeFireInfo::handle()
{
    Alarm::SmokeFireDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置烟火识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }

    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::SMOKE_FIRE, stInfo));
}
#endif

#if (defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT) && (!defined(CAP_TV3881TJY_EVENT_ALGO) || CAP_TV3881TJY_EVENT_ALGO)
void Task::Event::GetGarbageExposureInfo::handle()
{
    Alarm::GarbageExposureDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetGarbageExposureInfo::handle()
{
     Alarm::GarbageExposureDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置垃圾暴露检测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }

    /* 归一化：Region_S 默认构造为 nPointNum=4 且 aPoint 为空，属不一致状态。
       无区域绘制能力的网页保存时不下发 Region，会落在此状态，导致下方守卫误判为「已配置区域」。
       此处统一归一化为空区域语义（nPointNum=0）。 */
    if (stInfo.stRule.stRegion.aPoint.empty())
    {
        stInfo.stRule.stRegion.nPointNum = 0;
    }

    /* 区域校验：未配置允许空区域，配置了则点数与坐标必须合法，防止 Web/action_code 绕过 SDK。 */
    if (stInfo.stRule.stRegion.nPointNum != 0)
    {
        if (stInfo.stRule.stRegion.nPointNum < 3 ||
            static_cast<size_t>(stInfo.stRule.stRegion.nPointNum) != stInfo.stRule.stRegion.aPoint.size())
        {
            dlog_error("设置垃圾暴露检测区域点数非法: pointNum[%u]", stInfo.stRule.stRegion.nPointNum);
            result(ERR_WEB_PARAM);
            return;
        }
        for (const auto &stPoint : stInfo.stRule.stRegion.aPoint)
        {
            if (!std::isfinite(stPoint.fX) || !std::isfinite(stPoint.fY) || !stPoint.IsValid())
            {
                dlog_error("设置垃圾暴露检测区域坐标非法");
                result(ERR_WEB_REGION);
                return;
            }
        }
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::GARBAGE_EXPOSURE, stInfo));
}


void Task::Event::GetGarbageOverflowInfo::handle()
{
    Alarm::GarbageOverflowDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetGarbageOverflowInfo::handle()
{
    Alarm::GarbageOverflowDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
   dlog_debug("垃圾满溢灵敏度[%d]",stInfo.stRule.nSensitivity);
    /* 参数有效性判断 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置垃圾满溢检测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
        
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::GARBAGE_OVERFLOW, stInfo));
}
/* 事件推送命令与事件链路保持一致（见 event_linkage_action_direct.cpp:41-42） */
constexpr const char *GARBAGE_SNAPSHOT_ALARM_COMMAND = "NET_TV_EVENT_ALARM";
constexpr const char *GARBAGE_SNAPSHOT_IMAGE_UPLOAD_COMMAND = "NET_TV_EVENT_IMAGE_UPLOAD";

#if CAP_AI_GARBAGE_DETECT
/**
 * @brief 垃圾站手动抓图并送垃圾识别：报警与图片上传结果均按事件方式推送平台。
 * @author ITC
 * @return 无。识别结果与上传结果经 MQTT /event 主题推送，任务响应仅回执。
 */
void Task::Event::GarbageStationSnapshotDetect::handle()
{
    const long long llBeginMs = TimeUtils_NS::get_currentTimestampMs();
    dlog_info("垃圾站抓图识别-业务层: 收到抓图识别命令，下发数据[%s]", m_taskData.c_str());

    std::string strAlgoResult;
    const int nSendRet = CEventManage::instance()->send_algo_controlData(
        AC_GARBAGE_STATION_SNAPSHOT_DETECT, m_taskData.c_str(), &strAlgoResult);
    if (nSendRet != 0)
    {
        dlog_error("垃圾站抓图识别-业务层: 下发 AI 层失败，返回码[%d]", nSendRet);
    }
    dlog_info("垃圾站抓图识别-业务层: AI 层返回，下发码[%d] 耗时[%lld]ms 结果[%s]", nSendRet,
              TimeUtils_NS::get_currentTimestampMs() - llBeginMs, strAlgoResult.c_str());

    Json::Object *pAlgoJson = Json::init(strAlgoResult);
    if (!pAlgoJson)
    {
        dlog_error("垃圾站抓图识别-业务层: 解析 AI 层结果失败，原始内容[%s]", strAlgoResult.c_str());
        result("{\"Result\":-1}");
        return;
    }

    /* 取出识别与时间信息，后续两条推送共用同一时间戳。 */
    std::string strImagePath;
    std::string strTimestamp;
    std::string strDate;
    std::string strTime;
    std::string strStartTime;
    std::string strEndTime;
    int nEventType = static_cast<int>(::Event::Type_E::GARBAGE_STATION_SNAPSHOT);
    int nGarbageOverflow = 0;
    int nGarbageExposure = 0;
    Json::get(pAlgoJson, "ImagePath", strImagePath);
    Json::get(pAlgoJson, "EventType", nEventType);
    Json::get(pAlgoJson, "GarbageOverflow", nGarbageOverflow);
    Json::get(pAlgoJson, "GarbageExposure", nGarbageExposure);
    Json::get(pAlgoJson, "Timestamp", strTimestamp);
    Json::get(pAlgoJson, "Date", strDate);
    Json::get(pAlgoJson, "Time", strTime);
    Json::get(pAlgoJson, "StartTime", strStartTime);
    Json::get(pAlgoJson, "EndTime", strEndTime);
    Json::deinit(pAlgoJson);

    const ::Event::Type_E enEventType = static_cast<::Event::Type_E>(nEventType);
    const std::string strEventName = EventLinkageDict::get_event_name(enEventType);
    /* 抓拍送垃圾侦测的结果：满溢或暴露任一命中即为 1，两者均未命中为 0。 */
    const int nGarbageDetected = (nGarbageOverflow != 0 || nGarbageExposure != 0) ? 1 : 0;
    const int nChannel = 0;
    const int nEventStatus = 1;
    /* 报警 RequestId 规则与事件链路一致：event-<EventType>-<Channel>-<Timestamp> */
    const std::string strAlarmRequestId = "event-" + std::to_string(nEventType) + "-" +
                                          std::to_string(nChannel) + "-" + strTimestamp;

    /* 第一条：报警消息，字段与正常垃圾事件上报平台的格式一致。 */
    Json::Object *pAlarmJson = Json::init();
    if (pAlarmJson)
    {
        Json::add(pAlarmJson, "EventType", nEventType);
        Json::add(pAlarmJson, "EventName", strEventName);
        Json::add(pAlarmJson, "EventStatus", nEventStatus);
        Json::add(pAlarmJson, "Channel", nChannel);
        Json::add(pAlarmJson, "Timestamp", strTimestamp);
        Json::add(pAlarmJson, "Date", strDate);
        Json::add(pAlarmJson, "Time", strTime);
        Json::add(pAlarmJson, "StartTime", strStartTime);
        Json::add(pAlarmJson, "EndTime", strEndTime);

        const std::string strAlarmData = Json::to_string(pAlarmJson);
        Json::deinit(pAlarmJson);
        const int nAlarmRet =
            CPlatformManager::instance()->publish_event(GARBAGE_SNAPSHOT_ALARM_COMMAND, strAlarmData, strAlarmRequestId);
        dlog_info("垃圾站抓图识别-业务层: 报警消息推送完成，RequestId[%s] 返回码[%d] 载荷[%s]",
                  strAlarmRequestId.c_str(), nAlarmRet, strAlarmData.c_str());
    }

    /* 第二条：图片上传结果，成功或失败都推送。 */
    CPlatformManager::EventImageUploadResponse stResponse;
    bool bUploadOk = false;
    if (!strImagePath.empty())
    {
        long long llEventTimestampMs = std::atoll(strTimestamp.c_str());
        if (llEventTimestampMs <= 0)
        {
            llEventTimestampMs = TimeUtils_NS::get_currentTimestampMs();
        }

        /* 字段构造与正常事件图片上报保持一致（见 event_linkage_action_direct.cpp:423-429）。 */
        CPlatformManager::EventImageUploadRequest stRequest;
        stRequest.event_type = nEventType;
        stRequest.event_name = strEventName;
        stRequest.channel = nChannel;
        stRequest.timestamp = llEventTimestampMs;
        stRequest.image_path = strImagePath;
        /* 手动抓拍无关联报警事件，RequestId 留空；设备 SN 与文件名由上传接口自动兜底生成。 */

        dlog_info("垃圾站抓图识别-业务层: 开始上传图片至平台，事件类型[%d] 事件名[%s] 时间戳[%lld] 路径[%s]",
                  nEventType, strEventName.c_str(), llEventTimestampMs, strImagePath.c_str());
        bUploadOk = CPlatformManager::instance()->upload_event_image(stRequest, stResponse);
        if (bUploadOk)
        {
            dlog_info("垃圾站抓图识别-业务层: 图片上传成功，状态码[%d] 平台文件名[%s] 图片地址[%s]",
                      stResponse.status_code, stResponse.file_name.c_str(), stResponse.image_url.c_str());
        }
        else
        {
            dlog_error("垃圾站抓图识别-业务层: 图片上传平台失败，状态码[%d] 说明[%s]", stResponse.status_code,
                       stResponse.message.c_str());
        }
    }
    else
    {
        dlog_warn("垃圾站抓图识别-业务层: 结果中无图片路径，跳过上传");
    }

    Json::Object *pUploadJson = Json::init();
    if (pUploadJson)
    {
        Json::add(pUploadJson, "EventType", nEventType);
        Json::add(pUploadJson, "EventName", strEventName);
        Json::add(pUploadJson, "EventStatus", nEventStatus);
        Json::add(pUploadJson, "Channel", nChannel);
        Json::add(pUploadJson, "Timestamp", strTimestamp);
        Json::add(pUploadJson, "AlarmRequestId", strAlarmRequestId);
        Json::add(pUploadJson, "UploadStatus", bUploadOk ? 1 : 0);
        Json::add(pUploadJson, "Date", strDate);
        Json::add(pUploadJson, "Time", strTime);
        Json::add(pUploadJson, "StartTime", strStartTime);
        Json::add(pUploadJson, "EndTime", strEndTime);
        Json::add(pUploadJson, "ImagePath", stResponse.image_path.empty() ? strImagePath : stResponse.image_path);
        if (!stResponse.file_name.empty())
        {
            Json::add(pUploadJson, "FileName", stResponse.file_name);
        }
        Json::add(pUploadJson, "StatusCode", stResponse.status_code);
        Json::add(pUploadJson, "Message", stResponse.message);

        const std::string strUploadData = Json::to_string(pUploadJson);
        Json::deinit(pUploadJson);
        /* RequestId 追加 -image，既能区分报警消息，又能通过 AlarmRequestId 回查原报警。 */
        const std::string strUploadRequestId = strAlarmRequestId + "-image";
        const int nUploadRet = CPlatformManager::instance()->publish_event(
            GARBAGE_SNAPSHOT_IMAGE_UPLOAD_COMMAND, strUploadData, strUploadRequestId);
        dlog_info("垃圾站抓图识别-业务层: 上传结果推送完成，RequestId[%s] 返回码[%d] 载荷[%s]",
                  strUploadRequestId.c_str(), nUploadRet, strUploadData.c_str());
    }

    dlog_info("垃圾站抓图识别-业务层: 处理结束，端到端耗时[%lld]ms 报警RequestId[%s]",
              TimeUtils_NS::get_currentTimestampMs() - llBeginMs, strAlarmRequestId.c_str());

    /* 任务响应回填事件信息与设备序列号，便于平台直接拼接使用。 */
    Json::Object *pRespJson = Json::init();
    if (pRespJson)
    {
        Json::add(pRespJson, "Result", 0);
        /* 抓拍送垃圾侦测的结果：满溢或暴露任一识别到即为 1，均未识别到为 0 */
        Json::add(pRespJson, "GarbageDetected", nGarbageDetected);
        /* 垃圾侦测结果：1 表示识别到，0 表示未识别到 */
        Json::add(pRespJson, "GarbageOverflow", nGarbageOverflow);
        Json::add(pRespJson, "GarbageExposure", nGarbageExposure);
        Json::add(pRespJson, "EventType", nEventType);
        Json::add(pRespJson, "EventName", strEventName);
        Json::add(pRespJson, "EventStatus", nEventStatus);
        Json::add(pRespJson, "Channel", nChannel);
        Json::add(pRespJson, "Timestamp", strTimestamp);
        Json::add(pRespJson, "Date", strDate);
        Json::add(pRespJson, "Time", strTime);
        Json::add(pRespJson, "StartTime", strStartTime);
        Json::add(pRespJson, "EndTime", strEndTime);
        Json::add(pRespJson, "device_sn", CPlatformManager::instance()->get_device_sn());

        const std::string strResp = Json::to_string(pRespJson);
        Json::deinit(pRespJson);
        result(strResp);
    }
    else
    {
        result("{\"Result\":0}");
    }
}
#endif
#endif

#if CAP_AI_SMOKE_FIRE_DETECT
/* 事件推送命令与事件链路保持一致（见 event_linkage_action_direct.cpp:41-42） */
constexpr const char *SMOKE_FIRE_SNAPSHOT_ALARM_COMMAND = "NET_TV_EVENT_ALARM";
constexpr const char *SMOKE_FIRE_SNAPSHOT_IMAGE_UPLOAD_COMMAND = "NET_TV_EVENT_IMAGE_UPLOAD";

/**
 * @brief 平台手动抓图并送烟火识别：报警与图片上传结果均按事件方式推送平台。
 * @author ITC
 * @return 无。识别结果与上传结果经 MQTT /event 主题推送，任务响应回执并回填事件信息。
 */
void Task::Event::SmokeFireSnapshotDetect::handle()
{
    const long long llBeginMs = TimeUtils_NS::get_currentTimestampMs();
    dlog_info("烟火抓图识别-业务层: 收到抓图识别命令，下发数据[%s]", m_taskData.c_str());

    std::string strAlgoResult;
    const int nSendRet = CEventManage::instance()->send_algo_controlData(
        AC_SMOKE_FIRE_SNAPSHOT_DETECT, m_taskData.c_str(), &strAlgoResult);
    if (nSendRet != 0)
    {
        dlog_error("烟火抓图识别-业务层: 下发 AI 层失败，返回码[%d]", nSendRet);
    }
    dlog_info("烟火抓图识别-业务层: AI 层返回，下发码[%d] 耗时[%lld]ms 结果[%s]", nSendRet,
              TimeUtils_NS::get_currentTimestampMs() - llBeginMs, strAlgoResult.c_str());

    Json::Object *pAlgoJson = Json::init(strAlgoResult);
    if (!pAlgoJson)
    {
        dlog_error("烟火抓图识别-业务层: 解析 AI 层结果失败，原始内容[%s]", strAlgoResult.c_str());
        result("{\"Result\":-1}");
        return;
    }

    /* 取出识别与时间信息，后续两条推送共用同一时间戳。 */
    std::string strImagePath;
    std::string strTimestamp;
    std::string strDate;
    std::string strTime;
    std::string strStartTime;
    std::string strEndTime;
    int nEventType = static_cast<int>(::Event::Type_E::SMOKE_FIRE);
    int nSmokeDetected = 0;
    int nFireDetected = 0;
    Json::get(pAlgoJson, "ImagePath", strImagePath);
    Json::get(pAlgoJson, "EventType", nEventType);
    Json::get(pAlgoJson, "SmokeDetected", nSmokeDetected);
    Json::get(pAlgoJson, "FireDetected", nFireDetected);
    Json::get(pAlgoJson, "Timestamp", strTimestamp);
    Json::get(pAlgoJson, "Date", strDate);
    Json::get(pAlgoJson, "Time", strTime);
    Json::get(pAlgoJson, "StartTime", strStartTime);
    Json::get(pAlgoJson, "EndTime", strEndTime);
    Json::deinit(pAlgoJson);

    const ::Event::Type_E enEventType = static_cast<::Event::Type_E>(nEventType);
    const std::string strEventName = EventLinkageDict::get_event_name(enEventType);
    /* 抓拍送烟火侦测的结果：烟雾或火焰任一识别到即为 1，两者均未识别到为 0。 */
    const int nSmokeFireDetected = (nSmokeDetected != 0 || nFireDetected != 0) ? 1 : 0;
    const int nChannel = 0;
    const int nEventStatus = 1;
    /* 报警 RequestId 规则与事件链路一致：event-<EventType>-<Channel>-<Timestamp> */
    const std::string strAlarmRequestId = "event-" + std::to_string(nEventType) + "-" +
                                          std::to_string(nChannel) + "-" + strTimestamp;

    /* 第一条：报警消息，字段与正常烟火事件上报平台的格式一致。 */
    Json::Object *pAlarmJson = Json::init();
    if (pAlarmJson)
    {
        Json::add(pAlarmJson, "EventType", nEventType);
        Json::add(pAlarmJson, "EventName", strEventName);
        Json::add(pAlarmJson, "EventStatus", nEventStatus);
        Json::add(pAlarmJson, "Channel", nChannel);
        Json::add(pAlarmJson, "Timestamp", strTimestamp);
        Json::add(pAlarmJson, "Date", strDate);
        Json::add(pAlarmJson, "Time", strTime);
        Json::add(pAlarmJson, "StartTime", strStartTime);
        Json::add(pAlarmJson, "EndTime", strEndTime);

        const std::string strAlarmData = Json::to_string(pAlarmJson);
        Json::deinit(pAlarmJson);
        const int nAlarmRet = CPlatformManager::instance()->publish_event(SMOKE_FIRE_SNAPSHOT_ALARM_COMMAND, strAlarmData,
                                                                         strAlarmRequestId);
        dlog_info("烟火抓图识别-业务层: 报警消息推送完成，RequestId[%s] 返回码[%d] 载荷[%s]",
                  strAlarmRequestId.c_str(), nAlarmRet, strAlarmData.c_str());
    }

    /* 第二条：图片上传结果，成功或失败都推送。 */
    CPlatformManager::EventImageUploadResponse stResponse;
    bool bUploadOk = false;
    if (!strImagePath.empty())
    {
        long long llEventTimestampMs = std::atoll(strTimestamp.c_str());
        if (llEventTimestampMs <= 0)
        {
            llEventTimestampMs = TimeUtils_NS::get_currentTimestampMs();
        }

        /* 字段构造与正常事件图片上报保持一致（见 event_linkage_action_direct.cpp:423-429）。 */
        CPlatformManager::EventImageUploadRequest stRequest;
        stRequest.event_type = nEventType;
        stRequest.event_name = strEventName;
        stRequest.channel = nChannel;
        stRequest.timestamp = llEventTimestampMs;
        stRequest.image_path = strImagePath;
        /* 手动抓拍无关联报警事件，RequestId 留空；设备 SN 与文件名由上传接口自动兜底生成。 */

        dlog_info("烟火抓图识别-业务层: 开始上传图片至平台，事件类型[%d] 事件名[%s] 时间戳[%lld] 路径[%s]",
                  nEventType, strEventName.c_str(), llEventTimestampMs, strImagePath.c_str());
        bUploadOk = CPlatformManager::instance()->upload_event_image(stRequest, stResponse);
        if (bUploadOk)
        {
            dlog_info("烟火抓图识别-业务层: 图片上传成功，状态码[%d] 平台文件名[%s] 图片地址[%s]",
                      stResponse.status_code, stResponse.file_name.c_str(), stResponse.image_url.c_str());
        }
        else
        {
            dlog_error("烟火抓图识别-业务层: 图片上传平台失败，状态码[%d] 说明[%s]", stResponse.status_code,
                       stResponse.message.c_str());
        }
    }
    else
    {
        dlog_warn("烟火抓图识别-业务层: 结果中无图片路径，跳过上传");
    }

    Json::Object *pUploadJson = Json::init();
    if (pUploadJson)
    {
        Json::add(pUploadJson, "EventType", nEventType);
        Json::add(pUploadJson, "EventName", strEventName);
        Json::add(pUploadJson, "EventStatus", nEventStatus);
        Json::add(pUploadJson, "Channel", nChannel);
        Json::add(pUploadJson, "Timestamp", strTimestamp);
        Json::add(pUploadJson, "AlarmRequestId", strAlarmRequestId);
        Json::add(pUploadJson, "UploadStatus", bUploadOk ? 1 : 0);
        Json::add(pUploadJson, "Date", strDate);
        Json::add(pUploadJson, "Time", strTime);
        Json::add(pUploadJson, "StartTime", strStartTime);
        Json::add(pUploadJson, "EndTime", strEndTime);
        Json::add(pUploadJson, "ImagePath", stResponse.image_path.empty() ? strImagePath : stResponse.image_path);
        if (!stResponse.file_name.empty())
        {
            Json::add(pUploadJson, "FileName", stResponse.file_name);
        }
        Json::add(pUploadJson, "StatusCode", stResponse.status_code);
        Json::add(pUploadJson, "Message", stResponse.message);

        const std::string strUploadData = Json::to_string(pUploadJson);
        Json::deinit(pUploadJson);
        /* RequestId 追加 -image，既能区分报警消息，又能通过 AlarmRequestId 回查原报警。 */
        const std::string strUploadRequestId = strAlarmRequestId + "-image";
        const int nUploadRet = CPlatformManager::instance()->publish_event(
            SMOKE_FIRE_SNAPSHOT_IMAGE_UPLOAD_COMMAND, strUploadData, strUploadRequestId);
        dlog_info("烟火抓图识别-业务层: 上传结果推送完成，RequestId[%s] 返回码[%d] 载荷[%s]",
                  strUploadRequestId.c_str(), nUploadRet, strUploadData.c_str());
    }

    dlog_info("烟火抓图识别-业务层: 处理结束，端到端耗时[%lld]ms 报警RequestId[%s]",
              TimeUtils_NS::get_currentTimestampMs() - llBeginMs, strAlarmRequestId.c_str());

    /* 任务响应回填事件信息与设备序列号，便于平台直接拼接使用。 */
    Json::Object *pRespJson = Json::init();
    if (pRespJson)
    {
        Json::add(pRespJson, "Result", 0);
        /* 抓拍送烟火侦测的结果：烟雾或火焰任一识别到即为 1，均未识别到为 0 */
        Json::add(pRespJson, "SmokeFireDetected", nSmokeFireDetected);
        /* 细分结果：1 表示识别到，0 表示未识别到 */
        Json::add(pRespJson, "SmokeDetected", nSmokeDetected);
        Json::add(pRespJson, "FireDetected", nFireDetected);
        Json::add(pRespJson, "EventType", nEventType);
        Json::add(pRespJson, "EventName", strEventName);
        Json::add(pRespJson, "EventStatus", nEventStatus);
        Json::add(pRespJson, "Channel", nChannel);
        Json::add(pRespJson, "Timestamp", strTimestamp);
        Json::add(pRespJson, "Date", strDate);
        Json::add(pRespJson, "Time", strTime);
        Json::add(pRespJson, "StartTime", strStartTime);
        Json::add(pRespJson, "EndTime", strEndTime);
        Json::add(pRespJson, "device_sn", CPlatformManager::instance()->get_device_sn());

        const std::string strResp = Json::to_string(pRespJson);
        Json::deinit(pRespJson);
        result(strResp);
    }
    else
    {
        result("{\"Result\":0}");
    }
}
#endif

#if CAP_AI_PEOPLE_STATISTICS
/* 获取人流统计信息 */
void Task::Event::GetPeopleFlowStatisticsInfo::handle()
{
    Alarm::PeopleFlowStatistics_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置人流统计信息 */
void Task::Event::SetPeopleFlowStatisticsInfo::handle()
{
    Alarm::PeopleFlowStatistics_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    if (stInfo.nSensitivity < 1 || stInfo.nSensitivity > 100 || stInfo.nReportInterval == 0)
    {
        dlog_error("设置人流统计信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }

    if (!stInfo.stRuleLine.stStartPos.IsValid() || !stInfo.stRuleLine.stEndPos.IsValid())
    {
        dlog_error("设置人流统计信息的规则线绘制异常");
        result(ERR_WEB_REGION);
        return;
    }

    if (!stInfo.stDetectRegion.IsValid())
    {
        dlog_error("设置人流统计信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }

    if (!check_population_alarm_thresholds(stInfo.stStayAlarm))
    {
        dlog_error("设置人流统计信息告警阈值错误");
        result(ERR_WEB_PARAM);
        return;
    }

    int ret = check_analytics_resource(::Event::Type::PEOPLE_FLOW_STATISTICS, stInfo.bEnable);
    if (ret != 0)
    {
        result(ret);
        return;
    }

    CEventConfigure::instance()->set_configure(stInfo);

    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::PEOPLE_FLOW_STATISTICS;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();
    result(nRet);
}

/* 立即清零人流统计结果 */
void Task::Event::ClearPeopleFlowStatisticsResult::handle()
{
    int nRet = CEventManage::instance()->send_algo_controlData(AC_CLEAR_PEOPLE_FLOW_STATISTICS_RESULT);
    result(nRet);
}

/* 获取人员密度检测信息 */
void Task::Event::GetPeopleDensityDetectionInfo::handle()
{
    Alarm::PeopleDensityDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置人员密度检测信息 */
void Task::Event::SetPeopleDensityDetectionInfo::handle()
{
    Alarm::PeopleDensityDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    if (stInfo.nSensitivity < 1 || stInfo.nSensitivity > 100 || stInfo.nReportInterval == 0)
    {
        dlog_error("设置人员密度检测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }

    if (!stInfo.stDetectRegion.IsValid())
    {
        dlog_error("设置人员密度检测信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }

    if (!check_population_alarm_thresholds(stInfo.stDensityAlarm))
    {
        dlog_error("设置人员密度检测信息告警阈值错误");
        result(ERR_WEB_PARAM);
        return;
    }

    int ret = check_analytics_resource(::Event::Type::PEOPLE_DENSITY_DETECTION, stInfo.bEnable);
    if (ret != 0)
    {
        result(ret);
        return;
    }

    CEventConfigure::instance()->set_configure(stInfo);

    Alarm::EventSchedule_S stEventSchedule;
    stEventSchedule.enEventType = ::Event::Type_E::PEOPLE_DENSITY_DETECTION;
    stEventSchedule.bStatus = stInfo.bEnable;
    stEventSchedule.defenseTime = stInfo.aAlarmTime;
    int nRet = CEventConfigure::instance()->set_configure(stEventSchedule);
    CEventManage::instance()->update_event_schedule();
    result(nRet);
}
#endif

#if CAP_SCENE_INDUSTRIAL_PARK_EXHIBITION
void Task::Event::GetSopStepInfo::handle()
{
    Alarm::SopStepDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetSopStepInfo::handle()
{
    Alarm::SopStepDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_switch_only_event_config(::Event::Type_E::SOP_STEP, stInfo));
}

void Task::Event::GetScaleReadingInfo::handle()
{
    Alarm::ScaleReadingDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetScaleReadingInfo::handle()
{
    Alarm::ScaleReadingDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_switch_only_event_config(::Event::Type_E::SCALE_READING, stInfo));
}

void Task::Event::GetSurfaceDefectInfo::handle()
{
    Alarm::SurfaceDefectDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetSurfaceDefectInfo::handle()
{
    Alarm::SurfaceDefectDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_switch_only_event_config(::Event::Type_E::SURFACE_DEFECT, stInfo));
}

void Task::Event::GetInstrumentDisplayInfo::handle()
{
    Alarm::InstrumentDisplayDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetInstrumentDisplayInfo::handle()
{
    Alarm::InstrumentDisplayDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_switch_only_event_config(::Event::Type_E::INSTRUMENT_DISPLAY, stInfo));
}

void Task::Event::GetPackageZoneInfo::handle()
{
    Alarm::PackageZoneDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetPackageZoneInfo::handle()
{
    Alarm::PackageZoneDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_switch_only_event_config(::Event::Type_E::PACKAGE_ZONE, stInfo));
}

void Task::Event::GetPetLeashInfo::handle()
{
    Alarm::PetLeashDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetPetLeashInfo::handle()
{
    Alarm::PetLeashDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_switch_only_event_config(::Event::Type_E::PET_LEASH, stInfo));
}

void Task::Event::PushSopStepInfo::handle()
{

}

void Task::Event::PushSopDetectInfo::handle()
{

}
#endif

#if CAP_SCENE_SMART_WAREHOUSING
void Task::Event::GetWorkUniformInfo::handle()
{
    Alarm::WorkUniformDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetWorkUniformInfo::handle()
{
    Alarm::WorkUniformDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_switch_only_event_config(::Event::Type_E::WORK_UNIFORM, stInfo));
}

void Task::Event::GetStorageSlotGoodsInfo::handle()
{
    Alarm::StorageSlotGoodsDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetStorageSlotGoodsInfo::handle()
{
    Alarm::StorageSlotGoodsDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_switch_only_event_config(::Event::Type_E::STORAGE_SLOT_GOODS, stInfo));
}

void Task::Event::GetEmptyPalletInfo::handle()
{
    Alarm::EmptyPalletDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetEmptyPalletInfo::handle()
{
    Alarm::EmptyPalletDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_switch_only_event_config(::Event::Type_E::EMPTY_PALLET, stInfo));
}
#endif

#if CAP_SCENE_SMART_RETAIL
/* 客流热力统计 */
void Task::Event::GetFlowHeatStatisticsInfo::handle()
{
    Alarm::FlowHeatStatisticsDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetFlowHeatStatisticsInfo::handle()
{
    Alarm::FlowHeatStatisticsDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_scene_event_config(::Event::Type_E::FLOW_HEAT_STATISTICS, stInfo));
}

/* 吧台卫生情况检查 */
void Task::Event::GetBarCounterHygieneInfo::handle()
{
    Alarm::BarCounterHygieneDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetBarCounterHygieneInfo::handle()
{
    Alarm::BarCounterHygieneDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_scene_event_config(::Event::Type_E::BAR_COUNTER_HYGIENE, stInfo));
}

/* 人员计数 */
void Task::Event::GetPeopleCountingInfo::handle()
{
    Alarm::PeopleCountingDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetPeopleCountingInfo::handle()
{
    Alarm::PeopleCountingDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_scene_event_config(::Event::Type_E::PEOPLE_COUNTING, stInfo));
}

/* 区域停留识别 */
void Task::Event::GetRegionStayInfo::handle()
{
    Alarm::RegionStayDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetRegionStayInfo::handle()
{
    Alarm::RegionStayDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_scene_event_config(::Event::Type_E::REGION_STAY, stInfo));
}

/* 货架摆放识别（由产业园展厅场景迁入） */
void Task::Event::GetShelfPlacementInfo::handle()
{
    Alarm::ShelfPlacementDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetShelfPlacementInfo::handle()
{
    Alarm::ShelfPlacementDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_switch_only_event_config(::Event::Type_E::SHELF_PLACEMENT, stInfo));
}
#endif

#if CAP_SCENE_INDUSTRIAL_PARK_EXHIBITION || CAP_SCENE_SMART_WAREHOUSING
void Task::Event::GetDamageDetectionInfo::handle()
{
    Alarm::DamageDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Event::SetDamageDetectionInfo::handle()
{
    Alarm::DamageDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    result(save_switch_only_event_config(::Event::Type_E::DAMAGE_DETECT, stInfo));
}
#endif

#if CAP_LOCAL_STORAGE
/* 回放拉流服务的 HTTP 端口，与平台约定一致 */
constexpr int REPLAY_HTTP_PORT = 18888;

/* 回放 m3u8 文件名中的时间戳格式（如 2026-09-27_000000） */
constexpr const char *REPLAY_FILE_TIME_FORMAT = "%Y-%m-%d_%H%M%S";

/* 请求起始时间的格式（如 2026-09-27 00:00:00） */
constexpr const char *REPLAY_REQ_TIME_FORMAT = "%Y-%m-%d %H:%M:%S";

/*
 * 获取回放播放地址：先校验 SD 卡状态，再按请求起始时间定位录像目录，
 * 挑选不晚于起始时间的最后一个 m3u8 分片，拼成本机 HTTP 拉流地址。
 * 地址形如 http://<本机IP>:18888/opt/course/record/20260927/2026-09-27_000000.m3u8
 */
void Task::Event::GetReplayMediaInfo::handle()
{
    /* 解析入参：通道号与起止时间 */
    Replay::Stream::Info_S stReq;
    Convert::to_struct(m_taskData, stReq);

    /* SD 卡异常时无录像可回放，直接失败（返回专用错误码，便于平台区分） */
    if (CStorageManage::instance()->get_SdCardStatus() != SD_CARD_STATUS_E::NORMAL)
    {
        dlog_error("获取回放地址失败：SD 卡状态异常");
        result(ERR_WEB_NO_SD_CARD);
        return;
    }

    /* 起始时间形如 "2026-09-27 00:00:00"，前 10 位为日期部分 */
    if (stReq.startTime.size() < 10)
    {
        dlog_error("获取回放地址失败：起始时间非法[%s]", stReq.startTime.c_str());
        result(ERR_WEB_PARAM);
        return;
    }

    /* 录像目录名不含横线，形如 20260927 */
    const std::string strDate = stReq.startTime.substr(0, 10);
    std::string strDateCompact;
    for (const char ch : strDate)
    {
        if (ch != '-')
        {
            strDateCompact.push_back(ch);
        }
    }
    if (strDateCompact.size() != 8)
    {
        dlog_error("获取回放地址失败：日期格式非法[%s]", strDate.c_str());
        result(ERR_WEB_PARAM);
        return;
    }

    const std::string strDir = std::string(RECORD_PATH) + "/" + strDateCompact;

    /* 起始时间戳，用于挑选不晚于它的 m3u8 分片 */
    FindRecordFile stFileFinder;
    const time_t nStartTime = stFileFinder.parseTime(stReq.startTime.c_str(), REPLAY_REQ_TIME_FORMAT);
    if (nStartTime <= 0)
    {
        dlog_error("获取回放地址失败：起始时间解析失败[%s]", stReq.startTime.c_str());
        result(ERR_WEB_PARAM);
        return;
    }

    /* 扫描日期目录：优先取不晚于起始时间的最大 m3u8；若起始时间早于当天全部分片，则退化为取最早分片 */
    std::string strSelectedFile;
    time_t nSelectedTime = 0;
    std::string strEarliestFile;
    time_t nEarliestTime = 0;
    std::vector<std::string> vecEntryNames;
    PosixFs_NS::list_dir(strDir, vecEntryNames);
    for (const auto &strName : vecEntryNames)
    {
        const std::string strFullPath = strDir + "/" + strName;
        if (!PosixFs_NS::is_regular_file(strFullPath))
        {
            continue;
        }

        constexpr std::size_t nSuffixLen = 5; /* ".m3u8" 长度 */
        if (strName.size() <= nSuffixLen ||
            strName.compare(strName.size() - nSuffixLen, nSuffixLen, ".m3u8") != 0)
        {
            continue;
        }

        /* 文件名去掉后缀即为时间戳，如 2026-09-27_000000；先校验格式，避免对非分片文件误报解析失败 */
        const std::string strStamp = strName.substr(0, strName.size() - nSuffixLen);
        constexpr std::size_t nStampLen = 17; /* YYYY-MM-DD_HHMMSS */
        if (strStamp.size() != nStampLen || strStamp[4] != '-' || strStamp[7] != '-' ||
            strStamp[10] != '_')
        {
            continue;
        }

        const time_t nFileTime = stFileFinder.parseTime(strStamp.c_str(), REPLAY_FILE_TIME_FORMAT);
        if (nFileTime <= 0)
        {
            continue;
        }

        /* 记录当天最早的分片，供起始时间早于全部分片时兜底 */
        if (nEarliestTime == 0 || nFileTime < nEarliestTime)
        {
            nEarliestTime = nFileTime;
            strEarliestFile = strFullPath;
        }

        if (nFileTime <= nStartTime && nFileTime > nSelectedTime)
        {
            nSelectedTime = nFileTime;
            strSelectedFile = strFullPath;
        }
    }

    /* 起始时间早于当天首个分片时（如请求 00:00:00 而录像从更晚开始），退化为返回首个分片 */
    if (strSelectedFile.empty())
    {
        strSelectedFile = strEarliestFile;
    }

    if (strSelectedFile.empty())
    {
        dlog_error("获取回放地址失败：目录内无可用录像[%s]", strDir.c_str());
        result(ERR_WEB_PARAM);
        return;
    }

    /* 读取本机 IP，用于拼接拉流地址 */
    Network::Info_S stNetInfo;
    if (CNetworkManage::instance()->get_ip_and_dns(stNetInfo) != OK)
    {
        dlog_error("获取回放地址失败：读取本机 IP 失败");
        result(ERR_WEB_NOT_SUPPORT);
        return;
    }

    Replay::Stream::Info_S stResp;
    stResp.nChnId = stReq.nChnId;
    stResp.startTime = stReq.startTime;
    stResp.endTime = stReq.endTime;
    stResp.protocol = "http";
    stResp.filename = "http://" + stNetInfo.stIp.ipv4Ip + ":" +
                      std::to_string(REPLAY_HTTP_PORT) + strSelectedFile;

    /* 操作日志-远程回放 */
    write_event_operation_log(m_user, m_strUserIp, Log::REMOTE_PLAYBACK);
    result(Convert::to_string(stResp));
}
#endif /* CAP_LOCAL_STORAGE */

#ifdef SCENE_INTELLIGENCE
/* 获取通道占用检测信息 */
void Task::Event::GetChannelOccupationInfo::handle()
{
    Alarm::ChannelOccupation_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置通道占用检测信息 */
void Task::Event::SetChannelOccupationInfo::handle()
{
    Alarm::ChannelOccupation_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 参数有效性判断 灵敏度 0-低 1-中 2-高 */
    if (stInfo.nSensitivity > 2)
    {
        dlog_error("设置通道占用检测信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!stInfo.stRegion.IsValid())
    {
        dlog_error("设置通道占用检测信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::CHANNEL_OCCUPATION, stInfo));
}

/* 获取攀爬识别检测信息 */
void Task::Event::GetClimbDetectionInfo::handle()
{
    Alarm::ClimbDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置攀爬识别检测信息 */
void Task::Event::SetClimbDetectionInfo::handle()
{
    Alarm::ClimbDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 灵敏度[1,100] */
        if (rule.nSensitivity < 1 || rule.nSensitivity > 100)
        {
            dlog_error("设置攀爬识别检测信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置攀爬识别检测信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::CLIMB_DETECTION, stInfo));
}

/* 获取危险区域靠近检测信息 */
void Task::Event::GetDangerZoneApproachInfo::handle()
{
    Alarm::DangerZoneApproach_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置危险区域靠近检测信息 */
void Task::Event::SetDangerZoneApproachInfo::handle()
{
    Alarm::DangerZoneApproach_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 灵敏度[1,100] 停留时长[0,10]秒 */
        if (rule.nSensitivity < 1 || rule.nSensitivity > 100 || rule.nTimeThreshold > 10)
        {
            dlog_error("设置危险区域靠近检测信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置危险区域靠近检测信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::DANGER_ZONE_APPROACH, stInfo));
}

/* 获取长时间滞留信息 */
void Task::Event::GetLongTimeStayInfo::handle()
{
    Alarm::LongTimeStayDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置长时间滞留信息 */
void Task::Event::SetLongTimeStayInfo::handle()
{
    Alarm::LongTimeStayDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 灵敏度[1,100] 事件阈值[0,100] */
        if (rule.nSensitivity < 1 || rule.nSensitivity > 100 || rule.nTimeThreshold > 100)
        {
            dlog_error("设置长时间滞留信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置长时间滞留信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::LONG_TIME_STAY, stInfo));
}

/* 获取危险区域滞留信息 */
void Task::Event::GetDangerZoneStayInfo::handle()
{
    Alarm::DangerZoneStayDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置危险区域滞留信息 */
void Task::Event::SetDangerZoneStayInfo::handle()
{
    Alarm::DangerZoneStayDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 灵敏度[1,100] 事件阈值[0,100] */
        if (rule.nSensitivity < 1 || rule.nSensitivity > 100 || rule.nTimeThreshold > 100)
        {
            dlog_error("设置危险区域滞留信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置危险区域滞留信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::DANGER_ZONE_STAY, stInfo));
}

/* 获取重点区域异常滞留信息 */
void Task::Event::GetKeyAreaAbnormalStayInfo::handle()
{
    Alarm::KeyAreaAbnormalStayDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置重点区域异常滞留信息 */
void Task::Event::SetKeyAreaAbnormalStayInfo::handle()
{
    Alarm::KeyAreaAbnormalStayDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    for (auto &rule : stInfo.aRule)
    {
        /* 参数有效性判断 灵敏度[1,100] 事件阈值[0,100] */
        if (rule.nSensitivity < 1 || rule.nSensitivity > 100 || rule.nTimeThreshold > 100)
        {
            dlog_error("设置重点区域异常滞留信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
        /* 坐标有效性判断 */
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置重点区域异常滞留信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::KEY_AREA_ABNORMAL_STAY, stInfo));
}

/* 获取天台滞留信息 */
void Task::Event::GetRooftopStayInfo::handle()
{
    Alarm::RooftopStayDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置天台滞留信息 */
void Task::Event::SetRooftopStayInfo::handle()
{
    Alarm::RooftopStayDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 参数有效性判断 灵敏度[1,100] 时间阈值[0,100]秒 */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100 ||
        stInfo.stRule.nTimeThreshold > 100)
    {
        dlog_error("设置天台滞留信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!stInfo.stRule.stRegion.IsValid())
    {
        dlog_error("设置天台滞留信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::ROOFTOP_STAY, stInfo));
}

/* 获取明火离人信息 */
void Task::Event::GetOpenFlameLeaveInfo::handle()
{
    Alarm::OpenFlameLeaveDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置明火离人信息 */
void Task::Event::SetOpenFlameLeaveInfo::handle()
{
    Alarm::OpenFlameLeaveDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 规则数量最多4条，灵敏度[1,100]，时间阈值[0,100]秒 */
    if (stInfo.aRule.empty() || stInfo.aRule.size() > OPEN_FLAME_LEAVE_REGION_MAX)
    {
        dlog_error("设置明火离人检测规则数量错误: count[%zu]", stInfo.aRule.size());
        result(ERR_WEB_PARAM);
        return;
    }
    for (const Alarm::OpenFlameLeaveRule_S &rule : stInfo.aRule)
    {
        if (rule.nSensitivity < 1 || rule.nSensitivity > 100 ||
            rule.nTimeThreshold > 100)
        {
            dlog_error("设置明火离人识别信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
    }
    /* 坐标有效性判断 */
    for (const Alarm::OpenFlameLeaveRule_S &rule : stInfo.aRule)
    {
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置明火离人识别信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::OPEN_FLAME_LEAVE, stInfo));
}

/* 获取消防设施异常信息 */
void Task::Event::GetFireEquipmentAbnormalInfo::handle()
{
    Alarm::FireEquipmentAbnormalDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置消防设施异常信息 */
void Task::Event::SetFireEquipmentAbnormalInfo::handle()
{
    Alarm::FireEquipmentAbnormalDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 参数有效性判断 灵敏度[1,100] */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)  
    {
        dlog_error("设置消防设施异常信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!stInfo.stRule.stRegion.IsValid())
    {
        dlog_error("设置消防设施异常信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::FIRE_EQUIPMENT_ABNORMAL, stInfo));
}

/* 获取后厨无关人员进入信息 */
void Task::Event::GetKitchenUnrelatedPersonEntryInfo::handle()
{
    Alarm::KitchenUnrelatedPersonEntry_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置后厨无关人员进入信息 */
void Task::Event::SetKitchenUnrelatedPersonEntryInfo::handle()
{
    Alarm::KitchenUnrelatedPersonEntry_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 参数有效性判断 灵敏度[1,100] */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置后厨无关人员进入信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::KITCHEN_UNRELATED_PERSON_ENTRY, stInfo));
}

/* 获取门禁异常通行信息 */
void Task::Event::GetAccessControlAbnormalPassageInfo::handle()
{
    Alarm::AccessControlAbnormalPassage_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置门禁异常通行信息 */
void Task::Event::SetAccessControlAbnormalPassageInfo::handle()
{
    Alarm::AccessControlAbnormalPassage_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 参数有效性判断 灵敏度[1,100] */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置门禁异常通行信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!stInfo.stRule.stRegion.IsValid())
    {
        dlog_error("设置门禁异常通行信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::ACCESS_CONTROL_ABNORMAL_PASSAGE, stInfo));
}

/* 获取社交关系分析信息 */
void Task::Event::GetSocialRelationshipAnalysisInfo::handle()
{
    Alarm::SocialRelationshipAnalysis_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置社交关系分析信息 */
void Task::Event::SetSocialRelationshipAnalysisInfo::handle()
{
    Alarm::SocialRelationshipAnalysis_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 参数有效性判断 灵敏度[1,100] */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置社交关系分析信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::SOCIAL_RELATIONSHIP_ANALYSIS, stInfo));
}

/* 获取后厨穿戴规范信息 */
void Task::Event::GetKitchenClothingComplianceInfo::handle()
{
    Alarm::KitchenClothingCompliance_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置后厨穿戴规范信息 */
void Task::Event::SetKitchenClothingComplianceInfo::handle()
{
    Alarm::KitchenClothingCompliance_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 参数有效性判断 灵敏度[1,100] */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置后厨穿戴规范信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!stInfo.stRule.stRegion.IsValid())
    {
        dlog_error("设置后厨穿戴规范信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::KITCHEN_CLOTHING_COMPLIANCE, stInfo));
}

#ifdef CAP_SCENE_SAFE_CAMPUS

/* 获取后厨清洗穿戴规范信息 */
void Task::Event::GetKitchenCleaningClothingComplianceInfo::handle()
{
    Alarm::KitchenCleaningClothingCompliance_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置后厨清洗穿戴规范信息 */
void Task::Event::SetKitchenCleaningClothingComplianceInfo::handle()
{
    Alarm::KitchenCleaningClothingCompliance_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 参数有效性判断 灵敏度[1,100] */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置后厨清洗穿戴规范信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!stInfo.stRule.stRegion.IsValid())
    {
        dlog_error("设置后厨清洗穿戴规范信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::KITCHEN_CLEANING_CLOTHING_COMPLIANCE, stInfo));
}

/* 获取楼道拥挤信息 */
void Task::Event::GetCorridorCrowdingInfo::handle()
{
    Alarm::CorridorCrowdingDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置楼道拥挤信息 */
void Task::Event::SetCorridorCrowdingInfo::handle()
{
    Alarm::CorridorCrowdingDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 规则数量上限：1~4 个。 */
    if (stInfo.aRule.empty() || stInfo.aRule.size() > CORRIDOR_CROWDING_REGION_MAX)
    {
        dlog_error("设置楼道拥挤规则数量错误: count[%zu]", stInfo.aRule.size());
        result(ERR_WEB_PARAM);
        return;
    }
    for (const Alarm::CorridorCrowdingRule_S &rule : stInfo.aRule)
    {
        /* 占用比例[0,100] */
        if (rule.nObjectOccup > 100)
        {
            dlog_error("设置楼道拥挤信息参数错误");
            result(ERR_WEB_PARAM);
            return;
        }
    }
    for (const Alarm::CorridorCrowdingRule_S &rule : stInfo.aRule)
    {
        if (!rule.stRegion.IsValid())
        {
            dlog_error("设置楼道拥挤信息的区域绘制异常");
            result(ERR_WEB_REGION);
            return;
        }
    }
    result(save_scene_event_config(::Event::Type_E::CORRIDOR_CROWDING, stInfo));
}
#endif
/* 获取打架斗殴检测信息 */
void Task::Event::GetFightDetectionInfo::handle()
{
    Alarm::FightDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置打架斗殴检测信息 */
void Task::Event::SetFightDetectionInfo::handle()
{
    Alarm::FightDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 参数有效性判断 灵敏度[1,100] */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置打架斗殴信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 参数有效性判断 灵敏度[1,100] */
    
    /* 坐标有效性判断 */
    if (!stInfo.stRule.stRegion.IsValid())
    {
        dlog_error("设置打架斗殴规范信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::FIGHT_DETECTION, stInfo));
}

/* 获取鼠患识别信息 */
void Task::Event::GetMouseDetectionInfo::handle()
{
    Alarm::MouseDetection_S stInfo;
    CEventConfigure::instance()->get_configure(stInfo);
    result(Convert::to_string(stInfo));
}

/* 设置鼠患识别信息 */
void Task::Event::SetMouseDetectionInfo::handle()
{
    Alarm::MouseDetection_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    /* 参数有效性判断 灵敏度[1,100] */
    if (stInfo.stRule.nSensitivity < 1 || stInfo.stRule.nSensitivity > 100)
    {
        dlog_error("设置鼠患识别信息参数错误");
        result(ERR_WEB_PARAM);
        return;
    }
    /* 坐标有效性判断 */
    if (!stInfo.stRule.stRegion.IsValid())
    {
        dlog_error("设置鼠患识别信息的区域绘制异常");
        result(ERR_WEB_REGION);
        return;
    }
    /* 参数校验完成后，统一保存并同步智能事件总览状态。 */
    result(save_scene_event_config(::Event::Type_E::MOUSE_INFESTATION, stInfo));
}

#endif
