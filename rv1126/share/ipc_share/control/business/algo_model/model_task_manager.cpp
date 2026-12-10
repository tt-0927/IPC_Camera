/**
 * @FilePath     : model_task_manager.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 14:05:42
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型任务（导入、删除）与 7110/7112 数据
 */

#include "model_task_manager.h"

#if CAP_ALGO_MODEL

#include <openssl/rand.h>
#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include <atomic>

#include "algo_model.h"
#include "algo_model_catalog.h"
#include "algorithm_state.h"
#include "action_code.h"
#include "dlog.h"
#include "event_configure.h"
#include "Json.h"
#include "model_manager.h"
#include "model_registry.h"
#include "operation_client.h"
#include "sha256.h"
#include "user_manage.h"
#include "websocket_model_hooks.h"

namespace
{
const unsigned long long SPACE_RESERVE_BYTES = 1024 * 1024;
const int UPLOAD_TIMEOUT_SECONDS = 60;

bool isActiveStage(int stage)
{
    return stage == AlgoModel_NS::MODEL_STAGE_RESOLVING || stage == AlgoModel_NS::MODEL_STAGE_WAITING_UPLOAD ||
           stage == AlgoModel_NS::MODEL_STAGE_UPLOADING || stage == AlgoModel_NS::MODEL_STAGE_DOWNLOADING ||
           stage == AlgoModel_NS::MODEL_STAGE_VERIFYING || stage == AlgoModel_NS::MODEL_STAGE_INSTALLING ||
           stage == AlgoModel_NS::MODEL_STAGE_DELETING || stage == AlgoModel_NS::MODEL_STAGE_CANCELLING;
}

bool isFinalStage(int stage)
{
    return stage == AlgoModel_NS::MODEL_STAGE_COMPLETED || stage == AlgoModel_NS::MODEL_STAGE_CANCELLED ||
           stage == AlgoModel_NS::MODEL_STAGE_FAILED;
}

const AlgoModel_NS::ModelEntry_S *findEntry(const char *modelId)
{
    const AlgoModel_NS::Catalog_S *catalog = AlgoModel_NS::get_algo_model_catalog();
    if (catalog == NULL || modelId == NULL)
    {
        return NULL;
    }
    for (unsigned int i = 0; i < catalog->modelCount; ++i)
    {
        if (strcmp(catalog->models[i].modelId, modelId) == 0)
        {
            return &catalog->models[i];
        }
    }
    return NULL;
}

bool entryHasEvent(const AlgoModel_NS::ModelEntry_S *entry, unsigned int event)
{
    if (entry == NULL)
    {
        return false;
    }
    for (unsigned int i = 0; i < entry->eventCount; ++i)
    {
        if ((unsigned int) entry->eventValues[i] == event)
        {
            return true;
        }
    }
    return false;
}

}

namespace AlgoModel_NS
{
CModelTaskManager &CModelTaskManager::instance()
{
    static CModelTaskManager s_instance;
    return s_instance;
}

CModelTaskManager::CModelTaskManager()
    : m_bHasCurrent(false), m_bHasLast(false), m_bMetaReady(false), m_bResultReady(false),
      m_bCancelRequested(false), m_bStop(false), m_bAlgoStateReady(false)
{
}

CModelTaskManager::~CModelTaskManager()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_bStop = true;
    }
    /* worker 等 m_cv、下载流程等 m_operationCv，两个都要唤醒才能退出 */
    m_cv.notify_all();
    m_operationCv.notify_all();
    if (m_threadWorker.joinable())
    {
        m_threadWorker.join();
    }
}

void CModelTaskManager::init()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_threadWorker.joinable())
    {
        return;
    }
    m_bStop = false;
    m_threadWorker = std::thread(&CModelTaskManager::workerLoop, this);
}

void CModelTaskManager::setStatusNotifier(std::function<void(const std::string &)> notifier)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_statusNotifier = notifier;
}

void CModelTaskManager::notifyStatusLocked(bool force)
{
    if (!m_statusNotifier || !m_bHasCurrent)
    {
        return;
    }
    /* 进度类按 1 秒合并，最终状态立即发送 */
    const bool final = isFinalStage(m_stCurrent.stage);
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    if (!force && !final && now - m_tpLastNotify < std::chrono::seconds(1))
    {
        return;
    }
    m_tpLastNotify = now;
    m_statusNotifier(buildTaskJsonLocked(m_stCurrent));
}

bool CModelTaskManager::isAdmin(int onlineUserId)
{
    if (onlineUserId == 0)
    {
        return false;
    }
    std::vector<User::OnlineUser_S> users = CUserManage::instance()->get_online_users();
    for (size_t i = 0; i < users.size(); ++i)
    {
        if (users[i].nOnlineUserId == onlineUserId)
        {
            return users[i].nUserType == User::ACCOUNT_TYPE_ADMIN;
        }
    }
    return false;
}

std::string CModelTaskManager::stageString(int stage)
{
    switch (stage)
    {
    case MODEL_STAGE_RESOLVING:
        return "resolving";
    case MODEL_STAGE_WAITING_UPLOAD:
        return "waiting_upload";
    case MODEL_STAGE_UPLOADING:
        return "uploading";
    case MODEL_STAGE_DOWNLOADING:
        return "downloading";
    case MODEL_STAGE_VERIFYING:
        return "verifying";
    case MODEL_STAGE_INSTALLING:
        return "installing";
    case MODEL_STAGE_DELETING:
        return "deleting";
    case MODEL_STAGE_CANCELLING:
        return "cancelling";
    case MODEL_STAGE_COMPLETED:
        return "completed";
    case MODEL_STAGE_CANCELLED:
        return "cancelled";
    case MODEL_STAGE_FAILED:
        return "failed";
    default:
        return "unknown";
    }
}

std::string CModelTaskManager::taskTypeString(int type)
{
    switch (type)
    {
    case MODEL_TASK_DOWNLOAD:
        return "download";
    case MODEL_TASK_DELETE:
        return "delete";
    case MODEL_TASK_IMPORT:
        return "import";
    default:
        return "unknown";
    }
}

std::string CModelTaskManager::makeTaskId()
{
    static std::atomic<unsigned int> s_seq(0);
    char buf[64];
    snprintf(buf, sizeof(buf), "m%lld-%u", (long long)time(NULL), ++s_seq);
    return buf;
}

bool CModelTaskManager::isModelInUse(const char *modelId)
{
    const ModelEntry_S *entry = findEntry(modelId);
    if (entry == NULL)
    {
        return false;
    }
    Event::SmartEventEnableStatus_S status;
    CEventConfigure::instance()->get_configure(status);
    for (unsigned int i = 0; i < entry->eventCount; ++i)
    {
        if (isEventEnabled(status, entry->eventValues[i]))
        {
            return true;
        }
    }
    RuntimeState_S runtime;
    if (getRuntimeState(modelId, &runtime) &&
        (runtime.loadState == LOAD_LOADING || runtime.loadState == LOAD_RUNNING))
    {
        return true;
    }
    return false;
}

