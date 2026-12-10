/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/algorithm_mode/license_plate/license_plate.cpp
 * @Date         : 2026-11-12
 * @Description  : 车牌识别纯组件实现
 */

#include "license_plate.hpp"

#include <array>
#include <unistd.h>
#include "LicensePlateRec.hpp"
#include "YoloUltralytics.hpp"
#include "dlog.h"

/* 车牌号字符表（与旧 LicensePlateCognitionV1_0 一致，下标即识别模型输出标签） */
static const std::array<const char *, 76> PLATE_TOKEN = {
    "#", "京", "沪", "津", "渝", "冀", "晋", "蒙", "辽", "吉",
    "黑", "苏", "浙", "皖", "闽", "赣", "鲁", "豫", "鄂", "湘",
    "粤", "桂", "琼", "川", "贵", "云", "藏", "陕", "甘", "青",
    "宁", "新", "学", "警", "港", "澳", "挂", "使", "领", "民",
    "航", "危", "0", "1", "2", "3", "4", "5", "6", "7",
    "8", "9", "A", "B", "C", "D", "E", "F", "G", "H",
    "J", "K", "L", "M", "N", "P", "Q", "R", "S", "T",
    "U", "V", "W", "X", "Y", "Z"
};

/* 车牌颜色表（下标即识别模型输出的颜色标签） */
static const std::array<const char *, 5> PLATE_COLOR = {
    "黑色", "蓝色", "绿色", "白色", "黄色"
};

/* 当系统中存在 /printAlgoResults 文件时打印识别结果 */
static void printDetectResults(const std::vector<LicensePlateTarget_S> &vecResults)
{
    if (access("/printAlgoResults", F_OK))
    {
        return;
    }

    dlog_info("LICENSE_PLATE: 识别到 %zu 个车牌", vecResults.size());
    for (size_t i = 0; i < vecResults.size(); i++)
    {
        const LicensePlateTarget_S &stResult = vecResults[i];
        dlog_info("  [%zu] 车牌号=%s 颜色=%s 类型=%s(%d) conf=%.4f bbox=(%.1f, %.1f, %.1f, %.1f)",
                  i, stResult.strNumber.c_str(), stResult.strColor.c_str(),
                  stResult.nType == LICENSE_PLATE_TYPE_DOUBLE ? "双层" : "单层", stResult.nType,
                  stResult.fConfidence, stResult.fX, stResult.fY,
                  stResult.fX + stResult.fWidth, stResult.fY + stResult.fHeight);
    }
}

CLicensePlateModel::CLicensePlateModel(const std::string &strDetectJsonPath, const std::string &strRecJsonPath)
    : m_strDetectJsonPath(strDetectJsonPath), m_strRecJsonPath(strRecJsonPath)
{
}

CLicensePlateModel::~CLicensePlateModel()
{
    unInit();
}

bool CLicensePlateModel::init()
{
    /* 重复 init 先释放旧句柄，保证可重试 */
    if (m_pDetectHandle != nullptr || m_pRecHandle != nullptr)
    {
        unInit();
    }

    m_pDetectHandle = new Inference_NS::CYoloUltralytics(m_strDetectJsonPath);
    if (m_pDetectHandle == nullptr || !m_pDetectHandle->init() ||
        !m_pDetectHandle->getSizeLimit(0, m_nDetectLimitWidth, m_nDetectLimitHeight, m_nDetectLimitChannel))
    {
        dlog_error("LICENSE_PLATE: 车牌检测模型初始化失败 [%s]", m_strDetectJsonPath.c_str());
        unInit();
        return false;
    }

    m_pRecHandle = new Inference_NS::CLicensePlateRec(m_strRecJsonPath);
    if (m_pRecHandle == nullptr || !m_pRecHandle->init() ||
        !m_pRecHandle->getSizeLimit(0, m_nRecLimitWidth, m_nRecLimitHeight, m_nRecLimitChannel))
    {
        dlog_error("LICENSE_PLATE: 车牌识别模型初始化失败 [%s]", m_strRecJsonPath.c_str());
        unInit();
        return false;
    }

    dlog_info("LICENSE_PLATE: 模型初始化成功 检测[%s]输入尺寸[%dx%d] 识别[%s]输入尺寸[%dx%d]",
              m_strDetectJsonPath.c_str(), m_nDetectLimitWidth, m_nDetectLimitHeight,
              m_strRecJsonPath.c_str(), m_nRecLimitWidth, m_nRecLimitHeight);
    return true;
}

