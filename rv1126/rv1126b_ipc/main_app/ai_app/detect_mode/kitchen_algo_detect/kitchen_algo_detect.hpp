/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/detect_mode/kitchen_algo_detect/kitchen_algo_detect.hpp
 * @Date         : 2026-11-18
 * @Description  : 后厨穿戴规范业务算法（继承 CAlgorithm 取流框架，推理内核复用 algorithm_mode 纯检测组件）
 */

#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

#include "algorithm.hpp"        /* CAlarmStateMachine */
#include "alarm_define.h"       /* Alarm::KitchenClothingCompliance_S */
#include "algorithm_define.hpp" /* DetectedTarget_S */
#include "blocking_queue.hpp"
#include "tracker.hpp"          /* Tracker */

/* 纯检测组件（algorithm_mode/kitchen_detect），仅持有指针，前置声明 */
class CKitchenDetector;

/**
 * @brief  : 后厨穿戴规范业务算法（CAlgorithm 子类）
 * @note   : 取流框架对照 detect_mode 既有算法（线程 + 阻塞队列 + 500ms 节流 + lazy init），
 *           推理内核调用 algorithm_mode 纯检测组件 CKitchenDetector::process()。
 *           厨房模型自带人类别，全图直推（不依赖人车非检测提供人员框）。
 *           判定逻辑（纯帧判定，无跟踪）：
 *           全图推理 → 收集人（置信度达灵敏度门槛）→ 区域过滤（人员框中心点入区）
 *           → 穿戴物（厨师服/厨师帽/戴口罩人脸，置信度固定门槛 0.3）按交集占穿戴物自身面积比例归属到人
 *           → 三要素（厨师服+厨师帽+口罩）任一缺失 → 触发后厨穿戴规范告警
 *           （手套/没戴口罩人脸类别对齐模型保留，不参与合规判定）。
 *           报警状态机（algorithm.hpp CAlarmStateMachine）
 *           驱动事件开始/结束走平台联动上报（CEventLinkage）。
 *           配置接入：检测区域（1 个）+ 灵敏度
 *           （setAlgoEnCfg 总开关 + 启用时自拉详细配置）。
 */
class CKitchenAlgoDetect : public CAlgorithm
{
public:
    struct KitchenTrackState_S
    {
        std::deque<long long> vecBadTimestamps;
        bool bEverCompliant = false;
        bool bReported = false;
        long long llLastSeenMs = 0;
        DetectedTarget_S stLastTarget;
    };

    CKitchenAlgoDetect();
    ~CKitchenAlgoDetect();

    /**
     * @brief   : 接受媒体数据（CAlgorithm 取流入口）
     * @param    {MediaData_S} stMediaData：媒体数据（NV12）
     * @note    : 内部 500ms 节流后入队，由 run 线程异步消费
     */
    void recvMediaData(MediaData_S stMediaData) override;

    /**
     * @brief   : 更新算法配置参数（CAlgorithm 配置入口）
     * @param    {Event::AlgorithmConfig} &stAlgoConfig：算法开关配置
     * @note    : 后厨穿戴规范启用即拉起取流，并拉取详细配置下发
     */
    void setAlgoEnCfg(const Event::AlgorithmConfig &stAlgoConfig) override;

    /**
     * @brief   : 更新后厨穿戴规范检测参数
     * @param    {Alarm::KitchenClothingCompliance_S} &stAlgoCfg：后厨穿戴规范配置
     * @note    : 区域由 1920x1080 基准转到 AI 检测帧分辨率后参与判定
     */
    void setAlgoParamCfg(const Alarm::KitchenClothingCompliance_S &stAlgoCfg);

private:
    /**
     * @brief   : 初始化（创建并加载纯检测组件，run 线程内 lazy 调用，失败可重试）
     * @return   {bool} true：成功 false：失败
     */
    bool init();

    /**
     * @brief   : 反初始化（释放纯检测组件）
     * @return   {bool} true：成功
     * @note    : 重复调用安全
     */
    bool unInit();

    /**
     * @brief   : 数据处理线程（取流 → NV12 转 RGB → 全图检测 → 穿戴判定 → 告警）
     */
    void run();

    /**
     * @brief   : 后厨穿戴规范判定（收集人 → 区域过滤 → 穿戴归属 → 三要素判定 → 状态机告警）
     * @param    {std::vector<DetectedTarget_S>} &vecResults：检测结果（坐标为 AI 帧分辨率）
     * @param    {cv::Mat} &rgbMat：原始分辨率RGB帧 用于编码全景图与人员小图
     * @return   {bool} true：本帧命中后厨穿戴规范告警条件
     */
    bool processKitchenDetect(const std::vector<DetectedTarget_S> &vecResults,
                              long long llFrameTimestampMs,
                              const cv::Mat &rgbMat);

private:
    /* 纯检测组件实例（推理内核） */
    CKitchenDetector *m_pDetectComponent = nullptr;

    Tracker m_tracker;

    std::map<int, KitchenTrackState_S> m_mapTrackStates;

    /* 数据队列 */
    BQ_NS::CBlockingQueue<MediaData_S> m_dateQueue;

    /* 用于控制线程的运行 */
    std::atomic<bool>       m_bRunning;
    /* 互斥锁保护指针访问 */
    std::mutex              m_mutex;
    /* 条件变量 */
    std::condition_variable m_condition;
    /* 数据处理线程 */
    std::thread             m_thread;

    /* 检测频率控制（500ms 节流） */
    EventManager m_RecvManager{500};

    /* 后厨穿戴规范相关配置 */
    Alarm::KitchenClothingCompliance_S m_stAlgoKitchenCfg;

    /* 报警状态机：冷却与重报节奏内置（algorithm.hpp），开始/结束自动走 CEventLinkage */
    CAlarmStateMachine m_kitchenAlarmStateMachine;

    /* 算法开关（setAlgoEnCfg 驱动） */
    std::atomic<bool> m_bAlgoEnable{false};

    /* 通道号 */
    int m_nChannelId = -1;
};
