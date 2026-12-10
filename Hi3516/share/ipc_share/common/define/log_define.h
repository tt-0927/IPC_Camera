/*** 
* @FilePath     : log_define.h
* @Author       : zhangjc (zhangjc@kfb.cn)
* @Date         : 2025-02-11 16:16:21
* @LastEditors  : huangjunda
* @LastEditTime : 2025-08-28 16:05:56
* @Description  : 日志定义文件
*/

#pragma once

#include <string>

#include "alarm_define.h"
#include "event_define.h"

namespace Log
{
    /**
    * @brief 日志主类型
    */
    typedef enum Type
    {
        ALL        = 0, /**< 所有日志类型 */
        ALARM      = 1, /**< 报警日志 */
        EXCEPTION  = 2, /**< 异常日志 */
        OPERATION  = 3, /**< 操作日志 */
        INFOMATION = 4  /**< 信息日志 */
    } Type_E;
    inline std::string to_string(Type_E type)
    {
        switch (type)
        {
        case ALL:
            return "全部";
        case ALARM:
            return "报警";
        case EXCEPTION:
            return "异常";
        case OPERATION:
            return "操作";
        case INFOMATION:
            return "信息";
        default:
            return "未知";
        }
    }
    /**
    * @brief 日志次类型
    */
    typedef enum Action
    {
        UNDEFINED                  = 0,    /**< 未知 */

        /* --------------------报警日志类型(1000~1999)-------------------- */
        /* 普通事件(1000~1099) */
        MOTION_DETECT_START     = 1000, /**< 移动侦测开始 */
        MOTION_DETECT_STOP      = 1001, /**< 移动侦测结束 */
        OCCLUSION_DETECT_START  = 1002, /**< 遮挡侦测开始 */
        OCCLUSION_DETECT_STOP   = 1003, /**< 遮挡侦测结束 */
        ANOMALY_ALARM_START     = 1004, /**< 异常报警开始 */
        ANOMALY_ALARM_STOP      = 1005, /**< 异常报警结束 */
        AUDIO_ALARM_START       = 1006, /**< 声音报警开始 */
        AUDIO_ALARM_STOP        = 1007, /**< 声音报警结束 */
        ALARM_INPUT_START       = 1008, /**< 报警输入开始 */
        ALARM_INPUT_STOP        = 1009, /**< 报警输入结束 */
        ALARM_OUTPUT_START      = 1010, /**< 报警输出开始 */
        ALARM_OUTPUT_STOP       = 1011, /**< 报警输出结束 */
        FLASH_ALARM_START       = 1012, /**< 闪光灯报警开始 */
        FLASH_ALARM_STOP        = 1013, /**< 闪光灯报警结束 */
        PIR_ALARM_START         = 1014, /**< PIR 红外感应报警开始 */
        PIR_ALARM_STOP          = 1015, /**< PIR 红外感应报警结束 */
        /* 周界事件(1100~1199) */
        LINE_CROSSING_START     = 1100, /**< 越界侦测开始 */
        LINE_CROSSING_STOP      = 1101, /**< 越界侦测结束 */
        INTRUSION_START         = 1102, /**< 区域入侵侦测开始 */
        INTRUSION_STOP          = 1103, /**< 区域入侵侦测结束 */
        ENTER_REGION_START      = 1104, /**< 进入区域侦测开始 */
        ENTER_REGION_STOP       = 1105, /**< 进入区域侦测结束 */
        LEAVE_REGION_START      = 1106, /**< 离开区域侦测开始 */
        LEAVE_REGION_STOP       = 1107, /**< 离开区域侦测结束 */
        /* Smart事件(1200~1299) */
        AUDIO_ANOMALY_START     = 1200, /**< 音频输入异常开始 */
        AUDIO_ANOMALY_STOP      = 1201, /**< 音频输入异常结束 */
        SCENE_CHANGE_START      = 1202, /**< 场景变更侦测开始 */
        SCENE_CHANGE_STOP       = 1203, /**< 场景变更侦测结束 */
        FACE_DETECT_START       = 1204, /**< 人脸侦测开始 */
        FACE_DETECT_STOP        = 1205, /**< 人脸侦测结束 */
        LOITERING_DETECT_START  = 1206, /**< 徘徊侦测开始 */
        LOITERING_DETECT_STOP   = 1207, /**< 徘徊侦测结束 */
        CROWD_GATHERING_START   = 1208, /**< 人员聚集侦测开始 */
        CROWD_GATHERING_STOP    = 1209, /**< 人员聚集侦测结束 */
        PARKING_DETECT_START    = 1210, /**< 停车侦测开始 */
        PARKING_DETECT_STOP     = 1211, /**< 停车侦测结束 */
        UNATTENDED_OBJECT_START = 1212, /**< 物品遗留侦测开始 */
        UNATTENDED_OBJECT_STOP  = 1213, /**< 物品遗留侦测结束 */
        OBJECT_REMOVAL_START    = 1214, /**< 物品拿取侦测开始 */
        OBJECT_REMOVAL_STOP     = 1215, /**< 物品拿取侦测结束 */
        PET_RECOGNITION_START   = 1216, /**< 宠物识别侦测开始 */
        PET_RECOGNITION_STOP    = 1217, /**< 宠物识别侦测结束 */
        FACE_CAPTURE_START      = 1218, /**< 人脸抓拍侦测开始 */
        FACE_CAPTURE_STOP       = 1219, /**< 人脸抓拍侦测结束 */
#ifdef SCENE_INTELLIGENCE
        // ========== 行为监管 ==========
        SLEEP_ON_DUTY_START     = 1220, /**< 睡岗识别开始 */
        SLEEP_ON_DUTY_STOP      = 1221, /**< 睡岗识别结束 */
        LEAVE_POST_START        = 1222, /**< 离岗识别开始 */
        LEAVE_POST_STOP         = 1223, /**< 离岗识别结束 */
        PERSON_FALL_DOWN_START  = 1224, /**< 人员倒地识别开始 */
        PERSON_FALL_DOWN_STOP   = 1225, /**< 人员倒地识别结束 */
        FENCE_CLIMBING_START    = 1226, /**< 翻越围栏识别开始 */
        FENCE_CLIMBING_STOP     = 1227, /**< 翻越围栏识别结束 */
        SMOKING_START           = 1228, /**< 抽烟识别开始 */
        SMOKING_STOP            = 1229, /**< 抽烟识别结束 */
        PHONE_USAGE_START       = 1230, /**< 玩手机识别开始 */
        PHONE_USAGE_STOP        = 1231, /**< 玩手机识别结束 */
        // SMOKE_FIRE_START        = 1234, /**< 烟火识别开始 */
        // SMOKE_FIRE_STOP         = 1235, /**< 烟火识别结束 */
        OPEN_FLAME_START        = 1236, /**< 明火识别开始 */
        OPEN_FLAME_STOP         = 1237, /**< 明火识别结束 */
        BARE_SOIL_START         = 1240, /**< 黄土裸露识别开始 */
        BARE_SOIL_STOP          = 1241, /**< 黄土裸露识别结束 */
        PERSON_TRIP_STAR        = 1242, /**< 摔倒识别开始 */
        PERSON_TRIP_STOP        = 1243, /**< 摔倒识别结束 */
        ELECTRIC_VEHICLE_IN_ELEVATOR_START  = 1244, /**< 电瓶车进电梯识别开始 */
        ELECTRIC_VEHICLE_IN_ELEVATOR_STOP   = 1245, /**< 电瓶车进电梯识别结束 */
        MANHOLE_COVER_ABNORMAL_START        = 1246, /**< 井盖异常检测开始 */
        MANHOLE_COVER_ABNORMAL_STOP         = 1247, /**< 井盖异常检测结束 */
        HOLE_PROTECTION_BAR_START           = 1248, /**< 洞口防护栏识别开始 */
        HOLE_PROTECTION_BAR_STOP            = 1249, /**< 洞口防护栏识别结束 */
        PEDESTRIAN_INTRUSION_START          = 1250, /**< 行人闯入识别开始 */
        PEDESTRIAN_INTRUSION_STOP           = 1251, /**< 行人闯入识别结束 */
        // ========== 穿戴规范 ==========
        SAFETY_HELMET_START                 = 1252, /**< 安全帽识别开始 */
        SAFETY_HELMET_STOP                  = 1253, /**< 安全帽识别结束 */
        REFLECTIVE_CLOTHING_START           = 1254, /**< 反光衣识别开始 */
        REFLECTIVE_CLOTHING_STOP            = 1255, /**< 反光衣识别结束 */
        HIGH_ALTITUDE_SEATBELT_START        = 1256, /**< 高空安全带识别开始 */
        HIGH_ALTITUDE_SEATBELT_STOP         = 1257, /**< 高空安全带识别结束 */
        // ========== 交通行为监管 ==========
        CONSTRUCTION_OCCUPY_ROAD_START      = 1258, /**< 施工占道识别开始 */
        CONSTRUCTION_OCCUPY_ROAD_STOP       = 1259, /**< 施工占道识别结束 */
        EMERGENCY_LANE_OCCUPANCY_START      = 1260, /**< 应急车道占用识别开始 */
        EMERGENCY_LANE_OCCUPANCY_STOP       = 1261, /**< 应急车道占用识别结束 */
        REVERSE_DIRECTION_START             = 1262, /**< 逆行识别开始 */
        REVERSE_DIRECTION_STOP              = 1263, /**< 逆行识别结束 */
        NON_MOTOR_VEHICLE_INTRUSION_START   = 1264, /**< 非机动车闯入识别开始 */
        NON_MOTOR_VEHICLE_INTRUSION_STOP    = 1265, /**< 非机动车闯入识别结束 */
        ROAD_PONDING_START                  = 1266, /**< 道路积水识别开始 */
        ROAD_PONDING_STOP                   = 1267, /**< 道路积水识别结束 */
        CONGESTION_START                    = 1268, /**< 拥堵识别开始 */
        CONGESTION_STOP                     = 1269, /**< 拥堵识别结束 */
        ILLEGAL_LANE_CHANGE_START           = 1270, /**< 违规变道识别开始 */
        ILLEGAL_LANE_CHANGE_STOP            = 1271, /**< 违规变道识别结束 */
        // ========== 属性识别 ==========
        PLATE_NUMBER_START                  = 1272, /**< 车牌识别开始 */
        PLATE_NUMBER_STOP                   = 1273, /**< 车牌识别结束 */
#endif
#ifdef SCENE_INTELLIGENT_ANALYSIS
        // ========== 大模型场景智能分析 ==========
        TEXT_PRESET_ALARM                  = 1274, /**< 场景智能分析-文字预设报警 */
#endif

#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
    SMOKE_FIRE_START        = 1234, /**< 烟火识别开始 */
    SMOKE_FIRE_STOP         = 1235, /**< 烟火识别结束 */
#endif

#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
        // info ========== 垃圾识别 ==========
        GARBAGE_EXPOSURE_START  = 1232, /**< 垃圾暴露识别开始 */
        GARBAGE_EXPOSURE_STOP   = 1233, /**< 垃圾暴露识别结束 */
        GARBAGE_OVERFLOW_START  = 1238, /**< 垃圾溢满识别开始 */
        GARBAGE_OVERFLOW_STOP   = 1239, /**< 垃圾溢满识别结束 */
#endif

#if defined CAP_AI_FACE_COMPARE
        // info ========== 人脸比对 ==========
        FACE_COMPARE_SUCCESS_START  = 1275, /**< 人脸比对成功开始 */
        FACE_COMPARE_SUCCESS_STOP   = 1276, /**< 人脸比对成功结束 */
        FACE_COMPARE_FAIL_START  = 1277, /**< 人脸比对失败开始 */
        FACE_COMPARE_FAIL_STOP   = 1278, /**< 人脸比对失败结束 */
#endif

#if CAP_AI_PEOPLE_STATISTICS
        // info ========== 人数统计 ==========
        PEOPLE_FLOW_STATISTICS_START = 1279,   /**< 人流统计开始 */
        PEOPLE_FLOW_STATISTICS_STOP = 1280,    /**< 人流统计结束 */
        PEOPLE_DENSITY_DETECTION_START = 1281, /**< 人员密度检测开始 */
        PEOPLE_DENSITY_DETECTION_STOP = 1282,  /**< 人员密度检测结束 */
        PEOPLE_FLOW_STAY_NORMAL_START = 1283,  /**< 人流统计-滞留人数普通报警开始 */
        PEOPLE_FLOW_STAY_NORMAL_STOP = 1284,   /**< 人流统计-滞留人数普通报警结束 */
        PEOPLE_FLOW_STAY_MEDIUM_START = 1285,  /**< 人流统计-滞留人数中度报警开始 */
        PEOPLE_FLOW_STAY_MEDIUM_STOP = 1286,   /**< 人流统计-滞留人数中度报警结束 */
        PEOPLE_FLOW_STAY_SEVERE_START = 1287,  /**< 人流统计-滞留人数严重报警开始 */
        PEOPLE_FLOW_STAY_SEVERE_STOP = 1288,   /**< 人流统计-滞留人数严重报警结束 */
        PEOPLE_DENSITY_NORMAL_START = 1289,    /**< 人员密度检测-普通报警开始 */
        PEOPLE_DENSITY_NORMAL_STOP = 1290,     /**< 人员密度检测-普通报警结束 */
        PEOPLE_DENSITY_MEDIUM_START = 1291,    /**< 人员密度检测-中度报警开始 */
        PEOPLE_DENSITY_MEDIUM_STOP = 1292,     /**< 人员密度检测-中度报警结束 */
        PEOPLE_DENSITY_SEVERE_START = 1293,    /**< 人员密度检测-严重报警开始 */
        PEOPLE_DENSITY_SEVERE_STOP = 1294,     /**< 人员密度检测-严重报警结束 */
#endif

#ifdef SCENE_INTELLIGENCE
        // ========== 属性识别 ==========
        PERSON_DETECTION_START              = 1295, /**< 行人识别开始 */
        PERSON_DETECTION_STOP               = 1296, /**< 行人识别结束 */
        MOTORVEHICLE_DETECTION_START        = 1297, /**< 机动车识别开始 */
        MOTORVEHICLE_DETECTION_STOP         = 1298, /**< 机动车识别结束 */
        NONMOTORVEHICLE_DETECTION_START     = 1299, /**< 非机动车识别开始 */
        NONMOTORVEHICLE_DETECTION_STOP      = 1300, /**< 非机动车识别结束 */
#endif
#if CAP_AI_FACE_RECOGNITION
        FACE_RECOGNITION_START              = 1301, /**< 人脸识别开始 */
        FACE_RECOGNITION_STOP               = 1302, /**< 人脸识别结束 */
#endif

#ifdef SCENE_INTELLIGENCE
        // ========== 平安校园 ==========
        CHANNEL_OCCUPATION_START            = 1303, /**< 通道占用识别开始 */
        CHANNEL_OCCUPATION_STOP             = 1304, /**< 通道占用识别结束 */
        CLIMB_DETECTION_START               = 1305, /**< 攀爬识别开始 */
        CLIMB_DETECTION_STOP                = 1306, /**< 攀爬识别结束 */
        DANGER_ZONE_APPROACH_START          = 1307, /**< 危险区域靠近开始 */
        DANGER_ZONE_APPROACH_STOP           = 1308, /**< 危险区域靠近结束 */
        LONG_TIME_STAY_START                = 1309, /**< 长时间滞留开始 */
        LONG_TIME_STAY_STOP                 = 1310, /**< 长时间滞留结束 */
        DANGER_ZONE_STAY_START              = 1311, /**< 危险区域滞留开始 */
        DANGER_ZONE_STAY_STOP               = 1312, /**< 危险区域滞留结束 */
        KEY_AREA_ABNORMAL_STAY_START        = 1313, /**< 重点区域异常滞留开始 */
        KEY_AREA_ABNORMAL_STAY_STOP         = 1314, /**< 重点区域异常滞留结束 */
        ROOFTOP_STAY_START                  = 1315, /**< 天台滞留开始 */
        ROOFTOP_STAY_STOP                   = 1316, /**< 天台滞留结束 */
        OPEN_FLAME_LEAVE_START              = 1317, /**< 明火离人识别开始 */
        OPEN_FLAME_LEAVE_STOP               = 1318, /**< 明火离人识别结束 */
        QUEUE_CROWDING_START                = 1319, /**< 排队拥堵识别开始 */
        QUEUE_CROWDING_STOP                 = 1320, /**< 排队拥堵识别结束 */
        KITCHEN_UNRELATED_PERSON_ENTRY_START  = 1321, /**< 后厨无关人员进入开始 */
        KITCHEN_UNRELATED_PERSON_ENTRY_STOP   = 1322, /**< 后厨无关人员进入结束 */
        ACCESS_CONTROL_ABNORMAL_PASSAGE_START = 1323, /**< 门禁异常通行开始 */
        ACCESS_CONTROL_ABNORMAL_PASSAGE_STOP  = 1324, /**< 门禁异常通行结束 */
        SOCIAL_RELATIONSHIP_ANALYSIS_START    = 1325, /**< 社交关系分析开始 */
        SOCIAL_RELATIONSHIP_ANALYSIS_STOP     = 1326, /**< 社交关系分析结束 */
        KITCHEN_CLOTHING_COMPLIANCE_START     = 1327, /**< 后厨穿戴规范开始 */
        KITCHEN_CLOTHING_COMPLIANCE_STOP      = 1328, /**< 后厨穿戴规范结束 */
        FIRE_EQUIPMENT_ABNORMAL_START       = 1329,   /**< 消防设施异常开始 */
        FIRE_EQUIPMENT_ABNORMAL_STOP        = 1330,   /**< 消防设施异常结束 */
        FIGHT_DETECTION_START               = 1331,   /**< 打架斗殴检测开始 */
        FIGHT_DETECTION_STOP               = 1332,   /**< 打架斗殴检测结束 */
        MOUSE_INFESTATION_START             = 1333,   /**< 鼠患识别开始 */
        MOUSE_INFESTATION_STOP              = 1334,   /**< 鼠患识别结束 */
#ifdef CAP_SCENE_SAFE_CAMPUS
        KITCHEN_CLEANING_CLOTHING_COMPLIANCE_START = 1341, /**< 后厨清洗穿戴规范开始 */
        KITCHEN_CLEANING_CLOTHING_COMPLIANCE_STOP = 1342, /**< 后厨清洗穿戴规范结束 */
        CORRIDOR_CROWDING_START = 1343,                    /**< 楼道拥挤开始 */
        CORRIDOR_CROWDING_STOP = 1344,                     /**< 楼道拥挤结束 */
#endif
#endif

        /* 剩余部分报警日志需实现后在这里添加 */
        /* --------------------报警日志类型(1000~1999)-------------------- */
#if CAP_AI_PET_LEASH
        PET_LEASH_START                        = 1335, /**< 人宠共存识别开始 */
        PET_LEASH_STOP                         = 1336, /**< 人宠共存识别结束 */
#endif

        /* --------------------异常日志类型(2000~2999)-------------------- */
        /* 硬盘异常(2000~2099) */
        DISK_FULL                  = 2000, /**< 硬盘满 */
        DISK_ERROR                 = 2001, /**< 硬盘错误 */
        DATA_DISK_ERROR            = 2002, /**< 数据盘错误 */
        DISK_HIGH_TEMP             = 2003, /**< 硬盘高温 */
        DISK_LOW_TEMP              = 2004, /**< 硬盘低温 */
        DISK_BAD_BLOCK             = 2005, /**< 硬盘坏块 */
        DISK_SHOCK                 = 2006, /**< 硬盘撞击 */
        DISK_CRITICAL_FAILURE      = 2007, /**< 硬盘严重故障 */
        DISK_SHM_ABNORMAL          = 2008, /**< 硬盘SHM检测异常 */
        CLUSTER_DISK_FULL          = 2009, /**< 集群硬盘满 */
        LOG_DISK_ABNORMAL          = 2010, /**< 日志盘异常 */
        SSD_ABNORMAL               = 2011, /**< SSD异常 */
        SSD_TEMP_ABNORMAL          = 2012, /**< SSD温度异常 */
        SSD_LIFE_ABNORMAL          = 2013, /**< SSD寿命异常 */
        /* 网络通信异常(2100~2199) */
        NET_BROKEN                 = 2100, /**< 网络断开 */
        IP_CONFLICT                = 2101, /**< IP冲突 */
        IPC_IP_CONFLICT            = 2102, /**< IPC IP地址冲突 */
        IPC_OFFLINE                = 2103, /**< IP Camera未链接 */
        DEVICE_OFFLINE             = 2104, /**< 设备掉线 */
        SUBSTREAM_CONNECT_FAIL     = 2105, /**< ip通道子码流连接失败 */
        PORT_ABNORMAL              = 2106, /**< 端口异常 */
        CLOUD_STORAGE_ABNORMAL     = 2107, /**< 云存储异常 */
        DATA_UPLOAD_ABNORMAL       = 2108, /**< 数据上传异常 */
        TIME_SYNC_ABNORMAL         = 2109, /**< 时间同步异常 */
        /* 电源与硬件(2200~2299) */
        POE_POWER_ABNORMAL         = 2200, /**< PoE供电异常 */
        IPC_REBOOT_ABNORMAL        = 2201, /**< IPC异常重启 */
        POC_ABNORMAL               = 2202, /**< POC模块异常 */
        HARDWARE_ABNORMAL          = 2203, /**< 配件版异常 */
        HOT_STANDBY_ABNORMAL       = 2204, /**< 热备异常 */
        /* 视频流异常(2300~2399) */
        VIDEO_LOST                 = 2300, /**< 视频信号丢失 */
        VIDEO_SIGNAL_ABNORMAL      = 2301, /**< 视频信号异常 */
        CAMERA_VIEW_ABNORMAL       = 2302, /**< 相机画面异常 */
        RESOLUTION_MISMATCH        = 2303, /**< 前端/录像分辨率不匹配 */
        VIDEO_FORMAT_MISMATCH      = 2304, /**< 视频输入/输出制式不匹配 */
        ENCODE_PARAM_ABNORMAL      = 2305, /**< 编码参数异常 */
        STREAM_CAUSED_SNAP_FAIL    = 2306, /**< 码流异常导致定时抓图失败 */
        /* 录像抓图异常(2400~2499) */
        RECORD_SNAP_ERROR          = 2400, /**< 录像/抓图异常 */
        SNAPSHOT_FAIL              = 2401, /**< 抓图失败 */
        RECORD_BUFFER_OVERFLOW     = 2402, /**< 录像缓冲区溢出 */
        OVERLOAD_CAUSED_SNAP_FAIL  = 2403, /**< 超出性能导致定时抓图失败 */
        RECORD_CYCLE_INSUFFICIENT  = 2404, /**< 录像周期不足 */
        ANR_RECORD_ABNORMAL        = 2405, /**< ANR录像异常 */
        /* 智能分析(2500~2599) */
        INTELLIGENT_SYS_ABNORMAL   = 2500, /**< 智能系统运行异常 */
        INTELLIGENT_SCENE_ABNORMAL = 2501, /**< 智能分析场景异常 */
        INTELLIGENT_SYNC_ABNORMAL  = 2502, /**< 智能系统同步异常 */
        TARGET_SNAP_OVERFLOW       = 2503, /**< 目标抓拍码流分辨率超限 */
        SMD_STREAM_OVERFLOW        = 2504, /**< SMD码流分辨率超限 */
        MOTION_STREAM_OVERFLOW     = 2505, /**< 移动侦测码流分辨率超限 */
        SAFETY_HELMET_ABNORMAL     = 2506, /**< 安全帽检测异常 */
        /* 安全与访问(2600~2699) */
        UNAUTHORIZED_ACCESS        = 2600, /**< 非法访问 */
        PASSWORD_SYNC_ABNORMAL     = 2601, /**< 密码同步异常 */
        ALARM_DEPLOY_FAIL          = 2602, /**< IP通道报警布防失败 */
        ALARM_UPLOAD_FAIL          = 2603, /**< 报警上传失败 */
        VCA_PIC_UPLOAD_ABNORMAL    = 2604, /**< VCA图片上传显示异常 */
        REPEATED_LOGIN             = 2605, /**< 同一ip重复登陆*/
        /* 系统级异常(2700~2799) */
        IPC_MIGRATION_FAIL         = 2700, /**< IPC迁移失败 */
        CLUSTER_CONFIG_FAIL        = 2701, /**< 集群内设备配置失败 */
        DIAL_ABNORMAL              = 2702, /**< 拨号异常 */
        CHANNEL_MOTION_ABNORMAL    = 2703, /**< IP通道移动侦测智能分析异常 */
#if 0
        /* 萤石服务(2800~2899) */
        EZ_OFFLINE_ABNORMAL        = 2800, /**< 萤石下线异常 */
        EZ_UPGRADE_ABNORMAL        = 2801, /**< 萤石升级异常 */
        EZ_OPERATION_ABNORMAL      = 2802, /**< 萤石操作异常 */
#endif
        /* --------------------异常日志类型(2000~2999)-------------------- */

        /* --------------------操作日志类型(3000~3999)-------------------- */
        /* 基础操作(3000~3049) */
        REMOTE_LOGIN                    = 3002, /**< 远程登录 */
        REMOTE_LOGOUT                   = 3003, /**< 远程注销 */
        LOCAL_STARTUP                   = 3004, /**< 开机 */
        REMOTE_REBOOT                   = 3009, /**< 远程重启 */
        /* 配置管理(3050~3099) */
        REMOTE_IMPORT_CONFIG            = 3054, /**< 远程导入配置文件 */
        REMOTE_EXPORT_CONFIG            = 3055, /**< 远程导出配置文件 */
        REMOTE_SIMPLE_RESET             = 3058, /**< 远程恢复默认参数 */
        REMOTE_FACTORY_RESET            = 3059, /**< 远程恢复出厂设置 */
        REMOTE_RESET_LOGIN_PWD          = 3062, /**< 远程重置登录密码 */
        /* 媒体操作(3200~3249) */
        REMOTE_START_RECORDING          = 3204, /**< 远程启动录像 */
        REMOTE_STOP_RECORDING           = 3205, /**< 远程停止录像 */
        REMOTE_START_SNAPSHOT           = 3206, /**< 远程手动抓图 */
        REMOTE_BACKUP_IMAGES            = 3214, /**< 远程下载图片 */
        REMOTE_BACKUP_RECORDS           = 3215, /**< 远程下载录像 */
        REMOTE_PTZ_CTRL                 = 3219, /**< 远程云台控制 */
        /* 网络通信(3250~3299) */
        REMOTE_SET_DIAL_PARAM           = 3255, /**< 远程配置无线拨号 */
        REMOTE_CONFIG_SIP_SERVER        = 3258, /**< 远程配置SIP */
        REMOTE_MANUAL_TIME_SYNC         = 3262, /**< 远程手动校时 */
        REMOTE_CONFIG_SNMP              = 3268, /**< 远程配置 SNMP */
        REMOTE_CONFIG_EMAIL             = 3270, /**< 远程配置Email */
        /* 报警与通知(3300~3349) */
        VOICE_TALK_START                = 3316, /**< 语音对讲开始 */
        VOICE_TALK_END                  = 3317, /**< 语音对讲结束 */
        /* 系统管理(3350~3399) */
        REMOTE_ACTIVATE_DEVICE          = 3351, /**< 远程激活设备 */
        REMOTE_MAINTENANCE              = 3353, /**< 远程升级 */
        /* 智能功能(3400~3449) */
        REMOTE_CONFIG_ANALYTICS         = 3401, /**< 远程智能分析配置 */
        REMOTE_CREATE_TARGET_DB         = 3410, /**< 远程创建目标比对库 */
        REMOTE_MODIFY_TARGET_DB         = 3411, /**< 远程修改目标比对库 */
        REMOTE_DEL_TARGET_DB            = 3412, /**< 远程删除目标比对库 */
        REMOTE_IMPORT_TARGET_IMG        = 3413, /**< 远程导入目标图片 */
        REMOTE_MODIFY_TARGET_IMG        = 3414, /**< 远程修改目标图片 */
        REMOTE_DEL_TARGET_IMG           = 3415, /**< 远程删除目标图片 */
        REMOTE_TARGET_COMPARE_CONFIG    = 3416, /**< 远程配置目标比对 */
        REMOTE_ALGORITHM_DISPATCH       = 3426, /**< 远程算法包调度 */
        /* 用户与安全(3600~3619) */
        REMOTE_ADD_USER                 = 3600, /**< 远程新增用户 */
        REMOTE_MODIFY_USER              = 3601, /**< 远程修改用户 */
        REMOTE_DEL_USER                 = 3602, /**< 远程删除用户 */
        REMOTE_CONFIG_AUTH_METHOD       = 3603, /**< 远程配置认证方式 */
        REMOTE_CONFIG_SECURITY_SERVICE  = 3604, /**< 远程配置安全服务 */
        REMOTE_CONFIG_ADDR_FILTER       = 3605, /**< 远程配置地址过滤 */
        REMOTE_IMPORT_CLIENT_CERT       = 3606, /**< 远程导入客户端证书 */
        REMOTE_DEL_CLIENT_CERT          = 3607, /**< 远程删除客户端证书 */
        REMOTE_IMPORT_CA_CERT           = 3608, /**< 远程导入 CA 证书 */
        REMOTE_DEL_CA_CERT              = 3609, /**< 远程删除 CA 证书 */
        REMOTE_CONFIG_HTTPS             = 3610, /**< 远程配置 HTTPS */
        REMOTE_CONFIG_QOS               = 3611, /**< 远程配置 QoS */
        /* 系统配置(3620~3629) */
        REMOTE_CONFIG_DEVICE            = 3620, /**< 远程配置设备参数 */
        REMOTE_CONFIG_DEVICE_INFO       = 3621, /**< 远程配置设备基本信息 */
        REMOTE_CONFIG_SMART_PROTOCOL    = 3622, /**< 远程配置智能协议 */
        REMOTE_CONFIG_PERIPHERAL        = 3623, /**< 远程配置外设 */
        REMOTE_CONFIG_TIME              = 3624, /**< 远程配置时间参数 */
        REMOTE_CONFIG_NET_SERVICE       = 3625, /**< 远程配置网络服务 */
        /* 网络配置(3630~3639) */
        REMOTE_CONFIG_TCPIP             = 3630, /**< 远程配置 TCP/IP */
        REMOTE_CONFIG_PORT              = 3631, /**< 远程配置端口 */
        REMOTE_CONFIG_PORT_MAP          = 3632, /**< 远程配置端口映射 */
        REMOTE_CONFIG_PLATFORM          = 3633, /**< 远程配置智能平台 */
        REMOTE_CONFIG_INTEGRATION_PROTO = 3634, /**< 远程配置集成协议 */
        /* 音视频与图像(3640~3649) */
        REMOTE_CONFIG_VIDEO             = 3640, /**< 远程配置视频参数 */
        REMOTE_CONFIG_AUDIO             = 3641, /**< 远程配置音频参数 */
        REMOTE_CONFIG_ROI               = 3642, /**< 远程配置 ROI */
        REMOTE_CONFIG_AREA_CROP         = 3643, /**< 远程配置区域裁剪 */
        REMOTE_CONFIG_IMAGE_DISPLAY     = 3644, /**< 远程配置图像显示参数 */
        REMOTE_CONFIG_OSD               = 3645, /**< 远程配置 OSD */
        REMOTE_CONFIG_VIDEO_COVER       = 3646, /**< 远程配置视频遮盖 */
        REMOTE_CONFIG_IMAGE_SCENE       = 3647, /**< 远程配置图像参数切换 */
        /* 存储与媒体(3670~3679) */
        REMOTE_FORMAT_SD                = 3670, /**< 远程格式化存储卡 */
        REMOTE_CONFIG_RECORD_PLAN       = 3671, /**< 远程配置录像计划 */
        REMOTE_CONFIG_CAPTURE_PLAN      = 3672, /**< 远程配置抓图计划 */
        REMOTE_PLAYBACK                 = 3673, /**< 远程回放 */
        /* 报警配置(3700~3719) */
        REMOTE_CONFIG_MOTION            = 3700, /**< 远程配置移动侦测 */
        REMOTE_CONFIG_OCCLUSION         = 3701, /**< 远程配置遮挡报警 */
        REMOTE_CONFIG_ANOMALY           = 3702, /**< 远程配置异常报警 */
        REMOTE_CONFIG_AUDIO_ALARM_OUTPUT = 3703, /**< 远程配置声音报警输出 */
        REMOTE_CONFIG_ALARM_INPUT       = 3704, /**< 远程配置报警输入 */
        REMOTE_CONFIG_ALARM_OUTPUT      = 3705, /**< 远程配置报警输出 */
        REMOTE_CONFIG_FLASH_ALARM       = 3706, /**< 远程配置闪光报警灯输出 */
        REMOTE_CONFIG_PIR               = 3707, /**< 远程配置 PIR 报警 */
        /* 智能事件配置(3720~3799) */
        REMOTE_CONFIG_LINE_CROSSING     = 3720, /**< 远程配置越界侦测 */
        REMOTE_CONFIG_INTRUSION         = 3721, /**< 远程配置区域入侵侦测 */
        REMOTE_CONFIG_ENTER_REGION      = 3722, /**< 远程配置进入区域侦测 */
        REMOTE_CONFIG_LEAVE_REGION      = 3723, /**< 远程配置离开区域侦测 */
        REMOTE_CONFIG_LOITERING         = 3724, /**< 远程配置徘徊侦测 */
        REMOTE_CONFIG_CROWD_GATHERING   = 3725, /**< 远程配置人员聚集侦测 */
        REMOTE_CONFIG_PARKING           = 3726, /**< 远程配置停车侦测 */
        REMOTE_CONFIG_AUDIO_ANOMALY     = 3727, /**< 远程配置音频异常侦测 */
        REMOTE_CONFIG_SCENE_CHANGE      = 3728, /**< 远程配置场景变更侦测 */
        REMOTE_CONFIG_UNATTENDED_OBJECT = 3729, /**< 远程配置物品遗留侦测 */
        REMOTE_CONFIG_OBJECT_REMOVAL    = 3730, /**< 远程配置物品拿取侦测 */
        REMOTE_CONFIG_FACE_DETECT       = 3731, /**< 远程配置人脸侦测 */
        REMOTE_CONFIG_PET_RECOGNITION   = 3732, /**< 远程配置宠物识别 */
        REMOTE_CONFIG_FENCE_CLIMBING    = 3733, /**< 远程配置翻越围栏识别 */
        REMOTE_CONFIG_LEAVE_POST        = 3734, /**< 远程配置离岗识别 */
        REMOTE_CONFIG_ILLEGAL_LANE_CHANGE = 3735, /**< 远程配置违规变道识别 */
        REMOTE_CONFIG_REVERSE_DIRECTION = 3736, /**< 远程配置逆行识别 */
        REMOTE_CONFIG_NON_MOTOR_INTRUSION = 3737, /**< 远程配置非机动车闯入识别 */
        REMOTE_CONFIG_EMERGENCY_LANE    = 3738, /**< 远程配置应急车道占用识别 */
        REMOTE_CONFIG_PEDESTRIAN_INTRUSION = 3739, /**< 远程配置行人闯入识别 */
        REMOTE_CONFIG_FACE_CAPTURE      = 3740, /**< 远程配置人脸抓拍 */
        REMOTE_CONFIG_FACE_CAPTURE_OVERLAY = 3741, /**< 远程配置人脸抓拍叠加信息 */
#if CAP_AI_PET_LEASH
        REMOTE_CONFIG_PET_LEASH         = 3742, /**< 远程配置人宠共存识别 */
#endif
        /* --------------------操作日志类型(3000~3999)-------------------- */

        /* --------------------信息日志类型(4000~4999)-------------------- */
        /* 系统基础状态(4000~4099) */
        SYSTEM_STATUS         = 4000, /**< 系统运行状态信息 */
        DISK_INFO             = 4001, /**< 本地硬盘信息 */
        NET_DISK_INFO         = 4002, /**< 网络硬盘信息 */
        RAID_INFO             = 4003, /**< raid相关信息 */
        SMART_INFO            = 4004, /**< S.M.A.R.T信息 */
        WORKER_STATUS         = 4005, /**< 工作机信息 */
        DEVICE_RUNTIME        = 4006, /**< 设备运行时长 */
        /* 录像抓图状态(4100~4199) */
        ANR_RECORD_START      = 4100, /**< ANR录像开始 */
        ANR_RECORD_END        = 4101, /**< ANR录像结束 */
        SNAPSHOT_START        = 4102, /**< 开始抓图 */
        RECORD_START          = 4103, /**< 开始录像 */
        SNAPSHOT_STOP         = 4104, /**< 结束抓图 */
        RECORD_STOP           = 4105, /**< 结束录像 */
        EXPIRE_RECORD_DELETED = 4106, /**< 删除过期录像 */
        RECORD_STOP_INFO      = 4107, /**< 停止录像信息 */
        ANR_SCHEDULE_ADD      = 4108, /**< IP通道ANR时间段添加 */
        ANR_SCHEDULE_DEL      = 4109, /**< IP通道ANR时间段删除 */
        /* 网络与连接(4200~4299) */
        DIAL_STATUS           = 4200, /**< 拨号状态 */
        IPC_CONNECTION        = 4201, /**< IPC连接状态 */
        NETWORK_CONNECTED     = 4202, /**< ipc连接 */
        PLATFORM_STATUS       = 4203, /**< 平台信息 */
        IEEE8021X_AUTH_FAILED = 4204, /**< 802.1X认证失败 */
        RE_AUTH_PASSED        = 4205, /**< 二次认证通过 */
        /* 存储操作(4300~4399) */
        DISK_FORMAT_START     = 4300, /**< 硬盘格式化开始 */
        DISK_FORMAT_END       = 4301, /**< 硬盘格式化结束 */
        DATA_REBUILD_START    = 4302, /**< 数据重建开始 */
        DATA_REBUILD_END      = 4303, /**< 数据重建结束 */
        /* 集群与热备(4400~4499) */
        CLUSTER_DEV_ONLINE    = 4400, /**< 集群设备上线 */
        CLUSTER_SERVICE_START = 4401, /**< 集群管理服务启动 */
        CLUSTER_MIGRATION     = 4402, /**< 集群业务迁移 */
        CLUSTER_STATUS        = 4403, /**< 集群状态信息 */
        HOTBACKUP_START       = 4404, /**< 热备机开始备份工作机 */
        HOTBACKUP_STOP        = 4405, /**< 热备机停止备份工作机 */
        /* 智能与识别(4500~4599) */
        SMART_BOARD_STATUS    = 4500, /**< 智能板状态 */
        TARGET_EVENT_NO_IMAGE = 4501, /**< 目标事件（目标侦测&目标抓拍）无图片 */
        /* 其他状态(4600~4699) */
        TIME_SYNC             = 4600, /**< 系统校时 */
#if 0
        EZ_RUNTIME_STATUS     = 4601, /**< 萤石运行状态 */
        EZ_LINKAGE_INFO       = 4602, /**< 萤石联动信息 */
#endif
        OPS_NOT_EXECUTED      = 4603, /**< 运维未执行 */
        /* --------------------信息日志类型(4000~4999)-------------------- */
    } Action_E;

