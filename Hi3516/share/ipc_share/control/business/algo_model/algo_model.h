/**
 * @FilePath     : algo_model.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 14:05:42
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 算法模型运行时接口：预检、加载状态、事件开关映射
 *
 * 安装记录在 model_registry；这里只放“这次开机能不能加载”的运行状态，
 * 不落盘。
 */
#pragma once

#include <string>
#include <vector>

#include "event_define.h"
#include "IpcRet.h"
#include "path_define.h"

namespace AlgoModel
{
/* 算法创建实例前问“这个模型现在能不能加载” */
enum ReadyState_E
{
    kReady = 0,        /* 已安装且通过 manifest 校验 */
    kLegacyUnverified, /* 文件在，但大小或哈希与 manifest 不符（老固件带来的） */
    kMissing,          /* 清单里有这个模型，但设备上没有文件 */
    kChanging,         /* 正在安装或删除，不能创建新实例 */
    kIncompatible,     /* 注册表记录的安装状态与当前清单不兼容 */
};

/* 算法运行状态，只写内存 */
enum LoadState_E
{
    kLoadNotLoaded = 0, /* 开机后没有算法上报过加载结果 */
    kLoadLoading,       /* 算法正在创建实例 */
    kLoadRunning,       /* 实例已创建，事件可以上报 */
    kLoadFailed,        /* 加载失败，原因见 RuntimeState_S::errorCode */
};

struct MissingModel_S
{
    /* 清单里的模型文件名（不含扩展名），用于平台侧定位模型 */
    std::string modelId;
    /* 网页显示名，直接放进 7110 的缺失清单 */
    std::string displayName;
};

struct MissingList_S
{
    /* 本次新增事件缺依赖的模型；precheck() 每次先清空再填 */
    std::vector<MissingModel_S> models;
};

struct RuntimeState_S
{
    /* LoadState_E 的取值；0 表示开机后从未上报过 */
    int loadState;
    /* IpcRet_E 负值；只有 loadState 为 kLoadFailed 时有意义，其余情况为 0 */
    int errorCode;
};

/**
 * @brief   : 查询某个事件在启用状态位图中是否打开
 * @param    {const Event::SmartEventEnableStatus_S &} status：整包事件开关
 * @param    {int} eventValue：Event::Type 枚举值
 * @return   {bool} true：已启用，false：未启用或该事件不在支持列表内
 * @note    : 只是读位图，不检查模型是否安装；依赖模型的事件由 precheck() 另行校验。
 */
bool isEventEnabled(const Event::SmartEventEnableStatus_S &status, int eventValue);

/**
 * @brief   : 修改某个事件在启用状态位图中的开关
 * @param    {Event::SmartEventEnableStatus_S &} status：待修改的整包开关
 * @param    {int} eventValue：Event::Type 枚举值
 * @param    {bool} enabled：目标开关状态
 * @return   {bool} true：已写入，false：未知事件，status 不变
 */
bool setEventEnabled(Event::SmartEventEnableStatus_S &status, int eventValue, bool enabled);

/**
 * @brief   : 保存事件配置前检查新增开启的事件有没有可用模型
 * @param    {const Event::SmartEventEnableStatus_S &} oldSt：当前生效的事件开关
 * @param    {const Event::SmartEventEnableStatus_S &} newSt：本次要保存的事件开关
 * @param    {MissingList_S &} missing：输出参数，先清空，再填入缺失模型
 * @return   {int} OK：可以保存；ERR_MODEL_MISSING：缺模型，整包拒绝；ERR_MODEL_NOT_READY：目录未注入
 * @note    : 只检查从关到开的增量；已经开着的事件不重复要求模型。目录未注入时
 *            按接线错误拒绝，不能当成“没有模型依赖”放行。
 */
int precheck(const Event::SmartEventEnableStatus_S &oldSt, const Event::SmartEventEnableStatus_S &newSt, MissingList_S &missing);

/**
 * @brief   : 算法创建实例前查询模型的安装状态
 * @param    {const char *} modelId：清单里的模型文件名，可为 NULL
 * @return   {ReadyState_E} kReady 和 kLegacyUnverified 都允许创建；NULL 当 kMissing
 * @note    : 会读注册表和本次扫描的乐观放行结果，不加持久化副作用。
 */
ReadyState_E getLoadState(const char *modelId);

/**
 * @brief   : 算法把实例加载结果写回共享层
 * @param    {const char *} modelId：清单里的模型文件名，NULL 时直接返回
 * @param    {LoadState_E} state：本次加载结果
 * @param    {int} errorCode：state 为 kLoadFailed 时记录的 IpcRet_E 负值，其余状态忽略
 * @return   {void}
 * @note    : 只写内存，不落盘；7110 读到的是最后一次上报结果。
 */
void reportLoadResult(const char *modelId, LoadState_E state, int errorCode);

/**
 * @brief   : 查询算法运行状态，供 7110 组装响应
 * @param    {const char *} modelId：清单里的模型文件名
 * @param    {RuntimeState_S *} out：输出参数，未上报过时填“未加载、无错误”
 * @return   {bool} true：查询完成（包括从未上报的情况），false：入参为空
 */
bool getRuntimeState(const char *modelId, RuntimeState_S *out);
}