void CModelTaskManager::ensureAlgorithmState()
{
    std::lock_guard<std::mutex> initLock(m_stateInitMutex);
    if (m_bAlgoStateReady)
    {
        return;
    }
    const Catalog_S *catalog = get_algo_model_catalog();
    if (catalog == NULL)
    {
        return;
    }

    bool fileExisted = false;
    const int loadRet = CAlgorithmState::instance().init(ALGO_MODEL_ALGORITHM_STATE_PATH, &fileExisted);
    if (loadRet != OK)
    {
        dlog_warn("算法安装状态读取失败（%d），按已安装模型重建", loadRet);
    }

    CModelManager &manager = CModelManager::instance();
    const std::vector<AlgorithmInstallRecord_S> oldRecords = CAlgorithmState::instance().snapshot();
    std::vector<AlgorithmInstallRecord_S> records;
    for (unsigned int i = 0; i < catalog->modelCount; ++i)
    {
        const ModelEntry_S &entry = catalog->models[i];
        ModelRecord_S rec;
        const bool recordPresent = manager.getRecord(entry.modelId, &rec);
        const bool modelUsable = recordPresent &&
                                 (rec.state == INSTALL_VERIFIED || rec.state == INSTALL_LEGACY_UNVERIFIED);
        for (unsigned int e = 0; e < entry.eventCount; ++e)
        {
            AlgorithmInstallRecord_S item;
            item.event = (unsigned int) entry.eventValues[e];
            item.modelId = entry.modelId;
            /* 模型文件不完整或未核验时算法一律视为未安装；已有记录按记录，没记录过的新模型按已安装 */
            const bool hadRecord = fileExisted &&
                                   CAlgorithmState::instance().contains(item.event, entry.modelId);
            item.installed = modelUsable &&
                             (hadRecord ? CAlgorithmState::instance().isInstalled(item.event, entry.modelId)
                                        : true);
            records.push_back(item);
        }
    }

    bool differ = (!fileExisted || loadRet != OK || oldRecords.size() != records.size());
    for (size_t i = 0; !differ && i < records.size(); ++i)
    {
        if (oldRecords[i].event != records[i].event ||
            oldRecords[i].modelId != records[i].modelId ||
            oldRecords[i].installed != records[i].installed)
        {
            differ = true;
        }
    }
    if (differ)
    {
        const int saveRet = CAlgorithmState::instance().replaceAll(records);
        if (saveRet != OK)
        {
            dlog_error("算法安装状态保存失败：%d", saveRet);
        }
    }
    m_bAlgoStateReady = true;
}

void CModelTaskManager::markDownloadAlgorithms(const ModelDownloadItem_S &item)
{
    ensureAlgorithmState();
    const ModelEntry_S *entry = findEntry(item.modelId.c_str());
    if (entry == NULL)
    {
        return;
    }
    if (item.events.empty())
    {
        for (unsigned int e = 0; e < entry->eventCount; ++e)
        {
            CAlgorithmState::instance().setInstalled((unsigned int) entry->eventValues[e], entry->modelId, true);
        }
        return;
    }
    for (size_t i = 0; i < item.events.size(); ++i)
    {
        CAlgorithmState::instance().setInstalled(item.events[i], entry->modelId, true);
    }
}

void CModelTaskManager::setModelAlgorithms(const char *modelId, bool installed)
{
    ensureAlgorithmState();
    const ModelEntry_S *entry = findEntry(modelId);
    if (entry == NULL)
    {
        CAlgorithmState::instance().clearModel(modelId);
        return;
    }
    for (unsigned int e = 0; e < entry->eventCount; ++e)
    {
        CAlgorithmState::instance().setInstalled((unsigned int) entry->eventValues[e], entry->modelId, installed);
    }
}

bool CModelTaskManager::hasEnoughSpace(const char *installPath, unsigned long long expectedSize)
{    const std::string path(installPath);
    const size_t slash = path.find_last_of('/');
    const std::string dir = (slash == std::string::npos) ? "." : path.substr(0, slash);
    struct statvfs vfs;
    /* 调用方可能传目录（下载暂存）或目标文件路径（导入安装）；先查路径本身，
       文件尚不存在时再查所在目录，避免把挂载在暂存目录上的文件系统漏掉 */
    if (statvfs(path.c_str(), &vfs) != 0 && statvfs(dir.c_str(), &vfs) != 0)
    {
        return true; /* 查询失败不拦截，写盘失败兜底 */
    }
    const unsigned long long freeBytes = (unsigned long long)vfs.f_bavail * vfs.f_frsize;
    if (freeBytes < expectedSize * 2 + SPACE_RESERVE_BYTES)
    {
        dlog_warn("模型存储空间不足：%s 需要 %llu 字节，可用 %llu 字节", path.c_str(),
                  expectedSize * 2 + SPACE_RESERVE_BYTES, freeBytes);
        return false;
    }
    return true;
}

