/**
 * @FilePath     : model_manager.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型管理器
 */

#include "model_manager.h"

#if CAP_ALGO_MODEL

#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <vector>

#include "dlog.h"
#include "IpcRet.h"
#include "sha256.h"

namespace
{
void makeDirs(const std::string &path)
{
    for (size_t i = 1; i <= path.size(); ++i)
    {
        if (i == path.size() || path[i] == '/')
        {
            const std::string part = path.substr(0, i);
            if (!part.empty())
            {
                mkdir(part.c_str(), 0755);
            }
        }
    }
}
}

namespace AlgoModel
{
CModelManager &CModelManager::instance()
{
    static CModelManager s_instance;
    return s_instance;
}

CModelManager::CModelManager() : m_registry(CModelRegistry::instance()), m_installer(m_registry), m_scanning(false)
{
}

int CModelManager::init(const char *registryPath, const char *stagingDir)
{
    const Catalog_S *catalog = get_algo_model_catalog();
    if (catalog == NULL)
    {
        return ERR_MODEL_NOT_READY;
    }
    if (stagingDir != NULL)
    {
        m_stagingDir = stagingDir;
        makeDirs(m_stagingDir);
    }
    const int ret = m_registry.load(registryPath);
    if (ret != OK)
    {
        /* 注册表损坏：保留原文件，不自动加载或删除模型 */
        dlog_error("模型注册表加载失败（%d），等待人工恢复：%s", ret, registryPath);
        return ret;
    }
    for (unsigned int i = 0; i < catalog->modelCount; ++i)
    {
        /* 单个模型恢复失败不阻断启动：下次开机还会再试，重新安装也会覆盖 */
        m_installer.recoverFor(catalog->models[i].installPath);
    }
    /* 任务状态不跨重启保留，暂存文件不属于任何任务 */
    cleanupStaging();
    return OK;
}

int CModelManager::startScan()
{
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        if (m_scanning.load())
        {
            return OK;
        }
        m_scanning.store(true);
    }
    std::thread worker(&CModelManager::runScan, this);
    /* 单例不析构，扫描线程随进程结束，不需要 join；扫描状态靠 m_scanning 回收 */
    worker.detach();
    return OK;
}

bool CModelManager::scanning() const
{
    return m_scanning.load();
}

void CModelManager::setScanCompleteCallback(std::function<void()> callback)
{
    std::lock_guard<std::mutex> lock(m_stateMutex);
    m_scanCallback = callback;
}

void CModelManager::markChanging(const char *modelId, bool changing)
{
    if (modelId == NULL)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_stateMutex);
    if (changing)
    {
        m_changing.insert(modelId);
    }
    else
    {
        m_changing.erase(modelId);
    }
}

bool CModelManager::isChanging(const char *modelId) const
{
    if (modelId == NULL)
    {
        return false;
    }
    std::lock_guard<std::mutex> lock(m_stateMutex);
    return m_changing.find(modelId) != m_changing.end();
}

