#include <iostream>
#include <algorithm>
#include <cstring>
#include <csignal>
#include <chrono>
#include <fstream>
#include <queue>
#include <mutex>
#include <thread>
#include <condition_variable>
#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif
#include <sys/stat.h>
#include <sys/types.h>
#include "NetTVSDKClientInterface.h"
#include <map>
#include <sstream>

#ifdef _WIN32
extern "C" __declspec(dllimport) void __stdcall Sleep(unsigned long dwMilliseconds);
#endif


static std::string SaveAlarmImage(const char* deviceIp,
                                  const char* eventName,
                                  const char* imageKind,
                                  const BYTE* data,
                                  UINT32 len) {
    if (!data || len == 0) {
        return std::string();
    }

    try {
        const std::string dir = "alarm_dump";
#ifdef _WIN32
        _mkdir(dir.c_str());
#else
         mkdir(dir.c_str(), 0755);
#endif


        const auto now = std::chrono::system_clock::now();
        const auto time_t_now = std::chrono::system_clock::to_time_t(now);
        const auto tm_now = std::localtime(&time_t_now);

        char timeBuf[32];
        std::strftime(timeBuf, sizeof(timeBuf), "%Y%m%d_%H%M%S", tm_now);

        const std::string filename =
            std::string(deviceIp ? deviceIp : "unknown") + "_" +
            std::string(eventName ? eventName : "unknown") + "_" +
            std::string(imageKind ? imageKind : "unknown") + "_" +
            timeBuf + ".jpg";
        const std::string filePath = dir + "/" + filename;

        std::ofstream file(filePath.c_str(), std::ios::binary | std::ios::out | std::ios::trunc);
        if (!file.is_open()) {
            return std::string();
        }

        file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(len));
        if (!file.good()) {
            return std::string();
        }

        return filePath;
    } catch (...) {
        return std::string();
    }
}

static void SleepSeconds(unsigned int seconds) {
#ifdef _WIN32
    Sleep(seconds * 1000);
#else
    sleep(seconds);
#endif
}


static const char* GetStatisticsTypeName(UINT32 type) {
    switch (type) {
        case NET_STATISTICS_TYPE_PEOPLE_FLOW: return "PeopleFlow";
        case NET_STATISTICS_TYPE_PEOPLE_DENSITY: return "PeopleDensity";
        default: return "Unknown";
    }
}

static const char* GetCaptureTypeName(UINT32 type) {
    switch (type) {
        case NET_CAPTURE_TYPE_PEOPLE: return "People";
        case NET_CAPTURE_TYPE_FACE: return "Face";
        case NET_CAPTURE_TYPE_VEHICLE: return "Vehicle";
        case NET_CAPTURE_TYPE_NON_MOTOR: return "NonMotor";
        default: return "Unknown";
    }
}

static const char* GetAlarmBaseName(INT64 command) {
    INT64 base = command & 0xFF00;
    switch (base) {
        case NET_ALARM_BASE_BASIC: return "BASIC";
        case NET_ALARM_BASE_RULE: return "RULE";
        case NET_ALARM_BASE_AI: return "AI";
        case NET_ALARM_BASE_TRAFFIC: return "TRAFFIC";
        case NET_ALARM_BASE_EXCEPTION: return "EXCEPTION";
        case NET_ALARM_BASE_STATISTICS: return "STATISTICS";
        case NET_ALARM_BASE_CAPTURE: return "CAPTURE";
        default: return "UNKNOWN_BASE";
    }
}

