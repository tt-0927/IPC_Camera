/**
 * @FilePath     : algo_model.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 14:05:42
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 算法模型运行时接口
 */

#include "algo_model.h"

#if CAP_ALGO_MODEL

#include <string.h>

#include <map>
#include <mutex>

#include "algo_model_catalog.h"
#include "model_manager.h"

namespace
{
/* lock: 保护 g_runtimeStates；算法线程写、7110 查询线程读 */
std::mutex g_runtimeMutex;
/* 模型名 -> 最后一次加载结果；只放内存，重启后清空 */
std::map<std::string, AlgoModel_NS::RuntimeState_S> g_runtimeStates;
}

namespace AlgoModel_NS
{
/* 事件值与 SmartEventEnableStatus_S 字段一一对应；新增事件时枚举、位图字段和本文件要同时改 */
bool isEventEnabled(const Event::SmartEventEnableStatus_S &status, int eventValue)
{
    switch (eventValue)
    {
    case (int) Event::Type::LINE_CROSSING:
        return status.bLineCrossing;
    case (int) Event::Type::INTRUSION:
        return status.bIntrusion;
    case (int) Event::Type::ENTER_REGION:
        return status.bEnterRegion;
    case (int) Event::Type::LEAVE_REGION:
        return status.bLeaveRegion;
    case (int) Event::Type::FACE_DETECT:
        return status.bFaceDetect;
    case (int) Event::Type::LOITERING_DETECT:
        return status.bLoiteringDetect;
    case (int) Event::Type::CROWD_GATHERING:
        return status.bCrowdGathering;
    case (int) Event::Type::PARKING_DETECT:
        return status.bParkingDetect;
    case (int) Event::Type::UNATTENDED_OBJECT:
        return status.bUnattendedObject;
    case (int) Event::Type::OBJECT_REMOVAL:
        return status.bObjectRemoval;
    case (int) Event::Type::PET_RECOGNITION:
        return status.bPetRecognition;
    case (int) Event::Type::FACE_CAPTURE:
        return status.bFaceCapture;
    case (int) Event::Type::FACE_COMPARE:
        return status.bFaceCompare;
#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
    case (int) Event::Type::GARBAGE_EXPOSURE:
        return status.bGarbageExposure;
    case (int) Event::Type::GARBAGE_OVERFLOW:
        return status.bGarbageOverflow;
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
    case (int) Event::Type::SMOKE_FIRE:
        return status.bSmokeFire;
#endif
#if CAP_AI_PEOPLE_STATISTICS
    case (int) Event::Type::PEOPLE_FLOW_STATISTICS:
        return status.bPeopleFlowStatistics;
    case (int) Event::Type::PEOPLE_DENSITY_DETECTION:
        return status.bPeopleDensityDetection;
#endif
    default:
        return false;
    }
}

bool setEventEnabled(Event::SmartEventEnableStatus_S &status, int eventValue, bool enabled)
{
    switch (eventValue)
    {
    case (int) Event::Type::LINE_CROSSING:
        status.bLineCrossing = enabled;
        return true;
    case (int) Event::Type::INTRUSION:
        status.bIntrusion = enabled;
        return true;
    case (int) Event::Type::ENTER_REGION:
        status.bEnterRegion = enabled;
        return true;
    case (int) Event::Type::LEAVE_REGION:
        status.bLeaveRegion = enabled;
        return true;
    case (int) Event::Type::FACE_DETECT:
        status.bFaceDetect = enabled;
        return true;
    case (int) Event::Type::LOITERING_DETECT:
        status.bLoiteringDetect = enabled;
        return true;
    case (int) Event::Type::CROWD_GATHERING:
        status.bCrowdGathering = enabled;
        return true;
    case (int) Event::Type::PARKING_DETECT:
        status.bParkingDetect = enabled;
        return true;
    case (int) Event::Type::UNATTENDED_OBJECT:
        status.bUnattendedObject = enabled;
        return true;
    case (int) Event::Type::OBJECT_REMOVAL:
        status.bObjectRemoval = enabled;
        return true;
    case (int) Event::Type::PET_RECOGNITION:
        status.bPetRecognition = enabled;
        return true;
    case (int) Event::Type::FACE_CAPTURE:
        status.bFaceCapture = enabled;
        return true;
    case (int) Event::Type::FACE_COMPARE:
        status.bFaceCompare = enabled;
        return true;
#if defined(SCENE_INTELLIGENCE) || CAP_AI_GARBAGE_DETECT
    case (int) Event::Type::GARBAGE_EXPOSURE:
        status.bGarbageExposure = enabled;
        return true;
    case (int) Event::Type::GARBAGE_OVERFLOW:
        status.bGarbageOverflow = enabled;
        return true;
#endif
#if defined(SCENE_INTELLIGENCE) || CAP_AI_SMOKE_FIRE_DETECT
    case (int) Event::Type::SMOKE_FIRE:
        status.bSmokeFire = enabled;
        return true;
#endif
#if CAP_AI_PEOPLE_STATISTICS
    case (int) Event::Type::PEOPLE_FLOW_STATISTICS:
        status.bPeopleFlowStatistics = enabled;
        return true;
    case (int) Event::Type::PEOPLE_DENSITY_DETECTION:
        status.bPeopleDensityDetection = enabled;
        return true;
#endif
    default:
        return false;
    }
}

int precheck(const Event::SmartEventEnableStatus_S &oldSt, const Event::SmartEventEnableStatus_S &newSt, MissingList_S &missing)
{
    missing.models.clear();
    const Catalog_S *catalog = get_algo_model_catalog();
    if (catalog == NULL)
    {
        /* 接线错误，不按“无模型依赖”放行 */
        return ERR_MODEL_NOT_READY;
    }
    for (unsigned int i = 0; i < catalog->modelCount; ++i)
    {
        const ModelEntry_S &entry = catalog->models[i];
        bool needModel = false;
        /* 只看从关到开的增量：已经开着的事件继续开着，不额外要求补模型 */
        for (unsigned int e = 0; e < entry.eventCount; ++e)
        {
            const int value = entry.eventValues[e];
            if (!isEventEnabled(oldSt, value) && isEventEnabled(newSt, value))
            {
                needModel = true;
                break;
            }
        }
        if (!needModel)
        {
            continue;
        }
        if (getLoadState(entry.modelId) != READY)
        {
            MissingModel_S item;
            item.modelId = entry.modelId;
            item.displayName = entry.displayName;
            missing.models.push_back(item);
        }
    }
    return missing.models.empty() ? OK : ERR_MODEL_MISSING;
}

ReadyState_E getLoadState(const char *modelId)
{
    if (modelId == NULL)
    {
        return MISSING;
    }
    return CModelManager::instance().queryReadyState(modelId);
}

void reportLoadResult(const char *modelId, LoadState_E state, int errorCode)
{
    if (modelId == NULL)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(g_runtimeMutex);
    RuntimeState_S &runtime = g_runtimeStates[modelId];
    runtime.loadState = state;
    /* 非失败状态清掉旧错误码，避免 7110 读到上一次失败留下的原因 */
    runtime.errorCode = (state == LOAD_FAILED) ? errorCode : 0;
}

bool getRuntimeState(const char *modelId, RuntimeState_S *out)
{
    if (modelId == NULL || out == NULL)
    {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_runtimeMutex);
    std::map<std::string, RuntimeState_S>::const_iterator it = g_runtimeStates.find(modelId);
    if (it == g_runtimeStates.end())
    {
        out->loadState = LOAD_NOT_LOADED;
        out->errorCode = 0;
        return true;
    }
    *out = it->second;
    return true;
}
}
#endif /* CAP_ALGO_MODEL */
