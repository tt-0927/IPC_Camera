/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/pmnm_algo_detect.cpp
 * @Date         : 2026-10-12
 * @Description  : 人车非检测业务算法实现（取流框架，推理内核复用 algorithm_mode 纯检测组件）
 */

#include "pmnm_algo_detect.hpp"

#include <algorithm>
#include <chrono>
#include <unistd.h>
#include <vector>

#include "algorithm_define.hpp"
#include "common_process.h"
#include "region_stay_processor.hpp"
#include "group4_sub_detector.hpp"
#include "crowd_gathering_sub_detector.hpp"
#include "intrusion_sub_detector.hpp"
#include "non_motor_vehicle_intrusion_sub_detector.hpp"
#include "pedestrian_intrusion_sub_detector.hpp"
#include "emergency_lane_sub_detector.hpp"
#include "parking_sub_detector.hpp"
#include "person_attribute_sub_detector.hpp"
#include "vehicle_plate_sub_detector.hpp"
#include "non_motor_attribute_sub_detector.hpp"
#if CAP_AI_PEOPLE_STATISTICS
#include "passage_count_sub_detector.hpp"
#endif
#include "pmnm_detect.hpp"
#include "video_define.h"
#include "share_data.h"

/* 数据队列容量 */
#define QUEUE_MAX (2)

/* 最大丢失帧数：节流后 ≈2fps，4 帧 ≈ 2s */
#define TRACKER_MAX_TIME_LOST (4)

/* 跟踪参数（阈值取 Group2 实测，落码后按实拍调参） */
static Tracker::TrackerConfig makeTrackerConfig()
{
    Tracker::TrackerConfig stConfig;
    stConfig.nClassCount    = PMNM_TRACK_CLASS_COUNT;
    stConfig.vecTrackThresh = {0.5f, 0.6f, 0.5f};
    stConfig.vecHighThresh  = {0.6f, 0.5f, 0.4f};
    stConfig.vecMatchThresh = {0.5f, 0.7f, 0.8f};
    stConfig.vecFrameId     = {0, 0, 0};
    stConfig.nMaxTimeLost   = TRACKER_MAX_TIME_LOST;
    return stConfig;
}

/* 配置区域为 1920x1080 基准，转换到 AI 检测帧分辨率（VPSS_CHANNEL_AI 同源宏）；区域无效返回 false */
static bool convertRegionToAiFrame(const Alarm::Region_S &stSrcRegion, Alarm::Region_S &stDstRegion)
{
    stDstRegion = stSrcRegion;
    if (!stDstRegion.IsValid())
    {
        return false;
    }
    stDstRegion.ConvertResolution(PIXEL_WIDTH_1920, PIXEL_HEIGHT_1080, PIXEL_WIDTH_AI, PIXEL_HEIGHT_AI);
    return true;
}

/* 事件配置规则 → 处理器判定规则（未绘制区域不参与判定） */
static bool makeRegionRule(const Alarm::Region_S &stRegion, unsigned int nSensitivity,
                           unsigned int nTimeThresholdSec, RegionRule_S &stRule)
{
    if (!convertRegionToAiFrame(stRegion, stRule.stRegion))
    {
        return false;
    }

    stRule.nRuleId = -1;
    stRule.nTimeThresholdSec = nTimeThresholdSec;
    stRule.nSensitivity = nSensitivity;
    return true;
}

CPMNMAlgoDetect::CPMNMAlgoDetect()
 : m_dateQueue(QUEUE_MAX)
{
    m_bRunning.store(true);
    m_thread = std::thread(&CPMNMAlgoDetect::run, this);
}

CPMNMAlgoDetect::~CPMNMAlgoDetect()
{
    /* 通知线程停止 */
    m_bRunning.store(false);
    m_condition.notify_all();
    MediaData_S stMediaData;
    m_dateQueue.pushOrReplace(stMediaData);
    if (m_thread.joinable())
    {
        m_thread.join();
    }
    unInit();
}

void CPMNMAlgoDetect::recvMediaData(MediaData_S stMediaData)
{
    if (!m_bAlgoEnable.load())
    {
        const int64_t llNowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        if (llNowMs - m_llLastDropLogMs > 5000)
        {
            m_llLastDropLogMs = llNowMs;
            dlog_info("PMNM_ALGO_DETECT: 取流未开启，丢弃帧（检查算法开关）");
        }
        return;
    }

    if (m_RecvManager.handleEvent(stMediaData.stMediaParam.nChannel))
    {
        if (m_dateQueue.size() >= QUEUE_MAX)
        {
            dlog_error("PMNM_ALGO_DETECT: 数据队列满了");
        }
        m_dateQueue.pushOrReplace(stMediaData);
    }
}

