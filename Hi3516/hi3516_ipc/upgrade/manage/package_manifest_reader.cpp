/**
 * @FilePath     : package_manifest_reader.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-20 11:30:33
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-21 10:43:49
 * @Description  : 有界 tar 管道，输入输出同时处理以防互相等待
 */
#include "package_manifest_reader.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <limits.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <vector>

#include "dlog.h"
#include "upgrade_define.h"

namespace
{
/* memory: 消费函数同步借用本次输出缓冲区和调用者上下文；返回后不能保存缓冲区指针。 */
typedef bool (*OutputConsumer_T)(const char *, size_t, void *, UpgradeError_S &);

/** @brief 记录管道或包成员错误。
 * @param error 错误输出。
 * @param path 失败对象。
 * @param code 错误码。
 * @return false，供消费函数直接返回。 */
bool reject(UpgradeError_S &error, const std::string &path, int code)
{
    if (error.path.empty())
    {
        error.path = path;
        error.code = code;
    }
    return false;
}

/** @brief 取得不受设备校时影响的秒数。
 * @return 单调时间秒数。 */
int64_t monotonic_seconds()
{
    struct timespec now = {};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec;
}

/** @brief 关闭并标记失效，避免错误路径重复关闭。
 * @param fd 拥有的文件描述符。
 * @return 无。 */
void close_fd(int &fd)
{
    if (fd >= 0)
    {
        close(fd);
        fd = -1;
    }
}

/** @brief 启动一个 tar 并同时泵入压缩数据、读取输出。
 * @param source 升级文件 fd。
 * @param offset tar 起点。
 * @param length 限定的输入字节数。
 * @param arguments exec argv，最后一项为 NULL。
 * @param consume stdout 消费函数。
 * @param context 消费函数数据。
 * @param error 错误输出。
 * @return OK 或升级失败；60 秒无任何输入输出进展即终止。 */
IpcRet_E run_tar(int source,
                 off_t offset,
                 int64_t length,
                 std::vector<char *> &arguments,
                 OutputConsumer_T consume,
                 void *context,
                 UpgradeError_S &error)
{
    /* memory: input 由父进程写、tar 读；output 由 tar 写、父进程读，所有端点在此函数收尾。 */
    int input[2] = { -1, -1 };
    int output[2] = { -1, -1 };
    if (length <= 0 || offset < 0)
    {
        reject(error, "tar数据范围", EINVAL);
        return ERR_SYSTEM_UPGRADE;
    }
    /* CLOEXEC 防止多余端点被 exec 继承；子进程稍后只把需要的两端复制到标准输入输出。 */
    if (pipe2(input, O_CLOEXEC) != 0 || pipe2(output, O_CLOEXEC) != 0)
    {
        int saved = errno != 0 ? errno : EINVAL;
        close_fd(input[0]);
        close_fd(input[1]);
        close_fd(output[0]);
        close_fd(output[1]);
        reject(error, "tar管道", saved);
        return ERR_SYSTEM_UPGRADE;
    }
    pid_t child = fork();
    /* 先保留 fork 的错误，再关闭父进程不使用的端点，避免返回了 close 的 errno。 */
    int forkError = errno;
    if (child == 0)
    {
        /* fork 后仅调用系统接口，避免锁住其他线程持有的 libc/C++ 锁。 */
        /* 让 tar 和它启动的 gzip 属于独立进程组，输入或输出失败时可以一起终止。 */
        setpgid(0, 0);
        if (dup2(input[0], STDIN_FILENO) < 0 || dup2(output[1], STDOUT_FILENO) < 0)
        {
            _exit(126);
        }
        close(input[0]);
        close(input[1]);
        close(output[0]);
        close(output[1]);
        execvp(arguments[0], &arguments[0]);
        _exit(127);
    }
    /* 父进程只留写入端和读取端；多留一个写端会使对端一直收不到 EOF。 */
    close_fd(input[0]);
    close_fd(output[1]);
    if (child < 0)
    {
        int saved = forkError;
        close_fd(input[1]);
        close_fd(output[0]);
        reject(error, "启动tar", saved);
        return ERR_SYSTEM_UPGRADE;
    }
    /* 父进程也尝试设置进程组，避免子进程尚未运行到 setpgid 时就因错误需要终止它。 */
    setpgid(child, child);
    /* ! 两个方向都设为非阻塞；tar 输出写满时，父进程仍能读输出，不能只阻塞写输入。 */
    bool ok = fcntl(input[1], F_SETFL, O_NONBLOCK) == 0 && fcntl(output[0], F_SETFL, O_NONBLOCK) == 0;
    if (!ok)
    {
        reject(error, "tar管道", errno);
    }
    /* perf: 每个方向固定 16 KiB；成员列表按行消费，不随归档大小积累输出。 */
    char inBuffer[READ_BUF_SIZE];
    char outBuffer[READ_BUF_SIZE];
    /* 本块从源文件读到的字节数；只有全部写入管道后才装入下一块。 */
    size_t buffered = 0;
    /* 本块已写入管道的字节数，短写后从此位置继续。 */
    size_t used = 0;
    /* 累计成功写入 tar 的字节数，同时决定下一次 pread 的绝对偏移。 */
    int64_t sent = 0;
    /* waitpid 的原始状态，须分别解码正常退出码和终止信号，不能当作 errno。 */
    int status = 0;
    /* tar 已回收后仍须读完 stdout；否则可能丢失最后一段清单。 */
    bool reaped = false;
    /* 仅在真正传输字节时刷新，以单调时钟计算 60 秒无进展超时，设备校时不影响它。 */
    int64_t progress = monotonic_seconds();
    while (ok && (!reaped || output[0] >= 0))
    {
        /* 只在上一块送完后读取下一块；pread 不改调用者 fd 偏移，长度始终截到本子包末尾。 */
        if (input[1] >= 0 && used == buffered && sent < length)
        {
            size_t count = static_cast<size_t>(length - sent > READ_BUF_SIZE ? READ_BUF_SIZE : length - sent);
            ssize_t n = pread(source, inBuffer, count, offset + static_cast<off_t>(sent));
            if (n < 0 && errno == EINTR)
            {
                continue;
            }
            if (n <= 0)
            {
                ok = reject(error, "读取升级包", n == 0 ? EIO : errno);
                break;
            }
            used = 0;
            buffered = static_cast<size_t>(n);
        }
        /* 数据区送完立即关闭输入，让 tar 看见 EOF，不向它泄漏下一子包的包头。 */
        if (input[1] >= 0 && sent == length)
        {
            close_fd(input[1]);
        }
        /* 同时等待可写和可读；已关闭 fd 为 -1，poll 会忽略，100 毫秒后可继续检查子进程。 */
        struct pollfd fds[2] = {
            {  input[1], POLLOUT, 0 },
            { output[0],  POLLIN, 0 }
        };
        int ready = poll(fds, 2, 100);
        if (ready < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            ok = reject(error, "等待tar管道", errno);
            break;
        }
        /* POLLHUP 不代表缓冲区已空，仍先 read；只有 read 返回 0 才关闭输出端。 */
        if (output[0] >= 0 && (fds[1].revents & (POLLIN | POLLHUP | POLLERR)))
        {
            ssize_t n = read(output[0], outBuffer, sizeof(outBuffer));
            if (n > 0)
            {
                progress = monotonic_seconds();
                ok = consume(outBuffer, static_cast<size_t>(n), context, error);
            }
            else if (n == 0)
            {
                close_fd(output[0]);
            }
            else if (errno != EAGAIN && errno != EINTR)
            {
                ok = reject(error, "读取tar输出", errno);
            }
        }
        /* 输出消费失败就停止输入；EAGAIN 或 EINTR 保留未送完的块，下一轮继续。 */
        if (ok && input[1] >= 0 && (fds[0].revents & (POLLOUT | POLLERR | POLLHUP)))
        {
            ssize_t n = write(input[1], inBuffer + used, buffered - used);
            if (n > 0)
            {
                used += static_cast<size_t>(n);
                sent += n;
                progress = monotonic_seconds();
            }
            else if (n < 0 && errno != EAGAIN && errno != EINTR)
            {
                ok = reject(error, "写入tar数据", errno);
            }
        }
        /* WNOHANG 避免等待 tar 时停止读 stdout；它可能正在等父进程腾出管道空间。 */
        if (!reaped)
        {
            pid_t waited = waitpid(child, &status, WNOHANG);
            if (waited == child)
            {
                reaped = true;
                close_fd(input[1]);
                if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || sent != length)
                {
                    dlog_error("tar处理失败：退出码[%d]，信号[%d]，已输入%lld字节，需要%lld字节",
                               WIFEXITED(status) ? WEXITSTATUS(status) : -1,
                               WIFSIGNALED(status) ? WTERMSIG(status) : 0,
                               static_cast<long long>(sent),
                               static_cast<long long>(length));
                    ok = reject(error, "tar退出", EIO);
                }
            }
            else if (waited < 0 && errno != EINTR)
            {
                ok = reject(error, "回收tar进程", errno);
            }
        }
        if (ok && monotonic_seconds() - progress >= 60)
        {
            ok = reject(error, "tar处理超时", ETIMEDOUT);
        }
    }
    close_fd(input[1]);
    close_fd(output[0]);
    if (!ok)
    {
        /* tar 可能启动 gzip 子进程，失败时向整个进程组发终止信号，随后回收直接 tar 子进程。 */
        kill(-child, SIGKILL);
        if (!reaped)
        {
            kill(child, SIGKILL);
        }
    }
    /* memory: 正常结束或发出终止信号后，最终 waitpid 回收直接子进程，避免留下僵尸。 */
    if (!reaped)
    {
        while (waitpid(child, &status, 0) < 0 && errno == EINTR)
        {
        }
    }
    return ok ? OK : ERR_SYSTEM_UPGRADE;
}

