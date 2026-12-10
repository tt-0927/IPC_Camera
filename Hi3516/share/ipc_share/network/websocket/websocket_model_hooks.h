/**
 * @FilePath     : websocket_model_hooks.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 14:05:36
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:40:00
 * @Description  : 模型上传与业务层的回调接口。network 层不 include business 层，
 *                 WsUpload 只调用这里注册的函数，具体实现在模型管理器里注册。
 */
#pragma once

#include <functional>
#include <string>

namespace Net
{
struct ModelUploadHooks_S
{
    /* 核对凭证并返回暂存路径、模型 ID、明文大小；非 0 表示拒绝 */
    std::function<int(const std::string &taskId, const std::string &token,
                      unsigned long long size, std::string *stagingPath,
                      std::string *modelId, unsigned long long *plainSize)>
        begin;
    /* 已解出并写入暂存文件的明文字节数 */
    std::function<void(const std::string &taskId, unsigned long long written)> progress;
    /* 密文收齐且暂存已刷新；业务层在这里把路径交给安装线程 */
    std::function<void(const std::string &taskId)> finished;
    /* 解密或写盘失败；暂存已由会话删除，业务层只需上报错误 */
    std::function<void(const std::string &taskId, int errorCode, const std::string &message)> failed;
};

/**
 * @brief  注册模型上传回调
 * @param  hooks 业务层实现的四个回调，整体拷贝保存
 * @return {void}
 * @note   必须在任何模型上传连接建立前调用（进程启动阶段）；
 *         未注册时上传会话 begin() 返回 ERR_MODEL_TASK_NOT_FOUND。
 */
void set_model_upload_hooks(const ModelUploadHooks_S &hooks);
/**
 * @brief  取当前注册的回调集合
 * @return {const ModelUploadHooks_S *} 始终非空；未注册时各 function 为空
 * @note   返回进程级静态对象的指针，生命周期到进程结束，调用方不得释放。
 */
const ModelUploadHooks_S *model_upload_hooks();
}