void CPMNMAlgoDetect::setAlgoEnCfg(const Event::AlgorithmConfig &stAlgoConfig)
{
    m_stClimbCfg.bEnable        = stAlgoConfig.nClimbDetection;
    m_stDangerZoneCfg.bEnable   = stAlgoConfig.nDangerZoneApproach;
    m_stLongTimeStayCfg.bEnable = stAlgoConfig.nLongTimeStay;
    m_stDangerZoneStayCfg.bEnable = stAlgoConfig.nDangerZoneStay;
    m_stKeyAreaAbnormalStayCfg.bEnable = stAlgoConfig.nKeyAreaAbnormalStay;
    m_stRooftopStayCfg.bEnable  = stAlgoConfig.nRooftopStay;
    m_stPersonLoiteringCfg.bEnable = stAlgoConfig.nEnLoiteringDetect;
    m_stQueueCrowdingCfg.bEnable = stAlgoConfig.nEnQueueCrowding;
#ifdef CAP_SCENE_SAFE_CAMPUS
    m_stCorridorCrowdingCfg.bEnable = stAlgoConfig.nCorridorCrowding;
#endif
    m_bCrowdGatheringEnable = (stAlgoConfig.nEnCrowdGathering != 0);
    m_bIntrusionEnable = (stAlgoConfig.nEnIntrusion != 0);
    m_bNonMotorVehicleIntrusionEnable = (stAlgoConfig.nEnNonMotorVehicleIntrusion != 0);
    m_bPedestrianIntrusionEnable = (stAlgoConfig.nEnPedestrianIntrusion != 0);
    m_bEmergencyLaneEnable = (stAlgoConfig.nEnEmergencyLaneOccupancy != 0);
    m_bParkingEnable = (stAlgoConfig.nEnParkingDetect != 0);
#if CAP_AI_PEOPLE_STATISTICS
    m_bPassageCountEnable = (stAlgoConfig.nEnPeopleFlowStatistics != 0);
#endif
    m_bPersonAttributeEnable = (stAlgoConfig.nEnPedestrianAttribute != 0);
    m_bMotorVehicleAttributeEnable = (stAlgoConfig.nEnMotorVehicleAttribute != 0);
    m_bNonMotorVehicleAttributeEnable = (stAlgoConfig.nEnNonMotorVehicleAttribute != 0);
    m_bLicensePlateEnable = (stAlgoConfig.nPlateNumber != 0);

    /* 启用的事件拉取详细配置并直接下发处理器 */
    if (stAlgoConfig.nClimbDetection)
    {
        Alarm::ClimbDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (stAlgoConfig.nDangerZoneApproach)
    {
        Alarm::DangerZoneApproach_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (stAlgoConfig.nLongTimeStay)
    {
        Alarm::LongTimeStayDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (stAlgoConfig.nDangerZoneStay)
    {
        Alarm::DangerZoneStayDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (stAlgoConfig.nKeyAreaAbnormalStay)
    {
        Alarm::KeyAreaAbnormalStayDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (stAlgoConfig.nRooftopStay)
    {
        Alarm::RooftopStayDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (stAlgoConfig.nEnLoiteringDetect)
    {
        Alarm::LoiteringDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (stAlgoConfig.nEnQueueCrowding)
    {
        Alarm::QueueCrowdingDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

#ifdef CAP_SCENE_SAFE_CAMPUS
    if (stAlgoConfig.nCorridorCrowding)
    {
        Alarm::CorridorCrowdingDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }
#endif

    /* Group4 行为检测（抽烟/睡岗/玩手机/摔倒）：开启即创建子检测器并通知其自拉配置 */
    m_bGroup4Enable = (stAlgoConfig.nEnSmoking != 0 || stAlgoConfig.nEnSleepOnDuty != 0 ||
                       stAlgoConfig.nEnPhoneUsage != 0 || stAlgoConfig.nEnTrip != 0);
    if (m_bGroup4Enable)
    {
        if (!m_pGroup4SubDetector)
        {
            m_pGroup4SubDetector = std::make_unique<CGroup4SubDetector>();
            dlog_info("PMNM_ALGO_DETECT: 创建 Group4 子检测器");
        }
        m_pGroup4SubDetector->updateConfig();
    }

    /* 人员聚集检测：开启即创建子检测器并通知其自拉配置（使用 Group2Detect_NS 模型） */
    if (m_bCrowdGatheringEnable)
    {
        if (!m_pCrowdGatheringSubDetector)
        {
            m_pCrowdGatheringSubDetector = std::make_unique<CCrowdGatheringSubDetector>();
            dlog_info("PMNM_ALGO_DETECT: 创建人员聚集子检测器");
        }
        m_pCrowdGatheringSubDetector->updateConfig();
    }

    /* 区域入侵：已创建实例在关闭时也要更新配置，清理规则和目标状态 */
    if (m_bIntrusionEnable || m_pIntrusionSubDetector)
    {
        if (!m_pIntrusionSubDetector)
        {
            m_pIntrusionSubDetector = std::make_unique<CIntrusionSubDetector>();
            dlog_info("PMNM_ALGO_DETECT: 创建区域入侵子检测器");
        }
        m_pIntrusionSubDetector->updateConfig(m_bIntrusionEnable);
    }

    /* 非机动车闯入：已创建实例在关闭时也要更新配置，清理规则和目标状态 */
    if (m_bNonMotorVehicleIntrusionEnable || m_pNonMotorVehicleIntrusionSubDetector)
    {
        if (!m_pNonMotorVehicleIntrusionSubDetector)
        {
            m_pNonMotorVehicleIntrusionSubDetector = std::make_unique<CNonMotorVehicleIntrusionSubDetector>();
            dlog_info("PMNM_ALGO_DETECT: 创建非机动车闯入子检测器");
        }
        m_pNonMotorVehicleIntrusionSubDetector->updateConfig(m_bNonMotorVehicleIntrusionEnable);
    }

    /* 行人闯入：已创建实例在关闭时也要更新配置，清理规则和目标状态 */
    if (m_bPedestrianIntrusionEnable || m_pPedestrianIntrusionSubDetector)
    {
        if (!m_pPedestrianIntrusionSubDetector)
        {
            m_pPedestrianIntrusionSubDetector = std::make_unique<CPedestrianIntrusionSubDetector>();
            dlog_info("PMNM_ALGO_DETECT: 创建行人闯入子检测器");
        }
        m_pPedestrianIntrusionSubDetector->updateConfig(m_bPedestrianIntrusionEnable);
    }

    /* 应急车道占用：已创建实例在关闭时也要更新配置，清理规则和目标状态 */
    if (m_bEmergencyLaneEnable || m_pEmergencyLaneSubDetector)
    {
        if (!m_pEmergencyLaneSubDetector)
        {
            m_pEmergencyLaneSubDetector = std::make_unique<CEmergencyLaneSubDetector>();
            dlog_info("PMNM_ALGO_DETECT: 创建应急车道占用子检测器");
        }
        m_pEmergencyLaneSubDetector->updateConfig(m_bEmergencyLaneEnable);
    }

    /* 违停检测：已创建实例在关闭时也要更新配置，清理规则和目标状态 */
    if (m_bParkingEnable || m_pParkingSubDetector)
    {
        if (!m_pParkingSubDetector)
        {
            m_pParkingSubDetector = std::make_unique<CParkingSubDetector>();
            dlog_info("PMNM_ALGO_DETECT: 创建违停检测子检测器");
        }
        m_pParkingSubDetector->updateConfig(m_bParkingEnable);
    }

#if CAP_AI_PEOPLE_STATISTICS
    /* 行人进出统计：已创建实例在关闭时也要更新配置，清理轨迹状态 */
    if (m_bPassageCountEnable || m_pPassageCountSubDetector)
    {
        if (!m_pPassageCountSubDetector)
        {
            m_pPassageCountSubDetector = std::make_unique<CPassageCountSubDetector>();
            dlog_info("PMNM_ALGO_DETECT: 创建行人进出统计子检测器");
        }
        m_pPassageCountSubDetector->updateConfig(m_bPassageCountEnable);
    }
#endif

    /* 行人属性分析：任一开关开启即创建子检测器并通知其自拉配置；
       已创建实例在关闭时也要更新配置，保证事件正常结束 */
    if (m_bPersonAttributeEnable || m_pPersonAttributeSubDetector)
    {
        if (!m_pPersonAttributeSubDetector)
        {
            m_pPersonAttributeSubDetector = std::make_unique<CPersonAttributeSubDetector>();
            dlog_info("PMNM_ALGO_DETECT: 创建行人属性子检测器");
        }
        m_pPersonAttributeSubDetector->updateConfig(m_bPersonAttributeEnable);
    }

    /* 机动车属性+车牌识别：任一开关开启即创建子检测器并通知其自拉配置 */
    if (m_bMotorVehicleAttributeEnable || m_bLicensePlateEnable || m_pVehiclePlateSubDetector)
    {
        if (!m_pVehiclePlateSubDetector)
        {
            m_pVehiclePlateSubDetector = std::make_unique<CVehiclePlateSubDetector>();
            dlog_info("PMNM_ALGO_DETECT: 创建机动车属性+车牌子检测器");
        }
        m_pVehiclePlateSubDetector->updateConfig(m_bMotorVehicleAttributeEnable, m_bLicensePlateEnable);
    }

    /* 非机动车属性分析：任一开关开启即创建子检测器并通知其自拉配置 */
    if (m_bNonMotorVehicleAttributeEnable || m_pNonMotorVehicleSubDetector)
    {
        if (!m_pNonMotorVehicleSubDetector)
        {
            m_pNonMotorVehicleSubDetector = std::make_unique<CNonMotorAttributeSubDetector>();
            dlog_info("PMNM_ALGO_DETECT: 创建非机动车属性子检测器");
        }
        m_pNonMotorVehicleSubDetector->updateConfig(m_bNonMotorVehicleAttributeEnable);
    }

    /* 任一事件启用即拉起算法取流 */
    m_bAlgoEnable.store(stAlgoConfig.nClimbDetection != 0 || stAlgoConfig.nDangerZoneApproach != 0 ||
                        stAlgoConfig.nLongTimeStay != 0 || stAlgoConfig.nDangerZoneStay != 0 ||
                        stAlgoConfig.nKeyAreaAbnormalStay != 0 || stAlgoConfig.nRooftopStay != 0 ||
                        stAlgoConfig.nEnLoiteringDetect != 0 || stAlgoConfig.nEnQueueCrowding != 0 ||
#ifdef CAP_SCENE_SAFE_CAMPUS
                        stAlgoConfig.nCorridorCrowding != 0 ||
#endif
                        stAlgoConfig.nEnSmoking != 0 || stAlgoConfig.nEnSleepOnDuty != 0 ||
                        stAlgoConfig.nEnPhoneUsage != 0 || stAlgoConfig.nEnTrip != 0 ||
                        stAlgoConfig.nEnCrowdGathering != 0 || stAlgoConfig.nEnIntrusion != 0 ||
                        stAlgoConfig.nEnNonMotorVehicleIntrusion != 0 ||
                        stAlgoConfig.nEnPedestrianIntrusion != 0 ||
                        stAlgoConfig.nEnEmergencyLaneOccupancy != 0 ||
                        stAlgoConfig.nEnParkingDetect != 0 ||
                        stAlgoConfig.nEnPedestrianAttribute != 0 ||
                        stAlgoConfig.nEnMotorVehicleAttribute != 0 ||
                        stAlgoConfig.nEnNonMotorVehicleAttribute != 0 ||
                        stAlgoConfig.nPlateNumber != 0
#if CAP_AI_PEOPLE_STATISTICS
                        || stAlgoConfig.nEnPeopleFlowStatistics != 0
#endif
    );
#if CAP_AI_PEOPLE_STATISTICS
    dlog_info("PMNM_ALGO_DETECT: 取流开关[%d] 人数统计开关[%d]",
              static_cast<int>(m_bAlgoEnable.load()), static_cast<int>(m_bPassageCountEnable.load()));
#endif
    dlog_info("PMNM_ALGO_DETECT: 配置更新 攀爬识别[%d] 危险区域靠近[%d] 长时间滞留[%d] 危险区域滞留[%d] 重点区域异常滞留[%d] 天台滞留[%d] 人员徘徊[%d] 排队拥堵[%d] 抽烟[%d] 睡岗[%d] 玩手机[%d] 摔倒[%d] 人员聚集[%d] 区域入侵[%d] 非机动车闯入[%d] 行人闯入[%d] 应急车道占用[%d] 违停检测[%d] 行人属性[%d] 机动车属性[%d] 非机动车属性[%d] 车牌识别[%d]",
              stAlgoConfig.nClimbDetection, stAlgoConfig.nDangerZoneApproach,
              stAlgoConfig.nLongTimeStay, stAlgoConfig.nDangerZoneStay,
              stAlgoConfig.nKeyAreaAbnormalStay, stAlgoConfig.nRooftopStay,
              stAlgoConfig.nEnLoiteringDetect, stAlgoConfig.nEnQueueCrowding,
              stAlgoConfig.nEnSmoking, stAlgoConfig.nEnSleepOnDuty, stAlgoConfig.nEnPhoneUsage, stAlgoConfig.nEnTrip,
              stAlgoConfig.nEnCrowdGathering, stAlgoConfig.nEnIntrusion, stAlgoConfig.nEnNonMotorVehicleIntrusion,
              stAlgoConfig.nEnPedestrianIntrusion, stAlgoConfig.nEnEmergencyLaneOccupancy, stAlgoConfig.nEnParkingDetect,
              stAlgoConfig.nEnPedestrianAttribute, stAlgoConfig.nEnMotorVehicleAttribute,
              stAlgoConfig.nEnNonMotorVehicleAttribute, stAlgoConfig.nPlateNumber);
}

#if CAP_AI_PEOPLE_STATISTICS
void CPMNMAlgoDetect::clear_people_flow_statistics()
{
    if (m_pPassageCountSubDetector)
    {
        m_pPassageCountSubDetector->clearStatistics();
    }
}
#endif

void CPMNMAlgoDetect::setAlgoParamCfg(const Alarm::ClimbDetection_S &stAlgoCfg)
{
    dlog_debug("PMNM_ALGO_DETECT: 设置攀爬识别检测参数 规则数[%zu]", stAlgoCfg.aRule.size());

    m_stClimbCfg = stAlgoCfg;

    /* 攀爬识别：仅人目标，区域内持续触发（停留阈值 0） */
    std::vector<RegionRule_S> vecRules;
    for (size_t i = 0; i < stAlgoCfg.aRule.size(); ++i)
    {
        RegionRule_S stRule;
        if (!makeRegionRule(stAlgoCfg.aRule[i].stRegion, stAlgoCfg.aRule[i].nSensitivity,
                            0, stRule))
        {
            continue;
        }
        vecRules.push_back(stRule);
    }

    m_climbProcessor.setRules(vecRules);
}

void CPMNMAlgoDetect::setAlgoParamCfg(const Alarm::DangerZoneApproach_S &stAlgoCfg)
{
    dlog_debug("PMNM_ALGO_DETECT: 设置危险区域靠近检测参数 规则数[%zu]", stAlgoCfg.aRule.size());

    m_stDangerZoneCfg = stAlgoCfg;

    /* 危险区域靠近：仅人目标，停留达阈值[0,10]秒报警 */
    std::vector<RegionRule_S> vecRules;
    for (size_t i = 0; i < stAlgoCfg.aRule.size(); ++i)
    {
        RegionRule_S stRule;
        if (!makeRegionRule(stAlgoCfg.aRule[i].stRegion, stAlgoCfg.aRule[i].nSensitivity,
                            stAlgoCfg.aRule[i].nTimeThreshold, stRule))
        {
            continue;
        }
        vecRules.push_back(stRule);
    }

    m_dangerZoneProcessor.setRules(vecRules);
}

void CPMNMAlgoDetect::setAlgoParamCfg(const Alarm::LongTimeStayDetection_S &stAlgoCfg)
{
    dlog_debug("PMNM_ALGO_DETECT: 设置长时间滞留参数 规则数[%zu]", stAlgoCfg.aRule.size());

    m_stLongTimeStayCfg = stAlgoCfg;

    /* 长时间滞留：仅人目标，停留达阈值[0,100]秒报警 */
    std::vector<RegionRule_S> vecRules;
    for (size_t i = 0; i < stAlgoCfg.aRule.size(); ++i)
    {
        RegionRule_S stRule;
        if (!makeRegionRule(stAlgoCfg.aRule[i].stRegion, stAlgoCfg.aRule[i].nSensitivity,
                            stAlgoCfg.aRule[i].nTimeThreshold, stRule))
        {
            continue;
        }
        vecRules.push_back(stRule);
    }

    m_longTimeStayProcessor.setRules(vecRules);
}

void CPMNMAlgoDetect::setAlgoParamCfg(const Alarm::LoiteringDetection_S &stAlgoCfg)
{
    dlog_debug("PMNM_ALGO_DETECT: 设置人员徘徊检测参数 规则数[%zu]", stAlgoCfg.aRule.size());

    m_stPersonLoiteringCfg = stAlgoCfg;

    /* 人员徘徊：仅人目标，停留达阈值[0,100]秒报警 */
    std::vector<RegionRule_S> vecRules;
    for (size_t i = 0; i < stAlgoCfg.aRule.size(); ++i)
    {
        RegionRule_S stRule;
        if (!makeRegionRule(stAlgoCfg.aRule[i].stRegion, stAlgoCfg.aRule[i].nSensitivity,
                            stAlgoCfg.aRule[i].nTimeThreshold, stRule))
        {
            continue;
        }
        vecRules.push_back(stRule);
    }

    m_personLoiteringProcessor.setRules(vecRules);
}

void CPMNMAlgoDetect::setAlgoParamCfg(const Alarm::DangerZoneStayDetection_S &stAlgoCfg)
{
    dlog_debug("PMNM_ALGO_DETECT: 设置危险区域滞留参数 规则数[%zu]", stAlgoCfg.aRule.size());

    m_stDangerZoneStayCfg = stAlgoCfg;

    /* 危险区域滞留：仅人目标，停留达阈值[0,100]秒报警 */
    std::vector<RegionRule_S> vecRules;
    for (size_t i = 0; i < stAlgoCfg.aRule.size(); ++i)
    {
        RegionRule_S stRule;
        if (!makeRegionRule(stAlgoCfg.aRule[i].stRegion, stAlgoCfg.aRule[i].nSensitivity,
                            stAlgoCfg.aRule[i].nTimeThreshold, stRule))
        {
            continue;
        }
        vecRules.push_back(stRule);
    }

    m_dangerZoneStayProcessor.setRules(vecRules);
}

void CPMNMAlgoDetect::setAlgoParamCfg(const Alarm::KeyAreaAbnormalStayDetection_S &stAlgoCfg)
{
    dlog_debug("PMNM_ALGO_DETECT: 设置重点区域异常滞留参数 规则数[%zu]", stAlgoCfg.aRule.size());

    m_stKeyAreaAbnormalStayCfg = stAlgoCfg;

    /* 重点区域异常滞留：仅人目标，停留达阈值[0,100]秒报警 */
    std::vector<RegionRule_S> vecRules;
    for (size_t i = 0; i < stAlgoCfg.aRule.size(); ++i)
    {
        RegionRule_S stRule;
        if (!makeRegionRule(stAlgoCfg.aRule[i].stRegion, stAlgoCfg.aRule[i].nSensitivity,
                            stAlgoCfg.aRule[i].nTimeThreshold, stRule))
        {
            continue;
        }
        vecRules.push_back(stRule);
    }

    m_keyAreaAbnormalStayProcessor.setRules(vecRules);
}

void CPMNMAlgoDetect::setAlgoParamCfg(const Alarm::RooftopStayDetection_S &stAlgoCfg)
{
    dlog_debug("PMNM_ALGO_DETECT: 设置天台滞留参数 单区域规则");

    m_stRooftopStayCfg = stAlgoCfg;

    /* 天台滞留：仅人目标，单区域，停留达阈值[0,100]秒报警 */
    std::vector<RegionRule_S> vecRules;
    RegionRule_S stRule;
    if (makeRegionRule(stAlgoCfg.stRule.stRegion, stAlgoCfg.stRule.nSensitivity,
                       stAlgoCfg.stRule.nTimeThreshold, stRule))
    {
        vecRules.push_back(stRule);
    }

    m_rooftopStayProcessor.setRules(vecRules);
}

void CPMNMAlgoDetect::setAlgoParamCfg(const Alarm::QueueCrowdingDetection_S &stAlgoCfg)
{
    dlog_debug("PMNM_ALGO_DETECT: 设置排队拥堵检测参数");

    m_stQueueCrowdingCfg = stAlgoCfg;

    /* 规则 ID 使用原配置数组下标 */
    m_vecQueueCrowdingRules = stAlgoCfg.aRule;

    /* 排队拥堵：复用人员聚集的区域计数处理器，区域内人数达阈值持续1秒触发 */
    std::vector<RegionCountRule_S> vecRules;
    for (size_t nRuleIdx = 0; nRuleIdx < m_vecQueueCrowdingRules.size(); ++nRuleIdx)
    {
        Alarm::Region_S stAiRegion;
        if (!convertRegionToAiFrame(m_vecQueueCrowdingRules[nRuleIdx].stRegion, stAiRegion))
        {
            dlog_warn("PMNM_ALGO_DETECT: 排队拥堵区域[%zu]无效", nRuleIdx);
            continue;
        }

        RegionCountRule_S stRule;
        /* 规则 ID 取配置下标，触发时原样上报给 NVR 区分区域 */
        stRule.nRuleId = static_cast<int>(nRuleIdx);
        stRule.bEnable = true;
        /* 每5个占比单位对应1人，向上取整且至少1人 */
        stRule.nTargetCount = (m_vecQueueCrowdingRules[nRuleIdx].nObjectOccup + 4U) / 5U;
        if (stRule.nTargetCount == 0)
        {
            stRule.nTargetCount = 1;
        }

        size_t nPointNum = std::min(static_cast<size_t>(stAiRegion.nPointNum),
                                    stAiRegion.aPoint.size());
        for (size_t i = 0; i < nPointNum; ++i)
        {
            stRule.vecPolygon.emplace_back(static_cast<int>(stAiRegion.aPoint[i].fX),
                                           static_cast<int>(stAiRegion.aPoint[i].fY));
        }

        if (stRule.vecPolygon.size() >= 3)
        {
            vecRules.push_back(stRule);
            dlog_info("PMNM_ALGO_DETECT: 排队拥堵区域[%zu]有效，人数阈值=%u", nRuleIdx, stRule.nTargetCount);
        }
        else
        {
            dlog_warn("PMNM_ALGO_DETECT: 排队拥堵区域[%zu]点数不足", nRuleIdx);
        }
    }

    m_queueCrowdingProcessor.setRules(vecRules);
}

#ifdef CAP_SCENE_SAFE_CAMPUS
void CPMNMAlgoDetect::setAlgoParamCfg(const Alarm::CorridorCrowdingDetection_S &stAlgoCfg)
{
    dlog_debug("PMNM_ALGO_DETECT: 设置楼道拥挤检测参数");

    m_stCorridorCrowdingCfg = stAlgoCfg;

    /* 楼道拥挤与排队拥堵同源，规则 ID 使用原配置数组下标 */
    m_vecCorridorCrowdingRules = stAlgoCfg.aRule;

    /* 区域内人数达阈值持续 1 秒触发 */
    std::vector<RegionCountRule_S> vecRules;
    for (size_t nRuleIdx = 0; nRuleIdx < m_vecCorridorCrowdingRules.size(); ++nRuleIdx)
    {
        Alarm::Region_S stAiRegion;
        if (!convertRegionToAiFrame(m_vecCorridorCrowdingRules[nRuleIdx].stRegion, stAiRegion))
        {
            dlog_warn("PMNM_ALGO_DETECT: 楼道拥挤区域[%zu]无效", nRuleIdx);
            continue;
        }

        RegionCountRule_S stRule;
        stRule.nRuleId = static_cast<int>(nRuleIdx);
        stRule.bEnable = true;
        /* 每个占用比例单位对应 5 人，向上取整且至少 1 人 */
        stRule.nTargetCount = (m_vecCorridorCrowdingRules[nRuleIdx].nObjectOccup + 4U) / 5U;
        if (stRule.nTargetCount == 0)
        {
            stRule.nTargetCount = 1;
        }

        size_t nPointNum = std::min(static_cast<size_t>(stAiRegion.nPointNum),
                                    stAiRegion.aPoint.size());
        for (size_t i = 0; i < nPointNum; ++i)
        {
            stRule.vecPolygon.emplace_back(static_cast<int>(stAiRegion.aPoint[i].fX),
                                           static_cast<int>(stAiRegion.aPoint[i].fY));
        }

        if (stRule.vecPolygon.size() >= 3)
        {
            vecRules.push_back(stRule);
            dlog_info("PMNM_ALGO_DETECT: 楼道拥挤区域[%zu]有效，人数阈值=%u", nRuleIdx, stRule.nTargetCount);
        }
        else
        {
            dlog_warn("PMNM_ALGO_DETECT: 楼道拥挤区域[%zu]点数不足", nRuleIdx);
        }
    }

    m_corridorCrowdingProcessor.setRules(vecRules);
}
#endif

bool CPMNMAlgoDetect::init()
{
    /* 重复 init 先释放旧组件，保证可重试 */
    if (m_pDetectComponent != nullptr)
    {
        unInit();
    }

    m_pDetectComponent = new CPMNMDetect(PMNM_DETECT_MODEL_CONFIG_PATH);
    if (m_pDetectComponent == nullptr || !m_pDetectComponent->init())
    {
        dlog_error("PMNM_ALGO_DETECT: 纯检测组件初始化失败 [%s]", PMNM_DETECT_MODEL_CONFIG_PATH);
        unInit();
        return false;
    }

    dlog_info("PMNM_ALGO_DETECT: 纯检测组件初始化成功 [%s]", PMNM_DETECT_MODEL_CONFIG_PATH);

    if (!m_oTracker.init(makeTrackerConfig()))
    {
        dlog_error("PMNM_ALGO_DETECT: 跟踪器初始化失败");
    }
    m_climbProcessor.reset();
    m_dangerZoneProcessor.reset();
    m_longTimeStayProcessor.reset();
    m_dangerZoneStayProcessor.reset();
    m_keyAreaAbnormalStayProcessor.reset();
    m_rooftopStayProcessor.reset();
    m_personLoiteringProcessor.reset();
    m_queueCrowdingProcessor.reset();
#ifdef CAP_SCENE_SAFE_CAMPUS
    m_corridorCrowdingProcessor.reset();
#endif
    m_climbAlarmStateMachine.reset();
    m_dangerZoneAlarmStateMachine.reset();
    m_longTimeStayAlarmStateMachine.reset();
    m_dangerZoneStayAlarmStateMachine.reset();
    m_keyAreaAbnormalStayAlarmStateMachine.reset();
    m_rooftopStayAlarmStateMachine.reset();
    m_personLoiteringAlarmStateMachine.reset();
    m_queueCrowdingAlarmStateMachine.reset();
#ifdef CAP_SCENE_SAFE_CAMPUS
    m_corridorCrowdingAlarmStateMachine.reset();
#endif

    return true;
}

bool CPMNMAlgoDetect::unInit()
{
    if (m_pDetectComponent != nullptr)
    {
        m_pDetectComponent->unInit();
        delete m_pDetectComponent;
        m_pDetectComponent = nullptr;
    }
    m_oTracker.uninit();
    return true;
}

void CPMNMAlgoDetect::run()
{
    MediaData_S stMediaData;

    while (m_bRunning.load())
    {
        /* lazy init：组件为空则初始化，失败延迟 1s 重试 */
        if (m_pDetectComponent == nullptr)
        {
            if (!init())
            {
                dlog_error("PMNM_ALGO_DETECT: 等待模型初始化");
                std::unique_lock<std::mutex> lock(m_mutex);
                m_condition.wait_for(lock, std::chrono::seconds(1), [this] {
                    return !m_bRunning.load();
                });
            }
            continue;
        }

        /* 阻塞获取 */
        m_dateQueue.pop(stMediaData, -1);
        if (stMediaData.nSize == 0)
        {
            /* 数据为空（含析构时的唤醒数据） */
            continue;
        }

        /* 帧时间戳（steady_clock ms，单调，判定计时用） */
        int64_t nFrameTsMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();

        /* NV12 转 RGB */
        cv::Mat nv12Mat(
            stMediaData.stMediaParam.nVideoHeight * 3 / 2,
            stMediaData.stMediaParam.nVideoWidth,
            CV_8UC1,
            stMediaData.pData.get()
        );
        cv::Mat rgbMat;
        cv::cvtColor(nv12Mat, rgbMat, cv::COLOR_YUV2RGB_NV12);

        /* 检测（组件内部完成 letterbox + rknn 推理 + 坐标还原，阈值回落 json 默认值） */
        CPMNMDetect::InData_S stInData;
        stInData.inMat = rgbMat;
        std::vector<DetectedTarget_S> vecResults;
        if (m_pDetectComponent->process(stInData, vecResults) != 0)
        {
            continue;
        }

        /* 跟踪：检测输出直传，外层下标即类别 */
        std::vector<std::vector<TrackedTarget_S>> vecTracked = m_oTracker.update(vecResults);
        if (vecTracked.size() < static_cast<size_t>(PMNM_TRACK_CLASS_COUNT))
        {
            /* 跟踪器未就绪，外层下标不保证，跳过本帧 */
            continue;
        }

#if CAP_AI_PEOPLE_STATISTICS
        /* 人数统计诊断：区分模型是否检测到人、跟踪器是否给出轨迹 */
        if (m_bPassageCountEnable)
        {
            const bool bVerbose = (access("/printPassageCount", F_OK) == 0);
            if (bVerbose || m_llLastPassageDiagMs == 0 || nFrameTsMs - m_llLastPassageDiagMs >= 5000)
            {
                m_llLastPassageDiagMs = nFrameTsMs;
                size_t nPersonDet = 0;
                for (const auto &stDet : vecResults)
                {
                    if (stDet.nLabel == PMNM_CLASS_PERSON)
                    {
                        ++nPersonDet;
                    }
                }
                dlog_info("PMNM_ALGO_DETECT: 人数统计诊断 检测人[%zu] 跟踪人[%zu]",
                          nPersonDet, vecTracked[PMNM_CLASS_PERSON].size());
            }
        }

        /* 行人进出统计：复用本帧人框跟踪结果做跨线计数 */
        if (m_bPassageCountEnable && m_pPassageCountSubDetector)
        {
            m_pPassageCountSubDetector->process(rgbMat, vecTracked, stMediaData.stMediaParam.nChannel);
        }
#endif

        processRegionStayEvent(m_stClimbCfg.bEnable, Event::Type::CLIMB_DETECTION,
                               m_climbProcessor, m_climbAlarmStateMachine,
                               nFrameTsMs, vecTracked[PMNM_CLASS_PERSON], rgbMat);
        processRegionStayEvent(m_stDangerZoneCfg.bEnable, Event::Type::DANGER_ZONE_APPROACH,
                               m_dangerZoneProcessor, m_dangerZoneAlarmStateMachine,
                               nFrameTsMs, vecTracked[PMNM_CLASS_PERSON], rgbMat);
        processRegionStayEvent(m_stLongTimeStayCfg.bEnable, Event::Type::LONG_TIME_STAY,
                               m_longTimeStayProcessor, m_longTimeStayAlarmStateMachine,
                               nFrameTsMs, vecTracked[PMNM_CLASS_PERSON], rgbMat);
        processRegionStayEvent(m_stDangerZoneStayCfg.bEnable, Event::Type::DANGER_ZONE_STAY,
                               m_dangerZoneStayProcessor, m_dangerZoneStayAlarmStateMachine,
                               nFrameTsMs, vecTracked[PMNM_CLASS_PERSON], rgbMat);
        processRegionStayEvent(m_stKeyAreaAbnormalStayCfg.bEnable, Event::Type::KEY_AREA_ABNORMAL_STAY,
                               m_keyAreaAbnormalStayProcessor, m_keyAreaAbnormalStayAlarmStateMachine,
                               nFrameTsMs, vecTracked[PMNM_CLASS_PERSON], rgbMat);
        processRegionStayEvent(m_stRooftopStayCfg.bEnable, Event::Type::ROOFTOP_STAY,
                               m_rooftopStayProcessor, m_rooftopStayAlarmStateMachine,
                               nFrameTsMs, vecTracked[PMNM_CLASS_PERSON], rgbMat);
        processRegionStayEvent(m_stPersonLoiteringCfg.bEnable, Event::Type::LOITERING_DETECT,
                               m_personLoiteringProcessor, m_personLoiteringAlarmStateMachine,
                               nFrameTsMs, vecTracked[PMNM_CLASS_PERSON], rgbMat);
        processQueueCrowding(nFrameTsMs, vecTracked[PMNM_CLASS_PERSON], rgbMat);
#ifdef CAP_SCENE_SAFE_CAMPUS
        processCorridorCrowding(nFrameTsMs, vecTracked[PMNM_CLASS_PERSON], rgbMat);
#endif

        /* Group4 行为检测（抽烟/玩手机/摔倒）：子检测器内部判定并直接上报 */
        if (m_bGroup4Enable && m_pGroup4SubDetector)
        {
            m_pGroup4SubDetector->process(rgbMat, vecTracked[PMNM_CLASS_PERSON]);
        }

        /* 人员聚集检测：子检测器内部使用 Group2 模型判定并直接上报 */
        if (m_bCrowdGatheringEnable && m_pCrowdGatheringSubDetector)
        {
            m_pCrowdGatheringSubDetector->process(rgbMat, vecTracked[PMNM_CLASS_PERSON], rgbMat, stMediaData.stMediaParam.nChannel);
        }

        /* 区域入侵：实例存在即调用，关闭后也能向报警状态机输入未触发状态 */
        if (m_pIntrusionSubDetector)
        {
            m_pIntrusionSubDetector->process(rgbMat, vecTracked, stMediaData.stMediaParam.nChannel);
        }

        /* 非机动车闯入：实例存在即调用，关闭后也能向报警状态机输入未触发状态 */
        if (m_pNonMotorVehicleIntrusionSubDetector)
        {
            m_pNonMotorVehicleIntrusionSubDetector->process(rgbMat, vecTracked, stMediaData.stMediaParam.nChannel);
        }

        /* 行人闯入：实例存在即调用，关闭后也能向报警状态机输入未触发状态 */
        if (m_pPedestrianIntrusionSubDetector)
        {
            m_pPedestrianIntrusionSubDetector->process(rgbMat, vecTracked, stMediaData.stMediaParam.nChannel);
        }

        /* 应急车道占用：实例存在即调用，关闭后也能向报警状态机输入未触发状态 */
        if (m_pEmergencyLaneSubDetector)
        {
            m_pEmergencyLaneSubDetector->process(rgbMat, vecTracked, stMediaData.stMediaParam.nChannel);
        }

        /* 违停检测：实例存在即调用，关闭后也能向报警状态机输入未触发状态 */
        if (m_pParkingSubDetector)
        {
            m_pParkingSubDetector->process(rgbMat, vecTracked, stMediaData.stMediaParam.nChannel);
        }

        /* 行人属性分析：实例存在即调用，关闭后也能向报警状态机输入未触发状态 */
        if (m_pPersonAttributeSubDetector)
        {
            m_pPersonAttributeSubDetector->process(rgbMat, vecTracked[PMNM_CLASS_PERSON], stMediaData.stMediaParam.nChannel);
        }

        /* 机动车属性+车牌识别：实例存在即调用 */
        if (m_pVehiclePlateSubDetector)
        {
            m_pVehiclePlateSubDetector->process(rgbMat, vecTracked[PMNM_CLASS_MOTOR_VEHICLE], stMediaData.stMediaParam.nChannel);
        }

        /* 非机动车属性分析：实例存在即调用 */
        if (m_pNonMotorVehicleSubDetector)
        {
            m_pNonMotorVehicleSubDetector->process(rgbMat, vecTracked[PMNM_CLASS_NON_MOTOR_VEHICLE], stMediaData.stMediaParam.nChannel);
        }
        // dlog_debug("PMNM_ALGO_DETECT: 检测到目标[%zu]个", vecResults.size());
    }
}

void CPMNMAlgoDetect::processRegionStayEvent(
    bool bEnable, Event::Type enType,
    CRegionStayProcessor &processor,
    CAlarmStateMachine &stateMachine,
    const int64_t nFrameTsMs,
    const std::vector<TrackedTarget_S> &vecTrackedTarget,
    const cv::Mat &rgbMat)
{
    /* 事件未开启不参与判定 */
    if (!bEnable)
    {
        return;
    }

    std::vector<RegionStayTrigger_S> vecTriggers;
    processor.process(nFrameTsMs, vecTrackedTarget, vecTriggers);

#ifdef ENABLE_TVSDK_SRC
    /* 组装触发上下文，状态机驱动事件开始/结束上报 */
    EventTriggerContext_S stContext;
    stContext.enEventType = enType;
    stContext.nChnId = 0;
    stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    if (!vecTriggers.empty())
    {
        const RegionStayTrigger_S &stTrigger = vecTriggers.front();
        stContext.nTargetId = stTrigger.nTrackId;
        stContext.nObjectType = OBJECT_TYPE_PEOPLE;
        stContext.fConfidence = stTrigger.fConfidence;
        stContext.nLeft   = static_cast<int>(stTrigger.fX1);
        stContext.nTop    = static_cast<int>(stTrigger.fY1);
        stContext.nRight  = static_cast<int>(stTrigger.fX2);
        stContext.nBottom = static_cast<int>(stTrigger.fY2);

        /* 大图整帧编码 小图按目标框裁剪 裁剪异常仅缺小图不影响上报 */
        if (!rgbMat.empty())
        {
            encode_mat_to_tvsdk_image(rgbMat, stContext.stPanoramaImage, JPEG_QUALITY_PANORAMA);

            const int nX1 = std::max(0, stContext.nLeft);
            const int nY1 = std::max(0, stContext.nTop);
            const int nX2 = std::min(rgbMat.cols, stContext.nRight);
            const int nY2 = std::min(rgbMat.rows, stContext.nBottom);
            if (nX2 > nX1 && nY2 > nY1)
            {
                cv::Mat targetMat = rgbMat(cv::Rect(nX1, nY1, nX2 - nX1, nY2 - nY1)).clone();
                encode_mat_to_tvsdk_image(targetMat, stContext.stTargetImage, JPEG_QUALITY_TARGET);
            }
        }
    }
    stateMachine.handleAlarmState(!vecTriggers.empty(), stContext);
#else
    (void)rgbMat;
    stateMachine.handleAlarmState(!vecTriggers.empty(), enType);
#endif
}

void CPMNMAlgoDetect::processQueueCrowding(const int64_t nFrameTsMs, const std::vector<TrackedTarget_S> &vecTrackedTarget,
                                            const cv::Mat &rgbMat)
{
    /* 事件未开启不参与判定 */
    if (!m_stQueueCrowdingCfg.bEnable)
    {
        return;
    }

    std::vector<RegionCountTrigger_S> vecTriggers;
    m_queueCrowdingProcessor.process(nFrameTsMs, vecTrackedTarget, vecTriggers);

#ifdef ENABLE_TVSDK_SRC
    /* 组装触发上下文，状态机驱动事件开始/结束上报 */
    EventTriggerContext_S stContext;
    stContext.enEventType = Event::Type::QUEUE_CROWDING;
    stContext.nChnId = 0;
    stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    if (!vecTriggers.empty())
    {
        stContext.nObjectType = OBJECT_TYPE_PEOPLE;

        /* 多区域可同时触发，逐个区域上报人数与几何 */
        std::shared_ptr<EventTvSdkPayload_S> pPayload = std::make_shared<EventTvSdkPayload_S>();
        pPayload->enType = EventTvSdkPayloadType_E::REGION_TRIGGER;
        for (const auto &stTrigger : vecTriggers)
        {
            EventTvSdkRegionItem_S stRegionItem;
            stRegionItem.nRuleId = stTrigger.nRuleId;
            stRegionItem.nPeopleCount = stTrigger.nTargetCount;

            /* 区域几何取配置的原始取值，NVR 可直接用配置坐标绘制覆盖层 */
            if (stTrigger.nRuleId >= 0 &&
                static_cast<size_t>(stTrigger.nRuleId) < m_vecQueueCrowdingRules.size())
            {
                const Alarm::Region_S &stRegionCfg = m_vecQueueCrowdingRules[stTrigger.nRuleId].stRegion;
                size_t nPointNum = std::min(static_cast<size_t>(stRegionCfg.nPointNum),
                                            stRegionCfg.aPoint.size());
                for (size_t nPointIdx = 0; nPointIdx < nPointNum; ++nPointIdx)
                {
                    EventTvSdkRegionPoint_S stPoint;
                    stPoint.fX = stRegionCfg.aPoint[nPointIdx].fX;
                    stPoint.fY = stRegionCfg.aPoint[nPointIdx].fY;
                    stRegionItem.vecPoints.push_back(stPoint);
                }
            }

            pPayload->stRegionTrigger.vecRegions.push_back(stRegionItem);
            dlog_info("PMNM_ALGO_DETECT: 排队拥堵 区域[%d] 人数 %u >= 阈值 %u，持续%.1fs，触发报警",
                      stTrigger.nRuleId, stTrigger.nTargetCount, stTrigger.nThreshold,
                      stTrigger.nDurationMs / 1000.0);
        }
        stContext.pTvSdkPayload = pPayload;

        /* 统计类事件无单目标框 仅带整帧大图 */
        if (!rgbMat.empty())
        {
            encode_mat_to_tvsdk_image(rgbMat, stContext.stPanoramaImage, JPEG_QUALITY_PANORAMA);
        }
    }

    m_queueCrowdingAlarmStateMachine.handleAlarmState(!vecTriggers.empty(), stContext);
#else
    (void)rgbMat;
    m_queueCrowdingAlarmStateMachine.handleAlarmState(!vecTriggers.empty(), Event::Type::QUEUE_CROWDING);
#endif
}

#ifdef CAP_SCENE_SAFE_CAMPUS
void CPMNMAlgoDetect::processCorridorCrowding(const int64_t nFrameTsMs, const std::vector<TrackedTarget_S> &vecTrackedTarget,
                                              const cv::Mat &rgbMat)
{
    if (!m_stCorridorCrowdingCfg.bEnable)
    {
        return;
    }

    std::vector<RegionCountTrigger_S> vecTriggers;
    m_corridorCrowdingProcessor.process(nFrameTsMs, vecTrackedTarget, vecTriggers);

#ifdef ENABLE_TVSDK_SRC
    EventTriggerContext_S stContext;
    stContext.enEventType = Event::Type::CORRIDOR_CROWDING;
    stContext.nChnId = 0;
    stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    if (!vecTriggers.empty())
    {
        stContext.nObjectType = OBJECT_TYPE_PEOPLE;

        std::shared_ptr<EventTvSdkPayload_S> pPayload = std::make_shared<EventTvSdkPayload_S>();
        pPayload->enType = EventTvSdkPayloadType_E::REGION_TRIGGER;
        for (const auto &stTrigger : vecTriggers)
        {
            EventTvSdkRegionItem_S stRegionItem;
            stRegionItem.nRuleId = stTrigger.nRuleId;
            stRegionItem.nPeopleCount = stTrigger.nTargetCount;

            /* NVR 侧使用 1920x1080 原始区域绘制覆盖层 */
            if (stTrigger.nRuleId >= 0 &&
                static_cast<size_t>(stTrigger.nRuleId) < m_vecCorridorCrowdingRules.size())
            {
                const Alarm::Region_S &stRegionCfg = m_vecCorridorCrowdingRules[stTrigger.nRuleId].stRegion;
                size_t nPointNum = std::min(static_cast<size_t>(stRegionCfg.nPointNum),
                                            stRegionCfg.aPoint.size());
                for (size_t nPointIdx = 0; nPointIdx < nPointNum; ++nPointIdx)
                {
                    EventTvSdkRegionPoint_S stPoint;
                    stPoint.fX = stRegionCfg.aPoint[nPointIdx].fX;
                    stPoint.fY = stRegionCfg.aPoint[nPointIdx].fY;
                    stRegionItem.vecPoints.push_back(stPoint);
                }
            }

            pPayload->stRegionTrigger.vecRegions.push_back(stRegionItem);
            dlog_info("PMNM_ALGO_DETECT: 楼道拥挤 区域[%d] 人数 %u >= 阈值 %u，持续%.1fs，触发报警",
                      stTrigger.nRuleId, stTrigger.nTargetCount, stTrigger.nThreshold,
                      stTrigger.nDurationMs / 1000.0);
        }
        stContext.pTvSdkPayload = pPayload;

        if (!rgbMat.empty())
        {
            encode_mat_to_tvsdk_image(rgbMat, stContext.stPanoramaImage, JPEG_QUALITY_PANORAMA);
        }
    }

    m_corridorCrowdingAlarmStateMachine.handleAlarmState(!vecTriggers.empty(), stContext);
#else
    (void)rgbMat;
    m_corridorCrowdingAlarmStateMachine.handleAlarmState(!vecTriggers.empty(), Event::Type::CORRIDOR_CROWDING);
#endif
}
#endif