/** @brief 构造 tar 或 BusyBox tar 的参数前缀。
 * @param executable 可执行文件路径。
 * @return 尚未加 NULL 的 argv。 */
std::vector<char *> tar_arguments(const char *executable)
{
    /* argv 借用可执行路径和常量字符串；它们在同步 run_tar 返回前必须保持有效。 */
    std::vector<char *> args;
    args.push_back(const_cast<char *>(executable));
    const char *base = strrchr(executable, '/');
    base = base == NULL ? executable : base + 1;
    if (strcmp(base, "busybox") == 0)
    {
        args.push_back(const_cast<char *>("tar"));
    }
    return args;
}

/** @brief 一次列表扫描的短期状态，只保存待完成的一行和包摘要。 */
struct Listing_S
{
    /* 发现的唯一清单名和网页标志，扫描全部成功后交给调用者。 */
    PackageArchiveInfo_S info;
    /* 尚未遇到换行的成员名，最多保留 MANIFEST_LINE_MAX 字节。 */
    std::string pending;
    /* 已处理的非根目录成员数，超过 MANIFEST_ENTRY_MAX 即终止扫描。 */
    size_t count;
    /* 已解析的安装根；为空表示只读归档，不检查设备现有别名。 */
    std::string root;
    /** @brief 从空列表和零成员计数开始扫描。
     * @return {void} */
    Listing_S() : count(0)
    {
    }
};

