/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/sub_detectors/vehicle_plate_sub_detector.hpp
 * @Date         : 2026-11-12
 * @Description  : 机动车属性+车牌识别子处理器（推理内核复用 algorithm_mode 纯组件，跟踪目标去重）
 */

#pragma once

#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <opencv2/opencv.hpp>

#include "alarm_define.h"        /* Alarm::MotorVehicleDetection_S / MotorvehicleAlarmInfo_S 等 */
#include "algorithm.hpp"        /* CAlarmStateMachine */
#include "algorithm_define.hpp" /* TrackedTarget_S */

/* 车牌识别纯组件（algorithm_mode/license_plate），仅持有指针，前置声明 */
class CLicensePlateModel;

/* 机动车属性纯组件（algorithm_mode/vehicle_attribute），仅持有指针，前置声明 */
class CVehicleAttributeModel;

/* 车牌颜色字符串 → TVSDK 车牌颜色码（黑色0/蓝色1/绿色2/白色3/黄色4，与原逻辑一致） */
static constexpr unsigned int PLATE_COLOR_BLACK = 0;
static constexpr unsigned int PLATE_COLOR_BLUE  = 1;
static constexpr unsigned int PLATE_COLOR_GREEN = 2;
static constexpr unsigned int PLATE_COLOR_WHITE = 3;
static constexpr unsigned int PLATE_COLOR_YELLOW = 4;

/**
 * @brief  : 帧内单目标车牌收集结果（PLATE 事件 payload 与 OSD 使用）
 */
struct PlateCollect_S
{
    bool bDetected = false;          /* 是否检出车牌 */
    std::string strPlateNumber;      /* 首个带号车牌号（优先带号，否则首个车牌框的车牌号） */
    std::string strPlateColor;      /* 对应车牌颜色 */
    cv::Rect stVehicleRoi;           /* 对应车辆原始检测框（外扩前，全帧坐标） */
    std::vector<Common::RectInfo_S> vecPlateRects; /* 本目标全部车牌框（全帧坐标，OSD 用） */
};

/**
 * @brief  : 机动车属性+车牌识别子处理器（车牌与车辆属性合并处理：车牌框参与属性小图裁剪）
 * @note   : 输入为 PMNM 检测+跟踪的机动车目标（AI 帧坐标系），内部完成：
 *           1. 候选筛选：车牌候选（开关+置信度0.6，与原逻辑一致无区域过滤）或
 *              属性候选（开关+置信度+区域过滤）；
 *           2. 车牌识别对候选每帧重跑、不去重（未识别出的目标下帧继续尝试，与原逻辑一致）；
 *              跟踪 ID 去重仅作用于车辆属性分析（同一目标持续在画面内只分析一次）；
 *           3. 车辆框外扩 1.25 后送车牌组件（检出车牌号/车牌框/颜色）；
 *           4. 有车牌时属性小图用车牌框，否则用外扩车辆框（与原逻辑一致）；
 *           5. 车辆属性推理后上传：联动勾选"上传SD卡"时才抓图落盘/入库/AC 推送(2526)，
 *              TVSDK 二进制直推不受该字段影响；
 *           6. MOTORVEHICLE_ATTRIBUTE / PLATE_NUMBER 双事件状态机
 *              （开始/结束走 CEventLinkage，PLATE 事件带车牌号/颜色/车型 payload）；
 *           7. 过滤后车辆框与车牌框上报 OSD。
 *           移植自 group2_group4_detect 车牌+车辆属性链路（licensePlateDetectProcess /
 *           motorvehicleAttributeAnalysis / pushMotorvehicleCaptureInfo /
 *           pushMotorvehicleCaptureInfoToTvSdk）。
 */
class CVehiclePlateSubDetector
{
public:
    CVehiclePlateSubDetector();
    ~CVehiclePlateSubDetector();

    /* 结合算法总开关读取配置：车辆属性（MotorVehicleDetection_S）+ 车牌（LicensePlateCognitionDetection_S） */
    void updateConfig(bool bEnableVehicle, bool bEnablePlate);

