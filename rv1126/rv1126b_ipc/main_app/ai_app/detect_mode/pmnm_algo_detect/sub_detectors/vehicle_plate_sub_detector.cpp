/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/detect_mode/pmnm_algo_detect/sub_detectors/vehicle_plate_sub_detector.cpp
 * @Date         : 2026-11-12
 * @Description  : 机动车属性+车牌识别子处理器实现
 */

#include "vehicle_plate_sub_detector.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "capture_database.h"
#include "common_process.h" /* is_in_region / send_detectionResult_to_osd / encode_mat_to_tvsdk_image */
#include "dlog.h"
#include "event_configure.h"
#include "license_plate.hpp"
#include "path_define.h" /* CAPTURE_PATH */
#include "share_data.h"  /* JPEG_QUALITY_* / PIXEL_WIDTH_AI */
#include "storage_manage.h"
#include "task_publish.h"
#include "time_utils.h"
#include "vehicle_attribute.hpp"

#ifdef ENABLE_TVSDK_SRC
#include "control_manage.h"
#endif

namespace
{

/* 已做车辆属性分析的跟踪 ID 集合上限：超限清空（目标重离开/重进入语义，防止长期运行无限增长） */
constexpr size_t VEHICLE_ANALYZED_TRACK_ID_MAX = 4096;

/* 帧内候选目标及其用途：bVehicleAttribute 为真时本次分析包含车辆属性推理（跟踪 ID 去重对象） */
struct Candidate_S
{
    const TrackedTarget_S *pstTarget; /* 跟踪目标（AI 帧坐标系） */
    bool bVehicleAttribute = false;   /* 是否属性候选（置信度+区域过滤通过） */
};

/* 车牌候选车辆框置信度阈值（与原 licensePlateDetectProcess 一致，固定 0.6 无区域过滤） */
constexpr float PLATE_VEHICLE_CANDIDATE_CONF = 0.6F;

/* 组件属性结果 → AC/TVSDK 推送结构（组件输出已是协议枚举/中文名，直接填充） */
Alarm::MotorvehicleAlarmInfo_S build_motorvehicle_alarm_info(const VehicleAttributeTarget_S &stResult,
                                                             const std::string &strLicensePlateNumber)
{
    Alarm::MotorvehicleAlarmInfo_S stInfo;

    stInfo.stMotorvehicleAlarmAttribute.eVehicleType  = stResult.eVehicleType;
    stInfo.stMotorvehicleAlarmAttribute.eVehicleColor = stResult.eVehicleColor;
    stInfo.stMotorvehicleAlarmAttribute.strVehicleBrand = stResult.strVehicleBrand;

    stInfo.strLicensePlateNumber = strLicensePlateNumber;

    return stInfo;
}

/* 车牌颜色字符串 → TVSDK 颜色码（与原逻辑一致：黑0/蓝1/绿2/白3/黄4） */
unsigned int plate_color_string_to_code(const std::string &strColor)
{
    if (strColor == "蓝色")
    {
        return PLATE_COLOR_BLUE;
    }
    if (strColor == "绿色")
    {
        return PLATE_COLOR_GREEN;
    }
    if (strColor == "白色")
    {
        return PLATE_COLOR_WHITE;
    }
    if (strColor == "黄色")
    {
        return PLATE_COLOR_YELLOW;
    }
    /* 黑色及其它默认 0 */
    return PLATE_COLOR_BLACK;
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
            dlog_error("VEHICLE_PLATE_SUB: 目录创建失败[%s]", strCmd.c_str());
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
            dlog_error("VEHICLE_PLATE_SUB: 目录创建失败[%s]", strCmd.c_str());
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
        dlog_warn("VEHICLE_PLATE_SUB: 文件不存在[%s]", strFilename.c_str());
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

CVehiclePlateSubDetector::CVehiclePlateSubDetector()
{
}

CVehiclePlateSubDetector::~CVehiclePlateSubDetector()
{
    unInitComponents();
}

void CVehiclePlateSubDetector::updateConfig(bool bEnableVehicle, bool bEnablePlate)
{
    /* 自拉配置（与既有子检测器风格一致）：总开关 AND 业务配置开关 */
    Alarm::MotorVehicleDetection_S stVehicleCfg;
    CEventConfigure::instance()->get_configure(stVehicleCfg);
    const bool bVehicleEffective = bEnableVehicle && stVehicleCfg.bEnable;

    Alarm::LicensePlateCognitionDetection_S stPlateCfg;
    CEventConfigure::instance()->get_configure(stPlateCfg);
    const bool bPlateEffective = bEnablePlate && stPlateCfg.bEnable;

    /* 灵敏度映射置信度阈值（照搬原 group2：灵敏度越大阈值越低，默认区间 0.1~0.9） */
    const int nVehicleSens = std::clamp(static_cast<int>(stVehicleCfg.nSensitivity), 1, 100);
    float fVehicleThreshold = 0.9f - (nVehicleSens - 1) * (0.9f - 0.1f) / (100.0f - 1.0f);
    fVehicleThreshold = std::clamp(fVehicleThreshold, 0.1f, 0.9f);

    const int nPlateSens = std::clamp(static_cast<int>(stPlateCfg.stRule.nSensitivity), 1, 100);
    float fPlateThreshold = 0.9f - (nPlateSens - 1) * (0.9f - 0.1f) / (100.0f - 1.0f);
    fPlateThreshold = std::clamp(fPlateThreshold, 0.1f, 0.9f);

    /* 联动"上传SD卡"字段（车辆属性配置）：勾选才抓图到 SD 卡，TVSDK 二进制直推不受影响 */
    const bool bUploadSdCard = std::find(stVehicleCfg.stLinkageList.tradition.begin(),
                                         stVehicleCfg.stLinkageList.tradition.end(),
                                         int(Alarm::LinkageType::UPLOAD_SD_CARD)) != stVehicleCfg.stLinkageList.tradition.end();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_bVehicleEnable     = bVehicleEffective;
        m_bPlateEnable       = bPlateEffective;
        m_bUploadSdCard      = bUploadSdCard;
        m_fVehicleThreshold  = fVehicleThreshold;
        m_fPlateThreshold    = fPlateThreshold;
        m_stVehicleRegion    = stVehicleCfg.stRegion; /* 1920x1080 基准，AI 帧同坐标系，无需换算 */
    }

    dlog_info("VEHICLE_PLATE_SUB: 配置更新 车辆属性[%d] 车牌[%d] 上传SD[%d] 车辆阈值[%.3f] 车牌阈值[%.3f]",
              bVehicleEffective, bPlateEffective, bUploadSdCard, fVehicleThreshold, fPlateThreshold);
}

bool CVehiclePlateSubDetector::initPlateComponent()
{
    if (m_pPlateComponent != nullptr)
    {
        return true;
    }

    m_pPlateComponent = new CLicensePlateModel(LICENSE_PLATE_DETECT_MODEL_CONFIG_PATH,
                                               LICENSE_PLATE_REC_MODEL_CONFIG_PATH);
    if (m_pPlateComponent == nullptr || !m_pPlateComponent->init())
    {
        dlog_error("VEHICLE_PLATE_SUB: 车牌纯组件初始化失败");
        unInitComponents();
        return false;
    }

    dlog_info("VEHICLE_PLATE_SUB: 车牌纯组件初始化成功");
    return true;
}

bool CVehiclePlateSubDetector::initVehicleComponent()
{
    if (m_pVehicleComponent != nullptr)
    {
        return true;
    }

    m_pVehicleComponent = new CVehicleAttributeModel(VEHICLE_ATTRIBUTE_MODEL_CONFIG_PATH);
    if (m_pVehicleComponent == nullptr || !m_pVehicleComponent->init())
    {
        dlog_error("VEHICLE_PLATE_SUB: 车辆属性纯组件初始化失败 [%s]", VEHICLE_ATTRIBUTE_MODEL_CONFIG_PATH);
        unInitComponents();
        return false;
    }

    m_pVehicleComponent->getInputSize(m_nVehicleInputWidth, m_nVehicleInputHeight);
    dlog_info("VEHICLE_PLATE_SUB: 车辆属性纯组件初始化成功 输入尺寸[%dx%d]",
              m_nVehicleInputWidth, m_nVehicleInputHeight);
    return true;
}

void CVehiclePlateSubDetector::unInitComponents()
{
    if (m_pPlateComponent != nullptr)
    {
        m_pPlateComponent->unInit();
        delete m_pPlateComponent;
        m_pPlateComponent = nullptr;
    }

    if (m_pVehicleComponent != nullptr)
    {
        m_pVehicleComponent->unInit();
        delete m_pVehicleComponent;
        m_pVehicleComponent = nullptr;
    }
}

int CVehiclePlateSubDetector::process(const cv::Mat &rgbMat,
                                      const std::vector<TrackedTarget_S> &vecTrackedTarget,
                                      int nChannel)
{
    /* 配置快照（短锁，不覆盖推理） */
    bool bVehicleEnable = false;
    bool bPlateEnable = false;
    bool bUploadSdCard = false;
    float fVehicleThreshold = 0.5f;
    float fPlateThreshold = 0.5f;
    Alarm::Region_S stVehicleRegion;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        bVehicleEnable     = m_bVehicleEnable;
        bPlateEnable       = m_bPlateEnable;
        bUploadSdCard      = m_bUploadSdCard;
        fVehicleThreshold  = m_fVehicleThreshold;
        fPlateThreshold    = m_fPlateThreshold;
        stVehicleRegion    = m_stVehicleRegion;
    }