void CModelManager::runScan()
{
    const Catalog_S *catalog = get_algo_model_catalog();
    std::vector<ModelRecord_S> updates;
    std::vector<std::string> removals;
    if (catalog != NULL)
    {
        for (unsigned int i = 0; i < catalog->modelCount; ++i)
        {
            const ModelEntry_S &entry = catalog->models[i];
            ModelRecord_S old;
            const bool hadRecord = m_registry.find(entry.modelId, &old);
            struct stat st;
            if (stat(entry.installPath, &st) != 0)
            {
                removals.push_back(entry.modelId);
                continue;
            }
            const unsigned long long size = (unsigned long long) st.st_size;
            const unsigned long long mtime = (unsigned long long) st.st_mtime;
            /* 已核验且大小、修改时间都没变：不重新算哈希 */
            if (hadRecord && old.state == kInstallVerified && old.sizeBytes == size && old.mtimeSec == mtime)
            {
                continue;
            }
            char digest[65] = { 0 };
            if (sha256_file_hex(entry.installPath, digest) != 0)
            {
                continue;
            }
            ModelRecord_S rec;
            rec.modelId = entry.modelId;
            rec.sizeBytes = size;
            rec.sha256Hex = digest;
            rec.state = (size == entry.expectedSizeBytes && strcmp(digest, entry.sha256Hex) == 0) ? kInstallVerified
                                                                                                  : kInstallLegacyUnverified;
            rec.source = hadRecord ? old.source : "firmware";
            rec.mtimeSec = mtime;
            updates.push_back(rec);
        }
    }

    std::function<void()> callback;
    {
        /* lock: 扫描结果写回和保存放在状态锁内，避免 getRecord() 读到改了一半的记录 */
        std::lock_guard<std::mutex> lock(m_stateMutex);
        for (size_t i = 0; i < removals.size(); ++i)
        {
            m_registry.erase(removals[i].c_str());
        }
        for (size_t i = 0; i < updates.size(); ++i)
        {
            m_registry.upsert(updates[i]);
        }
        if (!removals.empty() || !updates.empty())
        {
            const int ret = m_registry.save();
            if (ret != OK)
            {
                dlog_error("模型注册表写回失败（%d）", ret);
            }
        }
        m_scanning.store(false);
        callback = m_scanCallback;
    }
    dlog_info("算法模型扫描完成：型号 %s，模型 %u 个", catalog ? catalog->deviceType : "-", catalog ? catalog->modelCount : 0);
    if (callback)
    {
        callback();
    }
}

ReadyState_E CModelManager::queryReadyState(const char *modelId)
{
    const ModelEntry_S *entry = findEntry(modelId);
    if (entry == NULL)
    {
        return kMissing;
    }
    std::lock_guard<std::mutex> lock(m_stateMutex);
    if (m_changing.find(modelId) != m_changing.end())
    {
        return kChanging;
    }
    ModelRecord_S rec;
    if (m_registry.find(modelId, &rec))
    {
        if (rec.state == kInstallVerified)
        {
            return kReady;
        }
        if (rec.state == kInstallLegacyUnverified)
        {
            return kLegacyUnverified;
        }
        return kIncompatible;
    }
    /* 扫描期间乐观放行：文件在、大小与 manifest 一致就先当已安装 */
    if (m_scanning.load())
    {
        struct stat st;
        if (stat(entry->installPath, &st) == 0 && (unsigned long long) st.st_size == entry->expectedSizeBytes)
        {
            return kReady;
        }
    }
    return kMissing;
}

const ModelEntry_S *CModelManager::findEntry(const char *modelId) const
{
    const Catalog_S *catalog = get_algo_model_catalog();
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

int CModelManager::installFromFile(const char *modelId, const char *plainPath, const char *source)
{
    const ModelEntry_S *entry = findEntry(modelId);
    if (entry == NULL)
    {
        return ERR_MODEL_UNKNOWN;
    }
    ModelInstallRequest_S request;
    request.modelId = entry->modelId;
    request.plainPath = (plainPath != NULL) ? plainPath : "";
    request.installPath = entry->installPath;
    request.expectedSizeBytes = entry->expectedSizeBytes;
    request.expectedSha256 = entry->sha256Hex;
    request.source = (source != NULL) ? source : "";
    return m_installer.install(request);
}

int CModelManager::removeModel(const char *modelId)
{
    const ModelEntry_S *entry = findEntry(modelId);
    if (entry == NULL)
    {
        return ERR_MODEL_UNKNOWN;
    }
    return m_installer.remove(modelId, entry->installPath);
}

int CModelManager::cleanupStaging()
{
    if (m_stagingDir.empty())
    {
        return OK;
    }
    DIR *dir = opendir(m_stagingDir.c_str());
    if (dir == NULL)
    {
        return OK; /* 目录不存在说明没有残留 */
    }
    struct dirent *ent = NULL;
    while ((ent = readdir(dir)) != NULL)
    {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
        {
            continue;
        }
        const std::string path = m_stagingDir + "/" + ent->d_name;
        struct stat st;
        if (stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode))
        {
            unlink(path.c_str());
        }
    }
    closedir(dir);
    return OK;
}

bool CModelManager::getRecord(const char *modelId, ModelRecord_S *out) const
{
    std::lock_guard<std::mutex> lock(m_stateMutex);
    return m_registry.find(modelId, out);
}
}
#endif /* CAP_ALGO_MODEL */
