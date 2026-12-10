/**
 * @FilePath     : timezone_runtime.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-06-05 10:08:32
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-06-05 15:51:28
 * @Description  : 进程时区运行时管理
 */

#include "timezone_runtime.h"

#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "dlog.h"
#include "path_define.h"

namespace
{
/* 时区配置文件路径，和启动脚本保持一致 */
const char *TIMEZONE_CONFIG_FILE = CAM_PATH "shell/timezone.conf";

/* 默认 POSIX 时区，CST-8 表示 UTC+8 */
const char *DEFAULT_POSIX_TIMEZONE = "CST-8";

/**
 * @brief   : 去掉字符串首尾空白字符
 * @param   {std::string} strValue：原始字符串
 * @return  {std::string} 去掉首尾空白后的字符串
 */
std::string trim_string(const std::string &strValue)
{
    const std::string strBlank = " \t\r\n";
    const size_t nBegin = strValue.find_first_not_of(strBlank);
    if (nBegin == std::string::npos)
    {
        return "";
    }

    const size_t nEnd = strValue.find_last_not_of(strBlank);
    return strValue.substr(nBegin, nEnd - nBegin + 1);
}

} // namespace

namespace TimezoneRuntime_NS
{
const char *get_default_timezone()
{
    return DEFAULT_POSIX_TIMEZONE;
}

const char *to_posix_timezone(int nTimeZone)
{
    switch (nTimeZone)
    {
    case -12:
        return "GMT+12";
    case -11:
        return "GMT+11";
    case -10:
        return "GMT+10";
    case -9:
        return "GMT+9";
    case -8:
        return "GMT+8";
    case -7:
        return "GMT+7";
    case -6:
        return "GMT+6";
    case -5:
        return "GMT+5";
    case -4:
        return "GMT+4";
    case -3:
        return "GMT+3";
    case -2:
        return "GMT+2";
    case -1:
        return "GMT+1";
    case 0:
        return "GMT0";
    case 1:
        return "GMT-1";
    case 2:
        return "GMT-2";
    case 3:
        return "GMT-3";
    case 4:
        return "GMT-4";
    case 5:
        return "GMT-5";
    case 6:
        return "GMT-6";
    case 7:
        return "GMT-7";
    case 8:
        return "CST-8";
    case 9:
        return "JST-9";
    case 10:
        return "GMT-10";
    case 11:
        return "GMT-11";
    case 12:
        return "GMT-12";
    case 13:
        return "GMT-13";
    default:
        dlog_warn("未知时区枚举:%d, 使用默认时区:%s", nTimeZone, DEFAULT_POSIX_TIMEZONE);
        return DEFAULT_POSIX_TIMEZONE;
    }
}

IpcRet_E read_timezone_config(std::string &strTimezone)
{
    std::ifstream stFile(TIMEZONE_CONFIG_FILE);
    if (!stFile.is_open())
    {
        strTimezone = DEFAULT_POSIX_TIMEZONE;
        dlog_debug("时区配置文件[%s]不存在, 使用默认时区:%s", TIMEZONE_CONFIG_FILE, strTimezone.c_str());
        return ERR;
    }

    std::ostringstream stBuffer;
    stBuffer << stFile.rdbuf();
    strTimezone = trim_string(stBuffer.str());
    if (strTimezone.empty())
    {
        strTimezone = DEFAULT_POSIX_TIMEZONE;
        dlog_debug("时区配置文件[%s]内容为空, 使用默认时区:%s", TIMEZONE_CONFIG_FILE, strTimezone.c_str());
        return ERR;
    }

    dlog_debug("读取时区配置文件[%s]成功, 时区:%s", TIMEZONE_CONFIG_FILE, strTimezone.c_str());
    return OK;
}

IpcRet_E write_timezone_config(const std::string &strTimezone)
{
    const std::string strCommand = "mkdir -p " CAM_PATH "shell";
    const int nMkdirRet = system(strCommand.c_str());
    if (nMkdirRet != OK)
    {
        dlog_error("创建时区配置目录失败, 命令返回:%d", nMkdirRet);
        return ERR;
    }

    std::ofstream stFile(TIMEZONE_CONFIG_FILE, std::ios::trunc);
    if (!stFile.is_open())
    {
        dlog_error("打开时区配置文件[%s]失败:%s", TIMEZONE_CONFIG_FILE, strerror(errno));
        return ERR;
    }

    stFile << strTimezone << std::endl;
    if (!stFile.good())
    {
        dlog_error("写入时区配置文件[%s]失败", TIMEZONE_CONFIG_FILE);
        return ERR;
    }

    dlog_debug("写入时区配置文件[%s]成功, 时区:%s", TIMEZONE_CONFIG_FILE, strTimezone.c_str());
    return OK;
}

IpcRet_E reload_timezone(const std::string &strProcessName, const std::string &strReason)
{
    std::string strTimezone;
    IpcRet_E enRet = read_timezone_config(strTimezone);
    if (enRet != OK)
    {
        dlog_debug("进程[%s]读取时区配置失败, 原因[%s], 使用默认时区:%s",
                   strProcessName.c_str(), strReason.c_str(), strTimezone.c_str());
    }

    const char *pOldTimezone = getenv("TZ");
    dlog_debug("进程[%s]刷新时区, 原因[%s], 旧时区:%s, 新时区:%s",
               strProcessName.c_str(), strReason.c_str(), pOldTimezone ? pOldTimezone : "", strTimezone.c_str());

    if (setenv("TZ", strTimezone.c_str(), 1) != OK)
    {
        dlog_error("进程[%s]设置TZ失败:%s", strProcessName.c_str(), strerror(errno));
        return ERR;
    }

    tzset();
    const char *pCurrentTimezone = getenv("TZ");
    dlog_debug("进程[%s]刷新时区完成, 当前TZ:%s", strProcessName.c_str(),
               pCurrentTimezone ? pCurrentTimezone : "");
    return OK;
}

IpcRet_E init_timezone_runtime(const std::string &strProcessName)
{
    /* 启动时按配置初始化一次；运行中的时区变化由控制通道的 AC_RELOAD_TIMEZONE 触发重载 */
    IpcRet_E enRet = reload_timezone(strProcessName, "init");
    dlog_debug("进程[%s]时区运行时初始化完成", strProcessName.c_str());
    return enRet;
}

} // namespace TimezoneRuntime_NS
