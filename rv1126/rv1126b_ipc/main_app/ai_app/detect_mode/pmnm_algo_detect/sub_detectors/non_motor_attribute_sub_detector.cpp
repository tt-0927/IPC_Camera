/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/sub_detectors/non_motor_attribute_sub_detector.cpp
 * @Date         : 2026-11-12
 * @Description  : 非机动车属性分析子处理器实现
 */

#include "non_motor_attribute_sub_detector.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "capture_database.h"
#include "common_process.h" /* is_in_region / send_detectionResult_to_osd / encode_mat_to_tvsdk_image */
#include "dlog.h"
#include "event_configure.h"
#include "non_motor_attribute.hpp"
#include "path_define.h" /* CAPTURE_PATH */
#include "share_data.h"  /* JPEG_QUALITY_* / PIXEL_WIDTH_AI */
#include "storage_manage.h"
#include "task_publish.h"
#include "time_utils.h"

#ifdef ENABLE_TVSDK_SRC
#include "control_manage.h"
#endif

namespace
{

/* 已分析跟踪 ID 集合上限：超限清空（目标重离开/重进入语义，防止长期运行无限增长） */
constexpr size_t ANALYZED_TRACK_ID_MAX = 4096;

/* 组件属性结果 → AC/TVSDK 推送结构（组件输出已是协议枚举，直接填充） */
Alarm::NonMotorvehicleAlarmInfo_S build_non_motor_alarm_info(const NonMotorAttributeTarget_S &stResult)
{
    Alarm::NonMotorvehicleAlarmInfo_S stInfo;

    stInfo.stNonMotorvehicleAlarmAttribute.eNonMotorizedVehicleType  = stResult.eNonMotorizedVehicleType;
    stInfo.stNonMotorvehicleAlarmAttribute.eNonMotorizedVehicleColor = stResult.eNonMotorizedVehicleColor;

    return stInfo;
}

/* 保存全景大图（照搬原 group2 saveFullImage：RGB 输入转 BGR 落盘） */
std::string save_full_image(const cv::Mat &matRgb, const std::string &strPicType,
                            const std::string &strDate, const std::string &strTimestamp)
{
    if (matRgb.empty() ||
        SD_CARD_STATUS_E::NORMAL != CStorageManage::instance()->get_SdCardStatus())
    {
        return "";
    }

    const std::string strFullPath = std::string(CAPTURE_PATH) + "/" + strDate;
    struct stat stInfo;
    if (stat(strFullPath.c_str(), &stInfo) != 0)
    {
        const std::string strCmd = "mkdir -p \"" + strFullPath + "\"";
        if (system(strCmd.c_str()) != 0)
        {
            dlog_error("NON_MOTOR_ATTRIBUTE_SUB: 目录创建失败[%s]", strCmd.c_str());
            return "";
        }
    }

    /* 抓图路径 + 日期（YYYYMMDD）+ 时间（HHMMSSmmm）+ 图片类型 + 联动类型.jpg（与原命名一致） */
    const std::string strFilename = std::string(CAPTURE_PATH) + "/" + strDate + "/" + strDate + "_" +
                                    strTimestamp + "_" + strPicType + "_" +
                                    std::to_string(int(Alarm::LinkageType::UPLOAD_PANORAMIC_IMAGE)) + ".jpg";

    cv::Mat matBgr;
    cv::cvtColor(matRgb, matBgr, cv::COLOR_RGB2BGR);
    const std::vector<int> vecJpegParams = {cv::IMWRITE_JPEG_QUALITY, JPEG_QUALITY_PANORAMA};
    return cv::imwrite(strFilename, matBgr, vecJpegParams) ? strFilename : "";
}

/* 保存目标小图（照搬原 group2 saveTargetImage：BGR 输入直接落盘） */
std::string save_target_image(const cv::Mat &matTargetBgr, const std::string &strPicType,
                              const std::string &strTimestamp, int nSeq)
{
    if (matTargetBgr.empty() ||
        SD_CARD_STATUS_E::NORMAL != CStorageManage::instance()->get_SdCardStatus())
    {
        return "";
    }

    const std::string strCurrentDate = TimeUtils_NS::get_currentDate();
    const std::string strFullPath = std::string(CAPTURE_PATH) + "/" + strCurrentDate;
    struct stat stInfo;
    if (stat(strFullPath.c_str(), &stInfo) != 0)
    {
        const std::string strCmd = "mkdir -p \"" + strFullPath + "\"";
        if (system(strCmd.c_str()) != 0)
        {
            dlog_error("NON_MOTOR_ATTRIBUTE_SUB: 目录创建失败[%s]", strCmd.c_str());
            return "";
        }
    }

    /* 抓图路径 + 日期 + 时间 + 图片类型 + 序号(%02d) + 联动类型.jpg（与原命名一致） */
    char szSeq[8] = {0};
    snprintf(szSeq, sizeof(szSeq), "%02d", nSeq);
    const std::string strFilename = std::string(CAPTURE_PATH) + "/" + strCurrentDate + "/" +
                                    strCurrentDate + "_" + strTimestamp + "_" +
                                    strPicType + szSeq + "_" +
                                    std::to_string(int(Alarm::LinkageType::UPLOAD_TARGET_IMAGE)) + ".jpg";

    const std::vector<int> vecJpegParams = {cv::IMWRITE_JPEG_QUALITY, JPEG_QUALITY_TARGET};
    return cv::imwrite(strFilename, matTargetBgr, vecJpegParams) ? strFilename : "";
}

/* 保存图片信息至抓图数据库（照搬原 group2 saveToDatebase，同时更新目录总量统计） */
int save_to_database(const std::string &strFilename, Event::Type_E eEventType)
{
    using namespace Db;
    Capture_NS::CaptureInfo_S stInfo;

    const std::string strCurrentDate = TimeUtils_NS::get_currentDateWithDash();
    const std::string strCurrentTime = TimeUtils_NS::get_currentTimeWithColon();

    stInfo.nChnId       = 0;
    stInfo.strImagePath = strFilename;
    stInfo.strStartTime = strCurrentDate + " " + strCurrentTime;
    stInfo.strEndTime   = stInfo.strStartTime;
    stInfo.enType       = eEventType;
    try
    {
        stInfo.nImageSize = PosixFs_NS::file_size(strFilename);
    }
    catch (...)
    {
        dlog_warn("NON_MOTOR_ATTRIBUTE_SUB: 文件不存在[%s]", strFilename.c_str());
        stInfo.nImageSize = 0;
    }

    /* 添加图片信息至数据库表 */
    CCaptureDatabase::instance()->add(stInfo);

    /* 更新图片数量、总大小至数据库表 */
    Capture_NS::CaptureDirInfo_S stDirInfo;
    stDirInfo.nChnId = 0;
    const int nRet = CCaptureDatabase::instance()->get_itemInfo(stDirInfo);
    stDirInfo.nTotalSize += (long long)stInfo.nImageSize;
    stDirInfo.nCount++;

    if (nRet < 0)
    {
        CCaptureDatabase::instance()->add(stDirInfo);
    }
    else
    {
        CCaptureDatabase::instance()->update(stDirInfo);
    }

    return 0;
}

#ifdef ENABLE_TVSDK_SRC
/* TVSDK 抓拍告警公共字段填充（照搬原 group2 fill_tvsdk_capture_base：单目标小图 + 图片绑定 + 毫秒时间戳） */
void fill_tvsdk_capture_base(NET_AlarmCaptureInfo_S &stInfo,
                             UINT32 uAlarmType,
                             UINT32 uCaptureType,
                             int nChannel,
                             const cv::Mat &srcData,
                             const std::vector<unsigned char> &vecPanoramaJpeg,
                             const cv::Rect &stTargetRect,
                             UINT32 uTargetType,
                             const std::vector<unsigned char> &vecTargetJpeg)
{
    stInfo.uAlarmType = uAlarmType;
    stInfo.uChannel = static_cast<UINT32>(std::max(0, nChannel));
    stInfo.uCaptureType = uCaptureType;
    stInfo.llTimestampMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::system_clock::now().time_since_epoch())
                               .count();
    stInfo.uPanoramaWidth = static_cast<UINT32>(std::max(0, srcData.cols));
    stInfo.uPanoramaHeight = static_cast<UINT32>(std::max(0, srcData.rows));
    stInfo.stPanoramaImg.pData = const_cast<BYTE *>(reinterpret_cast<const BYTE *>(vecPanoramaJpeg.data()));
    stInfo.stPanoramaImg.uDataLen = static_cast<UINT32>(vecPanoramaJpeg.size());