static const char* GetAlarmTypeName(UINT32 alarmType)
{
    switch (alarmType) {
        /* 0x1000 基础/常规报警 */
        case NET_ALARM_MOTION_DETECT: return "MOTION_DETECT";
        case NET_ALARM_OCCLUSION: return "OCCLUSION";
        case NET_ALARM_ANOMALY: return "ANOMALY";
        case NET_ALARM_AUDIO: return "AUDIO";
        case NET_ALARM_INPUT: return "INPUT";
        case NET_ALARM_OUTPUT: return "OUTPUT";
        case NET_ALARM_FLASH: return "FLASH";
        case NET_ALARM_PIR: return "PIR";

        /* 0x2000 区域/周界规则报警 */
        case NET_ALARM_LINE_CROSSING: return "LINE_CROSSING";
        case NET_ALARM_INTRUSION: return "INTRUSION";
        case NET_ALARM_ENTER_REGION: return "ENTER_REGION";
        case NET_ALARM_LEAVE_REGION: return "LEAVE_REGION";
        case NET_ALARM_OBJECT_REMOVAL: return "OBJECT_REMOVAL";
        case NET_ALARM_UNATTENDED_OBJECT: return "UNATTENDED_OBJECT";
        case NET_ALARM_KEY_AREA_ABNORMAL_STAY: return "KEY_AREA_ABNORMAL_STAY";
        case NET_ALARM_DANGER_ZONE_STAY: return "DANGER_ZONE_STAY";
        case NET_ALARM_DANGER_ZONE_APPROACH: return "DANGER_ZONE_APPROACH";
        case NET_ALARM_KITCHEN_UNRELATED_PERSON: return "KITCHEN_UNRELATED_PERSON";
        case NET_ALARM_ACCESS_CONTROL_ABNORMAL: return "ACCESS_CONTROL_ABNORMAL";

        /* 0x3000 AI 目标/行为报警 */
        case NET_ALARM_FACE_DETECT: return "FACE_DETECT";
        case NET_ALARM_FACE_CAPTURE: return "FACE_CAPTURE";
        case NET_ALARM_CROWD_GATHERING: return "CROWD_GATHERING";
        case NET_ALARM_LOITERING: return "LOITERING";
        case NET_ALARM_PERSON_FALL: return "PERSON_FALL";
        case NET_ALARM_RUNNING: return "RUNNING";
        case NET_ALARM_FACE_COMPARE: return "FACE_COMPARE";
        case NET_ALARM_PARKING_DETECT: return "PARKING_DETECT";
        case NET_ALARM_SLEEP_ON_DUTY: return "SLEEP_ON_DUTY";
        case NET_ALARM_LEAVE_POST: return "LEAVE_POST";
        case NET_ALARM_SMOKING: return "SMOKING";
        case NET_ALARM_PHONE_USAGE: return "PHONE_USAGE";
        case NET_ALARM_HELMET_MISSING: return "HELMET_MISSING";
        case NET_ALARM_NO_REFLECTIVE_VEST: return "NO_REFLECTIVE_VEST";
        case NET_ALARM_SMOKE_FIRE: return "SMOKE_FIRE";
        case NET_ALARM_PERSON_TRIP: return "PERSON_TRIP";
        case NET_ALARM_ELECTRIC_VEHICLE_IN_ELEVATOR: return "ELECTRIC_VEHICLE_IN_ELEVATOR";
        case NET_ALARM_GARBAGE_EXPOSURE: return "GARBAGE_EXPOSURE";
        case NET_ALARM_GARBAGE_OVERFLOW: return "GARBAGE_OVERFLOW";
        case NET_ALARM_MANHOLE_COVER_ABNORMAL: return "MANHOLE_COVER_ABNORMAL";
        case NET_ALARM_FENCE_CLIMBING: return "FENCE_CLIMBING";
        case NET_ALARM_BARE_SOIL: return "BARE_SOIL";
        case NET_ALARM_HOLE_PROTECTION_BAR: return "HOLE_PROTECTION_BAR";
        case NET_ALARM_PEDESTRIAN_INTRUSION: return "PEDESTRIAN_INTRUSION";
        case NET_ALARM_HIGH_ALTITUDE_SEATBELT: return "HIGH_ALTITUDE_SEATBELT";
        case NET_ALARM_CONSTRUCTION_OCCUPY_ROAD: return "CONSTRUCTION_OCCUPY_ROAD";
        case NET_ALARM_EMERGENCY_LANE_OCCUPANCY: return "EMERGENCY_LANE_OCCUPANCY";
        case NET_ALARM_REVERSE_DIRECTION: return "REVERSE_DIRECTION";
        case NET_ALARM_NON_MOTOR_VEHICLE_INTRUSION: return "NON_MOTOR_VEHICLE_INTRUSION";
        case NET_ALARM_ROAD_PONDING: return "ROAD_PONDING";
        case NET_ALARM_CONGESTION: return "CONGESTION";
        case NET_ALARM_ILLEGAL_LANE_CHANGE: return "ILLEGAL_LANE_CHANGE";
        case NET_ALARM_SCENE_CHANGE: return "SCENE_CHANGE";
        case NET_ALARM_OPEN_FLAME: return "OPEN_FLAME";
        /* 平安校园第二批：行为监管 / 环境与设施异常（0x3A~0x43） */
        case NET_ALARM_CLIMB_DETECTION: return "CLIMB_DETECTION";
        case NET_ALARM_OPEN_FLAME_LEAVE: return "OPEN_FLAME_LEAVE";
        case NET_ALARM_LONG_TIME_STAY: return "LONG_TIME_STAY";
        case NET_ALARM_CHANNEL_OCCUPATION: return "CHANNEL_OCCUPATION";
        case NET_ALARM_QUEUE_CROWDING: return "QUEUE_CROWDING";
        case NET_ALARM_SOCIAL_RELATIONSHIP: return "SOCIAL_RELATIONSHIP";
        case NET_ALARM_FIGHT_DETECTION: return "FIGHT_DETECTION";
        case NET_ALARM_FIRE_EQUIPMENT_ABNORMAL: return "FIRE_EQUIPMENT_ABNORMAL";
        case NET_ALARM_MOUSE_INFESTATION: return "MOUSE_INFESTATION";
        case NET_ALARM_KITCHEN_CLOTHING: return "KITCHEN_CLOTHING";
        case NET_ALARM_PET_RECOGNITION: return "PET_RECOGNITION";
        /* AI 音频 */
        case NET_ALARM_AUDIO_ANOMALY: return "AUDIO_ANOMALY";
        case NET_ALARM_AUDIO_SUDDEN_RISE: return "AUDIO_SUDDEN_RISE";
        case NET_ALARM_AUDIO_SUDDEN_DROP: return "AUDIO_SUDDEN_DROP";

        /* 0x4000 交通/车辆 */
        case NET_ALARM_PLATE_RECOGNITION: return "PLATE_RECOGNITION";
        case NET_ALARM_ILLEGAL_PARKING: return "ILLEGAL_PARKING";
        case NET_ALARM_TRAFFIC_CONGESTION: return "TRAFFIC_CONGESTION";

        /* 0x5000 设备异常/状态 */
        case NET_ALARM_DISK_FULL: return "DISK_FULL";
        case NET_ALARM_DISK_ERROR: return "DISK_ERROR";
        case NET_ALARM_NET_BROKEN: return "NET_BROKEN";
        case NET_ALARM_IP_CONFLICT: return "IP_CONFLICT";
        case NET_ALARM_VIDEO_LOSS: return "VIDEO_LOSS";

        /* 0x6000 / 0x6100 统计与抓拍 */
        case NET_ALARM_PEOPLE_FLOW_STATISTICS: return "PEOPLE_FLOW_STATISTICS";
        case NET_ALARM_PEOPLE_DENSITY_STATISTICS: return "PEOPLE_DENSITY_STATISTICS";
        case NET_ALARM_CAPTURE_PEOPLE: return "CAPTURE_PEOPLE";
        case NET_ALARM_CAPTURE_FACE: return "CAPTURE_FACE";
        case NET_ALARM_CAPTURE_VEHICLE: return "CAPTURE_VEHICLE";
        case NET_ALARM_CAPTURE_NON_MOTOR: return "CAPTURE_NON_MOTOR";

        default: return "UNKNOWN_ALARM_TYPE";
    }
}

