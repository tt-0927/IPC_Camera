/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/algorithm_mode/channel_occupation_detect_model/channel_occupation_detect_model.cpp
 * @Date         : 2026-10-23
 * @Description  : 通道占用检测纯组件实现
 */

#include "channel_occupation_detect_model.hpp"

#include <unistd.h>

#include "ChannelOccupationDetect.hpp"
#include "dlog.h"

/* 当系统中存在 /printAlgoResults 文件时打印检测结果 */
static void printDetectResult(const CChannelOccupationDetectModel::ChannelOccupationTarget_S &stDetectResult)
{
    if (access("/printAlgoResults", F_OK))
    {
        return;
    }

    if (stDetectResult.bOccupied)
    {
        dlog_info("CHANNEL_OCCUPANCY: 占用 bbox=(%d, %d, %d, %d) area=%.4f moving=%d motion=%.4f",
                  static_cast<int>(stDetectResult.fX1), static_cast<int>(stDetectResult.fY1),
                  static_cast<int>(stDetectResult.fX2 - stDetectResult.fX1),
                  static_cast<int>(stDetectResult.fY2 - stDetectResult.fY1),
                  stDetectResult.fAreaRatio,
                  static_cast<int>(stDetectResult.bMoving),
                  stDetectResult.fMotionRatio);
    }
    else
    {
        dlog_info("CHANNEL_OCCUPANCY: 未占用");
    }
}

/* 非法档位按中灵敏度处理 */
static unsigned int normalizeSensitivity(unsigned int nSensitivity)
{
    if (nSensitivity == CHANNEL_OCCUPANCY_SENSITIVITY_LOW ||
        nSensitivity == CHANNEL_OCCUPANCY_SENSITIVITY_HIGH)
    {
        return nSensitivity;
    }
    return CHANNEL_OCCUPANCY_SENSITIVITY_MID;
}

static float getMinAreaRatio(unsigned int nSensitivity)
{
    if (nSensitivity == CHANNEL_OCCUPANCY_SENSITIVITY_LOW)
    {
        return 0.1f;
    }
    if (nSensitivity == CHANNEL_OCCUPANCY_SENSITIVITY_HIGH)
    {
        return 0.0f;
    }
    return 0.05f;
}

CChannelOccupationDetectModel::CChannelOccupationDetectModel(const InParam_S &stInParam)
    : m_stInParam(stInParam)
{
}

CChannelOccupationDetectModel::~CChannelOccupationDetectModel()
{
    unInit();
}

bool CChannelOccupationDetectModel::init()
{
    /* 重复 init 先释放旧句柄，保证可重试 */
    if (m_pDetector != nullptr)
    {
        unInit();
    }

    /* 对比帧/背景帧是建立检测基准的必要数据 */
    if (m_stInParam.prevMat.empty() || m_stInParam.bgMat.empty())
    {
        dlog_error("CHANNEL_OCCUPANCY: 对比帧或背景帧为空，无法初始化");
        return false;
    }

    if (m_stInParam.prevMat.size() != m_stInParam.bgMat.size() ||
        m_stInParam.prevMat.type() != m_stInParam.bgMat.type())
    {
        dlog_error("CHANNEL_OCCUPANCY: 对比帧与背景帧尺寸或类型不一致 prev[%dx%d] bg[%dx%d]",
                   m_stInParam.prevMat.cols, m_stInParam.prevMat.rows,
                   m_stInParam.bgMat.cols, m_stInParam.bgMat.rows);
        return false;
    }

    if (m_stInParam.prevMat.type() != CV_8UC3)
    {
        dlog_error("CHANNEL_OCCUPANCY: 基准帧非 CV_8UC3 RGB 格式");
        return false;
    }

    if (!m_stInParam.vecPoints.empty())
    {
        if (m_stInParam.vecPoints.size() < 3)
        {
            dlog_error("CHANNEL_OCCUPANCY: 检测区域有效点数不足 3 个");
            return false;
        }

        /* ROI 包围盒须与画面有交集，否则算法内部裁剪区域为空 */
        cv::Rect stRoiRect = cv::boundingRect(m_stInParam.vecPoints) &
                             cv::Rect(0, 0, m_stInParam.prevMat.cols, m_stInParam.prevMat.rows);
        if (stRoiRect.width <= 0 || stRoiRect.height <= 0)
        {
            dlog_error("CHANNEL_OCCUPANCY: 检测区域超出画面范围");
            return false;
        }
    }

    /* 基准帧统一缩放到算法分辨率（任意分辨率输入） */
    cv::Mat matPrev;
    cv::Mat matBg;
    resizeToAlgo(m_stInParam.prevMat, matPrev);
    resizeToAlgo(m_stInParam.bgMat, matBg);

    /* ROI 顶点由输入分辨率换算到算法分辨率 */
    std::vector<cv::Point> vecAlgoPoints;
    scalePointsToAlgo(m_stInParam.vecPoints, m_stInParam.prevMat.size(), vecAlgoPoints);

    m_pDetector = new Inference_NS::CChannelOccupationDetect(matPrev, matBg, vecAlgoPoints);
    if (m_pDetector == nullptr)
    {
        dlog_error("CHANNEL_OCCUPANCY: 算法初始化失败");
        return false;
    }

    /* 按默认灵敏度档位设置算法参数 */
    applySensitivity(m_nSensitivity);

    dlog_info("CHANNEL_OCCUPANCY: 初始化成功 区域点数[%d] 输入[%dx%d] 算法[%dx%d]",
              static_cast<int>(vecAlgoPoints.size()),
              m_stInParam.prevMat.cols, m_stInParam.prevMat.rows,
              CHANNEL_OCCUPATION_ALGO_WIDTH, CHANNEL_OCCUPATION_ALGO_HEIGHT);
    return true;
}

