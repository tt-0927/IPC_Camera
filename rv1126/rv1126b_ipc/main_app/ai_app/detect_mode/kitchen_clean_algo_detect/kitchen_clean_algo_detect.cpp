/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/detect_mode/kitchen_algo_detect/kitchen_algo_detect.cpp
 * @Date         : 2026-11-18
 * @Description  : 后厨清洗穿戴规范业务算法实现（取流框架，推理内核复用 algorithm_mode 纯检测组件）
 */

#ifdef CAP_SCENE_SAFE_CAMPUS

#include "kitchen_clean_algo_detect.hpp"

#include <algorithm>
#include <chrono>
#include <vector>

#include "common_process.h"
#include "event_configure.h" /* CEventConfigure */
#include "kitchen_detect.hpp"
#include "video_define.h"
#include "share_data.h"

/* 数据队列容量 */
#define QUEUE_MAX (2)

/* 灵敏度[1,100] 反向映射置信度区间，灵敏度越高门槛越低（沿用老 kitchen_clothing_sub_detector） */
#define SENS_CONFIDENCE_MAX (0.9f)
#define SENS_CONFIDENCE_MIN (0.1f)

/* 穿戴物归属门槛：穿戴物与某人的交集面积占穿戴物自身面积的比例需达此值 */
#define WEAR_OWNER_OVERLAP_RATIO (0.5f)

/* 穿戴物置信度门槛：穿戴类为小目标、置信度普遍偏低，固定低门槛；灵敏度映射门槛仅作用于人 */
#define WEAR_CONFIDENCE_THRESHOLD (0.0f)

/* 配置区域为 1920x1080 基准，转换到 AI 检测帧分辨率（VPSS_CHANNEL_AI 同源宏）；区域无效返回 false */
static bool convertRegionToAiFrame(const Alarm::Region_S &stSrcRegion, Alarm::Region_S &stDstRegion)
{
    stDstRegion = stSrcRegion;
    if (!stDstRegion.IsValid())
    {
        return false;
    }
    stDstRegion.ConvertResolution(PIXEL_WIDTH_1920, PIXEL_HEIGHT_1080, PIXEL_WIDTH_AI, PIXEL_HEIGHT_AI);
    return true;
}

/* 灵敏度[1,100] 反向映射置信度门槛（沿用老 kitchen_clothing_sub_detector 同名逻辑） */
static float sensitivityToConfidence(unsigned int nSensitivity)
{
    int nClampedSens = std::clamp(static_cast<int>(nSensitivity), 1, 100);
    float fConfidence = SENS_CONFIDENCE_MAX -
                        (nClampedSens - 1) * (SENS_CONFIDENCE_MAX - SENS_CONFIDENCE_MIN) / (100 - 1);

    return std::clamp(fConfidence, SENS_CONFIDENCE_MIN, SENS_CONFIDENCE_MAX);
}

/* 点是否在多边形内（射线法，点数<3 恒为外；对照 region_stay_processor.cpp 同名逻辑） */
static bool isPointInRegion(float fX, float fY, const Alarm::Region_S &stRegion)
{
    size_t nCount = std::min(static_cast<size_t>(stRegion.nPointNum), stRegion.aPoint.size());
    if (nCount < 3)
    {
        return false;
    }

    bool bInside = false;
    for (size_t i = 0, j = nCount - 1; i < nCount; j = i, ++i)
    {
        const Common::PosF_S &stCur = stRegion.aPoint[i];
        const Common::PosF_S &stPre = stRegion.aPoint[j];

        if (((stCur.fY > fY) != (stPre.fY > fY)) &&
            (fX < (stPre.fX - stCur.fX) * (fY - stCur.fY) / (stPre.fY - stCur.fY) + stCur.fX))
        {
            bInside = !bInside;
        }
    }

    return bInside;
}

/* 两个检测框的交集面积 */
static float calcOverlapArea(const DetectedTarget_S &stA, const DetectedTarget_S &stB)
{
    float fX1 = std::max(stA.fX1, stB.fX1);
    float fY1 = std::max(stA.fY1, stB.fY1);
    float fX2 = std::min(stA.fX2, stB.fX2);
    float fY2 = std::min(stA.fY2, stB.fY2);

    if (fX2 <= fX1 || fY2 <= fY1)
    {
        return 0.0f;
    }
    return (fX2 - fX1) * (fY2 - fY1);
}

