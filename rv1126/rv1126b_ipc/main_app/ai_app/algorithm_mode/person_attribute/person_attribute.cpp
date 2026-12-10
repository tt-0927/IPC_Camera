/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/algorithm_mode/person_attribute/person_attribute.cpp
 * @Date         : 2026-11-12
 * @Description  : 行人属性分析纯组件实现
 */

#include "person_attribute.hpp"

#include <vector>
#include <unistd.h>
#include "Attribute.hpp"
#include "dlog.h"

/* ===================== 模型原始标签（与 PresonAttributeV2_0 一致） ===================== */

/* 性别标签 */
static constexpr int PERSON_LABEL_MALE   = 6;
static constexpr int PERSON_LABEL_FEMALE = 28;

/* 年龄标签 → 组件年龄标签（0~4） */
static constexpr int PERSON_LABEL_AGE_0_14   = 26; /* → 0 */
static constexpr int PERSON_LABEL_AGE_15_29  = 0;  /* → 1 */
static constexpr int PERSON_LABEL_AGE_30_44  = 1;  /* → 2 */
static constexpr int PERSON_LABEL_AGE_45_59  = 2;  /* → 3 */
static constexpr int PERSON_LABEL_AGE_60Plus = 3;  /* → 4 */

/* 物品标签 */
static constexpr int PERSON_LABEL_BACKPACK    = 4;  /* 双肩包 */
static constexpr int PERSON_LABEL_HAT         = 5;  /* 帽子 */
static constexpr int PERSON_LABEL_POSTMAN_BAG = 7;  /* 邮差包 */
static constexpr int PERSON_LABEL_HAND_BAG    = 8;  /* 手提袋 */
static constexpr int PERSON_LABEL_UMBRELLA    = 27; /* 雨伞 */

/* 上装类型标签 → 组件上装类型（0~2） */
static constexpr int PERSON_LABEL_SHORT_SLEEVE = 10; /* → 0 */
static constexpr int PERSON_LABEL_LONG_SLEEVE  = 30; /* → 1 */
static constexpr int PERSON_LABEL_VEST         = 31; /* → 2 */

/* 下装类型标签 → 组件下装类型（0~2） */
static constexpr int PERSON_LABEL_SHORT_PANTS = 9;  /* → 0 */
static constexpr int PERSON_LABEL_LONG_PANTS  = 11; /* → 1 */
static constexpr int PERSON_LABEL_LONG_SKIRT  = 29; /* → 2 */

/* 上身颜色标签（12~18） → 协议枚举下标（0~6） */
static constexpr int PERSON_LABEL_TOP_COLOR_FIRST = 12; /* 黑 */
static constexpr int PERSON_LABEL_TOP_COLOR_LAST  = 18; /* 黄 */

/* 下身颜色标签（19~25） → 协议枚举下标（0~6） */
static constexpr int PERSON_LABEL_BOTTOM_COLOR_FIRST = 19; /* 黑 */
static constexpr int PERSON_LABEL_BOTTOM_COLOR_LAST  = 25; /* 黄 */

/* 模型颜色段下标（0~6：黑/灰/橙/粉/红/白/黄） → 协议颜色枚举
   （与旧业务 buildPersonAlarmInfo 的映射一致） */
static Alarm::PMNAttributeColor_E personColorLabelToEnum(int nIndex)
{
    switch (nIndex)
    {
    case 0:
        return Alarm::PMNAttributeColor_E::BLACK;
    case 1:
        return Alarm::PMNAttributeColor_E::GRAY;
    case 2:
        return Alarm::PMNAttributeColor_E::ORANGE;
    case 3:
        return Alarm::PMNAttributeColor_E::PINK;
    case 4:
        return Alarm::PMNAttributeColor_E::RED;
    case 5:
        return Alarm::PMNAttributeColor_E::WHITE;
    case 6:
        return Alarm::PMNAttributeColor_E::YELLOW;
    default:
        return Alarm::PMNAttributeColor_E::UNKNOW;
    }
}

/* 年龄标签名称（标签 0~4） */
static const char *PERSON_AGE_LABEL_NAME[] = {"0-14", "15-29", "30-44", "45-59", "60+"};