static const char* GetAlarmCommandName(INT64 command) {
    switch (command) {
        case NET_ALARM_BASE_BASIC: return "ALARM_BASE_BASIC";
        case NET_ALARM_BASE_RULE: return "ALARM_BASE_RULE";
        case NET_ALARM_BASE_AI: return "ALARM_BASE_AI";
        case NET_ALARM_BASE_TRAFFIC: return "ALARM_BASE_TRAFFIC";
        case NET_ALARM_BASE_EXCEPTION: return "ALARM_BASE_EXCEPTION";
        case NET_ALARM_BASE_STATISTICS: return "ALARM_BASE_STATISTICS";
        case NET_ALARM_FACE_DETECT: return "FACE_DETECT";
        case NET_ALARM_FACE_CAPTURE: return "FACE_CAPTURE";
        case NET_ALARM_FACE_COMPARE: return "FACE_COMPARE";
        case NET_ALARM_LOITERING: return "LOITERING";
        case NET_ALARM_PARKING_DETECT: return "PARKING_DETECT";
        case NET_ALARM_PEOPLE_FLOW_STATISTICS: return "PEOPLE_FLOW_STATISTICS";
        case NET_ALARM_PEOPLE_DENSITY_STATISTICS: return "PEOPLE_DENSITY_STATISTICS";
        case NET_ALARM_BASE_CAPTURE: return "ALARM_BASE_CAPTURE";
        case NET_ALARM_CAPTURE_PEOPLE: return "CAPTURE_PEOPLE";
        case NET_ALARM_CAPTURE_FACE: return "CAPTURE_FACE";
        case NET_ALARM_CAPTURE_VEHICLE: return "CAPTURE_VEHICLE";
        case NET_ALARM_CAPTURE_NON_MOTOR: return "CAPTURE_NON_MOTOR";
        default: return GetAlarmTypeName((UINT32)command);
    }
}

// ==================== 异步图片保存 ====================
struct ImageSaveTask {
    std::string deviceIp;
    std::string eventName;
    std::string imageKind;
    std::vector<BYTE> imageData;
};

std::queue<ImageSaveTask> g_saveQueue;
std::mutex g_queueMutex;
std::condition_variable g_queueCV;
bool g_saveThreadRunning = true;

void ImageSaveThread() {
    while (g_saveThreadRunning) {
        std::unique_lock<std::mutex> lock(g_queueMutex);
        g_queueCV.wait(lock, []{ return !g_saveQueue.empty() || !g_saveThreadRunning; });

        if (!g_saveThreadRunning && g_saveQueue.empty()) break;

        while (!g_saveQueue.empty()) {
            ImageSaveTask task = std::move(g_saveQueue.front());
            g_saveQueue.pop();
            lock.unlock();

            const std::string path = SaveAlarmImage(task.deviceIp.c_str(),
                                                    task.eventName.c_str(),
                                                    task.imageKind.c_str(),
                                                    task.imageData.data(),
                                                    (UINT32)task.imageData.size());
            if (!path.empty()) {
                printf("[异步保存/AsyncSave] 图片已保存 / Image saved: %s\n", path.c_str());
            }

            lock.lock();
        }
    }
}

inline void SubmitImageSave(const char* ip, const char* event, const char* kind,
                            const BYTE* data, UINT32 len) {
    if (!data || len == 0) return;
    std::lock_guard<std::mutex> lock(g_queueMutex);
    g_saveQueue.push({ip ? ip : "unknown", event ? event : "unknown",
                      kind ? kind : "unknown", std::vector<BYTE>(data, data + len)});
    g_queueCV.notify_one();
}
// ==================== 异步图片保存结束 ====================

// Global flag to control the main loop
volatile sig_atomic_t g_running = 1;

// Signal handler for Ctrl+C
void signal_handler(int signum) {
    if (signum == SIGINT) {
        printf("\nReceived Ctrl+C. Stopping...\n");
        g_running = 0;
    }
}