    if (!bVehicleEnable && !bPlateEnable)
    {
        /* 双开关关闭：两个状态机均喂未触发，保证事件正常结束 */
        EventTriggerContext_S stVehicleContext;
        stVehicleContext.enEventType = Event::Type_E::MOTORVEHICLE_ATTRIBUTE;
        stVehicleContext.nChnId = nChannel;
        m_vehicleStateMachine.handleAlarmState(false, stVehicleContext);

        EventTriggerContext_S stPlateContext;
        stPlateContext.enEventType = Event::Type_E::PLATE_NUMBER;
        stPlateContext.nChnId = nChannel;
        m_plateStateMachine.handleAlarmState(false, stPlateContext);
        return 0;
    }

    /* 候选筛选：车牌候选（固定 0.6 无区域，与原逻辑一致）或属性候选（置信度+区域） */
    std::vector<Candidate_S> vecCandidates;
    bool bVehicleAttributeDetected = false;
    if (!rgbMat.empty())
    {
        for (const auto &stTarget : vecTrackedTarget)
        {
            const bool bPlateCandidate = bPlateEnable &&
                                         stTarget.fConfidence >= PLATE_VEHICLE_CANDIDATE_CONF;

            bool bAttributeCandidate = false;
            if (bVehicleEnable && stTarget.fConfidence >= fVehicleThreshold)
            {
                Common::RectInfo_S stRect;
                stRect.nX1 = static_cast<int>(stTarget.fX1);
                stRect.nY1 = static_cast<int>(stTarget.fY1);
                stRect.nX2 = static_cast<int>(stTarget.fX2);
                stRect.nY2 = static_cast<int>(stTarget.fY2);
                bAttributeCandidate = is_in_region(stVehicleRegion, stRect);
            }

            if (bAttributeCandidate)
            {
                bVehicleAttributeDetected = true;
            }

            if (bPlateCandidate || bAttributeCandidate)
            {
                Candidate_S stCandidate;
                stCandidate.pstTarget         = &stTarget;
                stCandidate.bVehicleAttribute = bAttributeCandidate;
                vecCandidates.push_back(stCandidate);
            }
        }
    }