int CModelTaskManager::catalogJson(std::string *json)
{
    ensureAlgorithmState();
    const Catalog_S *catalog = get_algo_model_catalog();
    if (catalog == NULL)
    {
        return ERR_MODEL_NOT_READY;
    }
    CModelManager &manager = CModelManager::instance();
    Json::Object *pRoot = Json::init();
    Json::add(pRoot, "device_type", catalog->deviceType);
    Json::Object *pModels = Json::Array::init();
    for (unsigned int i = 0; i < catalog->modelCount; ++i)
    {
        const ModelEntry_S &entry = catalog->models[i];
        Json::Object *pItem = Json::init();
        Json::add(pItem, "model_id", entry.modelId);
        Json::add(pItem, "display_name", entry.displayName);
        Json::add(pItem, "expected_size_bytes", (long long)entry.expectedSizeBytes);
        Json::Object *pEvents = Json::Array::init();
        for (unsigned int e = 0; e < entry.eventCount; ++e)
        {
            Json::Array::add(pEvents, entry.eventValues[e]);
        }
        Json::add(pItem, "events", pEvents);

        const char *installStatus = "missing";
        bool verified = false;
        ModelRecord_S rec;
        if (manager.isChanging(entry.modelId))
        {
            installStatus = "changing";
        }
        else if (manager.getRecord(entry.modelId, &rec))
        {
            if (rec.state == INSTALL_VERIFIED)
            {
                installStatus = "installed";
                verified = true;
            }
            else if (rec.state == INSTALL_LEGACY_UNVERIFIED)
            {
                installStatus = "installed";
            }
            else
            {
                installStatus = "incompatible";
            }
        }
        Json::add(pItem, "factory", entry.factory);
        Json::add(pItem, "install_status", installStatus);
        Json::add(pItem, "verified", verified);

        RuntimeState_S runtime;
        getRuntimeState(entry.modelId, &runtime);
        const char *runStatus = "not_loaded";
        if (runtime.loadState == LOAD_LOADING)
        {
            runStatus = "loading";
        }
        else if (runtime.loadState == LOAD_RUNNING)
        {
            runStatus = "running";
        }
        else if (runtime.loadState == LOAD_FAILED)
        {
            runStatus = "load_failed";
        }
        Json::add(pItem, "run_status", runStatus);
        if (runtime.loadState == LOAD_FAILED)
        {
            Json::add(pItem, "error_code", runtime.errorCode);
            Json::add(pItem, "error_message", to_string((IpcRet_E)runtime.errorCode));
        }
        Json::Array::add(pModels, pItem);
    }
    Json::add(pRoot, "models", pModels);

    /* 每个事件/算法一行：同一模型共用时，前端按这里的状态单独展示 */
    Json::Object *pAlgorithms = Json::Array::init();
    for (unsigned int i = 0; i < catalog->modelCount; ++i)
    {
        const ModelEntry_S &entry = catalog->models[i];
        ModelRecord_S rec;
        const bool recordPresent = manager.getRecord(entry.modelId, &rec);
        const bool verified = recordPresent && rec.state == INSTALL_VERIFIED;
        const bool modelUsable = recordPresent &&
                                 (rec.state == INSTALL_VERIFIED || rec.state == INSTALL_LEGACY_UNVERIFIED);
        RuntimeState_S runtime;
        getRuntimeState(entry.modelId, &runtime);
        const char *runStatus = "not_loaded";
        if (runtime.loadState == LOAD_LOADING)
        {
            runStatus = "loading";
        }
        else if (runtime.loadState == LOAD_RUNNING)
        {
            runStatus = "running";
        }
        else if (runtime.loadState == LOAD_FAILED)
        {
            runStatus = "load_failed";
        }
        for (unsigned int e = 0; e < entry.eventCount; ++e)
        {
            const unsigned int eventValue = (unsigned int) entry.eventValues[e];
            Json::Object *pItem = Json::init();
            Json::add(pItem, "event", (int) eventValue);
            Json::add(pItem, "model_id", entry.modelId);
            /* 旧目录没有该数组时按可安装处理，保持接口兼容 */
            Json::add(pItem, "installable",
                      entry.installableFlags == NULL || entry.installableFlags[e]);
            Json::add(pItem, "installed",
                      modelUsable && CAlgorithmState::instance().isInstalled(eventValue, entry.modelId));
            Json::add(pItem, "verified", verified);
            Json::add(pItem, "run_status", runStatus);
            Json::Array::add(pAlgorithms, pItem);
        }
    }
    Json::add(pRoot, "algorithms", pAlgorithms);

    *json = Json::to_string(pRoot);
    Json::deinit(pRoot);
    return OK;
}

std::string CModelTaskManager::buildTaskJsonLocked(const ModelTask_S &task)
{
    Json::Object *pRoot = Json::init();
    Json::add(pRoot, "task_id", task.taskId);
    Json::add(pRoot, "task_type", taskTypeString(task.type));
    Json::add(pRoot, "status", stageString(task.stage));
    Json::Object *pModels = Json::Array::init();
    if (task.type == MODEL_TASK_DOWNLOAD)
    {
        for (size_t i = 0; i < task.items.size(); ++i)
        {
            const ModelDownloadItem_S &item = task.items[i];
            Json::Object *pItem = Json::init();
            Json::add(pItem, "model_id", item.modelId);
            Json::add(pItem, "status", item.status);
            Json::add(pItem, "downloaded_bytes", (long long)item.downloadedBytes);
            Json::add(pItem, "expected_size_bytes", (long long)item.expectedBytes);
            if (!item.events.empty())
            {
                Json::Object *pEvents = Json::Array::init();
                for (size_t e = 0; e < item.events.size(); ++e)
                {
                    Json::Array::add(pEvents, (int) item.events[e]);
                }
                Json::add(pItem, "events", pEvents);
            }
            unsigned int percent = 0;
            if (item.expectedBytes > 0)
            {
                percent = (unsigned int)(item.downloadedBytes * 100 / item.expectedBytes);
            }
            if (percent > 100)
            {
                percent = 100;
            }
            Json::add(pItem, "progress_percent", (int)percent);
            if (item.status == "failed")
            {
                Json::add(pItem, "error_code", item.errorCode);
                Json::add(pItem, "error_message", item.errorMessage);
            }
            if (item.canResume)
            {
                Json::add(pItem, "can_resume", true);
            }
            Json::Array::add(pModels, pItem);
        }
    }
    else
    {
        Json::Object *pItem = Json::init();
        Json::add(pItem, "model_id", task.modelId);
        Json::add(pItem, "status", stageString(task.stage));
        Json::add(pItem, "downloaded_bytes", (long long)task.writtenBytes);
        Json::add(pItem, "expected_size_bytes", (long long)task.expectedBytes);
        unsigned int percent = 0;
        if (task.expectedBytes > 0)
        {
            percent = (unsigned int)(task.writtenBytes * 100 / task.expectedBytes);
        }
        if (percent > 100)
        {
            percent = 100;
        }
        Json::add(pItem, "progress_percent", (int)percent);
        if (task.stage == MODEL_STAGE_FAILED)
        {
            Json::add(pItem, "error_code", task.errorCode);
            Json::add(pItem, "error_message", task.errorMessage);
        }
        Json::Array::add(pModels, pItem);
    }
    Json::add(pRoot, "models", pModels);
    const std::string text = Json::to_string(pRoot);
    Json::deinit(pRoot);
    return text;
}

int CModelTaskManager::queryTaskJson(const char *taskId, std::string *json)
{
    if (taskId == NULL || taskId[0] == '\0')
    {
        return ERR_PARAM;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_bHasCurrent && m_stCurrent.taskId == taskId)
    {
        *json = buildTaskJsonLocked(m_stCurrent);
        return OK;
    }
    if (m_bHasLast && m_stLastFinished.taskId == taskId)
    {
        *json = buildTaskJsonLocked(m_stLastFinished);
        return OK;
    }
    return ERR_MODEL_TASK_NOT_FOUND;
}

