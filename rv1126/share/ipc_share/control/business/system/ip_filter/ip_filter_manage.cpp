/**
 * @FilePath     : ip_filter_manage.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-10 15:31:10
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-13 11:17:43
 * @Description  : IP地址过滤管理
 */

#include "ip_filter_manage.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <fstream>
#include <signal.h>
#include <string>
#include <sys/types.h>
#include <unistd.h>

#include "convert_interface.h"
#include "path_define.h"

namespace
{
bool valid_ip(const std::string &strIp)
{
    if (strIp.find('\0') != std::string::npos)
    {
        return false;
    }
    in_addr v4{};
    in6_addr v6{};
    return inet_pton(AF_INET, strIp.c_str(), &v4) == 1 || inet_pton(AF_INET6, strIp.c_str(), &v6) == 1;
}

bool valid_config_json(const cJSON *root)
{
    const cJSON *enable = cJSON_GetObjectItemCaseSensitive(root, "Enable");
    const cJSON *mode = cJSON_GetObjectItemCaseSensitive(root, "Mode");
    const cJSON *ips = cJSON_GetObjectItemCaseSensitive(root, "VecIps");
    if (!cJSON_IsObject(root) || !cJSON_IsBool(enable) || !cJSON_IsNumber(mode) || !cJSON_IsArray(ips))
        return false;
    if (mode->valuedouble != System::IPFILTER_DENY && mode->valuedouble != System::IPFILTER_ALLOW)
        return false;
    const cJSON *entry = nullptr;
    cJSON_ArrayForEach(entry, ips)
    {
        const cJSON *ip = cJSON_GetObjectItemCaseSensitive(entry, "IP");
        if (!cJSON_IsObject(entry) || !cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(entry, "Enable")) || !cJSON_IsString(ip) ||
            !valid_ip(ip->valuestring))
            return false;
    }
    return true;
}

/* 判断 nginx 主进程是否真的在跑。掉电或强杀会留下 pid 文件，之后里面的 PID 可能已经
   不存在、也可能被别的进程复用，两种情况都会让"文件存在"看起来像"nginx 在跑"，
   所以按 pid、进程存活、进程名逐项核对，任一项不符都算没在跑。
   读的路径是 nginx.conf 没配 pid 指令时 -p 前缀下的默认位置。 */
bool is_nginx_running()
{
    std::ifstream pidFile(NGINX_PID_FILE);
    long nPid = 0;
    if (!(pidFile >> nPid) || nPid <= 0)
    {
        return false;
    }

    const pid_t pid = static_cast<pid_t>(nPid);
    if (kill(pid, 0) != 0)
    {
        return false;
    }

    std::ifstream commFile("/proc/" + std::to_string(pid) + "/comm");
    std::string strComm;
    std::getline(commFile, strComm);
    return strComm == "nginx";
}
}

CIpFilterManage::CIpFilterManage() : m_strConfigFile(IP_FILTER_CONFIG_FILE)
{
}

IpcRet_E CIpFilterManage::init()
{
    std::lock_guard<std::mutex> updateLock(m_updateMutex);
    System::IpFilterConfigInfo_S stInfo;
    const bool bMissing = access(m_strConfigFile.c_str(), F_OK) != 0 && errno == ENOENT;
    if (!bMissing)
    {
        ConfigFile_NS::JsonPtr root = ConfigFile_NS::read_json(m_strConfigFile);
        /* 字段缺失也不能套用默认的关闭状态，否则重启会清空已有过滤规则。 */
        if (!root || !valid_config_json(root.get()))
        {
            dlog_error("IP过滤配置损坏或读取失败，保留原规则并停止启动网页服务");
            return ERR;
        }
        Convert::deal(root.get(), stInfo, true);
    }

    /* 旧版合并解析会追加重复IP；旧网页不再提供单条启用开关，启动时一并修正。 */
    std::vector<System::IpFilterInfo_S> vecUniqueIps;
    bool bChanged = bMissing;
    for (auto ipInfo : stInfo.vecIps)
    {
        auto it = std::find_if(vecUniqueIps.begin(),
                               vecUniqueIps.end(),
                               [&](const System::IpFilterInfo_S &info)
                               {
                                   return info.strIp == ipInfo.strIp;
                               });
        if (it != vecUniqueIps.end())
        {
            bChanged = true;
            continue;
        }
        bChanged = bChanged || !ipInfo.bEnable;
        ipInfo.bEnable = true;
        vecUniqueIps.push_back(ipInfo);
    }
    stInfo.vecIps.swap(vecUniqueIps);

    /* 先保存修正后的配置，写入失败时不改变nginx正在使用的规则。 */
    if (bChanged && Convert::write_file(m_strConfigFile, stInfo) != 0)
    {
        dlog_error("保存IP过滤配置失败，停止启动网页服务");
        return ERR;
    }
    /* 每次启动都恢复规则；nginx 尚未启动时由它首次启动读取，不发送重载信号。 */
    const bool bReload = is_nginx_running();
    if (update_ip_filter_config(stInfo, bReload) != OK)
    {
        return ERR;
    }
    std::lock_guard<std::mutex> configLock(m_configMutex);
    m_stConfig = stInfo;
    return OK;
}