    /* 车辆框上报 OSD（属性配置过滤后的目标，属性启用才显示） */
    if (bVehicleEnable)
    {
        std::vector<TrackedTarget_S> vecAttributeFiltered;
        for (const auto &stTarget : vecTrackedTarget)
        {
            if (stTarget.fConfidence < fVehicleThreshold)
            {
                continue;
            }
            Common::RectInfo_S stRect;
            stRect.nX1 = static_cast<int>(stTarget.fX1);
            stRect.nY1 = static_cast<int>(stTarget.fY1);
            stRect.nX2 = static_cast<int>(stTarget.fX2);
            stRect.nY2 = static_cast<int>(stTarget.fY2);
            if (is_in_region(stVehicleRegion, stRect))
            {
                vecAttributeFiltered.push_back(stTarget);
            }
        }
        sendBoxesToOsd(vecAttributeFiltered);
    }

    /* 本帧车牌收集：用于 PLATE 事件 payload 与 OSD */
    bool bPlateAlarm = false;
    int nLastVehicleType = 0;
    std::vector<Common::RectInfo_S> vstPlateRects;
    /* 首个车牌信息（车牌号/颜色/对应车辆原始框），PLATE 事件 payload 使用 */
    std::string strFirstPlateNumber;
    std::string strFirstPlateColor;
    cv::Rect stFirstVehicleRoi;
    bool bHasFirstPlate = false;

