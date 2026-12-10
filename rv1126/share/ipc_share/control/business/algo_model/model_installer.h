/**
 * @FilePath     : model_installer.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型安装与删除（.new / .bak / 事务记录，经得起断电）
 *
 * 安装输入是已经解密并通过包头核对的明文文件；这里再按固件 manifest 算一次
 * SHA-256，然后走事务替换。启动时调用 recoverFor() 处理未完成事务。
 */
#pragma once

#include <string>

#include "model_registry.h"

namespace AlgoModel_NS
{
struct ModelInstallRequest_S
{
    /* 清单里的模型文件名，写入注册表和事务记录 */
    std::string modelId;
    std::string plainPath;   /* 待安装的明文文件（.staging 下的 .part） */
    std::string installPath; /* 目标绝对路径，来自固件 manifest */
    /* 固件 manifest 里的明文字节数；与文件实际大小不符时拒绝安装 */
    unsigned long long expectedSizeBytes;
    /* 固件 manifest 里的明文 SHA-256，64 位小写十六进制 */
    std::string expectedSha256;
    std::string source; /* firmware / download / import */
};

/**
 * @brief 负责把校验收通过的明文模型换到安装路径，并维护注册表。
 *
 * 安装期间靠同目录的 .txn 记录和 .bak 备份，断电后由 recoverFor() 判断该保留
 * 新文件还是回滚。类本身不加锁，调用方必须串行调用同一 installPath 上的安装、
 * 删除和恢复。
 */
class CModelInstaller
{
public:
    /**
     * @brief   : 绑定安装记录使用的注册表
     * @param    {CModelRegistry &} registry：注册表单例，引用必须在安装器生命周期内有效
     * @return   {void}
     * @note    : 只保存引用，不加载注册表；加载由 CModelManager::init() 完成。
     */
    explicit CModelInstaller(CModelRegistry &registry);

    /**
     * @brief   : 校验明文文件并原子替换到安装路径
     * @param    {const ModelInstallRequest_S &} request：模型名、明文路径、目标路径和 manifest 期望值
     * @return   {int} OK：安装并更新注册表成功；ERR_PARAM/ERR_MODEL_IO/ERR_MODEL_VERIFY 等失败码，失败时旧文件和注册表保持原样
     * @note    : 校验顺序是大小、SHA-256、写 .new、写事务、换位、写注册表；任一步失败
     *            都回滚。调用方必须已把模型标成“变更中”，避免并发预检放行。
     */
    int install(const ModelInstallRequest_S &request);

    /**
     * @brief   : 删除模型文件并从注册表移除记录
     * @param    {const char *} modelId：清单里的模型文件名
     * @param    {const char *} installPath：模型文件的绝对路径
     * @return   {int} OK：已删除；ERR_PARAM：入参为空；ERR_MODEL_IO：改名或写注册表失败
     * @note    : 先把文件改名成 .bak，注册表保存成功后才真正删除；保存失败会把文件改回来。
     */
    int remove(const char *modelId, const char *installPath);

    /**
     * @brief   : 启动时处理某个安装路径上未完成的事务
     * @param    {const char *} installPath：模型文件的绝对路径
     * @return   {int} OK：已恢复或不需要恢复；ERR_MODEL_IO/ERR_MODEL_FORMAT：事务记录读不了或已损坏
     * @note    : 必须在任何算法加载模型前调用。判断依据是注册表里的记录：注册表已是
     *            新记录就保留新文件，否则恢复 .bak。身份无法确认的文件直接删除。
     */
    int recoverFor(const char *installPath);

private:
    int copySynced(const std::string &src, const std::string &dst, unsigned long long expectedSize) const;
    int writeTxn(const std::string &txnPath,
                 const std::string &modelId,
                 const std::string &installPath,
                 unsigned long long newSize,
                 const std::string &newSha256,
                 bool hadOld) const;
    void rollback(const std::string &installPath) const;

    /* memory: 非拥有引用，注册表单例的生命周期覆盖安装器 */
    CModelRegistry &m_registry;
};
}
