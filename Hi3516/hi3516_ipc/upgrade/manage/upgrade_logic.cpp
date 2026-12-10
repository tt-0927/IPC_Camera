/**
 * @FilePath     : upgrade_logic.cpp
 * @Author       : yanzeh yanzeh@kfb.cn
 * @Date         : 2023-08-26 11:22:17
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-21 10:43:49
 * @Description  : 升级逻辑模块（流式校验、解压与上传临时目录清理）
 */

#include "upgrade_logic.h"

#include <ctype.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <unistd.h>
#include <errno.h>
#include <mutex>
#include <mntent.h>
#include <set>
#include <vector>
#include <utility>
#include "package_manifest_reader.h"

#include "upgrade_define.h"
#include "data_manage.h"
#include "dlog.h"
#include "md5lib.h"
#include "manifest_manage.h"
#include "path_define.h"

namespace
{
/** @brief 保存第一个错误，后续恢复失败只另记日志。
 * @param error 一次升级共享的错误输出，已非空时不覆盖。
 * @param path 失败文件或操作。
 * @param code 系统错误或格式错误码。
 * @return ERR_SYSTEM_UPGRADE。 */
IpcRet_E upgrade_failure(UpgradeError_S &error, const std::string &path, int code);
}

static IpcRet_E remove_upload_entry(const char *pchPath, int *pnRemovedCount);

/**
 * @brief   : 清理指定目录中的全部目录项
 * @param    {const char*} pchDirectory：待清理目录路径
 * @param    {int*} pnRemovedCount：已删除目录项数量
 * @return   {IpcRet_E} OK：成功，其他：清理失败
 */
static IpcRet_E remove_upload_directory_contents(const char *pchDirectory, int *pnRemovedCount)
{
    if (NULL == pchDirectory || NULL == pnRemovedCount)
    {
        dlog_error("清理上传目录时传入参数为空");
        return ERR_PARAM_NULL;
    }

    /* 目录句柄保证遍历期间目录状态有效，关闭失败也要纳入清理结果。 */
    DIR *pDir = opendir(pchDirectory);
    if (NULL == pDir)
    {
        dlog_error("打开上传目录失败[%s] errno[%d]", pchDirectory, errno);
        return ERR_OPEN;
    }

    /* 记录目录遍历和子项删除过程中出现的最严重错误。 */
    IpcRet_E enRetCode = OK;
    /* 当前目录项描述，由 readdir 返回且只在本轮循环内使用。 */
    struct dirent *pstEntry = NULL;
    while (true)
    {
        /* readdir 返回 NULL 既可能是目录结束，也可能是读取目录失败，需要显式区分。 */
        errno = 0;
        pstEntry = readdir(pDir);
        if (NULL == pstEntry)
        {
            if (errno != 0)
            {
                dlog_error("读取上传目录失败[%s] errno[%d]", pchDirectory, errno);
                enRetCode = ERR_FILE_ERR;
            }
            break;
        }

        if (0 == strcmp(pstEntry->d_name, ".") || 0 == strcmp(pstEntry->d_name, ".."))
        {
            continue;
        }

        /* 使用固定大小缓冲区构造子项路径，避免路径拼接越界。 */
        char achChildPath[PATH_MAX] = { 0 };
        /* snprintf 返回未截断时的完整路径长度，用于识别截断结果。 */
        int nPathLength = snprintf(achChildPath, sizeof(achChildPath), "%s/%s", pchDirectory, pstEntry->d_name);
        if (nPathLength < 0 || nPathLength >= (int) sizeof(achChildPath))
        {
            dlog_error("上传目录项路径过长[%s/%s]", pchDirectory, pstEntry->d_name);
            enRetCode = ERR_FILE_ERR;
            continue;
        }

        /* 子项删除结果不能被目录遍历的后续成功项覆盖。 */
        IpcRet_E enChildRetCode = remove_upload_entry(achChildPath, pnRemovedCount);
        if (enChildRetCode != OK)
        {
            enRetCode = enChildRetCode;
        }
    }

    if (closedir(pDir) != 0)
    {
        dlog_error("关闭上传目录失败[%s] errno[%d]", pchDirectory, errno);
        enRetCode = ERR_FILE_ERR;
    }

    return enRetCode;
}

/**
 * @brief   : 递归删除上传目录中的单个目录项
 * @param    {const char*} pchPath：待删除的目录项路径
 * @param    {int*} pnRemovedCount：已删除目录项数量
 * @return   {IpcRet_E} OK：成功，其他：删除失败
 * @note    : 使用 lstat 判断目录项，禁止跟随软链接，避免清理范围越界。
 */
static IpcRet_E remove_upload_entry(const char *pchPath, int *pnRemovedCount)
{
    if (NULL == pchPath || NULL == pnRemovedCount)
    {
        dlog_error("清理上传目录时传入参数为空");
        return ERR_PARAM_NULL;
    }

    /* lstat 结果只用于判断目录项类型，避免因判断而跟随软链接。 */
    struct stat stFileInfo = {};
    if (lstat(pchPath, &stFileInfo) != 0)
    {
        if (ENOENT == errno)
        {
            return OK;
        }

        dlog_error("检查上传目录项失败[%s] errno[%d]", pchPath, errno);
        return ERR_FILE_ERR;
    }

    if (S_ISDIR(stFileInfo.st_mode))
    {
        /* 子目录即使存在部分删除失败，也继续尝试清理可删除项。 */
        IpcRet_E enRetCode = remove_upload_directory_contents(pchPath, pnRemovedCount);
        if (rmdir(pchPath) != 0 && ENOENT != errno)
        {
            dlog_error("删除上传子目录失败[%s] errno[%d]", pchPath, errno);
            enRetCode = ERR_FILE_ERR;
        }
        else
        {
            ++(*pnRemovedCount);
        }
        return enRetCode;
    }

    if (unlink(pchPath) != 0 && ENOENT != errno)
    {
        dlog_error("删除上传目录项失败[%s] errno[%d]", pchPath, errno);
        return ERR_FILE_ERR;
    }

    ++(*pnRemovedCount);
    return OK;
}

