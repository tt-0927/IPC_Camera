/**
 * @FilePath     : websocket_model_hooks.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 14:05:36
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:40:00
 * @Description  : 模型上传回调的进程级注册表实现
 */

#include "websocket_model_hooks.h"

namespace
{
/* 进程级回调表；只在启动阶段写入、之后只读，因此不加锁。 */
Net::ModelUploadHooks_S g_hooks;
}

namespace Net
{
void set_model_upload_hooks(const ModelUploadHooks_S &hooks)
{
    g_hooks = hooks;
}

const ModelUploadHooks_S *model_upload_hooks()
{
    return &g_hooks;
}
}