    stInfo.uCropCount = 1;
    NET_CropImage_S &stCrop = stInfo.stCropImages[0];
    stCrop.uCropX = static_cast<UINT32>(std::max(0, stTargetRect.x));
    stCrop.uCropY = static_cast<UINT32>(std::max(0, stTargetRect.y));
    stCrop.uCropWidth = static_cast<UINT32>(std::max(0, stTargetRect.width));
    stCrop.uCropHeight = static_cast<UINT32>(std::max(0, stTargetRect.height));
    stCrop.uTargetType = uTargetType;
    stCrop.nTrackID = -1;
    stCrop.stImage.pData = const_cast<BYTE *>(reinterpret_cast<const BYTE *>(vecTargetJpeg.data()));
    stCrop.stImage.uDataLen = static_cast<UINT32>(vecTargetJpeg.size());
}
#endif

} /* namespace */

CNonMotorAttributeSubDetector::CNonMotorAttributeSubDetector()
{
}

CNonMotorAttributeSubDetector::~CNonMotorAttributeSubDetector()
{
    unInitComponent();
}

void CNonMotorAttributeSubDetector::updateConfig(bool bEnable)
{
    /* 自拉配置（与既有子检测器风格一致）：总开关 AND 业务配置开关 */
    Alarm::NonMotorVehicleDetection_S stCfg;
    CEventConfigure::instance()->get_configure(stCfg);
    const bool bEffectiveEnable = bEnable && stCfg.bEnable;

    /* 灵敏度映射置信度阈值（照搬原 group2：灵敏度越大阈值越低，默认区间 0.1~0.9） */
    const int nClampedSens = std::clamp(static_cast<int>(stCfg.nSensitivity), 1, 100);
    float fThreshold = 0.9f - (nClampedSens - 1) * (0.9f - 0.1f) / (100.0f - 1.0f);
    fThreshold = std::clamp(fThreshold, 0.1f, 0.9f);

    /* 联动"上传SD卡"字段：勾选才抓图到 SD 卡，TVSDK 二进制直推不受影响 */
    const bool bUploadSdCard = std::find(stCfg.stLinkageList.tradition.begin(),
                                         stCfg.stLinkageList.tradition.end(),
                                         int(Alarm::LinkageType::UPLOAD_SD_CARD)) != stCfg.stLinkageList.tradition.end();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_bEnable       = bEffectiveEnable;
        m_bUploadSdCard = bUploadSdCard;
        m_fThreshold    = fThreshold;
        m_stRegion      = stCfg.stRegion; /* 1920x1080 基准，AI 帧同坐标系，无需换算 */
    }

    dlog_info("NON_MOTOR_ATTRIBUTE_SUB: 配置更新 启用[%d] 上传SD[%d] 灵敏度[%u] 阈值[%.3f]",
              bEffectiveEnable, bUploadSdCard, stCfg.nSensitivity, fThreshold);
}