int CModelTaskManager::createImportTask(int onlineUserId, const char *modelId,
                                        ModelTask_S *task, bool *alreadyInstalled)
{
    if (alreadyInstalled != NULL)
    {
        *alreadyInstalled = false;
    }
    if (!isAdmin(onlineUserId))
    {
        return ERR_USER_PERMISSION;
    }
    ensureAlgorithmState();
    const ModelEntry_S *entry = findEntry(modelId);
    if (entry == NULL)
    {
        return ERR_MODEL_UNKNOWN;
    }
    CModelManager &manager = CModelManager::instance();
    ModelRecord_S rec;
    if (manager.getRecord(modelId, &rec) && rec.state == INSTALL_VERIFIED)
    {
        if (alreadyInstalled != NULL)
        {
            *alreadyInstalled = true;
        }
        return OK;
    }
    if (isModelInUse(modelId))
    {
        return ERR_MODEL_IN_USE;
    }
    if (!hasEnoughSpace(entry->installPath, entry->expectedSizeBytes))
    {
        return ERR_MODEL_SPACE;
    }

    std::string taskId;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_bHasCurrent && isActiveStage(m_stCurrent.stage))
        {
            return ERR_MODEL_TASK_BUSY;
        }
        if (m_bHasCurrent)
        {
            m_stLastFinished = m_stCurrent;
            m_bHasLast = true;
        }
        m_stCurrent = ModelTask_S();
        m_stCurrent.taskId = makeTaskId();
        m_stCurrent.type = MODEL_TASK_IMPORT;
        m_stCurrent.stage = MODEL_STAGE_WAITING_UPLOAD;
        m_stCurrent.modelId = modelId;
        m_stCurrent.expectedBytes = entry->expectedSizeBytes;
        m_stCurrent.stagingPath = std::string(ALGO_MODEL_STAGING_DIR) + "/" + m_stCurrent.taskId + ".part";
        unsigned char token[16] = {0};
        /* 凭证来自系统随机源；取不到就撤销任务，不能退回可猜的编号 */
        if (RAND_bytes(token, sizeof(token)) != 1)
        {
            m_bHasCurrent = false;
            return ERR_MODEL_IO;
        }
        char hex[33] = {0};
        for (int i = 0; i < 16; ++i)
        {
            snprintf(&hex[i * 2], 3, "%02x", token[i]);
        }
        m_stCurrent.uploadToken = hex;
        m_bHasCurrent = true;
        taskId = m_stCurrent.taskId;
        if (task != NULL)
        {
            *task = m_stCurrent;
        }
        notifyStatusLocked(true);
    }
    std::thread timeoutThread(&CModelTaskManager::timeoutLoop, this, taskId);
    /* 超时线程只做一次 sleep，按 taskId 匹配后结束；detach 避免阻塞网页命令线程 */
    timeoutThread.detach();
    return OK;
}

int CModelTaskManager::createDeleteTask(int onlineUserId, const char *modelId, unsigned int event,
                                        ModelTask_S *task, bool *alreadyMissing, bool *synchronousDone)
{
    if (alreadyMissing != NULL)
    {
        *alreadyMissing = false;
    }
    if (synchronousDone != NULL)
    {
        *synchronousDone = false;
    }
    if (!isAdmin(onlineUserId))
    {
        return ERR_USER_PERMISSION;
    }
    const ModelEntry_S *entry = findEntry(modelId);
    if (entry == NULL)
    {
        return ERR_MODEL_UNKNOWN;
    }
    if (entry->factory)
    {
        return ERR_MODEL_BUILTIN;
    }
    if (event != 0 && !entryHasEvent(entry, event))
    {
        return ERR_PARAM;
    }
    ensureAlgorithmState();

    CModelManager &manager = CModelManager::instance();
    ModelRecord_S rec;
    if (!manager.getRecord(modelId, &rec))
    {
        if (alreadyMissing != NULL)
        {
            *alreadyMissing = true;
        }
        return OK;
    }

    /* 带 event：只取消这一行；该模型还有别的已安装算法时不删文件 */
    if (event != 0)
    {
        const bool willDeleteModel = !CAlgorithmState::instance().hasOtherInstalled(event, modelId);
        /* 真要删文件时先检查占用；只取消单行且模型保留时不受其他事件影响 */
        if (willDeleteModel && isModelInUse(modelId))
        {
            return ERR_MODEL_IN_USE;
        }
        const int markRet = CAlgorithmState::instance().setInstalled(event, modelId, false);
        if (markRet != OK)
        {
            return markRet;
        }
        if (!willDeleteModel)
        {
            if (synchronousDone != NULL)
            {
                *synchronousDone = true;
            }
            return OK;
        }
    }
    else if (isModelInUse(modelId))
    {
        return ERR_MODEL_IN_USE;
    }

    std::string taskId;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_bHasCurrent && isActiveStage(m_stCurrent.stage))
        {
            return ERR_MODEL_TASK_BUSY;
        }
        if (m_bHasCurrent)
        {
            m_stLastFinished = m_stCurrent;
            m_bHasLast = true;
        }
        m_stCurrent = ModelTask_S();
        m_stCurrent.taskId = makeTaskId();
        m_stCurrent.type = MODEL_TASK_DELETE;
        m_stCurrent.stage = MODEL_STAGE_DELETING;
        m_stCurrent.modelId = modelId;
        m_bHasCurrent = true;
        taskId = m_stCurrent.taskId;
        if (task != NULL)
        {
            *task = m_stCurrent;
        }
        notifyStatusLocked(true);
        m_queue.push_back(taskId);
    }
    /* 删除前先标记“变更中”，避免 worker 真正动手前还有请求按旧模型放行 */
    manager.markChanging(modelId, true);
    m_cv.notify_one();
    return OK;
}

