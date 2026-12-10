/**
 * @FilePath     : algo_model_task.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 14:05:42
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:04
 * @Description  : 算法模型管理命令实现（7110~7116），把请求转给模型任务管理器并回包
 */

#include "algo_model_task.h"

#if CAP_ALGO_MODEL

#include "algo_model.h"
#include "dlog.h"
#include "Json.h"
#include "model_task_manager.h"

namespace
{
/**
 * @brief   : 取报文 Data 里的字符串字段
 * @param    {const std::string&} data：Data 节点 JSON
 * @param    {const char*} key：字段名
 * @return   {std::string} 字段值；解析失败或字段缺失时返回空串
 */
std::string getStringField(const std::string &data, const char *key)
{
    std::string value;
    Json::Object *pRoot = Json::init(data);
    if (pRoot != NULL)
    {
        Json::get(pRoot, key, value);
        Json::deinit(pRoot);
    }
    return value;
}
}

namespace Task
{
namespace AlgoModelTask
{
void GetStatus::handle()
{
    std::string json;
    const int ret = AlgoModel::CModelTaskManager::instance().catalogJson(m_nOnlineUserId, &json);
    if (ret != OK)
    {
        result(ret);
        return;
    }
    result(json);
}

void GetTask::handle()
{
    const std::string taskId = getStringField(m_taskData, "task_id");
    std::string json;
    const int ret = AlgoModel::CModelTaskManager::instance().queryTaskJson(
        m_nOnlineUserId, taskId.c_str(), &json);
    if (ret != OK)
    {
        result(ret);
        return;
    }
    result(json);
}

void CreateDownload::handle()
{
    std::vector<std::string> modelIds;
    std::vector<AlgoModel::AlgorithmRequest_S> algorithms;
    Json::Object *pRoot = Json::init(m_taskData);
    if (pRoot != NULL)
    {
        Json::Object *pModels = Json::get(pRoot, "models");
        if (pModels != NULL)
        {
            Json::Array::get(pModels, modelIds);
        }
        Json::Object *pAlgorithms = Json::get(pRoot, "algorithms");
        const int count = Json::Array::size(pAlgorithms);
        for (int i = 0; i < count; ++i)
        {
            Json::Object *pItem = Json::Array::get(pAlgorithms, i);
            if (pItem == NULL)
            {
                continue;
            }
            long long event = 0;
            AlgoModel::AlgorithmRequest_S request;
            Json::get(pItem, "event", event);
            Json::get(pItem, "model_id", request.modelId);
            request.event = (unsigned int) event;
            if (request.event != 0 && !request.modelId.empty())
            {
                algorithms.push_back(request);
            }
        }
        Json::deinit(pRoot);
    }
    if (modelIds.empty())
    {
        result(ERR_PARAM);
        return;
    }

    AlgoModel::ModelTask_S task;
    bool alreadyInstalled = false;
    bool synchronousDone = false;
    /* 预检在管理器内完成：已安装的模型跳过下载，整批都已安装时回 already_installed。 */
    const int ret = AlgoModel::CModelTaskManager::instance().createDownloadTask(
        m_nOnlineUserId, modelIds, algorithms, &task, &alreadyInstalled, &synchronousDone);
    if (ret != OK)
    {
        result(ret);
        return;
    }
    Json::Object *pReply = Json::init();
    if (synchronousDone)
    {
        Json::add(pReply, "status", "completed");
        Json::add(pReply, "model_count", 0);
    }
    else if (alreadyInstalled)
    {
        Json::add(pReply, "status", "already_installed");
    }
    else
    {
        Json::add(pReply, "task_id", task.taskId);
        Json::add(pReply, "status", AlgoModel::CModelTaskManager::stageString(task.stage));
        Json::add(pReply, "model_count", (int)task.items.size());
    }
    const std::string data = Json::to_string(pReply);
    Json::deinit(pReply);
    result(data);
}

void CancelTask::handle()
{
    const std::string taskId = getStringField(m_taskData, "task_id");
    AlgoModel::ModelTask_S task;
    const int ret =
        AlgoModel::CModelTaskManager::instance().cancelTask(m_nOnlineUserId, taskId.c_str(), &task);
    if (ret != OK)
    {
        result(ret);
        return;
    }
    Json::Object *pReply = Json::init();
    Json::add(pReply, "task_id", taskId);
    Json::add(pReply, "status", AlgoModel::CModelTaskManager::stageString(task.stage));
    const std::string data = Json::to_string(pReply);
    Json::deinit(pReply);
    result(data);
}

void DeleteModel::handle()
{
    const std::string modelId = getStringField(m_taskData, "model_id");
    long long event = 0;
    Json::Object *pData = Json::init(m_taskData);
    if (pData != NULL)
    {
        Json::get(pData, "event", event);
        Json::deinit(pData);
    }
    AlgoModel::ModelTask_S task;
    bool alreadyMissing = false;
    bool synchronousDone = false;
    /* 模型已删除时按幂等成功回 already_missing，调用方无需区分重试。 */
    const int ret = AlgoModel::CModelTaskManager::instance().createDeleteTask(
        m_nOnlineUserId, modelId.c_str(), (unsigned int) event, &task, &alreadyMissing,
        &synchronousDone);
    if (ret != OK)
    {
        result(ret);
        return;
    }
    Json::Object *pRoot = Json::init();
    if (alreadyMissing)
    {
        Json::add(pRoot, "status", "already_missing");
    }
    else if (synchronousDone)
    {
        Json::add(pRoot, "status", "completed");
    }
    else
    {
        Json::add(pRoot, "task_id", task.taskId);
        Json::add(pRoot, "status", "deleting");
    }
    const std::string data = Json::to_string(pRoot);
    Json::deinit(pRoot);
    result(data);
}

void ImportModel::handle()
{
    const std::string modelId = getStringField(m_taskData, "model_id");
    AlgoModel::ModelTask_S task;
    bool alreadyInstalled = false;
    const int ret = AlgoModel::CModelTaskManager::instance().createImportTask(
        m_nOnlineUserId, modelId.c_str(), &task, &alreadyInstalled);
    if (ret != OK)
    {
        dlog_error("模型导入受理失败：%s（%d）", modelId.c_str(), ret);
        result(ret);
        return;
    }
    Json::Object *pRoot = Json::init();
    if (alreadyInstalled)
    {
        Json::add(pRoot, "status", "already_installed");
    }
    else
    {
        Json::add(pRoot, "task_id", task.taskId);
        Json::add(pRoot, "task_type", "import");
        Json::add(pRoot, "status", "waiting_upload");
        Json::add(pRoot, "upload_token", task.uploadToken);
    }
    const std::string data = Json::to_string(pRoot);
    Json::deinit(pRoot);
    result(data);
}

void NotifyStatus::handle()
{
    /* 7116 由模型任务管理器通过 CTaskManage::publish 主动推送，不响应同步请求 */
}
}
}
#endif /* CAP_ALGO_MODEL */
