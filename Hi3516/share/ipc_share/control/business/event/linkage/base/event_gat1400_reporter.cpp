/**
 * @FilePath     : event_gat1400_reporter.cpp
 * @Author       : zhengxh@kfb.cn
 * @Date         : 2026-11-09
 * @Description  : 事件联动 GAT1400 Images 上报实现（仿 TVSDK 推送链路）
 */

#include "event_gat1400_reporter.h"

#ifdef ENABLE_GAT1400_SRC
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "dlog.h"
#include "gat1400.h"
#include "gat1400_category.h"

namespace
{
/* 上报队列上限：满后丢弃新事件，弱网时不挤压内存 */
const size_t GAT1400_QUEUE_LIMIT = 2;

/* 上报目标类型 */
enum ReporterTarget_E
{
    TARGET_PERSON = 0,
    TARGET_MOTORVEHICLE = 1,
    TARGET_NONMOTORVEHICLE = 2,
    TARGET_FACE = 3
};

/* 上下文目标类型映射：TVSDK 目标类型 1/2/3/4 -> 人/机动车/非机动车/人脸；
 * 人脸抓拍/人脸侦测/人脸识别事件类型兜底（上下文未填目标类型时仍可上报） */
int toTargetType(const EventTriggerContext_S &stContext)
{
    if (stContext.enEventType == Event::Type_E::FACE_CAPTURE ||
        stContext.enEventType == Event::Type_E::FACE_DETECT ||
        stContext.enEventType == Event::Type_E::FACE_RECOGNITION)
    {
        return TARGET_FACE;
    }
    if (stContext.nObjectType == 1)
    {
        return TARGET_PERSON;
    }
    if (stContext.nObjectType == 2)
    {
        return TARGET_MOTORVEHICLE;
    }
    if (stContext.nObjectType == 3)
    {
        return TARGET_NONMOTORVEHICLE;
    }
    if (stContext.nObjectType == 4)
    {
        return TARGET_FACE;
    }
    return -1;
}

/* 全景图读取：优先上下文字段，为空时回落负载变体（HVF 人脸侦测走负载承载） */
const EventTvSdkImage_S &panoramaOf(const EventTriggerContext_S &stContext)
{
    if (stContext.stPanoramaImage.vecJpeg.empty() && stContext.pTvSdkPayload)
    {
        return stContext.pTvSdkPayload->stPanoramaImage;
    }
    return stContext.stPanoramaImage;
}

/* JPEG 数据填充为 GAT1400 子图结构，宽高未知时保持 0 */
security_subimage_info_t buildSubImage(const std::vector<unsigned char> &vecJpeg,
                                       int nWidth,
                                       int nHeight,
                                       const char *strImageType)
{
    security_subimage_info_t stImage;
    stImage.FileFormat = "Jpeg";
    stImage.Type = strImageType;
    stImage.Width = nWidth;
    stImage.Height = nHeight;
    stImage.Data.assign(reinterpret_cast<const char *>(vecJpeg.data()), vecJpeg.size());
    return stImage;
}

/* 目标框坐标填充（三类 security 结构坐标字段同名） */
template <typename T>
void fillRect(T &stObject, const EventTriggerContext_S &stContext)
{
    stObject.LeftTopX = stContext.nLeft;
    stObject.LeftTopY = stContext.nTop;
    stObject.RightBtmX = stContext.nRight;
    stObject.RightBtmY = stContext.nBottom;
}

/* 目标小图子图：无小图时不追加（没有的字段不上传） */
template <typename T>
void appendTargetImage(T &stObject, const EventTriggerContext_S &stContext, const char *strImageType)
{
    if (!stContext.stTargetImage.vecJpeg.empty())
    {
        stObject.SubImageList.push_back(buildSubImage(stContext.stTargetImage.vecJpeg,
                                                      stContext.stTargetImage.nWidth,
                                                      stContext.stTargetImage.nHeight,
                                                      strImageType));
    }
}

/* 组包并上传：批内共享首项全景图（同一帧/同一次抓拍），人脸为同窗口多目标 */
void dispatchBatch(const std::vector<EventTriggerContext_S> &vecBatch, int nTargetType)
{
    /* 全景图类型：机动车为车辆大图，其余为场景图 */
    const char *strSceneType =
        nTargetType == TARGET_MOTORVEHICLE ? IMAGE_TYPE_MOTOR_VEHICLE : IMAGE_TYPE_SCENE;
    const EventTriggerContext_S &stHead = vecBatch.front();
    const EventTvSdkImage_S &stPanoramaImage = panoramaOf(stHead);
    const security_subimage_info_t stPanorama =
        buildSubImage(stPanoramaImage.vecJpeg,
                      stPanoramaImage.nWidth,
                      stPanoramaImage.nHeight,
                      strSceneType);

    int nRet = 0;
    if (nTargetType == TARGET_FACE)
    {
        security_faces_t stFaces;
        for (const auto &stContext : vecBatch)
        {
            security_face_t stFace;
            stFace.InfoKind = SecurityInfoType::Auto;
            fillRect(stFace, stContext);
            stFace.SubImageList.push_back(stPanorama);
            appendTargetImage(stFace, stContext, IMAGE_TYPE_FACE);
            stFaces.push_back(stFace);
        }
        nRet = GAT1400::CGAT1400::instance()->uploadFaces(stFaces);
    }
    else if (nTargetType == TARGET_PERSON)
    {
        security_persons_t stPersons;
        for (const auto &stContext : vecBatch)
        {
            security_person_t stPerson;
            stPerson.InfoKind = SecurityInfoType::Auto;
            fillRect(stPerson, stContext);
            stPerson.Behavior = BEHAVIOR_TYPE_OTHER;
            stPerson.SubImageList.push_back(stPanorama);
            appendTargetImage(stPerson, stContext, IMAGE_TYPE_PERASON);
            stPersons.push_back(stPerson);
        }
        nRet = GAT1400::CGAT1400::instance()->uploadPersons(stPersons);
    }
    else if (nTargetType == TARGET_NONMOTORVEHICLE)
    {
        security_nonmotorvehicles_t stNonmotors;
        for (const auto &stContext : vecBatch)
        {
            security_nonmotorvehicle_t stNonmotor;
            stNonmotor.InfoKind = SecurityInfoType::Auto;
            fillRect(stNonmotor, stContext);
            stNonmotor.SubImageList.push_back(stPanorama);
            appendTargetImage(stNonmotor, stContext, IMAGE_TYPE_NONMOTOR_VEHICLE);
            stNonmotors.push_back(stNonmotor);
        }
        nRet = GAT1400::CGAT1400::instance()->uploadNonmotorvehicles(stNonmotors);
    }
    else if (nTargetType == TARGET_MOTORVEHICLE)
    {
        security_motorvehicles_t stVehicles;
        for (const auto &stContext : vecBatch)
        {
            security_motorvehicle_t stVehicle;
            stVehicle.InfoKind = SecurityInfoType::Auto;
            fillRect(stVehicle, stContext);
            stVehicle.SubImageList.push_back(stPanorama);
            appendTargetImage(stVehicle, stContext, IMAGE_TYPE_VEHICLE_CLOSEUP);
            stVehicles.push_back(stVehicle);
        }
        nRet = GAT1400::CGAT1400::instance()->uploadMotorvehicles(stVehicles);
    }
    else
    {
        /* 防御：新增类型未接入上传分支时显式告警，不静默误报 */
        dlog_warn("GAT1400 未知目标类型[%d]，跳过上报", nTargetType);
        return;
    }

    if (nRet != 0)
    {
        dlog_warn("GAT1400 上报失败，类型[%d] 目标%zu 返回%d", nTargetType, vecBatch.size(), nRet);
    }
    else
    {
        dlog_debug("GAT1400 上报完成，类型[%d] 目标%zu", nTargetType, vecBatch.size());
    }
}

/* 上报器：队列 + 后台线程，联动/检测线程不同步等待 HTTP */
struct Reporter_S
{
    std::mutex mutex;
    std::condition_variable condition;
    std::deque<EventTriggerContext_S> queue;
    std::thread worker;
    std::atomic<bool> bRunning{true};

