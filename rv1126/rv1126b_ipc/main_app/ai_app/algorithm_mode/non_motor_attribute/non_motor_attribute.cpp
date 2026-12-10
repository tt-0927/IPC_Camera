/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/algorithm_mode/non_motor_attribute/non_motor_attribute.cpp
 * @Date         : 2026-11-12
 * @Description  : 非机动车属性分析纯组件实现
 */

#include "non_motor_attribute.hpp"

#include <vector>
#include <unistd.h>
#include "Attribute.hpp"
#include "dlog.h"

/* ===================== 模型原始标签段（与 NonMotorizedAttributeV2_0 一致） ===================== */

/* 类型标签 0~2（与 Alarm::NonMotorType_E 取值一致，UNKNOW=-1 为协议扩展） */
static constexpr int NON_MOTOR_LABEL_TYPE_FIRST = 0; /* BICYCLE */
static constexpr int NON_MOTOR_LABEL_TYPE_LAST  = 2; /* THREE_WHEELER */

/* 颜色标签 3~13（WHITE~PURPLE） */
static constexpr int NON_MOTOR_LABEL_COLOR_FIRST = 3; /* WHITE */
static constexpr int NON_MOTOR_LABEL_COLOR_LAST  = 13; /* PURPLE */

/* 模型颜色标签（3~13：白/橙/粉/黑/红/黄/灰/蓝/绿/棕/紫） → 协议颜色枚举
   （与旧业务 buildNonMotorvehicleAlarmInfo 的映射一致） */
static Alarm::PMNAttributeColor_E nonMotorColorLabelToEnum(int nLabel)
{
    switch (nLabel)
    {
    case 3:
        return Alarm::PMNAttributeColor_E::WHITE;
    case 4:
        return Alarm::PMNAttributeColor_E::ORANGE;
    case 5:
        return Alarm::PMNAttributeColor_E::PINK;
    case 6:
        return Alarm::PMNAttributeColor_E::BLACK;
    case 7:
        return Alarm::PMNAttributeColor_E::RED;
    case 8:
        return Alarm::PMNAttributeColor_E::YELLOW;
    case 9:
        return Alarm::PMNAttributeColor_E::GRAY;
    case 10:
        return Alarm::PMNAttributeColor_E::BLUE;
    case 11:
        return Alarm::PMNAttributeColor_E::GREEN;
    case 12:
        return Alarm::PMNAttributeColor_E::BROWN;
    case 13:
        return Alarm::PMNAttributeColor_E::PURPLE;
    default:
        return Alarm::PMNAttributeColor_E::UNKNOW;
    }
}

/* 当系统中存在 /printAlgoResults 文件时打印分析结果 */
static void printDetectResults(const NonMotorAttributeTarget_S &stResult)
{
    if (access("/printAlgoResults", F_OK))
    {
        return;
    }

    dlog_info("NON_MOTOR_ATTRIBUTE: 类型=%s(%d) 颜色=%s(%d)",
              CNonMotorAttributeModel::typeToString(stResult.eNonMotorizedVehicleType),
              static_cast<int>(stResult.eNonMotorizedVehicleType),
              CNonMotorAttributeModel::colorToString(stResult.eNonMotorizedVehicleColor),
              static_cast<int>(stResult.eNonMotorizedVehicleColor));
}

CNonMotorAttributeModel::CNonMotorAttributeModel(const std::string &strJsonConfigPath)
    : m_strJsonConfigPath(strJsonConfigPath)
{
}

CNonMotorAttributeModel::~CNonMotorAttributeModel()
{
    unInit();
}

bool CNonMotorAttributeModel::init()
{
    /* 重复 init 先释放旧句柄，保证可重试 */
    if (m_pInferHandle != nullptr)
    {
        unInit();
    }

    m_pInferHandle = new Inference_NS::CAttribute(m_strJsonConfigPath);
    if (m_pInferHandle == nullptr || !m_pInferHandle->init())
    {
        dlog_error("NON_MOTOR_ATTRIBUTE: 模型初始化失败 [%s]", m_strJsonConfigPath.c_str());
        unInit();
        return false;
    }

    /* 取模型实际输入尺寸，换模型不改代码 */
    m_pInferHandle->getSizeLimit(0, m_nLimitWidth, m_nLimitHeight, m_nLimitChannel);

    dlog_info("NON_MOTOR_ATTRIBUTE: 模型初始化成功 [%s] 输入尺寸[%dx%d]",
              m_strJsonConfigPath.c_str(), m_nLimitWidth, m_nLimitHeight);
    return true;
}

bool CNonMotorAttributeModel::unInit()
{
    if (m_pInferHandle != nullptr)
    {
        delete m_pInferHandle;
        m_pInferHandle = nullptr;
    }
    return true;
}