/* 颜色枚举名称（推送/日志用） */
static const char *personColorToString(Alarm::PMNAttributeColor_E eColor)
{
    switch (eColor)
    {
    case Alarm::PMNAttributeColor_E::BLACK:
        return "黑";
    case Alarm::PMNAttributeColor_E::GRAY:
        return "灰";
    case Alarm::PMNAttributeColor_E::ORANGE:
        return "橙";
    case Alarm::PMNAttributeColor_E::PINK:
        return "粉";
    case Alarm::PMNAttributeColor_E::RED:
        return "红";
    case Alarm::PMNAttributeColor_E::WHITE:
        return "白";
    case Alarm::PMNAttributeColor_E::YELLOW:
        return "黄";
    default:
        return "未知";
    }
}

/* 上/下装类型标签名称（标签 0~2） */
static const char *PERSON_TOP_TYPE_NAME[]    = {"短袖", "长袖", "背心"};
static const char *PERSON_BOTTOM_TYPE_NAME[] = {"短裤", "长裤", "长裙"};

/* 当系统中存在 /printAlgoResults 文件时打印分析结果 */
static void printDetectResults(const PersonAttributeTarget_S &stResult)
{
    if (access("/printAlgoResults", F_OK))
    {
        return;
    }

    dlog_info("PERSON_ATTRIBUTE: 性别=%s 年龄=%s(%d) 双肩包=%d 帽子=%d 邮差包=%d 手提袋=%d 雨伞=%d 上装=%s(%d) 下装=%s(%d) 上身颜色=%s 下身颜色=%s",
              stResult.bIsMale ? "男" : "女",
              PERSON_AGE_LABEL_NAME[stResult.nAgeLabel], stResult.nAgeLabel,
              stResult.bBackPack ? 1 : 0, stResult.bHat ? 1 : 0,
              stResult.bPostManBag ? 1 : 0, stResult.bHandBag ? 1 : 0,
              stResult.bUmbrella ? 1 : 0,
              PERSON_TOP_TYPE_NAME[stResult.nTopTypeLabel], stResult.nTopTypeLabel,
              PERSON_BOTTOM_TYPE_NAME[stResult.nBottomTypeLabel], stResult.nBottomTypeLabel,
              personColorToString(stResult.eTopColorLabel),
              personColorToString(stResult.eBottomColorLabel));
}

CPersonAttribute::CPersonAttribute(const std::string &strJsonConfigPath)
    : m_strJsonConfigPath(strJsonConfigPath)
{
}

CPersonAttribute::~CPersonAttribute()
{
    unInit();
}

bool CPersonAttribute::init()
{
    /* 重复 init 先释放旧句柄，保证可重试 */
    if (m_pInferHandle != nullptr)
    {
        unInit();
    }

    m_pInferHandle = new Inference_NS::CAttribute(m_strJsonConfigPath);
    if (m_pInferHandle == nullptr || !m_pInferHandle->init())
    {
        dlog_error("PERSON_ATTRIBUTE: 模型初始化失败 [%s]", m_strJsonConfigPath.c_str());
        unInit();
        return false;
    }

    /* 取模型实际输入尺寸，换模型不改代码 */
    m_pInferHandle->getSizeLimit(0, m_nLimitWidth, m_nLimitHeight, m_nLimitChannel);

    dlog_info("PERSON_ATTRIBUTE: 模型初始化成功 [%s] 输入尺寸[%dx%d]",
              m_strJsonConfigPath.c_str(), m_nLimitWidth, m_nLimitHeight);
    return true;
}

bool CPersonAttribute::unInit()
{
    if (m_pInferHandle != nullptr)
    {
        delete m_pInferHandle;
        m_pInferHandle = nullptr;
    }
    return true;
}

void CPersonAttribute::getInputSize(int &nWidth, int &nHeight) const
{
    nWidth  = m_nLimitWidth;
    nHeight = m_nLimitHeight;
}

