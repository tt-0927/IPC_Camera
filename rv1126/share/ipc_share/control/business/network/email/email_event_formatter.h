/**
 * @FilePath     : email_event_formatter.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-09
 * @Description  : 事件邮件标题与正文格式器，按设备语言生成统一版式
 */

#pragma once

#include <string>
#include <utility>
#include <vector>

#include "network_define.h"
#include "system_define.h"

namespace Network
{

class CEmailEventFormatter
{
public:
    /**
     * @brief 填充单事件邮件
     * @param stInfo 待填充的邮件内容
     * @param enLanguage 设备语言
     * @param strEventName 已翻译的事件名
     * @param llEventTimestamp 事件时间戳，毫秒；<=0 时取当前时间
     */
    static void fill_event(EmailEventInfo_S &stInfo,
                           System::Language_E enLanguage,
                           const std::string &strEventName,
                           long long llEventTimestamp);

    /**
     * @brief 填充合并邮件：事件分条列出，设备信息只出现一次
     * @param vecEvents 事件名与事件时间（已去重，时间格式 YYYY-MM-DD HH:MM:SS）
     */
    static void fill_merged(EmailEventInfo_S &stInfo,
                            System::Language_E enLanguage,
                            const std::vector<std::pair<std::string, std::string>> &vecEvents);

    /**
     * @brief 填充测试邮件
     */
    static void fill_test(EmailEventInfo_S &stInfo, System::Language_E enLanguage);
};

} // namespace Network
