/**
 * @Author: xushou
 * @Date: 2026-11-05
 * @Description: 区域计数处理器声明（区域内目标计数+时间持续判定）
 */
#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

#include <opencv2/opencv.hpp>

#include "event_define.h"       /* Event::Type */
#include "algorithm_define.hpp" /* TrackedTarget_S */

/* 区域计数判定规则 */
typedef struct _RegionCountRule_S_
{
    int nRuleId = -1;                   /* <0 时 setRules 按序分配 */
    bool bEnable = true;                /* 规则启用状态 */
    std::vector<cv::Point> vecPolygon;  /* 多边形区域（AI帧坐标系） */
    unsigned int nTargetCount = 5;      /* 目标数量阈值 */
} RegionCountRule_S;

/* 触发结果 */
typedef struct _RegionCountTrigger_S_
{
    Event::Type enEventType = Event::Type::UNKNOWN;
    int nRuleId = -1;
    int64_t nDurationMs = 0;            /* 达到人数阈值的持续毫秒数 */
    unsigned int nTargetCount = 0;      /* 区域内实际目标数量 */
    unsigned int nThreshold = 0;        /* 触发阈值（目标数量） */
} RegionCountTrigger_S;

/**
 * @brief  : 区域计数处理器
 * @note   : 纯判定组件，无配置无报警，由调用方驱动；
 *           统计区域内目标数量，达到阈值并持续指定时间后触发
 */
class CRegionCountProcessor
{
public:
    explicit CRegionCountProcessor(Event::Type enEventType);
    ~CRegionCountProcessor();

    /* 规则整体替换 */
    void setRules(const std::vector<RegionCountRule_S> &vecRules);

    /* 清空状态 */
    void reset();

    /**
     * @brief   : 一帧跟踪目标 → 达阈值计数事件
     * @note    : nTimestampMs 与跟踪环节同源且单调不减；无规则时清空输出返回
     */
    int process(int64_t nTimestampMs,
                const std::vector<TrackedTarget_S> &vecTracked,
                std::vector<RegionCountTrigger_S> &vecTriggers);

private:
    /* 几何计算工具函数 */
    static bool isRectIntersectingPolygon(const TrackedTarget_S& target, const std::vector<cv::Point>& polygon);

private:
    Event::Type m_enEventType;
    std::mutex m_mutexRules;                      /* 保护规则和区域计时状态 */
    std::vector<RegionCountRule_S> m_vecRules;

    /* 每个规则的触发时间戳（首次达到阈值的时刻） */
    std::map<int, int64_t> m_mapRuleFirstTriggerTime;
};
