/**
 * @FilePath     : model_installer.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型安装与删除（断电可恢复的事务）
 */

#include "model_installer.h"

#if CAP_ALGO_MODEL

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cJSON.h"
#include "IpcRet.h"
#include "sha256.h"

namespace
{
const int kTxnFormatVersion = 1;

/* 逐级创建目录，安装路径的父目录可能不存在（例如 /opt/cam/model 被清掉） */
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

std::string parentOf(const std::string &filePath)
{
    const size_t slash = filePath.find_last_of('/');
    return (slash == std::string::npos) ? std::string(".") : filePath.substr(0, slash);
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

int writeAll(int fd, const char *data, size_t len)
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
            return ERR_MODEL_IO;
        }
        done += (size_t) n;
    }
    return OK;
}

bool readFile(const std::string &path, std::string *out)
{
    const int fd = open(path.c_str(), O_RDONLY);
    if (fd < 0)
    {
        return false;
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
            return false;
        }
        if (n == 0)
        {
            break;
        }
        out->append(buf, (size_t) n);
    }
    close(fd);
    return true;
}

unsigned long long fileMtime(const std::string &path)
{
    struct stat st;
    return (stat(path.c_str(), &st) == 0) ? (unsigned long long) st.st_mtime : 0;
}
}

namespace AlgoModel
{
CModelInstaller::CModelInstaller(CModelRegistry &registry) : m_registry(registry)
{
}

int CModelInstaller::copySynced(const std::string &src, const std::string &dst, unsigned long long expectedSize) const
{
    const int in = open(src.c_str(), O_RDONLY);
    if (in < 0)
    {
        return ERR_MODEL_IO;
    }
    const int out = open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out < 0)
    {
        close(in);
        return ERR_MODEL_IO;
    }
    char buf[64 * 1024];
    unsigned long long total = 0;
    int ret = OK;
    for (;;)
    {
        const ssize_t n = read(in, buf, sizeof(buf));
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            ret = ERR_MODEL_IO;
            break;
        }
        if (n == 0)
        {
            break;
        }
        total += (unsigned long long) n;
        /* 超过期望大小立即中止，不把多余字节写进去 */
        if (total > expectedSize)
        {
            ret = ERR_MODEL_VERIFY;
            break;
        }
        if (writeAll(out, buf, (size_t) n) != OK)
        {
            ret = ERR_MODEL_IO;
            break;
        }
    }
    close(in);
    if (ret == OK && fsync(out) != 0)
    {
        ret = ERR_MODEL_IO;
    }
    close(out);
    /* 内容不完整就删掉 .new 并返回，绝不拿它去换位 */
    if (ret != OK || total != expectedSize)
    {
        unlink(dst.c_str());
        return (ret != OK) ? ret : ERR_MODEL_VERIFY;
    }
    return fsyncDirOf(dst);
}

int CModelInstaller::writeTxn(const std::string &txnPath,
                              const std::string &modelId,
                              const std::string &installPath,
                              unsigned long long newSize,
                              const std::string &newSha256,
                              bool hadOld) const
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL)
    {
        return ERR_MODEL_IO;
    }
    cJSON_AddNumberToObject(root, "format_version", kTxnFormatVersion);
    cJSON_AddStringToObject(root, "model_id", modelId.c_str());
    cJSON_AddStringToObject(root, "install_path", installPath.c_str());
    cJSON_AddNumberToObject(root, "new_size", (double) newSize);
    cJSON_AddStringToObject(root, "new_sha256", newSha256.c_str());
    cJSON_AddBoolToObject(root, "had_old", hadOld);
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (text == NULL)
    {
        return ERR_MODEL_IO;
    }
    const int fd = open(txnPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
    {
        cJSON_free(text);
        return ERR_MODEL_IO;
    }
    const int ret = writeAll(fd, text, strlen(text));
    cJSON_free(text);
    if (ret == OK && fsync(fd) != 0)
    {
        close(fd);
        unlink(txnPath.c_str());
        return ERR_MODEL_IO;
    }
    close(fd);
    return fsyncDirOf(txnPath);
}

void CModelInstaller::rollback(const std::string &installPath) const
{
    const std::string bak = installPath + ".bak";
    const std::string created = installPath + ".new";
    struct stat st;
    if (stat(bak.c_str(), &st) == 0)
    {
        rename(bak.c_str(), installPath.c_str());
    }
    unlink(created.c_str());
    unlink((installPath + ".txn").c_str());
}