bool CNonMotorAttributeSubDetector::initComponent()
{
    if (m_pComponent != nullptr)
    {
        return true;
    }

    m_pComponent = new CNonMotorAttributeModel(NON_MOTOR_ATTRIBUTE_MODEL_CONFIG_PATH);
    if (m_pComponent == nullptr || !m_pComponent->init())
    {
        dlog_error("NON_MOTOR_ATTRIBUTE_SUB: 纯组件初始化失败 [%s]", NON_MOTOR_ATTRIBUTE_MODEL_CONFIG_PATH);
        unInitComponent();
        return false;
    }

    m_pComponent->getInputSize(m_nInputWidth, m_nInputHeight);
    dlog_info("NON_MOTOR_ATTRIBUTE_SUB: 纯组件初始化成功 输入尺寸[%dx%d]", m_nInputWidth, m_nInputHeight);
    return true;
}

void CNonMotorAttributeSubDetector::unInitComponent()
{
    if (m_pComponent != nullptr)
    {
        m_pComponent->unInit();
        delete m_pComponent;
        m_pComponent = nullptr;
    }
}

int CNonMotorAttributeSubDetector::process(const cv::Mat &rgbMat,
                                           const std::vector<TrackedTarget_S> &vecTrackedTarget,
                                           int nChannel)
{
    /* 配置快照（短锁，不覆盖推理） */
    bool bEnable = false;
    bool bUploadSdCard = false;
    float fThreshold = 0.5f;
    Alarm::Region_S stRegion;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        bEnable       = m_bEnable;
        bUploadSdCard = m_bUploadSdCard;
        fThreshold    = m_fThreshold;
        stRegion      = m_stRegion;
    }

    /* 置信度 + 区域过滤 */
    std::vector<TrackedTarget_S> vecFiltered;
    if (bEnable && !rgbMat.empty())
    {
        for (const auto &stTarget : vecTrackedTarget)
        {
            if (stTarget.fConfidence < fThreshold)
            {
                continue;
            }

            Common::RectInfo_S stRect;
            stRect.nX1 = static_cast<int>(stTarget.fX1);
            stRect.nY1 = static_cast<int>(stTarget.fY1);
            stRect.nX2 = static_cast<int>(stTarget.fX2);
            stRect.nY2 = static_cast<int>(stTarget.fY2);
            if (!is_in_region(stRegion, stRect))
            {
                continue;
            }

            vecFiltered.push_back(stTarget);
        }
    }

    /* 过滤后目标框上报 OSD（AI 帧坐标系） */
    sendBoxesToOsd(vecFiltered);

    if (bEnable && !vecFiltered.empty())
    {
        /* 帧抓图信息：日期、时间戳同刻取出，本帧大图/小图共用；大图整帧只保存一次 */
        m_strDate        = TimeUtils_NS::get_currentDate();
        m_strTimestamp   = TimeUtils_NS::get_currentTimeMs();
        m_strFullPicture = "";

        /* lazy 初始化组件（有目标才加载模型）；失败跳过分析，状态机照常喏（与原逻辑一致） */
        if (initComponent())
        {
            /* 已分析集合超限清空 */
            if (m_setAnalyzedTrackIds.size() > ANALYZED_TRACK_ID_MAX)
            {
                m_setAnalyzedTrackIds.clear();
            }

            int nSeq = 1;
            for (const auto &stTarget : vecFiltered)
            {
                /* 跟踪 ID 去重：同一目标持续在画面内只分析一次 */
                if (stTarget.nTrackId >= 0 && m_setAnalyzedTrackIds.count(stTarget.nTrackId) > 0)
                {
                    continue;
                }

                analyzeTarget(rgbMat, stTarget, nChannel, nSeq);

                if (stTarget.nTrackId >= 0)
                {
                    m_setAnalyzedTrackIds.insert(stTarget.nTrackId);
                }
            }
        }
    }

    /* 事件状态机：属性分析（存图/入库/推送/TVSDK）之后触发，与原 pnmAttributeAnalysis 顺序一致，
       事件开始的联动（上传中心/图片上传）能立即取到最新抓图 */
    EventTriggerContext_S stContext;
    stContext.enEventType = Event::Type_E::NONMOTORVEHICLE_ATTRIBUTE;
    stContext.nChnId = nChannel;
    stContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::system_clock::now().time_since_epoch())
                                .count();
    m_stateMachine.handleAlarmState(!vecFiltered.empty(), stContext);

    return 0;
}