// Alarm callback function
void STDCALL AlarmCallBack(OUT INT64 lCommand,
                           OUT NET_Alarmer_S *pAlarmer,
                           OUT CHAR* pAlarmInfo,
                           OUT INT32* pnBufLen,
                           OUT LPVOID lpUserData) {

    // 立即刷新stdout，确保日志及时输出
    fflush(stdout);

    // 第一时间打印标记（无任何格式化开销）
    auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    printf("[%lld] ALARM_CB_ENTRY cmd=0x%llx\n", (long long)now_ms, (long long)lCommand);
    fflush(stdout);

    // 打印当前时间戳
    {
        auto now = std::chrono::system_clock::now();
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
        std::time_t t = ms / 1000;
        std::tm* tm_info = std::localtime(&t);
        char timebuf[32];
        std::strftime(timebuf, sizeof(timebuf), "%Y-%m-%d %H:%M:%S", tm_info);
        printf("[%s.%03lld] [AlarmCallBack] 收到告警 / Received Alarm!\n", timebuf, (long long)(ms % 1000));
    }
    printf("  命令 / Command: 0x%llx (%s), Base=%s\n",
           (long long)lCommand,
           GetAlarmCommandName(lCommand),
           GetAlarmBaseName(lCommand));
    if (pAlarmer) {
        printf("  设备名 / DeviceName: %s\n", pAlarmer->strDeviceName);
        printf("  设备IP / DeviceIP: %s\n", pAlarmer->strDeviceIP);
    }

    INT64 alarmBase = lCommand & 0xFF00;


    if (pAlarmInfo && pnBufLen && *pnBufLen > 0) {
        if (alarmBase == NET_ALARM_BASE_BASIC &&
            *pnBufLen >= (INT32)sizeof(NET_AlarmBasicInfo_S)) {
            auto* info = (NET_AlarmBasicInfo_S*)pAlarmInfo;
            printf("  [BASIC/基本告警] AlarmType: 0x%x (%s), 告警输入 / AlarmInput: %u, 时间戳 / TimestampMs: %lld\n",
                   info->uAlarmType,
                   GetAlarmTypeName(info->uAlarmType),
                   info->uAlarmInputNumber,
                   (long long)info->llTimestampMs);
        } else if (alarmBase == NET_ALARM_BASE_RULE &&
                   *pnBufLen >= (INT32)sizeof(NET_AlarmRuleInfo_S)) {
            auto* info = (NET_AlarmRuleInfo_S*)pAlarmInfo;
            printf("  [RULE/规则告警] AlarmType: 0x%x (%s), 通道 / Channel: %u, 规则ID / RuleID: %u, 规则类型 / RuleType: %u, 规则名 / RuleName: %s, 目标ID / TargetID: %u, 对象类型 / ObjectType: %u, 时间戳 / TimestampMs: %lld, 置信度 / Confidence: %.3f, 区域 / Rect: [%d,%d,%d,%d], 全景图 / PanoramaLen: %u, 特写图 / TargetLen: %u\n",
                   info->uAlarmType, GetAlarmTypeName(info->uAlarmType), info->uChannel, info->uRuleID, info->uRuleType,
                   info->strRuleName, info->uTargetID, info->uObjectType, (long long)info->llTimestampMs, info->fConfidence,
                   info->nLeft, info->nTop, info->nRight, info->nBottom,
                   info->uPanoramaImgLen, info->uTargetImgLen);
            if (info->uPanoramaImgLen > 0) {
                const UINT32 imgLen = std::min<UINT32>(info->uPanoramaImgLen, NET_PIC_DATA_MAX_LEN);
                SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                               "rule", "panorama",
                               info->byPanoramaImg, imgLen);
            }
            if (info->uTargetImgLen > 0) {
                const UINT32 imgLen = std::min<UINT32>(info->uTargetImgLen, NET_PIC_DATA_MAX_LEN);
                SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                               "rule", "target",
                               info->byTargetImg, imgLen);
            }
        } else if (lCommand == NET_ALARM_FACE_COMPARE &&
                   *pnBufLen >= (INT32)sizeof(NET_AlarmFaceCompareInfo_S)) {
            auto* info = (NET_AlarmFaceCompareInfo_S*)pAlarmInfo;
            printf("  [FACE_COMPARE/人脸比对] AlarmType: 0x%x (%s), 通道 / Channel: %u, 事件ID / EventId: %d, 比对结果 / Result: %d, 相似度 / Similarity: %d, 人脸ID / FaceId: %d, 时间戳 / TimestampMs: %lld\n",
                   info->uAlarmType,
                   GetAlarmTypeName(info->uAlarmType),
                   info->uChannel,
                   info->nEventId,
                   info->nCompResult,
                   info->nSimilarity,
                   info->nFaceId,
                   (long long)info->llTimestampMs);
            printf("  [FACE_COMPARE/人脸比对] 库名称 / LibName: %s, 人脸名称 / FaceName: %s\n",
                   info->strFaceLibName,
                   info->strFaceName);
            printf("  [FACE_COMPARE/人脸比对] 库脸路径 / LibFacePath: %s, 抓拍路径 / CapFacePath: %s, 抓拍图片路径 / CapImagePath: %s\n",
                   info->strLibFacePath,
                   info->strCapFacePath,
                   info->strCapImagePath);
            if (info->uLibFaceImgLen > 0) {
                const UINT32 imgLen = std::min<UINT32>(info->uLibFaceImgLen, NET_FACE_IMAGE_MAX_LEN);
                printf("  [FACE_COMPARE/人脸比对] 库脸图片长度 / LibFaceImgLen: %u (异步保存 / saving async)\n", imgLen);
                SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                               "face_compare", "lib_face",
                               info->byLibFaceImg, imgLen);
            }
            if (info->uCapFaceImgLen > 0) {
                const UINT32 imgLen = std::min<UINT32>(info->uCapFaceImgLen, NET_FACE_IMAGE_MAX_LEN);
                printf("  [FACE_COMPARE/人脸比对] 抓拍图片长度 / CapFaceImgLen: %u (异步保存 / saving async)\n", imgLen);
                SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                               "face_compare", "capture_face",
                               info->byCapFaceImg, imgLen);
            }
        } else if (alarmBase == NET_ALARM_BASE_AI &&
                   *pnBufLen >= (INT32)sizeof(NET_AlarmAiObjectInfo_S)) {
            auto* info = (NET_AlarmAiObjectInfo_S*)pAlarmInfo;
            printf("  [AI/智能分析] AlarmType: 0x%x (%s), 通道 / Channel: %u, 对象类型 / ObjectType: %u, 时间戳 / TimestampMs: %lld, 置信度 / Confidence: %.3f, 区域 / Rect: [%d,%d,%d,%d], 对象ID / ObjectID: %s, 图片长度 / ImgLen: %u\n",
                   info->uAlarmType, GetAlarmTypeName(info->uAlarmType), info->uChannel, info->uObjectType, (long long)info->llTimestampMs, info->fConfidence,
                   info->nLeft, info->nTop, info->nRight, info->nBottom, info->strObjectID, info->uImgLen);

            if (info->uPanoramaImgLen > 0) {
                const UINT32 imgLen = std::min<UINT32>(info->uPanoramaImgLen, NET_PIC_DATA_MAX_LEN);
                SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                               "ai_object", "panorama",
                               info->byPanoramaImg, imgLen);
            }

            if (info->uImgLen > 0) {
                bool isJpeg = (info->byImgData[0] == 0xFF && info->byImgData[1] == 0xD8);
                printf("  [AI/智能分析] 图片信息 / ImageInfo: 格式 / Format=%s, 大小 / Size=%u bytes (异步保存 / saving async)\n",
                       isJpeg ? "JPEG" : "Unknown",
                       info->uImgLen);

                const UINT32 imgLen = std::min<UINT32>(info->uImgLen, NET_PIC_DATA_MAX_LEN);
                SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                               "ai_object", "alarm_image",
                               info->byImgData, imgLen);
            }

            if (lCommand == NET_ALARM_FACE_DETECT ||
                lCommand == NET_ALARM_FACE_CAPTURE ||
                lCommand == NET_ALARM_FACE_COMPARE) {
                const bool isFaceCompare = lCommand == NET_ALARM_FACE_COMPARE;
                const char* imageKind = isFaceCompare ? "CompareTarget/比对目标" :
                    (info->fConfidence == 1.0f ? "Panorama/全景" : "Thumbnail/缩略图");
                printf("  [AI/智能分析] 人脸图片类型 / FaceImageKind: %s\n", imageKind);
                printf("  [AI/智能分析] 人脸详情 / FaceDetails: 告警类型 / AlarmType=0x%x, 通道 / channel=%u, 对象类型 / objectType=%u, 置信度 / confidence=%.3f, 对象ID / objectId=%s\n",
                       info->uAlarmType, info->uChannel, info->uObjectType, info->fConfidence, info->strObjectID);
                if (isFaceCompare) {
                    printf("  [AI/智能分析] 人脸比对相似度 / FaceCompareSimilarity: %.3f\n", info->fConfidence);
                }
                if (info->uImgLen > 0) {
                    const UINT32 imgLen = std::min<UINT32>(info->uImgLen, NET_PIC_DATA_MAX_LEN);
                    const char* eventName = isFaceCompare ? "face_compare" :
                        (lCommand == NET_ALARM_FACE_CAPTURE ? "face_capture" : "face_detect");
                    SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                                   eventName, imageKind,
                                   info->byImgData, imgLen);
                }
            }
        } else if (alarmBase == NET_ALARM_BASE_TRAFFIC &&
                   *pnBufLen >= (INT32)sizeof(NET_AlarmPlateInfo_S)) {
            auto* info = (NET_AlarmPlateInfo_S*)pAlarmInfo;
            printf("  [TRAFFIC/交通管理] AlarmType: 0x%x (%s), 通道 / Channel: %u, 车牌 / Plate: %s, 车牌颜色 / PlateColor: %u, 车辆类型 / VehicleType: %u, 速度 / Speed: %u, 车道 / Lane: %u, 车牌图片长度 / PlateImgLen: %u\n",
                   info->uAlarmType, GetAlarmTypeName(info->uAlarmType), info->uChannel, info->strPlateNumber, info->uPlateColor, info->uVehicleType, info->uSpeed, info->uLaneNo, info->uPlateImgLen);
            if (info->uPlateImgLen > 0) {
                const UINT32 imgLen = std::min<UINT32>(info->uPlateImgLen, NET_VEH_PLATE_IMAGE_LEN);
                printf("  [TRAFFIC/交通管理] 车牌图片长度 / PlateImgLen: %u (异步保存 / saving async)\n", imgLen);
                const char* eventName = info->uAlarmType == NET_ALARM_PLATE_RECOGNITION ? "plate_recognition" : "traffic_congestion";
                SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                               eventName, "plate",
                               info->byPlateImg, imgLen);
            }
        } else if (alarmBase == NET_ALARM_BASE_EXCEPTION &&
                   *pnBufLen >= (INT32)sizeof(NET_AlarmExceptionInfo_S)) {
            auto* info = (NET_AlarmExceptionInfo_S*)pAlarmInfo;
            printf("  [EXCEPTION/异常告警] AlarmType: 0x%x (%s), 通道 / Channel: %u, 硬盘号 / DiskNo: %u, 状态 / Status: %u\n",
                   info->uAlarmType, GetAlarmTypeName(info->uAlarmType), info->uChannel, info->uDiskNo, info->uStatus);
        } else if (alarmBase == NET_ALARM_BASE_CAPTURE &&
                   *pnBufLen >= (INT32)sizeof(NET_AlarmCaptureInfo_S)) {
            auto* info = (NET_AlarmCaptureInfo_S*)pAlarmInfo;
            printf("  [CAPTURE/抓拍] AlarmType: 0x%x (%s), 通道 / Channel: %u, 抓拍类型 / CaptureType: %u (%s), 时间戳 / TimestampMs: %lld\n",
                   info->uAlarmType, GetAlarmTypeName(info->uAlarmType), info->uChannel,
                   info->uCaptureType, GetCaptureTypeName(info->uCaptureType), (long long)info->llTimestampMs);
            printf("  [CAPTURE/抓拍] 全景图分辨率 / PanoramaSize: %ux%u, 全景图长度 / PanoramaLen: %u, 裁剪数量 / CropCount: %u\n",
                   info->uPanoramaWidth, info->uPanoramaHeight,
                   info->stPanoramaImg.uDataLen, info->uCropCount);

            /* 保存全景图 */
            if (info->stPanoramaImg.pData && info->stPanoramaImg.uDataLen > 0) {
                printf("  [CAPTURE/抓拍][全景图/Panorama] [OK] 有图片数据 / Image available, 长度 / Length: %u bytes (异步保存 / saving async)\n",
                       info->stPanoramaImg.uDataLen);
                const char* eventName = info->uAlarmType == NET_ALARM_CAPTURE_PEOPLE ? "capture_people" :
                                        info->uAlarmType == NET_ALARM_CAPTURE_FACE ? "capture_face" :
                                        info->uAlarmType == NET_ALARM_CAPTURE_VEHICLE ? "capture_vehicle" : "capture_non_motor";
                SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                               eventName, "panorama",
                               info->stPanoramaImg.pData, info->stPanoramaImg.uDataLen);
            } else {
                printf("  [CAPTURE/抓拍][全景图/Panorama] [NO] 无图片数据 / No image\n");
            }

            /* 遍历裁剪小图 */
            UINT32 cropCount = std::min<UINT32>(info->uCropCount, NET_CAPTURE_CROP_MAX_NUM);
            for (UINT32 i = 0; i < cropCount; ++i) {
                const auto& crop = info->stCropImages[i];
                printf("  [CAPTURE/抓拍][裁剪%u] 坐标 / Rect: [%u,%u,%u,%u], 目标类型 / TargetType: %u, 置信度 / Confidence: %.3f, TrackID: %d, 图片长度 / ImgLen: %u\n",
                       i, crop.uCropX, crop.uCropY, crop.uCropWidth, crop.uCropHeight,
                       crop.uTargetType, crop.fConfidence, crop.nTrackID, crop.stImage.uDataLen);

                if (crop.stImage.pData && crop.stImage.uDataLen > 0) {
                    printf("  [CAPTURE/抓拍][裁剪%u] [OK] 有图片数据 / Image available (异步保存 / saving async)\n", i);
                    const char* eventName = info->uAlarmType == NET_ALARM_CAPTURE_PEOPLE ? "capture_people" :
                                            info->uAlarmType == NET_ALARM_CAPTURE_FACE ? "capture_face" :
                                            info->uAlarmType == NET_ALARM_CAPTURE_VEHICLE ? "capture_vehicle" : "capture_non_motor";
                    const std::string kind = "crop_" + std::to_string(i);
                    SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                                   eventName, kind.c_str(),
                                   crop.stImage.pData, crop.stImage.uDataLen);
                } else {
                    printf("  [CAPTURE/抓拍][裁剪%u] [NO] 无图片数据 / No image\n", i);
                }
            }
        } else if (alarmBase == NET_ALARM_BASE_STATISTICS &&
                   *pnBufLen >= (INT32)sizeof(NET_AlarmStatisticsInfo_S)) {
            auto* info = (NET_AlarmStatisticsInfo_S*)pAlarmInfo;
            printf("  [STATISTICS/统计告警] AlarmType: 0x%x (%s), 通道 / Channel: %u, 统计类型 / StatisticsType: %u (%s), 规则ID / RuleID: %u, 时间戳 / TimestampMs: %lld\n",
                   info->uAlarmType, GetAlarmTypeName(info->uAlarmType), info->uChannel, info->uStatisticsType, info->uRuleID,
                   GetStatisticsTypeName(info->uStatisticsType), (long long)info->llTimestampMs);
            printf("  [STATISTICS/统计告警] 进入 / Enter: %u, 离开 / Leave: %u, 总计 / Total: %u, "
                   "当前人数 / CurrentPeople: %u, 平均停留时间 / AverageStayTimeSec: %u, 目标数量 / TargetCount: "
                   "%u, 全景图片长度 / PanoramaImgLen: %u\n",
                   info->uEnterCount, info->uLeaveCount, info->uTotalCount,
                   info->uCurrentPeopleCount, info->uAverageStayTimeSec,
                   info->uTargetCount, info->uPanoramaImgLen);
            UINT32 targetCount = info->uTargetCount;
            if (targetCount > NET_ALARM_STATISTICS_TARGET_MAX_NUM) {
                targetCount = NET_ALARM_STATISTICS_TARGET_MAX_NUM;
            }
            // ========== 特写图片信息 / Close-up Image Info ==========
            printf("  [STATISTICS/统计告警][特写图片/Close-up] 目标数量 / TargetCount: %u\n", targetCount);
            for (UINT32 i = 0; i < targetCount; ++i) {
                const auto& target = info->stTargets[i];
                printf("  [STATISTICS/统计告警][特写图片/Close-up][目标%u] 跟踪ID / TrackID: %d, 规则ID / RuleID: %u, 抓拍类型 / SnapshotType: %u, 区域 / Rect: [%d,%d,%d,%d], 时间戳 / TimestampMs: %lld, 方向 / Direction: %d, 图片长度 / ImgLen: %u\n",
                       i,
                       target.nTrackID,
                       target.uRuleID,
                       target.uSnapshotType,
                       target.nLeft,
                       target.nTop,
                       target.nRight,
                       target.nBottom,
                       (long long)target.llTimestampMs,
                       target.nDirection,
                       target.uImgLen
                    );
                if (target.uImgLen > 0) {
                    const UINT32 imgLen = std::min<UINT32>(target.uImgLen, NET_PIC_DATA_MAX_LEN);
                    printf("  [STATISTICS/统计告警][特写图片/Close-up][目标%u] [OK] 有图片数据 / Image available, 长度 / Length: %u bytes (异步保存 / saving async)\n", i, imgLen);
                    const std::string kind = "target_" + std::to_string(i);
                    const char* eventName = info->uStatisticsType == NET_STATISTICS_TYPE_PEOPLE_DENSITY ? "density" : "flow";
                    SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                                   eventName, kind.c_str(),
                                   target.byImgData, imgLen);
                } else {
                    printf("  [STATISTICS/统计告警][特写图片/Close-up][目标%u] [NO] 无图片数据 / No image\n", i);
                }
            }
            // ========== 全景图片信息 / Panorama Image Info ==========
            printf("  [STATISTICS/统计告警][全景图片/Panorama] ");
            if (info->uPanoramaImgLen > 0) {
                const UINT32 imgLen = std::min<UINT32>(info->uPanoramaImgLen, NET_PIC_DATA_MAX_LEN);
                printf("[OK] 有图片数据 / Image available, 长度 / Length: %u bytes (异步保存 / saving async)\n", imgLen);
                const char* eventName = info->uStatisticsType == NET_STATISTICS_TYPE_PEOPLE_DENSITY ? "density" : "flow";
                SubmitImageSave(pAlarmer ? pAlarmer->strDeviceIP : nullptr,
                               eventName, "panorama",
                               info->byPanoramaImg, imgLen);
            } else {
                printf("[NO] 无图片数据 / No image\n");
            }
        } else {
            // 未知结构：按字符串尝试打印（一般是 JSON 兜底透传）
            printf("  [UNKNOWN/未知类型] Alarm Info (raw): %s\n", pAlarmInfo);
        }
    }
    printf("----------------------------------------\n");
}

