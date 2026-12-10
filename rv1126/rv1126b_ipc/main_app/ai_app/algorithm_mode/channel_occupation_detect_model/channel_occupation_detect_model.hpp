/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/algorithm_mode/channel_occupation_detect_model/channel_occupation_detect_model.hpp
 * @Date         : 2026-10-23
 * @Description  : 通道占用检测纯组件（不继承 CAlgorithm，不取流，由调用方驱动）
 */

#pragma once

#include <vector>

#include <opencv2/opencv.hpp>

#include "algorithm_define.hpp" /* ChannelOccupationTarget_S */

namespace Inference_NS
{
    class CChannelOccupationDetect;
}

/* 灵敏度档位（算法预设） */
const unsigned int CHANNEL_OCCUPANCY_SENSITIVITY_LOW  = 0; /* 低：只报明显占用 */
const unsigned int CHANNEL_OCCUPANCY_SENSITIVITY_MID  = 1; /* 中：漏报误报均衡 */
const unsigned int CHANNEL_OCCUPANCY_SENSITIVITY_HIGH = 2; /* 高：抓小目标与细微变化 */

/* 组件内部算法分辨率：任意输入统一缩放到该档，输出坐标还原为输入分辨率 */
const int CHANNEL_OCCUPATION_ALGO_WIDTH  = 1920;
const int CHANNEL_OCCUPATION_ALGO_HEIGHT = 1080;

/**
 * @brief  : 通道占用检测纯组件
 * @note   : 仅做单帧分析（背景差分 + 连通域 + 帧间运动），不含使能判断与事件业务；
 *           输入 CV_8UC3 RGB 图（任意分辨率），组件内部统一缩放到算法分辨率推理，
 *           输出坐标已还原为调用方输入图坐标系。
 *           推理复用 Inference 层 CChannelOccupationDetect，不依赖 AiModules/Modules。
 *           移植自 share/ai_share/AiModules/Modules/ChannelOccupationDetect（CChannelOccupationDetectV1_0）。
 */
class CChannelOccupationDetectModel
{
public:
    /* 初始化参数：对比帧/背景帧需同尺寸（任意分辨率）；vecPoints 为空表示整幅画面参与检测 */
    typedef struct _InParam_
    {
        cv::Mat                prevMat;   /* 对比帧 */
        cv::Mat                bgMat;     /* 背景帧 */
        std::vector<cv::Point> vecPoints; /* 检测区域多边形顶点 */
    } InParam_S;

    /* 单帧分析参数 */
    typedef struct _AnalyseParam_
    {
        unsigned int nSensitivity = CHANNEL_OCCUPANCY_SENSITIVITY_MID; /* 灵敏度档位 */
    } AnalyseParam_S;

    /* process 输入：RGB 图 + 参数 */
    typedef struct _InData_
    {
        cv::Mat        inMat;   /* CV_8UC3 RGB，任意分辨率（内部统一缩放） */
        AnalyseParam_S stParam;
    } InData_S;

    /* 检测结果：坐标为输入图坐标系，无目标时坐标为零 */
    struct ChannelOccupationTarget_S : public DetectedTarget_S {
        bool  bOccupied    = false; /* 本帧是否占用 */
        float fAreaRatio   = 0.0f; /* 占用面积占比：最大连通域面积/ROI面积 */
        float fMotionRatio = 0.0f; /* 目标框内运动像素比例 */
        bool  bMoving      = false; /* 目标是否在运动（运动中视为途经，由业务判定锁存） */
    };

public:
    explicit CChannelOccupationDetectModel(const InParam_S &stInParam);
    ~CChannelOccupationDetectModel();

    /**
     * @brief   : 建立检测基准
     * @return   {bool} true：成功 false：失败（可修复后重新调用）
     * @note    : 校验基准帧与检测区域后才创建算法句柄；重复调用安全
     */
    bool init();

    /**
     * @brief   : 释放算法句柄
     * @return   {bool} true：成功
     * @note    : 重复调用安全；调用方需保证 unInit 后不再调用 process
     */
    bool unInit();

    /**
     * @brief   : 通道占用检测同步接口
     * @param    {InData_S} &stInData：输入 RGB 图 + 灵敏度档位
     * @param    {ChannelOccupationTarget_S} &stDetectResult：输出占用标志、目标框与运动信息
     * @return   {int} 0：成功 -1：未初始化 -2：输入非法 -3：推理失败
     * @note    : 非线程安全：并发调用需调用方自行串行化；灵敏度变化时热切换参数
     */
    int process(const InData_S &stInData, ChannelOccupationTarget_S &stDetectResult);

    /**
     * @brief   : 更新背景帧（任意分辨率，内部统一缩放到算法分辨率）
     * @param    {cv::Mat} &matBg：新背景帧 CV_8UC3
     * @return   {bool} true：成功 false：失败（未初始化/帧非法）
     * @note    : 用于场景光线渐变等静态环境变化时重建背景基准，避免长期误报
     */
    bool updateBackground(const cv::Mat &matBg);

private:
    /**
     * @brief   : 按灵敏度档位设置算法参数
     * @param    {unsigned int} nSensitivity：灵敏度档位（非法值按中档处理）
     * @note    : 只改阈值类参数，不改 process_width，避免内部坐标比例失配
     */
    void applySensitivity(unsigned int nSensitivity);

private:
    /**
     * @brief   : 输入图统一缩放到算法分辨率（尺寸一致时仅拷贝 Mat 头）
     */
    static void resizeToAlgo(const cv::Mat &matIn, cv::Mat &matOut);

    /**
     * @brief   : ROI 顶点由输入分辨率换算到算法分辨率
     */
    static void scalePointsToAlgo(const std::vector<cv::Point> &vecIn, const cv::Size &stInSize,
                                  std::vector<cv::Point> &vecOut);

    /* 初始化参数 */
    InParam_S m_stInParam;

    /* 算法句柄 */
    Inference_NS::CChannelOccupationDetect *m_pDetector = nullptr;

    /* 当前灵敏度档位 避免每帧重复设置参数 */
    unsigned int m_nSensitivity = CHANNEL_OCCUPANCY_SENSITIVITY_MID;
};
