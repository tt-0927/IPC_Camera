/**
 * @FilePath     : manifest_manage.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-10-19 15:10:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-21 10:43:49
 * @Description  : 本次升级包清单解析、校验与网页清理
 */
#ifndef _UPGRADE_MANIFEST_MANAGE_H_
#define _UPGRADE_MANIFEST_MANAGE_H_

#include <map>
#include <string>
#include <vector>
#include "IpcRet.h"

/* 本次包的相对文件路径 → 64 位小写 SHA-256 文本；不存设备历史清单的并集。 */
typedef std::map<std::string, std::string> ManifestEntryMap_T;

/** @brief 一次升级共享的首个错误；恢复或写状态失败不覆盖原失败对象。 */
struct UpgradeError_S
{
    /* 空字符串表示尚无错误；非空后保留第一个失败文件或操作。 */
    std::string path;
    /* 系统错误码；tar 退出错误以独立日志说明。 */
    int code;
    /** @brief 建立尚未失败的结果。
     * @return {void} */
    UpgradeError_S() : code(0)
    {
    }
};

/** @brief 本次 tar 中的一份已解析清单；只有解析成功才将 present 置为 true。 */
struct ManifestPackage_S
{
    /* 无清单的旧包仍可安装，但不能据此清理网页。 */
    bool present;
    /* 仅包明确声明完整网页时允许清理。 */
    bool webFull;
    /* 来自文件名和 META 的包类型，只作内容描述，不用于查找设备旧清单。 */
    std::string scope;
    /* META 中的版本文字；版本相同也仍须校验文件内容。 */
    std::string version;
    /* memory: 本对象拥有路径与摘要，原始清单文本释放后仍可使用。 */
    ManifestEntryMap_T entries;
    /** @brief 默认按无清单且不允许网页清理初始化。
     * @return {void} */
    ManifestPackage_S() : present(false), webFull(false)
    {
    }
};

/** @brief 检查规范化后的包内相对路径。
 * @param path 不带 ./、前导或结尾 / 的路径。
 * @return true：路径无绝对形式、空段、点段或控制字符，且小于行长度上限。 */
bool manifest_safe_path(const std::string &path);

/** @brief 从清单文件名提取包类型。
 * @param name 清单文件名，不含目录。
 * @param scope 成功时输出类型。
 * @return true 表示名称合法。 */
bool manifest_scope_from_name(const std::string &name, std::string &scope);

/** @brief 解析从本次包取得的清单，错误时不返回部分清单。
 * @param raw 清单原文，最多 MANIFEST_FILE_MAX 字节。
 * @param name 本次包中的清单文件名。
 * @param package 成功时输出本包清单。
 * @param error 失败对象与错误码。
 * @return OK：输出本包清单；ERR_SYSTEM_UPGRADE：格式、型号或大小检查失败，package 保持空值。
 * @note 调用者必须先检查返回码；解析失败不能因为 present=false 而当作兼容旧包。 */
IpcRet_E manifest_parse_package(const std::string &raw, const std::string &name, ManifestPackage_S &package, UpgradeError_S &error);

/** @brief 校验本次包的安装结果，同版本重装也不能跳过。
 * @param root 安装根，产品使用 /，测试使用临时目录。
 * @param package 从本次包读取的清单。
 * @param error 失败对象与错误码。
 * @param webOnly true 时仅复核最终网页文件。
 * @return OK：所需文件均匹配或包无清单；ERR_SYSTEM_UPGRADE：读取或摘要校验失败。
 * @note 两个网络配置由升级流程恢复，跳过摘要；网页拒绝软链，非网页保留库软链兼容。 */
IpcRet_E manifest_verify_package(const std::string &root, const ManifestPackage_S &package, UpgradeError_S &error, bool webOnly = false);

/** @brief 删除完整网页包未再交付的旧网页，不读取历史清单。
 * @param root 安装根。
 * @param package 已校验的完整网页清单。
 * @param error 失败对象与错误码。
 * @return OK：清理完成或未声明完整网页；ERR_SYSTEM_UPGRADE：检查或删除失败，可能已删部分旧文件。
 * @note 调用前须确保整次安装及网络配置恢复成功；保留顶层 opt，不跨入非保留挂载点。 */
IpcRet_E manifest_cleanup_web_directory(const std::string &root, const ManifestPackage_S &package, UpgradeError_S &error);

/** @brief 解析本次包携带的废弃清理清单。
 * @param raw manifest_prune.txt 原文，最多 MANIFEST_FILE_MAX 字节。
 * @param paths 成功时输出相对路径列表。
 * @param error 失败对象与错误码。
 * @return OK：全部条目合法；ERR_SYSTEM_UPGRADE：格式或白名单外路径，paths 保持为空。
 * @note 条目只允许 opt/cam/lib/ 与 opt/cam/third-party/ 前缀，最多 256 条且不可重复；
 *       目录条目按递归删除执行。 */
IpcRet_E manifest_parse_prune(const std::string &raw, std::vector<std::string> &paths, UpgradeError_S &error);

/** @brief 删除旧版本废弃文件（库静态化残留、下线资源目录）。
 * @param root 安装根。
 * @param paths manifest_parse_prune 输出的合法条目。
 * @param error 失败对象与错误码。
 * @return OK：全部删除或条目本就不存在；ERR_SYSTEM_UPGRADE：删除失败，可能已删一部分。
 * @note 仅在整次安装与网络配置恢复成功后调用；不跟随软链，不跨入或删除挂载点。 */
IpcRet_E manifest_prune_legacy(const std::string &root, const std::vector<std::string> &paths, UpgradeError_S &error);

#endif
