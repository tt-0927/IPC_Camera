/**
 * @FilePath     : algorithm_state.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-03 09:30:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-03 09:30:00
 * @Description  : 算法安装状态持久化：状态文件读写与内存记录
 */

#include "algorithm_state.h"

#if CAP_ALGO_MODEL

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>

#include "cJSON.h"
#include "IpcRet.h"

namespace
{
const int kStateFormatVersion = 1;
const size_t kStateFileMaxBytes = 128 * 1024;

ssize_t writeAll(int fd, const char *data, size_t len)
{
    size_t done = 0;
    while (done < len)
    {
        const ssize_t n = write(fd, data + done, len - done);
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return -1;
        }
        done += (size_t) n;
    }
    return (ssize_t) done;
}

int fsyncDirOf(const std::string &filePath)
{
    const size_t slash = filePath.find_last_of('/');
    const std::string dir = (slash == std::string::npos) ? "." : filePath.substr(0, slash);
    const int fd = open(dir.c_str(), O_RDONLY | O_DIRECTORY);
    if (fd < 0)
    {
        return ERR_MODEL_IO;
    }
    const int ret = fsync(fd);
    close(fd);
    return (ret == 0) ? OK : ERR_MODEL_IO;
}

int readFile(const std::string &path, std::string *out)
{
    const int fd = open(path.c_str(), O_RDONLY);
    if (fd < 0)
    {
        return (errno == ENOENT) ? -1 : ERR_MODEL_IO;
    }
    char buf[4096];
    out->clear();
    for (;;)
    {
        const ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            close(fd);
            return ERR_MODEL_IO;
        }
        if (n == 0)
        {
            break;
        }
        if (out->size() + (size_t) n > kStateFileMaxBytes)
        {
            close(fd);
            return ERR_MODEL_FORMAT;
        }
        out->append(buf, (size_t) n);
    }
    close(fd);
    return 0;
}
}

namespace AlgoModel
{
CAlgorithmState &CAlgorithmState::instance()
{
    static CAlgorithmState s_instance;
    return s_instance;
}

CAlgorithmState::CAlgorithmState() : m_loaded(false)
{
}

int CAlgorithmState::findLocked(const std::vector<AlgorithmInstallRecord_S> &records,
                                unsigned int event, const char *modelId)
{
    if (modelId == NULL)
    {
        return -1;
    }
    for (size_t i = 0; i < records.size(); ++i)
    {
        if (records[i].event == event && records[i].modelId == modelId)
        {
            return (int) i;
        }
    }
    return -1;
}

int CAlgorithmState::init(const char *path, bool *fileExisted)
{
    if (fileExisted != NULL)
    {
        *fileExisted = false;
    }
    if (path == NULL || path[0] == '\0')
    {
        return ERR_PARAM;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    m_path = path;
    m_records.clear();
    m_loaded = true;

    std::string text;
    const int readRet = readFile(m_path, &text);
    if (readRet != 0)
    {
        /* 文件不存在按“需要迁移”处理；其他读取错误同样交给调用方回填 */
        return (readRet == -1) ? OK : readRet;
    }

    cJSON *pRoot = cJSON_Parse(text.c_str());
    if (pRoot == NULL)
    {
        return ERR_MODEL_FORMAT;
    }
    cJSON *pVersion = cJSON_GetObjectItem(pRoot, "format_version");
    cJSON *pAlgorithms = cJSON_GetObjectItem(pRoot, "algorithms");
    if (pVersion == NULL || pVersion->valueint != kStateFormatVersion ||
        pAlgorithms == NULL || !cJSON_IsArray(pAlgorithms))
    {
        cJSON_Delete(pRoot);
        return ERR_MODEL_FORMAT;
    }

    const int count = cJSON_GetArraySize(pAlgorithms);
    for (int i = 0; i < count; ++i)
    {
        cJSON *pItem = cJSON_GetArrayItem(pAlgorithms, i);
        cJSON *pEvent = cJSON_GetObjectItem(pItem, "event");
        cJSON *pModel = cJSON_GetObjectItem(pItem, "model_id");
        cJSON *pInstalled = cJSON_GetObjectItem(pItem, "installed");
        if (pEvent == NULL || pModel == NULL || pModel->valuestring == NULL ||
            !cJSON_IsNumber(pEvent) || pEvent->valueint <= 0)
        {
            continue;
        }
        AlgorithmInstallRecord_S rec;
        rec.event = (unsigned int) pEvent->valueint;
        rec.modelId = pModel->valuestring;
        rec.installed = (pInstalled != NULL && cJSON_IsTrue(pInstalled));
        m_records.push_back(rec);
    }
    cJSON_Delete(pRoot);
    if (fileExisted != NULL)
    {
        *fileExisted = true;
    }
    return OK;
}

bool CAlgorithmState::isInstalled(unsigned int event, const char *modelId) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const int index = findLocked(m_records, event, modelId);
    return index >= 0 && m_records[(size_t) index].installed;
}

bool CAlgorithmState::contains(unsigned int event, const char *modelId) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return findLocked(m_records, event, modelId) >= 0;
}