/** @brief 判断升级流程自身的保留路径，禁止包成员写入。
 * @param path 安装根下的相对路径。
 * @return true 表示禁止包写入。
 * @note 网页内 opt 是顶层保留挂载的入口；两个 .bak 是网络配置恢复的输入。 */
bool protected_path(const std::string &path)
{
    const std::string webOpt = "var/www/html/opt";
    return path == webOpt || path.compare(0, webOpt.size() + 1, webOpt + "/") == 0 || path == "etc/resolv.conf.bak" ||
           path == "etc/init.d/S80network.bak";
}

/** @brief 现有目录软链不能成为覆盖保留路径的入口。
 * @param root 已解析的安装根。
 * @param path 规范化的成员路径。
 * @param directory 成员是否是目录。
 * @param error 错误输出。
 * @return true 表示未指向保留路径。 */
bool check_destination(const std::string &root, const std::string &path, bool directory, UpgradeError_S &error)
{
    if (protected_path(path))
    {
        return reject(error, path, EPERM);
    }
    /* 保护目录的祖先也不能被普通文件或软链替换，否则后续写入会改向其他位置。 */
    if (!directory && (path == "opt" || path == "opt/cam" || path == "etc" || path == "etc/init.d" || path == "var" || path == "var/www" ||
                       path == "var/www/html"))
    {
        return reject(error, path, EPERM);
    }
    if (root.empty())
    {
        return true;
    }
    std::string candidate = root + (root == "/" ? "" : "/") + path;
    /* 新文件尚不存在时，暂存从末尾剥离的路径，解析最近存在的祖先后再拼回。 */
    std::string suffix;
    char actual[PATH_MAX];
    /* 只解析设备现有路径；不能据此保证包内随后新建的软链组合也不会绕过保护。 */
    while (realpath(candidate.c_str(), actual) == NULL)
    {
        if (errno != ENOENT)
        {
            return reject(error, path, errno);
        }
        /* 遇到断链直接拒绝，不能剥掉这个别名后误判成一个普通的新路径。 */
        struct stat st = {};
        if (lstat(candidate.c_str(), &st) == 0 && S_ISLNK(st.st_mode))
        {
            return reject(error, path, ENOENT);
        }
        size_t slash = candidate.rfind('/');
        if (slash == std::string::npos)
        {
            return reject(error, path, EINVAL);
        }
        suffix = candidate.substr(slash) + suffix;
        candidate = slash == 0 ? "/" : candidate.substr(0, slash);
    }
    /* 用解析后的真实路径再查保留项，挡住 alias/status.json 等已有软链别名。 */
    std::string resolved = actual + suffix;
    std::string prefix = root == "/" ? root : root + "/";
    if (resolved != root && resolved.compare(0, prefix.size(), prefix) != 0)
    {
        return reject(error, path, EPERM);
    }
    if (resolved.compare(0, prefix.size(), prefix) == 0 && protected_path(resolved.substr(prefix.size())))
    {
        return reject(error, path, EPERM);
    }
    return true;
}

