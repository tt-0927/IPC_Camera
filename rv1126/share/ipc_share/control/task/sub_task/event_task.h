/*** 
 * @FilePath     : event_task.h
 * @Author       : huangjunda
 * @Date         : 2025-04-29 09:54:20
 * @LastEditors  : cyc
 * @LastEditTime : 2025-09-26 15:07:01
 * @Description  : 检索事件处理
 */

#pragma once

#ifdef SCENE_INTELLIGENT_ANALYSIS
#include <vector>
#include <string>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <atomic>
#include <cstdio>
#endif

#include "task_sub_class.h"

namespace Task
{
    namespace Event
    {

        /**
         * @brief   : 普通事件
         */
        /* 普通事件启用状态 */
        TaskSubClass(GetOrdinaryEventEnableStatus)
        /* 移动侦测 */
        TaskSubClass(GetMotionDetectionInfo)
        TaskSubClass(SetMotionDetectionInfo)
        /* 遮挡侦测 */
        TaskSubClass(GetHideAlarmInfo)
        TaskSubClass(SetHideAlarmInfo)
        /* 异常报警 */
        TaskSubClass(GetAbnormalAlarmInfo)
        TaskSubClass(SetAbnormalAlarmInfo)
        /* 声音报警 */
        TaskSubClass(GetAudioAlarmInfo)
        TaskSubClass(SetAudioAlarmInfo)
        TaskSubClass(EditAudioAlarmCustomInfo)
        TaskSubClass(GetAudioAlarmCustomInfo)
        TaskSubClass(SetAudioAlarmCustomInfo)
        /* 报警输入 */
        TaskSubClass(GetIoInputInfo)
        TaskSubClass(SetIoInputInfo)
        /* 报警输出 */
        TaskSubClass(GetIoOutputInfo)
        TaskSubClass(SetIoOutputInfo)
        /* 闪光报警 */
        TaskSubClass(GetFlashAlarmInfo)
        TaskSubClass(SetFlashAlarmInfo)
        /* 手动声光报警联动 */
        TaskSubClass(TriggerSoundLightAlarm)
        /* PIR报警 */
        TaskSubClass(GetPirAlarmInfo)
        TaskSubClass(SetPirAlarmInfo)

        /**
         * @brief   : 周界事件
         */
         
        /* 越界侦测 */
        TaskSubClass(GetBoundaryDetectionInfo)
        TaskSubClass(SetBoundaryDetectionInfo)
        /* 区域入侵 */
        TaskSubClass(GetFieldDetectionInfo)
        TaskSubClass(SetFieldDetectionInfo)
        /* 进入区域 */
        TaskSubClass(GetEnterRegionDetectInfo)
        TaskSubClass(SetEnterRegionDetectInfo)
        /* 离开区域 */
        TaskSubClass(GetLeaveRegionDetectInfo)
        TaskSubClass(SetLeaveRegionDetectInfo)

