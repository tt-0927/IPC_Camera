/**
 * @FilePath     : face_attribute_processor.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-03
 * @Description  : 人脸属性识别处理器实现——VGS 裁剪缩放 192x192 NV12 送
 *                 CAttribute 同步推理，命中类别按组拼一行 dlog 打印。
 */

#include "face_attribute_processor.hpp"

#if CAP_AI_FACE_ATTRIBUTE

#include <algorithm>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include "algorithm.hpp"
#include "dlog.h"
#include "path_define.h"
#include "share_data.h"

namespace
{
/* 属性模型输入宽度（ai_face_attribute.json pre_process.size） */
constexpr int FACE_ATTRIBUTE_INPUT_WIDTH = 192;
/* 属性模型输入高度 */
constexpr int FACE_ATTRIBUTE_INPUT_HEIGHT = 192;
/* 属性类别总数（ai_face_attribute.json post_precess.cls_num） */
constexpr int FACE_ATTRIBUTE_CLASS_NUM = 15;

/*
 * 属性类别中文名，下标即模型输出 label：
 * 0~4 性别+年龄段，5~7 佩戴物，8~14 表情。
 * 顺序与分组来源：ipc_platform/environment/config/design_data/class_name_en.txt
 * （male/child/youth/middle-aged/elderly/glasses/beard/mask/neutral/angry/
 *   happy/sad/surprised/fearful/disgusted）与 ai_face_attribute.json 的 cls_group。
 */
const char *const FACE_ATTRIBUTE_CLASS_NAMES[FACE_ATTRIBUTE_CLASS_NUM] = {
    "男性",     "小孩",     "青年",     "中年",     "老年",                            /* 0~4  性别+年龄段 */
    "戴眼镜",   "有胡子",   "戴口罩",                                                  /* 5~7  佩戴物 */
    "表情中性", "表情愤怒", "表情开心", "表情悲伤", "表情惊讶", "表情恐惧", "表情厌恶" /* 8~14 表情 */
};
} // namespace

