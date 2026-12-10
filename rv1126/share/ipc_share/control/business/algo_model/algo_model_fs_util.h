/**
 * @FilePath     : algo_model_fs_util.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-08 15:10:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-08 15:10:00
 * @Description  : algo_model 模块内部的写满、整份读入、目录 fsync 小工具
 *
 * 注册表、算法安装状态、安装事务三个持久化实现原来各带一份 writeAll /
 * readFile / fsyncDirOf，签名还不一致（ssize_t 与 int，bool 与 int）。
 * 收口到这里，保持模块自包含，不往模块外扩散。
 */
#pragma once

#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>

#include "IpcRet.h"

namespace AlgoModel_NS
{
namespace detail
{
/**
 * @brief   : 把缓冲区完整写到 fd
 * @param    {int} fd：已打开的写文件描述符
 * @param    {const char *} data：待写数据
 * @param    {size_t} len：字节数
 * @return   {int} OK：全部写完；ERR_MODEL_IO：写失败
 * @note    : 被信号打断（EINTR）时重试；部分写入也返回失败，不留半截文件给调用方判断。
 */
inline int writeAll(int fd, const char *data, size_t len)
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

/**
 * @brief   : fsync 文件所在目录
 * @param    {const std::string &} filePath：文件名，取其父目录
 * @return   {int} OK：已落盘；ERR_MODEL_IO：目录打不开或 fsync 失败
 * @note    : 只 fsync 文件不够：断电后目录项可能还没落盘，rename 结果会丢。
 */
inline int fsyncDirOf(const std::string &filePath)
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

/**
 * @brief   : 整份读入文件
 * @param    {const std::string &} path：文件路径
 * @param    {std::string *} out：输出，成功后是完整内容
 * @param    {size_t} maxBytes：允许的最大字节数，0 表示不限
 * @return   {int} 0：成功；-1：文件不存在；ERR_MODEL_IO：读失败；ERR_MODEL_FORMAT：超过 maxBytes
 * @note    : “文件不存在”单独用 -1 表示，调用方据此决定是按空数据继续还是报错。
 */
inline int readFile(const std::string &path, std::string *out, size_t maxBytes)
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
        if (maxBytes > 0 && out->size() + (size_t) n > maxBytes)
        {
            close(fd);
            return ERR_MODEL_FORMAT;
        }
        out->append(buf, (size_t) n);
    }
    close(fd);
    return 0;
}

/**
 * @brief   : 取文件修改时间（秒）
 * @param    {const std::string &} path：文件路径
 * @return   {unsigned long long} 修改时间；取不到返回 0
 * @note    : 0 同时表示“未知”，和 ModelRecord_S::mtimeSec 的约定一致；
 *            注册表扫描据此判断文件是否被别人换过。
 */
inline unsigned long long fileMtime(const std::string &path)
{
    struct stat st;
    return (stat(path.c_str(), &st) == 0) ? (unsigned long long) st.st_mtime : 0;
}
}
}
