/**
 * @FilePath     : model_registry.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型安装注册表
 */

#include "model_registry.h"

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
const int kRegistryFormatVersion = 1;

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

/* 只 fsync 文件不够：断电后目录项可能还没落盘，rename 结果会丢，因此目录也要 fsync */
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
}

namespace AlgoModel
{
CModelRegistry &CModelRegistry::instance()
{
    static CModelRegistry s_instance;
    return s_instance;
}

CModelRegistry::CModelRegistry() : m_recoveryNeeded(false)
{
}

int CModelRegistry::load(const char *path)
{
    if (path == NULL || path[0] == '\0')
    {
        return ERR_PARAM;
    }
    m_path = path;
    m_records.clear();
    m_recoveryNeeded = false;

    struct stat st;
    if (stat(path, &st) != 0)
    {
        return (errno == ENOENT) ? OK : ERR_MODEL_IO;
    }
    if (st.st_size <= 0)
    {
        return OK;
    }
    if ((unsigned long long) st.st_size > kMaxFileBytes)
    {
        m_recoveryNeeded = true;
        return ERR_MODEL_FORMAT;
    }

    std::string text((size_t) st.st_size, '\0');
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
    {
        return ERR_MODEL_IO;
    }
    size_t got = 0;
    while (got < text.size())
    {
        const ssize_t n = read(fd, &text[got], text.size() - got);
        if (n <= 0)
        {
            close(fd);
            m_recoveryNeeded = true;
            return ERR_MODEL_IO;
        }
        got += (size_t) n;
    }
    close(fd);

    cJSON *root = cJSON_Parse(text.c_str());
    if (root == NULL)
    {
        m_recoveryNeeded = true;
        return ERR_MODEL_FORMAT;
    }
    bool ok = false;
    /* 整份解析通过才替换内存记录：中途发现坏条目就全部丢弃，不留半份注册表 */
    do
    {
        const cJSON *version = cJSON_GetObjectItemCaseSensitive(root, "format_version");
        const cJSON *records = cJSON_GetObjectItemCaseSensitive(root, "models");
        if (!cJSON_IsNumber(version) || (int) version->valuedouble != kRegistryFormatVersion || !cJSON_IsArray(records))
        {
            break;
        }
        std::vector<ModelRecord_S> parsed;
        bool valid = true;
        const cJSON *item = NULL;
        cJSON_ArrayForEach(item, records)
        {
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(item, "model_id");
            const cJSON *size = cJSON_GetObjectItemCaseSensitive(item, "size_bytes");
            const cJSON *sha = cJSON_GetObjectItemCaseSensitive(item, "sha256");
            const cJSON *state = cJSON_GetObjectItemCaseSensitive(item, "state");
            const cJSON *source = cJSON_GetObjectItemCaseSensitive(item, "source");
            const cJSON *mtime = cJSON_GetObjectItemCaseSensitive(item, "mtime_sec");
            if (!cJSON_IsString(id) || id->valuestring == NULL || id->valuestring[0] == '\0' || !cJSON_IsNumber(size) ||
                size->valuedouble < 0 || !cJSON_IsString(sha) || sha->valuestring == NULL || strlen(sha->valuestring) != 64 ||
                !cJSON_IsNumber(state) || (int) state->valuedouble < kInstallVerified || (int) state->valuedouble > kInstallIncompatible)
            {
                valid = false;
                break;
            }
            ModelRecord_S rec;
            rec.modelId = id->valuestring;
            rec.sizeBytes = (unsigned long long) size->valuedouble;
            rec.sha256Hex = sha->valuestring;
            rec.state = (int) state->valuedouble;
            rec.source = cJSON_IsString(source) && source->valuestring ? source->valuestring : "";
            rec.mtimeSec = cJSON_IsNumber(mtime) && mtime->valuedouble > 0 ? (unsigned long long) mtime->valuedouble : 0;
            for (size_t i = 0; i < parsed.size(); ++i)
            {
                if (parsed[i].modelId == rec.modelId)
                {
                    valid = false;
                    break;
                }
            }
            if (!valid)
            {
                break;
            }
            parsed.push_back(rec);
        }
        if (!valid)
        {
            break;
        }
        m_records.swap(parsed);
        ok = true;
    }
    while (false);
    cJSON_Delete(root);

    if (!ok)
    {
        m_records.clear();
        m_recoveryNeeded = true;
        return ERR_MODEL_FORMAT;
    }
    return OK;
}

int CModelRegistry::save()
{
    if (m_path.empty())
    {
        return ERR_UNINIT;
    }
    cJSON *root = cJSON_CreateObject();
    if (root == NULL)
    {
        return ERR_MODEL_IO;
    }
    cJSON_AddNumberToObject(root, "format_version", kRegistryFormatVersion);
    cJSON *records = cJSON_AddArrayToObject(root, "models");
    for (size_t i = 0; i < m_records.size(); ++i)
    {
        const ModelRecord_S &rec = m_records[i];
        cJSON *item = cJSON_CreateObject();
        if (item == NULL)
        {
            cJSON_Delete(root);
            return ERR_MODEL_IO;
        }
        cJSON_AddStringToObject(item, "model_id", rec.modelId.c_str());
        cJSON_AddNumberToObject(item, "size_bytes", (double) rec.sizeBytes);
        cJSON_AddStringToObject(item, "sha256", rec.sha256Hex.c_str());
        cJSON_AddNumberToObject(item, "state", rec.state);
        cJSON_AddStringToObject(item, "source", rec.source.c_str());
        cJSON_AddNumberToObject(item, "mtime_sec", (double) rec.mtimeSec);
        cJSON_AddItemToArray(records, item);
    }
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (text == NULL)
    {
        return ERR_MODEL_IO;
    }
    const size_t len = strlen(text);
    if (len > kMaxFileBytes)
    {
        cJSON_free(text);
        return ERR_MODEL_FORMAT;
    }

    const std::string tmpPath = m_path + ".tmp";
    /* 先写临时文件再 rename：断电时磁盘上要么是旧注册表，要么是完整的新注册表 */
    const int fd = open(tmpPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
    {
        cJSON_free(text);
        return ERR_MODEL_IO;
    }
    const bool wrote = writeAll(fd, text, len) == (ssize_t) len;
    cJSON_free(text);
    const bool synced = (fsync(fd) == 0);
    close(fd);
    if (!wrote || !synced)
    {
        unlink(tmpPath.c_str());
        return ERR_MODEL_IO;
    }
    if (rename(tmpPath.c_str(), m_path.c_str()) != 0)
    {
        unlink(tmpPath.c_str());
        return ERR_MODEL_IO;
    }
    return fsyncDirOf(m_path);
}

bool CModelRegistry::find(const char *modelId, ModelRecord_S *out) const
{
    if (modelId == NULL)
    {
        return false;
    }
    for (size_t i = 0; i < m_records.size(); ++i)
    {
        if (m_records[i].modelId == modelId)
        {
            if (out != NULL)
            {
                *out = m_records[i];
            }
            return true;
        }
    }
    return false;
}

int CModelRegistry::upsert(const ModelRecord_S &record)
{
    for (size_t i = 0; i < m_records.size(); ++i)
    {
        if (m_records[i].modelId == record.modelId)
        {
            m_records[i] = record;
            return OK;
        }
    }
    m_records.push_back(record);
    return OK;
}

int CModelRegistry::erase(const char *modelId)
{
    if (modelId == NULL)
    {
        return ERR_PARAM;
    }
    for (std::vector<ModelRecord_S>::iterator it = m_records.begin(); it != m_records.end(); ++it)
    {
        if (it->modelId == modelId)
        {
            m_records.erase(it);
            return OK;
        }
    }
    return ERR_NOT_EXIST;
}

bool CModelRegistry::recoveryNeeded() const
{
    return m_recoveryNeeded;
}

size_t CModelRegistry::count() const
{
    return m_records.size();
}

const char *CModelRegistry::path() const
{
    return m_path.c_str();
}
}
#endif /* CAP_ALGO_MODEL */
