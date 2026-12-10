/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/algorithm_mode/vehicle_attribute/vehicle_attribute.hpp
 * @Date         : 2026-11-12
 * @Description  : 机动车属性分析纯组件（不继承 CAlgorithm，不取流，由调用方驱动）
 */

#pragma once

#include <string>

#include <opencv2/opencv.hpp>

#include "alarm_define.h" /* Alarm::VehicleType_E / Alarm::PMNAttributeColor_E */

namespace Inference_NS
{
    class CAttribute;
}

/**
 * @brief  : 机动车属性结果：单张机动车图对应一个结果
 * @note   : 车型/颜色直接复用 ipc_share 协议枚举（组件内完成模型标签映射，
 *           与旧业务 buildMotorvehicleAlarmInfo 的映射一致，推送层无需再转换）；
 *           品牌为品牌中文名字符串（空表示未知，模型品牌枚举 ipc_share 无对应定义）
 */
typedef struct _VehicleAttributeTarget_S_
{
    Alarm::VehicleType_E      eVehicleType  = Alarm::VehicleType_E::UNKNOW;  /* 车型 */
    Alarm::PMNAttributeColor_E eVehicleColor = Alarm::PMNAttributeColor_E::UNKNOW; /* 颜色 */
    std::string               strVehicleBrand; /* 品牌（中文名） */
} VehicleAttributeTarget_S;

/**
 * @brief  : 机动车属性分析纯组件
 * @note   : 仅做分类（推理 + 标签映射），不含事件业务；输入 CV_8UC3 RGB 机动车图，
 *           尺寸须等于模型输入尺寸（组件不做内部缩放，调用方负责裁剪缩放，
 *           与旧 VehicleAttributeV2_0 调用方式一致），输出车型/颜色/品牌三类属性。
 *           模型原始标签：车型 0~8（与 Alarm::VehicleType_E 取值一致，越界输出 UNKNOW）、
 *           颜色 9~18、品牌 19~115（映射为品牌中文名，未知输出空串）。
 *           推理复用 Inference 层 CAttribute，不依赖 AiModules/Modules。
 *           移植自 share/ai_share/AiModules/Modules/VehicleAttribute（CVehicleAttributeV2_0）。
 */
class CVehicleAttributeModel
{
public:
    /* 分析参数（预留灵敏度映射入口，当前与旧实现一致不参与判定） */
    typedef struct _AnalyseParam_
    {
    } AnalyseParam_S;

    /* process 输入：机动车 RGB 图 + 参数 */
    typedef struct _InData_
    {
        cv::Mat        inMat; /* CV_8UC3 RGB 机动车图，尺寸须等于模型输入尺寸 */
        AnalyseParam_S stParam;
    } InData_S;

public:
    explicit CVehicleAttributeModel(const std::string &strJsonConfigPath);
    ~CVehicleAttributeModel();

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
     * @brief   : 机动车属性分析同步接口
     * @param    {InData_S} &stInData：输入机动车 RGB 图
     * @param    {VehicleAttributeTarget_S} &stResult：输出属性结果
     * @return   {int} 0：成功 -1：模型未初始化 -2：输入非法 -4：推理失败
     * @note    : 非线程安全：并发调用需调用方自行串行化
     */
    int process(const InData_S &stInData, VehicleAttributeTarget_S &stResult);

    /**
     * @brief   : 获取模型输入尺寸（init 成功后有效）
     * @param    {int &} nWidth：输出宽
     * @param    {int &} nHeight：输出高
     * @note    : 供调用方做裁剪缩放，换模型不改调用方代码
     */
    void getInputSize(int &nWidth, int &nHeight) const;

    /**
     * @brief   : 品牌标签值转名称（推送/显示用）
     * @param    {int} nBrand：模型品牌原始标签（19~115）
     * @return   {const char *} 品牌中文名，未知返回空串
     */
    static const char *brandToString(int nBrand);

    /**
     * @brief   : 车型枚举转名称
     * @param    {Alarm::VehicleType_E} eType：协议车型枚举
     * @return   {const char *} 车型中文名，未知返回"未知车辆类型"
     */
    static const char *typeToString(Alarm::VehicleType_E eType);

    /**
     * @brief   : 颜色枚举转名称
     * @param    {Alarm::PMNAttributeColor_E} eColor：协议颜色枚举
     * @return   {const char *} 颜色中文名，未知返回"未知颜色"
     */
    static const char *colorToString(Alarm::PMNAttributeColor_E eColor);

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
