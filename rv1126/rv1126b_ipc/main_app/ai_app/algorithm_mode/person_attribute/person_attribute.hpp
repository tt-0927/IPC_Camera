/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/algorithm_mode/person_attribute/person_attribute.hpp
 * @Date         : 2026-11-12
 * @Description  : 行人属性分析纯组件（不继承 CAlgorithm，不取流，由调用方驱动）
 */

#pragma once

#include <string>

#include <opencv2/opencv.hpp>

#include "alarm_define.h" /* Alarm::PMNAttributeColor_E */

namespace Inference_NS
{
    class CAttribute;
}

/* 行人属性结果：单张行人图对应一个结果
   （物品/年龄/上下装标签约定与旧 PresonAttributeV2_0 一致；
   颜色复用 ipc_share 协议枚举 Alarm::PMNAttributeColor_E，组件内完成模型标签映射） */
typedef struct _PersonAttributeTarget_S_
{
    bool bIsMale           = false; /* 是否男性 */
    bool bBackPack         = false; /* 双肩包 */
    bool bHat              = false; /* 帽子 */
    bool bPostManBag       = false; /* 邮差包 */
    bool bHandBag          = false; /* 手提袋 */
    bool bUmbrella         = false; /* 雨伞 */
    int  nAgeLabel         = 0;     /* 年龄标签 0~4：0-14/15-29/30-44/45-59/60+ */
    int  nTopTypeLabel     = 0;     /* 上装类型 0~2：短袖/长袖/背心 */
    int  nBottomTypeLabel  = 0;     /* 下装类型 0~2：短裤/长裤/长裙 */
    Alarm::PMNAttributeColor_E eTopColorLabel    = Alarm::PMNAttributeColor_E::UNKNOW; /* 上身颜色 */
    Alarm::PMNAttributeColor_E eBottomColorLabel = Alarm::PMNAttributeColor_E::UNKNOW; /* 下身颜色 */
} PersonAttributeTarget_S;

/**
 * @brief  : 行人属性分析纯组件
 * @note   : 仅做分类（推理 + 标签映射），不含事件业务；输入 CV_8UC3 RGB 行人图，
 *           尺寸须等于模型输入尺寸（组件不做内部缩放，调用方负责裁剪缩放，
 *           与旧 PresonAttributeV2_0 调用方式一致），输出性别/年龄/物品/上下装类型与颜色。
 *           颜色输出直接复用 ipc_share 协议枚举 Alarm::PMNAttributeColor_E
 *           （模型原始颜色标签 0~6 → BLACK/GRAY/ORANGE/PINK/RED/WHITE/YELLOW，
 *           与旧业务 buildPersonAlarmInfo 映射一致），推送层无需再转换。
 *           推理复用 Inference 层 CAttribute，不依赖 AiModules/Modules。
 *           移植自 share/ai_share/AiModules/Modules/PresonAttribute（CPresonAttributeV2_0）。
 *           旧实现的阈值成员在 process 中未使用，此处保持一致：仅做标签映射，不做置信度过滤。
 */
class CPersonAttribute
{
public:
    /* 分析参数（预留灵敏度映射入口，当前与旧实现一致不参与判定） */
    typedef struct _AnalyseParam_
    {
    } AnalyseParam_S;

    /* process 输入：行人 RGB 图 + 参数 */
    typedef struct _InData_
    {
        cv::Mat        inMat; /* CV_8UC3 RGB 行人图，尺寸须等于模型输入尺寸 */
        AnalyseParam_S stParam;
    } InData_S;

public:
    explicit CPersonAttribute(const std::string &strJsonConfigPath);
    ~CPersonAttribute();

    /**
     * @brief   : 加载模型
     * @return   {bool} true：成功 false：失败（可修复后重新调用）
     * @note    : 只读取 json 配置加载推理句柄；失败时内部会清理半初始化状态
     */
    bool init();

    /**
     * @brief   : 释放模型
     * @return   {bool} true：成功
     * @note    : 重复调用安全；调用方需保证 unInit 后不再调用 process
     */
    bool unInit();

    /**
     * @brief   : 行人属性分析同步接口
     * @param    {InData_S} &stInData：输入行人 RGB 图
     * @param    {PersonAttributeTarget_S} &stResult：输出属性结果
     * @return   {int} 0：成功 -1：模型未初始化 -2：输入非法 -4：推理失败
     * @note    : 非线程安全：并发调用需调用方自行串行化
     */
    int process(const InData_S &stInData, PersonAttributeTarget_S &stResult);

    /**
     * @brief   : 获取模型输入尺寸（init 成功后有效）
     * @param    {int &} nWidth：输出宽
     * @param    {int &} nHeight：输出高
     * @note    : 供调用方做裁剪缩放，换模型不改调用方代码
     */
    void getInputSize(int &nWidth, int &nHeight) const;

private:
    /* 推理句柄 */
    Inference_NS::CAttribute *m_pInferHandle = nullptr;

    /* 模型配置文件路径 */
    std::string m_strJsonConfigPath;

    /* 模型输入尺寸（init 后以 getSizeLimit 实测为准，不写死） */
    int m_nLimitWidth   = 192;
    int m_nLimitHeight  = 256;
    int m_nLimitChannel = 0;
};