void STDCALL OnChannelStatus(NET_ChannelInfo_S *pInfo, LPVOID pUserData)
 {
    (void)pUserData;
    if (!pInfo) {
        printf("[通道状态/Channel Status] 收到空的通道信息 / Received empty channel info\n");
        printf("----------------------------------------\n");
        return;
    }

    struct ChnPrev { int online; int devState; int recordStatus; };
    static std::map<UINT32, ChnPrev> s_prev;
    static bool s_first = true;

    UINT32 ch = pInfo->uChannel;
    auto it = s_prev.find(ch);
    auto onlineStr = [](int v) { return v ? "在线/Online" : "离线/Offline"; };

    if (s_first) {
        printf("[通道状态/Channel Status - 首次/Initial] 通道 / Channel:%u  在线 / Online=%d(%s)  设备状态 / DevState=%d  录像状态 / RecState=%d\n",
               ch, pInfo->byOnline, onlineStr(pInfo->byOnline),
               pInfo->nDevState, pInfo->nRecordStatus);
        printf("  通道名 / ChnName: %s  设备名 / DevName: %s  IP: %s  序列号 / Serial: %s\n",
               pInfo->strChannelName, pInfo->strDevName,
               pInfo->strDeviceIP, pInfo->strSerialNum);
        s_first = false;
    } else if (it == s_prev.end() ||
               it->second.online != pInfo->byOnline ||
               it->second.devState != pInfo->nDevState ||
               it->second.recordStatus != pInfo->nRecordStatus) {

        std::ostringstream oss;
        oss << "[通道状态/Channel Status - 变更/Changed] 通道 / Channel:" << ch << "\n";
        if (it != s_prev.end()) {
            oss << "  在线状态 / Online:  " << it->second.online << "(" << onlineStr(it->second.online)
                << ")  -->  " << (int)pInfo->byOnline << "(" << onlineStr(pInfo->byOnline) << ")\n";
            oss << "  设备状态 / DevState:  " << it->second.devState
                << "  -->  " << (int)pInfo->nDevState << "\n";
            oss << "  录像状态 / RecState:  " << it->second.recordStatus
                << "  -->  " << (int)pInfo->nRecordStatus << "\n";
        } else {
            oss << "  在线状态 / Online:  ???  -->  " << (int)pInfo->byOnline << "(" << onlineStr(pInfo->byOnline) << ")\n";
            oss << "  设备状态 / DevState:  ???  -->  " << (int)pInfo->nDevState << "\n";
            oss << "  录像状态 / RecState:  ???  -->  " << (int)pInfo->nRecordStatus << "\n";
        }
        oss << "  通道名 / ChnName: " << pInfo->strChannelName
            << "  设备名 / DevName: " << pInfo->strDevName
            << "  IP: " << pInfo->strDeviceIP
            << "  序列号 / Serial: " << pInfo->strSerialNum;
        printf("%s\n", oss.str().c_str());
   } else {
        printf("[通道状态/Channel Status] 通道 / Channel:%u  在线 / Online=%d(%s)  设备状态 / DevState=%d  录像状态 / RecState=%d\n",
               ch, pInfo->byOnline, onlineStr(pInfo->byOnline),
               pInfo->nDevState, pInfo->nRecordStatus);
        printf("  通道名 / ChnName: %s  设备名 / DevName: %s  IP: %s  序列号 / Serial: %s\n",
               pInfo->strChannelName, pInfo->strDevName,
               pInfo->strDeviceIP, pInfo->strSerialNum);
    }

    s_prev[ch] = {pInfo->byOnline, pInfo->nDevState, pInfo->nRecordStatus};
    printf("----------------------------------------\n");
}