bool CChannelOccupationDetectModel::unInit()
{
    if (m_pDetector != nullptr)
    {
        delete m_pDetector;
        m_pDetector = nullptr;
    }
    return true;
}

int CChannelOccupationDetectModel::process(const InData_S &stInData, ChannelOccupationTarget_S &stDetectResult)
{
    /* 清零输出 避免调用方复用结构体时读到上一帧的旧值 */
    stDetectResult = ChannelOccupationTarget_S();

    if (m_pDetector == nullptr)
    {
        dlog_error("CHANNEL_OCCUPANCY: 未初始化，无法检测");
        return -1;
    }

    if (stInData.inMat.empty() || stInData.inMat.type() != CV_8UC3)
    {
        dlog_error("CHANNEL_OCCUPANCY: 输入图片为空或非 CV_8UC3 RGB 格式");
        return -2;
    }

    /* 算法内部裁剪区域基于算法分辨率计算 输入与基准帧分辨率不一致会越界 */
    if (stInData.inMat.size() != m_stInParam.prevMat.size())
    {
        dlog_error("CHANNEL_OCCUPANCY: 输入尺寸[%dx%d]与基准帧尺寸[%dx%d]不一致",
                   stInData.inMat.cols, stInData.inMat.rows,
                   m_stInParam.prevMat.cols, m_stInParam.prevMat.rows);
        return -2;
    }

    /* 灵敏度档位变化时重新设置算法参数 */
    unsigned int nSensitivity = normalizeSensitivity(stInData.stParam.nSensitivity);
    if (nSensitivity != m_nSensitivity)
    {
        applySensitivity(nSensitivity);
    }

    /* 任意分辨率输入 统一缩放到算法分辨率推理 */
    cv::Mat matInput;
    resizeToAlgo(stInData.inMat, matInput);

    Inference_NS::ChannelDetectResult stResult;
    if (!m_pDetector->inference(matInput, stResult))
    {
        dlog_error("CHANNEL_OCCUPANCY: 推理失败");
        return -3;
    }

    /* 占用面积比例需严格大于灵敏度对应门槛；时间/状态判断由调用方维护 */
    stDetectResult.bOccupied = stResult.target_exists &&
                               stResult.area_ratio > getMinAreaRatio(nSensitivity);
    stDetectResult.fAreaRatio = stResult.area_ratio;
    stDetectResult.bMoving = stResult.moving;
    stDetectResult.fMotionRatio = stResult.motion_ratio;
    if (stDetectResult.bOccupied)
    {
        /* 目标坐标由算法分辨率还原到调用方输入分辨率 */
        const float fScaleX = static_cast<float>(stInData.inMat.cols) / CHANNEL_OCCUPATION_ALGO_WIDTH;
        const float fScaleY = static_cast<float>(stInData.inMat.rows) / CHANNEL_OCCUPATION_ALGO_HEIGHT;
        stDetectResult.fX1 = stResult.bbox.x * fScaleX;
        stDetectResult.fY1 = stResult.bbox.y * fScaleY;
        stDetectResult.fX2 = (stResult.bbox.x + stResult.bbox.width) * fScaleX;
        stDetectResult.fY2 = (stResult.bbox.y + stResult.bbox.height) * fScaleY;
    }
    else
    {
        /* 无目标坐标清零，供调用方以坐标有效性判空 */
        stDetectResult.fX1 = stDetectResult.fY1 = 0.0f;
        stDetectResult.fX2 = stDetectResult.fY2 = 0.0f;
    }

    printDetectResult(stDetectResult);

    return 0;
}

