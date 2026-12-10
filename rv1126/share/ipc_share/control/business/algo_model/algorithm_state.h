/**
 * @FilePath     : algorithm_state.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-03 09:30:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-03 09:30:00
 * @Description  : 按事件/算法记录安装状态，支持同一模型被多个算法共用时独立下载与删除
 */
#pragma once

#include <mutex>
#include <string>
#include <vector>

namespace AlgoModel_NS
{
/* 一行算法安装记录；event 是事件枚举值，modelId 是它依赖的模型 */
struct AlgorithmInstallRecord_S
{
    /* 事件枚举值，例如 15 表示徘徊侦测 */
    unsigned int event;
    /* 该事件依赖的模型 ID */
    std::string modelId;
    /* 用户是否已下载/打开该算法；模型文件是否存在由注册表另行校正 */
    bool installed;
};

/**
 * @brief 算法安装状态的持久化管理器，进程内单例。
 * @note  只负责状态文件的读写和内存记录；模型文件与注册表仍由 CModelManager 管理。
 *        所有方法内部加锁，不依赖任务管理器的锁。
 */
class CAlgorithmState
{
public:
    /**
     * @brief   : 获取进程内唯一实例
     * @return   {CAlgorithmState &} 单例引用
     */
    static CAlgorithmState &instance();

    /**
     * @brief   : 加载状态文件
     * @param    {const char *} path 状态文件路径
     * @param    {bool *} fileExisted 输出：true 表示文件存在且格式合法；false 表示缺失或损坏
     * @return   {int} OK 成功；ERR_MODEL_IO 读取失败；ERR_MODEL_FORMAT 格式错误
     * @note    文件缺失或损坏时内存清空，调用方应按已安装模型回填后再 replaceAll。
     */
    int init(const char *path, bool *fileExisted);

    /**
     * @brief   : 查询某算法是否已安装
     * @param    {unsigned int} event 事件枚举值
     * @param    {const char *} modelId 模型 ID
     * @return   {bool} true 已安装；false 未记录或未安装
     */
    bool isInstalled(unsigned int event, const char *modelId) const;

    /**
     * @brief   : 判断是否已有该算法的记录（不关心 installed 值）
     * @param    {unsigned int} event 事件枚举值
     * @param    {const char *} modelId 模型 ID
     * @return   {bool} true 已有记录
     */
    bool contains(unsigned int event, const char *modelId) const;

    /**
     * @brief   : 设置某算法的安装状态并写盘
     * @param    {unsigned int} event 事件枚举值
     * @param    {const char *} modelId 模型 ID
     * @param    {bool} installed 目标状态
     * @return   {int} OK 成功；ERR_MODEL_IO 写盘失败
     */
    int setInstalled(unsigned int event, const char *modelId, bool installed);

    /**
     * @brief   : 判断某模型是否还有已安装的算法
     * @param    {const char *} modelId 模型 ID
     * @return   {bool} true 至少一行 installed=true
     */
    bool hasInstalledForModel(const char *modelId) const;

    /**
     * @brief   : 判断除指定事件外，某模型是否还有其他已安装算法
     * @param    {unsigned int} event 要排除的事件
     * @param    {const char *} modelId 模型 ID
     * @return   {bool} true 还有别的已安装算法
     */
    bool hasOtherInstalled(unsigned int event, const char *modelId) const;

    /**
     * @brief   : 清空某模型的全部算法记录并写盘
     * @param    {const char *} modelId 模型 ID
     * @return   {int} OK 成功；ERR_MODEL_IO 写盘失败
     */
    int clearModel(const char *modelId);

    /**
     * @brief   : 用一组记录整体替换当前状态并写盘
     * @param    {const std::vector<AlgorithmInstallRecord_S> &} records 新记录
     * @return   {int} OK 成功；ERR_MODEL_IO 写盘失败
     * @note    用于启动迁移和校正，只写一次盘。
     */
    int replaceAll(const std::vector<AlgorithmInstallRecord_S> &records);

    /**
     * @brief   : 取当前全部记录的副本
     * @return   {std::vector<AlgorithmInstallRecord_S>} 记录快照
     */
    std::vector<AlgorithmInstallRecord_S> snapshot() const;

private:
    CAlgorithmState();
    CAlgorithmState(const CAlgorithmState &) = delete;
    CAlgorithmState &operator=(const CAlgorithmState &) = delete;

    int saveLocked();
    static int findLocked(const std::vector<AlgorithmInstallRecord_S> &records,
                          unsigned int event, const char *modelId);

    /* lock: 保护 m_vecRecords、m_strPath 和 m_bLoaded */
    mutable std::mutex m_mutex;
    /* 状态文件路径 */
    std::string m_strPath;
    /* 内存中的算法记录 */
    std::vector<AlgorithmInstallRecord_S> m_vecRecords;
    /* 是否已经加载过状态文件 */
    bool m_bLoaded;
};
}
