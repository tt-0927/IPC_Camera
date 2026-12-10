/*
 * @FilePath     : sdk_new/sdk_server/src/business/BG6_ZHSJ/BU_SJCL/SjclDomain.cpp
 * @Author       : chenchl
 * @Date         : 2026-08-20
 * @LastEditors  : qinjt@kfb.cn
 * @LastEditTime : 2026-12-08 09:33:30
 * @Description  : SJCL 配置域实现
 *                 注册 NVR/录播命令码→处理函数映射。
 * @FileName     : SjclDomain.cpp
 * @Change       : 2026-10-09，保持报警输入输出命令归属，委托独立业务入口兼容单路和列表设置，避免重复注册覆盖。
 */
#ifndef BU_SJCL_EXCLUDE

#include "SjclDomain.h"
#include "AlarmIoBusiness.h"
#include "NvrBusiness.h"

CSjclDomain::CSjclDomain()
{
    /* ==================================================================
     * Get 命令注册
     * ================================================================== */

    /* ===== 录像参数 ===== */
    m_getTable[NET_GET_RECORD_STATUS]        = &CSjclDomain::TemplatedGet<NET_RecordStatusInfo_S>;
    m_getTable[NET_GET_RECORD_SCHEDULE]      = &CSjclDomain::TemplatedGet<NET_RecordSchedule_S>;
    m_getTable[NET_GET_RECORD_ADVANCED_PARAM] = &CSjclDomain::TemplatedGet<NET_RecordAdvancedParam_S>;

    /* ===== 抓拍 ===== */
    m_getTable[NET_GET_CAPTURE_PLAN_INFO]   = &CSjclDomain::TemplatedGet<NET_CapturePlanInfo_S>;
    m_getTable[NET_GET_CAPTURE_PARAM_INFO] = &CSjclDomain::TemplatedGet<NET_CaptureParamInfo_S>;

    /* ===== 传统报警（智能事件用 TemplatedGetSmart：GET 带 URL 参数 Mode=0/1 指定读取方向） ===== */
    m_getTable[NET_GET_TAMPERALARM]            = &CSjclDomain::TemplatedGet<NET_TamperAlarmInfo_S>; /* 无前后智能模式 */
    m_getTable[NET_GET_MOTIONALARM]             = &CSjclDomain::TemplatedGet<NET_MotionAlarmInfo_S>; /* uMode=3老协议，保持原样 */
    m_getTable[NET_GET_CROSSLINEALARM]          = &CSjclDomain::TemplatedGetSmart<NET_CrossLineAlarmInfo_S>;
    m_getTable[NET_GET_INTRUSIONALARM]           = &CSjclDomain::TemplatedGetSmart<NET_IntrusionAlarmInfo_S>;
    m_getTable[NET_GET_ENTERREGIONALARM]        = &CSjclDomain::TemplatedGetSmart<NET_EnterRegionAlarmInfo_S>;
    m_getTable[NET_GET_LEAVEREGIONALARM]         = &CSjclDomain::TemplatedGetSmart<NET_LeaveRegionAlarmInfo_S>;
    m_getTable[NET_GET_LOITERINGALARM]           = &CSjclDomain::TemplatedGetSmart<NET_LoiteringAlarmInfo_S>;
    m_getTable[NET_GET_SCENECHANGEALARM]         = &CSjclDomain::TemplatedGetSmart<NET_SceneChangeAlarmInfo_S>;
    m_getTable[NET_GET_CROWDGATHERINGALARM]      = &CSjclDomain::TemplatedGetSmart<NET_CrowdGatheringAlarmInfo_S>;
    m_getTable[NET_GET_GARBAGE_EXPOSURE_CFG]     = &CSjclDomain::TemplatedGetSmart<NET_GarbageExposureCfg_S>;
    m_getTable[NET_GET_GARBAGE_OVERFLOW_CFG]     = &CSjclDomain::TemplatedGetSmart<NET_GarbageOverflowCfg_S>;
    m_getTable[NET_GET_PARKINGALARM]             = &CSjclDomain::TemplatedGetSmart<NET_ParkingAlarmInfo_S>;
    m_getTable[NET_GET_UNATTENDEDOBJECTALARM]    = &CSjclDomain::TemplatedGetSmart<NET_UnattendedObjectAlarmInfo_S>;
    m_getTable[NET_GET_OBJECTREMOVALALARM]       = &CSjclDomain::TemplatedGetSmart<NET_ObjectRemovalAlarmInfo_S>;
    m_getTable[NET_GET_AUDIOANOMALYALARM]        = &CSjclDomain::TemplatedGetSmart<NET_AudioAnomalyAlarmInfo_S>;
    m_getTable[NET_GET_AUDIO_ANOMALY_CURRENT_DB] = &CSjclDomain::TemplatedGet<NET_AudioAnomalyCurrentDb_S>;
    m_getTable[NET_GET_AUDIBLE_ALARM_INFO]      = &CSjclDomain::TemplatedGet<NET_AudibleAlarmInfo_S>;
    m_getTable[NET_GET_AUDIBLE_ALARM_CUSTOM_INFO] = &CSjclDomain::TemplatedGet<NET_AudibleAlarmCustomAudioList_S>;
    m_getTable[NET_GET_FLASHING_LIGHT_ALARM_INFO]= &CSjclDomain::TemplatedGet<NET_FlashingLightAlarmInfo_S>;
    m_getTable[NET_GET_PIR_ALARM_INFO]          = &CSjclDomain::TemplatedGet<NET_PirAlarmInfo_S>;

    /* ===== 报警输入输出 ===== */
    m_getTable[NET_GET_ALARM_INPUT_INFO]        = &CSjclDomain::TemplatedGet<NET_AlarmInputInfoList_S>;
    m_getTable[NET_GET_ALARM_OUTPUT_INFO]       = &CSjclDomain::TemplatedGet<NET_AlarmOutputInfoList_S>;

    
    /* ===== 预览/对讲 ===== */
    m_getTable[NET_FROM_STREAM_TALKBACK]      = &CSjclDomain::TemplatedGet<NET_TalkbackStreamInfo_S>;
    m_getTable[NET_GET_VOICECOM_AUDIO_CFG]   = &CSjclDomain::TemplatedGet<NET_VoiceComAudioCfg_S>;

    /* ===== 人脸库/人脸抓拍 ===== */
    m_getTable[NET_GET_TARGET_LIB]        = &CSjclDomain::TemplatedGet<NET_FaceLibList_S>;
    m_getTable[NET_GET_FACECAPTUREINFO]   = &CSjclDomain::TemplatedGet<NET_FaceCaptureInfo_S>;
    m_getTable[NET_GET_FACE_INFO]         = &CSjclDomain::TemplatedGet<NET_FaceInfoList_S>;

    /* ===== AI 分析配置（智能事件用 TemplatedGetSmart，同传统报警） ===== */
    m_getTable[NET_GET_PEOPLE_FLOW_STATISTICS_CFG]        = &CSjclDomain::TemplatedGet<NET_PeopleFlowStatisticsCfg_S>;
    m_getTable[NET_GET_PEOPLE_DENSITY_DETECTION_CFG]      = &CSjclDomain::TemplatedGet<NET_PeopleDensityDetectionCfg_S>;
    m_getTable[NET_GET_MANHOLE_COVER_ABNORMAL_CFG]        = &CSjclDomain::TemplatedGetSmart<NET_ManholeCoverAbnormalCfg_S>;
    m_getTable[NET_GET_SLEEP_ON_DUTY_CFG]                  = &CSjclDomain::TemplatedGetSmart<NET_SleepOnDutyCfg_S>;
    m_getTable[NET_GET_ELECTRIC_VEHICLE_IN_ELEVATOR_CFG]  = &CSjclDomain::TemplatedGetSmart<NET_ElectricVehicleInElevatorCfg_S>;
    m_getTable[NET_GET_PERSON_FALL_DOWN_CFG]              = &CSjclDomain::TemplatedGetSmart<NET_PersonFallDownCfg_S>;
    m_getTable[NET_GET_CONSTRUCTION_OCCUPY_ROAD_CFG]      = &CSjclDomain::TemplatedGetSmart<NET_ConstructionOccupyRoadCfg_S>;
    m_getTable[NET_GET_CONGESTION_CFG]                    = &CSjclDomain::TemplatedGetSmart<NET_CongestionCfg_S>;
    m_getTable[NET_GET_LICENSE_PLATE_RECOGNITION_CFG]    = &CSjclDomain::TemplatedGetSmart<NET_LicensePlateRecognitionCfg_S>;
    m_getTable[NET_GET_HIGH_ALTITUDE_SEATBELT_CFG]       = &CSjclDomain::TemplatedGetSmart<NET_HighAltitudeSeatbeltCfg_S>;
    m_getTable[NET_GET_SAFETY_HELMET_CFG]                 = &CSjclDomain::TemplatedGetSmart<NET_SafetyHelmetCfg_S>;
    m_getTable[NET_GET_PERSON_FALL_CFG]                   = &CSjclDomain::TemplatedGetSmart<NET_PersonFallCfg_S>;
    m_getTable[NET_GET_PHONE_USAGE_CFG]                   = &CSjclDomain::TemplatedGetSmart<NET_PhoneUsageCfg_S>;
    m_getTable[NET_GET_SMOKING_CFG]                       = &CSjclDomain::TemplatedGetSmart<NET_SmokingCfg_S>;
    m_getTable[NET_GET_OPEN_FLAME_CFG]                    = &CSjclDomain::TemplatedGetSmart<NET_OpenFlameCfg_S>;
    m_getTable[NET_GET_BARE_SOIL_CFG]                     = &CSjclDomain::TemplatedGetSmart<NET_BareSoilCfg_S>;
    m_getTable[NET_GET_HOLE_PROTECTION_BAR_CFG]           = &CSjclDomain::TemplatedGetSmart<NET_HoleProtectionBarCfg_S>;
    m_getTable[NET_GET_REFLECTIVE_CLOTHING_CFG]           = &CSjclDomain::TemplatedGetSmart<NET_ReflectiveClothingCfg_S>;
    m_getTable[NET_GET_PET_RECOGNITION_INFO]              = &CSjclDomain::TemplatedGetSmart<NET_PetRecognitionInfo_S>;

    m_getTable[NET_GET_DAMAGE_DETECT_CFG]                = &CSjclDomain::TemplatedGetSmart<NET_DamageDetectCfg_S>;
    m_getTable[NET_GET_PACKAGE_ZONE_CFG]                   = &CSjclDomain::TemplatedGetSmart<NET_PackageZoneCfg_S>;
    m_getTable[NET_GET_SHELF_PLACEMENT_CFG]               = &CSjclDomain::TemplatedGetSmart<NET_ShelfPlacementCfg_S>;
    m_getTable[NET_GET_STORAGE_SLOT_GOODS_CFG]            = &CSjclDomain::TemplatedGetSmart<NET_StorageSlotGoodsCfg_S>;
    m_getTable[NET_GET_EMPTY_PALLET_CFG]                  = &CSjclDomain::TemplatedGetSmart<NET_EmptyPalletCfg_S>;
    m_getTable[NET_GET_WORK_UNIFORM_CFG]                  = &CSjclDomain::TemplatedGetSmart<NET_WorkUniformCfg_S>;
    m_getTable[NET_GET_FLOW_HEAT_STATISTICS_CFG]          = &CSjclDomain::TemplatedGetSmart<NET_FlowHeatStatisticsCfg_S>;
    m_getTable[NET_GET_BAR_COUNTER_HYGIENE_CFG]           = &CSjclDomain::TemplatedGetSmart<NET_BarCounterHygieneCfg_S>;
    m_getTable[NET_GET_PEOPLE_COUNTING_CFG]               = &CSjclDomain::TemplatedGetSmart<NET_PeopleCountingCfg_S>;
    m_getTable[NET_GET_REGION_STAY_CFG]                   = &CSjclDomain::TemplatedGetSmart<NET_RegionStayCfg_S>;
    m_getTable[NET_GET_CLIMB_FENCE_INFO]                  = &CSjclDomain::TemplatedGetSmart<NET_ClimbFenceInfo_S>;
    m_getTable[NET_GET_DIMISSION_INFO]                     = &CSjclDomain::TemplatedGetSmart<NET_DimissionInfo_S>;
    m_getTable[NET_GET_ILLEGAL_LANE_INFO]                  = &CSjclDomain::TemplatedGetSmart<NET_IllegalLaneInfo_S>;
    m_getTable[NET_GET_RETROGRADE_INFO]                    = &CSjclDomain::TemplatedGetSmart<NET_RetrogradeInfo_S>;
    m_getTable[NET_GET_NONMOTOR_VEHICLE_INTRUSION_INFO]   = &CSjclDomain::TemplatedGetSmart<NET_NonmotorVehicleIntrusionInfo_S>;
    m_getTable[NET_GET_OCCUPATION_EMERGENCY_INFO]         = &CSjclDomain::TemplatedGetSmart<NET_OccupationEmergencyInfo_S>;
    m_getTable[NET_GET_PEDESTRIAN_INTRUSION_INFO]         = &CSjclDomain::TemplatedGetSmart<NET_PedestrianIntrusionInfo_S>;
    m_getTable[NET_GET_SMOKE_FIRE_CFG]                    = &CSjclDomain::TemplatedGetSmart<NET_SmokeFireCfg_S>;
    m_getTable[NET_GET_ROAD_PONDING_CFG]                  = &CSjclDomain::TemplatedGetSmart<NET_RoadPondingCfg_S>;

    /* ===== 平安校园智能事件（对齐 IPC 2798~2815） ===== */
    m_getTable[NET_GET_CHANNEL_OCCUPATION_INFO]      = &CSjclDomain::TemplatedGet<NET_ChannelOccupationInfo_S>;
    m_getTable[NET_GET_CLIMB_DETECTION_INFO]         = &CSjclDomain::TemplatedGet<NET_ClimbDetectionInfo_S>;
    m_getTable[NET_GET_DANGER_ZONE_APPROACH_INFO]    = &CSjclDomain::TemplatedGet<NET_DangerZoneApproachInfo_S>;
    m_getTable[NET_GET_LONG_TIME_STAY_INFO]          = &CSjclDomain::TemplatedGet<NET_LongTimeStayInfo_S>;
    m_getTable[NET_GET_DANGER_ZONE_STAY_INFO]        = &CSjclDomain::TemplatedGet<NET_DangerZoneStayInfo_S>;
    m_getTable[NET_GET_KEY_AREA_ABNORMAL_STAY_INFO]  = &CSjclDomain::TemplatedGet<NET_KeyAreaAbnormalStayInfo_S>;
    m_getTable[NET_GET_OPEN_FLAME_LEAVE_INFO]        = &CSjclDomain::TemplatedGet<NET_OpenFlameLeaveInfo_S>;
    m_getTable[NET_GET_ROOFTOP_STAY_INFO]            = &CSjclDomain::TemplatedGet<NET_RooftopStayInfo_S>;
    m_getTable[NET_GET_CLASSROOM_PODIUM_STATE]       = &CSjclDomain::TemplatedGet<NET_ClassroomPodiumState_S>;
    m_getTable[NET_GET_CLASSROOM_COURSE_INFO]        = &CSjclDomain::TemplatedGet<NET_ClassroomCourseInfo_S>;
    m_getTable[NET_GET_QUEUE_CROWDING_INFO]            = &CSjclDomain::TemplatedGet<NET_QueueCrowdingInfo_S>;
    m_getTable[NET_GET_KITCHEN_UNRELATED_PERSON_INFO]  = &CSjclDomain::TemplatedGet<NET_KitchenUnrelatedPersonInfo_S>;
    m_getTable[NET_GET_ACCESS_CONTROL_ABNORMAL_INFO]   = &CSjclDomain::TemplatedGet<NET_AccessControlAbnormalInfo_S>;
    m_getTable[NET_GET_SOCIAL_RELATIONSHIP_INFO]       = &CSjclDomain::TemplatedGet<NET_SocialRelationshipInfo_S>;
    m_getTable[NET_GET_KITCHEN_CLOTHING_INFO]          = &CSjclDomain::TemplatedGet<NET_KitchenClothingInfo_S>;
    m_getTable[NET_GET_FIRE_EQUIPMENT_ABNORMAL_INFO]   = &CSjclDomain::TemplatedGet<NET_FireEquipmentAbnormalInfo_S>;
    m_getTable[NET_GET_FIGHT_DETECTION_INFO]           = &CSjclDomain::TemplatedGet<NET_FightDetectionInfo_S>;
    m_getTable[NET_GET_MOUSE_DETECTION_INFO]           = &CSjclDomain::TemplatedGet<NET_MouseDetectionInfo_S>;

    /* ===== 设备状态/串口参数 ===== */
    m_getTable[NET_GET_DEVICE_STATUS]     = &CSjclDomain::TemplatedGet<NET_DeviceStatusInfo_S>;
    m_getTable[NET_GET_CHANNEL_NAME]      = &CSjclDomain::TemplatedGet<NET_ChannelNameInfo_S>;
    m_getTable[NET_GET_SERIAL_PORT_PARAM] = &CSjclDomain::TemplatedGet<NET_SerialPortParam_S>;

    /* ===== NVR 专属（委托 CNvrBusiness） ===== */
    m_getTable[NET_FIND_RECORD_FILE_INFO] = [](INT32 ch, INT32 nCmd, const std::string&, const std::string& url) -> std::string {
        return CNvrBusiness::instance()->HandleGetRecordFileList(ch, nCmd, url);
    };
    m_getTable[NET_GET_CHANNEL_INFO] = [](INT32 ch, INT32 nCmd, const std::string&, const std::string&) -> std::string {
        return CNvrBusiness::instance()->HandleGetChannelInfo(ch, nCmd);
    };

    /* 301 = 全量列表，通道强制 -1（忽略调用方 channel） */
    m_getTable[NET_GET_CHANNEL_LIST] = [](INT32, INT32 nCmd, const std::string&, const std::string&) -> std::string {
        return CNvrBusiness::instance()->HandleGetChannelInfo(-1, nCmd);
    };
    m_getTable[NET_GET_RTSPURLCFG] = [](INT32 ch, INT32 nCmd, const std::string& req_data, const std::string&) -> std::string {
        return CNvrBusiness::instance()->HandleGetRtspUrl(ch, nCmd, req_data);
    };

    /* ===== 抓图 / 录像锁定 / 强制I帧（580~584，通用 Get 通道） ===== */
    m_getTable[NET_GET_CAPTURE_PICTURE]     = &CSjclDomain::TemplatedGet<NET_CapturePictureInfo_S>;
    m_getTable[NET_GET_RECORD_LOCK_STATUS]  = &CSjclDomain::TemplatedGet<NET_RecordLockInfo_S>;
    m_getTable[NET_FORCE_KEY_FRAME]         = &CSjclDomain::TemplatedGet<NET_ForceKeyFrameInfo_S>;

    /* ==================================================================
     * Set 命令注册
     * ================================================================== */

    /* ===== 录像控制/计划/高级参数/下载 ===== */
    m_setTable[NET_CONTROL_RECORD_INFO]       = &CSjclDomain::TemplatedSet<NET_RecordInfo_S>;
    m_setTable[NET_SET_RECORD_SCHEDULE]       = &CSjclDomain::TemplatedSet<NET_RecordSchedule_S>;
    m_setTable[NET_SET_RECORD_ADVANCED_PARAM] = &CSjclDomain::TemplatedSet<NET_RecordAdvancedParam_S>;
    m_setTable[NET_DOWNLOAD_RECORD_FILE]      = &CSjclDomain::TemplatedSet<NET_RecordDownloadList_S>;

    /* ===== 录像锁定/解锁（581/582，通用 Set 通道） ===== */
    m_setTable[NET_LOCK_RECORD_FILE]           = &CSjclDomain::TemplatedSet<NET_RecordLockInfo_S>;
    m_setTable[NET_UNLOCK_RECORD_FILE]         = &CSjclDomain::TemplatedSet<NET_RecordLockInfo_S>;

    /* ===== 传统报警 ===== */
    m_setTable[NET_SET_TAMPERALARM]              = &CSjclDomain::TemplatedSet<NET_TamperAlarmInfo_S>;
    m_setTable[NET_SET_MOTIONALARM]              = &CSjclDomain::TemplatedSet<NET_MotionAlarmInfo_S>;
    m_setTable[NET_SET_CROSSLINEALARM]           = &CSjclDomain::TemplatedSet<NET_CrossLineAlarmInfo_S>;
    m_setTable[NET_SET_INTRUSIONALARM]           = &CSjclDomain::TemplatedSet<NET_IntrusionAlarmInfo_S>;
    m_setTable[NET_SET_ENTERREGIONALARM]         = &CSjclDomain::TemplatedSet<NET_EnterRegionAlarmInfo_S>;
    m_setTable[NET_SET_LEAVEREGIONALARM]         = &CSjclDomain::TemplatedSet<NET_LeaveRegionAlarmInfo_S>;
    m_setTable[NET_SET_LOITERINGALARM]           = &CSjclDomain::TemplatedSet<NET_LoiteringAlarmInfo_S>;
    m_setTable[NET_SET_SCENECHANGEALARM]         = &CSjclDomain::TemplatedSet<NET_SceneChangeAlarmInfo_S>;
    m_setTable[NET_SET_CROWDGATHERINGALARM]      = &CSjclDomain::TemplatedSet<NET_CrowdGatheringAlarmInfo_S>;
    m_setTable[NET_SET_GARBAGE_EXPOSURE_CFG]     = &CSjclDomain::TemplatedSet<NET_GarbageExposureCfg_S>;
    m_setTable[NET_SET_GARBAGE_OVERFLOW_CFG]     = &CSjclDomain::TemplatedSet<NET_GarbageOverflowCfg_S>;
    m_setTable[NET_SET_PARKINGALARM]             = &CSjclDomain::TemplatedSet<NET_ParkingAlarmInfo_S>;
    m_setTable[NET_SET_UNATTENDEDOBJECTALARM]    = &CSjclDomain::TemplatedSet<NET_UnattendedObjectAlarmInfo_S>;
    m_setTable[NET_SET_OBJECTREMOVALALARM]       = &CSjclDomain::TemplatedSet<NET_ObjectRemovalAlarmInfo_S>;
    m_setTable[NET_SET_AUDIOANOMALYALARM]        = &CSjclDomain::TemplatedSet<NET_AudioAnomalyAlarmInfo_S>;
    m_setTable[NET_SET_AUDIBLE_ALARM_INFO]       = &CSjclDomain::TemplatedSet<NET_AudibleAlarmInfo_S>;
    m_setTable[NET_EDIT_AUDIBLE_ALARM_CUSTOM_INFO]= &CSjclDomain::TemplatedSet<NET_AudibleAlarmCustomOperation_S>;
    m_setTable[NET_ADD_AUDIBLE_ALARM_CUSTOM_INFO] = &CSjclDomain::TemplatedSet<NET_AudibleAlarmCustomOperation_S>;
    m_setTable[NET_SET_FLASHING_LIGHT_ALARM_INFO]= &CSjclDomain::TemplatedSet<NET_FlashingLightAlarmInfo_S>;
    m_setTable[NET_SET_PIR_ALARM_INFO]           = &CSjclDomain::TemplatedSet<NET_PirAlarmInfo_S>;

    /* ===== 报警输入输出 ===== */
    m_setTable[NET_SET_ALARM_INPUT_INFO]         = &CAlarmIoBusiness::HandleSetAlarmInputInfo;
    m_setTable[NET_SET_ALARM_OUTPUT_INFO]        = &CAlarmIoBusiness::HandleSetAlarmOutputInfo;

    /* ===== 预览/对讲 ===== */
    m_setTable[NET_SET_PREVIEW_INFO]         = &CSjclDomain::TemplatedSet<NET_PreviewInfo_S>;
    m_setTable[NET_SET_VOICECOM_AUDIO_CFG]   = &CSjclDomain::TemplatedSet<NET_VoiceComAudioCfg_S>;

    /* ===== 抓拍 ===== */
    m_setTable[NET_SET_CAPTURE_PLAN_INFO]   = &CSjclDomain::TemplatedSet<NET_CapturePlanInfo_S>;
    m_setTable[NET_SET_CAPTURE_PARAM_INFO]  = &CSjclDomain::TemplatedSet<NET_CaptureParamInfo_S>;

       /* ===== 对讲状态控制 ===== */
    m_setTable[NET_STATE_TALKBACK]      = &CSjclDomain::TemplatedSet<NET_TalkbackStateInfo_S>;
    m_setTable[NET_TO_STREAM_TALKBACK]  = &CSjclDomain::TemplatedSet<NET_TalkbackStreamInfo_S>;
    m_setTable[NET_REPLAY_TALKBACK]     = &CSjclDomain::TemplatedSet<NET_ReplayTalkbackInfo_S>;

    /* ===== 人脸库/人脸信息 ===== */
    m_setTable[NET_SET_FACECAPTUREINFO]   = &CSjclDomain::TemplatedSet<NET_FaceCaptureInfo_S>;
    m_setTable[NET_SET_FACE_COMPARE_INFO] = &CSjclDomain::TemplatedSet<NET_FaceCompareInfo_S>;
    m_setTable[NET_ADD_TARGET_LIB]        = &CSjclDomain::TemplatedSet<NET_FaceLibInfo_S>;
    m_setTable[NET_DEL_TARGET_LIB]        = &CSjclDomain::TemplatedSet<NET_FaceLibInfo_S>;
    m_setTable[NET_SET_TARGET_LIB]        = &CSjclDomain::TemplatedSet<NET_FaceLibInfo_S>;
    m_setTable[NET_ADD_FACE_INFO]         = &CSjclDomain::TemplatedSet<NET_FaceInfo_S>;
    m_setTable[NET_SET_FACE_INFO]         = &CSjclDomain::TemplatedSet<NET_FaceInfo_S>;
    m_setTable[NET_DEL_FACE_INFO]         = &CSjclDomain::TemplatedSet<NET_FaceIdInfo_S>;

    /* ===== AI 分析配置 ===== */
    m_setTable[NET_SET_PEOPLE_FLOW_STATISTICS_CFG]        = &CSjclDomain::TemplatedSet<NET_PeopleFlowStatisticsCfg_S>;
    m_setTable[NET_RESET_PEOPLE_FLOW_STATISTICS]          = &CSjclDomain::TemplatedSet<NET_PeopleFlowStatisticsCfg_S>;
    m_setTable[NET_SET_PEOPLE_DENSITY_DETECTION_CFG]      = &CSjclDomain::TemplatedSet<NET_PeopleDensityDetectionCfg_S>;
    m_setTable[NET_SET_MANHOLE_COVER_ABNORMAL_CFG]        = &CSjclDomain::TemplatedSet<NET_ManholeCoverAbnormalCfg_S>;
    m_setTable[NET_SET_SLEEP_ON_DUTY_CFG]                 = &CSjclDomain::TemplatedSet<NET_SleepOnDutyCfg_S>;
    m_setTable[NET_SET_ELECTRIC_VEHICLE_IN_ELEVATOR_CFG]  = &CSjclDomain::TemplatedSet<NET_ElectricVehicleInElevatorCfg_S>;
    m_setTable[NET_SET_PERSON_FALL_DOWN_CFG]              = &CSjclDomain::TemplatedSet<NET_PersonFallDownCfg_S>;
    m_setTable[NET_SET_CONSTRUCTION_OCCUPY_ROAD_CFG]      = &CSjclDomain::TemplatedSet<NET_ConstructionOccupyRoadCfg_S>;
    m_setTable[NET_SET_CONGESTION_CFG]                    = &CSjclDomain::TemplatedSet<NET_CongestionCfg_S>;
    m_setTable[NET_SET_LICENSE_PLATE_RECOGNITION_CFG]     = &CSjclDomain::TemplatedSet<NET_LicensePlateRecognitionCfg_S>;
    m_setTable[NET_SET_HIGH_ALTITUDE_SEATBELT_CFG]        = &CSjclDomain::TemplatedSet<NET_HighAltitudeSeatbeltCfg_S>;
    m_setTable[NET_SET_SAFETY_HELMET_CFG]                 = &CSjclDomain::TemplatedSet<NET_SafetyHelmetCfg_S>;
    m_setTable[NET_SET_PERSON_FALL_CFG]                   = &CSjclDomain::TemplatedSet<NET_PersonFallCfg_S>;
    m_setTable[NET_SET_PHONE_USAGE_CFG]                   = &CSjclDomain::TemplatedSet<NET_PhoneUsageCfg_S>;
    m_setTable[NET_SET_SMOKING_CFG]                       = &CSjclDomain::TemplatedSet<NET_SmokingCfg_S>;
    m_setTable[NET_SET_OPEN_FLAME_CFG]                    = &CSjclDomain::TemplatedSet<NET_OpenFlameCfg_S>;
    m_setTable[NET_SET_BARE_SOIL_CFG]                     = &CSjclDomain::TemplatedSet<NET_BareSoilCfg_S>;
    m_setTable[NET_SET_HOLE_PROTECTION_BAR_CFG]           = &CSjclDomain::TemplatedSet<NET_HoleProtectionBarCfg_S>;
    m_setTable[NET_SET_REFLECTIVE_CLOTHING_CFG]           = &CSjclDomain::TemplatedSet<NET_ReflectiveClothingCfg_S>;
    m_setTable[NET_SET_PET_RECOGNITION_INFO]              = &CSjclDomain::TemplatedSet<NET_PetRecognitionInfo_S>;

    m_setTable[NET_SET_DAMAGE_DETECT_CFG]                = &CSjclDomain::TemplatedSet<NET_DamageDetectCfg_S>;
    m_setTable[NET_SET_PACKAGE_ZONE_CFG]                   = &CSjclDomain::TemplatedSet<NET_PackageZoneCfg_S>;
    m_setTable[NET_SET_SHELF_PLACEMENT_CFG]                = &CSjclDomain::TemplatedSet<NET_ShelfPlacementCfg_S>;
    m_setTable[NET_SET_STORAGE_SLOT_GOODS_CFG]            = &CSjclDomain::TemplatedSet<NET_StorageSlotGoodsCfg_S>;
    m_setTable[NET_SET_EMPTY_PALLET_CFG]                  = &CSjclDomain::TemplatedSet<NET_EmptyPalletCfg_S>;
    m_setTable[NET_SET_WORK_UNIFORM_CFG]                  = &CSjclDomain::TemplatedSet<NET_WorkUniformCfg_S>;
    m_setTable[NET_SET_FLOW_HEAT_STATISTICS_CFG]          = &CSjclDomain::TemplatedSet<NET_FlowHeatStatisticsCfg_S>;
    m_setTable[NET_SET_BAR_COUNTER_HYGIENE_CFG]           = &CSjclDomain::TemplatedSet<NET_BarCounterHygieneCfg_S>;
    m_setTable[NET_SET_PEOPLE_COUNTING_CFG]               = &CSjclDomain::TemplatedSet<NET_PeopleCountingCfg_S>;
    m_setTable[NET_SET_REGION_STAY_CFG]                   = &CSjclDomain::TemplatedSet<NET_RegionStayCfg_S>;
    m_setTable[NET_SET_CLIMB_FENCE_INFO]                  = &CSjclDomain::TemplatedSet<NET_ClimbFenceInfo_S>;
    m_setTable[NET_SET_DIMISSION_INFO]                    = &CSjclDomain::TemplatedSet<NET_DimissionInfo_S>;
    m_setTable[NET_SET_ILLEGAL_LANE_INFO]                 = &CSjclDomain::TemplatedSet<NET_IllegalLaneInfo_S>;
    m_setTable[NET_SET_RETROGRADE_INFO]                   = &CSjclDomain::TemplatedSet<NET_RetrogradeInfo_S>;
    m_setTable[NET_SET_NONMOTOR_VEHICLE_INTRUSION_INFO]   = &CSjclDomain::TemplatedSet<NET_NonmotorVehicleIntrusionInfo_S>;
    m_setTable[NET_SET_OCCUPATION_EMERGENCY_INFO]         = &CSjclDomain::TemplatedSet<NET_OccupationEmergencyInfo_S>;
    m_setTable[NET_SET_PEDESTRIAN_INTRUSION_INFO]         = &CSjclDomain::TemplatedSet<NET_PedestrianIntrusionInfo_S>;
    m_setTable[NET_SET_SMOKE_FIRE_CFG]                    = &CSjclDomain::TemplatedSet<NET_SmokeFireCfg_S>;
    m_setTable[NET_SET_ROAD_PONDING_CFG]                  = &CSjclDomain::TemplatedSet<NET_RoadPondingCfg_S>;

    /* ===== 平安校园智能事件（对齐 IPC 2798~2815） ===== */
    m_setTable[NET_SET_CHANNEL_OCCUPATION_INFO]      = &CSjclDomain::TemplatedSet<NET_ChannelOccupationInfo_S>;
    m_setTable[NET_SET_CLIMB_DETECTION_INFO]         = &CSjclDomain::TemplatedSet<NET_ClimbDetectionInfo_S>;
    m_setTable[NET_SET_DANGER_ZONE_APPROACH_INFO]    = &CSjclDomain::TemplatedSet<NET_DangerZoneApproachInfo_S>;
    m_setTable[NET_SET_LONG_TIME_STAY_INFO]          = &CSjclDomain::TemplatedSet<NET_LongTimeStayInfo_S>;
    m_setTable[NET_SET_DANGER_ZONE_STAY_INFO]        = &CSjclDomain::TemplatedSet<NET_DangerZoneStayInfo_S>;
    m_setTable[NET_SET_KEY_AREA_ABNORMAL_STAY_INFO]  = &CSjclDomain::TemplatedSet<NET_KeyAreaAbnormalStayInfo_S>;
    m_setTable[NET_SET_OPEN_FLAME_LEAVE_INFO]        = &CSjclDomain::TemplatedSet<NET_OpenFlameLeaveInfo_S>;
    m_setTable[NET_SET_ROOFTOP_STAY_INFO]            = &CSjclDomain::TemplatedSet<NET_RooftopStayInfo_S>;
    m_setTable[NET_SET_CLASSROOM_COURSE_INFO]        = &CSjclDomain::TemplatedSet<NET_ClassroomCourseInfo_S>;
    m_setTable[NET_SET_QUEUE_CROWDING_INFO]            = &CSjclDomain::TemplatedSet<NET_QueueCrowdingInfo_S>;
    m_setTable[NET_SET_KITCHEN_UNRELATED_PERSON_INFO]  = &CSjclDomain::TemplatedSet<NET_KitchenUnrelatedPersonInfo_S>;
    m_setTable[NET_SET_ACCESS_CONTROL_ABNORMAL_INFO]   = &CSjclDomain::TemplatedSet<NET_AccessControlAbnormalInfo_S>;
    m_setTable[NET_SET_SOCIAL_RELATIONSHIP_INFO]       = &CSjclDomain::TemplatedSet<NET_SocialRelationshipInfo_S>;
    m_setTable[NET_SET_KITCHEN_CLOTHING_INFO]          = &CSjclDomain::TemplatedSet<NET_KitchenClothingInfo_S>;
    m_setTable[NET_SET_FIRE_EQUIPMENT_ABNORMAL_INFO]   = &CSjclDomain::TemplatedSet<NET_FireEquipmentAbnormalInfo_S>;
    m_setTable[NET_SET_FIGHT_DETECTION_INFO]           = &CSjclDomain::TemplatedSet<NET_FightDetectionInfo_S>;
    m_setTable[NET_SET_MOUSE_DETECTION_INFO]           = &CSjclDomain::TemplatedSet<NET_MouseDetectionInfo_S>;

    /* ===== 通道名称 ===== */
    m_setTable[NET_SET_CHANNEL_NAME] = &CSjclDomain::TemplatedSet<NET_ChannelNameInfo_S>;

    /* ===== 透明通道 ===== */
    m_setTable[NET_OPEN_TRANSPARENT_CHANNEL]  = &CSjclDomain::TemplatedSet<NET_TransparentChannel_S>;
    m_setTable[NET_CLOSE_TRANSPARENT_CHANNEL] = &CSjclDomain::TemplatedSet<NET_TransparentChannel_S>;
    m_setTable[NET_SEND_TRANSPARENT_DATA]     = &CSjclDomain::TemplatedSet<NET_TransparentData_S>;

    /* ===== 串口通信 ===== */
    m_setTable[NET_SEND_SERIAL_DATA]        = &CSjclDomain::TemplatedSet<NET_SerialData_S>;
    m_setTable[NET_SEND_RS232_DATA]         = &CSjclDomain::TemplatedSet<NET_SerialData_S>;
    m_setTable[NET_SEND_SERIAL_DIRECT_DATA] = &CSjclDomain::TemplatedSet<NET_SerialData_S>;
}

#endif /* BU_SJCL_EXCLUDE */