        /**
         * @brief   : smart事件
         */
        /* 音频异常侦测 */
        TaskSubClass(GetAudioAnomalyInfo)
        TaskSubClass(SetAudioAnomalyInfo)
        TaskSubClass(GetAudioAnomalyCurrentDb)
        /* 场景变更侦测 */
        TaskSubClass(GetSceneChangeInfo)
        TaskSubClass(SetSceneChangeInfo)
        /* 徘徊侦测 */
        TaskSubClass(GetLoiteringDetectionInfo)
        TaskSubClass(SetLoiteringDetectionInfo)
        /* 人员聚集侦测 */
        TaskSubClass(GetCrowdGatheringInfo)
        TaskSubClass(SetCrowdGatheringInfo)
        /* 停车侦测 */
        TaskSubClass(GetParkDetectionInfo)
        TaskSubClass(SetParkDetectionInfo)
        /* 物品遗留侦测 */
        TaskSubClass(GetUnattendedObjectInfo)
        TaskSubClass(SetUnattendedObjectInfo)
        /* 物品拿取侦测 */
        TaskSubClass(GetObjectRemovalInfo)
        TaskSubClass(SetObjectRemovalInfo)
        /* 宠物识别 */
        TaskSubClass(GetPetRecognitionInfo)
        TaskSubClass(SetPetRecognitionInfo)
#if CAP_AI_PET_LEASH
        /* 人宠共存识别 */
        TaskSubClass(GetPetLeashInfo)
        TaskSubClass(SetPetLeashInfo)
#endif
#if CAP_AI_FACE_RECOGNITION
        /* 人脸识别 */
        TaskSubClass(GetFaceRecognitionInfo)
        TaskSubClass(SetFaceRecognitionInfo)
#else
        /* 旧人脸能力 */
        TaskSubClass(GetFaceDetectionInfo)
        TaskSubClass(SetFaceDetectionInfo)
        TaskSubClass(GetFaceCaptureInfo)
        TaskSubClass(SetFaceCaptureInfo)
#endif
#if CAP_AI_FACE_COMPARE
        /* 人脸比对 */
        TaskSubClass(GetFaceCompareInfo)
        TaskSubClass(SetFaceCompareInfo)
#endif
        /* 人脸抓拍叠加信息 */
        TaskSubClass(GetFaceCaptureOverlayInfo)
        TaskSubClass(SetFaceCaptureOverlayInfo)
#if CAP_AI_FACE_COMPARE
        /*人脸名单库操作*/
        TaskSubClass(AddTargetLib)
        TaskSubClass(DelTargetLib)
        TaskSubClass(SetTargetLib)
        TaskSubClass(GetTargetLib)
        TaskSubClass(AddFaceInfo)
        TaskSubClass(DelFaceInfo)
        TaskSubClass(SetFaceInfo)
        TaskSubClass(GetFaceInfo)
        TaskSubClass(DelFaceFile)
#endif
#ifdef SCENE_INTELLIGENT_ANALYSIS
        /**
        * @brief   : 场景智能分析
        */
        /* 画面分析 */
        TaskSubClass(GetImageAnalysisInfo)
        TaskSubClass(SetImageAnalysisInfo)
        TaskSubClass(RtImageAnalysisInfoResult)
        TaskSubClass(CtrlImageAnalysisStop)
        TaskSubClass(OperateImageAnalysisRecord)
        /* 文字预设任务 */
        TaskSubClass(GetTextPresetTaskInfo)
        TaskSubClass(SetTextPresetTaskInfo)
        /* 实时预警推送 */
        TaskSubClass(GetRealAlarmPushInfo)
        TaskSubClass(GetRealAlarmProcessInfo)
        TaskSubClass(SetRealAlarmPushInfo)
#endif

#ifdef SCENE_INTELLIGENCE
        /**
        * @brief   : 场景智能
        */

        /* 行人识别配置 */
        TaskSubClass(GetPersonDetectionInfo)
        TaskSubClass(SetPersonDetectionInfo)
        /* 机动车识别配置 */
        TaskSubClass(GetMotorVehicleDetectionInfo)
        TaskSubClass(SetMotorVehicleDetectionInfo)
        /* 非机动车识别配置 */
        TaskSubClass(GetNonMotorVehicleDetectionInfo)
        TaskSubClass(SetNonMotorVehicleDetectionInfo)

        /* 推送人脸抓拍信息 */
        TaskSubClass(PushFaceCaptureInfo)
        TaskSubClass(SetPushFaceCaptureInfo)

        /* 推送行人抓拍信息 */
        TaskSubClass(PushPersonCaptureInfo)
        /* 推送机动车抓拍信息 */
        TaskSubClass(PushMotorVehicleCaptureInfo)
        /* 推送非机动车抓拍信息 */
        TaskSubClass(PushNonMotorVehicleCaptureInfo)

        // 翻越围栏
        TaskSubClass(GetFenceClimbingInfo)
        TaskSubClass(SetFenceClimbingInfo)

        // 离岗
        TaskSubClass(GetLeavePostInfo)
        TaskSubClass(SetLeavePostInfo)

        // 违规变道
        TaskSubClass(GetIllegalLaneChangeInfo)
        TaskSubClass(SetIllegalLaneChangeInfo)

        // 逆行
        TaskSubClass(GetReverseDirectionInfo)
        TaskSubClass(SetReverseDirectionInfo)

