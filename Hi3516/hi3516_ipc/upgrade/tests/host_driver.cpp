/**
 * @FilePath     : host_driver.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-20 11:52:35
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-20 16:28:00
 * @Description  : 主机测试驱动：调用真实升级代码，故障经 --wrap 仅在测试链接时注入
 */
#include "upgrade_logic.h"
#include "package_manifest_reader.h"
#include "data_manage.h"
#include <errno.h>
#include <fcntl.h>
#include <mntent.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fstream>
#include <sstream>

/** @brief 升级状态桩：主机测试不维护进程内状态，查询恒为空。
 * @param status 输出恒为 TI_UPGRADE_NULL。
 * @return OK。 */
IpcRet_E dataManage_get_upgradeStatus(TiUpgradeRuslut_E *status)
{
    *status = TI_UPGRADE_NULL;
    return OK;
}
/** @brief 升级状态桩：接受写入但不保存，状态断言改由升级记录文件承担。
 * @return OK。 */
IpcRet_E dataManage_set_upgradeStatus(TiUpgradeRuslut_E)
{
    return OK;
}

/* 生产代码对这些符号的调用被 -Wl,--wrap 重定向到 __wrap_ 前缀，真实实现经 __real_ 转发；
 * 注入只在测试链接选项存在时生效，产品固件不含本文件。 */
extern "C" struct mntent *__real_getmntent_r(FILE *, struct mntent *, char *, int);
extern "C" int __real_open(const char *, int, ...);
extern "C" int __real_fsync(int);
extern "C" int __real_syncfs(int);
extern "C" int __real_unlinkat(int, const char *, int);
extern "C" ssize_t __real_pread(int, void *, size_t, off_t);

/** @brief 挂载表注入：TEST_WEB_MOUNT 首条记录替换为指定目录的 bind mount。
 * @param stream 真实 /proc/mounts。
 * @param entry 输出注入或真实的挂载记录。
 * @param buffer getmntent_r 的工作缓冲。
 * @param size 缓冲长度。
 * @return 挂载记录指针。
 * @note 当前容器禁止 mount/unshare，无法构造真实子挂载；注入只改记录，
 *       目录内容与删除动作仍走生产代码，用于验证网页清理拒绝非 opt 子挂载点。 */
extern "C" struct mntent *__wrap_getmntent_r(FILE *stream, struct mntent *entry, char *buffer, int size)
{
    static bool injected = false;
    const char *mount = getenv("TEST_WEB_MOUNT");
    if (mount != NULL && !injected)
    {
        injected = true;
        entry->mnt_dir = const_cast<char *>(mount);
        entry->mnt_fsname = const_cast<char *>("host-same-device-bind");
        entry->mnt_type = const_cast<char *>("none");
        entry->mnt_opts = const_cast<char *>("rw,bind");
        entry->mnt_freq = entry->mnt_passno = 0;
        return entry;
    }
    return __real_getmntent_r(stream, entry, buffer, size);
}

/** @brief open 注入：DENY_NETWORK_WRITE 时对 resolv.conf 的截断打开返回 EPERM。
 * @param path 目标路径。
 * @param flags 打开标志。
 * @return 真实 fd；命中注入条件时 -1 并置 errno。
 * @note 模拟 chattr +i 锁定的 DNS 配置：备份读取不受影响，恢复阶段必须失败而不误删备份。 */
extern "C" int __wrap_open(const char *path, int flags, ...)
{
    mode_t mode = 0;
    if (flags & O_CREAT)
    {
        va_list args;
        va_start(args, flags);
        mode = static_cast<mode_t>(va_arg(args, int));
        va_end(args);
    }
    if (getenv("DENY_NETWORK_WRITE") != NULL && (flags & O_TRUNC) && strstr(path, "resolv.conf") != NULL)
    {
        errno = EPERM;
        return -1;
    }
    return __real_open(path, flags, mode);
}

/** @brief fsync 注入：按 fd 对应路径命中三类目录/文件同步失败。
 * @param fd 目标文件或目录。
 * @return 真实结果；命中注入条件时 -1 并置 EIO。
 * @note 门控环境变量与验证的生产路径：
 *       FAIL_UNCHANGED_SYNC——未改动的 resolv.conf 只读同步失败（恢复路径不需重写）；
 *       FAIL_REMOVAL_DIR——备份删除后的 /etc 目录同步失败（日志须说明备份已删，不能称已回滚）；
 *       FAIL_BACKUP_DIR——备份目录首次同步失败（所有权标志已置，仍须走统一恢复）。 */