void CNonMotorAttributeModel::getInputSize(int &nWidth, int &nHeight) const
{
    nWidth  = m_nLimitWidth;
    nHeight = m_nLimitHeight;
}

int CNonMotorAttributeModel::process(const InData_S &stInData, NonMotorAttributeTarget_S &stResult)
{
    stResult = NonMotorAttributeTarget_S();

    if (m_pInferHandle == nullptr)
    {
        dlog_error("NON_MOTOR_ATTRIBUTE: 模型未初始化，无法分析");
        return -1;
    }

    /* 旧实现调用方固定先缩放到模型输入尺寸，内部 resize 仅为兜底；
       此处对齐属性组件约定：提前拦截便于定位 */
    if (stInData.inMat.empty() || stInData.inMat.type() != CV_8UC3 ||
        stInData.inMat.cols != m_nLimitWidth || stInData.inMat.rows != m_nLimitHeight)
    {
        dlog_error("NON_MOTOR_ATTRIBUTE: 输入为空/非 CV_8UC3/尺寸不符[%dx%d]，要求[%dx%d]",
                   stInData.inMat.cols, stInData.inMat.rows,
                   m_nLimitWidth, m_nLimitHeight);
        return -2;
    }

    /* 组装推理输入：
       pData 实为 uint8 RGB 数据，强转 float* 与 nDataSize 乘 sizeof(float)
       是推理库内部校验的历史约定（对照 NonMotorizedAttributeV2_0.cpp），照抄勿改 */
    Inference_NS::InputData_S stInputData;
    stInputData.pData     = (float *)stInData.inMat.data;
    stInputData.nDataSize = static_cast<int>(stInData.inMat.total() * stInData.inMat.elemSize() * sizeof(float));

    /* 推理（内部完成 rknn 推理 + 多分类头解码） */
    std::vector<Inference_NS::ClsData_S> vClsDatas;
    if (!m_pInferHandle->inference(stInputData, vClsDatas) || vClsDatas.empty())
    {
        dlog_error("NON_MOTOR_ATTRIBUTE: 推理失败");
        return -4;
    }

    /* 单输入单输出，取首组分类头，按标签区间映射属性字段（与旧 NonMotorizedAttributeV2_0 一致） */
    const std::vector<Inference_NS::Cls_S> &vCls = vClsDatas[0].vCls;
    for (size_t j = 0; j < vCls.size(); ++j)
    {
        const int nLabel = vCls[j].nLabel;
        if (nLabel >= NON_MOTOR_LABEL_TYPE_FIRST && nLabel <= NON_MOTOR_LABEL_TYPE_LAST)
        {
            /* 模型类型标签与协议枚举取值一致，直接转换 */
            stResult.eNonMotorizedVehicleType = static_cast<Alarm::NonMotorType_E>(nLabel);
        }
        else if (nLabel >= NON_MOTOR_LABEL_COLOR_FIRST && nLabel <= NON_MOTOR_LABEL_COLOR_LAST)
        {
            stResult.eNonMotorizedVehicleColor = nonMotorColorLabelToEnum(nLabel);
        }
    }

    printDetectResults(stResult);
    return 0;
}

const char *CNonMotorAttributeModel::typeToString(Alarm::NonMotorType_E eType)
{
    switch (eType)
    {
    case Alarm::NonMotorType_E::BICYCLE:
        return "自行车";
    case Alarm::NonMotorType_E::TWO_WHEELER:
        return "二轮车";
    case Alarm::NonMotorType_E::THREE_WHEELER:
        return "三轮车";
    default:
        return "未知车辆类型";
    }
}

const char *CNonMotorAttributeModel::colorToString(Alarm::PMNAttributeColor_E eColor)
{
    switch (eColor)
    {
    case Alarm::PMNAttributeColor_E::BLACK:
        return "黑色";
    case Alarm::PMNAttributeColor_E::BLUE:
        return "蓝色";
    case Alarm::PMNAttributeColor_E::BROWN:
        return "棕色";
    case Alarm::PMNAttributeColor_E::CYAN:
        return "青色";
    case Alarm::PMNAttributeColor_E::DARK_GRAY:
        return "深灰色";
    case Alarm::PMNAttributeColor_E::GRAY:
        return "灰色";
    case Alarm::PMNAttributeColor_E::GREEN:
        return "绿色";
    case Alarm::PMNAttributeColor_E::RED:
        return "红色";
    case Alarm::PMNAttributeColor_E::WHITE:
        return "白色";
    case Alarm::PMNAttributeColor_E::YELLOW:
        return "黄色";
    case Alarm::PMNAttributeColor_E::ORANGE:
        return "橙色";
    case Alarm::PMNAttributeColor_E::PINK:
        return "粉色";
    case Alarm::PMNAttributeColor_E::PURPLE:
        return "紫色";
    default:
        return "未知颜色";
    }
}
