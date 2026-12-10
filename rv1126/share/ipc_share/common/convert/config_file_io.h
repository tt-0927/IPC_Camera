#pragma once

#include "cJSON.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace ConfigFile_NS
{
using JsonPtr = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

inline JsonPtr read_json(const std::string &path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open())
        return JsonPtr(nullptr, cJSON_Delete);
    const std::streamoff length = file.tellg();
    if (length <= 0)
        return JsonPtr(nullptr, cJSON_Delete);
    std::string text(static_cast<std::size_t>(length), '\0');
    file.seekg(0, std::ios::beg);
    /* 必须读满文件，避免I/O中途失败后把读到的JSON前缀当成完整配置。 */
    if (!file.read(&text[0], length) || text.find('\0') != std::string::npos)
        return JsonPtr(nullptr, cJSON_Delete);
    /* 必须解析完整文件，拒绝合法JSON后夹带的截断数据或第二个对象。 */
    return JsonPtr(cJSON_ParseWithOpts(text.c_str(), nullptr, true), cJSON_Delete);
}

inline int write_atomic(const std::string &path, const std::string &text)
{
    if (path.empty() || text.empty())
        return -1;
    const std::size_t slash = path.rfind('/');
    const std::string dir = slash == std::string::npos ? "." : (slash == 0 ? "/" : path.substr(0, slash));
    const int dirFd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dirFd < 0)
        return -1;

    /* 独立临时文件避免并发写入共用 .tmp，写完并同步后才替换原文件。 */
    std::string temporary = path + ".tmp.XXXXXX";
    const int fd = ::mkstemp(&temporary[0]);
    if (fd < 0)
    {
        ::close(dirFd);
        return -1;
    }
    bool ok = ::fcntl(fd, F_SETFD, FD_CLOEXEC) == 0;
    struct stat oldStat;
    if (::stat(path.c_str(), &oldStat) == 0)
        ok = ok && ::fchmod(fd, oldStat.st_mode & 0777) == 0;
    else if (errno != ENOENT)
        ok = false;

    std::size_t offset = 0;
    while (ok && offset < text.size())
    {
        const ssize_t written = ::write(fd, text.data() + offset, text.size() - offset);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            ok = false;
        else
            offset += static_cast<std::size_t>(written);
    }
    if (ok && ::fsync(fd) != 0)
        ok = false;
    if (::close(fd) != 0)
        ok = false;
    if (ok && ::rename(temporary.c_str(), path.c_str()) != 0)
        ok = false;
    /* rename后同步失败也必须报告；需要回滚运行配置的调用方应恢复旧文件。 */
    if (ok && ::fsync(dirFd) != 0)
        ok = false;
    if (::close(dirFd) != 0)
        ok = false;
    ::unlink(temporary.c_str());
    return ok ? 0 : -1;
}
}
