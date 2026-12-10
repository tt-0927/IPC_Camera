/**
 * @FilePath     : manifest_manage.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-10-19 15:10:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-21 10:43:49
 * @Description  : 本包清单校验与受限网页清理
 */
#include "manifest_manage.h"

#include <algorithm>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <mntent.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <sstream>
#include <utility>

#include "dlog.h"
#include "sha256.h"
#include "share_define.h"
#include "upgrade_define.h"

namespace
{
/* 所有可删除路径都相对这一个网页根判断，其他安装目录不参与差集删除。 */
const char kWebPrefix[] = "var/www/html/";

/** @brief 保存最先失败的对象并返回升级错误。
 * @param error 错误输出。
 * @param path 失败对象。
 * @param code 系统或格式错误码。
 * @return 升级失败。 */
IpcRet_E fail(UpgradeError_S &error, const std::string &path, int code)
{
    if (error.path.empty())
    {
        error.path = path;
        error.code = code;
    }
    dlog_error("升级文件处理失败：文件[%s]，错误码[%d]，本次升级未完成", path.c_str(), code);
    return ERR_SYSTEM_UPGRADE;
}

/** @brief 拼接安装根下的相对路径。
 * @param root 安装根。
 * @param path 已校验的相对路径。
 * @return 绝对路径。 */
std::string installed_path(const std::string &root, const std::string &path)
{
    return root + ((root.empty() || root[root.size() - 1] != '/') ? "/" : "") + path;
}

/** @brief 仅打开普通目录，逐层拒绝软链。
 * @param root 安装根。
 * @param path 规范化相对目录。
 * @return 调用者关闭的目录 fd，失败返回 -1。 */
int open_directory(const std::string &root, const std::string &path)
{
    /* memory: 逐层转交目录 fd，下一层打开后即关闭上一层，最终由调用者关闭。 */
    int fd = open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    size_t start = 0;
    while (fd >= 0 && start < path.size())
    {
        size_t end = path.find('/', start);
        std::string part = path.substr(start, end == std::string::npos ? end : end - start);
        /* 每一层都拒绝软链，不能只检查最后的 html 目录而放过它的父目录。 */
        int next = openat(fd, part.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        /* 保留打开下一层的错误，close 失败不能把原错误原因改掉。 */
        int saved = errno;
        close(fd);
        errno = saved;
        fd = next;
        if (end == std::string::npos)
        {
            break;
        }
        start = end + 1;
    }
    return fd;
}

/** @brief 删除前拒绝网页内的挂载点，包含同文件系统的 bind mount。
 * @param root 安装根。
 * @param error 错误输出。
 * @return OK 表示无需穿过任何挂载点。 */
IpcRet_E check_web_mounts(const std::string &root, UpgradeError_S &error)
{
    /* 转成绝对真实路径后再和挂载表比较，避免安装根的表示不同而漏掉子挂载点。 */
    char canonical[PATH_MAX];
    if (realpath(installed_path(root, "var/www/html").c_str(), canonical) == NULL)
    {
        return fail(error, "var/www/html", errno);
    }
    /* 末尾加斜杠，只匹配网页根的子路径，不能把 html-other 等同名开头算进去。 */
    std::string prefix = std::string(canonical) + "/";
    /* memory: 本函数打开并关闭挂载表；无法检查时停止清理，不能猜测没有挂载。 */
    FILE *mounts = setmntent("/proc/mounts", "r");
    if (mounts == NULL)
    {
        return fail(error, "/proc/mounts", errno);
    }
    /* 每行固定 4096 字节、总数最多 1024 条，挂载表异常也不能无限消耗内存或时间。 */
    char buffer[4096];
    /* mnt_dir 等字段借用本行 buffer，下一次读取前完成路径比较。 */
    struct mntent entry = {};
    size_t count = 0;
    IpcRet_E result = OK;
    while (true)
    {
        errno = 0;
        if (getmntent_r(mounts, &entry, buffer, sizeof(buffer)) == NULL)
        {
            if (ferror(mounts) || errno != 0)
            {
                result = fail(error, "/proc/mounts", errno != 0 ? errno : EIO);
            }
            break;
        }
        if (++count > 1024)
        {
            result = fail(error, "挂载记录超过1024条", EOVERFLOW);
            break;
        }
        std::string path = entry.mnt_dir;
        if (path.compare(0, prefix.size(), prefix) != 0)
        {
            continue;
        }
        std::string relative = path.substr(prefix.size());
        /* opt 已整体保留，不会进入其自身及子目录挂载点。 */
        if (relative == "opt" || relative.compare(0, 4, "opt/") == 0)
        {
            continue;
        }
        /* 按挂载路径判断而非仅看 st_dev，同文件系统的 bind mount 也必须在删除前拒绝。 */
        result = fail(error, kWebPrefix + relative, EBUSY);
        break;
    }
    endmntent(mounts);
    return result;
}

/** @brief 通过目录 fd 删除旧网页，避免路径替换后穿过软链。
 * @param fd 此函数接管的目录 fd。
 * @param relative 相对网页根的路径。
 * @param entries 本次网页保留列表。
 * @param visited 已检查数量，限制异常大目录。
 * @param removed 已删除文件数量。
 * @param depth 目录深度，限制递归栈。
 * @param error 最先失败的对象。
 * @return OK 或清理失败。 */
IpcRet_E cleanup_directory(int fd,
                           const std::string &relative,
                           const ManifestEntryMap_T &entries,
                           size_t &visited,
                           size_t &removed,
                           unsigned depth,
                           UpgradeError_S &error)
{
    /* memory: fdopendir 成功后由 DIR 接管 fd，closedir 一并关闭；失败仍须手动关闭传入 fd。 */
    DIR *dir = fdopendir(fd);
    if (dir == NULL)
    {
        int saved = errno;
        close(fd);
        return fail(error, kWebPrefix + relative, saved);
    }
    /* 首个遍历或删除错误即停止本层，不能把未检查的网页视为已清理。 */
    IpcRet_E result = OK;
    while (result == OK)
    {
        /* readdir 的空指针既可能是目录读完，也可能是失败；清零 errno 才能区分两者。 */
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (entry == NULL)
        {
            if (errno != 0)
            {
                result = fail(error, kWebPrefix + relative, errno);
            }
            break;
        }
        std::string name = entry->d_name;
        if (name == "." || name == "..")
        {
            continue;
        }
        std::string path = relative.empty() ? name : relative + "/" + name;
        /* ! opt 可能是软链或目录，均不能递归进入运行数据。 */
        if (path == "opt")
        {
            continue;
        }
        if (++visited > MANIFEST_ENTRY_MAX || path.size() >= MANIFEST_LINE_MAX || depth >= 32)
        {
            result = fail(error, kWebPrefix + path, EOVERFLOW);
            break;
        }
        /* 不跟随软链查询对象类型；对子目录软链只可能删除链接本身，不能进入目标目录。 */
        struct stat st = {};
        if (fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0)
        {
            result = fail(error, kWebPrefix + path, errno);
            break;
        }
        if (S_ISDIR(st.st_mode))
        {
            /* child 成功打开后交递归调用关闭；再次拒绝软链，避免检查和打开之间发生替换。 */
            int child = openat(fd, name.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
            if (child < 0)
            {
                result = fail(error, kWebPrefix + path, errno);
                break;
            }
            result = cleanup_directory(child, path, entries, visited, removed, depth + 1, error);
            /* 子目录只在清空后回收；仍有本包保留文件导致非空是正常结果，其他错误必须上报。 */
            if (result == OK && unlinkat(fd, name.c_str(), AT_REMOVEDIR) != 0 && errno != ENOTEMPTY && errno != EEXIST)
            {
                result = fail(error, kWebPrefix + path, errno);
            }
        }
        /* 只删除本次完整网页清单不再列出的普通文件或软链；特殊文件不能猜测为旧网页。 */
        else if (entries.count(kWebPrefix + path) == 0)
        {
            if (!S_ISREG(st.st_mode) && !S_ISLNK(st.st_mode))
            {
                result = fail(error, kWebPrefix + path, EINVAL);
            }
            else if (unlinkat(fd, name.c_str(), 0) != 0)
            {
                result = fail(error, kWebPrefix + path, errno);
            }
            else
            {
                /* 统计成功 unlink 的文件或软链，不把跳过项、目录或失败项算作已删文件。 */
                ++removed;
            }
        }
    }
    if (closedir(dir) != 0 && result == OK)
    {
        result = fail(error, kWebPrefix + relative, errno);
    }
    return result;
}
} // namespace

bool manifest_safe_path(const std::string &path)
{
    if (path.empty() || path[0] == '/' || path[path.size() - 1] == '/' || path.size() >= MANIFEST_LINE_MAX)
    {
        return false;
    }
    /* 拒绝控制字符和反斜杠，避免清单分行或 tar 文件名转义造成路径含义不一致。 */
    for (size_t i = 0; i < path.size(); ++i)
    {
        if (static_cast<unsigned char>(path[i]) < 32 || path[i] == '\\' || path[i] == 127)
        {
            return false;
        }
    }
    /* 逐段检查，不允许通过点段或空段拼出另一条安装路径。 */
    size_t start = 0;
    while (start < path.size())
    {
        size_t end = path.find('/', start);
        std::string part = path.substr(start, end == std::string::npos ? end : end - start);
        if (part.empty() || part == "." || part == "..")
        {
            return false;
        }
        if (end == std::string::npos)
        {
            break;
        }
        start = end + 1;
    }
    return true;
}

bool manifest_scope_from_name(const std::string &name, std::string &scope)
{
    const std::string prefix = MANIFEST_NAME_PREFIX;
    const std::string suffix = MANIFEST_NAME_SUFFIX;
    if (name.size() <= prefix.size() + suffix.size() || name.compare(0, prefix.size(), prefix) != 0 ||
        name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0)
    {
        return false;
    }
    scope = name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
    if (scope.size() > 16)
    {
        return false;
    }
    for (size_t i = 0; i < scope.size(); ++i)
    {
        if (!(scope[i] >= 'a' && scope[i] <= 'z') && !(scope[i] >= '0' && scope[i] <= '9'))
        {
            return false;
        }
    }
    return true;
}

IpcRet_E manifest_parse_package(const std::string &raw, const std::string &name, ManifestPackage_S &package, UpgradeError_S &error)
{
    package = ManifestPackage_S();
    /* memory: 先在临时对象中解析，所有检查通过才交出；失败不能留下半份可用清单。 */
    ManifestPackage_S parsed;
    if (raw.size() > MANIFEST_FILE_MAX || raw.find('\0') != std::string::npos || !manifest_scope_from_name(name, parsed.scope))
    {
        return fail(error, name, EINVAL);
    }
    std::istringstream input(raw);
    std::string line;
    /* 记录是否已见过唯一 META；文件条目必须在它之后，第二条 META 直接拒绝。 */
    bool meta = false;
    while (std::getline(input, line))
    {
        /* 兼容 CRLF 文本，仅移除行尾回车，不放宽路径中的控制字符限制。 */
        if (!line.empty() && line[line.size() - 1] == '\r')
        {
            line.resize(line.size() - 1);
        }
        if (line.size() >= MANIFEST_LINE_MAX)
        {
            return fail(error, name, EOVERFLOW);
        }
        if (line.empty())
        {
            continue;
        }
        if (line.compare(0, 6, "# META") == 0)
        {
            if (meta || (line.size() > 6 && line[6] != ' '))
            {
                return fail(error, name, EINVAL);
            }
            /* 每个键只允许出现一次，不能让后面的 web=full 悄悄覆盖前面的声明。 */
            std::map<std::string, std::string> fields;
            std::istringstream values(line.substr(6));
            std::string token;
            while (values >> token)
            {
                size_t eq = token.find('=');
                if (eq == std::string::npos || eq == 0 || !fields.insert(std::make_pair(token.substr(0, eq), token.substr(eq + 1))).second)
                {
                    return fail(error, name, EINVAL);
                }
            }
            if (fields["format"] != "1" || fields["scope"] != parsed.scope ||
                (!fields["device"].empty() && fields["device"] != "*" && fields["device"] != DEVICE_CODE))
            {
                return fail(error, name, EINVAL);
            }
            /* 旧清单没有 web 时仍可校验但不清理；未知值必须失败，不能猜成完整网页。 */
            if (fields.count("web") && fields["web"] != "none" && fields["web"] != "full")
            {
                return fail(error, name, EINVAL);
            }
            parsed.webFull = fields["web"] == "full";
            parsed.version = fields["version"];
            meta = true;
            continue;
        }
        if (line[0] == '#')
        {
            continue;
        }
        /* 数据行固定为 64 位摘要、两个空格和非空路径；格式不符不能转成兼容旧包。 */
        if (!meta || line.size() < 67 || line[64] != ' ' || line[65] != ' ')
        {
            return fail(error, name, EINVAL);
        }
        /* 摘要验证为十六进制后转小写，消除大小写差异，再与文件计算结果比较。 */
        std::string hash = line.substr(0, 64);
        for (size_t i = 0; i < hash.size(); ++i)
        {
            if (!isxdigit(static_cast<unsigned char>(hash[i])))
            {
                return fail(error, name, EINVAL);
            }
            hash[i] = static_cast<char>(tolower(static_cast<unsigned char>(hash[i])));
        }
        /* 相同路径不能重复；插入时同时落实路径和条目数上限。 */
        std::string path = line.substr(66);
        if (!manifest_safe_path(path) || !parsed.entries.insert(std::make_pair(path, hash)).second ||
            parsed.entries.size() > MANIFEST_ENTRY_MAX)
        {
            return fail(error, path, EINVAL);
        }
    }
    /* 删除旧网页前必须至少有入口 index.html；缺少入口的 full 声明在安装前就拒绝。 */
    if (!meta || (parsed.webFull && parsed.entries.count("var/www/html/index.html") == 0))
    {
        return fail(error, name, EINVAL);
    }
    /* 只有整份解析通过才标记 present；移动容器避免再复制大量路径和摘要。 */
    parsed.present = true;
    package = std::move(parsed);
    return OK;
}

IpcRet_E manifest_verify_package(const std::string &root, const ManifestPackage_S &package, UpgradeError_S &error, bool webOnly)
{
    if (!package.present)
    {
        dlog_info("本次升级包没有文件清单，按旧包安装，保留现有网页");
        return OK;
    }
    /* 只统计摘要通过的文件，下面的豁免数另列，避免把恢复类配置当成包内容已校验。 */
    size_t count = 0;
    size_t exempt = 0;
    for (ManifestEntryMap_T::const_iterator it = package.entries.begin(); it != package.entries.end(); ++it)
    {
        bool web = it->first.compare(0, sizeof(kWebPrefix) - 1, kWebPrefix) == 0;
        /* 最终清理前只需复核网页，避免再次把其他子包已更新的非网页文件按旧摘要比较。 */
        if (webOnly && !web)
        {
            continue;
        }
        /* 这两个文件要恢复为用户网络配置，不能要求恢复后的内容等于包内默认配置。 */
        if (it->first == "etc/resolv.conf" || it->first == "etc/init.d/S80network")
        {
            ++exempt;
            continue;
        }
        /* memory: 打开后始终通过同一 fd 校验类型和内容，读完或失败都在本轮关闭。 */
        int fd = -1;
        /* 网页根、父目录和文件本身都拒绝软链；非网页保留已有库软链的兼容行为。 */
        if (web)
        {
            size_t slash = it->first.rfind('/');
            int dir = open_directory(root, it->first.substr(0, slash));
            if (dir < 0)
            {
                return fail(error, it->first, errno);
            }
            fd = openat(dir, it->first.substr(slash + 1).c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
            int saved = errno;
            close(dir);
            errno = saved;
        }
        else
        {
            fd = open(installed_path(root, it->first).c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
        }
        if (fd < 0)
        {
            return fail(error, it->first, errno);
        }
        /* O_NONBLOCK 先避免 FIFO 打开阻塞，再以 fstat 拒绝所有非普通文件。 */
        struct stat st = {};
        int statResult = fstat(fd, &st);
        if (statResult != 0 || !S_ISREG(st.st_mode))
        {
            int saved = statResult != 0 ? errno : EINVAL;
            close(fd);
            return fail(error, it->first, saved);
        }
        Sha256Context_T hash;
        sha256_init(&hash);
        /* perf: 固定 16 KiB 分块计算 SHA-256，文件再大也不整份装入内存。 */
        unsigned char buffer[READ_BUF_SIZE];
        while (true)
        {
            ssize_t n = read(fd, buffer, sizeof(buffer));
            if (n < 0 && errno == EINTR)
            {
                continue;
            }
            if (n < 0)
            {
                int saved = errno;
                close(fd);
                return fail(error, it->first, saved);
            }
            if (n == 0)
            {
                break;
            }
            sha256_update(&hash, buffer, static_cast<size_t>(n));
        }
        close(fd);
        /* SHA-256 输出 32 字节，转成 64 个小写十六进制字符后与清单比较。 */
        unsigned char digest[32];
        char hex[65];
        sha256_final(&hash, digest);
        for (size_t i = 0; i < 32; ++i)
        {
            snprintf(hex + i * 2, 3, "%02x", digest[i]);
        }
        if (it->second != hex)
        {
            return fail(error, it->first, EBADMSG);
        }
        ++count;
    }
    dlog_info("本次升级文件校验通过：类型[%s]，校验%zu个文件，保留%zu个网络配置文件", package.scope.c_str(), count, exempt);
    return OK;
}

IpcRet_E manifest_cleanup_web_directory(const std::string &root, const ManifestPackage_S &package, UpgradeError_S &error)
{
    /* 无清单、旧格式或局部网页包都没有全目录删除权限。 */
    if (!package.present || !package.webFull)
    {
        return OK;
    }
    /* 调用者即使已校验过，本入口仍在删除前复核所有保留网页，失败时不开始删除。 */
    if (manifest_verify_package(root, package, error, true) != OK)
    {
        return ERR_SYSTEM_UPGRADE;
    }
    int fd = open_directory(root, "var/www/html");
    if (fd < 0)
    {
        return fail(error, "var/www/html", errno);
    }
    /* 在第一个删除动作之前查完挂载边界；非 opt 子挂载点不能等到 rmdir 失败才发现。 */
    if (check_web_mounts(root, error) != OK)
    {
        close(fd);
        return ERR_SYSTEM_UPGRADE;
    }
    /* 所有递归层共用检查数和删除数，目录深度及总条目上限不能逐层重新计数。 */
    size_t visited = 0;
    size_t removed = 0;
    IpcRet_E ret = cleanup_directory(fd, "", package.entries, visited, removed, 0, error);
    if (ret == OK)
    {
        dlog_info("旧网页清理完成：检查%zu个文件或目录，删除%zu个旧文件", visited, removed);
    }
    return ret;
}

namespace
{
/* 废弃条目允许的两个白名单前缀：动态库目录与第三方资源目录，其余一律拒绝。 */
const char kPruneAllowedA[] = "opt/cam/lib/";
const char kPruneAllowedB[] = "opt/cam/third-party/";

/** @brief 判断路径落在废弃清理白名单前缀内。
 * @param path 规范化相对路径。
 * @return true 表示允许作为废弃条目。 */
bool prune_path_allowed(const std::string &path)
{
    /* 精确豁免旧位置残留：早期版本曾生成 opt/cam/manifest/manifest_prune.txt，
       目录前缀白名单覆盖不到，单点放行让首个新包把它清掉。 */
    return path == "opt/cam/manifest/manifest_prune.txt" || path.compare(0, strlen(kPruneAllowedA), kPruneAllowedA) == 0 ||
           path.compare(0, strlen(kPruneAllowedB), kPruneAllowedB) == 0;
}

/** @brief 删除前拒绝废弃目标自身及其后代出现挂载点。
 * @param root 安装根。
 * @param relPath 废弃条目的相对路径。
 * @param error 失败对象与错误码。
 * @return OK 表示目标不是挂载点且后代没有挂载点。
 * @note 与网页清理的挂载检查同源；废弃目标在 opt/cam 下，不豁免任何子路径。 */
IpcRet_E check_prune_mounts(const std::string &root, const std::string &relPath, UpgradeError_S &error)
{
    char canonical[PATH_MAX];
    if (realpath(installed_path(root, relPath).c_str(), canonical) == NULL)
    {
        return fail(error, relPath, errno);
    }
    std::string prefix = std::string(canonical) + "/";
    FILE *mounts = setmntent("/proc/mounts", "r");
    if (mounts == NULL)
    {
        return fail(error, "/proc/mounts", errno);
    }
    char buffer[4096];
    struct mntent entry = {};
    size_t count = 0;
    IpcRet_E result = OK;
    while (true)
    {
        errno = 0;
        if (getmntent_r(mounts, &entry, buffer, sizeof(buffer)) == NULL)
        {
            if (ferror(mounts) || errno != 0)
            {
                result = fail(error, "/proc/mounts", errno != 0 ? errno : EIO);
            }
            break;
        }
        if (++count > 1024)
        {
            result = fail(error, "挂载记录超过1024条", EOVERFLOW);
            break;
        }
        /* 目标自身或其任何子路径是挂载点都拒绝：删除挂载点目录或跨入其他文件系统均不可接受。 */
        std::string mount(entry.mnt_dir);
        if (mount == canonical || mount.compare(0, prefix.size(), prefix) == 0)
        {
            result = fail(error, relPath, EBUSY);
            break;
        }
    }
    endmntent(mounts);
    return result;
}

/** @brief 递归清空并删除一个废弃目录，全部成员视为待删对象。
 * @param fd 此函数接管的目录 fd。
 * @param relative 相对安装根的路径，用于错误报告。
 * @param visited 已检查数量，限制异常大目录。
 * @param removed 已删除文件数量。
 * @param depth 目录深度，限制递归栈。
 * @param error 最先失败的对象。
 * @return OK 或删除失败。
 * @note 与网页清理递归同规则：不跟随软链，普通文件与软链直接删，特殊文件报错不猜。 */
IpcRet_E prune_directory(int fd, const std::string &relative, size_t &visited, size_t &removed, unsigned depth, UpgradeError_S &error)
{
    DIR *dir = fdopendir(fd);
    if (dir == NULL)
    {
        int saved = errno;
        close(fd);
        return fail(error, relative, saved);
    }
    IpcRet_E result = OK;
    while (result == OK)
    {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (entry == NULL)
        {
            if (errno != 0)
            {
                result = fail(error, relative, errno);
            }
            break;
        }
        std::string name = entry->d_name;
        if (name == "." || name == "..")
        {
            continue;
        }
        std::string path = relative.empty() ? name : relative + "/" + name;
        if (++visited > MANIFEST_ENTRY_MAX || path.size() >= MANIFEST_LINE_MAX || depth >= 32)
        {
            result = fail(error, path, EOVERFLOW);
            break;
        }
        struct stat st = {};
        if (fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0)
        {
            result = fail(error, path, errno);
            break;
        }
        if (S_ISDIR(st.st_mode))
        {
            int child = openat(fd, name.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
            if (child < 0)
            {
                result = fail(error, path, errno);
                break;
            }
            result = prune_directory(child, path, visited, removed, depth + 1, error);
            /* 废弃目录必须整体移除；清空后 rmdir 失败即上报，不能静默留下空壳。 */
            if (result == OK && unlinkat(fd, name.c_str(), AT_REMOVEDIR) != 0)
            {
                result = fail(error, path, errno);
            }
        }
        else if (!S_ISREG(st.st_mode) && !S_ISLNK(st.st_mode))
        {
            result = fail(error, path, EINVAL);
        }
        else if (unlinkat(fd, name.c_str(), 0) != 0)
        {
            result = fail(error, path, errno);
        }
        else
        {
            ++removed;
        }
    }
    if (closedir(dir) != 0 && result == OK)
    {
        result = fail(error, relative, errno);
    }
    return result;
}
} // namespace

IpcRet_E manifest_parse_prune(const std::string &raw, std::vector<std::string> &paths, UpgradeError_S &error)
{
    /* 先在局部解析，全部通过才交出；失败不能留下半份可用清单。 */
    std::vector<std::string> parsed;
    if (raw.size() > MANIFEST_FILE_MAX)
    {
        fail(error, "manifest_prune.txt", EOVERFLOW);
        return ERR_SYSTEM_UPGRADE;
    }
    size_t start = 0;
    while (start < raw.size())
    {
        size_t end = raw.find('\n', start);
        std::string line = raw.substr(start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? raw.size() : end + 1;
        /* 兼容 CRLF 文本，仅移除行尾回车，不放宽路径限制。 */
        if (!line.empty() && line[line.size() - 1] == '\r')
        {
            line.resize(line.size() - 1);
        }
        if (line.empty() || line[0] == '#')
        {
            continue;
        }
        if (line.size() >= MANIFEST_LINE_MAX || !manifest_safe_path(line) || !prune_path_allowed(line))
        {
            fail(error, line.empty() ? "manifest_prune.txt" : line, EINVAL);
            return ERR_SYSTEM_UPGRADE;
        }
        /* 重复条目拒绝：打包侧生成时就不该出现，重复说明清单被手工拼接。 */
        if (std::find(parsed.begin(), parsed.end(), line) != parsed.end())
        {
            fail(error, line, EINVAL);
            return ERR_SYSTEM_UPGRADE;
        }
        parsed.push_back(line);
        if (parsed.size() > 256)
        {
            fail(error, "废弃清理条目超过256", EOVERFLOW);
            return ERR_SYSTEM_UPGRADE;
        }
    }
    paths.swap(parsed);
    return OK;
}

IpcRet_E manifest_prune_legacy(const std::string &root, const std::vector<std::string> &paths, UpgradeError_S &error)
{
    IpcRet_E result = OK;
    /* 与网页清理一致的统计口径：只统计已删除的文件或软链，目录回收不计数。 */
    size_t removed = 0;
    for (size_t i = 0; i < paths.size() && result == OK; ++i)
    {
        const std::string &path = paths[i];
        /* 防御性重查白名单：本函数是删除入口，不能只信调用者已解析。 */
        if (!manifest_safe_path(path) || !prune_path_allowed(path))
        {
            result = fail(error, path, EPERM);
            break;
        }
        size_t slash = path.rfind('/');
        std::string parent = path.substr(0, slash);
        std::string name = path.substr(slash + 1);
        int dir = open_directory(root, parent);
        if (dir < 0)
        {
            /* 父目录不存在视为该条目已清理：新装板或前次升级已删，保持幂等。 */
            if (errno == ENOENT)
            {
                continue;
            }
            result = fail(error, parent, errno);
            break;
        }
        struct stat st = {};
        if (fstatat(dir, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0)
        {
            if (errno == ENOENT)
            {
                close(dir);
                continue;
            }
            int saved = errno;
            close(dir);
            result = fail(error, path, saved);
            break;
        }
        if (S_ISDIR(st.st_mode))
        {
            /* 目录整体删除前先查挂载边界，与网页清理同规则。 */
            result = check_prune_mounts(root, path, error);
            if (result == OK)
            {
                int target = openat(dir, name.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
                if (target < 0)
                {
                    result = fail(error, path, errno);
                }
                else
                {
                    size_t visited = 0;
                    result = prune_directory(target, path, visited, removed, 0, error);
                    if (result == OK && unlinkat(dir, name.c_str(), AT_REMOVEDIR) != 0)
                    {
                        result = fail(error, path, errno);
                    }
                }
            }
        }
        else if (S_ISREG(st.st_mode) || S_ISLNK(st.st_mode))
        {
            if (unlinkat(dir, name.c_str(), 0) != 0)
            {
                result = fail(error, path, errno);
            }
            else
            {
                ++removed;
            }
        }
        else
        {
            /* 特殊文件不能猜测为废弃残留，交由人工判断。 */
            result = fail(error, path, EINVAL);
        }
        /* 每条删除后同步父目录项；下一条目可能位于同一目录，重复 fsync 的代价可接受。 */
        if (result == OK && fsync(dir) != 0)
        {
            result = fail(error, parent, errno);
        }
        close(dir);
    }
    if (result == OK)
    {
        dlog_info("废弃清理完成：条目%zu个，删除文件%zu个", paths.size(), removed);
    }
    return result;
}
