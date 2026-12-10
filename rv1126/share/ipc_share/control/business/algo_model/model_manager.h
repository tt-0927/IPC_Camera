/**
 * @FilePath     : model_manager.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型管理器：注册表、安装事务、启动扫描的入口
 *
 * 这里只做步骤 2 需要的注册、安装、删除和暂存清理；上传与下载接线、
 * 预检和加载状态在后续步骤接入。
 */
#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>

#include "algo_model.h"
#include "algo_model_catalog.h"
#include "model_installer.h"
#include "model_registry.h"

namespace AlgoModel_NS
{
/**
 * @brief 模型文件和注册表的统一入口，进程内单例。
 *
 * 安装、删除和启动扫描都从这里发起；错误码沿用 IpcRet_E。启动扫描跑在
 * detach 的工作线程里，单例不会析构，所以线程无需 join。
 */
class CModelManager
{
public:
    /**
     * @brief   : 获取进程内唯一的模型管理器
     * @return   {CModelManager &} 单例引用，首次调用时构造
     */
    static CModelManager &instance();

    /**
     * @brief   : 加载注册表、恢复未完成事务并清空暂存目录
     * @param    {const char *} registryPath：注册表 JSON 路径
     * @param    {const char *} stagingDir：上传暂存目录，可为 NULL 表示不清理
     * @return   {int} OK：可用；ERR_MODEL_NOT_READY：模型目录还没注入；其他：注册表加载失败
     * @note    : 必须在 ControlManage::init() 里、任何模型任务之前调用。注册表损坏时
     *            保留原文件并返回错误，不自动加载或删除模型。
     */
    int init(const char *registryPath, const char *stagingDir);

    /**
     * @brief   : 用清单里的期望值安装一个已解密的明文模型
     * @param    {const char *} modelId：清单里的模型文件名
     * @param    {const char *} plainPath：明文文件路径
     * @param    {const char *} source：来源标记 firmware/download/import，可为 NULL
     * @return   {int} OK：安装成功；ERR_MODEL_UNKNOWN：清单里没有这个模型；其他：安装失败码
     * @note    : 期望大小和哈希取自注入的清单，调用方不能另传一套。
     */
    int installFromFile(const char *modelId, const char *plainPath, const char *source);

    /**
     * @brief   : 删除模型文件和注册表记录
     * @param    {const char *} modelId：清单里的模型文件名
     * @return   {int} OK：已删除；ERR_MODEL_UNKNOWN：清单里没有这个模型；其他：删除失败码
     * @note    : 调用前必须已确认模型没有被启用的事件或运行中的实例占用。
     */
    int removeModel(const char *modelId);

    /**
     * @brief   : 删除暂存目录下的所有普通文件
     * @return   {int} 固定返回 OK；目录不存在也视为没有残留
     * @note    : 任务状态不跨重启保留，开机清掉上次中断留下的 .part 文件。
     */
    int cleanupStaging();

    /**
     * @brief   : 查询注册表里某个模型的安装记录
     * @param    {const char *} modelId：清单里的模型文件名
     * @param    {ModelRecord_S *} out：输出参数，可为 NULL 表示只判存在
     * @return   {bool} true：记录存在，false：没有记录或 modelId 为空
     */
    bool getRecord(const char *modelId, ModelRecord_S *out) const;

    /**
     * @brief   : 启动后台扫描，核对磁盘上的模型与清单是否一致
     * @return   {int} OK：已启动或已在扫描；本函数不返回扫描结果
     * @note    : 扫描在工作线程里跑，不阻塞 ControlManage::init()；重复调用只启动一次。
     */
    int startScan();

    /**
     * @brief   : 查询扫描是否还在进行
     * @return   {bool} true：扫描未结束，此时预检会对文件在且大小一致的模型乐观放行
     */
    bool scanning() const;

    /**
     * @brief   : 注册扫描完成回调
     * @param    {std::function<void()>} callback：扫描结束后调用，可为空函数
     * @return   {void}
     * @note    : 回调在扫描线程里、模型状态锁之外执行；实现里不要再长时间持锁。
     */
    void setScanCompleteCallback(std::function<void()> callback);

    /**
     * @brief   : 标记模型正在安装或删除
     * @param    {const char *} modelId：清单里的模型文件名
     * @param    {bool} changing：true 开始变更，false 变更结束
     * @return   {void}
     * @note    : 只写内存。安装或删除发起前置 true，无论成功失败都要在结束时置 false。
     */
    void markChanging(const char *modelId, bool changing);

    /**
     * @brief   : 综合注册表和扫描状态，判断模型现在能不能创建实例
     * @param    {const char *} modelId：清单里的模型文件名
     * @return   {ReadyState_E} READY/LEGACY_UNVERIFIED 允许创建，其余拒绝
     * @note    : 先看“变更中”标记，再看注册表记录；扫描期间文件在且大小一致时乐观放行。
     */
    ReadyState_E queryReadyState(const char *modelId);

    /**
     * @brief   : 查询模型是否处于安装或删除过程中
     * @param    {const char *} modelId：清单里的模型文件名
     * @return   {bool} true：变更中，7110 应显示 changing
     */
    bool isChanging(const char *modelId) const;

private:
    CModelManager();
    CModelManager(const CModelManager &) = delete;
    CModelManager &operator=(const CModelManager &) = delete;

    const ModelEntry_S *findEntry(const char *modelId) const;
    void runScan();

    /* memory: 非拥有引用，注册表单例的生命周期覆盖本对象 */
    CModelRegistry &m_registry;
    CModelInstaller m_installer;
    /* 上传暂存目录；init() 传入，空串表示不清理 */
    std::string m_strStagingDir;
    /* lock: 保护 m_setChanging、m_scanCallback，以及扫描和 getRecord() 的注册表读取；安装/删除的写入不经过它 */
    mutable std::mutex m_stateMutex;
    /* 扫描线程是否还在跑；由工作线程在结束时置回 false */
    std::atomic<bool> m_bScanning;
    /* 正在安装或删除的模型名，避免预检和 creator 在换文件期间放行 */
    std::set<std::string> m_setChanging;
    /* 扫描完成回调；在 m_stateMutex 锁外执行 */
    std::function<void()> m_scanCallback;
};
}
