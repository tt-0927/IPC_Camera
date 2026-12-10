/**
 * @FilePath     : email_event_formatter.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-09
 * @Description  : 事件邮件标题与正文格式器实现
 */

#include "email_event_formatter.h"

#include <sstream>

#include "osd_configure.h"
#include "system_manage.h"
#include "time_utils.h"

namespace
{

const char *const ZH_HEADER = "本邮件由 IPC 自动生成。";
const char *const EN_HEADER = "This is an automatically generated e-mail from your IPC.";

bool is_english(System::Language_E enLanguage)
{
    return System::Language_E::ENGLISH == enLanguage;
}

std::string format_event_time(long long llTimestampMs)
{
    if (llTimestampMs <= 0)
    {
        return TimeUtils_NS::get_currentDateAndTimeNoT();
    }

    return TimeUtils_NS::timestamp_to_date(llTimestampMs) + " " + TimeUtils_NS::timestamp_to_time(llTimestampMs);
}

std::string get_device_name()
{
    System::DeviceInfo_S stDeviceInfo;
    if (SystemManage::instance()->get_device_info(stDeviceInfo) == 0 && !stDeviceInfo.deviceName.empty())
    {
        return stDeviceInfo.deviceName;
    }

    return "IPC";
}

std::string get_channel_name(const std::string &strDeviceName)
{
    Osd::OsdConfig_S stOsdConfig;
    if (COsdConfigure::instance()->get_osd_config(stOsdConfig) == OK && !stOsdConfig.stOsdNameInfo.strName.empty())
    {
        return stOsdConfig.stOsdNameInfo.strName;
    }

    /* OSD 未设置通道名称时用设备名称兜底，避免邮件出现空字段 */
    return strDeviceName;
}

std::vector<std::string> build_device_lines(System::Language_E enLanguage, const std::string &strDeviceName)
{
    const bool bEnglish = is_english(enLanguage);
    System::DeviceInfo_S stDeviceInfo;
    SystemManage::instance()->get_device_info(stDeviceInfo);

    std::vector<std::string> vecLines;
    vecLines.push_back((bEnglish ? "IPC NAME: " : "设备名称：") + strDeviceName);
    vecLines.push_back((bEnglish ? "CHANNEL NAME: " : "通道名称：") + get_channel_name(strDeviceName));
    if (!stDeviceInfo.serialNumber.empty())
    {
        vecLines.push_back((bEnglish ? "IPC S/N: " : "设备序列号：") + stDeviceInfo.serialNumber);
    }
    if (!stDeviceInfo.strUnitTpye.empty())
    {
        vecLines.push_back((bEnglish ? "IPC MODEL: " : "设备型号：") + stDeviceInfo.strUnitTpye);
    }

    return vecLines;
}

std::string join_lines(const std::vector<std::string> &vecLines)
{
    std::ostringstream oss;
    for (size_t i = 0; i < vecLines.size(); ++i)
    {
        if (i > 0)
        {
            oss << "\n";
        }
        oss << vecLines[i];
    }
    return oss.str();
}

} // namespace

namespace Network
{

void CEmailEventFormatter::fill_event(EmailEventInfo_S &stInfo,
                                      System::Language_E enLanguage,
                                      const std::string &strEventName,
                                      long long llEventTimestamp)
{
    const bool bEnglish = is_english(enLanguage);
    const std::string strDeviceName = get_device_name();

    stInfo.strEventName = strEventName;
    stInfo.strEventTime = format_event_time(llEventTimestamp);
    stInfo.bEnglish = bEnglish;
    stInfo.strSubject = strDeviceName + (bEnglish ? ": " : "：") + strEventName;

    std::vector<std::string> vecLines;
    vecLines.push_back(bEnglish ? EN_HEADER : ZH_HEADER);
    vecLines.push_back(std::string());
    vecLines.push_back((bEnglish ? "EVENT TYPE: " : "事件类型：") + strEventName);
    vecLines.push_back((bEnglish ? "EVENT TIME: " : "事件时间：") + stInfo.strEventTime);

    const std::vector<std::string> vecDeviceLines = build_device_lines(enLanguage, strDeviceName);
    vecLines.insert(vecLines.end(), vecDeviceLines.begin(), vecDeviceLines.end());
    stInfo.strMessage = join_lines(vecLines);
}

void CEmailEventFormatter::fill_merged(EmailEventInfo_S &stInfo,
                                       System::Language_E enLanguage,
                                       const std::vector<std::pair<std::string, std::string>> &vecEvents)
{
    const bool bEnglish = is_english(enLanguage);
    const std::string strDeviceName = get_device_name();

    std::ostringstream subject;
    subject << strDeviceName << (bEnglish ? ": " : "：");
    for (size_t i = 0; i < vecEvents.size(); ++i)
    {
        if (i > 0)
        {
            subject << (bEnglish ? ", " : "、");
        }
        subject << vecEvents[i].first;
    }
    stInfo.strSubject = subject.str();
    stInfo.bEnglish = bEnglish;

    std::vector<std::string> vecLines;
    vecLines.push_back(bEnglish ? EN_HEADER : ZH_HEADER);
    vecLines.push_back(std::string());
    vecLines.push_back(bEnglish ? "EVENTS:" : "事件列表：");
    for (size_t i = 0; i < vecEvents.size(); ++i)
    {
        std::ostringstream item;
        item << (i + 1) << ". " << vecEvents[i].first;
        if (!vecEvents[i].second.empty())
        {
            item << "    " << vecEvents[i].second;
        }
        vecLines.push_back(item.str());
    }
    vecLines.push_back(std::string());

    const std::vector<std::string> vecDeviceLines = build_device_lines(enLanguage, strDeviceName);
    vecLines.insert(vecLines.end(), vecDeviceLines.begin(), vecDeviceLines.end());
    stInfo.strMessage = join_lines(vecLines);
}

void CEmailEventFormatter::fill_test(EmailEventInfo_S &stInfo, System::Language_E enLanguage)
{
    const bool bEnglish = is_english(enLanguage);
    stInfo.bEnglish = bEnglish;
    stInfo.strSubject = bEnglish ? "IPC Email test message" : "IPC 邮件测试";
    stInfo.strMessage = bEnglish ? "This e-mail is used to test whether your SMTP settings work."
                                 : "这是一封测试邮件，用于验证 SMTP 设置是否正常。";
}

} // namespace Network