    /**
     * @brief   : 处理一帧机动车目标（run 线程驱动）
     * @param    {cv::Mat &} rgbMat：AI 帧 RGB 图
     * @param    {std::vector<TrackedTarget_S>} &vecTrackedTarget：跟踪的机动车目标
     * @param    {int} nChannel：通道号
     */
    int process(const cv::Mat &rgbMat,
                const std::vector<TrackedTarget_S> &vecTrackedTarget,
                int nChannel);

private:
    /* lazy 初始化车牌/车辆属性纯组件（run 线程内调用，失败可重试） */
    bool initPlateComponent();
    bool initVehicleComponent();

    /* 释放纯组件（仅析构调用） */
    void unInitComponents();

    /* 单目标分析：外扩/车牌识别/（bDoVehicleAttribute 时）属性推理/上传；返回是否检出车牌，
       车型经 nVehicleType 带出，属性推理成功经 bVehicleAttributeDone 带出；
       序号经引用回写，存图成功才递增（与原逻辑一致） */
    bool analyzeTarget(const cv::Mat &rgbMat,
                       const TrackedTarget_S &stTarget,
                       int nChannel,
                       int &nSeq,
                       int &nVehicleType,
                       PlateCollect_S &stPlateCollect,
                       bool bDoVehicleAttribute,
                       bool &bVehicleAttributeDone);

    /* AC 推送机动车抓拍信息（2526）：入库 + TaskPublish */
    void pushMotorvehicleCaptureInfo(const std::string &strFullPicture,
                                     const std::string &strTargetPicture,
                                     const std::string &strLicensePlateNumber,
                                     const Alarm::MotorvehicleAlarmInfo_S &stAlarmInfo);

#ifdef ENABLE_TVSDK_SRC
    /* TVSDK 二进制直推机动车抓拍（内存编码，不依赖 SD 卡，不受"上传SD卡"联动影响） */
    void pushMotorvehicleCaptureInfoToTvSdk(const cv::Mat &rgbMat,
                                            const cv::Rect &stTargetRect,
                                            const std::string &strLicensePlateNumber,
                                            const Alarm::MotorvehicleAlarmInfo_S &stAlarmInfo,
                                            int nChannel);
#endif

    /* 过滤后的车辆框上报 OSD */
    void sendBoxesToOsd(const std::vector<TrackedTarget_S> &vecFiltered);

    /* 车牌框上报 OSD */
    void sendPlateBoxesToOsd(const std::vector<Common::RectInfo_S> &vstPlateRect);

private:
    /* 车牌识别纯组件实例（推理内核，run 线程 lazy init） */
    CLicensePlateModel *m_pPlateComponent = nullptr;

    /* 机动车属性纯组件实例（推理内核，run 线程 lazy init） */
    CVehicleAttributeModel *m_pVehicleComponent = nullptr;

    /* 属性组件输入尺寸缓存（init 成功后填充） */
    int m_nVehicleInputWidth  = 192;
    int m_nVehicleInputHeight = 256;

    /* 配置快照（updateConfig 写，process 读，互斥保护） */
    std::mutex m_mutex;
    bool m_bVehicleEnable   = false;  /* 机动车属性识别总开关 */
    bool m_bPlateEnable     = false;  /* 车牌识别总开关 */
    bool m_bUploadSdCard    = false;  /* 车辆属性联动勾选"上传SD卡" */
    float m_fVehicleThreshold = 0.5f; /* 属性置信度阈值（灵敏度映射） */
    float m_fPlateThreshold   = 0.5f; /* 车牌检测置信度阈值（灵敏度映射） */
    Alarm::Region_S m_stVehicleRegion; /* 属性规则区域（1920x1080 基准，同 AI 帧坐标系） */

    /* 已做车辆属性分析的目标跟踪 ID（仅属性分析去重；超限清空防长期增长） */
    std::set<int> m_setVehicleAnalyzedTrackIds;

    /* 报警状态机：MOTORVEHICLE_ATTRIBUTE / PLATE_NUMBER 事件开始/结束 */
    CAlarmStateMachine m_vehicleStateMachine;
    CAlarmStateMachine m_plateStateMachine;

    /* 当前帧抓图信息（每次 process 重置；同帧大图只存一次） */
    std::string m_strDate;
    std::string m_strTimestamp;
    std::string m_strFullPicture;
};
