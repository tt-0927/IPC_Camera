/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/sub_detectors/passage_count_sub_detector.hpp
 * @Date         : 2026-12-04
 * @Description  : 行人进出计数子检测器（复用 PMNM 人框与 Tracker，跨线计数，人流统计上报）
 */

#pragma once

#if CAP_AI_PEOPLE_STATISTICS

#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <opencv2/opencv.hpp>

#include "alarm_define.h"
#include "algorithm_define.hpp"
#include "event_statistics_tvsdk_reporter.h"

/**
 * @brief  : 行人进出统计子检测器
 * @note   : 复用 pmnm_algo_detect 的人框跟踪结果（vecTracked[PMNM_CLASS_PERSON]），
 *           以目标框底边中点（脚点）做规则线跨线判定，按配置方向累计进入/离开人数，
 *           按周期或跨线即时通过 TVSDK 统计通道上报。
 *           判定语义：A->B 与 B->A 由规则线起点 A、终点 B 决定；
 *           BOTH_WAYS 时 A->B 计进入、B->A 计离开；单方向时只统计配置方向。
 */
class CPassageCountSubDetector
{
public:
    CPassageCountSubDetector();
    ~CPassageCountSubDetector();

    /**
     * @brief   : 更新配置（拉取 PeopleFlowStatistics_S，重建规则线与区域）
     * @param    {bool} bEnable：算法总开关
     * @note    : 配置变化时清空轨迹状态，避免旧轨迹跨新线产生伪计数
     */
    void updateConfig(bool bEnable);

    /**
     * @brief   : 单帧处理
     * @param    {cv::Mat} &rgbMat：当前帧 RGB 图（跟踪结果坐标系）
     * @param    {std::vector<std::vector<TrackedTarget_S>>} &vecTrackedByClass：按类别分组的跟踪结果
     * @param    {int} nChannel：通道号
     * @return   {int} 0：成功
     */
    int process(const cv::Mat &rgbMat,
                const std::vector<std::vector<TrackedTarget_S>> &vecTrackedByClass,
                int nChannel);

    /**
     * @brief   : 立即清零统计结果与轨迹状态（保留配置）
     */
    void clearStatistics();

private:
    /* 单目标轨迹状态 */
    struct TrackState_S
    {
        cv::Point2f stLastFoot;                 /* 上一帧脚点 */
        bool bHasLast = false;                  /* 是否已有历史位置 */
        int nLastSide = 0;                      /* 上一帧相对规则线符号 -1/0/1 */
        int64_t llLastUpdateMs = 0;             /* 最后更新（monotonic ms） */
        int64_t llCooldownUntilMs = 0;          /* 计数冷却截止（monotonic ms） */
    };

    /* 待上报目标快照 */
    struct PendingTarget_S
    {
        int nTrackId = -1;
        bool bEnter = true;                     /* true：进入 false：离开 */
        int nDirection = 0;                     /* 跨线方向 Alarm::CrossDirection_E */
        cv::Rect2f stRect;                      /* 目标框（帧坐标） */
        int64_t llTimestampMs = 0;              /* wall clock ms */
    };

    /* 配置坐标（1920x1080） */
    void buildGeometry();
    /* 清理超时轨迹 */
    void cleanupExpiredTracks(int64_t llMonoMs);
    /* 定时清零检查 */
    void maybeTimedReset(int64_t llWallMs);
    /* 组装并上报统计报告 */
    void emitReport(int nChannel, int64_t llWallMs, bool bForce);

    /* 规则线叉积值 */
    static float crossValue(const cv::Point2f &stA, const cv::Point2f &stB, const cv::Point2f &stP);
    /* 点相对规则线符号，带距离 epsilon */
    static int sideOf(const cv::Point2f &stP, const cv::Point2f &stA, const cv::Point2f &stB);
    /* 两条线段是否严格相交（端点落在线上不算） */
    static bool segmentsStrictlyIntersect(const cv::Point2f &p1, const cv::Point2f &p2,
                                          const cv::Point2f &p3, const cv::Point2f &p4);

private:
    std::mutex m_mutex;
    bool m_bEnable = false;

    /* 配置 */
    Alarm::PeopleFlowStatistics_S m_stCfg;

    /* 规则线（帧坐标） */
    cv::Point2f m_stLineStart;
    cv::Point2f m_stLineEnd;
    /* 检测区域多边形（帧坐标，空=不做区域过滤） */
    std::vector<cv::Point2f> m_vecRegionPts;
    /* 置信度门槛（灵敏度反向映射） */
    float m_fConfidenceThreshold = 0.5f;

    /* 轨迹状态 */
    std::unordered_map<int, TrackState_S> m_mapTracks;

    /* 统计累计 */
    uint32_t m_nEnterCount = 0;
    uint32_t m_nLeaveCount = 0;
    uint32_t m_nCurrentStay = 0;
    uint32_t m_nReportSeq = 0;
    int64_t m_llLastReportMs = 0;
    int64_t m_llLastResetDay = -1;
    /* 帧诊断日志限频时间戳（monotonic ms） */
    int64_t m_llLastDiagMs = 0;

    /* 待上报目标快照 */
    std::vector<PendingTarget_S> m_vecPendingTargets;

    /* TVSDK 统计上报适配器 */
    CTvSdkEventStatisticsReporter m_reporter;
};

#endif // CAP_AI_PEOPLE_STATISTICS
