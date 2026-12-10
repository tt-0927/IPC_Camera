/**
 * @Author: xushou
 * @Date: 2026-11-05
 * @Description: 区域计数处理器声明（区域内目标计数+时间持续判定）
 */

#include "region_count_processor.hpp"

#include <algorithm>
#include <unistd.h>

#include "dlog.h"

/* 持续时间阈值（毫秒） */
#define REGION_COUNT_DURATION_THRESHOLD_MS (1000)

CRegionCountProcessor::CRegionCountProcessor(Event::Type enEventType)
    : m_enEventType(enEventType)
{
}

CRegionCountProcessor::~CRegionCountProcessor()
{
}

void CRegionCountProcessor::setRules(const std::vector<RegionCountRule_S> &vecRules)
{
    std::vector<RegionCountRule_S> vecNewRules = vecRules;
    for (size_t i = 0; i < vecNewRules.size(); ++i)
    {
        if (vecNewRules[i].nRuleId < 0)
        {
            vecNewRules[i].nRuleId = static_cast<int>(i);
        }
    }

    dlog_info("REGION_COUNT: 事件[%d] 下发规则数=%zu",
              static_cast<int>(m_enEventType), vecNewRules.size());

    std::lock_guard<std::mutex> lock(m_mutexRules);
    m_vecRules = vecNewRules;
    m_mapRuleFirstTriggerTime.clear();
}

void CRegionCountProcessor::reset()
{
    std::lock_guard<std::mutex> lock(m_mutexRules);
    m_mapRuleFirstTriggerTime.clear();
}

int CRegionCountProcessor::process(int64_t nTimestampMs,
                                    const std::vector<TrackedTarget_S> &vecTracked,
                                    std::vector<RegionCountTrigger_S> &vecTriggers)
{
    vecTriggers.clear();

    /* 规则与计时状态共享同一把锁 */
    std::lock_guard<std::mutex> lock(m_mutexRules);

    if (m_vecRules.empty())
    {
        m_mapRuleFirstTriggerTime.clear();
        return 0;
    }

    /* 遍历各区域，独立维护计时状态 */
    for (const auto &stRule : m_vecRules)
    {
        if (!stRule.bEnable || stRule.vecPolygon.size() < 3)
        {
            m_mapRuleFirstTriggerTime[stRule.nRuleId] = 0;
            continue;
        }

        /* 统计区域内目标数量（目标框与区域相交计数） */
        unsigned int nTargetCount = 0;
        for (const auto &target : vecTracked)
        {
            if (isRectIntersectingPolygon(target, stRule.vecPolygon))
            {
                nTargetCount++;
            }
        }

        if (nTargetCount > 0 && access("/printAlgoResults", F_OK) == 0)
        {
            dlog_info("REGION_COUNT: 事件[%d] 区域[%d] 计数=%u 阈值=%u",
                      static_cast<int>(m_enEventType), stRule.nRuleId,
                      nTargetCount, stRule.nTargetCount);
        }

        /* 判断该区域是否达到人数阈值 */
        if (nTargetCount >= stRule.nTargetCount)
        {
            /* 首次达到阈值，记录时间戳 */
            if (m_mapRuleFirstTriggerTime[stRule.nRuleId] == 0)
            {
                m_mapRuleFirstTriggerTime[stRule.nRuleId] = nTimestampMs;
                if (access("/printAlgoResults", F_OK) == 0)
                {
                    dlog_info("REGION_COUNT: 事件[%d] 区域[%d] 人数达到阈值，开始计时",
                              static_cast<int>(m_enEventType), stRule.nRuleId);
                }
            }

            /* 持续超过1秒才触发 */
            if (nTimestampMs - m_mapRuleFirstTriggerTime[stRule.nRuleId] > REGION_COUNT_DURATION_THRESHOLD_MS)
            {
                RegionCountTrigger_S stTrigger;
                stTrigger.enEventType = m_enEventType;
                stTrigger.nRuleId = stRule.nRuleId;
                stTrigger.nDurationMs = nTimestampMs - m_mapRuleFirstTriggerTime[stRule.nRuleId];
                stTrigger.nTargetCount = nTargetCount;
                stTrigger.nThreshold = stRule.nTargetCount;
                vecTriggers.push_back(stTrigger);

                if (access("/printAlgoResults", F_OK) == 0)
                {
                    dlog_info("REGION_COUNT: 事件[%d] 区域[%d] 触发 人数=%u 阈值=%u 持续=%.1fs",
                              static_cast<int>(m_enEventType), stTrigger.nRuleId,
                              stTrigger.nTargetCount, stTrigger.nThreshold,
                              stTrigger.nDurationMs / 1000.0);
                }
            }
        }
        else
        {
            /* 目标数量不足，重置该规则计时 */
            m_mapRuleFirstTriggerTime[stRule.nRuleId] = 0;
        }

    }

    return 0;
}

/* ========================= 几何计算工具函数 ========================= */

bool CRegionCountProcessor::isRectIntersectingPolygon(
    const TrackedTarget_S& target,
    const std::vector<cv::Point>& polygon)
{
    /* 构建目标检测框的四个顶点 */
    const int nX1 = static_cast<int>(target.fX1);
    const int nY1 = static_cast<int>(target.fY1);
    const int nX2 = static_cast<int>(target.fX2);
    const int nY2 = static_cast<int>(target.fY2);

    /* 构建矩形多边形 */
    std::vector<cv::Point> rectPolygon = {
        cv::Point(nX1, nY1),
        cv::Point(nX2, nY1),
        cv::Point(nX2, nY2),
        cv::Point(nX1, nY2)
    };

    /* 1. 点数检查 */
    if (rectPolygon.size() < 3 || polygon.size() < 3)
    {
        return false;
    }

    /* 2. 面积检查（避免退化多边形） */
    if (cv::contourArea(rectPolygon) < 1e-6 || cv::contourArea(polygon) < 1e-6)
    {
        return false;
    }

    /* 3. 检查并转换为凸多边形 */
    std::vector<cv::Point> convex1 = rectPolygon;
    std::vector<cv::Point> convex2 = polygon;

    if (!cv::isContourConvex(rectPolygon))
    {
        cv::convexHull(rectPolygon, convex1);
        if (convex1.size() < 3 || cv::contourArea(convex1) < 1e-6)
        {
            return false;
        }
    }

    if (!cv::isContourConvex(polygon))
    {
        cv::convexHull(polygon, convex2);
        if (convex2.size() < 3 || cv::contourArea(convex2) < 1e-6)
        {
            return false;
        }
    }

    /* 4. 使用 OpenCV 的凸多边形相交检测 */
    try
    {
        /* 返回相交面积，避免误把 OpenCV 输出的脏点当成交集 */
        return cv::intersectConvexConvex(convex1, convex2, cv::noArray()) > 0.0f;
    }
    catch (const cv::Exception& e)
    {
        /* 记录错误但程序不崩溃 */
        return false;
    }
}
