/**
 * @FilePath     : RV1126b/rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/sub_detectors/pedestrian_intrusion_sub_detector.hpp
 * @Date         : 2026-11-10
 * @Description  : 行人闯入检测子检测器（复用 CRegionTimerProcessor，仅检测人目标）
 */

#pragma once

#include <mutex>
#include <vector>

#include <opencv2/opencv.hpp>

#include "algorithm.hpp"
#include "algorithm_define.hpp"
#include "region_timer_processor.hpp"

class CPedestrianIntrusionSubDetector
{
public:
    CPedestrianIntrusionSubDetector();
    ~CPedestrianIntrusionSubDetector();

    /* 结合算法总开关读取业务规则，并转换到AI帧坐标系 */
    void updateConfig(bool bEnable);

    /* 输入当前帧与PMNM分类跟踪结果，内部完成判定并驱动报警 */
    int process(const cv::Mat &rgbMat,
                const std::vector<std::vector<TrackedTarget_S>> &vecTrackedByClass,
                int nChannel);

private:
    CRegionTimerProcessor m_processor;
    bool m_bEnable = false;
    std::mutex m_mutex;
    CAlarmStateMachine m_stateMachine;
};