namespace FaceDetectInternal
{
bool CFaceAttributeProcessor::init()
{
    if (m_pAttributeHandle != nullptr)
    {
        return true;
    }

    m_pAttributeHandle = new Inference_NS::CAttribute(AI_FACE_ATTRIBUTE_CONFIG_FILE);
    if (!m_pAttributeHandle->init())
    {
        /* 配置或模型文件缺失、DDR 不足等都会走到这里：属性识别禁用，抓拍不受影响 */
        dlog_error("[人脸属性] 属性模型加载失败（配置%s），属性识别禁用", AI_FACE_ATTRIBUTE_CONFIG_FILE);
        delete m_pAttributeHandle;
        m_pAttributeHandle = nullptr;
        return false;
    }

    dlog_info("[人脸属性] 属性模型加载成功");
    return true;
}

void CFaceAttributeProcessor::deinit()
{
    if (m_pAttributeHandle != nullptr)
    {
        delete m_pAttributeHandle;
        m_pAttributeHandle = nullptr;
    }
}

void CFaceAttributeProcessor::processBestFrame(int nTrackId, const ot_video_frame_info *pFrame, const ot_rect &stRoi)
{
    if (m_pAttributeHandle == nullptr || pFrame == nullptr)
    {
        return;
    }
    if (stRoi.width <= 0 || stRoi.height <= 0)
    {
        return;
    }

    /*
     * 裁剪框按 VGS 约束回退对齐（x 16 / y 4 像素）并 clamp 到源帧内，
     * 与比对特征提取同一口径（stRoi 已是源帧坐标）。
     */
    const int nFrameWidth = static_cast<int>(pFrame->video_frame.width);
    const int nFrameHeight = static_cast<int>(pFrame->video_frame.height);
    Common::RectInfo_S stFaceRect;
    stFaceRect.nX1 = std::min(ALIGN_BACK(static_cast<int>(stRoi.x), 16), nFrameWidth - 1);
    stFaceRect.nY1 = std::min(ALIGN_BACK(static_cast<int>(stRoi.y), 4), nFrameHeight - 1);
    stFaceRect.nX2 = std::min(ALIGN_BACK(static_cast<int>(stRoi.x) + static_cast<int>(stRoi.width), 16), nFrameWidth);
    stFaceRect.nY2 = std::min(ALIGN_BACK(static_cast<int>(stRoi.y) + static_cast<int>(stRoi.height), 4), nFrameHeight);
    if (stFaceRect.nX2 <= stFaceRect.nX1 || stFaceRect.nY2 <= stFaceRect.nY1)
    {
        dlog_warn("[人脸属性] 目标%d 最佳帧裁剪框无效，跳过属性识别 [%d,%d,%d,%d]",
                  nTrackId,
                  stFaceRect.nX1,
                  stFaceRect.nY1,
                  stFaceRect.nX2,
                  stFaceRect.nY2);
        return;
    }

    /* 裁剪帧：人脸局部图，缩放完成后立即销毁，不跨帧 */
    ot_video_frame_info stCropFrame;
    memset(&stCropFrame, 0, sizeof(stCropFrame));
    const unsigned int unCropWidth = static_cast<unsigned int>(stFaceRect.nX2 - stFaceRect.nX1);
    const unsigned int unCropHeight = static_cast<unsigned int>(stFaceRect.nY2 - stFaceRect.nY1);
    if (TD_SUCCESS != mppVgs_create_video_frame_info(unCropWidth, unCropHeight, OT_PIXEL_FORMAT_YVU_SEMIPLANAR_420, &stCropFrame))
    {
        return;
    }

    /* 属性模型输入帧：192x192 */
    ot_video_frame_info stFaceFrame;
    memset(&stFaceFrame, 0, sizeof(stFaceFrame));
    bool bReady = false;
    do
    {
        ot_rect stCropRect;
        stCropRect.x = stFaceRect.nX1;
        stCropRect.y = stFaceRect.nY1;
        stCropRect.width = unCropWidth;
        stCropRect.height = unCropHeight;
        /* VGS 裁剪只读源帧，接口未标 const */
        if (TD_SUCCESS != mppVgs_crop(const_cast<ot_video_frame_info *>(pFrame), &stCropFrame, &stCropRect))
        {
            dlog_error("[人脸属性] 目标%d 最佳帧人脸裁剪失败", nTrackId);
            break;
        }
        if (TD_SUCCESS != mppVgs_create_video_frame_info(FACE_ATTRIBUTE_INPUT_WIDTH,
                                                         FACE_ATTRIBUTE_INPUT_HEIGHT,
                                                         OT_PIXEL_FORMAT_YVU_SEMIPLANAR_420,
                                                         &stFaceFrame))
        {
            break;
        }
        if (TD_SUCCESS != mppVgs_scale(&stCropFrame, &stFaceFrame))
        {
            mppVgs_destroy_video_frame_info(&stFaceFrame);
            break;
        }
        bReady = true;
    }
    while (false);
    mppVgs_destroy_video_frame_info(&stCropFrame);
    if (!bReady)
    {
        return;
    }

    /*
     * 同步推理（调用口径对齐比对特征提取）：候选像素只存在于本函数栈上，
     * 推理完成即毁；NV12 数据直送，尺寸按 inferenceInfe 校验口径传元素数*sizeof(float)。
     */
    bool bInferOk = false;
    std::vector<Inference_NS::ClsData_S> vClsDatas;
    do
    {
        Inference_NS::InputData_S stInputData;
        stInputData.pData = reinterpret_cast<float *>(stFaceFrame.video_frame.virt_addr[0]);
        stInputData.nDataSize = static_cast<int>(FACE_ATTRIBUTE_INPUT_WIDTH * FACE_ATTRIBUTE_INPUT_HEIGHT * 1.5) * sizeof(float);
        if (!m_pAttributeHandle->inference(stInputData, vClsDatas))
        {
            dlog_warn("[人脸属性] 目标%d 属性推理失败", nTrackId);
            break;
        }
        if (vClsDatas.empty() || vClsDatas[0].vCls.empty())
        {
            /* 后处理按组过滤：全部组低于置信度门限时无命中类别，属正常业务结果 */
            dlog_info("[人脸属性] 目标%d 属性识别完成，全部类别未过置信度门限", nTrackId);
            bInferOk = true;
            break;
        }
        bInferOk = true;
    }
    while (false);
    mppVgs_destroy_video_frame_info(&stFaceFrame);
    if (!bInferOk)
    {
        return;
    }

    /* 命中类别拼一行打印：现场按"目标N + 属性 + 置信度"读结果 */
    std::ostringstream oss;
    for (size_t i = 0; i < vClsDatas[0].vCls.size(); ++i)
    {
        const int nLabel = vClsDatas[0].vCls[i].nLabel;
        if (nLabel < 0 || nLabel >= FACE_ATTRIBUTE_CLASS_NUM)
        {
            continue;
        }
        if (i > 0)
        {
            oss << "；";
        }
        oss << FACE_ATTRIBUTE_CLASS_NAMES[nLabel] << " 置信度" << vClsDatas[0].vCls[i].fConfidence;
    }
    if (oss.tellp() > 0)
    {
        dlog_info("[人脸属性] 目标%d：%s", nTrackId, oss.str().c_str());
    }
}
} // namespace FaceDetectInternal

#endif /* CAP_AI_FACE_ATTRIBUTE */