int CModelTaskManager::createDownloadTask(int onlineUserId, const std::vector<std::string> &modelIds,
                                          const std::vector<AlgorithmRequest_S> &algorithms,
                                          ModelTask_S *task, bool *alreadyInstalled, bool *synchronousDone)
{
    if (alreadyInstalled != NULL)
    {
        *alreadyInstalled = false;
    }
    if (synchronousDone != NULL)
    {
        *synchronousDone = false;
    }
    if (!isAdmin(onlineUserId))
    {
        return ERR_USER_PERMISSION;
    }
    if (get_algo_model_catalog() == NULL)
    {
        return ERR_MODEL_NOT_READY;
    }
    ensureAlgorithmState();

    /* 先校验算法行：模型必须在本次请求里，事件必须属于该模型 */
    for (size_t a = 0; a < algorithms.size(); ++a)
    {
        const ModelEntry_S *entry = findEntry(algorithms[a].modelId.c_str());
        if (entry == NULL)
        {
            return ERR_MODEL_UNKNOWN;
        }
        if (algorithms[a].event == 0 || !entryHasEvent(entry, algorithms[a].event))
        {
            return ERR_PARAM;
        }
        bool inRequest = false;
        for (size_t i = 0; i < modelIds.size(); ++i)
        {
            if (modelIds[i] == algorithms[a].modelId)
            {
                inRequest = true;
                break;
            }
        }
        if (!inRequest)
        {
            return ERR_PARAM;
        }
    }

    std::vector<const ModelEntry_S *> remaining;
    unsigned long long totalBytes = 0;
    bool markedAny = false;
    for (size_t i = 0; i < modelIds.size(); ++i)
    {
        const ModelEntry_S *entry = findEntry(modelIds[i].c_str());
        if (entry == NULL)
        {
            return ERR_MODEL_UNKNOWN;
        }
        bool duplicated = false;
        for (size_t j = 0; j < remaining.size(); ++j)
        {
            if (strcmp(remaining[j]->modelId, entry->modelId) == 0)
            {
                duplicated = true;
                break;
            }
        }
        if (duplicated)
        {
            continue;
        }
        ModelRecord_S rec;
        if (CModelManager::instance().getRecord(entry->modelId, &rec) && rec.state == INSTALL_VERIFIED)
        {
            /* 模型已安装：只标记本次请求的算法行，不建下载任务 */
            for (size_t a = 0; a < algorithms.size(); ++a)
            {
                if (algorithms[a].modelId != entry->modelId)
                {
                    continue;
                }
                if (!CAlgorithmState::instance().isInstalled(algorithms[a].event, entry->modelId))
                {
                    const int markRet = CAlgorithmState::instance().setInstalled(
                        algorithms[a].event, entry->modelId, true);
                    if (markRet != OK)
                    {
                        return markRet;
                    }
                    markedAny = true;
                }
            }
            continue;
        }
        if (isModelInUse(entry->modelId))
        {
            return ERR_MODEL_IN_USE;
        }
        remaining.push_back(entry);
        totalBytes += entry->expectedSizeBytes;
    }
    if (remaining.empty())
    {
        if (markedAny && synchronousDone != NULL)
        {
            *synchronousDone = true;
        }
        else if (alreadyInstalled != NULL)
        {
            *alreadyInstalled = true;
        }
        return OK;
    }
    if (!hasEnoughSpace(ALGO_MODEL_STAGING_DIR, totalBytes))
    {
        return ERR_MODEL_SPACE;
    }

    std::string taskId;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_bHasCurrent && isActiveStage(m_stCurrent.stage))
        {
            return ERR_MODEL_TASK_BUSY;
        }
        if (m_bHasCurrent)
        {
            m_stLastFinished = m_stCurrent;
            m_bHasLast = true;
        }
        m_stCurrent = ModelTask_S();
        m_stCurrent.taskId = makeTaskId();
        m_stCurrent.type = MODEL_TASK_DOWNLOAD;
        m_stCurrent.stage = MODEL_STAGE_RESOLVING;
        for (size_t i = 0; i < remaining.size(); ++i)
        {
            ModelDownloadItem_S item;
            item.modelId = remaining[i]->modelId;
            item.status = "resolving";
            item.downloadedBytes = 0;
            item.expectedBytes = remaining[i]->expectedSizeBytes;
            item.errorCode = 0;
            item.canResume = false;
            for (size_t a = 0; a < algorithms.size(); ++a)
            {
                if (algorithms[a].modelId == item.modelId)
                {
                    item.events.push_back(algorithms[a].event);
                }
            }
            m_stCurrent.items.push_back(item);
        }
        m_bHasCurrent = true;
        taskId = m_stCurrent.taskId;
        if (task != NULL)
        {
            *task = m_stCurrent;
        }
        notifyStatusLocked(true);
        m_queue.push_back(taskId);
    }
    m_cv.notify_one();
    dlog_info("模型下载任务创建：%s，%zu 个模型，共 %llu 字节", taskId.c_str(), remaining.size(), totalBytes);
    return OK;
}

int CModelTaskManager::cancelTask(int onlineUserId, const char *taskId, ModelTask_S *task)
{
    if (!isAdmin(onlineUserId))
    {
        return ERR_USER_PERMISSION;
    }
    if (taskId == NULL || taskId[0] == '\0')
    {
        return ERR_PARAM;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_bHasCurrent && m_stCurrent.taskId == taskId)
    {
        if (m_stCurrent.type != MODEL_TASK_DOWNLOAD)
        {
            if (task != NULL)
            {
                *task = m_stCurrent;
            }
            return ERR_PARAM;
        }
        if (isFinalStage(m_stCurrent.stage) || m_stCurrent.stage == MODEL_STAGE_CANCELLING)
        {
            if (task != NULL)
            {
                *task = m_stCurrent;
            }
            return OK;
        }
        m_stCurrent.stage = MODEL_STAGE_CANCELLING;
        m_bCancelRequested = true;
        if (task != NULL)
        {
            *task = m_stCurrent;
        }
        notifyStatusLocked(true);
        /* META 等待的谓词包含 m_bCancelRequested，worker 等待的是 m_cv，两个都要唤醒 */
        m_operationCv.notify_all();
        m_cv.notify_all();
        return OK;
    }
    if (m_bHasLast && m_stLastFinished.taskId == taskId)
    {
        if (task != NULL)
        {
            *task = m_stLastFinished;
        }
        return OK;
    }
    return ERR_MODEL_TASK_NOT_FOUND;
}

void CModelTaskManager::onOperationMessage(int actionCode, const std::string &data)
{
    Json::Object *pRoot = Json::init(data);
    if (pRoot == NULL)
    {
        return;
    }
    std::string taskId;
    std::string modelId;
    Json::get(pRoot, "task_id", taskId);
    Json::get(pRoot, "model_id", modelId);

    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_bHasCurrent || m_stCurrent.taskId != taskId || isFinalStage(m_stCurrent.stage))
    {
        Json::deinit(pRoot);
        return;
    }

    if (actionCode == AC_MODEL_DOWNLOAD_META)
    {
        long long cipherSize = 0;
        long long offset = 0;
        long long plainSize = 0;
        Json::get(pRoot, "cipher_size", cipherSize);
        Json::get(pRoot, "offset", offset);
        Json::get(pRoot, "plain_size", plainSize);
        m_stPendingMeta.modelId = modelId;
        m_stPendingMeta.cipherSize = (unsigned long long)cipherSize;
        m_stPendingMeta.offset = (unsigned long long)offset;
        m_stPendingMeta.plainSize = (unsigned long long)plainSize;
        m_stPendingMeta.plainSha256.clear();
        Json::get(pRoot, "cipher_sha256", m_stPendingMeta.cipherSha256);
        Json::get(pRoot, "plain_sha256", m_stPendingMeta.plainSha256);
        Json::get(pRoot, "url", m_stPendingMeta.url);
        Json::get(pRoot, "etag", m_stPendingMeta.etag);
        m_stPendingMeta.errorCode = 0;
        Json::get(pRoot, "error_code", m_stPendingMeta.errorCode);
        m_bMetaReady = true;
        m_operationCv.notify_all();
    }
    else if (actionCode == AC_MODEL_DOWNLOAD_PROGRESS)
    {
        long long downloaded = 0;
        Json::get(pRoot, "downloaded_bytes", downloaded);
        for (size_t i = 0; i < m_stCurrent.items.size(); ++i)
        {
            if (m_stCurrent.items[i].modelId == modelId)
            {
                m_stCurrent.items[i].downloadedBytes = (unsigned long long)downloaded;
                notifyStatusLocked(false);
                break;
            }
        }
    }
    else if (actionCode == AC_MODEL_DOWNLOAD_RESULT)
    {
        Json::get(pRoot, "status", m_stPendingResult.status);
        m_stPendingResult.modelId = modelId;
        m_stPendingResult.errorCode = 0;
        Json::get(pRoot, "error_code", m_stPendingResult.errorCode);
        Json::get(pRoot, "staging_path", m_stPendingResult.stagingPath);
        m_stPendingResult.canResume = false;
        Json::get(pRoot, "can_resume", m_stPendingResult.canResume);
        m_bResultReady = true;
        m_operationCv.notify_all();
    }
    Json::deinit(pRoot);
}