/**
 * @brief   : 清空运行时上传目录内容
 * @return   {IpcRet_E} OK：成功，其他：清理失败
 * @note    : 保留 `/tmp/upload` 根目录；固定路径且拒绝根目录软链接，避免误删目录外数据。
 */
static IpcRet_E cleanup_upload_directory()
{
    /* 根目录属性确认固定清理目标不是普通文件，且软链只指向预期位置。
       ! 上传目录与各升级入口的落盘路径一致（path_define.h 的 UPLOAD_PATH）；
       S81appinit 开机将其建为 /tmp/upload 的软链，实际文件在 /tmp/upload */
    struct stat stUploadDir = {};
    if (lstat(UPLOAD_PATH, &stUploadDir) != 0)
    {
        if (ENOENT == errno)
        {
            dlog_info("升级上传目录不存在，跳过清理[%s]", UPLOAD_PATH);
            return OK;
        }

        dlog_error("检查升级上传目录失败[%s] errno[%d]", UPLOAD_PATH, errno);
        return ERR_FILE_ERR;
    }

    if (S_ISLNK(stUploadDir.st_mode))
    {
        /* S81appinit 每次开机把上传路径建为 /tmp/upload 的软链（兼容旧
           路径，实际文件落在 /tmp/upload），软链是合法形态——但只允许
           指向 /tmp 之下，防止上传目录被替换成指向别处的软链 */
        char achReal[PATH_MAX] = { 0 };
        if (realpath(UPLOAD_PATH, achReal) == NULL || 0 != strncmp(achReal, "/tmp/", strlen("/tmp/")))
        {
            dlog_error("上传目录软链指向 /tmp 之外，拒绝清理[%s]", UPLOAD_PATH);
            return ERR_FILE_ERR;
        }
        /* 合法软链：readdir/unlink 经软链作用于 /tmp 下的实际目录 */
    }
    else if (!S_ISDIR(stUploadDir.st_mode))
    {
        dlog_error("升级上传路径不是普通目录，拒绝清理[%s]", UPLOAD_PATH);
        return ERR_FILE_ERR;
    }

    /* 记录递归清理的最终结果和已处理目录项数量。 */
    IpcRet_E enRetCode = OK;
    int nRemovedCount = 0;
    enRetCode = remove_upload_directory_contents(UPLOAD_PATH, &nRemovedCount);

    if (enRetCode == OK)
    {
        dlog_info("升级上传目录清理完成[%s]，清理项目数[%d]", UPLOAD_PATH, nRemovedCount);
    }
    else
    {
        dlog_error("升级上传目录清理不完整[%s]，已清理项目数[%d]", UPLOAD_PATH, nRemovedCount);
    }

    return enRetCode;
}

/**
 * @brief   : 执行上传目录清理并记录调用上下文
 * @param    {const char*} pchReason：清理触发原因
 * @return   {void}
 */
static void cleanup_upload_directory_with_log(const char *pchReason)
{
    /* 清理结果只用于日志，不能覆盖已经完成的升级状态。 */
    IpcRet_E enRetCode = cleanup_upload_directory();
    if (enRetCode != OK)
    {
        dlog_error("上传目录清理失败，触发原因[%s] 返回码[%d]", (NULL == pchReason) ? "未知" : pchReason, enRetCode);
    }
}

void upgrade_logic_cleanup_upload_leftover(void)
{
    /* 进程启动时清除上次升级中断残留的升级包；
       开机时刻网页/云端服务尚未就绪，不存在并发上传，清理安全 */
    cleanup_upload_directory_with_log("进程启动清理升级遗留");
}

/**
 * @brief   : 解析包头 version 字段的适用型号
 * @param    {const char*} pchVersion：version 字段起始地址（48 字节）
 * @param    {int} nFieldSize：字段长度
 * @param    {std::string&} strStamp：适用型号（'|' 之前部分；空表示旧格式包未盖章）
 * @param    {std::string&} strDisplay：显示版本（'|' 之后部分）
 * @return   {void}
 * @note    : version[0] 是历史兼容保留字节（恒为 NUL，ONVIF 上传门
 *            依赖它终止 id 字符串），正文从 version[1] 起，解析时跳过前导 NUL
 */
static void parse_version_stamp(const char *pchVersion, int nFieldSize, std::string &strStamp, std::string &strDisplay)
{
    strStamp.clear();
    strDisplay.clear();

    if (NULL == pchVersion || nFieldSize <= 0)
    {
        return;
    }

    int nStart = 0;
    while (nStart < nFieldSize && '\0' == pchVersion[nStart])
    {
        nStart++;
    }

    std::string strAll;
    for (int i = nStart; i < nFieldSize && '\0' != pchVersion[i]; i++)
    {
        strAll.push_back(pchVersion[i]);
    }

    size_t nPos = strAll.find('|');
    if (std::string::npos == nPos)
    {
        /* 无 '|'：旧格式包的裸版本号，视为未标注适用型号 */
        strDisplay = strAll;
        return;
    }

    strStamp = strAll.substr(0, nPos);
    strDisplay = strAll.substr(nPos + 1);
}

/**
 * @brief   : 读取一个完整的升级包头
 * @param    {int} nFd：升级包文件描述符
 * @param    {Upgrade_Package_t*} pstInfo：升级包头输出
 * @param    {bool*} pbEndOfFile：是否在读取包头前到达文件尾
 * @param    {UpgradeError_S&} error：读取失败或包头不完整时输出首个错误
 * @return   {IpcRet_E} OK：读取成功或正常文件尾，其他：读取失败
 */
