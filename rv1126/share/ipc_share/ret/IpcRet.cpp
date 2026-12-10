/**
 * @FilePath     : IpcRet.cpp
 * @Author       : zhouzirui
 * @Date         : 2025-03-17 19:33:58
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 公共返回码
 */

#include "IpcRet.h"

#include <string>

/* 返回字符串的共享缓冲；非线程安全，只在 to_string 的紧邻调用者里有效 */
static std::string gs_dict;


const char* to_string(IpcRet_E code)
{
    switch (code)
    {
        case IpcRet_E::OK:
            gs_dict = "执行成功";
            break;
        case IpcRet_E::ERR:
            gs_dict = "执行失败";
            break;
        case IpcRet_E::ERR_PARAM:
            gs_dict = "参数错误";
            break;
        case IpcRet_E::ERR_UNINIT:
            gs_dict = "未初始化";
            break;
        case IpcRet_E::ERR_SEND:
            gs_dict = "发送失败";
            break;
        case IpcRet_E::ERR_UNSUPPORT:
            gs_dict = "功能不支持";
            break;
        case IpcRet_E::ERR_USER_NOT_EXIST:
            gs_dict = "用户不存在";
            break;
        case IpcRet_E::ERR_PASSWORD_WRONG:
            gs_dict = "密码错误";
            break;
        case IpcRet_E::ERR_FILE_ERR:
            gs_dict = "文件错误";
            break;
        case IpcRet_E::ERR_WEB_PORT_MAP_REPEAT:
            gs_dict = "外部端口重复，同一外部端口只能映射一个内部服务";
            break;
        case IpcRet_E::ERR_MODEL_NOT_READY:
            gs_dict = "模型服务未就绪或目录未注入";
            break;
        case IpcRet_E::ERR_MODEL_UNKNOWN:
            gs_dict = "模型不存在";
            break;
        case IpcRet_E::ERR_MODEL_MISSING:
            gs_dict = "缺少模型依赖";
            break;
        case IpcRet_E::ERR_MODEL_IN_USE:
            gs_dict = "模型正在被启用的或运行中的事件使用";
            break;
        case IpcRet_E::ERR_MODEL_TASK_BUSY:
            gs_dict = "已有模型任务在执行";
            break;
        case IpcRet_E::ERR_MODEL_TASK_NOT_FOUND:
            gs_dict = "模型任务不存在";
            break;
        case IpcRet_E::ERR_MODEL_SPACE:
            gs_dict = "存储空间不足";
            break;
        case IpcRet_E::ERR_MODEL_VERIFY:
            gs_dict = "模型校验失败，文件大小或哈希不符";
            break;
        case IpcRet_E::ERR_MODEL_FORMAT:
            gs_dict = "模型包格式错误或模型不支持";
            break;
        case IpcRet_E::ERR_MODEL_IO:
            gs_dict = "模型文件读写失败";
            break;
        case IpcRet_E::ERR_MODEL_BUILTIN:
            gs_dict = "内置模型不允许删除";
            break;
        case IpcRet_E::ERR_PLATFORM_TOKEN:
            gs_dict = "运维平台登录失效";
            break;
        case IpcRet_E::ERR_PLATFORM_NO_PACKAGE:
            gs_dict = "平台上没有匹配的模型包";
            break;
        default:
            gs_dict = "未知错误";
            break;
    }
    return gs_dict.c_str();
}