/**
 * @brief   : 穿戴物归属到人：交集面积占穿戴物自身面积比例最大且达门槛的人
 * @note    : 厨师帽/戴口罩人脸为小目标（与人框 IoU 低），按"被谁包含"归属最稳
 * @return   {int} 归属人的下标，无归属返回 -1
 */
static int findOwnerPersonIndex(const DetectedTarget_S &stWear,
                                const std::vector<DetectedTarget_S> &vecPersons)
{
    const float fWearArea = (stWear.fX2 - stWear.fX1) * (stWear.fY2 - stWear.fY1);
    if (fWearArea <= 0.0f)
    {
        return -1;
    }

    int nBestIndex = -1;
    float fBestRatio = WEAR_OWNER_OVERLAP_RATIO;
    for (size_t i = 0; i < vecPersons.size(); i++)
    {
        const float fRatio = calcOverlapArea(stWear, vecPersons[i]) / fWearArea;
        if (fRatio > fBestRatio)
        {
            fBestRatio = fRatio;
            nBestIndex = static_cast<int>(i);
        }
    }

    return nBestIndex;
}

CKitchenCleanAlgoDetect::CKitchenCleanAlgoDetect()
 : m_dateQueue(QUEUE_MAX)
{
    m_bRunning.store(true);
    m_thread = std::thread(&CKitchenCleanAlgoDetect::run, this);
}

CKitchenCleanAlgoDetect::~CKitchenCleanAlgoDetect()
{
    /* 通知线程停止 */
    m_bRunning.store(false);
    m_condition.notify_all();
    MediaData_S stMediaData;
    m_dateQueue.pushOrReplace(stMediaData);
    if (m_thread.joinable())
    {
        m_thread.join();
    }
    unInit();
}

void CKitchenCleanAlgoDetect::recvMediaData(MediaData_S stMediaData)
{
    if (!m_bAlgoEnable.load())
    {
        dlog_debug("KITCHEN_CLEAN_ALGO_DETECT: 算法开关未启用");
        return;
    }

    if (m_RecvManager.handleEvent(stMediaData.stMediaParam.nChannel))
    {
        if (m_dateQueue.size() >= QUEUE_MAX)
        {
            dlog_error("KITCHEN_CLEAN_ALGO_DETECT: 数据队列满了");
        }
        m_dateQueue.pushOrReplace(stMediaData);
    }
}

void CKitchenCleanAlgoDetect::setAlgoEnCfg(const Event::AlgorithmConfig &stAlgoConfig)
{
    m_stAlgoCleanCfg.bEnable = stAlgoConfig.nKitchenCleaningClothingCompliance;

    /* 启用时拉取详细配置并下发 */
    if (stAlgoConfig.nKitchenCleaningClothingCompliance)
    {
        Alarm::KitchenCleaningClothingCompliance_S stInfo;
        CEventConfigure::instance()->get_configure(stInfo);
        setAlgoParamCfg(stInfo);
    }

    m_bAlgoEnable.store(stAlgoConfig.nKitchenCleaningClothingCompliance != 0);

    dlog_info("KITCHEN_CLEAN_ALGO_DETECT: 配置更新 后厨清洗穿戴规范[%d]", stAlgoConfig.nKitchenCleaningClothingCompliance);
}

void CKitchenCleanAlgoDetect::setAlgoParamCfg(const Alarm::KitchenCleaningClothingCompliance_S &stAlgoCfg)
{
    dlog_debug("KITCHEN_CLEAN_ALGO_DETECT: 设置后厨清洗穿戴规范参数 灵敏度[%u]", stAlgoCfg.stRule.nSensitivity);

    m_stAlgoCleanCfg = stAlgoCfg;

    /* 区域由 1920x1080 基准转到 AI 检测帧分辨率，无效区域保持不判定 */
    Alarm::Region_S stRegion;
    if (!convertRegionToAiFrame(stAlgoCfg.stRule.stRegion, stRegion))
    {
        dlog_error("KITCHEN_CLEAN_ALGO_DETECT: 检测区域无效，区域判定不生效");
    }
    m_stAlgoCleanCfg.stRule.stRegion = stRegion;
}