static IpcRet_E read_package_header(int nFd, Upgrade_Package_t *pstInfo, bool *pbEndOfFile, UpgradeError_S &error)
{
    if (NULL == pstInfo || NULL == pbEndOfFile)
    {
        dlog_error("读取升级包头时传入参数为空");
        return ERR_PARAM_NULL;
    }

    *pbEndOfFile = false;
    /* 已读取的包头字节数，支持一次 read 未读满固定包头。 */
    size_t nReadTotal = 0;
    while (nReadTotal < sizeof(Upgrade_Package_t))
    {
        /* 本次 read 实际读取的字节数。 */
        ssize_t nReadSize = read(nFd, reinterpret_cast<char *>(pstInfo) + nReadTotal, sizeof(Upgrade_Package_t) - nReadTotal);
        if (nReadSize < 0)
        {
            if (EINTR == errno)
            {
                continue;
            }

            return upgrade_failure(error, "读取升级包头", errno);
        }

        if (0 == nReadSize)
        {
            if (0 == nReadTotal)
            {
                *pbEndOfFile = true;
                return OK;
            }

            dlog_error("升级包头不完整，实际读取[%zu] 期望[%zu]", nReadTotal, sizeof(Upgrade_Package_t));
            return upgrade_failure(error, "升级包头不完整", EINVAL);
        }

        nReadTotal += (size_t) nReadSize;
    }

    return OK;
}

/**
 * @brief   : 检测升级文件路径是否存在
 * @param    {char*} pchPath：文件路径
 * @return   {IpcRet_E} OK 成功，其他失败
 */
static IpcRet_E check_path_exsit(char *pchPath)
{
    if (NULL == pchPath)
    {
        dlog_error("传入参数为空");
        return ERR_PARAM_NULL;
    }

    if (0 != access(pchPath, F_OK))
    {
        dlog_error("升级文件路径不存在 [%s]", pchPath);
        return ERR_NOT_EXIST;
    }

    return OK;
}