IpcRet_E CIpFilterManage::deinit()
{
    return OK;
}

void CIpFilterManage::get_ip_filter_info(System::IpFilterConfigInfo_S &stInfo)
{
    std::lock_guard<std::mutex> lock(m_configMutex);
    stInfo = m_stConfig;
}

int CIpFilterManage::set_ip_filter_info(System::IpFilterConfigInfo_S stInfo)
{
    std::lock_guard<std::mutex> lock(m_updateMutex);
    return save_config(stInfo);
}

int CIpFilterManage::save_config(System::IpFilterConfigInfo_S stInfo)
{
    if (stInfo.bEnable && stInfo.eMode == System::IPFILTER_ALLOW &&
        std::none_of(stInfo.vecIps.begin(),
                     stInfo.vecIps.end(),
                     [](const System::IpFilterInfo_S &info)
                     {
                         return info.bEnable;
                     }))
    {
        dlog_error("允许模式下IP列表为空，拒绝保存");
        return ERR_WEB_IPFILTER_ALLOW_EMPTY;
    }

    System::IpFilterConfigInfo_S stOldInfo;
    get_ip_filter_info(stOldInfo);
    int nRet = update_ip_filter_config(stInfo);
    if (nRet == ERR_PARAM || nRet == ERR_OPEN)
    {
        return nRet;
    }
    if (nRet == OK && Convert::write_file(m_strConfigFile, stInfo) != 0)
    {
        dlog_error("保存IP过滤配置失败，恢复原规则");
        /* 目录同步可能在rename后失败，需要同时恢复磁盘配置和nginx规则。 */
        if (Convert::write_file(m_strConfigFile, stOldInfo) != 0)
            dlog_error("恢复原IP过滤配置文件失败，请检查设备存储");
        nRet = ERR;
    }
    if (nRet != OK)
    {
        if (update_ip_filter_config(stOldInfo) != OK)
        {
            dlog_error("恢复原IP过滤规则失败，请检查 nginx 配置和进程");
        }
        return nRet;
    }
    std::lock_guard<std::mutex> lock(m_configMutex);
    m_stConfig = stInfo;
    return OK;
}

int CIpFilterManage::add_ip(const std::string strIp)
{
    std::lock_guard<std::mutex> lock(m_updateMutex);
    System::IpFilterConfigInfo_S stInfo;
    get_ip_filter_info(stInfo);

    auto it = std::find_if(stInfo.vecIps.begin(),
                           stInfo.vecIps.end(),
                           [&](const System::IpFilterInfo_S &info)
                           {
                               return info.strIp == strIp;
                           });

    if (it != stInfo.vecIps.end())
    {
        dlog_error("该IP过滤地址已存在，无法添加");
        return ERR;
    }

    System::IpFilterInfo_S addIpInfo;
    addIpInfo.bEnable = true;
    addIpInfo.strIp = strIp;
    stInfo.vecIps.push_back(addIpInfo);

    return save_config(stInfo);
}

int CIpFilterManage::remove_ip(const std::string strIp)
{
    std::lock_guard<std::mutex> lock(m_updateMutex);
    System::IpFilterConfigInfo_S stInfo;
    get_ip_filter_info(stInfo);

    auto it = std::find_if(stInfo.vecIps.begin(),
                           stInfo.vecIps.end(),
                           [&](const System::IpFilterInfo_S &info)
                           {
                               return info.strIp == strIp;
                           });

    if (it == stInfo.vecIps.end())
    {
        dlog_error("该IP过滤地址不存在，无法删除");
        return ERR;
    }

    /* 允许模式下不能删除最后一条启用的IP：删完列表为空会生成全放行的空规则文件，
       和"保存时空列表"是同一个漏洞，这里一并拦住 */
    if (stInfo.bEnable && System::IPFILTER_ALLOW == stInfo.eMode && it->bEnable)
    {
        int nValidCount = 0;
        for (auto &ipInfo : stInfo.vecIps)
        {
            if (ipInfo.bEnable)
            {
                nValidCount++;
            }
        }
        if (nValidCount <= 1)
        {
            dlog_error("允许模式下不能删除最后一条启用的IP");
            return ERR_WEB_IPFILTER_ALLOW_EMPTY;
        }
    }

    stInfo.vecIps.erase(it);

    return save_config(stInfo);
}