int CPersonAttribute::process(const InData_S &stInData, PersonAttributeTarget_S &stResult)
{
    stResult = PersonAttributeTarget_S();

    if (m_pInferHandle == nullptr)
    {
        dlog_error("PERSON_ATTRIBUTE: 模型未初始化，无法分析");
        return -1;
    }

    /* 旧实现不做内部缩放，尺寸不符时依赖推理库数据大小校验；此处提前拦截便于定位 */
    if (stInData.inMat.empty() || stInData.inMat.type() != CV_8UC3 ||
        stInData.inMat.cols != m_nLimitWidth || stInData.inMat.rows != m_nLimitHeight)
    {
        dlog_error("PERSON_ATTRIBUTE: 输入为空/非 CV_8UC3/尺寸不符[%dx%d]，要求[%dx%d]",
                   stInData.inMat.cols, stInData.inMat.rows,
                   m_nLimitWidth, m_nLimitHeight);
        return -2;
    }

    /* 组装推理输入：
       pData 实为 uint8 RGB 数据，强转 float* 与 nDataSize 乘 sizeof(float)
       是推理库内部校验的历史约定（对照 PresonAttributeV2_0.cpp），照抄勿改 */
    Inference_NS::InputData_S stInputData;
    stInputData.pData     = (float *)stInData.inMat.data;
    stInputData.nDataSize = static_cast<int>(stInData.inMat.total() * stInData.inMat.elemSize() * sizeof(float));

    /* 推理（内部完成 rknn 推理 + 多分类头解码） */
    std::vector<Inference_NS::ClsData_S> vClsDatas;
    if (!m_pInferHandle->inference(stInputData, vClsDatas) || vClsDatas.empty())
    {
        dlog_error("PERSON_ATTRIBUTE: 推理失败");
        return -4;
    }

    /* 单输入单输出，取首组分类头，按原始标签映射属性字段（与旧 PresonAttributeV2_0 一致） */
    const std::vector<Inference_NS::Cls_S> &vCls = vClsDatas[0].vCls;
    for (size_t j = 0; j < vCls.size(); ++j)
    {
        const int nLabel = vCls[j].nLabel;
        switch (nLabel)
        {
        /* 性别 */
        case PERSON_LABEL_MALE:
            stResult.bIsMale = true;
            break;
        case PERSON_LABEL_FEMALE:
            stResult.bIsMale = false;
            break;
        /* 年龄 */
        case PERSON_LABEL_AGE_0_14:
            stResult.nAgeLabel = 0;
            break;
        case PERSON_LABEL_AGE_15_29:
            stResult.nAgeLabel = 1;
            break;
        case PERSON_LABEL_AGE_30_44:
            stResult.nAgeLabel = 2;
            break;
        case PERSON_LABEL_AGE_45_59:
            stResult.nAgeLabel = 3;
            break;
        case PERSON_LABEL_AGE_60Plus:
            stResult.nAgeLabel = 4;
            break;
        /* 物品 */
        case PERSON_LABEL_BACKPACK:
            stResult.bBackPack = true;
            break;
        case PERSON_LABEL_HAT:
            stResult.bHat = true;
            break;
        case PERSON_LABEL_POSTMAN_BAG:
            stResult.bPostManBag = true;
            break;
        case PERSON_LABEL_HAND_BAG:
            stResult.bHandBag = true;
            break;
        case PERSON_LABEL_UMBRELLA:
            stResult.bUmbrella = true;
            break;
        /* 上装类型 */
        case PERSON_LABEL_SHORT_SLEEVE:
            stResult.nTopTypeLabel = 0;
            break;
        case PERSON_LABEL_LONG_SLEEVE:
            stResult.nTopTypeLabel = 1;
            break;
        case PERSON_LABEL_VEST:
            stResult.nTopTypeLabel = 2;
            break;
        /* 下装类型 */
        case PERSON_LABEL_SHORT_PANTS:
            stResult.nBottomTypeLabel = 0;
            break;
        case PERSON_LABEL_LONG_PANTS:
            stResult.nBottomTypeLabel = 1;
            break;
        case PERSON_LABEL_LONG_SKIRT:
            stResult.nBottomTypeLabel = 2;
            break;
        default:
            break;
        }

        /* 上身/下身颜色按连续标签段映射（12~18 / 19~25 → 协议枚举） */
        if (nLabel >= PERSON_LABEL_TOP_COLOR_FIRST && nLabel <= PERSON_LABEL_TOP_COLOR_LAST)
        {
            stResult.eTopColorLabel = personColorLabelToEnum(nLabel - PERSON_LABEL_TOP_COLOR_FIRST);
        }
        else if (nLabel >= PERSON_LABEL_BOTTOM_COLOR_FIRST && nLabel <= PERSON_LABEL_BOTTOM_COLOR_LAST)
        {
            stResult.eBottomColorLabel = personColorLabelToEnum(nLabel - PERSON_LABEL_BOTTOM_COLOR_FIRST);
        }
    }

    printDetectResults(stResult);
    return 0;
}