/* 更新背景帧（任意分辨率，内部统一缩放到算法分辨率） */
bool CChannelOccupationDetectModel::updateBackground(const cv::Mat &matBg)
{
    if (m_pDetector == nullptr)
    {
        dlog_error("CHANNEL_OCCUPANCY: 未初始化，无法更新背景帧");
        return false;
    }

    if (matBg.empty() || matBg.type() != CV_8UC3)
    {
        dlog_error("CHANNEL_OCCUPANCY: 背景帧为空或非 CV_8UC3 RGB 格式");
        return false;
    }

    /* 任意分辨率输入 统一缩放到算法分辨率后交推理层 */
    cv::Mat matAlgo;
    resizeToAlgo(matBg, matAlgo);
    m_pDetector->setBackground(matAlgo);

    dlog_info("CHANNEL_OCCUPANCY: 背景帧已更新");
    return true;
}

/* 输入图统一缩放到算法分辨率（尺寸一致时仅拷贝 Mat 头） */
void CChannelOccupationDetectModel::resizeToAlgo(const cv::Mat &matIn, cv::Mat &matOut)
{
    if (matIn.cols == CHANNEL_OCCUPATION_ALGO_WIDTH && matIn.rows == CHANNEL_OCCUPATION_ALGO_HEIGHT)
    {
        matOut = matIn;
        return;
    }

    cv::resize(matIn, matOut,
               cv::Size(CHANNEL_OCCUPATION_ALGO_WIDTH, CHANNEL_OCCUPATION_ALGO_HEIGHT),
               0, 0, cv::INTER_LINEAR);
}

/* ROI 顶点由输入分辨率换算到算法分辨率 */
void CChannelOccupationDetectModel::scalePointsToAlgo(const std::vector<cv::Point> &vecIn,
                                                      const cv::Size &stInSize,
                                                      std::vector<cv::Point> &vecOut)
{
    vecOut.clear();
    if (vecIn.empty())
    {
        return;
    }

    const float fScaleX = stInSize.width > 0
        ? static_cast<float>(CHANNEL_OCCUPATION_ALGO_WIDTH) / stInSize.width : 1.0f;
    const float fScaleY = stInSize.height > 0
        ? static_cast<float>(CHANNEL_OCCUPATION_ALGO_HEIGHT) / stInSize.height : 1.0f;

    vecOut.reserve(vecIn.size());
    for (const auto &stPt : vecIn)
    {
        vecOut.emplace_back(cvRound(stPt.x * fScaleX), cvRound(stPt.y * fScaleY));
    }
}

void CChannelOccupationDetectModel::applySensitivity(unsigned int nSensitivity)
{
    nSensitivity = normalizeSensitivity(nSensitivity);

    Inference_NS::ChannelDetectConfig stConfig;

    if (nSensitivity == CHANNEL_OCCUPANCY_SENSITIVITY_LOW)
    {
        /* 低灵敏度 只报明显占用 抗干扰强 小目标易漏 */
        stConfig.background_threshold   = 45;
        stConfig.min_area               = 300;
        stConfig.motion_ratio_threshold = 0.03f;
    }
    else if (nSensitivity == CHANNEL_OCCUPANCY_SENSITIVITY_HIGH)
    {
        /* 高灵敏度 抓小目标和细微变化 漏报少 误报相对多 */
        stConfig.background_threshold   = 18;
        stConfig.min_area               = 60;
        stConfig.motion_ratio_threshold = 0.08f;
    }
    else
    {
        /* 中灵敏度 漏报误报均衡 */
        stConfig.background_threshold   = 30;
        stConfig.min_area               = 150;
        stConfig.motion_ratio_threshold = 0.05f;
    }

    m_nSensitivity = nSensitivity;
    m_pDetector->setParam(stConfig);
}