    inline Action_E to_action(Event::Type_E enType, bool bStart)
    {
        switch (enType)
        {
        /* 普通事件 */
        case Event::Type::MOTION_DETECT:
            return bStart ? MOTION_DETECT_START : MOTION_DETECT_STOP;
        case Event::Type::OCCLUSION_DETECT:
            return bStart ? OCCLUSION_DETECT_START : OCCLUSION_DETECT_STOP;
        case Event::Type::ANOMALY_ALARM:
            return bStart ? ANOMALY_ALARM_START : ANOMALY_ALARM_STOP;
        case Event::Type::AUDIO_ALARM:
            return bStart ? AUDIO_ALARM_START : AUDIO_ALARM_STOP;
        case Event::Type::ALARM_INPUT:
            return bStart ? ALARM_INPUT_START : ALARM_INPUT_STOP;
        case Event::Type::ALARM_OUTPUT:
            return bStart ? ALARM_OUTPUT_START : ALARM_OUTPUT_STOP;
        case Event::Type::FLASH_ALARM:
            return bStart ? FLASH_ALARM_START : FLASH_ALARM_STOP;
        case Event::Type::PIR_ALARM:
            return bStart ? PIR_ALARM_START : PIR_ALARM_STOP;
        /* 异常事件 */
        case Event::Type::DISK_FULL:
            return Log::DISK_FULL;
        case Event::Type::DISK_ERROR:
            return Log::DISK_ERROR;
        case Event::Type::NET_BROKEN:
            return Log::NET_BROKEN;
        case Event::Type::IP_CONFLICT:
            return Log::IP_CONFLICT;
        case Event::Type::ILLEGAL_ACCESS:
            return Log::UNAUTHORIZED_ACCESS;
        case Event::Type:: RECORD_ABNORMAL:
            return Log::RECORD_SNAP_ERROR;
        case Event::Type::HARDWARE_ABNORMAL:
            return Log::HARDWARE_ABNORMAL;
        case Event::Type::STREAM_RESOLUTION_LIMIT:
            return RESOLUTION_MISMATCH;
        case Event::Type::VIDEO_SIGNAL_LOSS:
            return VIDEO_LOST;
        /* 周界事件 */
        case Event::Type::LINE_CROSSING:
            return bStart ? LINE_CROSSING_START : LINE_CROSSING_STOP;
        case Event::Type::INTRUSION:
            return bStart ? INTRUSION_START : INTRUSION_STOP;
        case Event::Type::ENTER_REGION:
            return bStart ? ENTER_REGION_START : ENTER_REGION_STOP;
        case Event::Type::LEAVE_REGION:
            return bStart ? LEAVE_REGION_START : LEAVE_REGION_STOP;
        /* Smart事件 */
        case Event::Type::AUDIO_ANOMALY:
            return bStart ? AUDIO_ANOMALY_START : AUDIO_ANOMALY_STOP;
        case Event::Type::AUDIO_SUDDEN_RISE:
            return bStart ? AUDIO_ANOMALY_START : AUDIO_ANOMALY_STOP;
        case Event::Type::AUDIO_SUDDEN_DROP:
            return bStart ? AUDIO_ANOMALY_START : AUDIO_ANOMALY_STOP;
        case Event::Type::SCENE_CHANGE:
            return bStart ? SCENE_CHANGE_START : SCENE_CHANGE_STOP;
        case Event::Type::FACE_DETECT:
            return bStart ? FACE_DETECT_START : FACE_DETECT_STOP;
        case Event::Type::LOITERING_DETECT:
            return bStart ? LOITERING_DETECT_START : LOITERING_DETECT_STOP;
        case Event::Type::CROWD_GATHERING:
            return bStart ? CROWD_GATHERING_START : CROWD_GATHERING_STOP;
        case Event::Type::PARKING_DETECT:
            return bStart ? PARKING_DETECT_START : PARKING_DETECT_STOP;
        case Event::Type::UNATTENDED_OBJECT:
            return bStart ? UNATTENDED_OBJECT_START : UNATTENDED_OBJECT_STOP;
        case Event::Type::OBJECT_REMOVAL:
            return bStart ? OBJECT_REMOVAL_START : OBJECT_REMOVAL_STOP;
        case Event::Type::PET_RECOGNITION:
            return bStart ? PET_RECOGNITION_START : PET_RECOGNITION_STOP;
#if CAP_AI_PET_LEASH
        case Event::Type::PET_LEASH:
            return bStart ? PET_LEASH_START : PET_LEASH_STOP;
#endif
        case Event::Type::FACE_CAPTURE:
            return bStart ? FACE_CAPTURE_START : FACE_CAPTURE_STOP;
#ifdef SCENE_INTELLIGENCE
        /* 行为监管 */
        case Event::Type::SLEEP_ON_DUTY:
            return bStart ? SLEEP_ON_DUTY_START : SLEEP_ON_DUTY_STOP;
        case Event::Type::LEAVE_POST:
            return bStart ? LEAVE_POST_START : LEAVE_POST_STOP;
        case Event::Type::PERSON_FALL_DOWN:
            return bStart ? PERSON_FALL_DOWN_START : PERSON_FALL_DOWN_STOP;
        case Event::Type::FENCE_CLIMBING:
            return bStart ? FENCE_CLIMBING_START : FENCE_CLIMBING_STOP;
        case Event::Type::SMOKING:
            return bStart ? SMOKING_START : SMOKING_STOP;
        case Event::Type::PHONE_USAGE:
            return bStart ? PHONE_USAGE_START : PHONE_USAGE_STOP;
        // case Event::Type::SMOKE_FIRE:
        //     return bStart ? SMOKE_FIRE_START : SMOKE_FIRE_STOP;
        case Event::Type::OPEN_FLAME:
            return bStart ? OPEN_FLAME_START : OPEN_FLAME_STOP;
        case Event::Type::BARE_SOIL:
            return bStart ? BARE_SOIL_START : BARE_SOIL_STOP;
        case Event::Type::PERSON_TRIP:
            return bStart ? PERSON_TRIP_STAR : PERSON_TRIP_STOP;
        case Event::Type::ELECTRIC_VEHICLE_IN_ELEVATOR:
            return bStart ? ELECTRIC_VEHICLE_IN_ELEVATOR_START : ELECTRIC_VEHICLE_IN_ELEVATOR_STOP;
        case Event::Type::MANHOLE_COVER_ABNORMAL:
            return bStart ? MANHOLE_COVER_ABNORMAL_START : MANHOLE_COVER_ABNORMAL_STOP;
        case Event::Type::HOLE_PROTECTION_BAR:
            return bStart ? HOLE_PROTECTION_BAR_START : HOLE_PROTECTION_BAR_STOP;
        case Event::Type::PEDESTRIAN_INTRUSION:
            return bStart ? PEDESTRIAN_INTRUSION_START : PEDESTRIAN_INTRUSION_STOP;
            /* 穿戴规范 */
        case Event::Type::SAFETY_HELMET:
            return bStart ? SAFETY_HELMET_START : SAFETY_HELMET_STOP;
        case Event::Type::REFLECTIVE_CLOTHING:
            return bStart ? REFLECTIVE_CLOTHING_START : REFLECTIVE_CLOTHING_STOP;
        case Event::Type::HIGH_ALTITUDE_SEATBELT:
            return bStart ? HIGH_ALTITUDE_SEATBELT_START : HIGH_ALTITUDE_SEATBELT_STOP;
            /* 交通行为监管 */
        case Event::Type::CONSTRUCTION_OCCUPY_ROAD:
            return bStart ? CONSTRUCTION_OCCUPY_ROAD_START : CONSTRUCTION_OCCUPY_ROAD_STOP;
        case Event::Type::EMERGENCY_LANE_OCCUPANCY:
            return bStart ? EMERGENCY_LANE_OCCUPANCY_START : EMERGENCY_LANE_OCCUPANCY_STOP;
        case Event::Type::REVERSE_DIRECTION:
            return bStart ? REVERSE_DIRECTION_START : REVERSE_DIRECTION_STOP;
        case Event::Type::NON_MOTOR_VEHICLE_INTRUSION:
            return bStart ? NON_MOTOR_VEHICLE_INTRUSION_START : NON_MOTOR_VEHICLE_INTRUSION_STOP;
        case Event::Type::ROAD_PONDING:
            return bStart ? ROAD_PONDING_START : ROAD_PONDING_STOP;
        case Event::Type::CONGESTION:
            return bStart ? CONGESTION_START : CONGESTION_STOP;
        case Event::Type::ILLEGAL_LANE_CHANGE:
            return bStart ? ILLEGAL_LANE_CHANGE_START : ILLEGAL_LANE_CHANGE_STOP;
            /* 属性识别 */
        case Event::Type::PLATE_NUMBER:
            return bStart ? PLATE_NUMBER_START : PLATE_NUMBER_STOP;
        case Event::Type::PEDESTRIAN_ATTRIBUTE:
            return bStart ? PERSON_DETECTION_START : PERSON_DETECTION_STOP;
        case Event::Type::MOTORVEHICLE_ATTRIBUTE:
            return bStart ? MOTORVEHICLE_DETECTION_START : MOTORVEHICLE_DETECTION_STOP;
        case Event::Type::NONMOTORVEHICLE_ATTRIBUTE:
            return bStart ? NONMOTORVEHICLE_DETECTION_START : NONMOTORVEHICLE_DETECTION_STOP;
#endif
#ifdef SCENE_INTELLIGENT_ANALYSIS
        /* 场景智能分析 */
        case Event::Type_E::TEXT_PRESET:
            return Log::TEXT_PRESET_ALARM;
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
        case Event::Type::SMOKE_FIRE:
            return bStart ? SMOKE_FIRE_START : SMOKE_FIRE_STOP;
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
        /* 垃圾识别 */
        case Event::Type::GARBAGE_EXPOSURE:
            return bStart ? GARBAGE_EXPOSURE_START : GARBAGE_EXPOSURE_START;
        case Event::Type::GARBAGE_OVERFLOW:
            return bStart ? GARBAGE_OVERFLOW_START : GARBAGE_OVERFLOW_STOP;
#endif
#if defined CAP_AI_FACE_COMPARE
        /* 人脸比对 */
        case Event::Type::FACE_COMPARE_SUCCESS:
            return bStart ? FACE_COMPARE_SUCCESS_START : FACE_COMPARE_SUCCESS_STOP;
        case Event::Type::FACE_COMPARE_FAIL:
            return bStart ? FACE_COMPARE_FAIL_START :FACE_COMPARE_FAIL_STOP;
#endif
#if CAP_AI_PEOPLE_STATISTICS
        case Event::Type::PEOPLE_FLOW_STATISTICS:
            return bStart ? PEOPLE_FLOW_STATISTICS_START : PEOPLE_FLOW_STATISTICS_STOP;
        case Event::Type::PEOPLE_DENSITY_DETECTION:
            return bStart ? PEOPLE_DENSITY_DETECTION_START : PEOPLE_DENSITY_DETECTION_STOP;
        case Event::Type::PEOPLE_FLOW_STAY_NORMAL:
            return bStart ? PEOPLE_FLOW_STAY_NORMAL_START : PEOPLE_FLOW_STAY_NORMAL_STOP;
        case Event::Type::PEOPLE_FLOW_STAY_MEDIUM:
            return bStart ? PEOPLE_FLOW_STAY_MEDIUM_START : PEOPLE_FLOW_STAY_MEDIUM_STOP;
        case Event::Type::PEOPLE_FLOW_STAY_SEVERE:
            return bStart ? PEOPLE_FLOW_STAY_SEVERE_START : PEOPLE_FLOW_STAY_SEVERE_STOP;
        case Event::Type::PEOPLE_DENSITY_NORMAL:
            return bStart ? PEOPLE_DENSITY_NORMAL_START : PEOPLE_DENSITY_NORMAL_STOP;
        case Event::Type::PEOPLE_DENSITY_MEDIUM:
            return bStart ? PEOPLE_DENSITY_MEDIUM_START : PEOPLE_DENSITY_MEDIUM_STOP;
        case Event::Type::PEOPLE_DENSITY_SEVERE:
            return bStart ? PEOPLE_DENSITY_SEVERE_START : PEOPLE_DENSITY_SEVERE_STOP;
#endif
#if CAP_AI_FACE_RECOGNITION
        case Event::Type::FACE_RECOGNITION:
            return bStart ? FACE_RECOGNITION_START : FACE_RECOGNITION_STOP;
#endif
#ifdef SCENE_INTELLIGENCE
        /* 平安校园 */
        case Event::Type::CHANNEL_OCCUPATION:
            return bStart ? CHANNEL_OCCUPATION_START : CHANNEL_OCCUPATION_STOP;
        case Event::Type::CLIMB_DETECTION:
            return bStart ? CLIMB_DETECTION_START : CLIMB_DETECTION_STOP;
        case Event::Type::DANGER_ZONE_APPROACH:
            return bStart ? DANGER_ZONE_APPROACH_START : DANGER_ZONE_APPROACH_STOP;
        case Event::Type::LONG_TIME_STAY:
            return bStart ? LONG_TIME_STAY_START : LONG_TIME_STAY_STOP;
        case Event::Type::DANGER_ZONE_STAY:
            return bStart ? DANGER_ZONE_STAY_START : DANGER_ZONE_STAY_STOP;
        case Event::Type::KEY_AREA_ABNORMAL_STAY:
            return bStart ? KEY_AREA_ABNORMAL_STAY_START : KEY_AREA_ABNORMAL_STAY_STOP;
        case Event::Type::ROOFTOP_STAY:
            return bStart ? ROOFTOP_STAY_START : ROOFTOP_STAY_STOP;
        case Event::Type::OPEN_FLAME_LEAVE:
            return bStart ? OPEN_FLAME_LEAVE_START : OPEN_FLAME_LEAVE_STOP;
        case Event::Type::FIRE_EQUIPMENT_ABNORMAL:
            return bStart ? FIRE_EQUIPMENT_ABNORMAL_START : FIRE_EQUIPMENT_ABNORMAL_STOP;
        case Event::Type::QUEUE_CROWDING:
            return bStart ? QUEUE_CROWDING_START : QUEUE_CROWDING_STOP;
        case Event::Type::KITCHEN_UNRELATED_PERSON_ENTRY:
            return bStart ? KITCHEN_UNRELATED_PERSON_ENTRY_START : KITCHEN_UNRELATED_PERSON_ENTRY_STOP;
        case Event::Type::ACCESS_CONTROL_ABNORMAL_PASSAGE:
            return bStart ? ACCESS_CONTROL_ABNORMAL_PASSAGE_START : ACCESS_CONTROL_ABNORMAL_PASSAGE_STOP;
        case Event::Type::SOCIAL_RELATIONSHIP_ANALYSIS:
            return bStart ? SOCIAL_RELATIONSHIP_ANALYSIS_START : SOCIAL_RELATIONSHIP_ANALYSIS_STOP;
        case Event::Type::KITCHEN_CLOTHING_COMPLIANCE:
            return bStart ? KITCHEN_CLOTHING_COMPLIANCE_START : KITCHEN_CLOTHING_COMPLIANCE_STOP;
        case Event::Type::MOUSE_INFESTATION:
            return bStart ? MOUSE_INFESTATION_START : MOUSE_INFESTATION_STOP;
        case Event::Type::FIGHT_DETECTION:
            return bStart ? FIGHT_DETECTION_START : FIGHT_DETECTION_STOP;
#ifdef CAP_SCENE_SAFE_CAMPUS
        case Event::Type::KITCHEN_CLEANING_CLOTHING_COMPLIANCE:
            return bStart ? KITCHEN_CLEANING_CLOTHING_COMPLIANCE_START : KITCHEN_CLEANING_CLOTHING_COMPLIANCE_STOP;
        case Event::Type::CORRIDOR_CROWDING:
            return bStart ? CORRIDOR_CROWDING_START : CORRIDOR_CROWDING_STOP;
#endif
#endif
        default:
            return UNDEFINED;
        }
    }