extern "C" int __wrap_fsync(int fd)
{
    /* failedDirectory 限定 FAIL_BACKUP_DIR 只失败一次，避免拖垮后续状态写入。 */
    static bool failedDirectory = false;
    /* backupSeen 与 .bak 是否存在组合，区分“删除前”与“删除后”的目录同步。 */
    static bool backupSeen = false;
    if (getenv("FAIL_UNCHANGED_SYNC") != NULL || getenv("FAIL_REMOVAL_DIR") != NULL)
    {
        struct stat st = {};
        char link[64];
        char path[4096] = {};
        snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
        if (fstat(fd, &st) == 0 && readlink(link, path, sizeof(path) - 1) > 0)
        {
            std::string actual = path;
            /* 只读打开的 resolv.conf 也可能被 fsync，文件本身失败即注入。 */
            if (S_ISREG(st.st_mode) && actual.size() >= 16 && actual.compare(actual.size() - 16, 16, "/etc/resolv.conf") == 0 &&
                getenv("FAIL_UNCHANGED_SYNC") != NULL)
            {
                errno = EIO;
                return -1;
            }
            if (S_ISDIR(st.st_mode) && actual.size() >= 4 && actual.compare(actual.size() - 4, 4, "/etc") == 0)
            {
                bool exists = access((actual + "/resolv.conf.bak").c_str(), F_OK) == 0;
                /* 先见过备份、现在消失，说明处于删除备份之后的目录同步。 */
                if (backupSeen && !exists && getenv("FAIL_REMOVAL_DIR") != NULL)
                {
                    errno = EIO;
                    return -1;
                }
                backupSeen = backupSeen || exists;
            }
        }
    }
    if (getenv("FAIL_BACKUP_DIR") != NULL && !failedDirectory)
    {
        struct stat st = {};
        char link[64];
        char path[4096] = {};
        snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
        /* 只对确认存在备份的 /etc 目录失败一次，对应备份刚落盘后的首次目录同步。 */
        if (fstat(fd, &st) == 0 && S_ISDIR(st.st_mode) && readlink(link, path, sizeof(path) - 1) > 0 &&
            access((std::string(path) + "/resolv.conf.bak").c_str(), F_OK) == 0)
        {
            failedDirectory = true;
            errno = EIO;
            return -1;
        }
    }
    return __real_fsync(fd);
}
/** @brief syncfs 注入：FAIL_SYNC 时所有文件系统写回失败。
 * @param fd 安装根所在文件系统的任意 fd。
 * @return 真实结果；命中注入条件时 -1 并置 EIO。
 * @note 验证最终写回失败时不能记录 completed。 */
extern "C" int __wrap_syncfs(int fd)
{
    if (getenv("FAIL_SYNC") != NULL)
    {
        errno = EIO;
        return -1;
    }
    return __real_syncfs(fd);
}
/** @brief unlinkat 注入：FAIL_UNLINK 指定的相对路径删除返回 EACCES。
 * @param dirfd 基准目录 fd。
 * @param path 相对路径，与 FAIL_UNLINK 精确匹配。
 * @param flags unlinkat 标志。
 * @return 真实结果；命中注入条件时 -1。
 * @note 验证网页清理部分失败时立即停止，已删文件不回滚。 */
extern "C" int __wrap_unlinkat(int fd, const char *path, int flags)
{
    const char *target = getenv("FAIL_UNLINK");
    if (target != NULL && strcmp(path, target) == 0)
    {
        errno = EACCES;
        return -1;
    }
    return __real_unlinkat(fd, path, flags);
}
/** @brief pread 注入：SHORT_INPUT 时每 7 次返回 EINTR，并把读长压到 1024 字节内。
 * @param fd 读取的文件。
 * @param data 输出缓冲。
 * @param size 请求长度，注入时被截短。
 * @param offset 读取偏移。
 * @return 真实结果；命中 EINTR 注入时 -1。
 * @note 验证清单读取和 MD5 计算的短读与中断重试路径不依赖单次读满。 */
extern "C" ssize_t __wrap_pread(int fd, void *data, size_t size, off_t offset)
{
    static size_t calls = 0;
    ++calls;
    if (getenv("SHORT_INPUT") != NULL)
    {
        if (calls % 7 == 0)
        {
            errno = EINTR;
            return -1;
        }
        if (size > 1024)
        {
            size = 1024;
        }
    }
    return __real_pread(fd, data, size, offset);
}

/** @brief 测试入口：按 action 调用生产函数并打印断言用的结果行。
 * @param argc 参数数。
 * @param argv [1] 动作，[2] 输入路径，[3] 安装根，[4] tar 可执行文件。
 * @return 0：生产函数返回 OK；1：返回失败；2：参数或输入文件不可用。
 * @note 结果行格式由 test_upgrade.py 逐字段断言，不能随意增删输出。 */
int main(int argc, char **argv)
{
    /* 包头 97 字节是 ONVIF 入口的兼容契约，结构体改动必须显式确认而非静默通过。 */
    static_assert(sizeof(Upgrade_Package_t) == 97, "升级包头必须保持97字节");
    /* 生产代码已忽略 SIGPIPE；驱动自身写管道时不因测试环境缺省行为退出。 */
    signal(SIGPIPE, SIG_IGN);
    if (argc < 4)
    {
        return 2;
    }
    std::string action = argv[1];
    UpgradeError_S error;
    IpcRet_E result = ERR;
    /* install：完整安装流程（预检、备份、覆盖、恢复、清理、状态记录）。 */
    if (action == "install" && argc == 5)
    {
        result = upgrade_install_package_file(argv[2], argv[3], error, argv[4]);
    }
    /* read：单独驱动受限 tar 的清单读取，输出解析统计而非安装结果。 */
    else if (action == "read" && argc == 5)
    {
        int fd = open(argv[2], O_RDONLY | O_CLOEXEC);
        struct stat st = {};
        if (fd < 0 || fstat(fd, &st) != 0)
        {
            return 2;
        }
        ManifestPackage_S manifest;
        PackageArchiveInfo_S info;
        result = package_read_manifest(fd, 0, st.st_size, manifest, info, error, argv[4]);
        close(fd);
        printf("present=%d full=%d web=%d count=%zu\n", manifest.present, manifest.webFull, info.hasWeb, manifest.entries.size());
    }
    /* clean：先解析清单再执行网页清理，单独覆盖清理的挂载与删除规则。 */
    else if (action == "clean" && argc == 4)
    {
        std::ifstream input(argv[2]);
        std::string raw((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        ManifestPackage_S manifest;
        result = manifest_parse_package(raw, "manifest_app.txt", manifest, error);
        if (result == OK)
        {
            result = manifest_cleanup_web_directory(argv[3], manifest, error);
        }
    }
    else
    {
        return 2;
    }
    printf("result=%d path=%s error=%d\n", result, error.path.c_str(), error.code);
    return result == OK ? 0 : 1;
}