    if (!vecCandidates.empty())
    {
        /* 帧抓图信息：日期、时间戳同刻取出，本帧大图/小图共用；大图整帧只保存一次 */
        m_strDate        = TimeUtils_NS::get_currentDate();
        m_strTimestamp   = TimeUtils_NS::get_currentTimeMs();
        m_strFullPicture = "";

        /* lazy 初始化组件（有候选才加载模型：车牌组件服务两种候选，属性组件仅属性开关）；
           失败跳过分析，状态机照常喏（与原逻辑一致） */
        bool bInitOk = initPlateComponent();
        if (bInitOk && bVehicleEnable)
        {
            bInitOk = initVehicleComponent();
        }

        if (bInitOk)
        {
            /* 已做车辆属性分析的跟踪 ID 集合超限清空 */
            if (m_setVehicleAnalyzedTrackIds.size() > VEHICLE_ANALYZED_TRACK_ID_MAX)
            {
                m_setVehicleAnalyzedTrackIds.clear();
            }

            int nSeq = 1;
            for (const auto &stCandidate : vecCandidates)
            {
                const TrackedTarget_S &stTarget = *stCandidate.pstTarget;

                /* 跟踪 ID 去重仅作用于车辆属性分析：同一目标持续在画面内只做一次；
                   车牌识别不去重，未识别出的目标下帧继续尝试（与原 licensePlateDetectProcess 一致） */
                const bool bVehicleAttributeDone = stCandidate.bVehicleAttribute &&
                                                   stTarget.nTrackId >= 0 &&
                                                   m_setVehicleAnalyzedTrackIds.count(stTarget.nTrackId) > 0;

                int nVehicleType = 0;
                PlateCollect_S stPlateCollect;
                bool bVehicleAttributeAnalyzed = false;
                const bool bHasPlate = analyzeTarget(rgbMat, stTarget, nChannel, nSeq, nVehicleType, stPlateCollect,
                                                     stCandidate.bVehicleAttribute && !bVehicleAttributeDone,
                                                     bVehicleAttributeAnalyzed);
                if (bHasPlate)
                {
                    bPlateAlarm = true;
                    /* 首个检出车牌的目标供 PLATE 事件 payload 使用（与原逻辑取首个一致） */
                    if (!bHasFirstPlate)
                    {
                        bHasFirstPlate      = true;
                        strFirstPlateNumber = stPlateCollect.strPlateNumber;
                        strFirstPlateColor  = stPlateCollect.strPlateColor;
                        stFirstVehicleRoi   = stPlateCollect.stVehicleRoi;
                    }
                    vstPlateRects.insert(vstPlateRects.end(),
                                         stPlateCollect.vecPlateRects.begin(),
                                         stPlateCollect.vecPlateRects.end());
                }
                if (nVehicleType != 0)
                {
                    nLastVehicleType = nVehicleType;
                }

                /* 属性推理成功才计入去重集合（失败下帧重试） */
                if (bVehicleAttributeAnalyzed && stTarget.nTrackId >= 0)
                {
                    m_setVehicleAnalyzedTrackIds.insert(stTarget.nTrackId);
                }
            }
        }
    }

    /* 车牌框上报 OSD */
    sendPlateBoxesToOsd(vstPlateRects);