bool CKitchenCleanAlgoDetect::init()
{
    /* 重复 init 先释放旧组件，保证可重试 */
    if (m_pDetectComponent != nullptr)
    {
        unInit();
    }

    m_pDetectComponent = new CKitchenDetector(KITCHEN_DETECT_MODEL_CONFIG_PATH);
    if (m_pDetectComponent == nullptr || !m_pDetectComponent->init())
    {
        dlog_error("KITCHEN_CLEAN_ALGO_DETECT: 纯检测组件初始化失败 [%s]", KITCHEN_DETECT_MODEL_CONFIG_PATH);
        unInit();
        return false;
    }

    dlog_info("KITCHEN_CLEAN_ALGO_DETECT: 纯检测组件初始化成功 [%s]", KITCHEN_DETECT_MODEL_CONFIG_PATH);

    m_cleanAlarmStateMachine.reset();

    return true;
}

bool CKitchenCleanAlgoDetect::unInit()
{
    if (m_pDetectComponent != nullptr)
    {
        m_pDetectComponent->unInit();
        delete m_pDetectComponent;
        m_pDetectComponent = nullptr;
    }
    return true;
}

void CKitchenCleanAlgoDetect::run()
{
    MediaData_S stMediaData;

    while (m_bRunning.load())
    {
        /* lazy init：组件为空则初始化，失败延迟 1s 重试 */
        if (m_pDetectComponent == nullptr)
        {
            if (!init())
            {
                dlog_error("KITCHEN_CLEAN_ALGO_DETECT: 等待模型初始化");
                std::unique_lock<std::mutex> lock(m_mutex);
                m_condition.wait_for(lock, std::chrono::seconds(1), [this] {
                    return !m_bRunning.load();
                });
            }
            continue;
        }

        /* 阻塞获取 */
        m_dateQueue.pop(stMediaData, -1);
        if (stMediaData.nSize == 0)
        {
            /* 数据为空（含析构时的唤醒数据） */
            continue;
        }

        /* NV12 转 RGB */
        cv::Mat nv12Mat(
            stMediaData.stMediaParam.nVideoHeight * 3 / 2,
            stMediaData.stMediaParam.nVideoWidth,
            CV_8UC1,
            stMediaData.pData.get()
        );
        cv::Mat rgbMat;
        cv::cvtColor(nv12Mat, rgbMat, cv::COLOR_YUV2RGB_NV12);

        /* 检测（组件内部完成 letterbox + rknn 推理 + 坐标还原，阈值回落 json 默认值） */
        CKitchenDetector::InData_S stInData;
        stInData.inMat = rgbMat;
        std::vector<DetectedTarget_S> vecResults;
        if (m_pDetectComponent->process(stInData, vecResults) != 0)
        {
            continue;
        }

        /* 纯帧判定：区域内人员三要素任缺即触发 */
        processKitchenCleanDetect(vecResults, rgbMat);
    }
}