void CNonMotorAttributeSubDetector::analyzeTarget(const cv::Mat &rgbMat,
                                                  const TrackedTarget_S &stTarget,
                                                  int nChannel,
                                                  int &nSeq)
{
    /* 目标框钳位到帧边界 */
    const int nLeft   = std::max(0, static_cast<int>(std::floor(stTarget.fX1)));
    const int nTop    = std::max(0, static_cast<int>(std::floor(stTarget.fY1)));
    const int nRight  = std::min(rgbMat.cols, static_cast<int>(std::ceil(stTarget.fX2)));
    const int nBottom = std::min(rgbMat.rows, static_cast<int>(std::ceil(stTarget.fY2)));
    if (nRight <= nLeft || nBottom <= nTop)
    {
        return;
    }
    const int nWidth  = nRight - nLeft;
    const int nHeight = nBottom - nTop;

    /* 抓拍框重点向上外扩，以保留骑行人的上半身和头部（与原逻辑一致：X 0.15 / 上 0.75 / 下 0.10） */
    const int nMarginX      = static_cast<int>(nWidth * 0.15f);
    const int nMarginTop    = static_cast<int>(nHeight * 0.75f);
    const int nMarginBottom = static_cast<int>(nHeight * 0.10f);
    const int nExLeft   = std::max(0, nLeft - nMarginX);
    const int nExTop    = std::max(0, nTop - nMarginTop);
    const int nExRight  = std::min(rgbMat.cols, nRight + nMarginX);
    const int nExBottom = std::min(rgbMat.rows, nBottom + nMarginBottom);
    if (nExRight <= nExLeft || nExBottom <= nExTop)
    {
        return;
    }
    const cv::Rect stRoi(nExLeft, nExTop, nExRight - nExLeft, nExBottom - nExTop);

    /* 裁剪 + 缩放到组件输入尺寸 */
    cv::Mat matResized;
    try
    {
        cv::resize(rgbMat(stRoi), matResized, cv::Size(m_nInputWidth, m_nInputHeight),
                   0, 0, cv::INTER_LINEAR);
    }
    catch (const cv::Exception &e)
    {
        dlog_warn("NON_MOTOR_ATTRIBUTE_SUB: 裁剪缩放异常 [%s]", e.what());
        return;
    }

    /* 推理 */
    CNonMotorAttributeModel::InData_S stInData;
    stInData.inMat = matResized;
    NonMotorAttributeTarget_S stResult;
    if (m_pComponent->process(stInData, stResult) != 0)
    {
        return;
    }

    /* 推送属性结构 */
    Alarm::NonMotorvehicleAlarmInfo_S stAlarmInfo = build_non_motor_alarm_info(stResult);

    /* 外扩框小图（RGB 裁剪转 BGR，SD 抓图与 TVSDK 直推共用） */
    cv::Mat matTargetBgr;
    try
    {
        cv::cvtColor(rgbMat(stRoi), matTargetBgr, cv::COLOR_RGB2BGR);
    }
    catch (const cv::Exception &e)
    {
        dlog_warn("NON_MOTOR_ATTRIBUTE_SUB: 目标小图转换异常 [%s]", e.what());
    }

    /* 联动勾选"上传SD卡"：抓图到 SD 卡 + 入库 + AC 推送（未勾选或无卡时跳过整段） */
    bool bUploadSdCard = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        bUploadSdCard = m_bUploadSdCard;
    }
    if (bUploadSdCard &&
        SD_CARD_STATUS_E::NORMAL == CStorageManage::instance()->get_SdCardStatus() &&
        !matTargetBgr.empty())
    {
        /* 全景大图：同帧只保存一次 */
        if (m_strFullPicture.empty())
        {
            m_strFullPicture = save_full_image(rgbMat, "PMN", m_strDate, m_strTimestamp);
        }

        const std::string strTargetPicture = save_target_image(matTargetBgr, "NonMotorvehicle", m_strTimestamp, nSeq);

        /* 存图成功才递增序号（与原逻辑一致：失败序号不前进，下个目标复用） */
        if (!strTargetPicture.empty())
        {
            ++nSeq;
        }

        if (!m_strFullPicture.empty() && !strTargetPicture.empty())
        {
            pushNonMotorvehicleCaptureInfo(m_strFullPicture, strTargetPicture, stAlarmInfo);
        }
    }