    /* 车牌状态机 + TVSDK PLATE 事件 payload：分析之后触发（与原 licensePlateDetectProcess
       末尾顺序一致），事件开始的联动能立即取到最新抓图 */
    {
        EventTriggerContext_S stPlateContext;
        stPlateContext.enEventType = Event::Type_E::PLATE_NUMBER;
        stPlateContext.nChnId = nChannel;
        stPlateContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                         std::chrono::system_clock::now().time_since_epoch())
                                         .count();
#ifdef ENABLE_TVSDK_SRC
        if (!rgbMat.empty())
        {
            auto pPayload = std::make_shared<EventTvSdkPayload_S>();
            pPayload->enType = EventTvSdkPayloadType_E::PLATE;
            if (encode_mat_to_tvsdk_image(rgbMat, pPayload->stPanoramaImage, JPEG_QUALITY_PANORAMA))
            {
                stPlateContext.pTvSdkPayload = pPayload;
            }
            if (bHasFirstPlate)
            {
                pPayload->stPlate.strPlateNumber = strFirstPlateNumber;
                pPayload->stPlate.dwPlateColor = plate_color_string_to_code(strFirstPlateColor);
                pPayload->stPlate.dwVehicleType = static_cast<uint32_t>(nLastVehicleType);
                stPlateContext.nLeft = stFirstVehicleRoi.x;
                stPlateContext.nTop = stFirstVehicleRoi.y;
                stPlateContext.nRight = stFirstVehicleRoi.x + stFirstVehicleRoi.width;
                stPlateContext.nBottom = stFirstVehicleRoi.y + stFirstVehicleRoi.height;
                stPlateContext.nObjectType = OBJECT_TYPE_MOTOR_VEHICLE;
                if (stFirstVehicleRoi.x >= 0 && stFirstVehicleRoi.y >= 0 &&
                    stFirstVehicleRoi.width > 0 && stFirstVehicleRoi.height > 0 &&
                    stFirstVehicleRoi.x + stFirstVehicleRoi.width <= rgbMat.cols &&
                    stFirstVehicleRoi.y + stFirstVehicleRoi.height <= rgbMat.rows)
                {
                    cv::Mat matTarget = rgbMat(stFirstVehicleRoi).clone();
                    EventTvSdkImage_S stTarget;
                    if (encode_mat_to_tvsdk_image(matTarget, stTarget, JPEG_QUALITY_TARGET))
                    {
                        stPlateContext.stTargetImage = std::move(stTarget);
                    }
                }
            }
        }
#endif
        m_plateStateMachine.handleAlarmState(bPlateAlarm, stPlateContext);
    }

    /* 车辆属性事件状态机：区域内有符合条件的车即触发；属性分析（存图/入库/推送/TVSDK）
       之后触发，与原 pnmAttributeAnalysis 末尾顺序一致，事件开始的联动能立即取到最新抓图 */
    {
        EventTriggerContext_S stVehicleContext;
        stVehicleContext.enEventType = Event::Type_E::MOTORVEHICLE_ATTRIBUTE;
        stVehicleContext.nChnId = nChannel;
        stVehicleContext.llTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                           std::chrono::system_clock::now().time_since_epoch())
                                           .count();
        m_vehicleStateMachine.handleAlarmState(bVehicleAttributeDetected, stVehicleContext);
    }

    return 0;
}