void CModelTaskManager::processDownloadTask(const std::string &taskId)
{
    ModelTask_S task;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_bHasCurrent || m_stCurrent.taskId != taskId)
        {
            return;
        }
        task = m_stCurrent;
    }
    dlog_info("模型下载开始：任务 %s，%zu 个模型", taskId.c_str(), task.items.size());

    bool failed = false;
    bool cancelled = false;

    for (size_t i = 0; i < task.items.size(); ++i)
    {
        const std::string modelId = task.items[i].modelId;
        const ModelEntry_S *entry = findEntry(modelId.c_str());
        if (entry == NULL)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.items[i].status = "failed";
            m_stCurrent.items[i].errorCode = ERR_MODEL_UNKNOWN;
            m_stCurrent.items[i].errorMessage = "模型不在当前型号清单";
            failed = true;
            break;
        }

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_bCancelRequested)
            {
                cancelled = true;
                break;
            }
            m_stCurrent.stage = MODEL_STAGE_RESOLVING;
            m_stCurrent.items[i].status = "resolving";
            m_bMetaReady = false;
            notifyStatusLocked(true);
        }

        {
            Json::Object *pRoot = Json::init();
            Json::add(pRoot, "task_id", taskId);
            Json::add(pRoot, "model_id", modelId);
            Json::add(pRoot, "plain_size", (long long)entry->expectedSizeBytes);
            Json::add(pRoot, "plain_sha256", entry->sha256Hex);
            const std::string message = Json::to_string(pRoot);
            Json::deinit(pRoot);
            COperationClient::instance()->send_withHead(message, AC_MODEL_DOWNLOAD_RESOLVE);
        }

        PendingMeta_S meta;
        bool gotMeta = false;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            /* 元数据最多等 30 秒：平台无响应时按失败结束，不能把任务卡在 resolving */
            m_operationCv.wait_for(lock, std::chrono::seconds(30),
                                   [this] { return m_bMetaReady || m_bStop || m_bCancelRequested; });
            if (m_bMetaReady)
            {
                meta = m_stPendingMeta;
                m_bMetaReady = false;
                gotMeta = true;
            }
        }
        if (!gotMeta)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_bCancelRequested)
            {
                cancelled = true;
            }
            else if (!m_bStop)
            {
                m_stCurrent.items[i].status = "failed";
                m_stCurrent.items[i].errorCode = ERR;
                m_stCurrent.items[i].errorMessage = "查询平台元数据超时";
                failed = true;
            }
            break;
        }
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_bCancelRequested)
            {
                cancelled = true;
                break;
            }
        }
        if (meta.errorCode != 0)
        {
            /* operation 的平台侧错误码：-1002 登录失效，-1003 没有匹配的模型包 */
            const char *message = "查询平台元数据失败";
            if (meta.errorCode == ERR_PLATFORM_TOKEN)
            {
                message = "运维平台登录失效";
            }
            else if (meta.errorCode == ERR_PLATFORM_NO_PACKAGE)
            {
                message = "平台上没有匹配的模型包";
            }
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.items[i].status = "failed";
            m_stCurrent.items[i].errorCode = meta.errorCode;
            m_stCurrent.items[i].errorMessage = message;
            failed = true;
            break;
        }
        if (meta.modelId != modelId || meta.url.empty() ||
            (!meta.cipherSha256.empty() && meta.cipherSha256.size() != 64))
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.items[i].status = "failed";
            m_stCurrent.items[i].errorCode = ERR_MODEL_VERIFY;
            m_stCurrent.items[i].errorMessage = "平台元数据不完整";
            failed = true;
            break;
        }
        /* operation 选中容器后再核对一次明文身份，防止元数据被改或旧版本 operation 选错 */
        if (!meta.plainSha256.empty() &&
            (meta.plainSize != entry->expectedSizeBytes ||
             meta.plainSha256 != entry->sha256Hex))
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.items[i].status = "failed";
            m_stCurrent.items[i].errorCode = ERR_MODEL_VERIFY;
            m_stCurrent.items[i].errorMessage = "模型包与固件清单不一致";
            failed = true;
            break;
        }

        const std::string stagingPath = std::string(ALGO_MODEL_STAGING_DIR) + "/" + taskId + ".part";
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.stage = MODEL_STAGE_DOWNLOADING;
            m_stCurrent.items[i].status = "downloading";
            m_stCurrent.items[i].downloadedBytes = 0;
            m_bResultReady = false;
            notifyStatusLocked(true);
        }

        {
            Json::Object *pRoot = Json::init();
            Json::add(pRoot, "task_id", taskId);
            Json::add(pRoot, "model_id", modelId);
            Json::add(pRoot, "url", meta.url);
            Json::add(pRoot, "offset", (long long)meta.offset);
            Json::add(pRoot, "etag", meta.etag);
            Json::add(pRoot, "cipher_size", (long long)meta.cipherSize);
            Json::add(pRoot, "cipher_sha256", meta.cipherSha256);
            Json::add(pRoot, "plain_size", (long long)entry->expectedSizeBytes);
            Json::add(pRoot, "plain_sha256", entry->sha256Hex);
            Json::add(pRoot, "staging_path", stagingPath);
            const std::string message = Json::to_string(pRoot);
            Json::deinit(pRoot);
            COperationClient::instance()->send_withHead(message, AC_MODEL_DOWNLOAD_START);
        }

        PendingResult_S result;
        bool gotResult = false;
        bool cancelSent = false;
        int waitedSeconds = 0;
        int cancelWaitSeconds = 0;
        for (;;)
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            /* 取消请求不让等待立即返回，避免空转把超时分支抢先触发 */
            m_operationCv.wait_for(lock, std::chrono::seconds(1),
                                   [this] { return m_bResultReady || m_bStop; });
            if (m_bResultReady)
            {
                result = m_stPendingResult;
                m_bResultReady = false;
                gotResult = true;
                break;
            }
            if (m_bStop)
            {
                return;
            }
            if (m_bCancelRequested && !cancelSent)
            {
                lock.unlock();
                Json::Object *pRoot = Json::init();
                Json::add(pRoot, "task_id", taskId);
                Json::add(pRoot, "model_id", modelId);
                const std::string message = Json::to_string(pRoot);
                Json::deinit(pRoot);
                COperationClient::instance()->send_withHead(message, AC_MODEL_DOWNLOAD_CANCEL);
                cancelSent = true;
                continue;
            }
            if (cancelSent)
            {
                if (++cancelWaitSeconds > 30)
                {
                    m_stCurrent.items[i].status = "skipped";
                    cancelled = true;
                    break;
                }
                continue;
            }
            if (++waitedSeconds > 1800)
            {
                /* 单个模型最长下载 30 分钟；超时后先通知 operation 停止，再按失败结束 */
                m_stCurrent.items[i].status = "failed";
                m_stCurrent.items[i].errorCode = ERR;
                m_stCurrent.items[i].errorMessage = "下载超时";
                failed = true;
                lock.unlock();
                Json::Object *pRoot = Json::init();
                Json::add(pRoot, "task_id", taskId);
                Json::add(pRoot, "model_id", modelId);
                const std::string message = Json::to_string(pRoot);
                Json::deinit(pRoot);
                COperationClient::instance()->send_withHead(message, AC_MODEL_DOWNLOAD_CANCEL);
                break;
            }
        }
        if (!gotResult)
        {
            break;
        }
        if (result.status == "cancelled")
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.items[i].status = "skipped";
            cancelled = true;
            break;
        }
        if (result.status != "completed")
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.items[i].status = "failed";
            m_stCurrent.items[i].errorCode = (result.errorCode != 0) ? result.errorCode : ERR_MODEL_IO;
            m_stCurrent.items[i].errorMessage = "模型下载失败";
            m_stCurrent.items[i].canResume = result.canResume;
            failed = true;
            break;
        }

        const std::string plainPath = result.stagingPath.empty() ? stagingPath : result.stagingPath;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.stage = MODEL_STAGE_VERIFYING;
            m_stCurrent.items[i].status = "verifying";
            m_stCurrent.items[i].downloadedBytes = entry->expectedSizeBytes;
            notifyStatusLocked(true);
        }
        char digest[65] = {0};
        if (sha256_file_hex(plainPath.c_str(), digest) != 0 ||
            strcmp(digest, entry->sha256Hex) != 0)
        {
            unlink(plainPath.c_str());
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.items[i].status = "failed";
            m_stCurrent.items[i].errorCode = ERR_MODEL_VERIFY;
            m_stCurrent.items[i].errorMessage = "明文哈希与清单不一致";
            failed = true;
            break;
        }

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.stage = MODEL_STAGE_INSTALLING;
            m_stCurrent.items[i].status = "installing";
            notifyStatusLocked(true);
        }
        CModelManager::instance().markChanging(modelId.c_str(), true);
        const int ret = CModelManager::instance().installFromFile(modelId.c_str(), plainPath.c_str(),
                                                                 "download");
        /* 无论安装成败都要清掉变更标记，否则这个模型会一直显示 changing */
        CModelManager::instance().markChanging(modelId.c_str(), false);
        unlink(plainPath.c_str());
        if (ret != OK)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.items[i].status = "failed";
            m_stCurrent.items[i].errorCode = ret;
            m_stCurrent.items[i].errorMessage = "安装失败";
            failed = true;
            break;
        }
        ModelDownloadItem_S completedItem;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stCurrent.items[i].status = "completed";
            completedItem = m_stCurrent.items[i];
            notifyStatusLocked(true);
        }
        /* 只标记本次请求的算法行；旧请求没有 events 时标记该模型全部事件 */
        markDownloadAlgorithms(completedItem);
        dlog_info("模型下载安装完成：%s，%llu 字节", modelId.c_str(), entry->expectedSizeBytes);
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_bHasCurrent || m_stCurrent.taskId != taskId)
    {
        return;
    }
    if (cancelled)
    {
        m_stCurrent.stage = MODEL_STAGE_CANCELLED;
        for (size_t i = 0; i < m_stCurrent.items.size(); ++i)
        {
            if (m_stCurrent.items[i].status != "completed")
            {
                m_stCurrent.items[i].status = "skipped";
            }
        }
    }
    else if (failed)
    {
        m_stCurrent.stage = MODEL_STAGE_FAILED;
        for (size_t i = 0; i < m_stCurrent.items.size(); ++i)
        {
            if (m_stCurrent.items[i].status == "resolving" ||
                m_stCurrent.items[i].status == "downloading")
            {
                m_stCurrent.items[i].status = "skipped";
            }
        }
        for (size_t i = 0; i < m_stCurrent.items.size(); ++i)
        {
            if (m_stCurrent.items[i].status == "failed")
            {
                m_stCurrent.errorCode = m_stCurrent.items[i].errorCode;
                m_stCurrent.errorMessage = m_stCurrent.items[i].errorMessage;
                break;
            }
        }
    }
    else
    {
        m_stCurrent.stage = MODEL_STAGE_COMPLETED;
    }
    m_bCancelRequested = false;
    m_bMetaReady = false;
    m_bResultReady = false;
    notifyStatusLocked(true);
    dlog_info("模型下载任务 %s 结束：%s，%zu 个模型，错误码 %d", taskId.c_str(),
              stageString(m_stCurrent.stage).c_str(), m_stCurrent.items.size(), m_stCurrent.errorCode);
    for (size_t i = 0; i < m_stCurrent.items.size(); ++i)
    {
        if (m_stCurrent.items[i].status == "failed")
        {
            dlog_warn("模型下载失败：%s，已下载 %llu/%llu 字节，错误码 %d，%s",
                      m_stCurrent.items[i].modelId.c_str(), m_stCurrent.items[i].downloadedBytes,
                      m_stCurrent.items[i].expectedBytes, m_stCurrent.items[i].errorCode,
                      m_stCurrent.items[i].errorMessage.c_str());
        }
    }
}