/** @brief 检查一个成员名，识别本次清单与网页。
 * @param listing 流式列表状态。
 * @param original 原始成员名。
 * @param error 失败对象。
 * @return true 表示成员可以继续处理。 */
bool list_member(Listing_S &listing, const std::string &original, UpgradeError_S &error)
{
    /* 规范化副本只用于检查；选定提取仍保留 original，避免 ./ 等名称差异导致取错成员。 */
    std::string path = original;
    bool directory = !path.empty() && path[path.size() - 1] == '/';
    while (path.compare(0, 2, "./") == 0)
    {
        path.erase(0, 2);
    }
    if (directory && !path.empty())
    {
        path.resize(path.size() - 1);
    }
    if (path.empty() || path == ".")
    {
        return directory || reject(error, original, EINVAL);
    }
    if (++listing.count > MANIFEST_ENTRY_MAX || !manifest_safe_path(path))
    {
        return reject(error, original, EOVERFLOW);
    }
    if (!check_destination(listing.root, path, directory, error))
    {
        return false;
    }
    /* 网页覆盖冲突依据 tar 成员判断，无清单旧包也必须计入。 */
    if (!directory && path.compare(0, 13, "var/www/html/") == 0)
    {
        listing.info.hasWeb = true;
    }
    const std::string manifestDir = std::string(MANIFEST_DIR_REL) + "/";
    /* 废弃清单固定在 opt/cam/prune.txt：不进 manifest 目录（旧版程序对目录内非清单
       文件一律拒绝）、不带 manifest_ 前缀（任何位置的清单外形文件都会被当作目录外
       清单拒绝）；旧版程序把它当普通成员照常安装，保持前向兼容。 */
    const std::string pruneFile = "opt/cam/prune.txt";
    if (!directory && path == pruneFile)
    {
        /* 第二个同名成员拒绝，防止 tar 拼接提取结果。 */
        if (!listing.info.pruneName.empty())
        {
            return reject(error, path, EINVAL);
        }
        listing.info.pruneName = original;
        return true;
    }
    size_t slash = path.rfind('/');
    std::string name = path.substr(slash == std::string::npos ? 0 : slash + 1);
    std::string scope;
    /* 外形像清单但 scope 非法时必须报错，不能当成“没有清单”的兼容旧包。 */
    bool manifestShape = name.compare(0, strlen(MANIFEST_NAME_PREFIX), MANIFEST_NAME_PREFIX) == 0 &&
                         name.size() >= strlen(MANIFEST_NAME_SUFFIX) &&
                         name.compare(name.size() - strlen(MANIFEST_NAME_SUFFIX), strlen(MANIFEST_NAME_SUFFIX), MANIFEST_NAME_SUFFIX) == 0;
    if (manifestShape && !manifest_scope_from_name(name, scope))
    {
        return reject(error, path, EINVAL);
    }
    if (manifest_scope_from_name(name, scope))
    {
        /* 目录外清单和第二次出现的清单均拒绝，同名重复成员也不能让 tar 拼接提取结果。 */
        if (directory || path != manifestDir + name || !listing.info.manifestName.empty())
        {
            return reject(error, path, EINVAL);
        }
        listing.info.manifestName = original;
    }
    else if (!directory && path.compare(0, manifestDir.size(), manifestDir) == 0)
    {
        return reject(error, path, EINVAL);
    }
    return true;
}