#ifdef ENABLE_TVSDK_SRC
    /* TVSDK 二进制直推：内存编码，不受"上传SD卡"联动影响 */
    if (!matTargetBgr.empty())
    {
        pushNonMotorvehicleCaptureInfoToTvSdk(rgbMat, matTargetBgr, stRoi, stAlarmInfo, nChannel);
    }
#endif
}

void CNonMotorAttributeSubDetector::pushNonMotorvehicleCaptureInfo(const std::string &strFullPicture,
                                                                   const std::string &strTargetPicture,
                                                                   const Alarm::NonMotorvehicleAlarmInfo_S &stAlarmInfo)
{
    Alarm::NonMotorvehicleAlarmInfo_S stNonMotorvehicleAlarmInfo = stAlarmInfo;

    stNonMotorvehicleAlarmInfo.strTargetPicture  = strTargetPicture;
    stNonMotorvehicleAlarmInfo.strCurrentPicture = strFullPicture;
    stNonMotorvehicleAlarmInfo.bIsDownLoad = true;

    stNonMotorvehicleAlarmInfo.strTimeStamp = TimeUtils_NS::get_currentDateAndTimeNoT();

    save_to_database(strTargetPicture, Event::Type_E::NONMOTORVEHICLE_ATTRIBUTE);
    save_to_database(strFullPicture, Event::Type_E::NONMOTORVEHICLE_ATTRIBUTE);

    dlog_debug("NON_MOTOR_ATTRIBUTE_SUB: 推送非机动车抓拍信息:%s", Convert::to_string(stNonMotorvehicleAlarmInfo).c_str());
    TaskPublish::instance()->message(AC_PUSH_NONMOTORVEHICLE_CAPTURE_INFO, Convert::to_string(stNonMotorvehicleAlarmInfo));
}