int CAlgorithmState::setInstalled(unsigned int event, const char *modelId, bool installed)
{
    if (modelId == NULL || modelId[0] == '\0' || event == 0)
    {
        return ERR_PARAM;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    int index = findLocked(m_records, event, modelId);
    if (index < 0)
    {
        AlgorithmInstallRecord_S rec;
        rec.event = event;
        rec.modelId = modelId;
        rec.installed = installed;
        m_records.push_back(rec);
    }
    else
    {
        m_records[(size_t) index].installed = installed;
    }
    if (!m_loaded)
    {
        return OK;
    }
    return saveLocked();
}

bool CAlgorithmState::hasInstalledForModel(const char *modelId) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (modelId == NULL)
    {
        return false;
    }
    for (size_t i = 0; i < m_records.size(); ++i)
    {
        if (m_records[i].installed && m_records[i].modelId == modelId)
        {
            return true;
        }
    }
    return false;
}

bool CAlgorithmState::hasOtherInstalled(unsigned int event, const char *modelId) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (modelId == NULL)
    {
        return false;
    }
    for (size_t i = 0; i < m_records.size(); ++i)
    {
        if (m_records[i].installed && m_records[i].modelId == modelId && m_records[i].event != event)
        {
            return true;
        }
    }
    return false;
}

int CAlgorithmState::clearModel(const char *modelId)
{
    if (modelId == NULL)
    {
        return ERR_PARAM;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    for (size_t i = m_records.size(); i > 0; --i)
    {
        if (m_records[i - 1].modelId == modelId)
        {
            m_records.erase(m_records.begin() + (long) (i - 1));
        }
    }
    if (!m_loaded)
    {
        return OK;
    }
    return saveLocked();
}

int CAlgorithmState::replaceAll(const std::vector<AlgorithmInstallRecord_S> &records)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_records = records;
    if (!m_loaded)
    {
        return OK;
    }
    return saveLocked();
}

std::vector<AlgorithmInstallRecord_S> CAlgorithmState::snapshot() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_records;
}

int CAlgorithmState::saveLocked()
{
    cJSON *pRoot = cJSON_CreateObject();
    if (pRoot == NULL)
    {
        return ERR_MODEL_IO;
    }
    cJSON_AddNumberToObject(pRoot, "format_version", kStateFormatVersion);
    cJSON *pAlgorithms = cJSON_AddArrayToObject(pRoot, "algorithms");
    if (pAlgorithms == NULL)
    {
        cJSON_Delete(pRoot);
        return ERR_MODEL_IO;
    }
    for (size_t i = 0; i < m_records.size(); ++i)
    {
        cJSON *pItem = cJSON_CreateObject();
        if (pItem == NULL)
        {
            cJSON_Delete(pRoot);
            return ERR_MODEL_IO;
        }
        cJSON_AddNumberToObject(pItem, "event", (double) m_records[i].event);
        cJSON_AddStringToObject(pItem, "model_id", m_records[i].modelId.c_str());
        cJSON_AddBoolToObject(pItem, "installed", m_records[i].installed);
        cJSON_AddItemToArray(pAlgorithms, pItem);
    }
    char *text = cJSON_PrintUnformatted(pRoot);
    cJSON_Delete(pRoot);
    if (text == NULL)
    {
        return ERR_MODEL_IO;
    }
    const std::string data(text);
    cJSON_free(text);

    const std::string tmpPath = m_path + ".tmp";
    const int fd = open(tmpPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
    {
        return ERR_MODEL_IO;
    }
    int ret = OK;
    if (writeAll(fd, data.data(), data.size()) != (ssize_t) data.size() || fsync(fd) != 0)
    {
        ret = ERR_MODEL_IO;
    }
    close(fd);
    if (ret != OK)
    {
        unlink(tmpPath.c_str());
        return ret;
    }
    if (rename(tmpPath.c_str(), m_path.c_str()) != 0)
    {
        unlink(tmpPath.c_str());
        return ERR_MODEL_IO;
    }
    return fsyncDirOf(m_path);
}
}
#endif /* CAP_ALGO_MODEL */