int CModelInstaller::install(const ModelInstallRequest_S &request)
{
    if (request.modelId.empty() || request.plainPath.empty() || request.installPath.empty() || request.expectedSizeBytes == 0 ||
        request.expectedSha256.size() != 64)
    {
        return ERR_PARAM;
    }
    struct stat st;
    if (stat(request.plainPath.c_str(), &st) != 0)
    {
        return ERR_MODEL_IO;
    }
    if ((unsigned long long) st.st_size != request.expectedSizeBytes)
    {
        /* 空文件、截断或超过期望大小都在这里拒绝 */
        return ERR_MODEL_VERIFY;
    }
    char digest[65] = { 0 };
    if (sha256_file_hex(request.plainPath.c_str(), digest) != 0)
    {
        return ERR_MODEL_IO;
    }
    if (request.expectedSha256 != digest)
    {
        return ERR_MODEL_VERIFY;
    }

    makeDirs(parentOf(request.installPath));
    const std::string newPath = request.installPath + ".new";
    const std::string bakPath = request.installPath + ".bak";
    const std::string txnPath = request.installPath + ".txn";

    int ret = copySynced(request.plainPath, newPath, request.expectedSizeBytes);
    if (ret != OK)
    {
        return ret;
    }
    const bool hadOld = (stat(request.installPath.c_str(), &st) == 0);
    /* 事务记录先落盘再换位：断电后 recoverFor 靠它和新旧记录判断该保留哪份文件 */
    ret = writeTxn(txnPath, request.modelId, request.installPath, request.expectedSizeBytes, request.expectedSha256, hadOld);
    if (ret != OK)
    {
        unlink(newPath.c_str());
        unlink(txnPath.c_str());
        return ret;
    }
    /* 旧文件改名保留，直到注册表保存成功；中途失败由 rollback 改回来 */
    if (hadOld && rename(request.installPath.c_str(), bakPath.c_str()) != 0)
    {
        rollback(request.installPath);
        return ERR_MODEL_IO;
    }
    if (rename(newPath.c_str(), request.installPath.c_str()) != 0)
    {
        rollback(request.installPath);
        return ERR_MODEL_IO;
    }
    if (fsyncDirOf(request.installPath) != OK)
    {
        rollback(request.installPath);
        return ERR_MODEL_IO;
    }

    ModelRecord_S record;
    record.modelId = request.modelId;
    record.sizeBytes = request.expectedSizeBytes;
    record.sha256Hex = request.expectedSha256;
    record.state = kInstallVerified;
    record.source = request.source.empty() ? "firmware" : request.source;
    record.mtimeSec = fileMtime(request.installPath);
    m_registry.upsert(record);
    ret = m_registry.save();
    if (ret != OK)
    {
        rollback(request.installPath);
        return ret;
    }

    unlink(bakPath.c_str());
    unlink(txnPath.c_str());
    return fsyncDirOf(request.installPath);
}

int CModelInstaller::remove(const char *modelId, const char *installPath)
{
    if (modelId == NULL || installPath == NULL || installPath[0] == '\0')
    {
        return ERR_PARAM;
    }
    const std::string path(installPath);
    const std::string bakPath = path + ".bak";
    struct stat st;
    const bool hadFile = (stat(path.c_str(), &st) == 0);
    if (hadFile && rename(path.c_str(), bakPath.c_str()) != 0)
    {
        return ERR_MODEL_IO;
    }
    m_registry.erase(modelId);
    const int ret = m_registry.save();
    if (ret != OK)
    {
        if (hadFile)
        {
            rename(bakPath.c_str(), path.c_str());
        }
        return ret;
    }
    if (hadFile)
    {
        unlink(bakPath.c_str());
    }
    return fsyncDirOf(path);
}

int CModelInstaller::recoverFor(const char *installPath)
{
    if (installPath == NULL || installPath[0] == '\0')
    {
        return ERR_PARAM;
    }
    const std::string path(installPath);
    const std::string txnPath = path + ".txn";
    const std::string bakPath = path + ".bak";
    const std::string newPath = path + ".new";
    struct stat txnSt;
    if (stat(txnPath.c_str(), &txnSt) != 0)
    {
        if (errno != ENOENT)
        {
            return ERR_MODEL_IO;
        }
        /* 没有事务记录：只可能是写完 .new 就断电，清掉它 */
        unlink(newPath.c_str());
        return OK;
    }
    std::string text;
    if (!readFile(txnPath, &text))
    {
        return ERR_MODEL_IO;
    }
    cJSON *root = cJSON_Parse(text.c_str());
    if (root == NULL)
    {
        /* 事务记录损坏：保留旧文件，清掉新文件 */
        unlink(newPath.c_str());
        unlink(txnPath.c_str());
        return ERR_MODEL_FORMAT;
    }
    const cJSON *modelId = cJSON_GetObjectItemCaseSensitive(root, "model_id");
    const cJSON *newSize = cJSON_GetObjectItemCaseSensitive(root, "new_size");
    const cJSON *newSha = cJSON_GetObjectItemCaseSensitive(root, "new_sha256");
    const bool valid = cJSON_IsString(modelId) && modelId->valuestring != NULL && cJSON_IsNumber(newSize) && cJSON_IsString(newSha) &&
                       newSha->valuestring != NULL;

    bool installIsNew = false;
    struct stat st;
    if (valid && stat(path.c_str(), &st) == 0 && (unsigned long long) st.st_size == (unsigned long long) newSize->valuedouble)
    {
        ModelRecord_S rec;
        if (m_registry.find(modelId->valuestring, &rec) && rec.sha256Hex == newSha->valuestring &&
            rec.sizeBytes == (unsigned long long) newSize->valuedouble)
        {
            installIsNew = true; /* 注册表已经是新记录，事务只差清理 */
        }
    }
    cJSON_Delete(root);

    if (installIsNew)
    {
        unlink(bakPath.c_str());
        unlink(txnPath.c_str());
        return OK;
    }
    /* 未完成：恢复旧文件，身份无法确认的新文件不保留 */
    if (stat(bakPath.c_str(), &st) == 0)
    {
        rename(bakPath.c_str(), path.c_str());
    }
    else
    {
        /* 没有旧文件备份时，只有与注册表旧记录一致的文件才是安装前就存在的 */
        ModelRecord_S oldRec;
        bool keepOld = false;
        if (valid && m_registry.find(modelId->valuestring, &oldRec) &&
            stat(path.c_str(), &st) == 0 &&
            (unsigned long long)st.st_size == oldRec.sizeBytes)
        {
            keepOld = true;
        }
        if (!keepOld)
        {
            unlink(path.c_str());
        }
    }
    unlink(newPath.c_str());
    unlink(txnPath.c_str());
    return fsyncDirOf(path);
}
}
#endif /* CAP_ALGO_MODEL */