bool CVehiclePlateSubDetector::analyzeTarget(const cv::Mat &rgbMat,
                                             const TrackedTarget_S &stTarget,
                                             int nChannel,
                                             int &nSeq,
                                             int &nVehicleType,
                                             PlateCollect_S &stPlateCollect,
                                             bool bDoVehicleAttribute,
                                             bool &bVehicleAttributeDone)
{
    nVehicleType = 0;
    bVehicleAttributeDone = false;
    stPlateCollect = PlateCollect_S();

    /* 原始检测框（外扩前，PLATE 事件与 OSD 用）钳位到帧边界 */
    const int nRawLeft   = std::max(0, static_cast<int>(std::floor(stTarget.fX1)));
    const int nRawTop    = std::max(0, static_cast<int>(std::floor(stTarget.fY1)));
    const int nRawRight  = std::min(rgbMat.cols, static_cast<int>(std::ceil(stTarget.fX2)));
    const int nRawBottom = std::min(rgbMat.rows, static_cast<int>(std::ceil(stTarget.fY2)));
    if (nRawRight <= nRawLeft || nRawBottom <= nRawTop)
    {
        return false;
    }
    const cv::Rect stVehicleRoi(nRawLeft, nRawTop, nRawRight - nRawLeft, nRawBottom - nRawTop);
    stPlateCollect.stVehicleRoi = stVehicleRoi;

    /* 车辆框中心外扩 1.25 倍（与原逻辑一致：fX1/=1.25、fX2*=1.25），钳位帧边界 */
    const int nCenterX = (nRawLeft + nRawRight) / 2;
    const int nCenterY = (nRawTop + nRawBottom) / 2;
    const int nHalfW = static_cast<int>((nRawRight - nRawLeft) * 1.25f / 2);
    const int nHalfH = static_cast<int>((nRawBottom - nRawTop) * 1.25f / 2);
    const int nLeft   = std::max(0, nCenterX - nHalfW);
    const int nTop    = std::max(0, nCenterY - nHalfH);
    const int nRight  = std::min(rgbMat.cols, nCenterX + nHalfW);
    const int nBottom = std::min(rgbMat.rows, nCenterY + nHalfH);
    if (nRight <= nLeft || nBottom <= nTop)
    {
        return false;
    }
    const cv::Rect stRoi(nLeft, nTop, nRight - nLeft, nBottom - nTop);

    /* 外扩框裁剪（车牌识别输入） */
    cv::Mat matVehicleRoi;
    try
    {
        matVehicleRoi = rgbMat(stRoi).clone();
    }
    catch (const cv::Exception &e)
    {
        dlog_warn("VEHICLE_PLATE_SUB: 车辆框裁剪异常 [%s]", e.what());
        return false;
    }

    /* 车牌识别（候选目标均执行：车牌框参与属性小图裁剪，与原逻辑一致） */
    std::vector<LicensePlateTarget_S> vecPlateResults;
    CLicensePlateModel::InData_S stPlateInData;
    stPlateInData.inMat = matVehicleRoi;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        stPlateInData.stParam.fBoxThreshold = m_fPlateThreshold;
    }
    if (m_pPlateComponent->process(stPlateInData, vecPlateResults) != 0)
    {
        vecPlateResults.clear();
    }

    /* 默认使用外扩车辆区域，识别到车牌后替换为车牌区域（与原逻辑一致） */
    Common::Rect_S stAttributeTargetRect;
    stAttributeTargetRect.nX      = stRoi.x;
    stAttributeTargetRect.nY      = stRoi.y;
    stAttributeTargetRect.nWidth  = stRoi.width;
    stAttributeTargetRect.nHeight = stRoi.height;

    std::string strAttributePlateNumber;
    bool bHasPlateResult = false;
    bool bHasValidPlate = false;
    for (const auto &stPlate : vecPlateResults)
    {
        /* 车牌框坐标：组件输出为 ROI 坐标系，还原到全帧坐标系 */
        const int nPlateX = stRoi.x + static_cast<int>(stPlate.fX);
        const int nPlateY = stRoi.y + static_cast<int>(stPlate.fY);
        const int nPlateW = static_cast<int>(stPlate.fWidth);
        const int nPlateH = static_cast<int>(stPlate.fHeight);

        /* 全部车牌框收集（OSD 用，与原 dynamicAnalysis 一致） */
        Common::RectInfo_S stPlateRect;
        stPlateRect.nX1 = nPlateX;
        stPlateRect.nY1 = nPlateY;
        stPlateRect.nX2 = nPlateX + nPlateW;
        stPlateRect.nY2 = nPlateY + nPlateH;
        stPlateCollect.vecPlateRects.push_back(stPlateRect);

        /* 优先使用首个带有效车牌号的结果，否则使用首个车牌框（与原逻辑一致） */
        const bool bCurrentValid = !stPlate.strNumber.empty();
        if (!bHasPlateResult || (!bHasValidPlate && bCurrentValid))
        {
            bHasPlateResult = true;
            strAttributePlateNumber = stPlate.strNumber;
            stAttributeTargetRect.nX = std::max(0, nPlateX);
            stAttributeTargetRect.nY = std::max(0, nPlateY);
            stAttributeTargetRect.nWidth = std::max(0, nPlateW);
            stAttributeTargetRect.nHeight = std::max(0, nPlateH);
            /* 首个有效车牌信息收集（PLATE 事件 payload 用） */
            stPlateCollect.strPlateNumber = stPlate.strNumber;
            stPlateCollect.strPlateColor = stPlate.strColor;
        }
        if (bCurrentValid)
        {
            bHasValidPlate = true;
        }
    }
    stPlateCollect.bDetected = bHasPlateResult;

    /* 属性目标框钳位到帧边界（车牌框可能贴边） */
    cv::Rect stAttributeRect(stAttributeTargetRect.nX, stAttributeTargetRect.nY,
                             stAttributeTargetRect.nWidth, stAttributeTargetRect.nHeight);
    stAttributeRect &= cv::Rect(0, 0, rgbMat.cols, rgbMat.rows);

    /* 车辆属性推理：仅属性候选且未被跟踪 ID 去重时执行（去重在 process 层完成）；
       车牌识别对候选每帧执行，不受去重影响 */
    bool bVehicleEnable = false;
    bool bUploadSdCard = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        bVehicleEnable = m_bVehicleEnable;
        bUploadSdCard = m_bUploadSdCard;
    }
    if (bDoVehicleAttribute && bVehicleEnable && m_pVehicleComponent != nullptr)
    {
        cv::Mat matResized;
        try
        {
            cv::resize(matVehicleRoi, matResized,
                       cv::Size(m_nVehicleInputWidth, m_nVehicleInputHeight), 0, 0, cv::INTER_LINEAR);
        }
        catch (const cv::Exception &e)
        {
            dlog_warn("VEHICLE_PLATE_SUB: 属性输入裁剪缩放异常 [%s]", e.what());
            matResized.release();
        }

        if (!matResized.empty())
        {
            CVehicleAttributeModel::InData_S stVehicleInData;
            stVehicleInData.inMat = matResized;
            VehicleAttributeTarget_S stVehicleResult;
            if (m_pVehicleComponent->process(stVehicleInData, stVehicleResult) == 0)
            {
                /* 属性推理成功：通知 process 层将该目标计入去重集合 */
                bVehicleAttributeDone = true;

                /* 车型返回给 PLATE 事件 payload 使用（0=未分析出） */
                nVehicleType = static_cast<int>(stVehicleResult.eVehicleType) >= 0
                                   ? static_cast<int>(stVehicleResult.eVehicleType)
                                   : 0;

                Alarm::MotorvehicleAlarmInfo_S stAlarmInfo =
                    build_motorvehicle_alarm_info(stVehicleResult, strAttributePlateNumber);

                /* 联动勾选"上传SD卡"：抓图到 SD 卡 + 入库 + AC 推送 */
                if (bUploadSdCard &&
                    SD_CARD_STATUS_E::NORMAL == CStorageManage::instance()->get_SdCardStatus() &&
                    stAttributeRect.width > 0 && stAttributeRect.height > 0)
                {
                    /* 全景大图：同帧只保存一次 */
                    if (m_strFullPicture.empty())
                    {
                        m_strFullPicture = save_full_image(rgbMat, "PMN", m_strDate, m_strTimestamp);
                    }

                    /* 目标小图：有车牌时车牌区域，否则车辆区域（RGB 裁剪转 BGR） */
                    cv::Mat matTargetBgr;
                    try
                    {
                        cv::cvtColor(rgbMat(stAttributeRect), matTargetBgr, cv::COLOR_RGB2BGR);
                    }
                    catch (const cv::Exception &e)
                    {
                        dlog_warn("VEHICLE_PLATE_SUB: 目标小图转换异常 [%s]", e.what());
                    }

                    const std::string strTargetPicture = matTargetBgr.empty()
                                                             ? ""
                                                             : save_target_image(matTargetBgr, "MotorVehicle", m_strTimestamp, nSeq);

                    /* 存图成功才递增序号（与原逻辑一致：失败序号不前进，下个目标复用） */
                    if (!strTargetPicture.empty())
                    {
                        ++nSeq;
                    }

                    if (!m_strFullPicture.empty() && !strTargetPicture.empty())
                    {
                        pushMotorvehicleCaptureInfo(m_strFullPicture, strTargetPicture,
                                                    strAttributePlateNumber, stAlarmInfo);
                    }
                }

#ifdef ENABLE_TVSDK_SRC
                /* TVSDK 二进制直推：内存编码，不受"上传SD卡"联动影响 */
                if (stAttributeRect.width > 0 && stAttributeRect.height > 0)
                {
                    pushMotorvehicleCaptureInfoToTvSdk(rgbMat, stAttributeRect,
                                                       strAttributePlateNumber, stAlarmInfo, nChannel);
                }
#endif
            }
        }
    }

    return bHasPlateResult;
}