int CModelTaskManager::beginUpload(const char *taskId, const char *token,
                                   unsigned long long size, std::string *stagingPath,
                                   std::string *modelId, unsigned long long *plainSize)
{
    if (taskId == NULL || token == NULL || stagingPath == NULL)
    {
        return ERR_PARAM;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_bHasCurrent || m_stCurrent.taskId != taskId)
    {
        return ERR_MODEL_TASK_NOT_FOUND;
    }
    if (m_stCurrent.type != MODEL_TASK_IMPORT || m_stCurrent.stage != MODEL_STAGE_WAITING_UPLOAD ||
        m_stCurrent.uploadToken.empty() || m_stCurrent.uploadToken != token)
    {
        return ERR_MODEL_TASK_NOT_FOUND;
    }
    /* 包头 54~134 字节，明文字节由解密器按 manifest 再核对 */
    if (size < m_stCurrent.expectedBytes + 54 || size > m_stCurrent.expectedBytes + 256)
    {
        return ERR_MODEL_VERIFY;
    }
    m_stCurrent.uploadToken.clear();
    m_stCurrent.stage = MODEL_STAGE_UPLOADING;
    m_stCurrent.writtenBytes = 0;
    notifyStatusLocked(true);
    *stagingPath = m_stCurrent.stagingPath;
    if (modelId != NULL)
    {
        *modelId = m_stCurrent.modelId;
    }
    if (plainSize != NULL)
    {
        *plainSize = m_stCurrent.expectedBytes;
    }
    return OK;
}