int CIpFilterManage::modify_ip(System::IpFilterModify_S stIpInfo)
{
    std::lock_guard<std::mutex> lock(m_updateMutex);
    System::IpFilterConfigInfo_S stInfo;
    get_ip_filter_info(stInfo);

    if (stIpInfo.strOldIp == stIpInfo.strNewIp)
    {
        dlog_error("要修改的IP过滤地址和修改前的IP过滤地址一致，不进行修改");
        return OK;
    }

    /* 检查旧IP是否存在 */
    auto it = std::find_if(stInfo.vecIps.begin(),
                           stInfo.vecIps.end(),
                           [&](const System::IpFilterInfo_S &info)
                           {
                               return info.strIp == stIpInfo.strOldIp;
                           });

    if (it == stInfo.vecIps.end())
    {
        dlog_error("待修改的IP过滤地址不存在，无法修改");
        return ERR;
    }

    /* 检查新IP是否冲突 */
    auto exist = std::find_if(stInfo.vecIps.begin(),
                              stInfo.vecIps.end(),
                              [&](const System::IpFilterInfo_S &info)
                              {
                                  return info.strIp == stIpInfo.strNewIp;
                              });

    if (exist != stInfo.vecIps.end())
    {
        dlog_error("要修改的IP过滤地址已存在，无法修改");
        return ERR;
    }

    it->strIp = stIpInfo.strNewIp;

    return save_config(stInfo);
}

int CIpFilterManage::update_ip_filter_config(const System::IpFilterConfigInfo_S &stInfo, bool bReload)
{
    if (stInfo.eMode != System::IPFILTER_ALLOW && stInfo.eMode != System::IPFILTER_DENY)
    {
        return ERR_PARAM;
    }
    /* IP直接写入 nginx 配置，只接受单个IP地址，拒绝分号、换行及配置指令。 */
    for (const auto &ipInfo : stInfo.vecIps)
    {
        if (!valid_ip(ipInfo.strIp))
        {
            dlog_error("IP地址格式错误，拒绝修改过滤规则");
            return ERR_PARAM;
        }
    }

    const std::string strTemp = std::string(NGINX_IP_FILTER_CONFIG_FILE) + ".tmp";
    std::ofstream outfile(strTemp, std::ios::trunc);
    if (!outfile.is_open())
    {
        dlog_error("打开IP过滤规则文件失败，保留原规则");
        return ERR_OPEN;
    }
    if (stInfo.bEnable)
    {
        /* 本机反向代理必须放行，黑白名单的外部来源都在 nginx 入口检查。 */
        outfile << "allow 127.0.0.1;\nallow ::1;\n";
        const bool bAllow = stInfo.eMode == System::IPFILTER_ALLOW;
        for (const auto &ipInfo : stInfo.vecIps)
        {
            if (ipInfo.bEnable)
            {
                outfile << (bAllow ? "allow " : "deny ") << ipInfo.strIp << ";\n";
            }
        }
        outfile << (bAllow ? "deny all;\n" : "allow all;\n");
    }
    outfile.close();
    if (!outfile || std::rename(strTemp.c_str(), NGINX_IP_FILTER_CONFIG_FILE) != 0)
    {
        std::remove(strTemp.c_str());
        dlog_error("写入IP过滤规则失败，保留原规则");
        return ERR;
    }
    return bReload ? reload_nginx() : OK;
}

int CIpFilterManage::reload_nginx()
{
    /* -s reload 只发送信号；先检查配置，避免主进程拒绝新配置却向网页报告成功。 */
    if (std::system(THIRD_PATRY_PATH "nginx/sbin/nginx -p " THIRD_PATRY_PATH "nginx/ -t") != 0)
    {
        dlog_error("nginx配置检查失败，IP过滤设置未保存");
        return ERR;
    }
    if (std::system(NGINX_RELOAD_COMMAND) == 0)
    {
        dlog_info("nginx配置检查通过，已发送IP过滤规则重载请求");
        return OK;
    }
    /* reload 失败的常见原因是 pid 文件过期（nginx 主进程不在运行，信号无处可发）。
     * 直接拉起 nginx，启动时会加载刚写入的过滤规则，实现自愈。 */
    if (std::system(THIRD_PATRY_PATH "nginx/sbin/nginx -p " THIRD_PATRY_PATH "nginx/") == 0)
    {
        dlog_info("nginx主进程不在运行，已按最新过滤规则重新拉起");
        return OK;
    }
    dlog_error("nginx重载和重新拉起均失败，IP过滤设置未保存");
    return ERR;
}