    inline std::string to_string(Action_E action)
    {
        switch (action)
        {
        /* --------------------报警日志类型-------------------- */
        /* 普通事件 */
        case MOTION_DETECT_START:     return "移动侦测开始";
        case MOTION_DETECT_STOP:      return "移动侦测结束";
        case OCCLUSION_DETECT_START:  return "遮挡侦测开始";
        case OCCLUSION_DETECT_STOP:   return "遮挡侦测结束";
        case ANOMALY_ALARM_START:     return "异常报警开始";
        case ANOMALY_ALARM_STOP:      return "异常报警结束";
        case AUDIO_ALARM_START:       return "声音报警开始";
        case AUDIO_ALARM_STOP:        return "声音报警结束";
        case ALARM_INPUT_START:       return "报警输入开始";
        case ALARM_INPUT_STOP:        return "报警输入结束";
        case ALARM_OUTPUT_START:      return "报警输出开始";
        case ALARM_OUTPUT_STOP:       return "报警输出结束";
        case FLASH_ALARM_START:       return "闪光灯报警开始";
        case FLASH_ALARM_STOP:        return "闪光灯报警结束";
        case PIR_ALARM_START:         return "PIR 红外感应报警开始";
        case PIR_ALARM_STOP:          return "PIR 红外感应报警结束";
        /* 周界事件 */
        case LINE_CROSSING_START:     return "越界侦测开始";
        case LINE_CROSSING_STOP:      return "越界侦测结束";
        case INTRUSION_START:         return "区域入侵侦测开始";
        case INTRUSION_STOP:          return "区域入侵侦测结束";
        case ENTER_REGION_START:      return "进入区域侦测开始";
        case ENTER_REGION_STOP:       return "进入区域侦测结束";
        case LEAVE_REGION_START:      return "离开区域侦测开始";
        case LEAVE_REGION_STOP:       return "离开区域侦测结束";
        /* Smart事件 */
        case AUDIO_ANOMALY_START:     return "音频输入异常开始";
        case AUDIO_ANOMALY_STOP:      return "音频输入异常结束";
        case SCENE_CHANGE_START:      return "场景变更侦测开始";
        case SCENE_CHANGE_STOP:       return "场景变更侦测结束";
        case FACE_DETECT_START:       return "人脸侦测开始";
        case FACE_DETECT_STOP:        return "人脸侦测结束";
        case LOITERING_DETECT_START:  return "徘徊侦测开始";
        case LOITERING_DETECT_STOP:   return "徘徊侦测结束";
        case CROWD_GATHERING_START:   return "人员聚集侦测开始";
        case CROWD_GATHERING_STOP:    return "人员聚集侦测结束";
        case PARKING_DETECT_START:    return "停车侦测开始";
        case PARKING_DETECT_STOP:     return "停车侦测结束";
        case UNATTENDED_OBJECT_START: return "物品遗留侦测开始";
        case UNATTENDED_OBJECT_STOP:  return "物品遗留侦测结束";
        case OBJECT_REMOVAL_START:    return "物品拿取侦测开始";
        case OBJECT_REMOVAL_STOP:     return "物品拿取侦测结束";
        case PET_RECOGNITION_START:   return "宠物识别侦测开始";
        case PET_RECOGNITION_STOP:    return "宠物识别侦测结束";
#if CAP_AI_PET_LEASH
        case PET_LEASH_START:         return "人宠共存识别开始";
        case PET_LEASH_STOP:          return "人宠共存识别结束";
#endif
        case FACE_CAPTURE_START:      return "人脸抓拍侦测开始";
        case FACE_CAPTURE_STOP:       return "人脸抓拍侦测结束";
#ifdef SCENE_INTELLIGENCE
        /* 行为监管 */
        case SLEEP_ON_DUTY_START:     return "睡岗识别开始";
        case SLEEP_ON_DUTY_STOP:      return "睡岗识别结束";
        case LEAVE_POST_START:        return "离岗识别开始";
        case LEAVE_POST_STOP:         return "离岗识别结束";
        case PERSON_FALL_DOWN_START:  return "人员倒地识别开始";
        case PERSON_FALL_DOWN_STOP:   return "人员倒地识别结束";
        case FENCE_CLIMBING_START:    return "翻越围栏识别开始";
        case FENCE_CLIMBING_STOP:     return "翻越围栏识别结束";
        case SMOKING_START:           return "抽烟识别开始";
        case SMOKING_STOP:            return "抽烟识别结束";
        case PHONE_USAGE_START:       return "玩手机识别开始";
        case PHONE_USAGE_STOP:        return "玩手机识别结束";
        // case SMOKE_FIRE_START:        return "烟火识别开始";
        // case SMOKE_FIRE_STOP:         return "烟火识别结束";
        case OPEN_FLAME_START:        return "明火识别开始";
        case OPEN_FLAME_STOP:         return "明火识别结束";
        case BARE_SOIL_START:         return "黄土裸露识别开始";
        case BARE_SOIL_STOP:          return "黄土裸露识别结束";
        case PERSON_TRIP_STAR:        return "摔倒识别开始";
        case PERSON_TRIP_STOP:        return "摔倒识别结束";
        case ELECTRIC_VEHICLE_IN_ELEVATOR_START:    return "电瓶车进电梯识别开始";
        case ELECTRIC_VEHICLE_IN_ELEVATOR_STOP:     return "电瓶车进电梯识别结束";
        case MANHOLE_COVER_ABNORMAL_START:          return "井盖异常检测开始";
        case MANHOLE_COVER_ABNORMAL_STOP:           return "井盖异常检测结束";
        case HOLE_PROTECTION_BAR_START:             return "洞口防护栏识别开始";
        case HOLE_PROTECTION_BAR_STOP:              return "洞口防护栏识别结束";
        case PEDESTRIAN_INTRUSION_START:            return "行人闯入识别开始";
        case PEDESTRIAN_INTRUSION_STOP:             return "行人闯入识别结束";
        /* 穿戴规范 */
        case SAFETY_HELMET_START:                   return "安全帽识别开始";
        case SAFETY_HELMET_STOP:                    return "安全帽识别结束";
        case REFLECTIVE_CLOTHING_START:             return "反光衣识别开始";
        case REFLECTIVE_CLOTHING_STOP:              return "反光衣识别结束";
        case HIGH_ALTITUDE_SEATBELT_START:          return "高空安全带识别开始";
        case HIGH_ALTITUDE_SEATBELT_STOP:           return "高空安全带识别结束";
        /* 交通行为监管 */
        case CONSTRUCTION_OCCUPY_ROAD_START:        return "施工占道识别开始";
        case CONSTRUCTION_OCCUPY_ROAD_STOP:         return "施工占道识别结束";
        case EMERGENCY_LANE_OCCUPANCY_START:        return "应急车道占用识别开始";
        case EMERGENCY_LANE_OCCUPANCY_STOP:         return "应急车道占用识别结束";
        case REVERSE_DIRECTION_START:               return "逆行识别开始";
        case REVERSE_DIRECTION_STOP:                return "逆行识别结束";
        case NON_MOTOR_VEHICLE_INTRUSION_START:     return "非机动车闯入识别开始";
        case NON_MOTOR_VEHICLE_INTRUSION_STOP:      return "非机动车闯入识别结束";
        case ROAD_PONDING_START:                    return "道路积水识别开始";
        case ROAD_PONDING_STOP:                     return "道路积水识别结束";
        case CONGESTION_START:                      return "拥堵识别开始";
        case CONGESTION_STOP:                       return "拥堵识别结束";
        case ILLEGAL_LANE_CHANGE_START:             return "违规变道识别开始";
        case ILLEGAL_LANE_CHANGE_STOP:              return "违规变道识别结束";
        /*属性识别*/
        case PLATE_NUMBER_START:                    return "车牌识别开始";
        case PLATE_NUMBER_STOP:                     return "车牌识别结束";
        case PERSON_DETECTION_START:                return "行人识别开始";
        case PERSON_DETECTION_STOP:                 return "行人识别结束";
        case MOTORVEHICLE_DETECTION_START:          return "机动车识别开始";
        case MOTORVEHICLE_DETECTION_STOP:           return "机动车识别结束";
        case NONMOTORVEHICLE_DETECTION_START:       return "非机动车识别开始";
        case NONMOTORVEHICLE_DETECTION_STOP:        return "非机动车识别结束";
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
        case SMOKE_FIRE_START:        return "烟火识别开始";
        case SMOKE_FIRE_STOP:         return "烟火识别结束";
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
        case GARBAGE_EXPOSURE_START: return "垃圾暴露识别开始";
        case GARBAGE_EXPOSURE_STOP: return "垃圾暴露识别结束";
        case GARBAGE_OVERFLOW_START: return "垃圾满溢识别开始";
        case GARBAGE_OVERFLOW_STOP: return "垃圾满溢识别结束"; 
#endif
#if defined CAP_AI_FACE_COMPARE
        case FACE_COMPARE_SUCCESS_START: return "人脸比对成功开始";
        case FACE_COMPARE_SUCCESS_STOP: return "人脸比对成功结束";
        case FACE_COMPARE_FAIL_START: return "人脸比对失败开始";
        case FACE_COMPARE_FAIL_STOP: return "人脸比对失败结束"; 
#endif
#if CAP_AI_PEOPLE_STATISTICS
        case PEOPLE_FLOW_STATISTICS_START: return "人流统计开始";
        case PEOPLE_FLOW_STATISTICS_STOP: return "人流统计结束";
        case PEOPLE_DENSITY_DETECTION_START: return "人员密度检测开始";
        case PEOPLE_DENSITY_DETECTION_STOP: return "人员密度检测结束";
        case PEOPLE_FLOW_STAY_NORMAL_START: return "人流统计-滞留人数普通报警开始";
        case PEOPLE_FLOW_STAY_NORMAL_STOP: return "人流统计-滞留人数普通报警结束";
        case PEOPLE_FLOW_STAY_MEDIUM_START: return "人流统计-滞留人数中度报警开始";
        case PEOPLE_FLOW_STAY_MEDIUM_STOP: return "人流统计-滞留人数中度报警结束";
        case PEOPLE_FLOW_STAY_SEVERE_START: return "人流统计-滞留人数严重报警开始";
        case PEOPLE_FLOW_STAY_SEVERE_STOP: return "人流统计-滞留人数严重报警结束";
        case PEOPLE_DENSITY_NORMAL_START: return "人员密度检测-普通报警开始";
        case PEOPLE_DENSITY_NORMAL_STOP: return "人员密度检测-普通报警结束";
        case PEOPLE_DENSITY_MEDIUM_START: return "人员密度检测-中度报警开始";
        case PEOPLE_DENSITY_MEDIUM_STOP: return "人员密度检测-中度报警结束";
        case PEOPLE_DENSITY_SEVERE_START: return "人员密度检测-严重报警开始";
        case PEOPLE_DENSITY_SEVERE_STOP: return "人员密度检测-严重报警结束";
#endif

#ifdef SCENE_INTELLIGENT_ANALYSIS
        /*大模型场景智能分析*/
        case TEXT_PRESET_ALARM:                    return "AI文字预设任务符合条件";
#endif

#if CAP_AI_FACE_RECOGNITION
        case FACE_RECOGNITION_START: return "人脸识别开始";
        case FACE_RECOGNITION_STOP: return "人脸识别结束";
#endif
#ifdef SCENE_INTELLIGENCE
        /*平安校园*/
        case CHANNEL_OCCUPATION_START:       return "通道占用识别开始";
        case CHANNEL_OCCUPATION_STOP:        return "通道占用识别结束";
        case CLIMB_DETECTION_START:          return "攀爬识别开始";
        case CLIMB_DETECTION_STOP:           return "攀爬识别结束";
        case DANGER_ZONE_APPROACH_START:     return "危险区域靠近开始";
        case DANGER_ZONE_APPROACH_STOP:      return "危险区域靠近结束";
        case LONG_TIME_STAY_START:           return "长时间滞留开始";
        case LONG_TIME_STAY_STOP:            return "长时间滞留结束";
        case DANGER_ZONE_STAY_START:         return "危险区域滞留开始";
        case DANGER_ZONE_STAY_STOP:          return "危险区域滞留结束";
        case KEY_AREA_ABNORMAL_STAY_START:   return "重点区域异常滞留开始";
        case KEY_AREA_ABNORMAL_STAY_STOP:    return "重点区域异常滞留结束";
        case ROOFTOP_STAY_START:             return "天台滞留开始";
        case ROOFTOP_STAY_STOP:              return "天台滞留结束";
        case OPEN_FLAME_LEAVE_START:         return "明火离人识别开始";
        case OPEN_FLAME_LEAVE_STOP:          return "明火离人识别结束";
        case FIRE_EQUIPMENT_ABNORMAL_START:  return "消防设施异常开始";
        case FIRE_EQUIPMENT_ABNORMAL_STOP:   return "消防设施异常结束";
        case QUEUE_CROWDING_START:           return "排队拥堵识别开始";
        case QUEUE_CROWDING_STOP:            return "排队拥堵识别结束";
        case KITCHEN_UNRELATED_PERSON_ENTRY_START:  return "后厨无关人员进入开始";
        case KITCHEN_UNRELATED_PERSON_ENTRY_STOP:   return "后厨无关人员进入结束";
        case ACCESS_CONTROL_ABNORMAL_PASSAGE_START: return "门禁异常通行开始";
        case ACCESS_CONTROL_ABNORMAL_PASSAGE_STOP:  return "门禁异常通行结束";
        case SOCIAL_RELATIONSHIP_ANALYSIS_START:    return "社交关系分析开始";
        case SOCIAL_RELATIONSHIP_ANALYSIS_STOP:     return "社交关系分析结束";
        case KITCHEN_CLOTHING_COMPLIANCE_START:     return "后厨穿戴规范开始";
        case KITCHEN_CLOTHING_COMPLIANCE_STOP:      return "后厨穿戴规范结束";
        case MOUSE_INFESTATION_START:               return "鼠患识别开始";
        case MOUSE_INFESTATION_STOP:                return "鼠患识别结束";
        case FIGHT_DETECTION_START:                 return "打架斗殴检测开始";
        case FIGHT_DETECTION_STOP:                  return "打架斗殴检测结束";
#ifdef CAP_SCENE_SAFE_CAMPUS
        case KITCHEN_CLEANING_CLOTHING_COMPLIANCE_START: return "后厨清洗穿戴规范开始";
        case KITCHEN_CLEANING_CLOTHING_COMPLIANCE_STOP: return "后厨清洗穿戴规范结束";
        case CORRIDOR_CROWDING_START: return "楼道拥挤开始";
        case CORRIDOR_CROWDING_STOP: return "楼道拥挤结束";
#endif
#endif
        /* 剩余部分报警日志需实现后在这里添加 */
        /* --------------------报警日志类型-------------------- */

        /* --------------------异常日志类型-------------------- */
        /* 硬盘异常 */
        case DISK_FULL:                  return "硬盘满";
        case DISK_ERROR:                 return "硬盘错误";
        case DATA_DISK_ERROR:            return "数据盘错误";
        case DISK_HIGH_TEMP:             return "硬盘高温";
        case DISK_LOW_TEMP:              return "硬盘低温";
        case DISK_BAD_BLOCK:             return "硬盘坏块";
        case DISK_SHOCK:                 return "硬盘撞击";
        case DISK_CRITICAL_FAILURE:      return "硬盘严重故障";
        case DISK_SHM_ABNORMAL:          return "硬盘SHM检测异常";
        case CLUSTER_DISK_FULL:          return "集群硬盘满";
        case LOG_DISK_ABNORMAL:          return "日志盘异常";
        case SSD_ABNORMAL:               return "SSD异常";
        case SSD_TEMP_ABNORMAL:          return "SSD温度异常";
        case SSD_LIFE_ABNORMAL:          return "SSD寿命异常";
        /* 网络通信异常 */
        case NET_BROKEN:                 return "网络断开";
        case IP_CONFLICT:                return "IP冲突";
        case IPC_IP_CONFLICT:            return "IPC IP地址冲突";
        case IPC_OFFLINE:                return "IP Camera未链接";
        case DEVICE_OFFLINE:             return "设备掉线";
        case SUBSTREAM_CONNECT_FAIL:     return "ip通道子码流连接失败";
        case PORT_ABNORMAL:              return "端口异常";
        case CLOUD_STORAGE_ABNORMAL:     return "云存储异常";
        case DATA_UPLOAD_ABNORMAL:       return "数据上传异常";
        /* 电源与硬件 */
        case POE_POWER_ABNORMAL:         return "PoE供电异常";
        case IPC_REBOOT_ABNORMAL:        return "IPC异常重启";
        case POC_ABNORMAL:               return "POC模块异常";
        case HARDWARE_ABNORMAL:          return "配件版异常";
        case HOT_STANDBY_ABNORMAL:       return "热备异常";
        /* 视频流异常 */
        case VIDEO_LOST:                 return "视频信号丢失";
        case VIDEO_SIGNAL_ABNORMAL:      return "视频信号异常";
        case CAMERA_VIEW_ABNORMAL:       return "相机画面异常";
        case RESOLUTION_MISMATCH:        return "前端/录像分辨率不匹配";
        case VIDEO_FORMAT_MISMATCH:      return "视频输入/输出制式不匹配";
        case ENCODE_PARAM_ABNORMAL:      return "编码参数异常";
        case STREAM_CAUSED_SNAP_FAIL:    return "码流异常导致定时抓图失败";
        /* 录像抓图异常 */
        case RECORD_SNAP_ERROR:          return "录像/抓图异常";
        case SNAPSHOT_FAIL:              return "抓图失败";
        case RECORD_BUFFER_OVERFLOW:     return "录像缓冲区溢出";
        case OVERLOAD_CAUSED_SNAP_FAIL:  return "超出性能导致定时抓图失败";
        case RECORD_CYCLE_INSUFFICIENT:  return "录像周期不足";
        case ANR_RECORD_ABNORMAL:        return "ANR录像异常";
        /* 智能分析 */
        case INTELLIGENT_SYS_ABNORMAL:   return "智能系统运行异常";
        case INTELLIGENT_SCENE_ABNORMAL: return "智能分析场景异常";
        case INTELLIGENT_SYNC_ABNORMAL:  return "智能系统同步异常";
        case TARGET_SNAP_OVERFLOW:       return "目标抓拍码流分辨率超限";
        case SMD_STREAM_OVERFLOW:        return "SMD码流分辨率超限";
        case MOTION_STREAM_OVERFLOW:     return "移动侦测码流分辨率超限";
        case SAFETY_HELMET_ABNORMAL:     return "安全帽检测异常";
        /* 安全与访问 */
        case UNAUTHORIZED_ACCESS:        return "非法访问";
        case PASSWORD_SYNC_ABNORMAL:     return "密码同步异常";
        case ALARM_DEPLOY_FAIL:          return "IP通道报警布防失败";
        case ALARM_UPLOAD_FAIL:          return "报警上传失败";
        case VCA_PIC_UPLOAD_ABNORMAL:    return "VCA图片上传显示异常";
        case REPEATED_LOGIN:             return "同一ip重复登陆";
        /* 系统级异常 */
        case IPC_MIGRATION_FAIL:         return "IPC迁移失败";
        case CLUSTER_CONFIG_FAIL:        return "集群内设备配置失败";
        case DIAL_ABNORMAL:              return "拨号异常";
        case CHANNEL_MOTION_ABNORMAL:    return "IP通道移动侦测智能分析异常";
#if 0
        /* 萤石服务 */
        case EZ_OFFLINE_ABNORMAL:        return "萤石下线异常";
        case EZ_UPGRADE_ABNORMAL:        return "萤石升级异常";
        case EZ_OPERATION_ABNORMAL:      return "萤石操作异常";
#endif
        case TIME_SYNC_ABNORMAL:         return "时间同步异常";
        /* --------------------异常日志类型-------------------- */

        /* --------------------操作日志类型-------------------- */
        /* 基础操作(3000~3049) */
        case REMOTE_LOGIN:              return "远程登录";
        case REMOTE_LOGOUT:             return "远程注销";
        case LOCAL_STARTUP:             return "开机";
        case REMOTE_REBOOT:             return "远程重启";
        /* 配置管理(3050~3099) */
        case REMOTE_IMPORT_CONFIG:      return "远程导入配置文件";
        case REMOTE_EXPORT_CONFIG:      return "远程导出配置文件";
        case REMOTE_SIMPLE_RESET:       return "远程恢复默认参数";
        case REMOTE_FACTORY_RESET:      return "远程恢复出厂设置";
        case REMOTE_RESET_LOGIN_PWD:    return "远程重置登录密码";
        /* 媒体操作(3200~3249) */
        case REMOTE_START_RECORDING:    return "远程启动录像";
        case REMOTE_STOP_RECORDING:     return "远程停止录像";
        case REMOTE_START_SNAPSHOT:     return "远程手动抓图";
        case REMOTE_BACKUP_IMAGES:      return "远程下载图片";
        case REMOTE_BACKUP_RECORDS:     return "远程下载录像";
        case REMOTE_PTZ_CTRL:           return "远程云台控制";
        /* 网络通信(3250~3299) */
        case REMOTE_SET_DIAL_PARAM:     return "远程配置无线拨号";
        case REMOTE_CONFIG_SIP_SERVER:  return "远程配置SIP";
        case REMOTE_MANUAL_TIME_SYNC:   return "远程手动校时";
        case REMOTE_CONFIG_SNMP:        return "远程配置 SNMP";
        case REMOTE_CONFIG_EMAIL:       return "远程配置Email";
        /* 报警与通知(3300~3349) */
        case VOICE_TALK_START:          return "语音对讲开始";
        case VOICE_TALK_END:            return "语音对讲结束";
        /* 系统管理(3350~3399) */
        case REMOTE_ACTIVATE_DEVICE:    return "远程激活设备";
        case REMOTE_MAINTENANCE:        return "远程升级";
        /* 智能功能(3400~3449) */
        case REMOTE_CONFIG_ANALYTICS:   return "远程智能分析配置";
        case REMOTE_CREATE_TARGET_DB:   return "远程创建目标比对库";
        case REMOTE_MODIFY_TARGET_DB:   return "远程修改目标比对库";
        case REMOTE_DEL_TARGET_DB:      return "远程删除目标比对库";
        case REMOTE_IMPORT_TARGET_IMG:  return "远程导入目标图片";
        case REMOTE_MODIFY_TARGET_IMG:  return "远程修改目标图片";
        case REMOTE_DEL_TARGET_IMG:     return "远程删除目标图片";
        case REMOTE_TARGET_COMPARE_CONFIG:  return "远程配置目标比对";
        case REMOTE_ALGORITHM_DISPATCH:  return "远程算法包调度";
        /* 用户与安全(3600~3619) */
        case REMOTE_ADD_USER:           return "远程新增用户";
        case REMOTE_MODIFY_USER:        return "远程修改用户";
        case REMOTE_DEL_USER:           return "远程删除用户";
        case REMOTE_CONFIG_AUTH_METHOD:  return "远程配置认证方式";
        case REMOTE_CONFIG_SECURITY_SERVICE:  return "远程配置安全服务";
        case REMOTE_CONFIG_ADDR_FILTER:  return "远程配置地址过滤";
        case REMOTE_IMPORT_CLIENT_CERT:  return "远程导入客户端证书";
        case REMOTE_DEL_CLIENT_CERT:    return "远程删除客户端证书";
        case REMOTE_IMPORT_CA_CERT:     return "远程导入 CA 证书";
        case REMOTE_DEL_CA_CERT:        return "远程删除 CA 证书";
        case REMOTE_CONFIG_HTTPS:       return "远程配置 HTTPS";
        case REMOTE_CONFIG_QOS:         return "远程配置 QoS";
        /* 系统配置(3620~3629) */
        case REMOTE_CONFIG_DEVICE:      return "远程配置设备参数";
        case REMOTE_CONFIG_DEVICE_INFO:  return "远程配置设备基本信息";
        case REMOTE_CONFIG_SMART_PROTOCOL:  return "远程配置智能协议";
        case REMOTE_CONFIG_PERIPHERAL:  return "远程配置外设";
        case REMOTE_CONFIG_TIME:        return "远程配置时间参数";
        case REMOTE_CONFIG_NET_SERVICE:  return "远程配置网络服务";
        /* 网络配置(3630~3639) */
        case REMOTE_CONFIG_TCPIP:       return "远程配置 TCP/IP";
        case REMOTE_CONFIG_PORT:        return "远程配置端口";
        case REMOTE_CONFIG_PORT_MAP:    return "远程配置端口映射";
        case REMOTE_CONFIG_PLATFORM:    return "远程配置智能平台";
        case REMOTE_CONFIG_INTEGRATION_PROTO:  return "远程配置集成协议";
        /* 音视频与图像(3640~3649) */
        case REMOTE_CONFIG_VIDEO:       return "远程配置视频参数";
        case REMOTE_CONFIG_AUDIO:       return "远程配置音频参数";
        case REMOTE_CONFIG_ROI:         return "远程配置 ROI";
        case REMOTE_CONFIG_AREA_CROP:   return "远程配置区域裁剪";
        case REMOTE_CONFIG_IMAGE_DISPLAY:  return "远程配置图像显示参数";
        case REMOTE_CONFIG_OSD:         return "远程配置 OSD";
        case REMOTE_CONFIG_VIDEO_COVER:  return "远程配置视频遮盖";
        case REMOTE_CONFIG_IMAGE_SCENE:  return "远程配置图像参数切换";
        /* 存储与媒体(3670~3679) */
        case REMOTE_FORMAT_SD:          return "远程格式化存储卡";
        case REMOTE_CONFIG_RECORD_PLAN:  return "远程配置录像计划";
        case REMOTE_CONFIG_CAPTURE_PLAN:  return "远程配置抓图计划";
        case REMOTE_PLAYBACK:           return "远程回放";
        /* 报警配置(3700~3719) */
        case REMOTE_CONFIG_MOTION:      return "远程配置移动侦测";
        case REMOTE_CONFIG_OCCLUSION:   return "远程配置遮挡报警";
        case REMOTE_CONFIG_ANOMALY:     return "远程配置异常报警";
        case REMOTE_CONFIG_AUDIO_ALARM_OUTPUT:  return "远程配置声音报警输出";
        case REMOTE_CONFIG_ALARM_INPUT:  return "远程配置报警输入";
        case REMOTE_CONFIG_ALARM_OUTPUT:  return "远程配置报警输出";
        case REMOTE_CONFIG_FLASH_ALARM:  return "远程配置闪光报警灯输出";
        case REMOTE_CONFIG_PIR:         return "远程配置 PIR 报警";
        /* 智能事件配置(3720~3799) */
        case REMOTE_CONFIG_LINE_CROSSING:  return "远程配置越界侦测";
        case REMOTE_CONFIG_INTRUSION:   return "远程配置区域入侵侦测";
        case REMOTE_CONFIG_ENTER_REGION:  return "远程配置进入区域侦测";
        case REMOTE_CONFIG_LEAVE_REGION:  return "远程配置离开区域侦测";
        case REMOTE_CONFIG_LOITERING:   return "远程配置徘徊侦测";
        case REMOTE_CONFIG_CROWD_GATHERING:  return "远程配置人员聚集侦测";
        case REMOTE_CONFIG_PARKING:     return "远程配置停车侦测";
        case REMOTE_CONFIG_AUDIO_ANOMALY:  return "远程配置音频异常侦测";
        case REMOTE_CONFIG_SCENE_CHANGE:  return "远程配置场景变更侦测";
        case REMOTE_CONFIG_UNATTENDED_OBJECT:  return "远程配置物品遗留侦测";
        case REMOTE_CONFIG_OBJECT_REMOVAL:  return "远程配置物品拿取侦测";
        case REMOTE_CONFIG_FACE_DETECT:  return "远程配置人脸侦测";
        case REMOTE_CONFIG_PET_RECOGNITION:  return "远程配置宠物识别";
#if CAP_AI_PET_LEASH
        case REMOTE_CONFIG_PET_LEASH:  return "远程配置人宠共存识别";
#endif
        case REMOTE_CONFIG_FENCE_CLIMBING:  return "远程配置翻越围栏识别";
        case REMOTE_CONFIG_LEAVE_POST:  return "远程配置离岗识别";
        case REMOTE_CONFIG_ILLEGAL_LANE_CHANGE:  return "远程配置违规变道识别";
        case REMOTE_CONFIG_REVERSE_DIRECTION:  return "远程配置逆行识别";
        case REMOTE_CONFIG_NON_MOTOR_INTRUSION:  return "远程配置非机动车闯入识别";
        case REMOTE_CONFIG_EMERGENCY_LANE:  return "远程配置应急车道占用识别";
        case REMOTE_CONFIG_PEDESTRIAN_INTRUSION:  return "远程配置行人闯入识别";
        case REMOTE_CONFIG_FACE_CAPTURE:  return "远程配置人脸抓拍";
        case REMOTE_CONFIG_FACE_CAPTURE_OVERLAY:  return "远程配置人脸抓拍叠加信息";
        /* --------------------操作日志类型-------------------- */

        /* --------------------信息日志类型-------------------- */
        /* 系统基础状态 */
        case SYSTEM_STATUS:         return "系统运行状态信息";
        case DISK_INFO:             return "本地硬盘信息";
        case NET_DISK_INFO:         return "网络硬盘信息";
        case RAID_INFO:             return "raid相关信息";
        case SMART_INFO:            return "S.M.A.R.T信息";
        case WORKER_STATUS:         return "工作机信息";
        case DEVICE_RUNTIME:        return "设备运行时长";
        /* 录像抓图状态 */
        case ANR_RECORD_START:      return "ANR录像开始";
        case ANR_RECORD_END:        return "ANR录像结束";
        case SNAPSHOT_START:        return "开始抓图";
        case RECORD_START:          return "开始录像";
        case SNAPSHOT_STOP:         return "结束抓图";
        case RECORD_STOP:           return "结束录像";
        case EXPIRE_RECORD_DELETED: return "删除过期录像";
        case RECORD_STOP_INFO:      return "停止录像信息";
        case ANR_SCHEDULE_ADD:      return "IP通道ANR时间段添加";
        case ANR_SCHEDULE_DEL:      return "IP通道ANR时间段删除";
        /* 网络与连接 */
        case DIAL_STATUS:           return "拨号状态";
        case IPC_CONNECTION:        return "IPC连接状态";
        case NETWORK_CONNECTED:     return "ipc连接";
        case PLATFORM_STATUS:       return "平台信息";
        case IEEE8021X_AUTH_FAILED: return "802.1X认证失败";
        case RE_AUTH_PASSED:        return "二次认证通过";
        /* 存储操作 */
        case DISK_FORMAT_START:     return "硬盘格式化开始";
        case DISK_FORMAT_END:       return "硬盘格式化结束";
        case DATA_REBUILD_START:    return "数据重建开始";
        case DATA_REBUILD_END:      return "数据重建结束";
        /* 集群与热备 */
        case CLUSTER_DEV_ONLINE:    return "集群设备上线";
        case CLUSTER_SERVICE_START: return "集群管理服务启动";
        case CLUSTER_MIGRATION:     return "集群业务迁移";
        case CLUSTER_STATUS:        return "集群状态信息";
        case HOTBACKUP_START:       return "热备机开始备份工作机";
        case HOTBACKUP_STOP:        return "热备机停止备份工作机";
        /* 智能与识别 */
        case SMART_BOARD_STATUS:    return "智能板状态";
        case TARGET_EVENT_NO_IMAGE: return "目标事件（目标侦测&目标抓拍）无图片";
        /* 其他状态 */
        case TIME_SYNC:             return "系统校时";
#if 0
        case EZ_RUNTIME_STATUS:     return "萤石运行状态";
        case EZ_LINKAGE_INFO:       return "萤石联动信息";
#endif
        case OPS_NOT_EXECUTED:      return "运维未执行";
        /* --------------------信息日志类型-------------------- */

        default:return "未知";
        }
    }

