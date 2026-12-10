/**
 * @FilePath     : RV1126b/rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/sub_detectors/intrusion_sub_detector.hpp
 * @Date         : 2026-11-9
 * @Description  : 区域入侵检测子检测器实现
 */

#pragma once

#include <mutex>
#include <utility>
#include <vector>

#include <opencv2/opencv.hpp>

#include "algorithm.hpp"
#include "algorithm_define.hpp"
#include "region_timer_processor.hpp"

class CIntrusionSubDetector
{
public:
    CIntrusionSubDetector();
    ~CIntrusionSubDetector();

    /* 结合算法总开关读取业务规则，并转换到AI帧坐标系 */
    void updateConfig(bool bEnable);

    /* 输入当前帧与PMNM分类跟踪结果，内部完成判定并驱动报警 */
    int process(const cv::Mat &rgbMat,
                const std::vector<std::vector<TrackedTarget_S>> &vecTrackedByClass,
                int nChannel);

private:
    CRegionTimerProcessor m_processor;
    bool m_bEnable = false;
    std::mutex m_mutex; /* 同时串行化配置更新与处理器状态访问 */
    CAlarmStateMachine m_stateMachine;
};
