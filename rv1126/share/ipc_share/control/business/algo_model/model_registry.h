/**
 * @FilePath     : model_registry.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型安装注册表（只保存跨重启有效的信息）
 *
 * 运行状态（下载中、运行中、加载失败）只放内存，不进这里。注册表损坏时保留
 * 原文件并置“待恢复”，不自动加载或删除模型。
 */
#pragma once

#include <stddef.h>
#include <string>
#include <vector>

namespace AlgoModel_NS
{
enum ModelInstallState_E
{
    INSTALL_VERIFIED = 0,     /* 与固件 manifest 的大小和哈希一致 */
    INSTALL_LEGACY_UNVERIFIED, /* 文件在，但身份未核验（老固件带来的） */
    INSTALL_INCOMPATIBLE,     /* 文件与 manifest 不兼容 */
};

struct ModelRecord_S
{
    /* 清单里的模型文件名，注册表内唯一 */
    std::string modelId;
    /* 已安装文件的字节数，用于启动扫描时快速比对 */
    unsigned long long sizeBytes;
    /* 已安装文件的 SHA-256，64 位小写十六进制 */
    std::string sha256Hex;
    /* ModelInstallState_E 的取值；写 JSON 时按数字保存 */
    int state;
    std::string source;          /* firmware / download / import */
    unsigned long long mtimeSec; /* 已核验模型的文件修改时间，0 表示未知 */
};

/**
 * @brief 模型安装记录的持久化仓库，进程内单例。
 *
 * 只保存跨重启有效的字段；运行状态由 algo_model 单独放在内存里。类本身不加锁，
 * 多线程访问要由调用方自己串行化。
 */
class CModelRegistry
{
public:
    /**
     * @brief   : 获取进程内唯一的注册表
     * @return   {CModelRegistry &} 单例引用，首次调用时构造
     */
    static CModelRegistry &instance();

    /**
     * @brief   : 从 JSON 文件加载安装记录
     * @param    {const char *} path：注册表路径，后续 save() 也写这个文件
     * @return   {int} OK：文件不存在也按空注册表成功返回；ERR_MODEL_FORMAT：文件损坏或超限；ERR_MODEL_IO：读失败
     * @note    : 加载失败时保留原文件，并把 recoveryNeeded() 置 true；内存记录清空，
     *            调用方不得继续按旧记录安装或加载模型。
     */
    int load(const char *path);

    /**
     * @brief   : 把当前记录原子写回 load() 记下的路径
     * @return   {int} OK：已落盘；ERR_UNINIT：还没 load 过；ERR_MODEL_FORMAT：超过文件上限；ERR_MODEL_IO：写失败
     * @note    : 先写 .tmp 并 fsync，再 rename 覆盖，最后 fsync 目录；失败会删掉 .tmp，
     *            原注册表不变。
     */
    int save();

    /**
     * @brief   : 查询一个模型的安装记录
     * @param    {const char *} modelId：清单里的模型文件名
     * @param    {ModelRecord_S *} out：输出参数，可为 NULL 表示只判存在
     * @return   {bool} true：记录存在
     */
    bool find(const char *modelId, ModelRecord_S *out) const;

    /**
     * @brief   : 新增或覆盖一条安装记录，只改内存
     * @param    {const ModelRecord_S &} record：要写入的完整记录
     * @return   {int} 固定返回 OK
     * @note    : 不落盘，调用方需要另行 save()。
     */
    int upsert(const ModelRecord_S &record);

    /**
     * @brief   : 删除一条安装记录，只改内存
     * @param    {const char *} modelId：清单里的模型文件名
     * @return   {int} OK：已删除；ERR_NOT_EXIST：没有这条记录；ERR_PARAM：modelId 为空
     */
    int erase(const char *modelId);

    /* 最近一次 load() 是否判定文件损坏，需要人工恢复 */
    bool recoveryNeeded() const;
    /* 当前内存里的记录条数 */
    size_t count() const;
    /* 最近一次 load() 记下的路径，未加载时为空串 */
    const char *path() const;

    /* 注册表文件上限；超过就拒绝加载或保存，避免异常文件占满内存 */
    static const size_t MAX_FILE_BYTES = 64 * 1024;

private:
    CModelRegistry();
    CModelRegistry(const CModelRegistry &) = delete;
    CModelRegistry &operator=(const CModelRegistry &) = delete;

    /* load() 记下的注册表路径；save() 写到这个位置，空串表示还没加载 */
    std::string m_strPath;
    /* 内存中的安装记录；每次 save() 整体序列化，顺序不加保证 */
    std::vector<ModelRecord_S> m_vecRecords;
    /* load() 判定文件损坏后置 true，直到下一次 load() 成功 */
    bool m_bRecoveryNeeded;
};
}