namespace
{
/* 仅这两项按用户网络配置恢复，数组顺序与 NetworkBackup_S::created 一致。 */
const char *const kNetworkFiles[] = { "etc/resolv.conf", "etc/init.d/S80network" };
/* 预检只保留适用子包的偏移和长度，最多 32 份，不把全部清单长期驻留内存。 */
const size_t kPackageMax = 32;

/** @brief 本次安装拥有的网络备份；不能用它接管上次遗留的 .bak。 */
struct NetworkBackup_S
{
    /* 本次已生成且尚未删除的备份；同步失败时也保留此标志，供统一恢复路径判断。 */
    bool created[2];
    /** @brief 初始没有本次备份，失败收尾不能误动历史备份。
     * @return {void} */
    NetworkBackup_S()
    {
        created[0] = created[1] = false;
    }
};

/** @brief 已通过预检的适用子包范围，后续始终从同一打开文件读取。 */
struct InstallPart_S
{
    /* tar 数据区相对整个上传文件开头的字节偏移，不含包头。 */
    off_t offset;
    /* tar 数据区字节数，预检保证大于零且未超出上传文件末尾。 */
    int64_t length;
};

IpcRet_E upgrade_failure(UpgradeError_S &error, const std::string &path, int code)
{
    if (error.path.empty())
    {
        error.path = path;
        error.code = code;
    }
    dlog_error("升级失败：文件或操作[%s]，错误码[%d]，文件可能已更新", path.c_str(), code);
    return ERR_SYSTEM_UPGRADE;
}

/** @brief 安装根与固定相对路径拼接。
 * @param root 安装根。
 * @param path 固定相对路径。
 * @return 文件路径。 */
std::string root_path(const std::string &root, const std::string &path)
{
    return root + (root.empty() || root[root.size() - 1] != '/' ? "/" : "") + path;
}

/** @brief 复制并同步普通配置文件，不沿目标软链写入。
 * @param from 原配置或备份路径。
 * @param to 备份或恢复路径。
 * @param exclusive 新建备份时禁止覆盖旧备份。
 * @return 0 成功，否则系统错误码。 */
int copy_network_file(const std::string &from, const std::string &to, bool exclusive)
{
    /* memory: 源、目标 fd 都由本函数关闭；不跟随文件本身的软链，FIFO 也不能阻塞复制。 */
    int source = open(from.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (source < 0)
    {
        return errno;
    }
    struct stat st = {};
    /* 保留最先发生的复制或同步错误，后续 close 不能把失败变成成功。 */
    int code = 0;
    if (fstat(source, &st) != 0)
    {
        code = errno;
    }
    else if (!S_ISREG(st.st_mode) || st.st_size > 1024 * 1024)
    {
        code = EINVAL;
    }
    /* 源文件类型和 1 MiB 上限确认后才打开目标，避免坏输入先截断原配置。 */
    int dest = -1;
    if (code == 0)
    {
        /* 备份用 O_EXCL 拒绝覆盖现有 .bak；恢复才允许截断目标，唯一备份仍保留到同步成功。 */
        dest = open(to.c_str(),
                    O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | (exclusive ? O_EXCL : O_TRUNC),
                    st.st_mode & 0777);
        if (dest < 0)
        {
            code = errno;
        }
    }
    /* perf: 固定 16 KiB 复制缓冲；total 还限制读取中途增长的配置，不能只信初始文件大小。 */
    char buffer[READ_BUF_SIZE];
    size_t total = 0;
    while (code == 0)
    {
        ssize_t n = read(source, buffer, sizeof(buffer));
        if (n < 0 && errno == EINTR)
        {
            continue;
        }
        if (n < 0)
        {
            code = errno;
            break;
        }
        if (n == 0)
        {
            break;
        }
        total += static_cast<size_t>(n);
        if (total > 1024 * 1024)
        {
            code = EOVERFLOW;
            break;
        }
        /* 本块可能短写；送完它后才能读取下一块，EINTR 则重试尚未完成的部分。 */
        size_t written = 0;
        while (written < static_cast<size_t>(n))
        {
            ssize_t result = write(dest, buffer + written, static_cast<size_t>(n) - written);
            if (result < 0 && errno == EINTR)
            {
                continue;
            }
            if (result <= 0)
            {
                code = result == 0 ? EIO : errno;
                break;
            }
            written += static_cast<size_t>(result);
        }
    }
    close(source);
    if (dest >= 0)
    {
        /* 先恢复权限位再同步数据；目录项是否落盘由调用者随后同步父目录保证。 */
        if (code == 0 && fchmod(dest, st.st_mode & 0777) != 0)
        {
            code = errno;
        }
        if (code == 0 && fsync(dest) != 0)
        {
            code = errno;
        }
        if (close(dest) != 0 && code == 0)
        {
            code = errno;
        }
        /* 仅删除本次创建但未完成的备份；恢复失败不能删除作为输入的原备份。 */
        if (code != 0 && exclusive)
        {
            unlink(to.c_str());
        }
    }
    return code;
}

/** @brief 让配置文件或备份的目录项先落盘，再进入覆盖或删除。
 * @param path 已写好的文件路径。
 * @return 0 成功，否则系统错误码。 */
int sync_parent_directory(const std::string &path)
{
    /* 文件 fsync 只保证文件自身，新增、替换或删除名字还需同步它所在的目录。 */
    int fd = open(path.substr(0, path.rfind('/')).c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
    {
        return errno;
    }
    int code = fsync(fd) == 0 ? 0 : errno;
    close(fd);
    return code;
}

/** @brief 一次升级只备份一次，旧备份未恢复时拒绝新安装。
 * @param root 安装根。
 * @param backup 记录本次已完成的备份。
 * @param error 错误输出。
 * @return OK 或失败。 */
IpcRet_E network_config_backup(const std::string &root, NetworkBackup_S &backup, UpgradeError_S &error)
{
    /* 先检查两个历史备份都不存在，再建立任何本次备份；遗留备份可能是恢复失败后的唯一原件。 */
    for (size_t i = 0; i < 2; ++i)
    {
        std::string path = root_path(root, std::string(kNetworkFiles[i]) + ".bak");
        struct stat st = {};
        if (lstat(path.c_str(), &st) == 0)
        {
            return upgrade_failure(error, path, EEXIST);
        }
        if (errno != ENOENT)
        {
            return upgrade_failure(error, path, errno);
        }
    }
    for (size_t i = 0; i < 2; ++i)
    {
        std::string path = root_path(root, kNetworkFiles[i]);
        int code = copy_network_file(path, path + ".bak", true);
        if (code != 0)
        {
            return upgrade_failure(error, path + ".bak", code);
        }
        /* 文件已复制成功就标记归本次所有；紧接着目录同步失败时也必须走统一恢复。 */
        backup.created[i] = true;
        /* 备份数据和它的目录项都落盘后，外层才可以开始 tar 覆盖原配置。 */
        code = sync_parent_directory(path);
        if (code != 0)
        {
            return upgrade_failure(error, path + ".bak", code);
        }
    }
    return OK;
}

/** @brief 未被包改变的配置无需重写，兼容 DNS 被 chattr +i 锁定的设备。
 * @param first 备份文件。
 * @param second 当前配置。
 * @return 两个普通文件内容和权限一致时 true。 */
bool same_network_file(const std::string &first, const std::string &second)
{
    /* memory: 两个只读 fd 由本函数关闭；只比较普通文件内容与权限，不修改 immutable 等属性。 */
    int a = open(first.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    int b = open(second.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    struct stat sa = {}, sb = {};
    bool same = a >= 0 && b >= 0 && fstat(a, &sa) == 0 && fstat(b, &sb) == 0 && S_ISREG(sa.st_mode) && S_ISREG(sb.st_mode) &&
                sa.st_size == sb.st_size && sa.st_size <= 1024 * 1024 && (sa.st_mode & 0777) == (sb.st_mode & 0777);
    /* 按相同偏移比较，内存固定为两个 16 KiB 缓冲，不把整份配置加载进来。 */
    unsigned char left[READ_BUF_SIZE], right[READ_BUF_SIZE];
    off_t offset = 0;
    while (same && offset < sa.st_size)
    {
        size_t count = static_cast<size_t>(sa.st_size - offset > READ_BUF_SIZE ? READ_BUF_SIZE : sa.st_size - offset);
        ssize_t n = pread(a, left, count, offset);
        if (n < 0 && errno == EINTR)
        {
            continue;
        }
        if (n <= 0)
        {
            same = false;
            break;
        }
        /* 第二个文件也可能短读，先补足本次比较长度，再调用 memcmp。 */
        size_t used = 0;
        while (used < static_cast<size_t>(n))
        {
            ssize_t m = pread(b, right + used, static_cast<size_t>(n) - used, offset + used);
            if (m < 0 && errno == EINTR)
            {
                continue;
            }
            if (m <= 0)
            {
                same = false;
                break;
            }
            used += static_cast<size_t>(m);
        }
        if (same)
        {
            same = memcmp(left, right, static_cast<size_t>(n)) == 0;
        }
        offset += n;
    }
    if (a >= 0)
    {
        close(a);
    }
    if (b >= 0)
    {
        close(b);
    }
    return same;
}

/** @brief 相同配置也先同步文件数据，再允许删除备份，不要求写打开。
 * @param path 已确认内容相同的配置。
 * @return 0 成功，否则系统错误码。 */
int sync_network_file(const std::string &path)
{
    /* 即使内容相同，也可能刚被 tar 重写；只读打开后 fsync，不需要解除 DNS 的写保护。 */
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
    {
        return errno;
    }
    int code = fsync(fd) == 0 ? 0 : errno;
    close(fd);
    return code;
}

/** @brief 尝试恢复本次所有备份，恢复失败保留原备份。
 * @param root 安装根。
 * @param backup 本次备份标记。
 * @param error 最先失败对象。
 * @return 任一恢复失败即失败。 */
IpcRet_E network_config_restore(const std::string &root, NetworkBackup_S &backup, UpgradeError_S &error)
{
    /* 一个文件恢复失败也继续尝试另一个，不能因首个错误而放弃其余网络配置。 */
    IpcRet_E result = OK;
    for (size_t i = 0; i < 2; ++i)
    {
        /* 只处理本次已建立的备份，不能删除或覆盖进入本次升级前就存在的 .bak。 */
        if (!backup.created[i])
        {
            continue;
        }
        std::string path = root_path(root, kNetworkFiles[i]);
        /* 内容与权限未变时只读同步，兼容锁定 DNS；变了才从备份复制，失败保留备份。 */
        int code = same_network_file(path + ".bak", path) ? sync_network_file(path) : copy_network_file(path + ".bak", path, false);
        /* 先确认恢复后的文件数据与名字已落盘，再删除备份，避免断电时两份原配置都丢失。 */
        if (code == 0)
        {
            code = sync_parent_directory(path);
        }
        if (code == 0)
        {
            if (unlink((path + ".bak").c_str()) != 0)
            {
                code = errno;
            }
            else
            {
                /* unlink 已成功就立即更新所有权标志，后续目录同步失败也不能再说备份仍在。 */
                backup.created[i] = false;
            }
        }
        if (code == 0)
        {
            code = sync_parent_directory(path);
        }
        /* 目录同步失败仍是升级失败；日志按备份是否已删除分别说明，不能暗示已经回滚。 */
        if (code != 0)
        {
            result = upgrade_failure(error, path, code);
            if (backup.created[i])
            {
                dlog_error("网络配置恢复失败，保留原备份[%s.bak]，本次升级未完成", path.c_str());
            }
            else
            {
                dlog_error("原配置已恢复，删除备份后的目录同步失败[%s]，备份文件已移除，本次升级未完成", path.c_str());
            }
        }
        else
        {
            backup.created[i] = false;
        }
    }
    return result;
}

/** @brief 检查同一已打开的升级文件是否在预检后被修改。
 * @param fd 源文件。
 * @param initial 预检时属性。
 * @return 未变化时 true。 */
bool unchanged_source(int fd, const struct stat &initial)
{
    /* 比较同一 fd 的设备号、inode、大小及纳秒级修改时间；安装前后发现可观察变化就停止。 */
    struct stat now = {};
    return fstat(fd, &now) == 0 && now.st_dev == initial.st_dev && now.st_ino == initial.st_ino && now.st_size == initial.st_size &&
           now.st_mtim.tv_sec == initial.st_mtim.tv_sec && now.st_mtim.tv_nsec == initial.st_mtim.tv_nsec &&
           now.st_ctim.tv_sec == initial.st_ctim.tv_sec && now.st_ctim.tv_nsec == initial.st_ctim.tv_nsec;
}
} // namespace

/**
 * @brief   : 流式计算 MD5，不产生中间文件
 * @param    {int} fd：文件描述符，当前位置应为数据区起始
 * @param    {int64_t} len：待校验数据的字节数
 * @param    {const char*} expected_md5：期望的 MD5 十六进制字符串（33 字节含 \0）
 * @param    {UpgradeError_S&} error：读取或摘要不匹配时输出首个错误
 * @return   {IpcRet_E} OK：校验通过；ERR_SYSTEM_UPGRADE：读取失败或 MD5 不匹配
 * @note    : 成功后 fd 位于数据区末尾；清单读取和安装另用 pread，不依赖此偏移
 */
static IpcRet_E verify_md5_stream(int fd, int64_t len, const char *expected_md5, UpgradeError_S &error)
{
    /* 只读取包头声明的数据长度，不把下一子包并入本次 MD5；缓冲固定为 16 KiB。 */
    unsigned char buffer[READ_BUF_SIZE];
    /* 尚待校验的本子包字节数；文件提前结束属于读取失败，不能按正常 EOF 通过。 */
    int64_t remain = len;
    ssize_t nRead = 0;

    MD5_CTX ctx;
    unsigned char digest[16];
    char pcMd5[33] = { 0 };

    MD5Init1(&ctx);

    while (remain > 0)
    {
        size_t to_read = (remain > READ_BUF_SIZE) ? READ_BUF_SIZE : remain;
        nRead = read(fd, buffer, to_read);
        if (nRead < 0 && errno == EINTR)
        {
            continue;
        }
        if (nRead <= 0)
        {
            return upgrade_failure(error, "读取升级包MD5数据", nRead == 0 ? EIO : errno);
        }
        MD5Update1(&ctx, buffer, nRead);
        remain -= nRead;
    }

    MD5Final1(digest, &ctx);

    for (int i = 0; i < 16; i++)
    {
        snprintf(&pcMd5[i * 2], 3, "%02x", digest[i]);
    }

    if (strcmp(pcMd5, expected_md5) != 0)
    {
        dlog_error("MD5 校验失败: 计算值[%s] != 期望值[%s]", pcMd5, expected_md5);
        return upgrade_failure(error, "升级包MD5", EBADMSG);
    }

    dlog_info("MD5 校验通过");
    return OK;
}

namespace
{
/** @brief 在写入设备前完成整个文件的结构、MD5、清单和网页冲突检查。
 * @param fd 已打开的升级文件。
 * @param fileSize 打开上传文件时取得的字节数。
 * @param root 安装根，读取成员列表时检查现有路径别名。
 * @param plan 最多 32 个适用子包。
 * @param full 完整网页清单，最多一份。
 * @param prune all 包声明的废弃路径，最多一份，局部包携带即失败。
 * @param error 失败对象。
 * @param tarExecutable tar 程序。
 * @return OK 或预检失败。 */
IpcRet_E preflight_packages(int fd,
                            off_t fileSize,
                            const std::string &root,
                            std::vector<InstallPart_S> &plan,
                            ManifestPackage_S &full,
                            std::vector<std::string> &prune,
                            UpgradeError_S &error,
                            const char *tarExecutable)
{
    /* 适用子包中含网页成员的数量，包含无清单旧包，用来识别整次网页覆盖冲突。 */
    size_t webParts = 0;
    while (true)
    {
        Upgrade_Package_t header = {};
        /* 只有尚未读到任何包头字节的 EOF 才正常；半个包头必须在安装前失败。 */
        bool end = false;
        if (read_package_header(fd, &header, &end, error) != OK)
        {
            return ERR_SYSTEM_UPGRADE;
        }
        if (end)
        {
            break;
        }
        /* 包头刚读完的位置就是 tar 起点；用减法检查剩余长度，避免长度相加溢出。 */
        off_t offset = lseek(fd, 0, SEEK_CUR);
        if (offset < 0 || offset > fileSize || header.len <= 0 || header.len > fileSize - offset)
        {
            return upgrade_failure(error, "子包数量或长度", EOVERFLOW);
        }
        /* 先确认固定摘要字段格式，再比较内容；即使不适用子包也不能有越界结构。 */
        if (header.md5[32] != '\0')
        {
            return upgrade_failure(error, "MD5字段", EINVAL);
        }
        for (size_t i = 0; i < 32; ++i)
        {
            if (!isxdigit(static_cast<unsigned char>(header.md5[i])))
            {
                return upgrade_failure(error, "MD5字段", EINVAL);
            }
            header.md5[i] = static_cast<char>(tolower(static_cast<unsigned char>(header.md5[i])));
        }
        std::string stamp;
        std::string version;
        parse_version_stamp(header.version, sizeof(header.version), stamp, version);
        /* id 是固定 4 字节字段，用 memcmp；空型号或星号沿用旧包兼容，其余只选本机型号。 */
        if (memcmp(header.id, UPGRADE_ID, sizeof(header.id)) == 0 && (stamp.empty() || stamp == "*" || stamp == DEVICE_CODE))
        {
            if (stamp.empty())
            {
                dlog_warn("升级包未标注适用型号，按旧包安装，版本[%s]", version.c_str());
            }
            if (plan.size() >= kPackageMax)
            {
                return upgrade_failure(error, "适用子包数量超过32", EOVERFLOW);
            }
            if (verify_md5_stream(fd, header.len, header.md5, error) != OK)
            {
                return ERR_SYSTEM_UPGRADE;
            }
            /* memory: 每次只解析一份临时清单，非 full 的在本轮结束释放；安装时再从同一文件读取。 */
            ManifestPackage_S manifest;
            PackageArchiveInfo_S archive;
            if (package_read_manifest(fd, offset, header.len, manifest, archive, error, tarExecutable, root) != OK)
            {
                return ERR_SYSTEM_UPGRADE;
            }
            /* 废弃清理只允许随完整升级包下发：局部包携带 prune 属于越权删除，且整次只允许一份。 */
            if (!archive.prunePaths.empty())
            {
                if (manifest.scope != "all" || !prune.empty())
                {
                    return upgrade_failure(error, "废弃清理清单", EINVAL);
                }
                prune = archive.prunePaths;
            }
            if (archive.hasWeb)
            {
                ++webParts;
            }
            if (manifest.webFull)
            {
                if (full.present)
                {
                    return upgrade_failure(error, "多个完整网页子包", EINVAL);
                }
                /* 最多保留一份完整网页清单，供所有子包安装并恢复配置后计算删除范围。 */
                full = std::move(manifest);
            }
            InstallPart_S part;
            part.offset = offset;
            part.length = header.len;
            plan.push_back(part);
        }
        /* 无论是否适用都定位到下一包头；只有适用子包才做 MD5、清单检查并加入安装计划。 */
        if (lseek(fd, offset + static_cast<off_t>(header.len), SEEK_SET) < 0)
        {
            return upgrade_failure(error, "定位下一子包", errno);
        }
    }
    /* 全不适用必须失败，否则会误报升级完成并触发无意义重启。 */
    if (plan.empty())
    {
        return upgrade_failure(error, "没有适用于本机的子包", EINVAL);
    }
    /* 不能把多个网页版本的清单并集作为保留列表；完整网页必须是唯一网页覆盖子包。 */
    if (full.present && webParts != 1)
    {
        return upgrade_failure(error, "多个子包覆盖网页或完整网页缺失", EINVAL);
    }
    return OK;
}
/** @brief 同步安装根及其下的独立挂载，确保 /opt 等分区也完成写回。
 * @param root 安装根。
 * @param error 错误输出。
 * @return 任一文件系统同步失败即失败。 */
IpcRet_E sync_installation(const std::string &root, UpgradeError_S &error)
{
    char canonical[PATH_MAX];
    if (realpath(root.c_str(), canonical) == NULL)
    {
        return upgrade_failure(error, root, errno);
    }
    /* memory: 先同步安装根所在文件系统并关闭 fd，再处理根目录下的独立挂载。 */
    int rootFd = open(canonical, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (rootFd < 0)
    {
        return upgrade_failure(error, root, errno);
    }
    struct stat st = {};
    int code = fstat(rootFd, &st) != 0 ? errno : 0;
    if (code == 0 && syncfs(rootFd) != 0)
    {
        code = errno;
    }
    close(rootFd);
    if (code != 0)
    {
        return upgrade_failure(error, root, code);
    }
    /* 记录已同步的文件系统，最多 64 个；同一设备的多个挂载不重复 syncfs。 */
    std::set<dev_t> devices;
    devices.insert(st.st_dev);
    /* memory: 挂载表由此函数打开并关闭，确保 /opt 等独立分区也完成写回。 */
    FILE *mounts = setmntent("/proc/mounts", "r");
    if (mounts == NULL)
    {
        return upgrade_failure(error, "/proc/mounts", errno);
    }
    /* 固定缓冲读取一条挂载记录，最多检查 1024 条，不保存整张挂载表。 */
    char buffer[4096];
    /* 字符串字段借用本轮 buffer，必须在下一次读取前使用。 */
    struct mntent entry = {};
    std::string prefix = canonical;
    if (prefix[prefix.size() - 1] != '/')
    {
        prefix += '/';
    }
    size_t count = 0;
    IpcRet_E result = OK;
    while (true)
    {
        errno = 0;
        if (getmntent_r(mounts, &entry, buffer, sizeof(buffer)) == NULL)
        {
            if (ferror(mounts) || errno != 0)
            {
                result = upgrade_failure(error, "/proc/mounts", errno != 0 ? errno : EIO);
            }
            break;
        }
        if (++count > 1024)
        {
            result = upgrade_failure(error, "挂载记录超过1024条", EOVERFLOW);
            break;
        }
        std::string path = entry.mnt_dir;
        /* 只同步安装根的后代挂载；主机测试使用临时根时不会顺带遍历并同步整个主机。 */
        if (path.compare(0, prefix.size(), prefix) != 0)
        {
            continue;
        }
        int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
        if (fd < 0)
        {
            result = upgrade_failure(error, path, errno);
            break;
        }
        code = fstat(fd, &st) != 0 ? errno : 0;
        if (code == 0 && devices.count(st.st_dev) == 0)
        {
            if (devices.size() >= 64)
            {
                code = EOVERFLOW;
            }
            else if (syncfs(fd) != 0)
            {
                code = errno;
            }
            else
            {
                devices.insert(st.st_dev);
            }
        }
        close(fd);
        if (code != 0)
        {
            result = upgrade_failure(error, path, code);
            break;
        }
    }
    endmntent(mounts);
    return result;
}
} // namespace

IpcRet_E upgrade_install_package_file(const char *source, const std::string &root, UpgradeError_S &error, const char *tarExecutable)
{
    error = UpgradeError_S();
    if (source == NULL || root.empty() || tarExecutable == NULL)
    {
        return upgrade_failure(error, "升级参数", EINVAL);
    }
    /* memory: 全过程复用同一已打开文件，避免路径被替换后换了输入；所有安装前后出口均关闭 fd。 */
    int fd = open(source, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
    {
        return upgrade_failure(error, source, errno);
    }
    /* 保留打开时属性，后面多次检查文件是否在预检或安装期间被修改。 */
    struct stat initial = {};
    int statResult = fstat(fd, &initial);
    if (statResult != 0 || !S_ISREG(initial.st_mode))
    {
        int code = statResult != 0 ? errno : EINVAL;
        close(fd);
        return upgrade_failure(error, source, code);
    }
    /* 最多 32 个适用子包范围；完整网页清单单独保留，其余清单逐包读取释放。 */
    std::vector<InstallPart_S> plan;
    ManifestPackage_S full;
    /* 本次 all 包声明的废弃路径，安装与网络恢复成功后统一删除。 */
    std::vector<std::string> prune;
    /* 本次备份的所有权标记，保证所有失败路径都能尝试恢复已成功备份的文件。 */
    NetworkBackup_S backup;
    /* 记录正在执行的步骤，失败后用它说明停在哪里，而不是推断磁盘已经回到旧版本。 */
    const char *failedStage = "preflight";
    /* step: 所有子包边界、适用包 MD5、清单及网页冲突都先检查，此前不写安装文件。 */
    IpcRet_E result = preflight_packages(fd, initial.st_size, root, plan, full, prune, error, tarExecutable);
    if (result == OK && !unchanged_source(fd, initial))
    {
        result = upgrade_failure(error, "升级文件在预检期间变化", ESTALE);
    }
    if (result == OK)
    {
        failedStage = "backup";
        result = network_config_backup(root, backup, error);
    }
    /* step: 按包顺序安装；每次重新读取本包清单，并在读取及解压前后检查源文件属性。 */
    for (size_t i = 0; result == OK && i < plan.size(); ++i)
    {
        failedStage = "installing";
        ManifestPackage_S manifest;
        PackageArchiveInfo_S archive;
        if (!unchanged_source(fd, initial))
        {
            result = upgrade_failure(error, "升级文件在安装前变化", ESTALE);
            break;
        }
        result = package_read_manifest(fd, plan[i].offset, plan[i].length, manifest, archive, error, tarExecutable, root);
        if (result == OK && !unchanged_source(fd, initial))
        {
            result = upgrade_failure(error, "升级文件在读取清单时变化", ESTALE);
        }
        if (result == OK)
        {
            result = package_install_stream(fd, plan[i].offset, plan[i].length, root, error, tarExecutable);
        }
        if (result == OK && !unchanged_source(fd, initial))
        {
            result = upgrade_failure(error, "升级文件在安装时变化", ESTALE);
        }
        if (result == OK)
        {
            failedStage = "verify";
            /* 只验证刚安装的本包，不扫描设备历史清单；同包重装也经过这里。 */
            result = manifest_verify_package(root, manifest, error);
        }
    }
    close(fd);
    /* ! 即使备份只成功一半，也恢复本次已有备份；旧的未恢复备份不动。 */
    IpcRet_E restore = network_config_restore(root, backup, error);
    if (result == OK && restore != OK)
    {
        result = restore;
        failedStage = "restore";
    }
    if (result == OK && full.present)
    {
        /* 走到这里表示全部子包安装且网络配置恢复已成功；其他子包可能在后面覆盖文件，
           删除旧网页前再核对完整网页的最终内容。 */
        failedStage = "verify_web";
        result = manifest_verify_package(root, full, error, true);
        if (result == OK)
        {
            failedStage = "cleaning";
            result = manifest_cleanup_web_directory(root, full, error);
        }
    }
    if (result == OK && !prune.empty())
    {
        /* step: 废弃清理（库静态化残留、下线资源目录）在整次安装、网络恢复和网页处理成功后执行。 */
        failedStage = "prune";
        result = manifest_prune_legacy(root, prune, error);
    }
    if (result == OK)
    {
        /* 网页处理完后同步安装根及独立挂载，任何写回失败都不能报告升级成功。 */
        failedStage = "sync";
        result = sync_installation(root, error);
    }
    if (result != OK)
    {
        dlog_error("升级未完成：阶段[%s]，失败对象[%s]，错误码[%d]，不自动重启，文件可能已更新",
                   failedStage,
                   error.path.c_str(),
                   error.code);
    }
    return result;
}

/**
 * @brief   : 升级程序线程入口
 * @param    {void*} pArgv：UpgradeInfo_S 指针，由调用方 malloc 分配，本函数负责释放
 * @return   {void*} NULL
 */
void *upgrade_process_thread(void *pArgv)
{
    UpgradeInfo_S *pstUpgradeInfo = (UpgradeInfo_S *) pArgv;
    IpcRet_E enRetCode = OK;

    if (NULL == pstUpgradeInfo)
    {
        dlog_error("升级线程参数为空");
        cleanup_upload_directory_with_log("升级线程参数为空");
        dataManage_set_upgradeStatus(TI_UPGRADE_RUNFAIL);
        return NULL;
    }

    /* 检测升级文件路径是否存在 */
    enRetCode = check_path_exsit(pstUpgradeInfo->achPath);
    if (enRetCode < OK)
    {
        cleanup_upload_directory_with_log("升级路径不存在");
        dataManage_set_upgradeStatus(TI_UPGRADE_RUNFAIL);
        dlog_error("升级失败-升级路径不存在[%s]", pstUpgradeInfo->achPath);
        free(pstUpgradeInfo);
        return NULL;
    }

    /* 执行流式升级 */
    UpgradeError_S error;
    enRetCode = upgrade_install_package_file(pstUpgradeInfo->achPath, PATH_INSTALL_ROOT, error);

    if (enRetCode < OK)
    {
        cleanup_upload_directory_with_log("升级处理失败");
        dlog_error("升级失败");
        dataManage_set_upgradeStatus(TI_UPGRADE_RUNFAIL);
        free(pstUpgradeInfo);
        return NULL;
    }

    dlog_trace("升级成功");
    cleanup_upload_directory_with_log("升级处理成功");
    dataManage_set_upgradeStatus(TI_UPGRADE_RUNSUCCESS);

    free(pstUpgradeInfo);
    sleep(2);

    /* 执行重启：reboot 生效时本进程随即被终止，不会走到返回之后；
       能返回说明命令没执行成功，只记日志提示手动重启 */
    if (system("reboot") != 0)
    {
        dlog_error("重启命令执行失败，设备未重启；升级文件已就位，请手动重启设备");
    }

    return NULL;
}

IpcRet_E upgrade_start(UpgradeInfo_S stUpgradeInfo)
{
    /* lock: 串行化“读取运行状态→置为运行中→创建线程”，避免并发请求启动两个升级线程。 */
    static std::mutex startMutex;
    std::lock_guard<std::mutex> lock(startMutex);
    IpcRet_E enRetCode = OK;
    TiUpgradeRuslut_E enStatus;
    enRetCode = dataManage_get_upgradeStatus(&enStatus);
    if (enRetCode != OK)
    {
        cleanup_upload_directory_with_log("读取升级状态失败");
        dlog_error("读取升级状态失败 返回码[%d]", enRetCode);
        return enRetCode;
    }

    /* 升级中则拒绝新请求 */
    if (TI_UPGRADE_RUNING == enStatus)
    {
        dlog_error("正在升级中, 无法再次升级");
        return ERR;
    }

    /* memory: 创建线程前由本函数拥有；pthread_create 成功后交线程释放，调用者的请求可返回。 */
    UpgradeInfo_S *pstUpgradeInfo = (UpgradeInfo_S *) malloc(sizeof(UpgradeInfo_S));
    if (pstUpgradeInfo == NULL)
    {
        cleanup_upload_directory_with_log("分配升级线程参数失败");
        dataManage_set_upgradeStatus(TI_UPGRADE_RUNFAIL);
        return ERR;
    }
    memset(pstUpgradeInfo, 0, sizeof(UpgradeInfo_S));
    snprintf(pstUpgradeInfo->achPath, sizeof(pstUpgradeInfo->achPath), "%s", stUpgradeInfo.achPath);

    /* 线程设置为 detached，不由发起者 join；退出时自行回收线程资源。 */
    pthread_t tid;
    /* 属性对象只用于创建线程，初始化成功后由本函数在成功或失败分支销毁。 */
    pthread_attr_t attr_upgrade;
    /* 线程属性返回码；属性初始化失败时不能继续创建升级线程。 */
    int nAttrRet = pthread_attr_init(&attr_upgrade);
    if (nAttrRet != 0)
    {
        cleanup_upload_directory_with_log("初始化升级线程属性失败");
        dataManage_set_upgradeStatus(TI_UPGRADE_RUNFAIL);
        dlog_error("初始化升级线程属性失败 返回码[%d]", nAttrRet);
        free(pstUpgradeInfo);
        return ERR_CREATE;
    }

    nAttrRet = pthread_attr_setscope(&attr_upgrade, PTHREAD_SCOPE_SYSTEM);
    if (nAttrRet != 0)
    {
        /* 某些精简 libc 不支持设置线程竞争范围，该属性不影响升级正确性，降级继续执行。 */
        dlog_warn("设置升级线程竞争范围失败，继续创建线程 返回码[%d]", nAttrRet);
    }

    nAttrRet = pthread_attr_setdetachstate(&attr_upgrade, PTHREAD_CREATE_DETACHED);
    if (nAttrRet != 0)
    {
        cleanup_upload_directory_with_log("设置升级线程分离属性失败");
        dataManage_set_upgradeStatus(TI_UPGRADE_RUNFAIL);
        dlog_error("设置升级线程分离属性失败 返回码[%d]", nAttrRet);
        pthread_attr_destroy(&attr_upgrade);
        free(pstUpgradeInfo);
        return ERR_CREATE;
    }

    /* step: 在线程创建前先标记为升级中，避免升级线程快速失败后被外层覆盖为升级中。 */
    enRetCode = dataManage_set_upgradeStatus(TI_UPGRADE_RUNING);
    if (enRetCode != OK)
    {
        cleanup_upload_directory_with_log("设置升级状态失败");
        dlog_error("设置升级状态失败 返回码[%d]", enRetCode);
        pthread_attr_destroy(&attr_upgrade);
        free(pstUpgradeInfo);
        return enRetCode;
    }

    int nRet = pthread_create(&tid, &attr_upgrade, upgrade_process_thread, (void *) pstUpgradeInfo);
    if (nRet)
    {
        cleanup_upload_directory_with_log("升级线程创建失败");
        dataManage_set_upgradeStatus(TI_UPGRADE_RUNFAIL);
        dlog_error("开始升级线程失败");
        enRetCode = ERR_CREATE;
        free(pstUpgradeInfo);
    }
    else
    {
        dlog_info("创建升级线程成功");
    }

    pthread_attr_destroy(&attr_upgrade);

    return enRetCode;
}
