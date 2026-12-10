/*
 * @Author: lianghy lianghy@kfb.cn
 * @Date: 2026-01-09 10:47:39
 * @LastEditors: leiyy leiyy@kfb.cn
 * @LastEditTime: 2026-08-14 15:16:02
 * @FilePath: /1126/rv1126b_ipc/main_app/ai_app/detect_mode/group2_group4_detect/group2_group4_detect.hpp
 * @Description: 模型组合2/4事件相关（人车非属性/车牌已迁移至 pmnm_algo_detect 子处理器）
 */
#include "group2_group4_detect.hpp"
#include "algorithm_define.hpp"
#include "common_process.h"
#include "StatisticsTimer.hpp"
#include "alarm_define.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

/* 数据队列 */
#define QUEUE_MAX              (2)
// 检测帧数阈值


namespace {
#ifdef ENABLE_TVSDK_SRC
/**
 * @brief   : 检测类别 ID 映射为目标类型
 * @param    {int} nClassId 0:人 1:机动车 其余:非机动车
 * @return   {int} OBJECT_TYPE_* 目标类型常量
 */
static int class_id_to_object_type(int nClassId)
{
    switch (nClassId)
    {
    case 0:
        return OBJECT_TYPE_PEOPLE;
    case 1:
        return OBJECT_TYPE_MOTOR_VEHICLE;
    default:
        return OBJECT_TYPE_NON_MOTOR_VEHICLE;
    }
}
#endif

#if CAP_EXHIBITION_OSD_PANEL
/**
 * @brief   : 展会面板单个人员事件统计结果
 * @return   {struct} 单个人员的玩手机/抽烟命中结果
 */
struct Group4PersonPanel_S
{
    /* 当前命中事件的父级人员框。 */
    Common::RectInfo_S stPersonRect;
    /* 当前人员命中的最高事件置信度。 */
    float fConfidence = 0.0f;
};

/**
 * @brief   : 将 Group2 的人员检测结果转换为普通矩形框
 * @param    {const Group2Detect_NS::Result_S &} stResult：Group2 人员结果
 * @return   {Common::RectInfo_S} 转换后的矩形框
 */
Common::RectInfo_S to_person_rect(const Group2Detect_NS::Result_S &stResult)
{
    /* 转换后的矩形框结果。 */
    Common::RectInfo_S stRectInfo;
    stRectInfo.nX1 = static_cast<int>(stResult.fX1);
    stRectInfo.nY1 = static_cast<int>(stResult.fY1);
    stRectInfo.nX2 = static_cast<int>(stResult.fX2);
    stRectInfo.nY2 = static_cast<int>(stResult.fY2);
    return stRectInfo;
}

/**
 * @brief   : 判断矩形框是否有效
 * @param    {const Common::RectInfo_S &} stRectInfo：待判断矩形框
 * @return   {bool} true：有效 false：无效
 */
bool is_valid_rect(const Common::RectInfo_S &stRectInfo)
{
    return stRectInfo.nX1 < stRectInfo.nX2 && stRectInfo.nY1 < stRectInfo.nY2;
}

/**
 * @brief   : 合并两个矩形框，生成能覆盖二者的外接矩形
 * @param    {const Common::RectInfo_S &} stLeft：左侧矩形
 * @param    {const Common::RectInfo_S &} stRight：右侧矩形
 * @return   {Common::RectInfo_S} 合并后的外接矩形
 */
Common::RectInfo_S merge_rect(const Common::RectInfo_S &stLeft, const Common::RectInfo_S &stRight)
{
    if (!is_valid_rect(stLeft))
    {
        return stRight;
    }
    if (!is_valid_rect(stRight))
    {
        return stLeft;
    }

    Common::RectInfo_S stMergedRect;
    stMergedRect.nX1 = std::min(stLeft.nX1, stRight.nX1);
    stMergedRect.nY1 = std::min(stLeft.nY1, stRight.nY1);
    stMergedRect.nX2 = std::max(stLeft.nX2, stRight.nX2);
    stMergedRect.nY2 = std::max(stLeft.nY2, stRight.nY2);
    return stMergedRect;
}

/**
 * @brief   : 构造玩手机/抽烟事件的展会面板条目
 * @param    {Event::Type_E} enEventType：当前事件类型
 * @param    {const std::vector<Group4PersonPanel_S> &} vecMatches：当前事件命中的人员列表
 * @param    {bool} bAlarm：当前事件是否处于报警态
 * @return   {OsdPanel::PanelItem_S} 构造后的面板条目
 */
OsdPanel::PanelItem_S build_group4_count_panel_item(Event::Type_E                           enEventType,
                                                    const std::vector<Group4PersonPanel_S> &vecMatches,
                                                    bool                                    bAlarm)
{
    (void)enEventType;
    OsdPanel::PanelItem_S stItem;
    if (vecMatches.empty())
    {
        return stItem;
    }

    /* 当前条目需要展示的聚合矩形框。 */
    Common::RectInfo_S stMergedRect;
    /* 当前命中人员中的最高置信度。 */
    float fMaxConfidence = 0.0f;
    for (const auto &stMatch : vecMatches)
    {
        stMergedRect   = merge_rect(stMergedRect, stMatch.stPersonRect);
        fMaxConfidence = std::max(fMaxConfidence, stMatch.fConfidence);
    }

    stItem.clear();
    /* 抽烟/玩手机配置本身没有独立区域规则，因此不显示区域标题。 */
    stItem.strTitle.clear();
    stItem.bAlarm    = bAlarm;
    stItem.bHasRect  = is_valid_rect(stMergedRect);
    stItem.stRect    = stMergedRect;
    stItem.nSortKey  = 1;
    stItem.nPriority = build_exhibition_panel_priority(bAlarm, fMaxConfidence);
    stItem.vecFields = {{"人数", std::to_string(static_cast<int>(vecMatches.size()))}};
    return stItem;
}

/**
 * @brief   : 在玩手机与抽烟两个候选面板中选出当前需要展示的一帧
 * @param    {const OsdPanel::PanelFrame_S &} stPhonePanelFrame：玩手机面板
 * @param    {bool} bPhoneAlarm：玩手机是否报警
 * @param    {int} nPhoneCount：玩手机人数
 * @param    {const OsdPanel::PanelFrame_S &} stSmokingPanelFrame：抽烟面板
 * @param    {bool} bSmokingAlarm：抽烟是否报警
 * @param    {int} nSmokingCount：抽烟人数
 * @return   {const OsdPanel::PanelFrame_S *} 需要发送的面板帧指针
 * @note    : 报警态优先，其次人数更多，再次默认玩手机优先
 */
const OsdPanel::PanelFrame_S *select_group4_panel_frame(const OsdPanel::PanelFrame_S &stPhonePanelFrame,
                                                        bool                          bPhoneAlarm,
                                                        int                           nPhoneCount,
                                                        const OsdPanel::PanelFrame_S &stSmokingPanelFrame,
                                                        bool                          bSmokingAlarm,
                                                        int                           nSmokingCount)
{
    /* 玩手机候选面板是否有可展示内容。 */
    const bool bHasPhonePanel = !stPhonePanelFrame.empty();
    /* 抽烟候选面板是否有可展示内容。 */
    const bool bHasSmokingPanel = !stSmokingPanelFrame.empty();
    if (!bHasPhonePanel && !bHasSmokingPanel)
    {
        return nullptr;
    }
    if (!bHasPhonePanel)
    {
        return &stSmokingPanelFrame;
    }
    if (!bHasSmokingPanel)
    {
        return &stPhonePanelFrame;
    }
    if (bPhoneAlarm != bSmokingAlarm)
    {
        return bPhoneAlarm ? &stPhonePanelFrame : &stSmokingPanelFrame;
    }
    if (nPhoneCount != nSmokingCount)
    {
        return nPhoneCount > nSmokingCount ? &stPhonePanelFrame : &stSmokingPanelFrame;
    }
    return &stPhonePanelFrame;
}
#endif
}  // namespace

CGroup2_Group4Detect::CGroup2_Group4Detect()
    : m_dateQueue(QUEUE_MAX)
{
    m_bRunning.store(true);
    m_thread = std::thread(&CGroup2_Group4Detect::run, this);
}

CGroup2_Group4Detect::~CGroup2_Group4Detect()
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
    unInitGroup2();
    unInitGroup4();
}

static void printArea(const std::vector<::Event::Point_S> &area)
{
    // 打印区域包含的点数量
    std::cout << "当前区域包含 " << area.size() << " 个点：" << std::endl;

    // 遍历区域内的每个点
    for (size_t pointIdx = 0; pointIdx < area.size(); ++pointIdx)
    {
        const ::Event::Point_S &point = area[pointIdx];  // 获取当前点（注意命名空间::Event::）
        // 打印点的索引和坐标（nX 为x坐标，nY 为y坐标）
        std::cout << "  点 " << pointIdx << "：(nX=" << point.nX << ", nY=" << point.nY << ")" << std::endl;
    }
    std::cout << "-------------------------" << std::endl;
}

void CGroup2_Group4Detect::recvMediaData(MediaData_S stMediaData)
{
    if (!m_stAlgoCrossCfg.bEnable && !m_stAlgoIntruCfg.bEnable && !m_stAlgoEntryCfg.bEnable && !m_stAlgoExitCfg.bEnable && !m_stAlgoEmergencyLaneOccupancyCfg.bEnable && !m_stPersonFallDownCfg.bEnable &&
        !m_stAlgoNonMotorVehicleIntrusionCfg.bEnable && !m_stAlgoElectricScooterCfg.bEnable && !m_stDrivingAgainstTrafficDetectionCfg.bEnable && !m_stAlgoIllegalLaneChangeDetectionCfg.bEnable &&
        !m_stAlgoCongestionDetectionCfg.bEnable && !m_stAlgoParkingDetectionCfg.bEnable && !m_stFenceClimbingCfg.bEnable && !m_stLeavePostCfg.bEnable &&
        !m_stPedestrianIntrusionCfg.bEnable && !m_stCrowdGatheringDetCfg.bEnable && !m_stAlgoSmokingCfg.bEnable && !m_stAlgoSleepOnDutyCfg.bEnable && !m_stPhoneUsageCfg.bEnable && !m_stAlgoTripCfg.bEnable)
    {
        dlog_debug("ai_app: 机动车、行人、非机动车/模型组合4检测模型-开关未启用");
        return;
    }

    m_nChannelId = stMediaData.stMediaParam.nChannel;

    if (m_RecvManager.handleEvent(stMediaData.stMediaParam.nChannel))
    {
        if (m_dateQueue.size() >= QUEUE_MAX)
        {
            //dlog_error("ai_app: 机动车、行人、非机动车/模型组合4/车牌检测模型-数据队列满了");
        }
        m_dateQueue.pushOrReplace(stMediaData);
    }
}