/** @brief 按行消费 tar 列表，不保存整个归档的文件名。
 * @param bytes 输出数据。
 * @param size 数据长度。
 * @param context Listing_S。
 * @param error 错误输出。
 * @return true 表示继续。 */
bool consume_listing(const char *bytes, size_t size, void *context, UpgradeError_S &error)
{
    /* 借用本次 run_tar 的列表状态；一行处理后立即清空，不保存全量文件名。 */
    Listing_S &listing = *static_cast<Listing_S *>(context);
    for (size_t i = 0; i < size; ++i)
    {
        if (bytes[i] == '\n')
        {
            if (!list_member(listing, listing.pending, error))
            {
                return false;
            }
            listing.pending.clear();
        }
        else
        {
            if (listing.pending.size() >= MANIFEST_LINE_MAX)
            {
                return reject(error, "tar成员名过长", EOVERFLOW);
            }
            listing.pending += bytes[i];
        }
    }
    return true;
}

/** @brief 在清单上限内收集提取结果。
 * @param bytes 输出数据。
 * @param size 长度。
 * @param context std::string 输出。
 * @param error 错误输出。
 * @return true 表示继续。 */
bool consume_manifest(const char *bytes, size_t size, void *context, UpgradeError_S &error)
{
    std::string &raw = *static_cast<std::string *>(context);
    /* 用减法检查剩余容量，追加前拒绝超限，避免分配超过单清单 4 MiB 上限。 */
    if (size > MANIFEST_FILE_MAX - raw.size())
    {
        return reject(error, "本次清单超过大小限制", EOVERFLOW);
    }
    raw.append(bytes, size);
    return true;
}

/** @brief 解压安装不需要保存 stdout。
 * @param bytes 数据。
 * @param size 长度。
 * @param context 已输出的总字节数，最多 1 MiB。
 * @param error 超限时记录失败对象。
 * @return true 表示可继续，超限为 false。 */
bool discard_output(const char *, size_t size, void *context, UpgradeError_S &error)
{
    size_t &total = *static_cast<size_t *>(context);
    if (size > 1024 * 1024 - total)
    {
        return reject(error, "tar安装输出超限", EOVERFLOW);
    }
    total += size;
    return true;
}
} // namespace

