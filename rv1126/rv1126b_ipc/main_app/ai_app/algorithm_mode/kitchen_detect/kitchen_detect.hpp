/*
 * @Author: zhengxh
 * @Date: 2026-10-22 08:56:19
 * @LastEditors: zhengxh
 * @LastEditTime: 2026-10-22 09:07:35
 * @Description: 厨房6类别检测纯组件
 */


#pragma once

#include <string>
#include <vector>

#include <opencv2/opencv.hpp>

#include "algorithm_define.hpp" /* DetectedTarget_S */

namespace Inference_NS
{
    class CYoloUltralytics;
}

/* 检测类别 ID */
const int KITCHEN_CLASS_PERSON        = 0;  /* 人 */
const int KITCHEN_CLASS_GLOVES        = 1;  /* 手套（对齐模型保留，不参与合规判定） */
const int KITCHEN_CLASS_CHEF_UNIFORM  = 2;  /* 厨师服 */
const int KITCHEN_CLASS_CHEF_HAT      = 3;  /* 厨师帽 */
const int KITCHEN_CLASS_MASKED_FACE   = 4;  /* 戴口罩人脸 */
const int KITCHEN_CLASS_UNMASKED_FACE = 5;  /* 没戴口罩人脸（显式缺口罩证据，参与合规判定，优先于戴口罩人脸） */

/**
 * @brief  : 厨房6类检测纯组件
 * @note   : 仅做检测（推理 + 前后处理），不含合规判定与事件业务；输入 RGB 图，
 *           输出全部目标框，由调用方按 label 处理。
 *           类别约定：0-人 1-手套 2-厨师服 3-厨师帽 4-戴口罩人脸 5-没戴口罩人脸
 *           （KITCHEN_CLASS_XXX，与模型 json 的 label_name 顺序一致；模型自带人
 *           类别，调用方可全图直推后按几何关系关联穿戴物，无需依赖人车非检测）。
 *           推理复用 Inference 层 CYoloUltralytics，不依赖 AiModules/Modules。
 */
class CKitchenDetector
{
public:
    /* 检测参数：阈值 <=0 时由推理库回落到 json 配置的默认值（预留灵敏度映射入口） */
    typedef struct _AnalyseParam_
    {
        float fBoxThreshold = -1.0f;
        float fNmsThreshold = -1.0f;
    } AnalyseParam_S;

    /* process 输入：RGB 图 + 参数 */
    typedef struct _InData_
    {
        cv::Mat        inMat; /* CV_8UC3 RGB，任意分辨率 */
        AnalyseParam_S stParam;
    } InData_S;

public:
    explicit CKitchenDetector(const std::string &strJsonConfigPath);
    ~CKitchenDetector();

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
     * @brief   : 厨房6类检测同步接口
     * @param    {InData_S} &stInData：输入 RGB 图 + 阈值参数
     * @param    {std::vector<DetectedTarget_S>} &vecResults：输出目标框（坐标为输入图分辨率），无目标时为空
     * @return   {int} 0：成功 -1：模型未初始化 -2：输入非法 -3：缩放失败 -4：推理失败
     * @note    : 非线程安全：并发调用需调用方自行串行化
     */
    int process(const InData_S &stInData, std::vector<DetectedTarget_S> &vecResults);

    /**
     * @brief   : 类别 ID 转名称
     * @param    {int} label：类别 ID（KITCHEN_CLASS_XXX）
     * @return   {std::string} 类别名称，越界返回"未知"
     * @note    : 静态工具接口，无需实例即可调用
     */
    static std::string labelToString(int label);

private:
    /**
     * @brief   : 等比缩放并居中补黑至模型输入尺寸（letterbox）
     * @return   {bool} true：成功 false：输入为空
     */
    bool resizeAndPad(const cv::Mat &inputImage, cv::Mat &outputImage,
                      float &fScale, int &nPadX, int &nPadY);

    /**
     * @brief   : 将 letterbox 坐标系的检测框还原到原图坐标系（原地修改）
     */
    void restoreCoords(std::vector<DetectedTarget_S> &vecResults,
                       float fScale, int nPadX, int nPadY,
                       int nOriWidth, int nOriHeight);

private:
    /* 推理句柄 */
    Inference_NS::CYoloUltralytics *m_pYoloHandle = nullptr;

    /* 模型配置文件路径 */
    std::string m_strJsonConfigPath;

    /* 模型输入尺寸（init 后以 getSizeLimit 实测为准，不写死） */
    int m_nLimitWidth  = 640;
    int m_nLimitHeight = 640;
    int m_nLimitChannel = 3;
};
