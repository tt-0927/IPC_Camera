/*
 * @Author: zhengxh
 * @Date: 2026-10-21 09:34:36
 * @LastEditors: zhengxh
 * @LastEditTime: 2026-10-21 09:34:36
 * @Description: 人脸识别模块公共数据结构
 */

#pragma once

#include <algorithm>
#include <utility>
#include <vector>

#include "algorithm_define.hpp"     /* FrameContext_S, CloseupSource_S */
#include "common_process.h"          /* pointScaleUp, fillRGBToCenter */
#include "face_detect_model.hpp"    /* FaceDetectedTarget_S, cv::Mat */

/* 基础管线目标：检测+质量评分（主检测器产出），特化分析结果由子检测器自持 */
struct FaceBaseTarget_S
{
    explicit FaceBaseTarget_S(FaceDetectedTarget_S stResult)
        : stDetectResult(std::move(stResult))
    {
    }

    FaceDetectedTarget_S stDetectResult; /* 人脸检测结果 */
    float fQualityScore = 0.0F;          /* 人脸质量分数 */
};

/**
 * @brief 人脸框外扩1.5倍后等比缩放居中到指定尺寸黑底画布，产出模型输入小图
 * @note 纯图像工具，属性/表情等特化分析共用
 */
inline bool cropFaceForModel(const cv::Mat &stRgbImage,
                             const FaceDetectedTarget_S &stResult,
                             int nWidth,
                             int nHeight,
                             cv::Mat &stFaceImage)
{
    if (stRgbImage.empty() || nWidth <= 0 || nHeight <= 0)
    {
        return false;
    }

    int nX1 = std::max(0, std::min(stRgbImage.cols, static_cast<int>(stResult.fX1)));
    int nY1 = std::max(0, std::min(stRgbImage.rows, static_cast<int>(stResult.fY1)));
    int nX2 = std::max(0, std::min(stRgbImage.cols, static_cast<int>(stResult.fX2)));
    int nY2 = std::max(0, std::min(stRgbImage.rows, static_cast<int>(stResult.fY2)));
    pointScaleUp(nX1, nY1, nX2, nY2, stRgbImage.cols, stRgbImage.rows, 1.5);
    if (nX2 <= nX1 || nY2 <= nY1)
    {
        return false;
    }

    const cv::Rect stFaceRoi(nX1, nY1, nX2 - nX1, nY2 - nY1);
    stFaceImage = cv::Mat(nHeight, nWidth, CV_8UC3, cv::Scalar(0, 0, 0));
    return fillRGBToCenter(stRgbImage, stFaceRoi, stFaceImage);
}

/**
 * @brief 单帧检测上下文：帧源信息与基础管线结果（检测+质量），
 *        子检测器作为纯消费者读取，特化分析在子检测器内部自建数据
 */
struct DetectContext_S
{
    FrameContext_S stFrame;                        /* 帧源信息 */
    std::vector<FaceBaseTarget_S> vstDetectResult; /* 基础管线目标结果 */
};
