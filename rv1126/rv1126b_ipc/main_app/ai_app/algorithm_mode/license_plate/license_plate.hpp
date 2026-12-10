/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/algorithm_mode/license_plate/license_plate.hpp
 * @Date         : 2026-11-12
 * @Description  : 车牌识别纯组件（不继承 CAlgorithm，不取流，由调用方驱动）
 */

#pragma once

#include <string>
#include <vector>

#include <opencv2/opencv.hpp>

namespace Inference_NS
{
    class CYoloUltralytics;
    class CLicensePlateRec;
}

/* 车牌类型：模型检测输出类别 */
constexpr int LICENSE_PLATE_TYPE_SINGLE = 0; /* 单层车牌 */
constexpr int LICENSE_PLATE_TYPE_DOUBLE = 1; /* 双层车牌 */

/**
 * @brief  : 单个车牌识别结果（坐标为输入图原始坐标系）
 */
typedef struct _LicensePlateTarget_S_
{
    float       fX         = 0.0f;   /* 车牌框左上角 X（输入图坐标系） */
    float       fY         = 0.0f;   /* 车牌框左上角 Y（输入图坐标系） */
    float       fWidth     = 0.0f;   /* 车牌框宽 */
    float       fHeight    = 0.0f;   /* 车牌框高 */
    float       fConfidence = 0.0f;  /* 检测框置信度 */
    std::string strNumber;           /* 车牌号（中文+字母数字） */
    std::string strColor;            /* 车牌颜色：黑色/蓝色/绿色/白色/黄色 */
    int         nType      = LICENSE_PLATE_TYPE_SINGLE; /* 车牌类型（单层/双层） */
} LicensePlateTarget_S;

/**
 * @brief  : 车牌识别纯组件
 * @note   : 仅做检测 + 识别（两级推理 + 后处理），不含事件业务；
 *           输入 CV_8UC3 RGB 机动车 ROI 图（任意分辨率），组件内部：
 *           1. 直接拉伸缩放到车牌检测模型输入尺寸（与旧调用方先 resize 到 640x640 的
 *              净效果一致，LicensePlateCognitionV1_0 内部 letterbox 为兜底路径不触发）；
 *           2. YOLO 检出车牌框（双层车牌类别 1 做上下拼接）；
 *           3. 车牌小图送识别模型解码车牌号与颜色；
 *           4. 坐标按拉伸比例还原到输入图原始坐标系。
 *           推理复用 Inference 层 CYoloUltralytics + CLicensePlateRec，
 *           不依赖 AiModules/Modules。
 *           移植自 share/ai_share/AiModules/Modules/LicensePlateCognition（CLicensePlateCognitionV1_0）。
 */
class CLicensePlateModel
{
public:
    /* 分析参数：阈值 <=0 时由推理库回落到 json 配置的默认值 */
    typedef struct _AnalyseParam_
    {
        float fBoxThreshold = -1.0f; /* 车牌检测框置信度阈值 */
        float fNmsThreshold = -1.0f; /* 车牌检测 NMS 阈值 */
    } AnalyseParam_S;

    /* process 输入：机动车 ROI RGB 图 + 参数 */
    typedef struct _InData_
    {
        cv::Mat        inMat; /* CV_8UC3 RGB 机动车 ROI 图，任意分辨率 */
        AnalyseParam_S stParam;
    } InData_S;

public:
    /**
     * @brief   : 构造函数
     * @param    {std::string &} strDetectJsonPath：车牌检测模型 json 路径
     * @param    {std::string &} strRecJsonPath：车牌识别模型 json 路径
     */
    CLicensePlateModel(const std::string &strDetectJsonPath, const std::string &strRecJsonPath);
    ~CLicensePlateModel();

    /**
     * @brief   : 加载模型
     * @return   {bool} true：成功 false：失败（可修复后重新调用）
     * @note    : 依次初始化检测与识别模型；失败时内部会清理半初始化状态
     */
    bool init();

    /**
     * @brief   : 释放模型
     * @return   {bool} true：成功
     * @note    : 重复调用安全；调用方需保证 unInit 后不再调用 process
     */
    bool unInit();

    /**
     * @brief   : 车牌识别同步接口
     * @param    {InData_S} &stInData：输入机动车 ROI RGB 图 + 阈值参数
     * @param    {std::vector<LicensePlateTarget_S>} &vecResults：输出车牌结果（坐标为输入图分辨率），无车牌时为空
     * @return   {int} 0：成功 -1：模型未初始化 -2：输入非法 -3：阈值参数非法 -4：检测推理失败 -5：识别推理失败
     * @note    : 非线程安全：并发调用需调用方自行串行化
     */
    int process(const InData_S &stInData, std::vector<LicensePlateTarget_S> &vecResults);

    /**
     * @brief   : 获取车牌检测模型输入尺寸（init 成功后有效）
     * @param    {int &} nWidth：输出宽
     * @param    {int &} nHeight：输出高
     * @note    : 供调用方参考，换模型不改调用方代码
     */
    void getDetectInputSize(int &nWidth, int &nHeight) const;

private:
    /**
     * @brief   : 车牌小图提取 + 识别（单个车牌框）
     * @param    {cv::Mat &} matDetectInput：拉伸后的检测输入图（车牌框所在坐标系）
     * @param    {int} nX1/nY1/nX2/nY2：车牌框（检测输入图坐标系）
     * @param    {int} nType：车牌类型（0-单层 1-双层）
     * @param    {std::string &} strNumber：输出车牌号
     * @param    {std::string &} strColor：输出车牌颜色
     * @return   {bool} true：识别成功 false：失败
     */
    bool recognizePlate(const cv::Mat &matDetectInput, int nX1, int nY1, int nX2, int nY2,
                        int nType, std::string &strNumber, std::string &strColor);

    /**
     * @brief   : 双层车牌上下拼接（与旧实现一致：上 5/12 与下 2/3 拼接）
     */
    static bool splitMergeDoublePlate(const cv::Mat &inImage, cv::Mat &outImage);

private:
    /* 车牌检测句柄 */
    Inference_NS::CYoloUltralytics *m_pDetectHandle = nullptr;

    /* 车牌识别句柄 */
    Inference_NS::CLicensePlateRec *m_pRecHandle = nullptr;

    /* 模型配置文件路径 */
    std::string m_strDetectJsonPath;
    std::string m_strRecJsonPath;

    /* 检测模型输入尺寸（init 后以 getSizeLimit 实测为准） */
    int m_nDetectLimitWidth   = 640;
    int m_nDetectLimitHeight  = 640;
    int m_nDetectLimitChannel = 0;

    /* 识别模型输入尺寸（init 后以 getSizeLimit 实测为准） */
    int m_nRecLimitWidth   = 168;
    int m_nRecLimitHeight  = 48;
    int m_nRecLimitChannel = 0;
};