        // 非机动车闯入
        TaskSubClass(GetNonMotorVehicleIntrusionInfo)
        TaskSubClass(SetNonMotorVehicleIntrusionInfo)

        // 应急车道占用
        TaskSubClass(GetEmergencyLaneOccupancyInfo)
        TaskSubClass(SetEmergencyLaneOccupancyInfo)

        // 行人闯入检测
        TaskSubClass(GetPedestrianIntrusionInfo)
        TaskSubClass(SetPedestrianIntrusionInfo)

        // // 烟火识别
        // TaskSubClass(GetSmokeFireInfo)
        // TaskSubClass(SetSmokeFireInfo)

        // 道路积水检测
        TaskSubClass(GetRoadPondingInfo)
        TaskSubClass(SetRoadPondingInfo)

        // 井盖异常检测
        TaskSubClass(GetManholeCoverAbnormalInfo)
        TaskSubClass(SetManholeCoverAbnormalInfo)

        // 睡岗识别
        TaskSubClass(GetSleepOnDutyInfo)
        TaskSubClass(SetSleepOnDutyInfo)

        // 电瓶车进电梯识别
        TaskSubClass(GetElectricVehicleInElevatorInfo)
        TaskSubClass(SetElectricVehicleInElevatorInfo)

        // 人员倒地识别
        TaskSubClass(GetPersonFallDownInfo)
        TaskSubClass(SetPersonFallDownInfo)

        // 施工占道识别
        TaskSubClass(GetConstructionOccupyRoadInfo)
        TaskSubClass(SetConstructionOccupyRoadInfo)

        // 拥堵识别
        TaskSubClass(GetCongestionInfo)
        TaskSubClass(SetCongestionInfo)

        // 车牌识别
        TaskSubClass(GetLicensePlateRecognitionInfo)
        TaskSubClass(SetLicensePlateRecognitionInfo)

        // 高空安全带识别
        TaskSubClass(GetHighAltitudeSeatbeltInfo)
        TaskSubClass(SetHighAltitudeSeatbeltInfo)

        // 安全帽识别
        TaskSubClass(GetSafetyHelmetInfo)
        TaskSubClass(SetSafetyHelmetInfo)

        // 摔倒识别
        TaskSubClass(GetPersonFallInfo)
        TaskSubClass(SetPersonFallInfo)

        // 玩手机识别
        TaskSubClass(GetPhoneUsageInfo)
        TaskSubClass(SetPhoneUsageInfo)

        // 抽烟识别
        TaskSubClass(GetSmokingInfo)
        TaskSubClass(SetSmokingInfo)

        // 明火识别
        TaskSubClass(GetOpenFlameInfo)
        TaskSubClass(SetOpenFlameInfo)

        // 黄土裸露识别
        TaskSubClass(GetBareSoilInfo)
        TaskSubClass(SetBareSoilInfo)

        // 洞口防护栏识别
        TaskSubClass(GetHoleProtectionBarInfo)
        TaskSubClass(SetHoleProtectionBarInfo)

        // 反光衣识别
        TaskSubClass(GetReflectiveClothingInfo)
        TaskSubClass(SetReflectiveClothingInfo)
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
        // 烟火识别
        TaskSubClass(GetSmokeFireInfo)
        TaskSubClass(SetSmokeFireInfo)   
#endif

#if CAP_AI_SMOKE_FIRE_DETECT
        /* 平台手动抓图并送烟火识别 */
        TaskSubClass(SmokeFireSnapshotDetect)  
#endif

#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
        // 垃圾暴露识别
        TaskSubClass(GetGarbageExposureInfo)
        TaskSubClass(SetGarbageExposureInfo)