IpcRet_E package_read_manifest(int fd,
                               off_t offset,
                               int64_t length,
                               ManifestPackage_S &package,
                               PackageArchiveInfo_S &info,
                               UpgradeError_S &error,
                               const char *tarExecutable,
                               const std::string &root)
{
    /* 清空输出再开始读取；调用者仍必须检查返回码，读取失败不能按无清单处理。 */
    package = ManifestPackage_S();
    info = PackageArchiveInfo_S();
    if (tarExecutable == NULL || tarExecutable[0] == '\0')
    {
        reject(error, "tar程序路径", EINVAL);
        return ERR_SYSTEM_UPGRADE;
    }
    /* memory: 列表状态和后续清单文本均属本次调用，子进程退出后才释放。 */
    Listing_S listing;
    if (!root.empty())
    {
        char canonical[PATH_MAX];
        if (realpath(root.c_str(), canonical) == NULL)
        {
            reject(error, root, errno);
            return ERR_SYSTEM_UPGRADE;
        }
        listing.root = canonical;
    }
    /* step: 先读完成员列表，确认唯一清单和路径边界；这里不会向安装根写文件。 */
    std::vector<char *> args = tar_arguments(tarExecutable);
    args.push_back(const_cast<char *>("-tzf"));
    args.push_back(const_cast<char *>("-"));
    args.push_back(NULL);
    if (run_tar(fd, offset, length, args, consume_listing, &listing, error) != OK || !listing.pending.empty())
    {
        reject(error, "tar成员列表", EINVAL);
        return ERR_SYSTEM_UPGRADE;
    }
    info = listing.info;
    /* 只有列表正常结束且确实没有清单时，才返回兼容旧包结果。 */
    if (info.manifestName.empty())
    {
        /* 废弃清单没有主清单伴随属于畸形包：其执行时机依赖整次安装语义，不能单独生效。 */
        if (!info.pruneName.empty())
        {
            reject(error, info.pruneName, EINVAL);
            return ERR_SYSTEM_UPGRADE;
        }
        return OK;
    }
    /* step: 再从同一受限数据区提取选定成员，清单内容最多 4 MiB，不读取板上旧文件。 */
    std::string raw;
    args = tar_arguments(tarExecutable);
    args.push_back(const_cast<char *>("-xzOf"));
    args.push_back(const_cast<char *>("-"));
    args.push_back(const_cast<char *>(info.manifestName.c_str()));
    args.push_back(NULL);
    if (run_tar(fd, offset, length, args, consume_manifest, &raw, error) != OK)
    {
        return ERR_SYSTEM_UPGRADE;
    }
    size_t slash = info.manifestName.rfind('/');
    IpcRet_E result = manifest_parse_package(raw, info.manifestName.substr(slash == std::string::npos ? 0 : slash + 1), package, error);
    if (result != OK || info.pruneName.empty())
    {
        return result;
    }
    /* step: 废弃清单与主清单同法从受限数据区提取，路径校验和白名单由解析函数完成。 */
    std::string pruneRaw;
    args = tar_arguments(tarExecutable);
    args.push_back(const_cast<char *>("-xzOf"));
    args.push_back(const_cast<char *>("-"));
    args.push_back(const_cast<char *>(info.pruneName.c_str()));
    args.push_back(NULL);
    if (run_tar(fd, offset, length, args, consume_manifest, &pruneRaw, error) != OK)
    {
        return ERR_SYSTEM_UPGRADE;
    }
    return manifest_parse_prune(pruneRaw, info.prunePaths, error);
}

IpcRet_E package_install_stream(int fd,
                                off_t offset,
                                int64_t length,
                                const std::string &root,
                                UpgradeError_S &error,
                                const char *tarExecutable)
{
    if (tarExecutable == NULL || tarExecutable[0] == '\0')
    {
        reject(error, "tar程序路径", EINVAL);
        return ERR_SYSTEM_UPGRADE;
    }
    /* argv 直接传目标路径，不拼 shell 命令；此步会覆盖文件，失败由外层恢复网络配置。 */
    std::vector<char *> args = tar_arguments(tarExecutable);
    args.push_back(const_cast<char *>("-zxf"));
    args.push_back(const_cast<char *>("-"));
    args.push_back(const_cast<char *>("-C"));
    args.push_back(const_cast<char *>(root.c_str()));
    args.push_back(NULL);
    /* 安装无需保存 stdout，但仍统计到 1 MiB 后失败，防止异常子进程无限输出。 */
    size_t outputBytes = 0;
    return run_tar(fd, offset, length, args, discard_output, &outputBytes, error);
}