void CVehiclePlateSubDetector::pushMotorvehicleCaptureInfo(const std::string &strFullPicture,
                                                           const std::string &strTargetPicture,
                                                           const std::string &strLicensePlateNumber,
                                                           const Alarm::MotorvehicleAlarmInfo_S &stAlarmInfo)
{
    Alarm::MotorvehicleAlarmInfo_S stMotorvehicleAlarmInfo = stAlarmInfo;

    stMotorvehicleAlarmInfo.strTargetPicture  = strTargetPicture;
    stMotorvehicleAlarmInfo.strCurrentPicture = strFullPicture;
    stMotorvehicleAlarmInfo.strLicensePlateNumber = strLicensePlateNumber;
    stMotorvehicleAlarmInfo.bIsDownLoad = true;

    stMotorvehicleAlarmInfo.strTimeStamp = TimeUtils_NS::get_currentDateAndTimeNoT();

    save_to_database(strTargetPicture, Event::Type_E::MOTORVEHICLE_ATTRIBUTE);
    save_to_database(strFullPicture, Event::Type_E::MOTORVEHICLE_ATTRIBUTE);

    dlog_debug("VEHICLE_PLATE_SUB: 推送机动车抓拍信息:%s", Convert::to_string(stMotorvehicleAlarmInfo).c_str());
    TaskPublish::instance()->message(AC_PUSH_MOTORVEHICLE_CAPTURE_INFO, Convert::to_string(stMotorvehicleAlarmInfo));
}