        // 垃圾满溢识别
        TaskSubClass(GetGarbageOverflowInfo)
        TaskSubClass(SetGarbageOverflowInfo)
        /* 垃圾站手动抓图并送垃圾识别 */
        TaskSubClass(GarbageStationSnapshotDetect)
#endif

#if CAP_AI_PEOPLE_STATISTICS
        /* 人流统计 */
        TaskSubClass(GetPeopleFlowStatisticsInfo)
        TaskSubClass(SetPeopleFlowStatisticsInfo)
        TaskSubClass(ClearPeopleFlowStatisticsResult)
        /* 人员密度检测 */
        TaskSubClass(GetPeopleDensityDetectionInfo)
        TaskSubClass(SetPeopleDensityDetectionInfo)
#endif

#if CAP_SCENE_INDUSTRIAL_PARK_EXHIBITION
        TaskSubClass(GetSopStepInfo)
        TaskSubClass(SetSopStepInfo)
        TaskSubClass(GetScaleReadingInfo)
        TaskSubClass(SetScaleReadingInfo)
        TaskSubClass(GetSurfaceDefectInfo)
        TaskSubClass(SetSurfaceDefectInfo)
        TaskSubClass(GetInstrumentDisplayInfo)
        TaskSubClass(SetInstrumentDisplayInfo)
        TaskSubClass(GetPackageZoneInfo)
        TaskSubClass(SetPackageZoneInfo)
        TaskSubClass(GetPetLeashInfo)
        TaskSubClass(SetPetLeashInfo)
        /* 推送SOP装配事件信息(7414) */
        TaskSubClass(PushSopStepInfo)
        /* 推送SOP帧级检测目标信息(7415) */
        TaskSubClass(PushSopDetectInfo)
#endif
#if CAP_SCENE_SMART_WAREHOUSING
        TaskSubClass(GetWorkUniformInfo)
        TaskSubClass(SetWorkUniformInfo)
        TaskSubClass(GetStorageSlotGoodsInfo)
        TaskSubClass(SetStorageSlotGoodsInfo)
        TaskSubClass(GetEmptyPalletInfo)
        TaskSubClass(SetEmptyPalletInfo)
#endif
#if CAP_SCENE_SMART_RETAIL
        TaskSubClass(GetFlowHeatStatisticsInfo)
        TaskSubClass(SetFlowHeatStatisticsInfo)
        TaskSubClass(GetBarCounterHygieneInfo)
        TaskSubClass(SetBarCounterHygieneInfo)
        /* 人员计数 */
        TaskSubClass(GetPeopleCountingInfo)
        TaskSubClass(SetPeopleCountingInfo)
        /* 区域停留识别 */
        TaskSubClass(GetRegionStayInfo)
        TaskSubClass(SetRegionStayInfo)
        /* 货架摆放识别（由产业园展厅场景迁入） */
        TaskSubClass(GetShelfPlacementInfo)
        TaskSubClass(SetShelfPlacementInfo)
#endif
#if CAP_SCENE_INDUSTRIAL_PARK_EXHIBITION || CAP_SCENE_SMART_WAREHOUSING
        TaskSubClass(GetDamageDetectionInfo)
        TaskSubClass(SetDamageDetectionInfo)
#endif

#if CAP_LOCAL_STORAGE
        /* 回放播放地址（HTTP 方式，供平台拉流回放） */
        TaskSubClass(GetReplayMediaInfo)
#endif

#ifdef SCENE_INTELLIGENCE
        /**
        * @brief   : 平安校园
        */
        /* 通道占用检测 */
        TaskSubClass(GetChannelOccupationInfo)
        TaskSubClass(SetChannelOccupationInfo)
        /* 攀爬识别检测 */
        TaskSubClass(GetClimbDetectionInfo)
        TaskSubClass(SetClimbDetectionInfo)
        /* 危险区域靠近检测 */
        TaskSubClass(GetDangerZoneApproachInfo)
        TaskSubClass(SetDangerZoneApproachInfo)
        /* 长时间滞留 */
        TaskSubClass(GetLongTimeStayInfo)
        TaskSubClass(SetLongTimeStayInfo)
        /* 危险区域滞留 */
        TaskSubClass(GetDangerZoneStayInfo)
        TaskSubClass(SetDangerZoneStayInfo)
        /* 重点区域异常滞留 */
        TaskSubClass(GetKeyAreaAbnormalStayInfo)
        TaskSubClass(SetKeyAreaAbnormalStayInfo)
        /* 天台滞留 */
        TaskSubClass(GetRooftopStayInfo)
        TaskSubClass(SetRooftopStayInfo)
        /* 明火离人识别 */
        TaskSubClass(GetOpenFlameLeaveInfo)
        TaskSubClass(SetOpenFlameLeaveInfo)
        /* 消防设施异常 */
        TaskSubClass(GetFireEquipmentAbnormalInfo)
        TaskSubClass(SetFireEquipmentAbnormalInfo)
        /* 排队拥堵检测 */
        TaskSubClass(GetQueueCrowdingInfo)
        TaskSubClass(SetQueueCrowdingInfo)
        /* 后厨无关人员进入 */
        TaskSubClass(GetKitchenUnrelatedPersonEntryInfo)
        TaskSubClass(SetKitchenUnrelatedPersonEntryInfo)
        /* 门禁异常通行 */
        TaskSubClass(GetAccessControlAbnormalPassageInfo)
        TaskSubClass(SetAccessControlAbnormalPassageInfo)
        /* 社交关系分析 */
        TaskSubClass(GetSocialRelationshipAnalysisInfo)
        TaskSubClass(SetSocialRelationshipAnalysisInfo)
        /* 后厨穿戴规范 */
        TaskSubClass(GetKitchenClothingComplianceInfo)
        TaskSubClass(SetKitchenClothingComplianceInfo)