#ifdef ENABLE_TVSDK_SRC
void CNonMotorAttributeSubDetector::pushNonMotorvehicleCaptureInfoToTvSdk(const cv::Mat &rgbMat,
                                                                          const cv::Mat &matTargetBgr,
                                                                          const cv::Rect &stTargetRect,
                                                                          const Alarm::NonMotorvehicleAlarmInfo_S &stAlarmInfo,
                                                                          int nChannel)
{
    NET_AlarmCaptureInfo_S stInfo{};

    /* JPEG 内存编码（EventTvSdkImage_S 中转，局部变量生命周期覆盖同步发送） */
    EventTvSdkImage_S stPanorama;
    EventTvSdkImage_S stTarget;
    if (!encode_mat_to_tvsdk_image(rgbMat, stPanorama, JPEG_QUALITY_PANORAMA, true) ||
        stPanorama.vecJpeg.empty())
    {
        dlog_warn("NON_MOTOR_ATTRIBUTE_SUB: TVSDK非机动车抓拍全景图编码失败");
        return;
    }
    if (!encode_mat_to_tvsdk_image(matTargetBgr, stTarget, JPEG_QUALITY_TARGET, false) ||
        stTarget.vecJpeg.empty())
    {
        dlog_warn("NON_MOTOR_ATTRIBUTE_SUB: TVSDK非机动车抓拍特写图编码失败");
        return;
    }

    fill_tvsdk_capture_base(stInfo,
                            NET_ALARM_CAPTURE_NON_MOTOR,
                            NET_CAPTURE_TYPE_NON_MOTOR,
                            nChannel,
                            rgbMat,
                            stPanorama.vecJpeg,
                            stTargetRect,
                            NET_CAPTURE_TYPE_NON_MOTOR,
                            stTarget.vecJpeg);

    stInfo.stExtraInfo.nVehicleType = static_cast<INT32>(stAlarmInfo.stNonMotorvehicleAlarmAttribute.eNonMotorizedVehicleType);
    stInfo.stExtraInfo.nVehicleColor = static_cast<INT32>(stAlarmInfo.stNonMotorvehicleAlarmAttribute.eNonMotorizedVehicleColor);
    std::strncpy(stInfo.stExtraInfo.strTimestamp, TimeUtils_NS::get_currentDateAndTimeNoT().c_str(),
                 sizeof(stInfo.stExtraInfo.strTimestamp) - 1);
    stInfo.stExtraInfo.strTimestamp[sizeof(stInfo.stExtraInfo.strTimestamp) - 1] = '\0';

    const int nRet = ControlManage::instance()->tvsdk_push_alarm(NET_ALARM_CAPTURE_NON_MOTOR, &stInfo, sizeof(stInfo));
    if (nRet < 0)
    {
        dlog_warn("NON_MOTOR_ATTRIBUTE_SUB: TVSDK推送非机动车抓拍失败: ret[%d]", nRet);
    }
    else
    {
        dlog_info("NON_MOTOR_ATTRIBUTE_SUB: TVSDK推送非机动车抓拍成功: cmd[%d] target[%u] panorama[%u]",
                  NET_ALARM_CAPTURE_NON_MOTOR,
                  stInfo.stCropImages[0].stImage.uDataLen,
                  stInfo.stPanoramaImg.uDataLen);
    }
}
#endif

void CNonMotorAttributeSubDetector::sendBoxesToOsd(const std::vector<TrackedTarget_S> &vecFiltered)
{
    if (vecFiltered.empty())
    {
        return;
    }

    std::vector<Common::RectInfo_S> vstRectInfo;
    vstRectInfo.reserve(vecFiltered.size());
    for (const auto &stTarget : vecFiltered)
    {
        Common::RectInfo_S stRect;
        stRect.nX1 = static_cast<int>(stTarget.fX1);
        stRect.nY1 = static_cast<int>(stTarget.fY1);
        stRect.nX2 = static_cast<int>(stTarget.fX2);
        stRect.nY2 = static_cast<int>(stTarget.fY2);
        vstRectInfo.push_back(stRect);
    }

    send_detectionResult_to_osd(PIXEL_WIDTH_AI, PIXEL_HEIGHT_AI, vstRectInfo);
}
