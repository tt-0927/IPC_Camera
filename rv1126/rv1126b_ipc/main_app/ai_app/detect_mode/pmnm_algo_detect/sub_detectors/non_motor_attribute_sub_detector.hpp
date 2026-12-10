/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/sub_detectors/non_motor_attribute_sub_detector.hpp
 * @Date         : 2026-11-12
 * @Description  : 非机动车属性分析子处理器（推理内核复用 algorithm_mode 纯组件，跟踪目标去重）
 */

#pragma once

#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <opencv2/opencv.hpp>

#include "alarm_define.h"        /* Alarm::NonMotorVehicleDetection_S / NonMotorvehicleAlarmInfo_S */
#include "algorithm.hpp"        /* CAlarmStateMachine */
#include "algorithm_define.hpp" /* TrackedTarget_S */

/* 非机动车属性纯组件（algorithm_mode/non_motor_attribute），仅持有指针，前置声明 */
class CNonMotorAttributeModel;

/**
 * @brief  : 非机动车属性分析子处理器
 * @note   : 输入为 PMNM 检测+跟踪的非机动车目标（AI 帧坐标系），内部完成：
 *           1. 置信度/区域过滤（NonMotorVehicleDetection_S 灵敏度与区域）；
 *           2. 跟踪 ID 去重（同一目标持续在画面内只分析一次）；
 *           3. 抓拍框向上外扩（保留骑行人上半身）后裁剪缩放，调用纯组件推理；
 *           4. 结果上传：联动勾选"上传SD卡"时才抓图落盘/入库/AC 推送(2527)，
 *              TVSDK 二进制直推不受该字段影响；
 *           5. NONMOTORVEHICLE_ATTRIBUTE 事件状态机（开始/结束走 CEventLinkage）；
 *           6. 过滤后目标框上报 OSD。
 *           移植自 group2_group4_detect 非机动车属性链路（nonMotorvehicleAttributeAnalysis /
 *           pushNonMotorvehicleCaptureInfo / pushNonMotorvehicleCaptureInfoToTvSdk）。
 */
class CNonMotorAttributeSubDetector
{
public:
    CNonMotorAttributeSubDetector();
    ~CNonMotorAttributeSubDetector();

    /* 结合算法总开关读取 NonMotorVehicleDetection_S 配置（区域/灵敏度/联动），转换判定参数 */
    void updateConfig(bool bEnable);

    /**
     * @brief   : 处理一帧非机动车目标（run 线程驱动）
     * @param    {cv::Mat &} rgbMat：AI 帧 RGB 图
     * @param    {std::vector<TrackedTarget_S>} &vecTrackedTarget：跟踪的非机动车目标
     * @param    {int} nChannel：通道号
     */
    int process(const cv::Mat &rgbMat,
                const std::vector<TrackedTarget_S> &vecTrackedTarget,
                int nChannel);

private:
    /* lazy 初始化纯组件（run 线程内调用，失败可重试），成功后缓存输入尺寸 */
    bool initComponent();

    /* 释放纯组件（仅析构调用） */
    void unInitComponent();

    /* 单目标分析：外扩/裁剪/缩放/推理/上传（含 SD 抓图与 TVSDK 直推）；序号经引用回写，存图成功才递增（与原逻辑一致） */
    void analyzeTarget(const cv::Mat &rgbMat,
                       const TrackedTarget_S &stTarget,
                       int nChannel,
                       int &nSeq);

    /* AC 推送非机动车抓拍信息（2527）：入库 + TaskPublish */
    void pushNonMotorvehicleCaptureInfo(const std::string &strFullPicture,
                                        const std::string &strTargetPicture,
                                        const Alarm::NonMotorvehicleAlarmInfo_S &stAlarmInfo);

#ifdef ENABLE_TVSDK_SRC
    /* TVSDK 二进制直推非机动车抓拍（内存编码，不依赖 SD 卡，不受"上传SD卡"联动影响） */
    void pushNonMotorvehicleCaptureInfoToTvSdk(const cv::Mat &rgbMat,
                                               const cv::Mat &matTargetBgr,
                                               const cv::Rect &stTargetRect,
                                               const Alarm::NonMotorvehicleAlarmInfo_S &stAlarmInfo,
                                               int nChannel);
#endif

    /* 过滤后的目标框上报 OSD */
    void sendBoxesToOsd(const std::vector<TrackedTarget_S> &vecFiltered);

private:
    /* 纯组件实例（推理内核，run 线程 lazy init） */
    CNonMotorAttributeModel *m_pComponent = nullptr;

    /* 组件输入尺寸缓存（init 成功后填充） */
    int m_nInputWidth  = 192;
    int m_nInputHeight = 256;

    /* 配置快照（updateConfig 写，process 读，互斥保护） */
    std::mutex m_mutex;
    bool m_bEnable        = false;  /* 非机动车属性识别总开关 */
    bool m_bUploadSdCard  = false;  /* 联动勾选"上传SD卡" */
    float m_fThreshold    = 0.5f;   /* 置信度阈值（灵敏度映射） */
    Alarm::Region_S m_stRegion;     /* 规则区域（1920x1080 基准，同 AI 帧坐标系） */

    /* 已分析目标跟踪 ID（去重；超限清空防长期增长） */
    std::set<int> m_setAnalyzedTrackIds;

    /* 报警状态机：NONMOTORVEHICLE_ATTRIBUTE 事件开始/结束 */
    CAlarmStateMachine m_stateMachine;

    /* 当前帧抓图信息（每次 process 重置；同帧大图只存一次） */
    std::string m_strDate;
    std::string m_strTimestamp;
    std::string m_strFullPicture;
};