int main() {
    // Register signal handler
    signal(SIGINT, signal_handler);

    printf("Starting SDK Client Alarm Demo...\n");

    // 启动图片异步保存线程
    std::thread saveThread(ImageSaveThread);

    // Initialize SDK
    if (!NET_clientInit()) {
        printf("NET_clientInit failed!\n");
        g_saveThreadRunning = false;
        g_queueCV.notify_one();
        if (saveThread.joinable()) saveThread.join();
        return -1;
    }
    printf("NET_clientInit success.\n");

        // Set log to file
#ifdef _WIN32
    const char* logDir = "root/log";
    _mkdir("root");
    _mkdir(logDir);
#else
    const char* logDir = "/root/log";
    mkdir("root", 0755);
    mkdir(logDir, 0755);
#endif
    if (!NET_clientSetLogToFile(0, (char*)logDir, 5 * 1024 * 1024, 10)) {
        printf("NET_clientSetLogToFile failed!\n");
    } else {
        printf("NET_clientSetLogToFile success, log directory: %s\n", logDir);
    }

    // Login Information (Hardcoded as per existing demo)
    NET_DeviceLoginInfo_S struLoginInfo = {0};
    NET_DeviceInfo_S struDeviceInfo = {0};

    struLoginInfo.uPort = 9019;
    strcpy(struLoginInfo.strIPAddr, "172.16.25.216");
    strcpy(struLoginInfo.strUserName, "admin");
    strcpy(struLoginInfo.strPassword, "itc20232024");

    printf("Logging in to %s:%d...\n", struLoginInfo.strIPAddr, struLoginInfo.uPort);
    LPVOID lpUserID = NET_clientLogin(&struLoginInfo, &struDeviceInfo);

    if (lpUserID == NULL) { 
        printf("NET_clientLogin failed!\n");
        NET_clientCleanup();
        return -1;
    }
    printf("Login success. UserID: %p\n", lpUserID);

    // Set Alarm Callback
    if (!NET_clientSetAlarmCallBack(lpUserID, AlarmCallBack, NULL)) {
        printf("NET_clientSetAlarmCallBack failed!\n");
        NET_clientLogout(lpUserID);
        NET_clientCleanup();
        return -1;
    }
    printf("SetAlarmCallBack success.\n");

    if (!NET_clientSetChannelStatusCallBack(lpUserID, OnChannelStatus, NULL)) {
        printf("NET_clientSetChannelStatusCallBack failed!\n");
        NET_clientLogout(lpUserID);
        NET_clientCleanup();
        return -1;
    }
    printf("SetChannelStatusCallBack success.\n");

    // Start Listening
    if (!NET_clientStartListen(lpUserID)) {
        printf("NET_clientStartListen failed!\n");
        NET_clientLogout(lpUserID);
        NET_clientCleanup();
        return -1;
    }
    printf("StartListen success. Waiting for alarms... (Press Ctrl+C to stop)\n");

    // Main loop
    while (g_running) {
        SleepSeconds(1);
    }

    printf("Stopping listen...\n");
    NET_clientStopListen(lpUserID);

    printf("Logging out...\n");
    NET_clientLogout(lpUserID);

    printf("Cleaning up SDK...\n");
    NET_clientCleanup();

    // 停止图片保存线程
    printf("Stopping image save thread...\n");
    g_saveThreadRunning = false;
    g_queueCV.notify_one();
    if (saveThread.joinable()) {
        saveThread.join();
    }

    printf("Exiting.\n");
    return 0;
}