bool CKitchenCleanAlgoDetect::processKitchenCleanDetect(const std::vector<DetectedTarget_S> &vecResults,
                                              const cv::Mat &rgbMat)
{
    /* 事件未开启不参与判定 */
    if (!m_stAlgoCleanCfg.bEnable)
    {
        return false;
    }

    const float fConfidenceThresh = sensitivityToConfidence(m_stAlgoCleanCfg.stRule.nSensitivity);

    /* 第一步：收集人（类别 + 灵敏度映射置信度过滤，门槛仅作用于人） */
    std::vector<DetectedTarget_S> vecPersons;
    for (const auto &stTarget : vecResults)
    {
        if (stTarget.nLabel != KITCHEN_CLASS_PERSON)
        {
            continue;
        }

        if (stTarget.fConfidence < fConfidenceThresh)
        {
            continue;
        }
        vecPersons.push_back(stTarget);
    }

    /* 第二步：区域过滤（人员框中心点入区，区域无效则不限制） */
    const Alarm::Region_S &stRegion = m_stAlgoCleanCfg.stRule.stRegion;
    const bool bHasRegion =
        std::min(static_cast<size_t>(stRegion.nPointNum), stRegion.aPoint.size()) >= 3;

    std::vector<DetectedTarget_S> vecRegionPersons;
    for (const auto &stPerson : vecPersons)
    {
        const float fCenterX = (stPerson.fX1 + stPerson.fX2) / 2.0f;
        const float fCenterY = (stPerson.fY1 + stPerson.fY2) / 2.0f;
        if (bHasRegion && !isPointInRegion(fCenterX, fCenterY, stRegion))
        {
            continue;
        }
        vecRegionPersons.push_back(stPerson);
    }

    /* 第三步：穿戴归属（口罩证据按交集占比归属到区域内的人；衣服/帽子暂不参与判定） */
    std::vector<bool> vecHasMask(vecRegionPersons.size(), false);
    for (const auto &stTarget : vecResults)
    {
        /* 穿戴物为小目标、置信度普遍偏低，用固定低门槛；灵敏度门槛仅作用于人 */
        if (stTarget.fConfidence < WEAR_CONFIDENCE_THRESHOLD)
        {
            continue;
        }

        int nOwnerIndex = -1;
        switch (stTarget.nLabel)
        {
        case KITCHEN_CLASS_MASKED_FACE:
            nOwnerIndex = findOwnerPersonIndex(stTarget, vecRegionPersons);
            break;
        default:
            continue;
        }

        if (nOwnerIndex < 0)
        {
            continue;
        }

        vecHasMask[nOwnerIndex] = true;
    }

    /* 第四步：判定要素占位，区域内任一人缺口罩证据即违规；后续按清洁穿戴规范调整要素集合 */
    bool bAlarm = false;
    const DetectedTarget_S *pstHitPerson = nullptr;
    for (size_t i = 0; i < vecRegionPersons.size(); i++)
    {
        if (!vecHasMask[i])
        {
            bAlarm = true;
            pstHitPerson = &vecRegionPersons[i];
            break;
        }
    }

#ifdef ENABLE_TVSDK_SRC
    /* 组装触发上下文，状态机驱动事件开始/结束上报 */
    EventTriggerContext_S stContext;
    stContext.enEventType = Event::Type::KITCHEN_CLEANING_CLOTHING_COMPLIANCE;
    stContext.nChnId = 0;
    stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    /* 命中违规人员携带目标框与大小图 裁剪异常仅缺小图不影响上报 */
    if (bAlarm && pstHitPerson != nullptr)
    {
        stContext.nTargetId = -1;  /* 纯帧判定无跟踪，无目标跟踪 ID */
        stContext.nObjectType = OBJECT_TYPE_PEOPLE;
        stContext.fConfidence = pstHitPerson->fConfidence;
        stContext.nLeft   = static_cast<int>(pstHitPerson->fX1);
        stContext.nTop    = static_cast<int>(pstHitPerson->fY1);
        stContext.nRight  = static_cast<int>(pstHitPerson->fX2);
        stContext.nBottom = static_cast<int>(pstHitPerson->fY2);

        encode_mat_to_tvsdk_image(rgbMat, stContext.stPanoramaImage, JPEG_QUALITY_PANORAMA);

        const int nX1 = std::max(0, stContext.nLeft);
        const int nY1 = std::max(0, stContext.nTop);
        const int nX2 = std::min(rgbMat.cols, stContext.nRight);
        const int nY2 = std::min(rgbMat.rows, stContext.nBottom);
        if (nX2 > nX1 && nY2 > nY1)
        {
            cv::Mat targetMat = rgbMat(cv::Rect(nX1, nY1, nX2 - nX1, nY2 - nY1)).clone();
            encode_mat_to_tvsdk_image(targetMat, stContext.stTargetImage, JPEG_QUALITY_TARGET);
        }
    }
    m_cleanAlarmStateMachine.handleAlarmState(bAlarm, stContext);
#else
    (void)rgbMat;
    (void)pstHitPerson;
    m_cleanAlarmStateMachine.handleAlarmState(bAlarm, Event::Type::KITCHEN_CLEANING_CLOTHING_COMPLIANCE);
#endif

    return bAlarm;
}

#endif /* CAP_SCENE_SAFE_CAMPUS */