    /**
    * @brief 日志次类型名称（按设备语言输出）
    * @param action 日志次类型
    * @param bEnglish true=英文，false=中文
    * @return 对应语言的日志次类型名称
    */
    inline std::string to_string(Action_E action, bool bEnglish)
    {
        if (!bEnglish)
        {
            return to_string(action);
        }
        switch (action)
        {
        /* --------------------报警日志类型-------------------- */
        /* 普通事件 */
        case MOTION_DETECT_START: return "Motion Detection Started";
        case MOTION_DETECT_STOP: return "Motion Detection Ended";
        case OCCLUSION_DETECT_START: return "Tampering Detection Started";
        case OCCLUSION_DETECT_STOP: return "Tampering Detection Ended";
        case ANOMALY_ALARM_START: return "Exception Alarm Started";
        case ANOMALY_ALARM_STOP: return "Exception Alarm Ended";
        case AUDIO_ALARM_START: return "Audio Alarm Started";
        case AUDIO_ALARM_STOP: return "Audio Alarm Ended";
        case ALARM_INPUT_START: return "Alarm Input Started";
        case ALARM_INPUT_STOP: return "Alarm Input Ended";
        case ALARM_OUTPUT_START: return "Alarm Output Started";
        case ALARM_OUTPUT_STOP: return "Alarm Output Ended";
        case FLASH_ALARM_START: return "Strobe Alarm Started";
        case FLASH_ALARM_STOP: return "Strobe Alarm Ended";
        case PIR_ALARM_START: return "PIR Alarm Started";
        case PIR_ALARM_STOP: return "PIR Alarm Ended";
        /* 周界事件 */
        case LINE_CROSSING_START: return "Line Crossing Detection Started";
        case LINE_CROSSING_STOP: return "Line Crossing Detection Ended";
        case INTRUSION_START: return "Region Intrusion Detection Started";
        case INTRUSION_STOP: return "Region Intrusion Detection Ended";
        case ENTER_REGION_START: return "Region Entrance Detection Started";
        case ENTER_REGION_STOP: return "Region Entrance Detection Ended";
        case LEAVE_REGION_START: return "Region Exiting Detection Started";
        case LEAVE_REGION_STOP: return "Region Exiting Detection Ended";
        /* Smart事件 */
        case AUDIO_ANOMALY_START: return "Audio Input Exception Started";
        case AUDIO_ANOMALY_STOP: return "Audio Input Exception Ended";
        case SCENE_CHANGE_START: return "Scene Change Detection Started";
        case SCENE_CHANGE_STOP: return "Scene Change Detection Ended";
        case FACE_DETECT_START: return "Face Detection Started";
        case FACE_DETECT_STOP: return "Face Detection Ended";
        case LOITERING_DETECT_START: return "Loitering Detection Started";
        case LOITERING_DETECT_STOP: return "Loitering Detection Ended";
        case CROWD_GATHERING_START: return "People Gathering Detection Started";
        case CROWD_GATHERING_STOP: return "People Gathering Detection Ended";
        case PARKING_DETECT_START: return "Parking Detection Started";
        case PARKING_DETECT_STOP: return "Parking Detection Ended";
        case UNATTENDED_OBJECT_START: return "Unattended Baggage Detection Started";
        case UNATTENDED_OBJECT_STOP: return "Unattended Baggage Detection Ended";
        case OBJECT_REMOVAL_START: return "Object Removal Detection Started";
        case OBJECT_REMOVAL_STOP: return "Object Removal Detection Ended";
        case PET_RECOGNITION_START: return "Pet Recognition Detection Started";
        case PET_RECOGNITION_STOP: return "Pet Recognition Detection Ended";
#if CAP_AI_PET_LEASH
        case PET_LEASH_START: return "Pet Leash Detection Started";
        case PET_LEASH_STOP: return "Pet Leash Detection Ended";
#endif
        case FACE_CAPTURE_START: return "Face Capture Detection Started";
        case FACE_CAPTURE_STOP: return "Face Capture Detection Ended";
#ifdef SCENE_INTELLIGENCE
        /* 行为监管 */
        case SLEEP_ON_DUTY_START: return "Sleeping on Duty Detection Started";
        case SLEEP_ON_DUTY_STOP: return "Sleeping on Duty Detection Ended";
        case LEAVE_POST_START: return "Absence Detection Started";
        case LEAVE_POST_STOP: return "Absence Detection Ended";
        case PERSON_FALL_DOWN_START: return "Person Fall Detection Started";
        case PERSON_FALL_DOWN_STOP: return "Person Fall Detection Ended";
        case FENCE_CLIMBING_START: return "Fence Crossing Detection Started";
        case FENCE_CLIMBING_STOP: return "Fence Crossing Detection Ended";
        case SMOKING_START: return "Smoking Detection Started";
        case SMOKING_STOP: return "Smoking Detection Ended";
        case PHONE_USAGE_START: return "Phone Use Detection Started";
        case PHONE_USAGE_STOP: return "Phone Use Detection Ended";
        // case SMOKE_FIRE_START:        return "烟火识别开始";
        // case SMOKE_FIRE_STOP:         return "烟火识别结束";
        case OPEN_FLAME_START: return "Open Flame Detection Started";
        case OPEN_FLAME_STOP: return "Open Flame Detection Ended";
        case BARE_SOIL_START: return "Bare Soil Detection Started";
        case BARE_SOIL_STOP: return "Bare Soil Detection Ended";
        case PERSON_TRIP_STAR: return "Fall Detection Started";
        case PERSON_TRIP_STOP: return "Fall Detection Ended";
        case ELECTRIC_VEHICLE_IN_ELEVATOR_START: return "E-Bike in Elevator Detection Started";
        case ELECTRIC_VEHICLE_IN_ELEVATOR_STOP: return "E-Bike in Elevator Detection Ended";
        case MANHOLE_COVER_ABNORMAL_START: return "Manhole Cover Anomaly Detection Started";
        case MANHOLE_COVER_ABNORMAL_STOP: return "Manhole Cover Anomaly Detection Ended";
        case HOLE_PROTECTION_BAR_START: return "Opening Guardrail Detection Started";
        case HOLE_PROTECTION_BAR_STOP: return "Opening Guardrail Detection Ended";
        case PEDESTRIAN_INTRUSION_START: return "Pedestrian Intrusion Detection Started";
        case PEDESTRIAN_INTRUSION_STOP: return "Pedestrian Intrusion Detection Ended";
        /* 穿戴规范 */
        case SAFETY_HELMET_START: return "Hard Hat Detection Started";
        case SAFETY_HELMET_STOP: return "Hard Hat Detection Ended";
        case REFLECTIVE_CLOTHING_START: return "Reflective Vest Detection Started";
        case REFLECTIVE_CLOTHING_STOP: return "Reflective Vest Detection Ended";
        case HIGH_ALTITUDE_SEATBELT_START: return "High-Altitude Safety Belt Detection Started";
        case HIGH_ALTITUDE_SEATBELT_STOP: return "High-Altitude Safety Belt Detection Ended";
        /* 交通行为监管 */
        case CONSTRUCTION_OCCUPY_ROAD_START: return "Construction Occupying Road Detection Started";
        case CONSTRUCTION_OCCUPY_ROAD_STOP: return "Construction Occupying Road Detection Ended";
        case EMERGENCY_LANE_OCCUPANCY_START: return "Emergency Lane Occupancy Detection Started";
        case EMERGENCY_LANE_OCCUPANCY_STOP: return "Emergency Lane Occupancy Detection Ended";
        case REVERSE_DIRECTION_START: return "Wrong-Way Driving Detection Started";
        case REVERSE_DIRECTION_STOP: return "Wrong-Way Driving Detection Ended";
        case NON_MOTOR_VEHICLE_INTRUSION_START: return "Non-Motor Vehicle Intrusion Detection Started";
        case NON_MOTOR_VEHICLE_INTRUSION_STOP: return "Non-Motor Vehicle Intrusion Detection Ended";
        case ROAD_PONDING_START: return "Road Waterlogging Detection Started";
        case ROAD_PONDING_STOP: return "Road Waterlogging Detection Ended";
        case CONGESTION_START: return "Congestion Detection Started";
        case CONGESTION_STOP: return "Congestion Detection Ended";
        case ILLEGAL_LANE_CHANGE_START: return "Illegal Lane Change Detection Started";
        case ILLEGAL_LANE_CHANGE_STOP: return "Illegal Lane Change Detection Ended";
        /*属性识别*/
        case PLATE_NUMBER_START: return "License Plate Recognition Started";
        case PLATE_NUMBER_STOP: return "License Plate Recognition Ended";
        case PERSON_DETECTION_START: return "Person Detection Started";
        case PERSON_DETECTION_STOP: return "Person Detection Ended";
        case MOTORVEHICLE_DETECTION_START: return "Motor Vehicle Detection Started";
        case MOTORVEHICLE_DETECTION_STOP: return "Motor Vehicle Detection Ended";
        case NONMOTORVEHICLE_DETECTION_START: return "Non-motor Vehicle Detection Started";
        case NONMOTORVEHICLE_DETECTION_STOP: return "Non-motor Vehicle Detection Ended";
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
        case SMOKE_FIRE_START: return "Smoke and Fire Detection Started";
        case SMOKE_FIRE_STOP: return "Smoke and Fire Detection Ended";
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
        case GARBAGE_EXPOSURE_START: return "Exposed Garbage Detection Started";
        case GARBAGE_EXPOSURE_STOP: return "Exposed Garbage Detection Ended";
        case GARBAGE_OVERFLOW_START: return "Overflowing Garbage Detection Started";
        case GARBAGE_OVERFLOW_STOP: return "Overflowing Garbage Detection Ended";
#endif
#if defined CAP_AI_FACE_COMPARE
        case FACE_COMPARE_SUCCESS_START: return "Face Match Success Started";
        case FACE_COMPARE_SUCCESS_STOP: return "Face Match Success Ended";
        case FACE_COMPARE_FAIL_START: return "Face Match Failure Started";
        case FACE_COMPARE_FAIL_STOP: return "Face Match Failure Ended";
#endif
#if CAP_AI_PEOPLE_STATISTICS
        case PEOPLE_FLOW_STATISTICS_START: return "People flow statistics Started";
        case PEOPLE_FLOW_STATISTICS_STOP: return "People flow statistics Ended";
        case PEOPLE_DENSITY_DETECTION_START: return "People density detection Started";
        case PEOPLE_DENSITY_DETECTION_STOP: return "People density detection Ended";
        case PEOPLE_FLOW_STAY_NORMAL_START: return "People flow statistics - stay normal alarm Started";
        case PEOPLE_FLOW_STAY_NORMAL_STOP: return "People flow statistics - stay normal alarm Ended";
        case PEOPLE_FLOW_STAY_MEDIUM_START: return "People flow statistics - stay medium alarm Started";
        case PEOPLE_FLOW_STAY_MEDIUM_STOP: return "People flow statistics - stay medium alarm Ended";
        case PEOPLE_FLOW_STAY_SEVERE_START: return "People flow statistics - stay severe alarm Started";
        case PEOPLE_FLOW_STAY_SEVERE_STOP: return "People flow statistics - stay severe alarm Ended";
        case PEOPLE_DENSITY_NORMAL_START: return "People density detection - normal alarm Started";
        case PEOPLE_DENSITY_NORMAL_STOP: return "People density detection - normal alarm Ended";
        case PEOPLE_DENSITY_MEDIUM_START: return "People density detection - medium alarm Started";
        case PEOPLE_DENSITY_MEDIUM_STOP: return "People density detection - medium alarm Ended";
        case PEOPLE_DENSITY_SEVERE_START: return "People density detection - severe alarm Started";
        case PEOPLE_DENSITY_SEVERE_STOP: return "People density detection - severe alarm Ended";
#endif

#ifdef SCENE_INTELLIGENT_ANALYSIS
        /*大模型场景智能分析*/
        case TEXT_PRESET_ALARM: return "AI Text Preset Task Condition Met";
#endif

#if CAP_AI_FACE_RECOGNITION
        case FACE_RECOGNITION_START: return "Face recognition Started";
        case FACE_RECOGNITION_STOP: return "Face recognition Ended";
#endif
#ifdef SCENE_INTELLIGENCE
        /*平安校园*/
        case CHANNEL_OCCUPATION_START: return "Channel Occupation Detection Started";
        case CHANNEL_OCCUPATION_STOP: return "Channel Occupation Detection Ended";
        case CLIMB_DETECTION_START: return "Climbing detection Started";
        case CLIMB_DETECTION_STOP: return "Climbing detection Ended";
        case DANGER_ZONE_APPROACH_START: return "Danger zone approach Started";
        case DANGER_ZONE_APPROACH_STOP: return "Danger zone approach Ended";
        case LONG_TIME_STAY_START: return "Long-time stay Started";
        case LONG_TIME_STAY_STOP: return "Long-time stay Ended";
        case DANGER_ZONE_STAY_START: return "Danger zone stay Started";
        case DANGER_ZONE_STAY_STOP: return "Danger zone stay Ended";
        case KEY_AREA_ABNORMAL_STAY_START: return "Key area abnormal stay Started";
        case KEY_AREA_ABNORMAL_STAY_STOP: return "Key area abnormal stay Ended";
        case ROOFTOP_STAY_START: return "Rooftop stay Started";
        case ROOFTOP_STAY_STOP: return "Rooftop stay Ended";
        case OPEN_FLAME_LEAVE_START: return "Open flame with person leaving detection Started";
        case OPEN_FLAME_LEAVE_STOP: return "Open flame with person leaving detection Ended";
        case FIRE_EQUIPMENT_ABNORMAL_START: return "Fire equipment abnormal Started";
        case FIRE_EQUIPMENT_ABNORMAL_STOP: return "Fire equipment abnormal Ended";
        case QUEUE_CROWDING_START: return "Queue Crowding Detection Started";
        case QUEUE_CROWDING_STOP: return "Queue Crowding Detection Ended";
        case KITCHEN_UNRELATED_PERSON_ENTRY_START: return "Unrelated person entering kitchen Started";
        case KITCHEN_UNRELATED_PERSON_ENTRY_STOP: return "Unrelated person entering kitchen Ended";
        case ACCESS_CONTROL_ABNORMAL_PASSAGE_START: return "Access control abnormal passage Started";
        case ACCESS_CONTROL_ABNORMAL_PASSAGE_STOP: return "Access control abnormal passage Ended";
        case SOCIAL_RELATIONSHIP_ANALYSIS_START: return "Social relationship analysis Started";
        case SOCIAL_RELATIONSHIP_ANALYSIS_STOP: return "Social relationship analysis Ended";
        case KITCHEN_CLOTHING_COMPLIANCE_START: return "Kitchen clothing compliance Started";
        case KITCHEN_CLOTHING_COMPLIANCE_STOP: return "Kitchen clothing compliance Ended";
        case MOUSE_INFESTATION_START: return "Mouse infestation Started";
        case MOUSE_INFESTATION_STOP: return "Mouse infestation Ended";
        case FIGHT_DETECTION_START: return "Fight Detection Started";
        case FIGHT_DETECTION_STOP: return "Fight Detection Ended";
#ifdef CAP_SCENE_SAFE_CAMPUS
        case KITCHEN_CLEANING_CLOTHING_COMPLIANCE_START: return "Kitchen cleaning clothing compliance Started";
        case KITCHEN_CLEANING_CLOTHING_COMPLIANCE_STOP: return "Kitchen cleaning clothing compliance Ended";
        case CORRIDOR_CROWDING_START: return "Corridor crowding Started";
        case CORRIDOR_CROWDING_STOP: return "Corridor crowding Ended";
#endif
#endif
        /* 剩余部分报警日志需实现后在这里添加 */
        /* --------------------报警日志类型-------------------- */

        /* --------------------异常日志类型-------------------- */
        /* 硬盘异常 */
        case DISK_FULL: return "HDD Full";
        case DISK_ERROR: return "HDD Error";
        case DATA_DISK_ERROR: return "Data Disk Error";
        case DISK_HIGH_TEMP: return "HDD Over-Temperature";
        case DISK_LOW_TEMP: return "HDD Under-Temperature";
        case DISK_BAD_BLOCK: return "HDD Bad Sectors";
        case DISK_SHOCK: return "HDD Shock";
        case DISK_CRITICAL_FAILURE: return "HDD Critical Failure";
        case DISK_SHM_ABNORMAL: return "HDD SHM Check Exception";
        case CLUSTER_DISK_FULL: return "Cluster HDD Full";
        case LOG_DISK_ABNORMAL: return "Log Disk Exception";
        case SSD_ABNORMAL: return "SSD Exception";
        case SSD_TEMP_ABNORMAL: return "SSD Temperature Exception";
        case SSD_LIFE_ABNORMAL: return "SSD Lifespan Exception";
        /* 网络通信异常 */
        case NET_BROKEN: return "Network Disconnected";
        case IP_CONFLICT: return "IP Conflict";
        case IPC_IP_CONFLICT: return "IPC IP Address Conflict";
        case IPC_OFFLINE: return "IP Camera Disconnected";
        case DEVICE_OFFLINE: return "Device Offline";
        case SUBSTREAM_CONNECT_FAIL: return "IP Channel Sub-Stream Connection Failed";
        case PORT_ABNORMAL: return "Port Exception";
        case CLOUD_STORAGE_ABNORMAL: return "Cloud Storage Exception";
        case DATA_UPLOAD_ABNORMAL: return "Data Upload Exception";
        /* 电源与硬件 */
        case POE_POWER_ABNORMAL: return "PoE Power Exception";
        case IPC_REBOOT_ABNORMAL: return "IPC Abnormal Restart";
        case POC_ABNORMAL: return "POC Module Exception";
        case HARDWARE_ABNORMAL: return "Accessory Board Exception";
        case HOT_STANDBY_ABNORMAL: return "Hot Spare Exception";
        /* 视频流异常 */
        case VIDEO_LOST: return "Video Signal Loss";
        case VIDEO_SIGNAL_ABNORMAL: return "Video Signal Exception";
        case CAMERA_VIEW_ABNORMAL: return "Camera Image Exception";
        case RESOLUTION_MISMATCH: return "Frontend/Recording Resolution Mismatch";
        case VIDEO_FORMAT_MISMATCH: return "Video I/O Standard Mismatch";
        case ENCODE_PARAM_ABNORMAL: return "Encoding Parameter Exception";
        case STREAM_CAUSED_SNAP_FAIL: return "Stream Exception Caused Scheduled Capture Failure";
        /* 录像抓图异常 */
        case RECORD_SNAP_ERROR: return "Recording/Capture Exception";
        case SNAPSHOT_FAIL: return "Capture Failed";
        case RECORD_BUFFER_OVERFLOW: return "Recording Buffer Overflow";
        case OVERLOAD_CAUSED_SNAP_FAIL: return "Performance Limit Caused Scheduled Capture Failure";
        case RECORD_CYCLE_INSUFFICIENT: return "Insufficient Recording Period";
        case ANR_RECORD_ABNORMAL: return "ANR Recording Exception";
        /* 智能分析 */
        case INTELLIGENT_SYS_ABNORMAL: return "Smart System Runtime Exception";
        case INTELLIGENT_SCENE_ABNORMAL: return "Smart Analytics Scene Exception";
        case INTELLIGENT_SYNC_ABNORMAL: return "Smart System Sync Exception";
        case TARGET_SNAP_OVERFLOW: return "Target Capture Stream Resolution Exceeded";
        case SMD_STREAM_OVERFLOW: return "SMD Stream Resolution Exceeded";
        case MOTION_STREAM_OVERFLOW: return "Motion Detection Stream Resolution Exceeded";
        case SAFETY_HELMET_ABNORMAL: return "Hard Hat Detection Exception";
        /* 安全与访问 */
        case UNAUTHORIZED_ACCESS: return "Illegal Access";
        case PASSWORD_SYNC_ABNORMAL: return "Password Sync Exception";
        case ALARM_DEPLOY_FAIL: return "IP Channel Alarm Arming Failed";
        case ALARM_UPLOAD_FAIL: return "Alarm Upload Failed";
        case VCA_PIC_UPLOAD_ABNORMAL: return "VCA Image Upload/Display Exception";
        case REPEATED_LOGIN: return "Duplicate IP Login";
        /* 系统级异常 */
        case IPC_MIGRATION_FAIL: return "IPC Migration Failed";
        case CLUSTER_CONFIG_FAIL: return "Cluster Device Configuration Failed";
        case DIAL_ABNORMAL: return "Dial-Up Exception";
        case CHANNEL_MOTION_ABNORMAL: return "IP Channel Motion Detection Analytics Exception";
#if 0
        /* 萤石服务 */
        case EZ_OFFLINE_ABNORMAL: return "Ezviz Offline Exception";
        case EZ_UPGRADE_ABNORMAL: return "Ezviz Upgrade Exception";
        case EZ_OPERATION_ABNORMAL: return "Ezviz Operation Exception";
#endif
        case TIME_SYNC_ABNORMAL: return "Time Sync Exception";
        /* --------------------异常日志类型-------------------- */

        /* --------------------操作日志类型-------------------- */
        /* 基础操作(3000~3049) */
        case REMOTE_LOGIN: return "Remote Login";
        case REMOTE_LOGOUT: return "Remote Logout";
        case LOCAL_STARTUP: return "Power On";
        case REMOTE_REBOOT: return "Remote Restart";
        /* 配置管理(3050~3099) */
        case REMOTE_IMPORT_CONFIG: return "Remote Import Config File";
        case REMOTE_EXPORT_CONFIG: return "Remote Export Config File";
        case REMOTE_SIMPLE_RESET: return "Remote Restore Default Parameters";
        case REMOTE_FACTORY_RESET: return "Remote Restore Factory Settings";
        case REMOTE_RESET_LOGIN_PWD: return "Remote Reset Login Password";
        /* 媒体操作(3200~3249) */
        case REMOTE_START_RECORDING: return "Remote Start Recording";
        case REMOTE_STOP_RECORDING: return "Remote Stop Recording";
        case REMOTE_START_SNAPSHOT: return "Remote Manual Snapshot";
        case REMOTE_BACKUP_IMAGES: return "Remote Download Images";
        case REMOTE_BACKUP_RECORDS: return "Remote Download Recordings";
        case REMOTE_PTZ_CTRL: return "Remote PTZ Control";
        /* 网络通信(3250~3299) */
        case REMOTE_SET_DIAL_PARAM: return "Remote Configure Wireless Dial-Up";
        case REMOTE_CONFIG_SIP_SERVER: return "Remote Configure SIP";
        case REMOTE_MANUAL_TIME_SYNC: return "Remote Manual Time Sync";
        case REMOTE_CONFIG_SNMP: return "Remote Configure SNMP";
        case REMOTE_CONFIG_EMAIL: return "Remote Configure Email";
        /* 报警与通知(3300~3349) */
        case VOICE_TALK_START: return "Two-Way Audio Started";
        case VOICE_TALK_END: return "Two-Way Audio Ended";
        /* 系统管理(3350~3399) */
        case REMOTE_ACTIVATE_DEVICE: return "Remote Activate Device";
        case REMOTE_MAINTENANCE: return "Remote Upgrade";
        /* 智能功能(3400~3449) */
        case REMOTE_CONFIG_ANALYTICS: return "Remote Smart Analytics Config";
        case REMOTE_CREATE_TARGET_DB: return "Remote Create Target Comparison Library";
        case REMOTE_MODIFY_TARGET_DB: return "Remote Modify Target Comparison Library";
        case REMOTE_DEL_TARGET_DB: return "Remote Delete Target Comparison Library";
        case REMOTE_IMPORT_TARGET_IMG: return "Remote Import Target Images";
        case REMOTE_MODIFY_TARGET_IMG: return "Remote Modify Target Images";
        case REMOTE_DEL_TARGET_IMG: return "Remote Delete Target Images";
        case REMOTE_TARGET_COMPARE_CONFIG: return "Remote Configure Target Comparison";
        case REMOTE_ALGORITHM_DISPATCH: return "Remote Algorithm Package Scheduling";
        /* 用户与安全(3600~3619) */
        case REMOTE_ADD_USER: return "Remote Add User";
        case REMOTE_MODIFY_USER: return "Remote Modify User";
        case REMOTE_DEL_USER: return "Remote Delete User";
        case REMOTE_CONFIG_AUTH_METHOD: return "Remote Configure Authentication Method";
        case REMOTE_CONFIG_SECURITY_SERVICE: return "Remote Configure Security Service";
        case REMOTE_CONFIG_ADDR_FILTER: return "Remote Configure Address Filter";
        case REMOTE_IMPORT_CLIENT_CERT: return "Remote Import Client Certificate";
        case REMOTE_DEL_CLIENT_CERT: return "Remote Delete Client Certificate";
        case REMOTE_IMPORT_CA_CERT: return "Remote Import CA Certificate";
        case REMOTE_DEL_CA_CERT: return "Remote Delete CA Certificate";
        case REMOTE_CONFIG_HTTPS: return "Remote Configure HTTPS";
        case REMOTE_CONFIG_QOS: return "Remote Configure QoS";
        /* 系统配置(3620~3629) */
        case REMOTE_CONFIG_DEVICE: return "Remote Configure Device Parameters";
        case REMOTE_CONFIG_DEVICE_INFO: return "Remote Configure Device Information";
        case REMOTE_CONFIG_SMART_PROTOCOL: return "Remote Configure Smart Protocol";
        case REMOTE_CONFIG_PERIPHERAL: return "Remote Configure Peripherals";
        case REMOTE_CONFIG_TIME: return "Remote Configure Time Parameters";
        case REMOTE_CONFIG_NET_SERVICE: return "Remote Configure Network Service";
        /* 网络配置(3630~3639) */
        case REMOTE_CONFIG_TCPIP: return "Remote Configure TCP/IP";
        case REMOTE_CONFIG_PORT: return "Remote Configure Port";
        case REMOTE_CONFIG_PORT_MAP: return "Remote Configure Port Mapping";
        case REMOTE_CONFIG_PLATFORM: return "Remote Configure Smart Platform";
        case REMOTE_CONFIG_INTEGRATION_PROTO: return "Remote Configure Integration Protocol";
        /* 音视频与图像(3640~3649) */
        case REMOTE_CONFIG_VIDEO: return "Remote Configure Video Parameters";
        case REMOTE_CONFIG_AUDIO: return "Remote Configure Audio Parameters";
        case REMOTE_CONFIG_ROI: return "Remote Configure ROI";
        case REMOTE_CONFIG_AREA_CROP: return "Remote Configure Area Crop";
        case REMOTE_CONFIG_IMAGE_DISPLAY: return "Remote Configure Image Display Parameters";
        case REMOTE_CONFIG_OSD: return "Remote Configure OSD";
        case REMOTE_CONFIG_VIDEO_COVER: return "Remote Configure Video Cover";
        case REMOTE_CONFIG_IMAGE_SCENE: return "Remote Configure Image Scene";
        /* 存储与媒体(3670~3679) */
        case REMOTE_FORMAT_SD: return "Remote Format Storage Card";
        case REMOTE_CONFIG_RECORD_PLAN: return "Remote Configure Recording Plan";
        case REMOTE_CONFIG_CAPTURE_PLAN: return "Remote Configure Snapshot Plan";
        case REMOTE_PLAYBACK: return "Remote Playback";
        /* 报警配置(3700~3719) */
        case REMOTE_CONFIG_MOTION: return "Remote Configure Motion Detection";
        case REMOTE_CONFIG_OCCLUSION: return "Remote Configure Occlusion Alarm";
        case REMOTE_CONFIG_ANOMALY: return "Remote Configure Abnormal Alarm";
        case REMOTE_CONFIG_AUDIO_ALARM_OUTPUT: return "Remote Configure Audio Alarm Output";
        case REMOTE_CONFIG_ALARM_INPUT: return "Remote Configure Alarm Input";
        case REMOTE_CONFIG_ALARM_OUTPUT: return "Remote Configure Alarm Output";
        case REMOTE_CONFIG_FLASH_ALARM: return "Remote Configure Flash Alarm Output";
        case REMOTE_CONFIG_PIR: return "Remote Configure PIR Alarm";
        /* 智能事件配置(3720~3799) */
        case REMOTE_CONFIG_LINE_CROSSING: return "Remote Configure Line Crossing";
        case REMOTE_CONFIG_INTRUSION: return "Remote Configure Region Intrusion";
        case REMOTE_CONFIG_ENTER_REGION: return "Remote Configure Enter Region";
        case REMOTE_CONFIG_LEAVE_REGION: return "Remote Configure Leave Region";
        case REMOTE_CONFIG_LOITERING: return "Remote Configure Loitering Detection";
        case REMOTE_CONFIG_CROWD_GATHERING: return "Remote Configure Crowd Gathering Detection";
        case REMOTE_CONFIG_PARKING: return "Remote Configure Parking Detection";
        case REMOTE_CONFIG_AUDIO_ANOMALY: return "Remote Configure Audio Anomaly Detection";
        case REMOTE_CONFIG_SCENE_CHANGE: return "Remote Configure Scene Change Detection";
        case REMOTE_CONFIG_UNATTENDED_OBJECT: return "Remote Configure Unattended Object Detection";
        case REMOTE_CONFIG_OBJECT_REMOVAL: return "Remote Configure Object Removal Detection";
        case REMOTE_CONFIG_FACE_DETECT: return "Remote Configure Face Detection";
        case REMOTE_CONFIG_PET_RECOGNITION: return "Remote Configure Pet Recognition";
#if CAP_AI_PET_LEASH
        case REMOTE_CONFIG_PET_LEASH: return "Remote Configure Pet Leash Detection";
#endif
        case REMOTE_CONFIG_FENCE_CLIMBING: return "Remote Configure Fence Climbing Detection";
        case REMOTE_CONFIG_LEAVE_POST: return "Remote Configure Leave Post Detection";
        case REMOTE_CONFIG_ILLEGAL_LANE_CHANGE: return "Remote Configure Illegal Lane Change Detection";
        case REMOTE_CONFIG_REVERSE_DIRECTION: return "Remote Configure Reverse Direction Detection";
        case REMOTE_CONFIG_NON_MOTOR_INTRUSION: return "Remote Configure Non-motor Vehicle Intrusion Detection";
        case REMOTE_CONFIG_EMERGENCY_LANE: return "Remote Configure Emergency Lane Occupancy Detection";
        case REMOTE_CONFIG_PEDESTRIAN_INTRUSION: return "Remote Configure Pedestrian Intrusion Detection";
        case REMOTE_CONFIG_FACE_CAPTURE: return "Remote Configure Face Capture";
        case REMOTE_CONFIG_FACE_CAPTURE_OVERLAY: return "Remote Configure Face Capture Overlay Information";
        /* --------------------操作日志类型-------------------- */

        /* --------------------信息日志类型-------------------- */
        /* 系统基础状态 */
        case SYSTEM_STATUS: return "System Runtime Status Info";
        case DISK_INFO: return "Local HDD Info";
        case NET_DISK_INFO: return "Network HDD Info";
        case RAID_INFO: return "RAID Info";
        case SMART_INFO: return "S.M.A.R.T Info";
        case WORKER_STATUS: return "Worker Device Info";
        case DEVICE_RUNTIME: return "Device Uptime";
        /* 录像抓图状态 */
        case ANR_RECORD_START: return "ANR Recording Started";
        case ANR_RECORD_END: return "ANR Recording Ended";
        case SNAPSHOT_START: return "Capture Started";
        case RECORD_START: return "Recording Started";
        case SNAPSHOT_STOP: return "Capture Ended";
        case RECORD_STOP: return "Recording Ended";
        case EXPIRE_RECORD_DELETED: return "Delete Expired Recordings";
        case RECORD_STOP_INFO: return "Stop Recording Info";
        case ANR_SCHEDULE_ADD: return "IP Channel ANR Period Added";
        case ANR_SCHEDULE_DEL: return "IP Channel ANR Period Removed";
        /* 网络与连接 */
        case DIAL_STATUS: return "Dial-Up Status";
        case IPC_CONNECTION: return "IPC Connection Status";
        case NETWORK_CONNECTED: return "IPC Connected";
        case PLATFORM_STATUS: return "Platform Info";
        case IEEE8021X_AUTH_FAILED: return "802.1X Authentication Failed";
        case RE_AUTH_PASSED: return "Secondary Authentication Passed";
        /* 存储操作 */
        case DISK_FORMAT_START: return "HDD Format Started";
        case DISK_FORMAT_END: return "HDD Format Ended";
        case DATA_REBUILD_START: return "Data Rebuild Started";
        case DATA_REBUILD_END: return "Data Rebuild Ended";
        /* 集群与热备 */
        case CLUSTER_DEV_ONLINE: return "Cluster Device Online";
        case CLUSTER_SERVICE_START: return "Cluster Management Service Started";
        case CLUSTER_MIGRATION: return "Cluster Service Migration";
        case CLUSTER_STATUS: return "Cluster Status Info";
        case HOTBACKUP_START: return "Hot Spare Started Backup Worker";
        case HOTBACKUP_STOP: return "Hot Spare Stopped Backup Worker";
        /* 智能与识别 */
        case SMART_BOARD_STATUS: return "Smart Board Status";
        case TARGET_EVENT_NO_IMAGE: return "Target Event (Detection/Capture) No Image";
        /* 其他状态 */
        case TIME_SYNC: return "System Time Sync";
#if 0
        case EZ_RUNTIME_STATUS: return "Ezviz Runtime Status";
        case EZ_LINKAGE_INFO: return "Ezviz Linkage Info";
#endif
        case OPS_NOT_EXECUTED: return "Maintenance Not Executed";
        /* --------------------信息日志类型-------------------- */

        default:return "Unknown";
        }
    }
    /**
    * @brief 日志信息结构体
    */
    typedef struct Info
    {
        std::string startTime; /* 记录日志的开始时间 */
        int nType = 0;         /* 日志主类型 */
        int nAction = 0;       /* 日志次类型 */
        std::string chnName;   /* 通道名称标识符 */
        std::string user;      /* 用户名 */
        std::string host;      /* 主机名 */
        std::string context;   /* 日志内容 */
        Info() {}
        Info(std::string startTime, int nType, int nAction, std::string chnName, std::string user, std::string host, std::string context)
            : startTime(startTime), nType(nType), nAction(nAction), chnName(chnName), user(user), host(host), context(context) {}
    } Info_S;
    /**
    * @brief 日志检索条件
    */
    typedef struct RetrievalCond
    {
        Type_E enType = Type::ALL;   /* 日志主类型 */
        Action_E enAction = Action::UNDEFINED; /* 日志次类型 */
        std::string startTime;       /* 开始时间 */
        std::string endTime;         /* 结束时间 */
    } RetrievalCond_S;
}