void CGroup2_Group4Detect::setAlgoEnCfg(const Event::AlgorithmConfig &stAlgoConfig)
{
    m_stAlgoCrossCfg.bEnable = stAlgoConfig.nEnLineCrossing;
    m_stAlgoIntruCfg.bEnable = false;
    m_stAlgoEntryCfg.bEnable = stAlgoConfig.nEnEnterRegion;
    m_stAlgoExitCfg.bEnable  = stAlgoConfig.nEnLeaveRegion;

    m_stFenceClimbingCfg.bEnable       = stAlgoConfig.nEnFenceClimbing;
    m_stLeavePostCfg.bEnable           = stAlgoConfig.nEnLeavePost;
    m_stPedestrianIntrusionCfg.bEnable = false;
    m_stCrowdGatheringDetCfg.bEnable   = false;
    m_stPersonFallDownCfg.bEnable      = stAlgoConfig.nEnPersonFallDown;

    m_stAlgoEmergencyLaneOccupancyCfg.bEnable     = false;
    m_stAlgoNonMotorVehicleIntrusionCfg.bEnable   = stAlgoConfig.nEnNonMotorVehicleIntrusion;
    m_stAlgoElectricScooterCfg.bEnable            = stAlgoConfig.nEnElectricVehicleInElevator;
    m_stDrivingAgainstTrafficDetectionCfg.bEnable = stAlgoConfig.nEnReverseDirection;
    m_stAlgoCongestionDetectionCfg.bEnable        = stAlgoConfig.nEnCongestion;
    m_stAlgoParkingDetectionCfg.bEnable           = false;
    m_stAlgoIllegalLaneChangeDetectionCfg.bEnable = stAlgoConfig.nEnIllegalLaneChange;

    m_stAlgoSmokingCfg.bEnable     = false;
    m_stAlgoSleepOnDutyCfg.bEnable = false;
    m_stPhoneUsageCfg.bEnable      = false;
    m_stAlgoTripCfg.bEnable        = false;

    /* 人车非属性/车牌识别已迁移至 pmnm_algo_detect 子处理器，此处不再接入 */

    if (m_stAlgoCrossCfg.bEnable)
    {
        Alarm::BoundaryDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }
    if (m_stAlgoIntruCfg.bEnable)
    {
        Alarm::FieldDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }
    if (m_stAlgoEntryCfg.bEnable)
    {
        Alarm::EntranceDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }
    if (m_stAlgoExitCfg.bEnable)
    {
        Alarm::ExitingDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (m_stFenceClimbingCfg.bEnable)
    {
        Alarm::FenceClimbingDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }
    if (m_stLeavePostCfg.bEnable)
    {
        Alarm::LeavePostDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }
    if (m_stPedestrianIntrusionCfg.bEnable)
    {
        Alarm::PedestrianIntrusionDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
        if (m_pGroup2Handle)
        {
            m_pGroup2Handle->resetPedestrianIntrusionStatus();
        }
    }
    if (m_stCrowdGatheringDetCfg.bEnable)
    {
        Alarm::CrowdGathering_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }
    if (m_stPersonFallDownCfg.bEnable)
    {
        Alarm::PersonFallDownDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (m_stAlgoEmergencyLaneOccupancyCfg.bEnable)
    {
        Alarm::EmergencyLaneOccupancyDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (m_stAlgoNonMotorVehicleIntrusionCfg.bEnable)
    {
        Alarm::NonMotorVehicleIntrusionDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
        if (m_pGroup2Handle)
        {
            m_pGroup2Handle->resetNonMotorVehicleIntrusionStatus();
        }
    }

    if (m_stAlgoElectricScooterCfg.bEnable)
    {
        Alarm::ElectricScooterDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (m_stDrivingAgainstTrafficDetectionCfg.bEnable)
    {
        Alarm::DrivingAgainstTrafficDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo, Event::Type::REVERSE_DIRECTION);
    }

    if (m_stAlgoCongestionDetectionCfg.bEnable)
    {
        Alarm::CongestionDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo, Event::Type::CONGESTION);
    }

    if (m_stAlgoParkingDetectionCfg.bEnable)
    {
        Alarm::ParkingDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo, Event::Type::PARKING_DETECT);
    }

    if (m_stAlgoIllegalLaneChangeDetectionCfg.bEnable)
    {
        Alarm::IllegalLaneChangeDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo, Event::Type::ILLEGAL_LANE_CHANGE);
    }

    if (m_stAlgoSmokingCfg.bEnable)
    {
        Alarm::SmokingDection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (m_stAlgoSleepOnDutyCfg.bEnable)
    {
        Alarm::SleepOnDutyDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (m_stPhoneUsageCfg.bEnable)
    {
        Alarm::PhoneUsageDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    if (m_stAlgoTripCfg.bEnable)
    {
        Alarm::TripDetection_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    return;
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::BoundaryDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置越界检测参数");
    m_stAlgoCrossCfg = stAlgoCfg;
    convertBoundaryAndEnable(m_stAlgoCrossCfg);
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::FieldDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置区域入侵参数");
    m_stAlgoIntruCfg = stAlgoCfg;
    m_vstIntruRule.clear();
    convertResolutionAndEnable(m_stAlgoIntruCfg, enType);
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::EntranceDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置进入区域参数");
    m_stAlgoEntryCfg = stAlgoCfg;
    m_vstEntryRule.clear();
    convertResolutionAndEnable(m_stAlgoEntryCfg, enType);
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::ExitingDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置离开区域参数");
    m_stAlgoExitCfg = stAlgoCfg;
    m_vstExitRule.clear();
    convertResolutionAndEnable(m_stAlgoExitCfg, enType);
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::FenceClimbingDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置翻越围栏参数");
    m_stFenceClimbingCfg = stAlgoCfg;
    m_vstFenceClimbingRule.clear();
    convertResolutionAndEnable(m_stFenceClimbingCfg, enType);
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::LeavePostDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置离岗识别参数");
    m_stLeavePostCfg = stAlgoCfg;
    m_vstLeavePostRule.clear();
    convertResolutionAndEnable(m_stLeavePostCfg, enType);
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::PedestrianIntrusionDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置行人闯入参数");
    m_stPedestrianIntrusionCfg = stAlgoCfg;
    m_vstPedestrianIntrusionRule.clear();
    convertResolutionAndEnable(m_stPedestrianIntrusionCfg, enType);
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::CrowdGathering_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置人员聚集参数");
    m_stCrowdGatheringDetCfg = stAlgoCfg;
    m_vstCrowdGatheringDetRule.clear();
    convertCrowdGatherAndEnable(m_stCrowdGatheringDetCfg, Event::Type_E::CROWD_GATHERING);
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::PersonFallDownDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置人员倒地参数");
    m_stPersonFallDownCfg = stAlgoCfg;
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::EmergencyLaneOccupancyDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置应急车道占用参数");
    m_stAlgoEmergencyLaneOccupancyCfg = stAlgoCfg;
    m_vstEmergencyLaneOccupancyRule.clear();
    convertResolutionAndEnable(m_stAlgoEmergencyLaneOccupancyCfg, enType);
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::NonMotorVehicleIntrusionDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置非机动车闯入参数");
    m_stAlgoNonMotorVehicleIntrusionCfg = stAlgoCfg;
    m_vstNonMotorVehicleIntrusionRule.clear();
    convertResolutionAndEnable(m_stAlgoNonMotorVehicleIntrusionCfg, enType);
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::DrivingAgainstTrafficDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置逆行检测参数");
    m_stDrivingAgainstTrafficDetectionCfg = stAlgoCfg;
    convertAlertLineToZoneAndIsEnable(m_stDrivingAgainstTrafficDetectionCfg, enType);
    return;
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::CongestionDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app: 设置拥堵识别检测参数");
    m_stAlgoCongestionDetectionCfg = stAlgoCfg;
    return;
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::ParkingDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置违停参数");
    m_stAlgoParkingDetectionCfg = stAlgoCfg;
    m_vstIllegalParkingRule.clear();
    convertGuardAreaAndCheckAlgoEnable(m_stAlgoParkingDetectionCfg, enType);
    return;
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::IllegalLaneChangeDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app:  设置违规变道参数");
    m_stAlgoIllegalLaneChangeDetectionCfg = stAlgoCfg;
    m_vstIllegalLaneChangeRule.clear();
    convertAlertLineToZoneAndIsEnable(m_stAlgoIllegalLaneChangeDetectionCfg, enType);
    return;
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::ElectricScooterDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app: 设置电瓶车识别参数");
    m_stAlgoElectricScooterCfg = stAlgoCfg;
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::SmokingDection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app: 设置抽烟识别参数");
    m_stAlgoSmokingCfg = stAlgoCfg;
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::SleepOnDutyDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app: 设置睡岗识别参数");
    m_stAlgoSleepOnDutyCfg = stAlgoCfg;
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::PhoneUsageDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app: 设置玩手机识别参数");
    m_stPhoneUsageCfg = stAlgoCfg;
}

void CGroup2_Group4Detect::setAlgoParamCfg(const Alarm::TripDetection_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app: 设置摔倒识别参数");
    m_stAlgoTripCfg = stAlgoCfg;
}

float CGroup2_Group4Detect::sensitivityToConfidence(int sensitivity, float minConfidence, float maxConfidence)
{
    int clampedSens = std::clamp(sensitivity, 1, 100);

    float confidence = maxConfidence - (clampedSens - 1) * (maxConfidence - minConfidence) / (100 - 1);

    confidence = std::clamp(confidence, minConfidence, maxConfidence);

    return confidence;
}

int CGroup2_Group4Detect::sensitivityToFrames(int sensitivity, int minFrames, int maxFrames)
{
    if (sensitivity <= 0)
        return maxFrames;
    if (sensitivity >= 100)
        return minFrames;

    // 线性映射
    double ratio  = (100.0 - sensitivity) / 100.0;
    int    frames = minFrames + static_cast<int>(ratio * (maxFrames - minFrames));

    return frames;
}

int CGroup2_Group4Detect::sensitivityToDuration(int sensitivity, int minDuration, int maxDuration)
{
    if (sensitivity <= 0)
    {
        return maxDuration;
    }

    if (sensitivity >= 100)
    {
        return minDuration;
    }

    // 线性映射
    double ratio  = (100.0 - sensitivity) / 100.0;
    int    frames = minDuration + static_cast<int>(ratio * (maxDuration - minDuration));

    return frames;
}


bool CGroup2_Group4Detect::initGroup2()
{
    if (!m_pGroup2Handle)
    {
        Group2Detect_NS::InParam_S stInParam;
        stInParam.strModelPath = "/opt/cam/model/group2.json";
        stInParam.bDebug       = false;

        m_pGroup2Handle = new Group2Detect_NS::CGroup2DetectV1_0(stInParam);
        if (m_pGroup2Handle)
        {
            if (m_pGroup2Handle->init())
            {
                dlog_debug("ai_app: 机动车、行人、非机动车检测算法初始化成功, %s", stInParam.strModelPath.c_str());

                return true;
            }
            else
            {
                delete m_pGroup2Handle;
                m_pGroup2Handle = nullptr;
                dlog_debug("机动车、行人、非机动车检测算法初始化失败");
            }
        }
    }
    return false;
}

bool CGroup2_Group4Detect::unInitGroup2()
{
    if (m_pGroup2Handle)
    {
        delete m_pGroup2Handle;
        m_pGroup2Handle = nullptr;
        dlog_debug("去初始化模型组合2");
    }

    return true;
}

bool CGroup2_Group4Detect::initGroup4()
{
    if (!m_pGroup4Handle)
    {
        Group4Detect_NS::InParam_S stInParam;
        stInParam.strModelPath = "/opt/cam/model/group4.json";
        stInParam.bDebug       = false;

        m_pGroup4Handle = new Group4Detect_NS::CGroup4DetectV3_0(stInParam);
        if (m_pGroup4Handle)
        {
            if (m_pGroup4Handle->init())
            {
                dlog_debug("ai_app: 模型组合4 检测算法初始化成功, %s", stInParam.strModelPath.c_str());

                return true;
            }
            else
            {
                delete m_pGroup4Handle;
                m_pGroup4Handle = nullptr;
                dlog_debug("模型组合4 检测算法初始化失败");
            }
        }
    }
    return false;
}

bool CGroup2_Group4Detect::unInitGroup4()
{
    if (m_pGroup4Handle)
    {
        delete m_pGroup4Handle;
        m_pGroup4Handle = nullptr;
        dlog_debug("去初始化模型组合4");
    }

    return true;
}


void CGroup2_Group4Detect::changeRuleInfos(const Event::RuleInfo &stRuleInfo, std::vector<int> veDetectionTargets, bool bNeedClear)
{
    if (bNeedClear)
    {
        m_vstRuleInfo.clear();
    }

    if (stRuleInfo.enType == Event::Type::LINE_CROSSING || stRuleInfo.enType == Event::Type::INTRUSION ||
        stRuleInfo.enType == Event::Type::ENTER_REGION || stRuleInfo.enType == Event::Type::LEAVE_REGION ||
        stRuleInfo.enType == Event::Type_E::EMERGENCY_LANE_OCCUPANCY)
    {
        dlog_debug("ai_app:  更新边界检测划线数据 type[%d]", (int)stRuleInfo.enType);
        PMNMDetectRuleInfo_S stPMNMDetectRuleInfo;
        stPMNMDetectRuleInfo.stRuleInfo         = stRuleInfo;
        stPMNMDetectRuleInfo.veDetectionTargets = veDetectionTargets;

        m_vstRuleInfo.push_back(stPMNMDetectRuleInfo);
    }
}

void CGroup2_Group4Detect::drawRulesToImage(cv::Mat &inMat)
{
    for (const auto &rule : m_vstRuleInfo)
    {
        /* 绘制所有的线条 */
        for (const auto &line : rule.stRuleInfo.lines)
        {
            if (line.size() < 2)
            {
                continue;
            }

            for (size_t i = 0; i < line.size() - 1; ++i)
            {
                cv::line(inMat,
                         cv::Point(line[i].nX, line[i].nY),
                         cv::Point(line[i + 1].nX, line[i + 1].nY),
                         cv::Scalar(0, 0, 255), /* 线条颜色（蓝色） */
                         2);
            }
        }

        /* 绘制所有的区域（四边形边框） */
        for (const auto &area : rule.stRuleInfo.areas)
        {
            std::vector<cv::Point> polygon;
            for (const auto &point : area)
            {
                polygon.emplace_back(point.nX, point.nY);
            }
            cv::polylines(inMat,
                          polygon,
                          true,
                          cv::Scalar(0, 255, 0), /* 边框颜色（绿色） */
                          2,
                          cv::LINE_AA);
        }
    }
}


void CGroup2_Group4Detect::run()
{
    MediaData_S      stMediaData;
    std::vector<int> vResultData;
    vResultData.clear();
    // VIDEO_FRAME_INFO_S* pSrcFrame = nullptr;

    while (m_bRunning.load())
    {
        if (m_stAlgoCrossCfg.bEnable || m_stAlgoIntruCfg.bEnable || m_stAlgoEntryCfg.bEnable || m_stAlgoExitCfg.bEnable || m_stAlgoEmergencyLaneOccupancyCfg.bEnable || m_stPersonFallDownCfg.bEnable ||
            m_stAlgoNonMotorVehicleIntrusionCfg.bEnable || m_stAlgoElectricScooterCfg.bEnable || m_stDrivingAgainstTrafficDetectionCfg.bEnable || m_stAlgoIllegalLaneChangeDetectionCfg.bEnable ||
            m_stAlgoCongestionDetectionCfg.bEnable || m_stAlgoParkingDetectionCfg.bEnable || m_stFenceClimbingCfg.bEnable || m_stLeavePostCfg.bEnable ||
            m_stPedestrianIntrusionCfg.bEnable || m_stCrowdGatheringDetCfg.bEnable || m_stAlgoSmokingCfg.bEnable || m_stPhoneUsageCfg.bEnable)
        {
            if (!m_pGroup2Handle)
            {
                if (!initGroup2())
                {
                    dlog_error("等待模型组合2检测初始化");
                    /* 延迟等待 1s */
                    std::unique_lock<std::mutex> lock(m_mutex);
                    m_condition.wait_for(lock, std::chrono::seconds(1), [this] {
                        return !m_bRunning.load();
                    });
                }
                continue;
            }
        }
        else
        {
            unInitGroup2();
        }

        if (m_stPhoneUsageCfg.bEnable || m_stAlgoSmokingCfg.bEnable || m_stAlgoSleepOnDutyCfg.bEnable || m_stAlgoTripCfg.bEnable)
        {
            if (!m_pGroup4Handle)
            {
                if (!initGroup4())
                {
                    dlog_error("等待模型组合4检测初始化");
                    /* 延迟等待 1s */
                    std::unique_lock<std::mutex> lock(m_mutex);
                    m_condition.wait_for(lock, std::chrono::seconds(1), [this] {
                        return !m_bRunning.load();
                    });
                }
                continue;
            }
        }
        else
        {
            unInitGroup4();
        }
        /* 阻塞获取 */
        m_dateQueue.pop(stMediaData, -1);
        if (stMediaData.nSize == 0)
        {
            /* 数据为空 */
            continue;
        }

        // dlog_debug("ai_app [机动车、行人、非机动车检测]: 处理前Image分辨率[ %d × %d ] 格式[%d] 大小[%d]",
        //  stMediaData.stMediaParam.nVideoWidth,stMediaData.stMediaParam.nVideoHeight
        //  ,stMediaData.stMediaParam.enPixelFormat,stMediaData.nSize);

        CStatisticsTimer runTime("机动车、行人、非机动车检测完整耗时");

        /* 送分析 */
        if (1)
        {
            frameRate("机动车、行人、非机动车检测-分析数据", 5);

            Group2Detect_NS::InData_S              stInData{};
            Group2Detect_NS::OutData_S             stOutData;
            std::vector<Group2Detect_NS::Result_S> vecResult;
            std::vector<Group2Detect_NS::Result_S> vecAllResult;


            cv::Mat i420Mat(
                stMediaData.stMediaParam.nVideoHeight * 3 / 2,
                stMediaData.stMediaParam.nVideoWidth,
                CV_8UC1,
                stMediaData.pData.get());

            // stOutData.nType = 0;
            // stOutData.validResult = false;

            /* rgb格式转换 */
            cv::Mat rgbMat;
            cv::cvtColor(i420Mat, rgbMat, cv::COLOR_YUV2RGB_NV12);
            // cv::rotate(rgbMat, rgbMat, cv::ROTATE_180);
            m_fullRgbMat = rgbMat.clone();
            /* 算法内部做等比缩放 + 填充 */
            stInData.inMat = rgbMat;

            if (!stInData.inMat.empty())
            {
                // if (access("/debugImage", F_OK) == 0)
                // {
                //     dlog_debug("============>debugImage");
                //     cv::imwrite("/opt/algo/Image/group2Detect_debugImage.jpg", stInData.inMat);
                // }
                stInData.stParam.bVecEnable = true;
                /* 越界规则 */
                if (m_stAlgoCrossCfg.bEnable)
                {
                    for (auto &CrossRule : m_vstCrossRule)
                    {
                        Group2Detect_NS::TripLineParam_S stTripLineParam;
                        if (!CrossRule.stRuleInfo.lines.empty() && CrossRule.stRuleInfo.bEnable && CrossRule.veDetectionTargets.size() > 0)
                        {
                            stTripLineParam.bEnable = true;
                            for (const auto &line : CrossRule.stRuleInfo.lines)
                            {
                                if (line.size() >= 2)
                                {
                                    stTripLineParam.alertLine1 = cv::Point(line[0].nX, line[0].nY);
                                    stTripLineParam.alertLine2 = cv::Point(line[1].nX, line[1].nY);
                                }
                            }
                        }
                        else
                        {
                            stTripLineParam.bEnable = false;
                        }
                        stTripLineParam.eTripLineType          = (Group2Detect_NS::TripLineType_E)CrossRule.enCrossDirection;
                        stTripLineParam.veDetectionTargetTypes = CrossRule.veDetectionTargets;
                        stTripLineParam.fTripLineThreshold     = sensitivityToConfidence(CrossRule.stRuleInfo.nSensitivity);
                        stInData.stParam.vstTripLineParam.push_back(stTripLineParam);
                        if (access("/PrintstAlgoCfg", F_OK) == 0)
                        {
                            dlog_debug("越界灵敏度 fBoxThreshold = %f nSensitivity = %d", stTripLineParam.fTripLineThreshold, CrossRule.stRuleInfo.nSensitivity);
                        }

                        if (stTripLineParam.bEnable)
                        {
                        }
                    }
                }

                /* 区域入侵规则 */
                if (m_stAlgoIntruCfg.bEnable)
                {
                    for (auto &IntruRule : m_vstIntruRule)
                    {
                        Group2Detect_NS::IntrusionParam_S stIntrusionParam;
                        if (!IntruRule.stRuleInfo.areas.empty() && IntruRule.stRuleInfo.bEnable && IntruRule.veDetectionTargets.size() > 0)
                        {
                            stIntrusionParam.bEnable = true;
                            for (const auto &point : IntruRule.stRuleInfo.areas[0])
                            {
                                stIntrusionParam.vecPoints.push_back(cv::Point(point.nX, point.nY));
                            }
                        }
                        else
                        {
                            stIntrusionParam.bEnable = false;
                        }
                        stIntrusionParam.veDetectionTargetTypes  = IntruRule.veDetectionTargets;
                        stIntrusionParam.fIntrusionThreshold     = sensitivityToConfidence(IntruRule.stRuleInfo.nSensitivity);
                        stIntrusionParam.nIntrusionTimeThreshold = IntruRule.stRuleInfo.nTimeThreshold;
                        stInData.stParam.vstIntrusionParam.push_back(stIntrusionParam);
                        if (access("/PrintstAlgoCfg", F_OK) == 0)
                        {
                            dlog_debug("区域入侵灵敏度 fBoxThreshold = %f nSensitivity = %d 时间阈值：%d", stIntrusionParam.fIntrusionThreshold, IntruRule.stRuleInfo.nSensitivity, stIntrusionParam.nIntrusionTimeThreshold);
                        }

                        if (stIntrusionParam.bEnable)
                        {
                        }
                    }
                }

                /* 进入区域规则 */
                if (m_stAlgoEntryCfg.bEnable)
                {
                    for (auto &EntryRule : m_vstEntryRule)
                    {
                        Group2Detect_NS::EntryParam_S stEntryParam;
                        if (!EntryRule.stRuleInfo.areas.empty() && EntryRule.stRuleInfo.bEnable && EntryRule.veDetectionTargets.size() > 0)
                        {
                            stEntryParam.bEnable = true;
                            for (const auto &point : EntryRule.stRuleInfo.areas[0])
                            {
                                stEntryParam.vecPoints.push_back(cv::Point(point.nX, point.nY));
                            }
                        }
                        else
                        {
                            stEntryParam.bEnable = false;
                        }
                        stEntryParam.veDetectionTargetTypes = EntryRule.veDetectionTargets;
                        stEntryParam.fEntryThreshold        = sensitivityToConfidence(EntryRule.stRuleInfo.nSensitivity);
                        stInData.stParam.vstEntryParam.push_back(stEntryParam);
                        if (access("/PrintstAlgoCfg", F_OK) == 0)
                        {
                            dlog_debug("进入区域灵敏度 fBoxThreshold = %f nSensitivity = %d", stEntryParam.fEntryThreshold, EntryRule.stRuleInfo.nSensitivity);
                        }

                        if (stEntryParam.bEnable)
                        {
                        }
                    }
                }

                /* 离开区域规则 */
                if (m_stAlgoExitCfg.bEnable)
                {
                    for (auto &ExitRule : m_vstExitRule)
                    {
                        Group2Detect_NS::LeaveParam_S stLeaveParam;
                        if (!ExitRule.stRuleInfo.areas.empty() && ExitRule.stRuleInfo.bEnable && ExitRule.veDetectionTargets.size() > 0)
                        {
                            stLeaveParam.bEnable = true;
                            for (const auto &point : ExitRule.stRuleInfo.areas[0])
                            {
                                stLeaveParam.vecPoints.push_back(cv::Point(point.nX, point.nY));
                            }
                        }
                        else
                        {
                            stLeaveParam.bEnable = false;
                        }

                        stLeaveParam.veDetectionTargetTypes = ExitRule.veDetectionTargets;
                        stLeaveParam.fLeaveThreshold        = sensitivityToConfidence(ExitRule.stRuleInfo.nSensitivity);
                        stInData.stParam.vstLeaveParam.push_back(stLeaveParam);
                        if (access("/PrintstAlgoCfg", F_OK) == 0)
                        {
                            dlog_debug("离开区域灵敏度 fBoxThreshold = %f nSensitivity = %d", stLeaveParam.fLeaveThreshold, ExitRule.stRuleInfo.nSensitivity);
                        }

                        if (stLeaveParam.bEnable)
                        {
                        }
                    }
                }

                /* 应急车道规则 */
                if (m_stAlgoEmergencyLaneOccupancyCfg.bEnable)
                {
                    for (auto &EmergencyLaneOccupancy : m_vstEmergencyLaneOccupancyRule)
                    {
                        Group2Detect_NS::EmergencyLaneOccupancyParam_S stEmergencyLaneOccupancyParam;
                        if (!EmergencyLaneOccupancy.stRuleInfo.areas.empty() && EmergencyLaneOccupancy.stRuleInfo.bEnable && EmergencyLaneOccupancy.veDetectionTargets.size() > 0)
                        {
                            stEmergencyLaneOccupancyParam.bEnable = true;
                            for (const auto &point : EmergencyLaneOccupancy.stRuleInfo.areas[0])
                            {
                                stEmergencyLaneOccupancyParam.vecPoints.push_back(cv::Point(point.nX, point.nY));
                            }
                        }
                        else
                        {
                            stEmergencyLaneOccupancyParam.bEnable = false;
                        }

                        stEmergencyLaneOccupancyParam.fEmergencyLaneOccupancyThreshold     = sensitivityToConfidence(EmergencyLaneOccupancy.stRuleInfo.nSensitivity);
                        stEmergencyLaneOccupancyParam.nEmergencyLaneOccupancyTimeThreshold = EmergencyLaneOccupancy.stRuleInfo.nTimeThreshold;  // 时间单位：秒
                        stEmergencyLaneOccupancyParam.veDetectionTargetTypes               = EmergencyLaneOccupancy.veDetectionTargets;
                        stInData.stParam.vstEmergencyLaneOccupancyParam.push_back(stEmergencyLaneOccupancyParam);
                        if (access("/PrintstAlgoCfg", F_OK) == 0)
                        {
                            dlog_debug("区域入侵灵敏度 fBoxThreshold = %f nSensitivity = %d 时间阈值：%d", stEmergencyLaneOccupancyParam.fEmergencyLaneOccupancyThreshold, EmergencyLaneOccupancy.stRuleInfo.nSensitivity, stEmergencyLaneOccupancyParam.nEmergencyLaneOccupancyTimeThreshold);
                        }

                        if (stEmergencyLaneOccupancyParam.bEnable)
                        {
                        }
                    }
                }

                /* 非机动车闯入规则 */
                if (m_stAlgoNonMotorVehicleIntrusionCfg.bEnable)
                {
                    for (auto &NonMotorVehicleIntrusionRule : m_vstNonMotorVehicleIntrusionRule)
                    {
                        Group2Detect_NS::NonMotorVehicleIntrusionParam_S stNonMotorVehicleIntrusionParam;
                        if (!NonMotorVehicleIntrusionRule.stRuleInfo.areas.empty() && NonMotorVehicleIntrusionRule.stRuleInfo.bEnable /*&& NonMotorVehicleIntrusionRule.veDetectionTargets.size() > 0*/)
                        {
                            stNonMotorVehicleIntrusionParam.bEnable = true;
                            for (const auto &point : NonMotorVehicleIntrusionRule.stRuleInfo.areas[0])
                            {
                                stNonMotorVehicleIntrusionParam.vecPoints.push_back(cv::Point(point.nX, point.nY));
                            }
                        }
                        else
                        {
                            stNonMotorVehicleIntrusionParam.bEnable = false;
                        }
                        stNonMotorVehicleIntrusionParam.fNonMotorVehicleIntrusionThreshold     = sensitivityToConfidence(NonMotorVehicleIntrusionRule.stRuleInfo.nSensitivity);
                        stNonMotorVehicleIntrusionParam.nNonMotorVehicleIntrusionTimeThreshold = NonMotorVehicleIntrusionRule.stRuleInfo.nTimeThreshold;  // 时间单位：秒
                        stNonMotorVehicleIntrusionParam.veDetectionTargetTypes.push_back(2);  // 非机动车
                        stInData.stParam.vstNonMotorVehicleIntrusionParam.push_back(stNonMotorVehicleIntrusionParam);
                    }
                }

                /* 翻越围栏规则 */
                if (m_stFenceClimbingCfg.bEnable)
                {
                    for (auto &FenceClimbingRule : m_vstFenceClimbingRule)
                    {
                        Group2Detect_NS::FenceClimbingParam_S stFenceClimbingParam;
                        if (!FenceClimbingRule.areas.empty() && FenceClimbingRule.bEnable)
                        {
                            stFenceClimbingParam.bEnable = true;
                            for (const auto &point : FenceClimbingRule.areas[0])
                            {
                                stFenceClimbingParam.vecPoints.push_back(cv::Point(point.nX, point.nY));
                            }
                            /* 灵敏度转换检测帧数 */
                            stFenceClimbingParam.nDetectFrame = (100 - FenceClimbingRule.nSensitivity);
                            if (stFenceClimbingParam.nDetectFrame <= 0 || stFenceClimbingParam.nDetectFrame > 100)
                            {
                                stFenceClimbingParam.nDetectFrame = 1;
                            }
                            stFenceClimbingParam.fFenceClimbingThreshold = sensitivityToConfidence(FenceClimbingRule.nSensitivity);
                        }
                        else
                        {
                            stFenceClimbingParam.bEnable = false;
                        }
                        stInData.stParam.vstFenceClimbingParam.push_back(stFenceClimbingParam);
                    }
                }
                /* 离岗规则 */
                if (m_stLeavePostCfg.bEnable)
                {
                    for (auto &LeavePostRule : m_vstLeavePostRule)
                    {
                        Group2Detect_NS::LeavePostParam_S stLeavePostParam;
                        if (!LeavePostRule.areas.empty() && LeavePostRule.bEnable)
                        {
                            stLeavePostParam.bEnable             = true;
                            stLeavePostParam.nTimeThreshold      = LeavePostRule.nTimeThreshold;
                            stLeavePostParam.fLeavePostThreshold = sensitivityToConfidence(LeavePostRule.nSensitivity);
                            for (const auto &point : LeavePostRule.areas[0])
                            {
                                stLeavePostParam.vecPoints.push_back(cv::Point(point.nX, point.nY));
                            }
                        }
                        else
                        {
                            stLeavePostParam.bEnable = false;
                        }
                        if (access("/PrintstAlgoCfg", F_OK) == 0)
                        {
                            dlog_debug("进入区域灵敏度 fBoxThreshold = %f nSensitivity = %d", stLeavePostParam.fLeavePostThreshold, LeavePostRule.nSensitivity);
                        }
                        stInData.stParam.vstLeavePostParam.push_back(stLeavePostParam);
                    }
                }
                /* 行人闯入识别规则 */
                if (m_stPedestrianIntrusionCfg.bEnable)
                {
                    for (auto &PedestrianIntrusionRule : m_vstPedestrianIntrusionRule)
                    {
                        Group2Detect_NS::PedestrianIntrusionParam_S stPedestrianIntrusionParam;
                        if (!PedestrianIntrusionRule.areas.empty() && PedestrianIntrusionRule.bEnable)
                        {
                            stPedestrianIntrusionParam.bEnable                       = true;
                            stPedestrianIntrusionParam.nTimeThreshold                = PedestrianIntrusionRule.nTimeThreshold;  // 时间单位：秒
                            stPedestrianIntrusionParam.fPedestrianIntrusionThreshold = sensitivityToConfidence(PedestrianIntrusionRule.nSensitivity);
                            for (const auto &point : PedestrianIntrusionRule.areas[0])
                            {
                                stPedestrianIntrusionParam.vecPoints.push_back(cv::Point(point.nX, point.nY));
                            }
                        }
                        else
                        {
                            stPedestrianIntrusionParam.bEnable = false;
                        }
                        stInData.stParam.vstPedestrianIntrusionParam.push_back(stPedestrianIntrusionParam);
                    }
                }

                /* 人员聚集识别规则 */
                if (m_stCrowdGatheringDetCfg.bEnable)
                {
                    for (auto &CrowdGatheringDetRule : m_vstCrowdGatheringDetRule)
                    {
                        Group2Detect_NS::CrowdGatheringDetParam_S stCrowdGatheringDetParam;
                        if (!CrowdGatheringDetRule.areas.empty() && CrowdGatheringDetRule.bEnable)
                        {
                            stCrowdGatheringDetParam.bEnable              = true;
                            stCrowdGatheringDetParam.nProportionThreshold = CrowdGatheringDetRule.nSensitivity;
                            for (const auto &point : CrowdGatheringDetRule.areas[0])
                            {
                                stCrowdGatheringDetParam.vecPoints.push_back(cv::Point(point.nX, point.nY));
                            }
                        }
                        else
                        {
                            stCrowdGatheringDetParam.bEnable = false;
                        }
                        stInData.stParam.vstCrowdGatheringDetParam.push_back(stCrowdGatheringDetParam);
                    }
                }

                /* 人员倒地规则 */
                if (m_stPersonFallDownCfg.bEnable)
                {
                    stInData.stParam.stPersonFallDownParam.bEnable                  = true;
                    stInData.stParam.stPersonFallDownParam.fPersonFallDownThreshold = sensitivityToConfidence(m_stAlgoElectricScooterCfg.stRule.nSensitivity);
                    stInData.stParam.stPersonFallDownParam.nTimeThreshold           = sensitivityToDuration(m_stAlgoElectricScooterCfg.stRule.nSensitivity);
                    if (access("/debugPersonFallDown", F_OK) == 0)
                    {
                        dlog_debug("============> fPersonFallDownThreshold = %f, nTimeThreshold = %d", stInData.stParam.stPersonFallDownParam.fPersonFallDownThreshold, stInData.stParam.stPersonFallDownParam.nTimeThreshold);
                    }
                }

                /* 电瓶车进电梯规则 */
                if (m_stAlgoElectricScooterCfg.bEnable)
                {
                    stInData.stParam.stElectricScooterParam.bEnable        = true;
                    stInData.stParam.stElectricScooterParam.fConfidence    = sensitivityToConfidence(m_stAlgoElectricScooterCfg.stRule.nSensitivity);
                    stInData.stParam.stElectricScooterParam.nDetectFrame   = sensitivityToFrames(m_stAlgoElectricScooterCfg.stRule.nSensitivity);
                    stInData.stParam.stElectricScooterParam.nTimeThreshold = m_stAlgoElectricScooterCfg.stRule.nTimeThreshold;
                }

                /* 逆行规则 */
                if (m_stDrivingAgainstTrafficDetectionCfg.bEnable)
                {
                    for (auto &DrivingAgainstTrafficRule : m_vstDrivingAgainstTrafficRule)
                    {
                        Group2Detect_NS::DrivingAgainstTrafficParam_S stDrivingAgainstTrafficParam;
                        if (!DrivingAgainstTrafficRule.stRuleInfo.lines.empty() && DrivingAgainstTrafficRule.stRuleInfo.bEnable)
                        {
                            stDrivingAgainstTrafficParam.bEnable = true;
                            for (const auto &line : DrivingAgainstTrafficRule.stRuleInfo.lines)
                            {
                                if (line.size() >= 2)
                                {
                                    stDrivingAgainstTrafficParam.alertLine1                         = cv::Point(line[0].nX, line[0].nY);
                                    stDrivingAgainstTrafficParam.alertLine2                         = cv::Point(line[1].nX, line[1].nY);
                                    stDrivingAgainstTrafficParam.eTripLineType                      = (Group2Detect_NS::TripLineType_E)DrivingAgainstTrafficRule.enCrossDirection;
                                    stDrivingAgainstTrafficParam.fDrivingAgainstTrafficBoxThreshold = sensitivityToConfidence(DrivingAgainstTrafficRule.stRuleInfo.nSensitivity);
                                    if (access("/PrintDrivingAgainstTrafficDetectionCfg", F_OK) == 0)
                                    {
                                        dlog_debug("fCongestionBoxThreshold = %f", stDrivingAgainstTrafficParam.fDrivingAgainstTrafficBoxThreshold);
                                    }
                                }
                            }
                        }
                        else
                        {
                            stDrivingAgainstTrafficParam.bEnable = false;
                        }
                        stInData.stParam.vstDrivingAgainstTrafficParam.push_back(stDrivingAgainstTrafficParam);
                    }
                }

                /* 拥堵识别 */
                if (m_stAlgoCongestionDetectionCfg.bEnable)
                {
                    stInData.stParam.stCongestionParam.bEnable                 = true;
                    stInData.stParam.stCongestionParam.fCongestionBoxThreshold = sensitivityToConfidence(m_stAlgoCongestionDetectionCfg.stRule.nSensitivity);
                    stInData.stParam.stCongestionParam.nCongestionThreshold    = 100.0f * stInData.stParam.stCongestionParam.fCongestionBoxThreshold;
                    if (access("/PrintCongestionDetectionCfg", F_OK) == 0)
                    {
                        dlog_debug("fCongestionBoxThreshold = %f  nCongestionThreshold = %d ", stInData.stParam.stCongestionParam.fCongestionBoxThreshold, stInData.stParam.stCongestionParam.nCongestionThreshold);
                    }
                }

                /* 违规停车规则 */
                if (m_stAlgoParkingDetectionCfg.bEnable)
                {
                    for (auto &IllegalParkingRule : m_vstIllegalParkingRule)
                    {
                        Group2Detect_NS::ParkingParam_S stParkingParam;
                        if (!IllegalParkingRule.areas.empty() && IllegalParkingRule.bEnable)
                        {
                            stParkingParam.bEnable               = true;
                            stParkingParam.nParkingTimeThreshold = IllegalParkingRule.nTimeThreshold; /* 时间单位：秒 */
                            stParkingParam.fParkingBoxThreshold  = sensitivityToConfidence(IllegalParkingRule.nSensitivity);
                            for (const auto &point : IllegalParkingRule.areas[0])
                            {
                                stParkingParam.vecPoints.push_back(cv::Point(point.nX, point.nY));
                            }

                            if (access("/PrintParkingDetectionCfg", F_OK) == 0)
                            {
                                dlog_debug(" nParkingTimeThreshold = %d,  fParkingBoxThreshold = %f", stParkingParam.nParkingTimeThreshold, stParkingParam.fParkingBoxThreshold);
                            }
                        }
                        else
                        {
                            stParkingParam.bEnable = false;
                        }
                        stInData.stParam.vstParkingParam.push_back(stParkingParam);
                    }
                }

                /* 违规变道规则 */
                if (m_stAlgoIllegalLaneChangeDetectionCfg.bEnable)
                {
                    for (auto &IllegalLaneChangeRule : m_vstIllegalLaneChangeRule)
                    {
                        Group2Detect_NS::IllegalLaneChangeParam_S stIllegalLaneChangeParam;
                        if (!IllegalLaneChangeRule.stRuleInfo.lines.empty() && IllegalLaneChangeRule.stRuleInfo.bEnable)
                        {
                            stIllegalLaneChangeParam.bEnable = true;
                            for (const auto &line : IllegalLaneChangeRule.stRuleInfo.lines)
                            {
                                if (line.size() >= 2)
                                {
                                    stIllegalLaneChangeParam.alertLine1                     = cv::Point(line[0].nX, line[0].nY);
                                    stIllegalLaneChangeParam.alertLine2                     = cv::Point(line[1].nX, line[1].nY);
                                    stIllegalLaneChangeParam.fIllegalLaneChangeBoxThreshold = sensitivityToConfidence(IllegalLaneChangeRule.stRuleInfo.nSensitivity);
                                    if (access("/PrintIllegalLaneChangeDetectionCfg", F_OK) == 0)
                                    {
                                        dlog_debug("fIllegalLaneChangeBoxThreshold = %f", stIllegalLaneChangeParam.fIllegalLaneChangeBoxThreshold);
                                    }
                                }
                            }
                        }
                        else
                        {
                            stIllegalLaneChangeParam.bEnable = false;
                        }
                        stInData.stParam.vstIllegalLaneChangeParam.push_back(stIllegalLaneChangeParam);
                    }
                }

                /* 分析数据 */
                {
                    CStatisticsTimer runTime("边界检测算法耗时");

                    if (m_pGroup2Handle)
                    {
                        m_pGroup2Handle->process(stInData, vecResult, vecAllResult, &stOutData);
                    }

                    /* 人非车事件后处理 */
                    processGroup2Detect(stOutData, vecResult);

                    std::vector<Group2Detect_NS::Result_S> vecFullSizeResult;

                    /* Group2算法(d8d97b0之后)不再填充vecAllResult，vecResult已经是全分辨率坐标。 */
                    for (const auto &stResult : vecResult)
                    {
                        Group2Detect_NS::Result_S stFullSizeResult = stResult;

                        stFullSizeResult.fX1 = std::max(0.0f, std::min(stResult.fX1, static_cast<float>(rgbMat.cols)));
                        stFullSizeResult.fY1 = std::max(0.0f, std::min(stResult.fY1, static_cast<float>(rgbMat.rows)));
                        stFullSizeResult.fX2 = std::max(0.0f, std::min(stResult.fX2, static_cast<float>(rgbMat.cols)));
                        stFullSizeResult.fY2 = std::max(0.0f, std::min(stResult.fY2, static_cast<float>(rgbMat.rows)));

                        if (stFullSizeResult.fX2 <= stFullSizeResult.fX1 ||
                            stFullSizeResult.fY2 <= stFullSizeResult.fY1)
                        {
                            continue;
                        }

                        vecFullSizeResult.push_back(stFullSizeResult);
                    }

                    /* 模型组合4事件检测 */
                    group4DetectProcess(rgbMat, vecFullSizeResult);
                }
            }
            else
            {
                dlog_error("ai_app: 图片数据为空");
            }
        }
        else
        {
            dlog_error("ai_app: 边界检测-获取虚拟地址失败");
        }
    }
}







int CGroup2_Group4Detect::group4DetectProcess(cv::Mat &srcData, const std::vector<Group2Detect_NS::Result_S> &vstResult)
{
    if (!m_stAlgoSleepOnDutyCfg.bEnable && !m_stAlgoTripCfg.bEnable && !m_stAlgoSmokingCfg.bEnable && !m_stPhoneUsageCfg.bEnable)
    {
        return 0;
    }

    if (srcData.empty())
    {
        dlog_error("图片数据为空");
        return -1;
    }

    Group4Detect_NS::InData_S  stInData{};
    Group4Detect_NS::OutData_S stOutData;

    std::vector<Group4Detect_NS::Result_S> vecAllResult;
#if CAP_EXHIBITION_OSD_PANEL
    /* 当前帧命中玩手机事件的人员列表。 */
    std::vector<Group4PersonPanel_S> vecPhonePanelMatches;
    /* 当前帧命中抽烟事件的人员列表。 */
    std::vector<Group4PersonPanel_S> vecSmokingPanelMatches;
#endif

    /* V3 整帧送入算法：算法内部按参数开关自行裁剪人员区域推理(抽烟/玩手机)或整帧推理(睡岗/摔倒) */
    stInData.inMat = srcData;

    /* 睡觉识别 */
    if (m_stAlgoSleepOnDutyCfg.bEnable)
    {
        stInData.stParam.stSleepParam.bEnable         = true;
        stInData.stParam.stSleepParam.fConfidence     = sensitivityToConfidence(m_stAlgoSleepOnDutyCfg.stRule.nSensitivity);
        stInData.stParam.stSleepParam.nDetectDuration = sensitivityToDuration(m_stAlgoSleepOnDutyCfg.stRule.nSensitivity);
        if (access("/group4Debug", F_OK) == 0)
        {
            printf(" [%s][%d]=== 睡觉识别 %d -> %f %d\n", __FILE__, __LINE__, m_stAlgoSleepOnDutyCfg.stRule.nSensitivity, stInData.stParam.stSleepParam.fConfidence, stInData.stParam.stSleepParam.nDetectDuration);
        }
    }

    /* 摔倒识别 */
    if (m_stAlgoTripCfg.bEnable)
    {
        stInData.stParam.stFallParam.bEnable         = true;
        stInData.stParam.stFallParam.fConfidence     = sensitivityToConfidence(m_stAlgoTripCfg.stRule.nSensitivity);
        stInData.stParam.stFallParam.nDetectDuration = sensitivityToDuration(m_stAlgoTripCfg.stRule.nSensitivity);
        if (access("/group4Debug", F_OK) == 0)
        {
            printf(" [%s][%d]=== 摔倒识别 %d -> %f %d\n", __FILE__, __LINE__, m_stAlgoTripCfg.stRule.nSensitivity, stInData.stParam.stFallParam.fConfidence, stInData.stParam.stFallParam.nDetectDuration);
        }
    }

    /* 吸烟识别 */
    if (m_stAlgoSmokingCfg.bEnable)
    {
        stInData.stParam.stCigaretteDetectParam.bEnable         = true;
        stInData.stParam.stCigaretteDetectParam.fConfidence     = sensitivityToConfidence(m_stAlgoSmokingCfg.stRule.nSensitivity);
        stInData.stParam.stCigaretteDetectParam.nDetectDuration = sensitivityToDuration(m_stAlgoSmokingCfg.stRule.nSensitivity);
        if (access("/group4Debug", F_OK) == 0)
        {
            printf(" [%s][%d]=== 吸烟识别 %d -> %f %d\n", __FILE__, __LINE__, m_stAlgoSmokingCfg.stRule.nSensitivity, stInData.stParam.stCigaretteDetectParam.fConfidence, stInData.stParam.stCigaretteDetectParam.nDetectDuration);
        }
    }

    /* 玩手机识别 */
    if (m_stPhoneUsageCfg.bEnable)
    {
        stInData.stParam.stPhoneParam.bEnable         = true;
        stInData.stParam.stPhoneParam.fConfidence     = sensitivityToConfidence(m_stPhoneUsageCfg.stRule.nSensitivity);
        stInData.stParam.stPhoneParam.nDetectDuration = sensitivityToDuration(m_stPhoneUsageCfg.stRule.nSensitivity);
        if (access("/group4Debug", F_OK) == 0)
        {
            printf(" [%s][%d]=== 玩手机识别 %d -> %f %d\n", __FILE__, __LINE__, m_stPhoneUsageCfg.stRule.nSensitivity, stInData.stParam.stPhoneParam.fConfidence, stInData.stParam.stPhoneParam.nDetectDuration);
        }
    }

    /* 抽烟/玩手机依赖人员框：人员框(不扩框，算法内部自行外扩)填入 vecArea 供算法裁剪推理 */
    std::vector<Group2Detect_NS::Result_S> vecPersonResult;
    if (m_stAlgoSmokingCfg.bEnable || m_stPhoneUsageCfg.bEnable)
    {
        for (auto &stResult : vstResult)
        {
            if (stResult.nID != 0)
            {
                continue;
            }

            vecPersonResult.push_back(stResult);

            Group4Detect_NS::Result_S stPersonArea;
            stPersonArea.fX1 = stResult.fX1;
            stPersonArea.fY1 = stResult.fY1;
            stPersonArea.fX2 = stResult.fX2;
            stPersonArea.fY2 = stResult.fY2;
            stInData.vecArea.push_back(stPersonArea);
        }
    }

    if (m_pGroup4Handle)
    {
        m_pGroup4Handle->process(stInData, vecAllResult, &stOutData);
    }

    /* 相关事件动态分析 */
    dynamicAnalysis(vecAllResult);

#if CAP_EXHIBITION_OSD_PANEL
    /* V3 抽烟/玩手机输出人员大框，按类别和大框中心点匹配回原人员框统计。 */
    if ((stOutData.bPhone || stOutData.bCigarette) && !vecPersonResult.empty())
    {
        std::vector<bool> vecPhonePersonCounted(vecPersonResult.size(), false);
        std::vector<bool> vecSmokingPersonCounted(vecPersonResult.size(), false);
        for (auto &stResult : vecAllResult)
        {
            const bool bPhoneResult =
                stOutData.bPhone &&
                stResult.nClassId == Group4Detect_NS::CGroup4DetectV3_0::PHONE &&
                stResult.fBoxConfidence > stInData.stParam.stPhoneParam.fConfidence;
            const bool bSmokingResult =
                stOutData.bCigarette &&
                stResult.nClassId == Group4Detect_NS::CGroup4DetectV3_0::CIGARETTE &&
                stResult.fBoxConfidence > stInData.stParam.stCigaretteDetectParam.fConfidence;

            if (!bPhoneResult && !bSmokingResult)
            {
                continue;
            }

            /* 人员大框中心点 */
            const float fCenterX = (stResult.fX1 + stResult.fX2) / 2.0f;
            const float fCenterY = (stResult.fY1 + stResult.fY2) / 2.0f;

            for (unsigned int i = 0; i < vecPersonResult.size(); i++)
            {
                if ((bPhoneResult && vecPhonePersonCounted[i]) ||
                    (bSmokingResult && vecSmokingPersonCounted[i]))
                {
                    continue;
                }

                if (fCenterX >= vecPersonResult[i].fX1 && fCenterX <= vecPersonResult[i].fX2 &&
                    fCenterY >= vecPersonResult[i].fY1 && fCenterY <= vecPersonResult[i].fY2)
                {
                    if (bPhoneResult)
                    {
                        vecPhonePersonCounted[i] = true;
                        vecPhonePanelMatches.push_back({to_person_rect(vecPersonResult[i]), stResult.fBoxConfidence});
                    }
                    if (bSmokingResult)
                    {
                        vecSmokingPersonCounted[i] = true;
                        vecSmokingPanelMatches.push_back({to_person_rect(vecPersonResult[i]), stResult.fBoxConfidence});
                    }
                    break;
                }
            }
        }
    }
#endif

#if CAP_EXHIBITION_OSD_PANEL
    /* 玩手机事件的展会面板帧。 */
    OsdPanel::PanelFrame_S stPhonePanelFrame;
    if (prepare_exhibition_panel_frame(&stPhonePanelFrame, Event::Type_E::PHONE_USAGE, m_nWidth, m_nHeight))
    {
        upsert_exhibition_panel_item(&stPhonePanelFrame,
                                     build_group4_count_panel_item(Event::Type_E::PHONE_USAGE,
                                                                   vecPhonePanelMatches,
                                                                   stOutData.bPhone));
    }

    /* 抽烟事件的展会面板帧。 */
    OsdPanel::PanelFrame_S stSmokingPanelFrame;
    if (prepare_exhibition_panel_frame(&stSmokingPanelFrame, Event::Type_E::SMOKING, m_nWidth, m_nHeight))
    {
        upsert_exhibition_panel_item(&stSmokingPanelFrame,
                                     build_group4_count_panel_item(Event::Type_E::SMOKING,
                                                                   vecSmokingPanelMatches,
                                                                   stOutData.bCigarette));
    }

    /* 当前帧最终需要发送到 OSD 的面板结果。 */
    const OsdPanel::PanelFrame_S *pstSelectedPanelFrame = select_group4_panel_frame(
        stPhonePanelFrame,
        stOutData.bPhone,
        static_cast<int>(vecPhonePanelMatches.size()),
        stSmokingPanelFrame,
        stOutData.bCigarette,
        static_cast<int>(vecSmokingPanelMatches.size()));
    if (pstSelectedPanelFrame)
    {
        send_panelResult_to_osd(*pstSelectedPanelFrame);
    }
#endif

    processGroup4Detect(stOutData, vstResult);

    return 0;
}

void CGroup2_Group4Detect::processGroup4Detect(const Group4Detect_NS::OutData_S &stGroup4OutData, const std::vector<Group2Detect_NS::Result_S> &vecResult)
{
    if (m_stAlgoSmokingCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::SMOKING;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = OBJECT_TYPE_PEOPLE;
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_SmokingStateMachine.handleAlarmState(stGroup4OutData.bCigarette, stContext);
#else
        m_SmokingStateMachine.handleAlarmState(stGroup4OutData.bCigarette, Event::Type_E::SMOKING);
#endif
    }

    if (m_stAlgoSleepOnDutyCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::SLEEP_ON_DUTY;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = OBJECT_TYPE_PEOPLE;
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_SleepOnDutyStateMachine.handleAlarmState(stGroup4OutData.bSleep, stContext);
#else
        m_SleepOnDutyStateMachine.handleAlarmState(stGroup4OutData.bSleep, Event::Type_E::SLEEP_ON_DUTY);
#endif
    }

    if (m_stPhoneUsageCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::PHONE_USAGE;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = OBJECT_TYPE_PEOPLE;
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_PhoneUsageStateMachine.handleAlarmState(stGroup4OutData.bPhone, stContext);
#else
        m_PhoneUsageStateMachine.handleAlarmState(stGroup4OutData.bPhone, Event::Type_E::PHONE_USAGE);
#endif
    }

    if (m_stAlgoTripCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::PERSON_TRIP;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = OBJECT_TYPE_PEOPLE;
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_TripStateMachine.handleAlarmState(stGroup4OutData.bFall, stContext);
#else
        m_TripStateMachine.handleAlarmState(stGroup4OutData.bFall, Event::Type_E::PERSON_TRIP);
#endif
    }

    return;
}

void CGroup2_Group4Detect::processGroup2Detect(const Group2Detect_NS::OutData_S &stGroup2OutData, std::vector<Group2Detect_NS::Result_S> &vecResult)
{
    /* Group2算法输出已恢复到输入原图坐标，直接用于事件矩形和特写图。 */

    if (m_stAlgoCrossCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::LINE_CROSSING;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_CrossAlarmStateMachine.handleAlarmState(stGroup2OutData.bTripLineType, stContext);
#else
        m_CrossAlarmStateMachine.handleAlarmState(stGroup2OutData.bTripLineType, Event::Type_E::LINE_CROSSING);
#endif
    }
    if (m_stAlgoIntruCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::INTRUSION;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_IntruAlarmStateMachine.handleAlarmState(stGroup2OutData.bIntrusionFlag, stContext);
#else
        m_IntruAlarmStateMachine.handleAlarmState(stGroup2OutData.bIntrusionFlag, Event::Type_E::INTRUSION);
#endif
    }
    if (m_stAlgoEntryCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::ENTER_REGION;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_EntryAlarmStateMachine.handleAlarmState(stGroup2OutData.bEntryFlag, stContext);
#else
        m_EntryAlarmStateMachine.handleAlarmState(stGroup2OutData.bEntryFlag, Event::Type_E::ENTER_REGION);
#endif
    }
    if (m_stAlgoExitCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::LEAVE_REGION;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_ExitAlarmStateMachine.handleAlarmState(stGroup2OutData.bLeaveFlag, stContext);
#else
        m_ExitAlarmStateMachine.handleAlarmState(stGroup2OutData.bLeaveFlag, Event::Type_E::LEAVE_REGION);
#endif
    }
    if (m_stFenceClimbingCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::FENCE_CLIMBING;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_FenceClimbingAlarmStateMachine.handleAlarmState(stGroup2OutData.bFenceClimbFlag, stContext);
#else
        m_FenceClimbingAlarmStateMachine.handleAlarmState(stGroup2OutData.bFenceClimbFlag, Event::Type_E::FENCE_CLIMBING);
#endif
    }
    if (m_stPersonFallDownCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::PERSON_FALL_DOWN;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_PersonFallDownStateMachine.handleAlarmState(stGroup2OutData.bPersonFalldownFlag, stContext);
#else
        m_PersonFallDownStateMachine.handleAlarmState(stGroup2OutData.bPersonFalldownFlag, Event::Type_E::PERSON_FALL_DOWN);
#endif
    }

    if (m_stLeavePostCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::LEAVE_POST;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_LeavePostAlarmStateMachine.handleAlarmState(stGroup2OutData.bLeavePostFlag, stContext);
#else
        m_LeavePostAlarmStateMachine.handleAlarmState(stGroup2OutData.bLeavePostFlag, Event::Type_E::LEAVE_POST);
#endif
    }
    if (m_stPedestrianIntrusionCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::PEDESTRIAN_INTRUSION;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_PedestrianIntrusionAlarmStateMachine.handleAlarmState(stGroup2OutData.bPedestrianIntrusionFlag, stContext);
#else
        m_PedestrianIntrusionAlarmStateMachine.handleAlarmState(stGroup2OutData.bPedestrianIntrusionFlag, Event::Type_E::PEDESTRIAN_INTRUSION);
#endif
    }
    if (m_stCrowdGatheringDetCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::CROWD_GATHERING;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_CrowdGatheringAlarmStateMachine.handleAlarmState(stGroup2OutData.bCrowdGatheringDetParamFlag, stContext);
#else
        m_CrowdGatheringAlarmStateMachine.handleAlarmState(stGroup2OutData.bCrowdGatheringDetParamFlag, Event::Type_E::CROWD_GATHERING);
#endif
    }

    if (m_stAlgoElectricScooterCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::ELECTRIC_VEHICLE_IN_ELEVATOR;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_ElectricScooterStateMachine.handleAlarmState(stGroup2OutData.bElectricScooter, stContext);
#else
        m_ElectricScooterStateMachine.handleAlarmState(stGroup2OutData.bElectricScooter, Event::Type_E::ELECTRIC_VEHICLE_IN_ELEVATOR);
#endif
    }

    if (m_stAlgoEmergencyLaneOccupancyCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::EMERGENCY_LANE_OCCUPANCY;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_EmergencyLaneOccupancyAlarmStateMachine.handleAlarmState(stGroup2OutData.bEmergencyLaneOccupancyFlag, stContext);
#else
        m_EmergencyLaneOccupancyAlarmStateMachine.handleAlarmState(stGroup2OutData.bEmergencyLaneOccupancyFlag, Event::Type_E::EMERGENCY_LANE_OCCUPANCY);
#endif
    }
    if (m_stAlgoNonMotorVehicleIntrusionCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::NON_MOTOR_VEHICLE_INTRUSION;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_NonMotorVehicleIntrusionAlarmStateMachine.handleAlarmState(stGroup2OutData.bNonMotorVehicleIntrusionFlag, stContext);
#else
        m_NonMotorVehicleIntrusionAlarmStateMachine.handleAlarmState(stGroup2OutData.bNonMotorVehicleIntrusionFlag, Event::Type_E::NON_MOTOR_VEHICLE_INTRUSION);
#endif
    }

    if (m_stDrivingAgainstTrafficDetectionCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::REVERSE_DIRECTION;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_DrivingAgainstTrafficStateMachine.handleAlarmState(stGroup2OutData.bDrivingAgainstTrafficFlag, stContext);
#else
        m_DrivingAgainstTrafficStateMachine.handleAlarmState(stGroup2OutData.bDrivingAgainstTrafficFlag, Event::Type_E::REVERSE_DIRECTION);
#endif
    }
    if (m_stAlgoParkingDetectionCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::PARKING_DETECT;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_IllegalParkingStateMachine.handleAlarmState(stGroup2OutData.bParkingFlag, stContext);
#else
        m_IllegalParkingStateMachine.handleAlarmState(stGroup2OutData.bParkingFlag, Event::Type_E::PARKING_DETECT);
#endif
    }
    if (m_stAlgoIllegalLaneChangeDetectionCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::ILLEGAL_LANE_CHANGE;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = class_id_to_object_type(result.nID);
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
        m_IllegalLaneChangeStateMachine.handleAlarmState(stGroup2OutData.bIllegalLaneChangeFlag, stContext);
#else
        m_IllegalLaneChangeStateMachine.handleAlarmState(stGroup2OutData.bIllegalLaneChangeFlag, Event::Type_E::ILLEGAL_LANE_CHANGE);
#endif
    }
    if (m_stAlgoCongestionDetectionCfg.bEnable)
    {
    /* 上报事件 */
#ifdef ENABLE_TVSDK_SRC
        EventTriggerContext_S stContext;
        stContext.enEventType = Event::Type_E::CONGESTION;
        stContext.nChnId = m_nChannelId;
        stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count();
        if (!m_fullRgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = get_tvsdk_payload_type(stContext.enEventType);
            if (encode_mat_to_tvsdk_image(m_fullRgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stContext.pTvSdkPayload = pPayload;
            }
            if (!vecResult.empty())
            {
                const auto& result = vecResult[0];
                int nX1 = static_cast<int>(result.fX1);
                int nY1 = static_cast<int>(result.fY1);
                int nX2 = static_cast<int>(result.fX2);
                int nY2 = static_cast<int>(result.fY2);
                stContext.nLeft = nX1;
                stContext.nTop = nY1;
                stContext.nRight = nX2;
                stContext.nBottom = nY2;
                stContext.nObjectType = OBJECT_TYPE_MOTOR_VEHICLE;
                stContext.fConfidence = result.fBoxConfidence;
                if (nX1 >= 0 && nY1 >= 0 && nX2 > nX1 && nY2 > nY1
                    && nX2 <= m_fullRgbMat.cols && nY2 <= m_fullRgbMat.rows) {
                    cv::Rect roi(nX1, nY1, nX2 - nX1, nY2 - nY1);
                    cv::Mat targetMat = m_fullRgbMat(roi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(targetMat, stTarget, JPEG_QUALITY_TARGET)) {
                        stContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
            stContext.nObjectType = OBJECT_TYPE_MOTOR_VEHICLE; /* 拥堵为帧级事件，无单个目标框 */
        }
        m_CongestionStateMachine.handleAlarmState(stGroup2OutData.bCongestionFlag, stContext);
#else
        m_CongestionStateMachine.handleAlarmState(stGroup2OutData.bCongestionFlag, Event::Type_E::CONGESTION);
#endif
    }

    return;
}


int CGroup2_Group4Detect::dynamicAnalysis(const std::vector<Group4Detect_NS::Result_S> &vecResult)
{
    std::vector<Common::RectInfo_S> vstRectInfo;

    const int nSourceWidth  = m_fullRgbMat.empty() ? m_nAiChnWith : m_fullRgbMat.cols;
    const int nSourceHeight = m_fullRgbMat.empty() ? m_nAiChnHeigh : m_fullRgbMat.rows;
    const float fWRatio = static_cast<float>(m_nWidth) / nSourceWidth;
    const float fHRatio = static_cast<float>(m_nHeight) / nSourceHeight;

    for (auto &stResult : vecResult)
    {
        Common::RectInfo_S stRectInfo;
        stRectInfo.nX1 = (int)(stResult.fX1 * fWRatio);
        stRectInfo.nY1 = (int)(stResult.fY1 * fHRatio);
        stRectInfo.nX2 = (int)(stResult.fX2 * fWRatio);
        stRectInfo.nY2 = (int)(stResult.fY2 * fHRatio);
        vstRectInfo.push_back(stRectInfo);
    }
    if (vstRectInfo.size())
    {
        send_detectionResult_to_osd(m_nWidth, m_nHeight, vstRectInfo);
    }
    return 0;
}



void CGroup2_Group4Detect::convertBoundaryAndEnable(Alarm::BoundaryDetection_S &stConfig)
{
    if (!stConfig.aRule.empty())
    {
        m_vstCrossRule.clear();
        /* 将配置坐标转换至AI原图分辨率，不修改原始配置 */
        for (const auto &rule : stConfig.aRule)
        {
            bool            bIsInit = false;
            Event::RuleInfo stRule;
            Common::PosF_S  stStartPos = rule.stStartPos;
            Common::PosF_S  stEndPos   = rule.stEndPos;

            if (!stStartPos.ConvertResolution(
                    PIXEL_WIDTH_1920,
                    PIXEL_HEIGHT_1080,
                    m_nAiChnWith,
                    m_nAiChnHeigh) ||
                !stEndPos.ConvertResolution(
                    PIXEL_WIDTH_1920,
                    PIXEL_HEIGHT_1080,
                    m_nAiChnWith,
                    m_nAiChnHeigh))
            {
                continue;
            }

            /* 判断是否设置了有效的警戒线 */
            if (((stStartPos.fX != stEndPos.fX) ||
                 (stStartPos.fY != stEndPos.fY)) &&
                (stStartPos.fX != 0 && stStartPos.fY != 0 && stEndPos.fX != 0 && stEndPos.fY != 0))
            {
                bIsInit = true;
            }

            /* 没有一条有效的警戒线，不使能 */
            if (!bIsInit)
            {
                dlog_debug("ai_app: 边界检测-越界检测警戒线无效");
                stRule.bEnable = false;
            }
            else
            {
                dlog_debug("ai_app: 边界检测-越界检测警戒线有效");
                std::vector<::Event::Point_S> line;
                ::Event::Point_S              stPoint;
                stPoint.nX = stStartPos.fX;
                stPoint.nY = stStartPos.fY;
                line.push_back(stPoint);
                stPoint.nX = stEndPos.fX;
                stPoint.nY = stEndPos.fY;
                line.push_back(stPoint);
                stRule.nSensitivity = rule.nSensitivity;
                // /* 判断是否开启了人体检测 */
                // bool bHasPerson = std::find(rule.aDetectionTarget.begin(), rule.aDetectionTarget.end(), PERSON_DETECT_TARGET) != rule.aDetectionTarget.end();
                // if(!bHasPerson)
                // {
                //     stRule.bEnable = false;
                //     dlog_debug("ai_app:  当前越界检测规则未开启人体检测");
                //     continue;
                // }
                // else
                {
                    stRule.bEnable = true;
                    stRule.lines.push_back(line);
                }
            }
            if (stRule.bEnable)
            {
                PMNMDetectRuleInfo_S stPMNMDetectRuleInfo;

                stPMNMDetectRuleInfo.stRuleInfo         = stRule;
                stPMNMDetectRuleInfo.enCrossDirection   = rule.enCrossDirection;
                stPMNMDetectRuleInfo.veDetectionTargets = rule.aDetectionTarget;
                m_vstCrossRule.push_back(stPMNMDetectRuleInfo);
            }
        }
    }
}

/* 警戒线穿越方向取值:逆行规则携带配置方向(供算法eTripLineType使用);违规变道规则不采集方向*/
static Alarm::CrossDirection_E getLineRuleCrossDirection(const Alarm::DrivingAgainstTrafficRule_S &rule)
{
    return rule.enCrossDirection;
}

static Alarm::CrossDirection_E getLineRuleCrossDirection(const Alarm::IllegalLaneChangeRule_S &rule)
{
    (void)rule;
    return Alarm::CrossDirection_E::CROSS_DIRECTION_INVALID;
}

template <typename T>
void CGroup2_Group4Detect::convertAlertLineToZoneAndIsEnable(T &stConfig, Event::Type_E enType)
{
    if (enType == Event::Type_E::REVERSE_DIRECTION)
    {
        m_vstDrivingAgainstTrafficRule.clear();
    }

    if (!stConfig.aRule.empty())
    {
        /* 将配置坐标转换至AI原图分辨率，不修改原始配置 */
        for (const auto &rule : stConfig.aRule)
        {
            bool              bIsInit = false;
            TrafficRuleInfo_S stRule;
            Common::PosF_S    stStartPos = rule.stStartPos;
            Common::PosF_S    stEndPos   = rule.stEndPos;

            if (!stStartPos.ConvertResolution(
                    PIXEL_WIDTH_1920,
                    PIXEL_HEIGHT_1080,
                    m_nAiChnWith,
                    m_nAiChnHeigh) ||
                !stEndPos.ConvertResolution(
                    PIXEL_WIDTH_1920,
                    PIXEL_HEIGHT_1080,
                    m_nAiChnWith,
                    m_nAiChnHeigh))
            {
                continue;
            }

            /* 判断是否设置了有效的警戒线 */
            if (((stStartPos.fX != stEndPos.fX) ||
                 (stStartPos.fY != stEndPos.fY)) &&
                (stStartPos.fX != 0 && stStartPos.fY != 0 && stEndPos.fX != 0 && stEndPos.fY != 0))
            {
                bIsInit = true;
            }

            /* 没有一条有效的警戒线，不使能 */
            if (!bIsInit)
            {
                dlog_debug("ai_app: 车辆检测-逆行检测/违规变道 警戒线无效");
                stRule.stRuleInfo.bEnable = false;
            }
            else
            {
                dlog_debug("ai_app: 车辆检测-逆行检测/违规变道 警戒线有效");
                std::vector<::Event::Point_S> line;
                ::Event::Point_S              stPoint;
                stPoint.nX = stStartPos.fX;
                stPoint.nY = stStartPos.fY;
                line.push_back(stPoint);
                stPoint.nX = stEndPos.fX;
                stPoint.nY = stEndPos.fY;
                line.push_back(stPoint);
                stRule.stRuleInfo.bEnable      = true;
                stRule.stRuleInfo.nSensitivity = rule.nSensitivity;
                stRule.stRuleInfo.lines.push_back(line);
            }
            if (stRule.stRuleInfo.bEnable)
            {
                if (enType == Event::Type_E::REVERSE_DIRECTION)
                {
                    stRule.enCrossDirection = getLineRuleCrossDirection(rule);
                    m_vstDrivingAgainstTrafficRule.push_back(stRule);
                }
                else
                {
                    m_vstIllegalLaneChangeRule.push_back(stRule);
                }
            }
        }
    }
}

template <typename T>
void CGroup2_Group4Detect::convertResolutionAndEnable(T &stConfig, Event::Type_E enType)
{
    if (!stConfig.aRule.empty())
    {
        /* 是否有任何一个区域初始化成功 */
        // bool bIsInit = false;

        /* 将配置坐标转换至AI原图分辨率，不修改原始配置 */
        for (const auto &rule : stConfig.aRule)
        {
            Event::RuleInfo               stRule;
            std::vector<::Event::Point_S> area;
            /* 判断是否设置了正确的多边形 */
            if (!rule.stRegion.IsValid())
            {
                stRule.bEnable = false;
                dlog_debug("当前多边形区域无效");
                continue;
            }

            bool bVaildPoint = false;
            for (int i = 0; i < 4; ++i)
            {
                const auto &point = rule.stRegion.aPoint[i];

                if (point.fX != 0 || point.fY != 0)
                {
                    bVaildPoint = true;
                    dlog_debug("当前多边形区域有效");
                    break;
                }
            }
            if (!bVaildPoint)
            {
                stRule.bEnable = false;
                dlog_debug("当前多边形区域无效");
                continue;
            }
            else
            {
                stRule.bEnable = true;
            }

            auto stRegion = rule.stRegion;
            if (!stRegion.ConvertResolution(
                    PIXEL_WIDTH_1920,
                    PIXEL_HEIGHT_1080,
                    m_nAiChnWith,
                    m_nAiChnHeigh))
            {
                continue;
            }

            stRule.nSensitivity   = rule.nSensitivity;
            stRule.nTimeThreshold = rule.nTimeThreshold;
            dlog_debug("ai_app:  当前规则获取到 灵敏度[%d] 时间阈值[%d] ", rule.nSensitivity, rule.nTimeThreshold);
            for (const auto &pos : stRegion.aPoint)
            {
                ::Event::Point_S stPoint;
                stPoint.nX = pos.fX;
                stPoint.nY = pos.fY;
                area.push_back(stPoint);
            }
            stRule.areas.push_back(area);
            stRule.enType = enType;

            if (!stRule.bEnable)
            {
                dlog_debug("当前规则无效");
                continue;
            }

            switch (enType)
            {
            case Event::Type_E::INTRUSION: {
                PMNMDetectRuleInfo_S stPMNMDetectRuleInfo;
                stPMNMDetectRuleInfo.stRuleInfo         = stRule;
                stPMNMDetectRuleInfo.veDetectionTargets = rule.aDetectionTarget;
                m_vstIntruRule.push_back(stPMNMDetectRuleInfo);
#if Group2_Group4_Detect_DEBUG
                dlog_debug("=====================打印区域入侵area=================");
                printArea(area);
#endif
                break;
            }
            case Event::Type_E::ENTER_REGION: {
                PMNMDetectRuleInfo_S stPMNMDetectRuleInfo;
                stPMNMDetectRuleInfo.stRuleInfo         = stRule;
                stPMNMDetectRuleInfo.veDetectionTargets = rule.aDetectionTarget;
                m_vstEntryRule.push_back(stPMNMDetectRuleInfo);
#if Group2_Group4_Detect_DEBUG
                dlog_debug("=====================打印进入区域area=================");
                printArea(area);
#endif
                break;
            }
            case Event::Type_E::LEAVE_REGION: {
                PMNMDetectRuleInfo_S stPMNMDetectRuleInfo;
                stPMNMDetectRuleInfo.stRuleInfo         = stRule;
                stPMNMDetectRuleInfo.veDetectionTargets = rule.aDetectionTarget;
                m_vstExitRule.push_back(stPMNMDetectRuleInfo);
#if Group2_Group4_Detect_DEBUG
                dlog_debug("=====================打印离开区域area=================");
                printArea(area);
#endif
                break;
            }

            case Event::Type_E::FENCE_CLIMBING: {
                m_vstFenceClimbingRule.push_back(stRule);
#if Group2_Group4_Detect_DEBUG
                dlog_debug("=====================打印翻越围栏区域area=================");
                printArea(area);
#endif
                break;
            }
            case Event::Type_E::LEAVE_POST: {
                m_vstLeavePostRule.push_back(stRule);
#if Group2_Group4_Detect_DEBUG
                dlog_debug("=====================打印离岗识别区域area=================");
                printArea(area);
#endif
                break;
            }
            case Event::Type_E::PEDESTRIAN_INTRUSION: {
                m_vstPedestrianIntrusionRule.push_back(stRule);
#if Group2_Group4_Detect_DEBUG
                dlog_debug("=====================打印行人闯入区域area=================");
                printArea(area);
#endif
                break;
            }

            case Event::Type_E::EMERGENCY_LANE_OCCUPANCY: {
                PMNMDetectRuleInfo_S stPMNMDetectRuleInfo;
                stPMNMDetectRuleInfo.stRuleInfo         = stRule;
                stPMNMDetectRuleInfo.veDetectionTargets = rule.aDetectionTarget;
                m_vstEmergencyLaneOccupancyRule.push_back(stPMNMDetectRuleInfo);
#if Group2_Group4_Detect_DEBUG
                dlog_debug("=====================打印应急车道区域area=================");
                printArea(area);
#endif
                break;
            }
            case Event::Type_E::NON_MOTOR_VEHICLE_INTRUSION: {
                PMNMDetectRuleInfo_S stPMNMDetectRuleInfo;
                stPMNMDetectRuleInfo.stRuleInfo         = stRule;
                stPMNMDetectRuleInfo.veDetectionTargets = rule.aDetectionTarget;
                m_vstNonMotorVehicleIntrusionRule.push_back(stPMNMDetectRuleInfo);
#if Group2_Group4_Detect_DEBUG
                dlog_debug("=====================打印非机动车闯入区域area=================");
                printArea(area);
#endif
                break;
            }

            default: {
                dlog_info("Unkonw event type %d", enType);
                break;
            }
            }
        }
    }
}

template <typename T>
void CGroup2_Group4Detect::convertGuardAreaAndCheckAlgoEnable(T &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app: 设置停车侦测参数");

    // /* 是否初始化 */
    // bool bIsInit = false;

    if (!stAlgoCfg.aRule.empty())
    {
        /* 将配置坐标转换至AI原图分辨率，不修改原始配置 */
        for (const auto &rule : stAlgoCfg.aRule)
        {
            Event::RuleInfo               stRule;
            std::vector<::Event::Point_S> area;
            /* 判断是否设置了正确的多边形 */
            if (!rule.stRegion.IsValid())
            {
                stRule.bEnable = false;
                dlog_debug("当前多边形区域无效");
                continue;
            }

            bool bVaildPoint = false;
            for (int i = 0; i < 4; ++i)
            {
                const auto &point = rule.stRegion.aPoint[i];
                if (point.fX != 0 || point.fY != 0)
                {
                    bVaildPoint = true;
                    dlog_debug("当前多边形区域有效");
                    break;
                }
            }

            if (!bVaildPoint)
            {
                stRule.bEnable = false;
                dlog_debug("当前多边形区域无效");
                continue;
            }
            else
            {
                stRule.bEnable = true;
            }

            auto stRegion = rule.stRegion;
            if (!stRegion.ConvertResolution(
                    PIXEL_WIDTH_1920,
                    PIXEL_HEIGHT_1080,
                    m_nAiChnWith,
                    m_nAiChnHeigh))
            {
                continue;
            }

            stRule.nSensitivity   = rule.nSensitivity;
            stRule.nTimeThreshold = rule.nTimeThreshold;

            dlog_debug("ai_app:  当前规则获取到 灵敏度[%d]", stRule.nSensitivity);
            for (const auto &pos : stRegion.aPoint)
            {
                ::Event::Point_S stPoint;
                stPoint.nX = pos.fX;
                stPoint.nY = pos.fY;
                area.push_back(stPoint);
            }
            stRule.areas.push_back(area);
            stRule.enType = enType;

            switch (enType)
            {
            case Event::Type_E::PARKING_DETECT: {
                m_vstIllegalParkingRule.push_back(stRule);
#if Group2_Group4_Detect_DEBUG
                dlog_debug("=====================打印违停区域area=================");
                printArea(area);
#endif
                break;
            }
            default: {
                dlog_info("Unkonw event type %d", enType);
                break;
            }
            }
        }
    }
}

void CGroup2_Group4Detect::convertCrowdGatherAndEnable(Alarm::CrowdGathering_S &stAlgoCfg, Event::Type_E enType)
{
    dlog_debug("ai_app: 设置人员聚集侦测参数");

    if (!stAlgoCfg.aRule.empty())
    {
        /* 将配置坐标转换至AI原图分辨率，不修改原始配置 */
        for (const auto &rule : stAlgoCfg.aRule)
        {
            Event::RuleInfo               stRule;
            std::vector<::Event::Point_S> area;
            /* 判断是否设置了正确的多边形 */
            if (!rule.stRegion.IsValid())
            {
                stRule.bEnable = false;
                dlog_debug("当前多边形区域无效");
                continue;
            }

            bool bVaildPoint = false;
            for (int i = 0; i < 4; ++i)
            {
                const auto &point = rule.stRegion.aPoint[i];
                if (point.fX != 0 || point.fY != 0)
                {
                    bVaildPoint = true;
                    dlog_debug("当前多边形区域有效");
                    break;
                }
            }

            if (!bVaildPoint)
            {
                stRule.bEnable = false;
                dlog_debug("当前多边形区域无效");
                continue;
            }
            else
            {
                stRule.bEnable = true;
            }

            auto stRegion = rule.stRegion;
            if (!stRegion.ConvertResolution(
                    PIXEL_WIDTH_1920,
                    PIXEL_HEIGHT_1080,
                    m_nAiChnWith,
                    m_nAiChnHeigh))
            {
                continue;
            }

            stRule.nSensitivity   = rule.nObjectOccup;
            stRule.nTimeThreshold = 0;
            stRule.enType         = enType;
            dlog_debug("ai_app:  当前规则获取到 灵敏度[%d]", stRule.nSensitivity);
            for (const auto &pos : stRegion.aPoint)
            {
                ::Event::Point_S stPoint;
                stPoint.nX = pos.fX;
                stPoint.nY = pos.fY;
                area.push_back(stPoint);
            }
            stRule.areas.push_back(area);

            m_vstCrowdGatheringDetRule.push_back(stRule);
#if Group2_Group4_Detect_DEBUG
            dlog_debug("=====================打印人员聚集区域area=================");
            printArea(area);
#endif
        }
    }
}