void registerModelUploadHooks()
{
    Net::ModelUploadHooks_S hooks;
    hooks.begin = [](const std::string &taskId, const std::string &token, unsigned long long size,
                     std::string *stagingPath, std::string *modelId,
                     unsigned long long *plainSize) -> int {
        return CModelTaskManager::instance().beginUpload(taskId.c_str(), token.c_str(), size,
                                                         stagingPath, modelId, plainSize);
    };
    hooks.progress = [](const std::string &taskId, unsigned long long written) {
        CModelTaskManager::instance().uploadProgress(taskId.c_str(), written);
    };
    hooks.finished = [](const std::string &taskId) {
        CModelTaskManager::instance().uploadFinished(taskId.c_str());
    };
    hooks.failed = [](const std::string &taskId, int errorCode, const std::string &message) {
        CModelTaskManager::instance().uploadFailed(taskId.c_str(), errorCode, message.c_str());
    };
    Net::set_model_upload_hooks(hooks);
}

void CModelTaskManager::uploadProgress(const char *taskId, unsigned long long written)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_bHasCurrent && m_stCurrent.taskId == taskId && m_stCurrent.stage == MODEL_STAGE_UPLOADING)
    {
        m_stCurrent.writtenBytes = written;
        notifyStatusLocked(false);
    }
}

void CModelTaskManager::uploadFinished(const char *taskId)
{
    if (taskId == NULL)
    {
        return;
    }
    std::string id(taskId);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_bHasCurrent || m_stCurrent.taskId != id || m_stCurrent.stage != MODEL_STAGE_UPLOADING)
        {
            return;
        }
        m_stCurrent.stage = MODEL_STAGE_VERIFYING;
        m_queue.push_back(id);
        notifyStatusLocked(true);
    }
    m_cv.notify_one();
}

void CModelTaskManager::uploadFailed(const char *taskId, int errorCode, const char *message)
{
    if (taskId == NULL)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_bHasCurrent || m_stCurrent.taskId != taskId || isFinalStage(m_stCurrent.stage))
    {
        return;
    }
    m_stCurrent.stage = MODEL_STAGE_FAILED;
    m_stCurrent.errorCode = errorCode;
    m_stCurrent.errorMessage = (message != NULL) ? message : to_string((IpcRet_E)errorCode);
    unlink(m_stCurrent.stagingPath.c_str());
    notifyStatusLocked(true);
}

void CModelTaskManager::timeoutLoop(std::string taskId)
{
    sleep(UPLOAD_TIMEOUT_SECONDS);
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_bHasCurrent && m_stCurrent.taskId == taskId && m_stCurrent.stage == MODEL_STAGE_WAITING_UPLOAD)
    {
        m_stCurrent.stage = MODEL_STAGE_FAILED;
        m_stCurrent.errorCode = ERR;
        m_stCurrent.errorMessage = "等待上传超时";
        m_stCurrent.uploadToken.clear();
        dlog_error("模型导入任务等待上传超时：%s", taskId.c_str());
        notifyStatusLocked(true);
    }
}

void CModelTaskManager::workerLoop()
{
    for (;;)
    {
        std::string taskId;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock, [this] { return m_bStop || !m_queue.empty(); });
            if (m_bStop && m_queue.empty())
            {
                return;
            }
            taskId = m_queue.front();
            m_queue.pop_front();
        }
        processTask(taskId);
    }
}

void CModelTaskManager::processTask(const std::string &taskId)
{
    ModelTask_S task;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_bHasCurrent || m_stCurrent.taskId != taskId)
        {
            return;
        }
        task = m_stCurrent;
    }

    int ret = OK;
    if (task.type == MODEL_TASK_DOWNLOAD)
    {
        processDownloadTask(taskId);
        return;
    }
    if (task.type == MODEL_TASK_IMPORT)
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_bHasCurrent && m_stCurrent.taskId == taskId)
            {
                m_stCurrent.stage = MODEL_STAGE_INSTALLING;
                notifyStatusLocked(true);
            }
        }
        CModelManager::instance().markChanging(task.modelId.c_str(), true);
        ret = CModelManager::instance().installFromFile(task.modelId.c_str(),
                                                        task.stagingPath.c_str(), "import");
        CModelManager::instance().markChanging(task.modelId.c_str(), false);
        /* 安装器已把内容复制到目标路径，暂存明文无论成败都不再保留 */
        unlink(task.stagingPath.c_str());
    }
    else if (task.type == MODEL_TASK_DELETE)
    {
        ret = CModelManager::instance().removeModel(task.modelId.c_str());
        CModelManager::instance().markChanging(task.modelId.c_str(), false);
    }

    if (ret == OK)
    {
        ensureAlgorithmState();
        if (task.type == MODEL_TASK_IMPORT)
        {
            /* 导入安装成功表示整个模型可用，它的全部算法都标记已安装 */
            ModelDownloadItem_S item;
            item.modelId = task.modelId;
            markDownloadAlgorithms(item);
        }
        else if (task.type == MODEL_TASK_DELETE)
        {
            /* 删除后保留全部 false 记录，避免重启时把“无记录”当成新模型回填为已安装 */
            setModelAlgorithms(task.modelId.c_str(), false);
        }
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_bHasCurrent || m_stCurrent.taskId != taskId)
    {
        return;
    }
    if (ret == OK)
    {
        m_stCurrent.stage = MODEL_STAGE_COMPLETED;
        m_stCurrent.errorCode = 0;
        m_stCurrent.errorMessage.clear();
    }
    else
    {
        m_stCurrent.stage = MODEL_STAGE_FAILED;
        m_stCurrent.errorCode = ret;
        m_stCurrent.errorMessage = to_string((IpcRet_E)ret);
    }
    dlog_info("模型任务 %s 结束：%s（%d）", taskId.c_str(), stageString(m_stCurrent.stage).c_str(), ret);
    notifyStatusLocked(true);
}
}
#endif /* CAP_ALGO_MODEL */