#ifdef ENABLE_TVSDK_SRC
void CVehiclePlateSubDetector::pushMotorvehicleCaptureInfoToTvSdk(const cv::Mat &rgbMat,
                                                                  const cv::Rect &stTargetRect,
                                                                  const std::string &strLicensePlateNumber,
                                                                  const Alarm::MotorvehicleAlarmInfo_S &stAlarmInfo,
                                                                  int nChannel)
{
    NET_AlarmCaptureInfo_S stInfo{};

    /* JPEG 内存编码（EventTvSdkImage_S 中转，局部变量生命周期覆盖同步发送；目标小图与原逻辑一致直接取 RGB） */
    EventTvSdkImage_S stPanorama;
    EventTvSdkImage_S stTarget;
    cv::Mat matTarget = stTargetRect.width > 0 && stTargetRect.height > 0
                            ? rgbMat(stTargetRect).clone()
                            : cv::Mat();
    if (!encode_mat_to_tvsdk_image(rgbMat, stPanorama, JPEG_QUALITY_PANORAMA, true) ||
        stPanorama.vecJpeg.empty())
    {
        dlog_warn("VEHICLE_PLATE_SUB: TVSDK机动车抓拍全景图编码失败");
        return;
    }
    if (!encode_mat_to_tvsdk_image(matTarget, stTarget, JPEG_QUALITY_TARGET, true) ||
        stTarget.vecJpeg.empty())
    {
        dlog_warn("VEHICLE_PLATE_SUB: TVSDK机动车抓拍特写图编码失败");
        return;
    }

    fill_tvsdk_capture_base(stInfo,
                            NET_ALARM_CAPTURE_VEHICLE,
                            NET_CAPTURE_TYPE_VEHICLE,
                            nChannel,
                            rgbMat,
                            stPanorama.vecJpeg,
                            stTargetRect,
                            NET_CAPTURE_TYPE_VEHICLE,
                            stTarget.vecJpeg);

    stInfo.stExtraInfo.nVehicleType = static_cast<INT32>(stAlarmInfo.stMotorvehicleAlarmAttribute.eVehicleType);
    stInfo.stExtraInfo.nVehicleColor = static_cast<INT32>(stAlarmInfo.stMotorvehicleAlarmAttribute.eVehicleColor);
    std::strncpy(stInfo.stExtraInfo.strVehicleBrand,
                 stAlarmInfo.stMotorvehicleAlarmAttribute.strVehicleBrand.c_str(),
                 sizeof(stInfo.stExtraInfo.strVehicleBrand) - 1);
    stInfo.stExtraInfo.strVehicleBrand[sizeof(stInfo.stExtraInfo.strVehicleBrand) - 1] = '\0';
    std::strncpy(stInfo.stExtraInfo.strLicensePlateNumber,
                 strLicensePlateNumber.c_str(),
                 sizeof(stInfo.stExtraInfo.strLicensePlateNumber) - 1);
    stInfo.stExtraInfo.strLicensePlateNumber[sizeof(stInfo.stExtraInfo.strLicensePlateNumber) - 1] = '\0';
    std::strncpy(stInfo.stExtraInfo.strTimestamp, TimeUtils_NS::get_currentDateAndTimeNoT().c_str(),
                 sizeof(stInfo.stExtraInfo.strTimestamp) - 1);
    stInfo.stExtraInfo.strTimestamp[sizeof(stInfo.stExtraInfo.strTimestamp) - 1] = '\0';

    const int nRet = ControlManage::instance()->tvsdk_push_alarm(NET_ALARM_CAPTURE_VEHICLE, &stInfo, sizeof(stInfo));
    if (nRet < 0)
    {
        dlog_warn("VEHICLE_PLATE_SUB: TVSDK推送机动车抓拍失败: ret[%d]", nRet);
    }
    else
    {
        dlog_info("VEHICLE_PLATE_SUB: TVSDK推送机动车抓拍成功: cmd[%d] target[%u] panorama[%u]",
                  NET_ALARM_CAPTURE_VEHICLE,
                  stInfo.stCropImages[0].stImage.uDataLen,
                  stInfo.stPanoramaImg.uDataLen);
    }
}
#endif

void CVehiclePlateSubDetector::sendBoxesToOsd(const std::vector<TrackedTarget_S> &vecFiltered)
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

void CVehiclePlateSubDetector::sendPlateBoxesToOsd(const std::vector<Common::RectInfo_S> &vstPlateRect)
{
    if (vstPlateRect.empty())
    {
        return;
    }

    send_detectionResult_to_osd(PIXEL_WIDTH_AI, PIXEL_HEIGHT_AI, vstPlateRect);
}