bool CLicensePlateModel::unInit()
{
    if (m_pDetectHandle != nullptr)
    {
        delete m_pDetectHandle;
        m_pDetectHandle = nullptr;
    }

    if (m_pRecHandle != nullptr)
    {
        delete m_pRecHandle;
        m_pRecHandle = nullptr;
    }
    return true;
}

void CLicensePlateModel::getDetectInputSize(int &nWidth, int &nHeight) const
{
    nWidth  = m_nDetectLimitWidth;
    nHeight = m_nDetectLimitHeight;
}

bool CLicensePlateModel::recognizePlate(const cv::Mat &matDetectInput, int nX1, int nY1, int nX2, int nY2,
                                        int nType, std::string &strNumber, std::string &strColor)
{
    /* 车牌框夹回检测输入图边界（检测框正常必在图内，防御性钳位） */
    nX1 = std::max(0, std::min(nX1, matDetectInput.cols - 1));
    nY1 = std::max(0, std::min(nY1, matDetectInput.rows - 1));
    nX2 = std::max(0, std::min(nX2, matDetectInput.cols));
    nY2 = std::max(0, std::min(nY2, matDetectInput.rows));
    if (nX2 - nX1 <= 0 || nY2 - nY1 <= 0)
    {
        return false;
    }

    /* 车牌提取：从拉伸图裁剪 + 通道交换
       （旧实现固定调用 COLOR_BGR2RGB，RGB 输入实际做 R/B 交换，识别模型按该约定训练，照抄勿改） */
    cv::Mat plateImage;
    cv::cvtColor(matDetectInput(cv::Rect(nX1, nY1, nX2 - nX1, nY2 - nY1)), plateImage, cv::COLOR_BGR2RGB);

    /* 双层车牌：上下拼接为单层 */
    if (nType == LICENSE_PLATE_TYPE_DOUBLE)
    {
        splitMergeDoublePlate(plateImage, plateImage);
    }

    /* 缩放到识别模型输入尺寸 */
    cv::resize(plateImage, plateImage, cv::Size(m_nRecLimitWidth, m_nRecLimitHeight));

    /* 组装推理输入：
       pData 实为 uint8 RGB 数据，强转 float* 与 nDataSize 乘 sizeof(float)
       是推理库内部校验的历史约定（对照 LicensePlateCognitionV1_0.cpp），照抄勿改 */
    Inference_NS::InputData_S stRecInputData;
    stRecInputData.pData     = (float *)plateImage.data;
    stRecInputData.nDataSize = static_cast<int>(plateImage.total() * plateImage.elemSize() * sizeof(float));

    std::vector<Inference_NS::ClsData_S> vClsDatas;
    if (!m_pRecHandle->inference(stRecInputData, vClsDatas) || vClsDatas.empty())
    {
        dlog_error("LICENSE_PLATE: 车牌识别推理失败");
        return false;
    }

    /* 首组分类头：stCls 为颜色标签，vCls 为车牌号字符序列 */
    const Inference_NS::ClsData_S &stClsData = vClsDatas[0];
    const int nColorIndex = stClsData.stCls.nLabel;
    if (nColorIndex >= 0 && static_cast<size_t>(nColorIndex) < PLATE_COLOR.size())
    {
        strColor = PLATE_COLOR[static_cast<size_t>(nColorIndex)];
    }

    std::string strPlateNumber;
    for (const auto &stCls : stClsData.vCls)
    {
        const int nIndex = stCls.nLabel;
        if (nIndex <= 0 || static_cast<size_t>(nIndex) >= PLATE_TOKEN.size())
        {
            /* 标签 0 为占位符"#"，越界标签丢弃 */
            continue;
        }
        strPlateNumber += PLATE_TOKEN[static_cast<size_t>(nIndex)];
    }
    strNumber = strPlateNumber;
    return true;
}

bool CLicensePlateModel::splitMergeDoublePlate(const cv::Mat &inImage, cv::Mat &outImage)
{
    if (inImage.empty())
    {
        return false;
    }

    const int nHeight = inImage.rows;
    const int nWidth  = inImage.cols;

    /* 上层取 0~5/12，下层取 1/3~底部，上层拉伸到下层尺寸后水平拼接（与旧实现一致） */
    cv::Mat matUpper = inImage(cv::Range(0, 5 * nHeight / 12), cv::Range(0, nWidth)).clone();
    cv::Mat matLower = inImage(cv::Range(nHeight / 3, nHeight), cv::Range(0, nWidth)).clone();
    if (matUpper.empty() || matLower.empty())
    {
        return false;
    }
    cv::resize(matUpper, matUpper, matLower.size());
    cv::hconcat(matUpper, matLower, outImage);
    return true;
}