        /* 打架斗殴检测 */
        TaskSubClass(GetFightDetectionInfo)
        TaskSubClass(SetFightDetectionInfo)
        /* 鼠患识别 */
        TaskSubClass(GetMouseDetectionInfo)
        TaskSubClass(SetMouseDetectionInfo)
#ifdef CAP_SCENE_SAFE_CAMPUS
        /* 后厨清洗穿戴规范 */
        TaskSubClass(GetKitchenCleaningClothingComplianceInfo)
        TaskSubClass(SetKitchenCleaningClothingComplianceInfo)
        /* 楼道拥挤 */
        TaskSubClass(GetCorridorCrowdingInfo)
        TaskSubClass(SetCorridorCrowdingInfo)
#endif
#endif
    } /* namespace Event end */
} /* namespace Task end */





#ifdef SCENE_INTELLIGENT_ANALYSIS

/**
  * @brief : 后台文件清理器 (单例模式)
  * 功能：维护唯一的一个后台线程，串行处理文件删除请求
*/
class AnalysisFileCleaner {
public:
    /*获取单例实例*/
    static AnalysisFileCleaner& instance() {
        static AnalysisFileCleaner instance;
        return instance;
    }

    /*提交需要删除的文件路径列表 */
    void pushTasks(const std::vector<std::string>& filePaths) {
        if (filePaths.empty()) return;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            for (const auto& path : filePaths) {
                if (!path.empty()) {
                    m_tasks.push(path);
                }
            }
        }
        /*唤醒后台线程*/
        m_cv.notify_one();
    }

    /*析构函数：确保程序退出时线程结束*/
    ~AnalysisFileCleaner() {
        m_stop = true;
        m_cv.notify_all(); // 唤醒线程让它退出
        if (m_worker.joinable()) {
            m_worker.join();
        }
    }

    /* 禁止拷贝*/
    AnalysisFileCleaner(const AnalysisFileCleaner&) = delete;
    AnalysisFileCleaner& operator=(const AnalysisFileCleaner&) = delete;

private:
    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::queue<std::string> m_tasks;
    std::atomic<bool> m_stop;
    std::thread m_worker;

    /* 私有构造，启动线程*/
    AnalysisFileCleaner() : m_stop(false) {
        m_worker = std::thread([this] {
            while (true) {
                std::string filePath;
                {
                    std::unique_lock<std::mutex> lock(m_mutex);
                    /* 等待条件：任务队列不为空 或 收到停止信号*/
                    m_cv.wait(lock, [this] { return m_stop || !m_tasks.empty(); });

                    if (m_stop && m_tasks.empty()) return; // 退出线程

                    if (!m_tasks.empty()) {
                        filePath = m_tasks.front();
                        m_tasks.pop();
                    }
                }

                /* 在锁外执行删除，避免阻塞任务添加*/
                if (!filePath.empty()) {
                    std::remove(filePath.c_str());
                }
            }
        });
    }
};

#endif
