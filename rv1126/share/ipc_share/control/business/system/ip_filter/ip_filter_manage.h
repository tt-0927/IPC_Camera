/**
 * @FilePath     : ip_filter_manage.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-10 15:31:10
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-13 11:17:52
 * @Description  : IP地址过滤管理
 */

#pragma once

#include "system_define.h"
#include "Singleton.h"
#include "IpcRet.h"
#include <mutex>

#define NGINX_IP_FILTER_CONFIG_FILE THIRD_PATRY_PATH "nginx/conf/ip_filter.conf" /* nginx配置IP地址过滤 */
#define NGINX_RELOAD_COMMAND        THIRD_PATRY_PATH "nginx/sbin/nginx -p " THIRD_PATRY_PATH "nginx/ -s reload" /* 重新加载nginx命令 */
#define NGINX_PID_FILE              THIRD_PATRY_PATH "nginx/logs/nginx.pid" /* nginx master进程pid文件 */

class CIpFilterManage : public CSingleton<CIpFilterManage>
{
    CIpFilterManage();

public:
    ~CIpFilterManage() = default;
    friend class CSingleton<CIpFilterManage>;

    /**
     * @brief IP地址过滤初始化
     * @return IpcRet_E
     */
    IpcRet_E init();

    /**
     * @brief IP地址过滤去初始化
     * @return IpcRet_E
     */
    IpcRet_E deinit();

    /**
     * @brief 获取IP地址过滤信息
     * @param IpFilterConfigInfo_S &stInfo
     * @return void
     */
    void get_ip_filter_info(System::IpFilterConfigInfo_S &stInfo);

    /**
     * @brief 设置IP地址过滤信息
     * @param IpFilterConfigInfo_S stInfo
     * @return int
     */
    int set_ip_filter_info(System::IpFilterConfigInfo_S stInfo);

    /***
     * @brief  添加IP过滤地址
     * @author huangjunda
     * @param  {string} strIp
     * @return {int}
     */
    int add_ip(const std::string strIp);

    /***
     * @brief  删除IP过滤地址
     * @author huangjunda
     * @param  {string} strIp
     * @return {int}
     */
    int remove_ip(const std::string strIp);

    /***
     * @brief  修改IP过滤地址
     * @author huangjunda
     * @param  {System::IpFilterModify_S} stIpInfo
     * @return {int}
     */
    int modify_ip(System::IpFilterModify_S stIpInfo);

private:
    int save_config(System::IpFilterConfigInfo_S stInfo);

    /***
     * @brief  更新IP过滤地址文件
     * @author huangjunda
     * @param  {IpFilterConfigInfo_S} stInfo
     * @return {int}
     */
    int update_ip_filter_config(const System::IpFilterConfigInfo_S &stInfo, bool bReload = true);

    /***
     * @brief  重新加载nginx程序
     * @author huangjunda
     * @return {int}
     */
    int reload_nginx();

    /* 配置文件 */
    std::string m_strConfigFile;
    /* lock: 配置修改串行执行；读取配置只持有 m_configMutex，不等待文件写入或 nginx。 */
    std::mutex m_updateMutex;
    std::mutex m_configMutex;
    System::IpFilterConfigInfo_S m_stConfig;
};
