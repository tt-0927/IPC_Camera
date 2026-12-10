/**
 * @FilePath     : package_manifest_reader.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-20 11:30:33
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-21 10:43:49
 * @Description  : 从本次 tar 数据区读取清单，不依赖设备历史文件
 */
#pragma once
#include <stdint.h>
#include <sys/types.h>
#include "manifest_manage.h"

/** @brief 当前 tar 的清单位置和网页覆盖信息；不保存整个成员列表。 */
struct PackageArchiveInfo_S
{
    /* 原始 tar 成员名，选定提取时必须保留 ./ 等原始形式。 */
    std::string manifestName;
    /* 由 tar 成员判断，包括没有清单的旧包。 */
    bool hasWeb;
    /* 废弃清理清单的原始 tar 成员名；仅完整升级包携带，空表示本包没有。 */
    std::string pruneName;
    /* 解析后的废弃路径，已过安全与白名单检查；执行时机由升级流程决定。 */
    std::vector<std::string> prunePaths;
    /** @brief 在扫描前标记为尚未发现网页与废弃成员。
     * @return {void} */
    PackageArchiveInfo_S() : hasWeb(false)
    {
    }
};

/** @brief 先枚举成员，再读取本包唯一清单，完整消费有界数据区。
 * @param fd 借用的升级文件描述符；调用不关闭它，也不改变文件偏移。
 * @param offset 当前 tar 数据区起点，以升级文件开头为基准的字节偏移。
 * @param length 当前 tar 数据区字节数，必须大于零，不能包含下一子包。
 * @param package 清单输出，无清单旧包的 present 为 false。
 * @param info 当前包的成员信息。
 * @param error 失败对象与错误码。
 * @param tarExecutable tar 或 busybox 路径，产品使用默认值。
 * @param root 生产调用传安装根以检查现有别名；为空时仅做包内路径检查。
 * @return OK：读到合法清单或确认无清单；ERR_SYSTEM_UPGRADE：列表、提取或解析失败。
 * @note 调用进程须忽略 SIGPIPE；内部依次创建并回收 tar，单清单最多 4 MiB。 */
IpcRet_E package_read_manifest(int fd,
                               off_t offset,
                               int64_t length,
                               ManifestPackage_S &package,
                               PackageArchiveInfo_S &info,
                               UpgradeError_S &error,
                               const char *tarExecutable = "tar",
                               const std::string &root = "");

/** @brief 将已预检的 tar 数据区流式安装到指定根目录。
 * @param fd 借用的升级文件描述符，调用不关闭它，也不改变文件偏移。
 * @param offset tar 起点。
 * @param length tar 长度。
 * @param root 安装根。
 * @param error 失败对象与错误码。
 * @param tarExecutable tar 或 busybox 路径。
 * @return OK：限定数据区已全部送入且 tar 正常退出；ERR_SYSTEM_UPGRADE：读写、退出或超时失败。
 * @note 调用者先完成整包预检并忽略 SIGPIPE；直接覆盖目标文件，失败不回滚，也不重启。 */
IpcRet_E package_install_stream(int fd,
                                off_t offset,
                                int64_t length,
                                const std::string &root,
                                UpgradeError_S &error,
                                const char *tarExecutable = "tar");