    Reporter_S()
    {
        worker = std::thread(&Reporter_S::run, this);
    }

    ~Reporter_S()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            bRunning.store(false);
        }
        condition.notify_all();
        if (worker.joinable())
        {
            worker.join();
        }
    }

    void run()
    {
        while (bRunning.load())
        {
            std::vector<EventTriggerContext_S> vecBatch;
            {
                std::unique_lock<std::mutex> lock(mutex);
                condition.wait(lock, [this] { return !queue.empty() || !bRunning.load(); });
                if (!bRunning.load())
                {
                    return;
                }
                vecBatch.push_back(std::move(queue.front()));
                queue.pop_front();
                /* 同窗口多张人脸（同事件同时间戳同通道）合并为一条 Images 消息 */
                while (!queue.empty()
                       && toTargetType(vecBatch.front()) == TARGET_FACE
                       && toTargetType(queue.front()) == TARGET_FACE
                       && queue.front().enEventType == vecBatch.front().enEventType
                       && queue.front().llTimestamp == vecBatch.front().llTimestamp
                       && queue.front().nChnId == vecBatch.front().nChnId)
                {
                    vecBatch.push_back(std::move(queue.front()));
                    queue.pop_front();
                }
            }
            dispatchBatch(vecBatch, toTargetType(vecBatch.front()));
        }
    }
};

Reporter_S &reporter()
{
    static Reporter_S s_instance;
    return s_instance;
}
} // namespace

void EventLinkageDict::push_gat1400_event_alarm(const EventTriggerContext_S &stContext)
{
    /* 结束事件无数据（与 TVSDK 推送同款）；仅 AI 目标类事件上报 */
    if (stContext.bEventEnded)
    {
        return;
    }
    /* 未注册连接不上报，避免空转排队 */
    if (!GAT1400::CGAT1400::instance()->isConnected())
    {
        return;
    }

    const int nTargetType = toTargetType(stContext);
    if (nTargetType < 0)
    {
        return;
    }
    /* 全景与小图全空时无可报内容（上游图片门控未放行或编码失败） */
    if (panoramaOf(stContext).vecJpeg.empty() && stContext.stTargetImage.vecJpeg.empty())
    {
        return;
    }

    Reporter_S &stReporter = reporter();
    {
        std::lock_guard<std::mutex> lock(stReporter.mutex);
        if (stReporter.queue.size() >= GAT1400_QUEUE_LIMIT)
        {
            dlog_warn("GAT1400 上报队列已满，丢弃事件（类型[%d]）", nTargetType);
            return;
        }
        stReporter.queue.push_back(stContext);
    }
    stReporter.condition.notify_one();
}

#else

void EventLinkageDict::push_gat1400_event_alarm(const EventTriggerContext_S &stContext)
{
    (void)stContext;
}

#endif
