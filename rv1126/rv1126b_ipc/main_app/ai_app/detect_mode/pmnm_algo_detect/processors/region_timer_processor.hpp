/**
 * @FilePath     : RV1126b/rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/processors/region_timer_processor.hpp
 * @Date         : 2026-11-9
 * @Description  : 区域计时处理器实现（多类别目标区域内持续停留判定）
 */

#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

#include <opencv2/opencv.hpp>

#include "event_define.h"       /* Event::Type */
#include "algorithm_define.hpp" /* TrackedTarget_S */

/* 区域计时判定规则 */
typedef struct _RegionTimerRule_S_
{
    int nRuleId = -1;                      /* <0 时 setRules 按序分配 */
    std::vector<cv::Point2f> vecPolygon;   /* 多边形区域（AI帧坐标系） */
    unsigned int nTimeThresholdSec = 0;    /* 区域内持续时间阈值（秒） */
    unsigned int nSensitivity = 50;        /* [1,100] 反向映射置信度门槛 */
    std::vector<int> vecDetectionTargets;  /* 0-人 1-机动车 2-非机动车 */
} RegionTimerRule_S;

/* 区域计时触发结果 */
typedef struct _RegionTimerTrigger_S_
{
    Event::Type enEventType = Event::Type::UNKNOWN;
    int nRuleId = -1;
    int64_t nTimestampMs = 0;
    int nClassId = -1;
    int nTrackId = -1;
    float fConfidence = 0.0f;
    float fX1 = 0.0f, fY1 = 0.0f, fX2 = 0.0f, fY2 = 0.0f;
    int64_t nDurationMs = 0;
} RegionTimerTrigger_S;

/**
 * @brief  : 区域计时处理器
 * @note   : 纯判定组件，无配置无报警，由算法线程串行驱动；
 *           目标底边中心点进入区域并持续达到时间阈值后，持续输出触发结果。
 *           事件类型由构造注入，一个事件一个实例；供区域入侵/行人闯入/
 *           非机动车闯入/应急车道占用等"区域 + 类别 + 持续时间"类事件复用
 */
class CRegionTimerProcessor
{
public:
    explicit CRegionTimerProcessor(Event::Type enEventType);
    ~CRegionTimerProcessor();

    /* 规则整体替换（区域几何变更时调用方应先 reset()） */
    void setRules(const std::vector<RegionTimerRule_S> &vecRules);

    /* 清空全部目标判定状态 */
    void reset();

    /**
     * @brief   : 一帧分类跟踪目标 → 达阈值区域计时事件
     * @note    : 外层下标为类别ID；nTimestampMs 必须单调不减
     */
    int process(int64_t nTimestampMs,
                const std::vector<std::vector<TrackedTarget_S>> &vecTrackedByClass,
                std::vector<RegionTimerTrigger_S> &vecTriggers);

private:
    /* 跟踪ID按类别独立分配，状态键必须同时包含类别和ID */
    typedef struct _TargetKey_S_
    {
        int nClassId = -1;
        int nTrackId = -1;

        bool operator<(const _TargetKey_S_ &stOther) const
        {
            return nClassId < stOther.nClassId ||
                   (nClassId == stOther.nClassId && nTrackId < stOther.nTrackId);
        }
    } TargetKey_S;

    /* 目标×规则 的区域计时状态 */
    typedef struct _RuleState_S_
    {
        bool bInRegion = false;
        int64_t nEnterMs = 0;
    } RuleState_S;

    typedef struct _TargetState_S_
    {
        int64_t nLastSeenMs = 0;
        std::map<int, RuleState_S> mapRuleState; /* 规则ID → 状态 */
    } TargetState_S;

    static float sensitivityToConfidence(unsigned int nSensitivity);
    static bool isDetectionTargetEnabled(const RegionTimerRule_S &stRule, int nClassId);
    static bool pointInPolygon(float fX, float fY, const std::vector<cv::Point2f> &vecPolygon);

private:
    Event::Type m_enEventType;
    std::mutex m_mutexRules;                       /* setRules 可能来自配置线程 */
    std::vector<RegionTimerRule_S> m_vecRules;
    std::map<TargetKey_S, TargetState_S> m_mapTargets;
};