int CLicensePlateModel::process(const InData_S &stInData, std::vector<LicensePlateTarget_S> &vecResults)
{
    if (!vecResults.empty())
    {
        vecResults.clear();
    }

    if (m_pDetectHandle == nullptr || m_pRecHandle == nullptr)
    {
        dlog_error("LICENSE_PLATE: 模型未初始化，无法识别");
        return -1;
    }

    if (stInData.inMat.empty() || stInData.inMat.type() != CV_8UC3)
    {
        dlog_error("LICENSE_PLATE: 输入图片为空或非 CV_8UC3 RGB 格式");
        return -2;
    }

    /* 阈值合法性校验（与旧实现一致走 setParam，非法值直接失败） */
    if (!m_pDetectHandle->setParam(stInData.stParam.fBoxThreshold, stInData.stParam.fNmsThreshold))
    {
        dlog_error("LICENSE_PLATE: 阈值参数非法 [box=%f nms=%f]",
                   stInData.stParam.fBoxThreshold, stInData.stParam.fNmsThreshold);
        return -3;
    }

    /* 直接拉伸到检测模型输入尺寸
       （旧链路调用方先 resize 到 640x640，V1_0 内部 letterbox 不触发，净效果即拉伸） */
    cv::Mat matDetectInput;
    if (stInData.inMat.cols != m_nDetectLimitWidth || stInData.inMat.rows != m_nDetectLimitHeight)
    {
        cv::resize(stInData.inMat, matDetectInput, cv::Size(m_nDetectLimitWidth, m_nDetectLimitHeight));
    }
    else
    {
        matDetectInput = stInData.inMat;
    }

    /* 组装推理输入：
       pData 实为 uint8 RGB 数据，强转 float* 与 nDataSize 乘 sizeof(float)
       是推理库内部校验的历史约定（对照 LicensePlateCognitionV1_0.cpp），照抄勿改 */
    Inference_NS::InputData_S stDetectInputData;
    stDetectInputData.pData              = (float *)matDetectInput.data;
    stDetectInputData.nDataSize          = static_cast<int>(matDetectInput.total() * matDetectInput.elemSize() * sizeof(float));
    stDetectInputData.stBoxs.fConfidence = stInData.stParam.fBoxThreshold;
    stDetectInputData.stBoxs.fNms        = stInData.stParam.fNmsThreshold;

    /* 车牌检测（内部完成 rknn 推理 + YOLO 解码 + NMS） */
    std::vector<Inference_NS::BoxData_S> vBoxDatas;
    if (!m_pDetectHandle->inference(stDetectInputData, vBoxDatas))
    {
        dlog_error("LICENSE_PLATE: 车牌检测推理失败");
        return -4;
    }

    /* 拉伸比例（检测框坐标 → 输入图坐标还原，等价旧调用方 fX/fWRatio 映射） */
    const float fScaleX = static_cast<float>(stInData.inMat.cols) / static_cast<float>(m_nDetectLimitWidth);
    const float fScaleY = static_cast<float>(stInData.inMat.rows) / static_cast<float>(m_nDetectLimitHeight);

    for (const auto &stBox : vBoxDatas)
    {
        LicensePlateTarget_S stResult;
        stResult.fConfidence = stBox.fConfidence;
        stResult.nType       = (stBox.nLabel == LICENSE_PLATE_TYPE_DOUBLE) ? LICENSE_PLATE_TYPE_DOUBLE : LICENSE_PLATE_TYPE_SINGLE;

        /* 车牌号 + 颜色识别（失败时保留空车牌号，仍输出框信息） */
        std::string strNumber;
        std::string strColor;
        if (!recognizePlate(matDetectInput,
                            stBox.stBoxs.nX1, stBox.stBoxs.nY1, stBox.stBoxs.nX2, stBox.stBoxs.nY2,
                            stResult.nType, strNumber, strColor))
        {
            dlog_warn("LICENSE_PLATE: 车牌识别失败，仅输出检测框");
        }
        stResult.strNumber = strNumber;
        stResult.strColor  = strColor;

        /* 检测框坐标还原到输入图原始坐标系 */
        stResult.fX      = static_cast<float>(stBox.stBoxs.nX1) * fScaleX;
        stResult.fY      = static_cast<float>(stBox.stBoxs.nY1) * fScaleY;
        stResult.fWidth  = static_cast<float>(stBox.stBoxs.nX2 - stBox.stBoxs.nX1) * fScaleX;
        stResult.fHeight = static_cast<float>(stBox.stBoxs.nY2 - stBox.stBoxs.nY1) * fScaleY;

        vecResults.push_back(stResult);
    }

    printDetectResults(vecResults);
    return 0;
}
