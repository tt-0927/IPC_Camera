/**
 * @FilePath     : face_attribute_processor.hpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-03
 * @Description  : 人脸属性识别处理器——抓拍 best 帧人脸缩放 192x192 送
 *                 FaceAttribute 模型推理，命中类别 dlog 打印（阶段一：仅打印，
 *                 不进事件/上报）。
 *
 * 调用样板对齐人脸比对 extractFeatureFromBest：VGS 裁剪缩放 + 同步推理，
 * 仅 Worker 回调线程调用，无新增线程与队列。宏关时本文件空编译
 * （CAP_AI_FACE_ATTRIBUTE 空编译闭环的实现层）。
 */

#pragma once

#if CAP_AI_FACE_ATTRIBUTE

#include "Attribute.hpp"
#include "ot_common_video.h"

namespace FaceDetectInternal
{
class CFaceAttributeProcessor
{
public:
    /**
     * @brief   : 加载属性模型（模型常驻，跟随人脸链路初始化）
     * @return  : {bool} true：加载成功 false：加载失败（属性识别禁用，不影响抓拍）
     */
    bool init();

    /**
     * @brief   : 释放属性模型
     * @return  : {void}
     */
    void deinit();

    /**
     * @brief   : 属性模型是否就绪
     * @return  : {bool} true：就绪
     */
    bool isReady() const
    {
        return m_pAttributeHandle != nullptr;
    }

    /**
     * @brief   : best 帧人脸属性识别：ROI 按比对同款约束对齐裁剪、缩放
     *            192x192 NV12 直送模型（色域转换与归一化由模型内完成），
     *            命中类别按组打印；任何失败仅告警，不影响抓拍主流程
     * @param    {int} nTrackId：目标编号（打印与排查标识）
     * @param    {ot_video_frame_info} *pFrame：best 帧（源帧分辨率）
     * @param    {ot_rect} &stRoi：人脸裁剪框（源帧坐标）
     * @return  : {void}
     */
    void processBestFrame(int nTrackId, const ot_video_frame_info *pFrame, const ot_rect &stRoi);

private:
    /* 属性推理句柄（init 成功后非空；模型常驻，内存与耗时板端实测记任务） */
    Inference_NS::CAttribute *m_pAttributeHandle = nullptr;
};
} // namespace FaceDetectInternal

#endif /* CAP_AI_FACE_ATTRIBUTE */
