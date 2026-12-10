/**
 * @FilePath     : network_task.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-06-22 17:41:46
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-16 13:54:59
 * @Description  : 网络配置任务
 */

#include "network_task.h"
#include "network_convert.h"
#include "system_convert.h"
#include "convert_interface.h"
#include "dlog.h"
#include "upnp_manage.h"
#include "email_manage.h"
#include "network_manage.h"
#include "snmp_manage.h"
#include "ca_manage.h"
#include "https_manage.h"
#include "ddns_manage.h"
#include "pppoe_manage.h"
#include "qos_manage.h"
#include "wifi_manage.h" 
#include "4g_manage.h"
#include "hostapd_manager.h"
#include "platform_manager.h"
#include "av_configure.h"
#if CAP_LOCAL_STORAGE
#include "storage_manage.h"
#else
/* 存储参数结构体定义在兼容层 storage_manage_define.h，宏关侧用默认空值上报 */
#include "storage_manage_define.h"
#endif
// #include "SipModule.h"
// #include "SipType.h"
#include "path_define.h"
#include "network_define.h"
#include "burn_mac_udp_server.h"
#include "ipc_multicast_server.h"
#include "platform_manager.h"
#include "control_manage.h"
#if CAP_BLUETOOTH
#include "ble_provisioning_define.h"
#include "share_define.h"
#endif
#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
namespace
{
    #if CAP_BLUETOOTH
    static bool isBleInternalRequest(const std::string &request,
                                     bool fromOperation)
    {
        unsigned int uniqueId = 0;
        Json::Object *root = Json::init(request.c_str());
        if (root)
        {
            Json::get(root, "UniqueId", uniqueId);
            Json::deinit(root);
        }
        return fromOperation && uniqueId >= 0x40000000U;
    }
    #endif

    #if CAP_NETWORK_WIFI && CAP_BLUETOOTH
    /* BLE内部请求使用保留的高位UniqueId；网页请求不携带该范围的ID。 */
    static ::Network::WifiProvisioningOwner provisioningOwnerFromRequest(
        const std::string &request, bool fromOperation)
    {
        return isBleInternalRequest(request, fromOperation)
                   ? ::Network::WIFI_PROVISIONING_BLE
                   : ::Network::WIFI_PROVISIONING_WEB;
    }
    
    class ProvisioningOperationGuard
    {
    public:
        explicit ProvisioningOperationGuard(::Network::WifiProvisioningOwner owner)
            : m_owner(owner), m_locked(
                  CWifiManager::instance()->beginProvisioningOperation(owner)) {}
        ~ProvisioningOperationGuard()
        {
            if (m_locked)
                CWifiManager::instance()->endProvisioningOperation(
                    m_owner, m_owner == ::Network::WIFI_PROVISIONING_BLE);
        }
        bool locked() const { return m_locked; }
    
    private:
        ::Network::WifiProvisioningOwner m_owner;
        bool m_locked;
    };
    #endif

    #if CAP_BLUETOOTH && CAP_GARBAGE_STATION_PLATFORM
    /* 平台配置也属于同一BLE配网事务；取消时恢复首次0x0201之前的值。 */
    std::mutex g_blePlatformTransactionMutex;
    bool g_blePlatformTransactionActive = false;
    ::Network::Platform_Info_t g_blePreviousPlatformConfig;
    #endif

/*
 * 统一处理网络任务输入 JSON。
 * param [in] strSourceJson 输入的网络配置对象或包含 Data 节点的统一响应对象。
 * param [out] strNetworkJson 提取后的网络配置对象 JSON。
 * return 输入格式正确且包含网络关键字段时返回 true，否则返回 false。
 */
static bool normalize_network_task_json(const std::string &strSourceJson,
                                        std::string &strNetworkJson)
{
    strNetworkJson.clear();
    if (strSourceJson.empty())
    {
        return false;
    }

    Json::Object *pRootJson = Json::init(strSourceJson.c_str());
    if (!pRootJson)
    {
        return false;
    }

    Json::Object *pDataJson = Json::get(pRootJson, "Data");
    Json::Object *pNetworkJson = pDataJson ? pDataJson : pRootJson;
    Json::Object *pIpJson = Json::get(pNetworkJson, "NetInfos");
    std::string strIpValue;
    bool bEnableDhcp = false;
    const bool bHasNetName = pIpJson && Json::get(pIpJson, "NetName", strIpValue);
    const bool bHasIpv4Ip = pIpJson && Json::get(pIpJson, "Ipv4Ip", strIpValue);
    const bool bHasIpv4Mask = pIpJson && Json::get(pIpJson, "Ipv4Mask", strIpValue);
    const bool bHasDhcp = pIpJson && Json::get(pIpJson, "EnableDhcp", bEnableDhcp);
    const bool bValid = pIpJson && bHasNetName && bHasIpv4Ip && bHasIpv4Mask && bHasDhcp;

    if (bValid)
    {
        strNetworkJson = Json::to_string(pNetworkJson);
    }

    Json::deinit(pRootJson);
    return bValid && !strNetworkJson.empty();
}
}
#include "gb28181.hpp"
#include "rtsp_server.h"
#include "web_server.h"
#include "log_handler.h"
#if CAP_GB35114
#include "gm_cert_manage.h"
#endif
#include "onvif_server.h"
#ifdef ENABLE_GAT1400_SRC
#include "gat1400.h"
#endif
#include "cJSON.h" 

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

namespace
{

#if CAP_BLUETOOTH
/* 读取与BLE广播名称相同的CPU序列号，禁止接口返回值和广播名使用不同标识。 */
bool read_ble_device_serial(std::string &strSerial)
{
    strSerial.clear();
    std::ifstream cpuinfo("/proc/cpuinfo");
    std::string line;
    while (std::getline(cpuinfo, line))
    {
        if (line.find("Serial") == std::string::npos)
            continue;
        const std::size_t pos = line.find(':');
        if (pos != std::string::npos)
            strSerial = line.substr(pos + 1);
        break;
    }
    strSerial.erase(std::remove_if(strSerial.begin(), strSerial.end(),
        [](char ch) {
            return std::isspace(static_cast<unsigned char>(ch)) != 0;
        }), strSerial.end());
    return !strSerial.empty();
}

/* setupSecret固定为32字节、64个十六进制字符；绝不把内容写入日志。 */
bool read_ble_setup_secret(std::string &strSecret)
{
    strSecret.clear();
    std::ifstream secretFile(BLE_SETUP_SECRET_FILE, std::ios::in | std::ios::binary);
    if (!secretFile)
        return false;

    char secret[64];
    secretFile.read(secret, sizeof(secret));
    if (secretFile.gcount() != static_cast<std::streamsize>(sizeof(secret)))
        return false;

    for (std::size_t i = 0; i < sizeof(secret); ++i)
    {
        if (!std::isxdigit(static_cast<unsigned char>(secret[i])))
            return false;
    }
    strSecret.assign(secret, sizeof(secret));
    return true;
}

/* 构造可直接写入二维码、交给APP解析的紧凑JSON连接字符串。 */
bool build_ble_connection_info(std::string &strResult)
{
    std::string serial;
    std::string setupSecret;
    if (!read_ble_device_serial(serial) || !read_ble_setup_secret(setupSecret))
        return false;

    cJSON *connect = cJSON_CreateObject();
    cJSON *response = cJSON_CreateObject();
    if (!connect || !response)
    {
        cJSON_Delete(connect);
        cJSON_Delete(response);
        return false;
    }

    cJSON_AddNumberToObject(connect, "v", BLE_PROVISIONING_PROTOCOL_VERSION);
    cJSON_AddStringToObject(connect, "model", MQTT_MODEL);
    cJSON_AddStringToObject(connect, "sn", serial.c_str());
    cJSON_AddStringToObject(connect, "service", BLE_PROVISIONING_SERVICE_UUID);
    cJSON_AddStringToObject(connect, "setupSecret", setupSecret.c_str());

    char *connectText = cJSON_PrintUnformatted(connect);
    if (!connectText)
    {
        cJSON_Delete(connect);
        cJSON_Delete(response);
        return false;
    }

    const std::string bluetoothName = bleProvisioningName(MQTT_MODEL, serial);
    cJSON_AddNumberToObject(response, "Version", BLE_PROVISIONING_PROTOCOL_VERSION);
    cJSON_AddStringToObject(response, "Model", MQTT_MODEL);
    cJSON_AddStringToObject(response, "SerialNumber", serial.c_str());
    cJSON_AddStringToObject(response, "BluetoothName", bluetoothName.c_str());
    cJSON_AddStringToObject(response, "ServiceUuid", BLE_PROVISIONING_SERVICE_UUID);
    cJSON_AddStringToObject(response, "ConnectString", connectText);

    char *responseText = cJSON_PrintUnformatted(response);
    if (responseText)
        strResult.assign(responseText);

    cJSON_free(responseText);
    cJSON_free(connectText);
    cJSON_Delete(connect);
    cJSON_Delete(response);
    return !strResult.empty();
}
#endif

#if CAP_GB35114
/* 国密证书网页上传临时目录兼容路径 */
constexpr const char *GM_CERT_UPLOAD_DIR = "/opt/course/upload";

/**
 * @brief   : 清理国密证书导入失败后遗留的上传临时文件
 * @param    {std::string} &strPath 上传临时文件路径
 * @return   {void}
 * @note    : 仅删除上传目录内的普通文件，拒绝符号链接和目录外路径。
 */
void cleanup_failed_gm_cert_upload(const std::string &strPath)
{
    if (strPath.empty())
    {
        return;
    }

    struct stat stFileInfo = {};
    if (lstat(strPath.c_str(), &stFileInfo) != 0)
    {
        if (errno != ENOENT)
        {
            dlog_warn("检查国密证书上传临时文件失败: %s, errno=%d, error=%s",
                      strPath.c_str(), errno, std::strerror(errno));
        }
        return;
    }

    /*
     * ! 安全约束：拒绝符号链接和非普通文件，避免网页传入路径被利用删除系统文件。
     */
    if (!S_ISREG(stFileInfo.st_mode))
    {
        dlog_error("拒绝清理非普通国密证书上传文件: %s", strPath.c_str());
        return;
    }

    /* 解析兼容上传路径后的真实目录，用于软链接场景下的边界校验。 */
    char achResolvedUploadDir[PATH_MAX] = {};
    if (realpath(GM_CERT_UPLOAD_DIR, achResolvedUploadDir) == nullptr)
    {
        dlog_warn("解析国密证书上传目录失败: %s, errno=%d, error=%s",
                  GM_CERT_UPLOAD_DIR,
                  errno,
                  std::strerror(errno));
        return;
    }

    /* 解析待清理文件后的真实路径，避免按未解析的输入路径删除。 */
    char achResolvedPath[PATH_MAX] = {};
    if (realpath(strPath.c_str(), achResolvedPath) == nullptr)
    {
        dlog_warn("解析国密证书上传临时文件路径失败: %s, errno=%d, error=%s",
                  strPath.c_str(), errno, std::strerror(errno));
        return;
    }

    /* 真实文件路径和真实目录前缀，目录边界必须以完整路径段结束。 */
    const std::string strResolvedPath(achResolvedPath);
    const std::string strResolvedUploadDir(achResolvedUploadDir);
    const std::string strUploadPrefix = strResolvedUploadDir + "/";
    if (strResolvedPath.compare(0, strUploadPrefix.size(), strUploadPrefix) != 0)
    {
        dlog_error("拒绝清理上传目录外的国密证书文件: %s", strResolvedPath.c_str());
        return;
    }

    if (std::remove(strResolvedPath.c_str()) != 0)
    {
        dlog_error("清理国密证书上传临时文件失败: %s, errno=%d, error=%s",
                   strResolvedPath.c_str(), errno, std::strerror(errno));
        return;
    }

    dlog_info("国密证书导入失败，已清理上传临时文件: %s", strResolvedPath.c_str());
}

/**
 * @brief   : 删除已安装的国密证书文件
 * @param    {std::string} &strPath 证书文件路径
 * @return   {int} OK：成功，非 OK：失败
 * @note    : 删除接口需要具备幂等性，文件已不存在时按成功处理。
 */
int remove_gm_cert_file_if_exists(const std::string &strPath)
{
    if (strPath.empty())
    {
        dlog_warn("国密证书文件路径为空，跳过删除");
        return OK;
    }

    errno = 0;
    if (std::remove(strPath.c_str()) == 0)
    {
        dlog_info("国密证书文件已删除: %s", strPath.c_str());
        return OK;
    }

    if (errno == ENOENT)
    {
        dlog_warn("国密证书文件不存在，按删除成功处理: %s", strPath.c_str());
        return OK;
    }

    dlog_error("删除国密证书文件失败: %s, errno=%d, error=%s", strPath.c_str(), errno, std::strerror(errno));
    return ERR;
}

/**
 * @brief   : 按证书编号查找已保存的国密证书配置
 * @param    {int} nNum 证书编号
 * @param    {Network::GmCertFileInfo_S} &stMatched 匹配到的证书配置
 * @return   {bool} true：找到，false：未找到
 */
bool find_gm_cert_by_num(int nNum, ::Network::GmCertFileInfo_S &stMatched)
{
    std::set<::Network::GmCertFileInfo_S> astInfo;
    CGmCertConfigure::instance()->get_configure(astInfo);

    for (const auto &stInfo : astInfo)
    {
        if (stInfo.nNum == nNum)
        {
            stMatched = stInfo;
            return true;
        }
    }

    return false;
}

/**
 * @brief   : 重置国密 CRL 配置为默认空状态
 * @return   {int} OK：成功，非 OK：失败
 * @note    : 删除 CA 证书后，原 CRL 已无法按当前 CA 证书验证，必须同步清理元数据。
 */
int reset_gm_crl_configure()
{
    ::Network::GmCrlFileInfo_S stCrlInfo;
    stCrlInfo.strPath = GM_CA_TRUST_CRL;
    return CGmCertConfigure::instance()->set_configure(stCrlInfo);
}
#endif

}

void Task::Network::GetBleConnectionInfo::handle()
{
#if CAP_BLUETOOTH
    std::string connectionInfo;
    if (!build_ble_connection_info(connectionInfo))
    {
        dlog_error("获取BLE连接信息失败：序列号或配网密钥不存在/格式非法");
        result(-1);
        return;
    }

    /* setupSecret属于敏感数据，响应允许返回，但日志中只记录非敏感设备标识。 */
    dlog_info("获取BLE连接信息成功，model=%s", MQTT_MODEL);
    result(connectionInfo, 0);
#else
    result(-1);
#endif
}


/* 检查Mac地址是否符合规范 */
void Task::Network::GetCheckMacValid::handle()
{
    ::Network::Info_S stInfo;
    CNetworkManage::instance()->get_system_networkInfo(stInfo);

    ::Network::CheckMacValid_S stRetInfo;
    const int nRet = CNetworkManage::instance()->check_mac_valid(stInfo.stIp.physicalAddress);
    stRetInfo.bMacValid = (nRet == 0);
    dlog_info("获取MAC烧录状态：网卡[%s] Mac:[%s] 状态:[%d]", 
            stInfo.stIp.netName.c_str(), stInfo.stIp.physicalAddress.c_str(), 
            stRetInfo.bMacValid);

    result(Convert::to_string(stRetInfo), nRet);
}

void Task::Network::GetNetworkInfo::handle()
{
    ::Network::Info_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    CNetworkManage::instance()->get_system_networkInfo(stInfo);
    result(Convert::to_string(stInfo));
}
void Task::Network::SetNetworkInfo::handle()
{
    std::string strNetworkJson;
    if (!normalize_network_task_json(m_taskData, strNetworkJson))
    {
        dlog_error("设置网络任务输入 JSON 无效，拒绝使用默认网络配置");
        result(ERR_PARAM);
        return;
    }

    ::Network::Info_S stInfo{};
    Convert::to_struct(strNetworkJson, stInfo);

    if (stInfo.stIp.netName.empty() || stInfo.stIp.ipv4Mask.empty() ||
        (!stInfo.stIp.bEnableDhcp && stInfo.stIp.ipv4Ip.empty()))
    {
        dlog_error("设置网络任务关键参数为空：网卡[%s] IP[%s] 掩码[%s] DHCP[%d]",
                   stInfo.stIp.netName.c_str(),
                   stInfo.stIp.ipv4Ip.c_str(),
                   stInfo.stIp.ipv4Mask.c_str(),
                   stInfo.stIp.bEnableDhcp ? 1 : 0);
        result(ERR_PARAM);
        return;
    }

    dlog_info("设置网络任务解析结果：网卡[%s] IP[%s] 掩码[%s] 网关[%s] DHCP[%d]",
              stInfo.stIp.netName.c_str(),
              stInfo.stIp.ipv4Ip.c_str(),
              stInfo.stIp.ipv4Mask.c_str(),
              stInfo.stIp.ipv4Gateway.c_str(),
              stInfo.stIp.bEnableDhcp ? 1 : 0);

    /* 通知多播服务器 */
    if (stInfo.stIp.bEnableMulticast && 0 != stInfo.stIp.multicastAddress.length())
    {
        CIpcMulticastServer::instance()->start(stInfo.stIp.multicastAddress.c_str());
    }
    else if (!stInfo.stIp.bEnableMulticast)
    {
        CIpcMulticastServer::instance()->stop();
    }

    bool bReboot = false;
    bReboot = CNetworkManage::instance()->need_reboot(stInfo);

    int nRet = CNetworkManage::instance()->set_system_networkInfo(stInfo,!bReboot);
    if (nRet != OK)
    {
        goto exit;
    }
    else
    {
        /* 重启标志命令码 */
        if(bReboot)
        {
            nRet = IpcRet_E::OK_SETNETWORK_AND_REBOOT;
        }
    }

    // /* 重启RtspServer */
    // nRet = CRtspServer::instance()->updateNetworkConfig(stInfo);
    // if (nRet != OK)
    // {
    //     goto exit;
    // }

exit:
    if (nRet >= 0)
    {
        /* 操作日志-远程配置 TCP/IP */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_CONFIG_TCPIP;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
    }
    result(nRet);
}
void Task::Network::GetDdnsInfo::handle()
{
    ::Network::Ddns_S stDdns;
    CDdnsManage::instance()->get_ddns_config(stDdns);
    result(Convert::to_string(stDdns));
}
void Task::Network::SetDdnsInfo::handle()
{
    int nRet;
    ::Network::Ddns_S stDdns;
    Convert::to_struct(m_taskData, stDdns);
    nRet = CDdnsManage::instance()->config_ddns(stDdns);
    result(nRet);
}
void Task::Network::GetPppoeInfo::handle()
{
    ::Network::Pppoe_S stPppoe;
     Convert::read_file(PPPOE_CONFIG_FILE, stPppoe);
    result(Convert::to_string(stPppoe));
}
void Task::Network::SetPppoeInfo::handle()
{
    int nRet;
    ::Network::Pppoe_S stPppoe;
    Convert::to_struct(m_taskData, stPppoe);
    nRet = CPppoeManage::instance()->config_pppoe(stPppoe);
    if (nRet == 0)
    {
        Convert::write_file(PPPOE_CONFIG_FILE, stPppoe);
    }
    
    result(nRet);
}
void Task::Network::GetPortInfo::handle()
{ 
    ::Network::PortConfig_S stPortConfig;
    Convert::read_file(PORT_CONFIG_FILE, stPortConfig);
    result(Convert::to_string(stPortConfig));
}
void Task::Network::SetPortInfo::handle()
{
    int nRet = OK;
    ::Network::PortConfig_S stPortConfig;
    Convert::to_struct(m_taskData, stPortConfig);

    ::Network::PortConfig_S stPortConfigTemp;
    Convert::read_file(PORT_CONFIG_FILE, stPortConfigTemp);

    /* 设置http和https端口 */
    if (stPortConfigTemp.nHttpPort != stPortConfig.nHttpPort || stPortConfigTemp.nHttpsPort != stPortConfig.nHttpsPort)
    {
        nRet |= CHttpsManage::instance()->config_port(stPortConfig.nHttpPort,stPortConfig.nHttpsPort);
    }

    /* rtsp端口 */
    if (stPortConfigTemp.nRtspPort != stPortConfig.nRtspPort)
    {
        nRet |= CRtspServer::instance()->setPort(stPortConfig.nRtspPort);
    }

    Convert::write_file(PORT_CONFIG_FILE, stPortConfig);

    if (nRet == OK)
    {
        /* 操作日志-远程配置端口 */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_CONFIG_PORT;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
    }

    result(nRet);
}
void Task::Network::GetPortMapInfo::handle()
{
    ::Network::PortMapConfig_S stPortMapConfig;
    CUpnpManage::instance()->get_port_map(stPortMapConfig);
    result(Convert::to_string(stPortMapConfig));
}
void Task::Network::SetPortMapInfo::handle()
{
    int nRet = OK;
    ::Network::PortMapConfig_S stPortMapConfig;
    Convert::to_struct(m_taskData, stPortMapConfig);
    nRet = CUpnpManage::instance()->set_port_map(stPortMapConfig);
    if (nRet == OK)
    {
        /* 操作日志-远程配置端口映射 */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_CONFIG_PORT_MAP;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
    }
    result(nRet);
}
void Task::Network::GetLogServerInfo::handle()
{
    ::Network::LogServer_S stLogServer;
    result(Convert::to_string(stLogServer));
}
void Task::Network::SetLogServerInfo::handle()
{
    result(0);
}
void Task::Network::GetOhterBaseInfo::handle()
{
    result(0);
}
void Task::Network::SetOhterBaseInfo::handle()
{
    result(0);
}
void Task::Network::GetSnmpInfo::handle()
{
    ::Network::SnmpConfig_S stSnmpConfig;
    CSnmpManage::instance()->getSnmpInfo(stSnmpConfig);
    result(Convert::to_string(stSnmpConfig));
}
void Task::Network::SetSnmpInfo::handle()
{
    Log::Info_S stLogInfo;
    stLogInfo.nType = Log::OPERATION;
    stLogInfo.user = m_user;
    stLogInfo.nAction = Log::REMOTE_CONFIG_SNMP;
    stLogInfo.host =  CWebServer::instance()->get_userclient_ip();
    LogHandler::instance()->write(stLogInfo);

    ::Network::SnmpConfig_S stSnmpConfig;
    Convert::to_struct(m_taskData, stSnmpConfig);
    result(CSnmpManage::instance()->initializeSnmp(stSnmpConfig));
}

/* 获取邮件信息 */
void Task::Network::GetEamilInfo::handle()
{
    ::Network::EmailInfo_S stEmailInfo;
    CEmailManage::instance()->GetEmailInfo(stEmailInfo);
    result(Convert::to_string(stEmailInfo));
}

/* 设置邮件信息 */
void Task::Network::SetEamilInfo::handle()
{
    Log::Info_S stLogInfo;
    stLogInfo.nType = Log::OPERATION;
    stLogInfo.user = m_user;
    stLogInfo.nAction = Log::REMOTE_CONFIG_EMAIL;
    stLogInfo.host =  CWebServer::instance()->get_userclient_ip();
    LogHandler::instance()->write(stLogInfo);

    ::Network::EmailInfo_S stEmailInfo;
    Convert::to_struct(m_taskData, stEmailInfo);
    result(CEmailManage::instance()->HandleEmail(stEmailInfo));
}
void Task::Network::GetGb28181Info::handle()
{
    ::Network::GB28181Client_S stGB28181;
    CGB28181::instance()->get_gbClientInfo(stGB28181);
    result(Convert::to_string(stGB28181));
}
void Task::Network::SetGb28181Info::handle()
{
    Log::Info_S stLogInfo;
    stLogInfo.nType = Log::OPERATION;
    stLogInfo.user = m_user;
    stLogInfo.nAction = Log::REMOTE_CONFIG_SIP_SERVER;
    stLogInfo.host =  CWebServer::instance()->get_userclient_ip();
    LogHandler::instance()->write(stLogInfo);

    ::Network::GB28181Client_S stGB28181;
    Convert::to_struct(m_taskData, stGB28181);
    /* 设置的参数写入配置文件 */
    Convert::write_file(GB28181_CLIENT_CONFIG_FILE, stGB28181);
    // /* 先去初始化 */
    // CGB28181::instance()->deinit();
    result(CGB28181::instance()->init());
}
// void Task::Network::GetOhterSeniorInfo::handle()
// {
//     ::Network::OtherConfig_S stOtherConfig;
//     result(Convert::to_string(stOtherConfig));
// }
void Task::Network::SetOhterSeniorInfo::handle()
{
    result(0);
}
void Task::Network::GetIntegrationProtoInfo::handle()
{
    ::Network::IntegrationProto_S stIntegrationProto;
    result(Convert::to_string(stIntegrationProto));
}
void Task::Network::SetIntegrationProtoInfo::handle()
{
    result(0);
}
void Task::Network::TestEamil::handle()
{
    ::Network::EmailUser_S stEmailUser;
    Convert::to_struct(m_taskData, stEmailUser);

    dlog_info("正在测试邮件功能");
    std::function<void(int)> func = 
    std::bind(static_cast<void(CTask::*)(int)>(&CTask::result), this, std::placeholders::_1);
    CEmailManage::instance()->SendTestEmail(stEmailUser,func);
}
void Task::Network::EventEamil::handle()
{
    ::Network::EmailEventInfo_S stEventInfo;
    Convert::to_struct(m_taskData, stEventInfo);
    int nRet;
    dlog_info("正在发送事件触发邮件");
    nRet = CEmailManage::instance()->HandleEmail(stEventInfo);
    result(nRet);
}

/* 获取所有的CA证书信息 */
void Task::Network::GetTrustCertInfo::handle()
{
    std::vector<::Network::CertFileInfo_S> stInfos;
    CCaManage::instance()->getTrustInfo(stInfos);
    
    result(Convert::to_string(stInfos));
}

/* 安装CA证书 */
void Task::Network::InstallTrustCert::handle()
{
    ::Network::CertFileInfo_S stCertFileInfo;
    int nRet = CCaManage::instance()->dealUploadCaCert();
    if (nRet == OK)
    {
        /* 操作日志-远程导入 CA 证书 */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_IMPORT_CA_CERT;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
    }
    result(nRet);
}

/* 删除CA证书 */
void Task::Network::DeleteTrustCert::handle()
{
    ::Network::CertFileInfo_S stCertFileInfo;
    Convert::to_struct(m_taskData, stCertFileInfo);
    int nRet = CCaManage::instance()->deleteTrustceCert(stCertFileInfo);
    if (nRet == OK)
    {
        /* 操作日志-远程删除 CA 证书 */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_DEL_CA_CERT;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
    }
    result(nRet);
}

/* 下载CA证书 */
void Task::Network::DownloadTrustCert::handle()
{
    result(0);
}

/* 获取所有的设备证书 */
void Task::Network::GetDeviceCertInfo::handle()
{
    std::vector<::Network::CertFileInfo_S> stInfos;
    CCaManage::instance()->getDeviceInfo(stInfos);
    
    result(Convert::to_string(stInfos));
}

/* 安装设备证书 */
void Task::Network::InstallDeviceCert::handle()
{
   ::Network::CertFileInfo_S stCertFileInfo;
    Convert::to_struct(m_taskData, stCertFileInfo);
    int nRet = CCaManage::instance()->installDeviceCert(stCertFileInfo);
    if (nRet == OK)
    {
        /* 操作日志-远程导入客户端证书 */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_IMPORT_CLIENT_CERT;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
    }
    result(nRet);
}

/* 删除设备证书 */
void Task::Network::DeleteDeviceCert::handle()
{
     ::Network::CertFileInfo_S stCertFileInfo;
    Convert::to_struct(m_taskData, stCertFileInfo);
    int nRet = CCaManage::instance()->deleteDeviceCert(stCertFileInfo);
    if (nRet == OK)
    {
        /* 操作日志-远程删除客户端证书 */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_DEL_CLIENT_CERT;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
    }
    result(nRet);
}

/* 下载设备证书 */
void Task::Network::DownloadDeviceCert::handle()
{
    result(0);
}

/* 创建请求文件 */
void Task::Network::CreateRequestCert::handle()
{
    ::Network::CertApplyInfo_S stApplyInfo;
    Convert::to_struct(m_taskData, stApplyInfo);
    int nRet = CCaManage::instance()->generateCsr(stApplyInfo);
    result(nRet);
}

/* 创建并安装设备证书 */
void Task::Network::CreateAndInstallDeviceCert::handle()
{
    ::Network::CertApplyInfo_S stApplyInfo;
    Convert::to_struct(m_taskData, stApplyInfo);
    int nRet = CCaManage::instance()->creatInstallDeviceCert(stApplyInfo);
    result(nRet);
}

/* 删除证书请求文件 */
void Task::Network::DeleteRuquestCsr::handle()
{
    int nRet = CCaManage::instance()->deleteRequestCsr();
    result(nRet);   
}

/* 获取https配置信息 */
void Task::Network::GetHttpsInfo::handle()
{
    ::Network::HttpsConfigInfo_S stHttpsConfigInfo;
    CHttpsManage::instance()->get_httpsInfo(stHttpsConfigInfo);
    result(Convert::to_string(stHttpsConfigInfo));   
}

/* 配置https信息 */
void Task::Network::ConfigHttpsInfo::handle()
{
    ::Network::HttpsConfigInfo_S stHttpsConfigInfo;
    Convert::to_struct(m_taskData, stHttpsConfigInfo);

    /* 操作日志-远程配置 HTTPS（记录用户发起，配置结果经异步回调返回） */
    Log::Info_S stLogInfo;
    stLogInfo.nType = Log::OPERATION;
    stLogInfo.user = m_user;
    stLogInfo.nAction = Log::REMOTE_CONFIG_HTTPS;
    stLogInfo.host = m_strUserIp;
    LogHandler::instance()->write(stLogInfo);


    /* 是否开启rtsp */
    if (stHttpsConfigInfo.bEnRtsp && !CRtspServer::instance()->isInit())
    {
        CRtspServer::instance()->init();
    }
    else if (!stHttpsConfigInfo.bEnRtsp && CRtspServer::instance()->isInit())
    {
        CRtspServer::instance()->deinit();
    }

    /* 是否启用https服务 */
    std::function<void(int)> func = 
    std::bind(static_cast<void(CTask::*)(int)>(&CTask::result), this, std::placeholders::_1);
    CHttpsManage::instance()->config_https(stHttpsConfigInfo,func);

}

/* 获取认证方式 */
void Task::Network::GetAuthMethod::handle()
{
    ::System::SecurityCert_S stSecurityCert;
    Convert::read_file(SECURITY_CERT_CONFIG_FILE, stSecurityCert);
    result(Convert::to_string(stSecurityCert));   
}

/* 设置认证方式 */
void Task::Network::SetAuthMethod::handle()
{
    ::System::SecurityCert_S previous;
    if (Convert::read_file(SECURITY_CERT_CONFIG_FILE, previous) != OK)
    {
        result(ERR);
        return;
    }
    // 缺省字段保留原值，单改 RTSP 不应重置 Web 的认证设置。
    ::System::SecurityCert_S config = previous;
    Json::Object *root = Json::init(m_taskData);
    if (root == nullptr || !cJSON_IsObject(root))
    {
        Json::deinit(root);
        result(ERR_PARAM);
        return;
    }
    // cJSON 的整数读取会把字符串或小数转为 0，必须在枚举转换前拒绝。
    for (const char *key : { "RtspAuth", "RtspDigestAlgorithm" })
    {
        Json::Object *value = Json::get(root, key);
        if (value != nullptr && (!cJSON_IsNumber(value) || value->valuedouble != value->valueint))
        {
            Json::deinit(root);
            result(ERR_PARAM);
            return;
        }
    }
    Convert::deal(root, config, true);
    Json::deinit(root);
    if ((config.enRtspAuth != ::System::AuthMethod::DIGEST && config.enRtspAuth != ::System::AuthMethod::DIGEST_BASIC) ||
        (config.enRtspDigestAlgorithm != ::System::DigestAlgorithm::MD5 &&
         config.enRtspDigestAlgorithm != ::System::DigestAlgorithm::SHA256 &&
         config.enRtspDigestAlgorithm != ::System::DigestAlgorithm::MD5_SHA256))
    {
        result(ERR_PARAM);
        return;
    }
    int ret = Convert::write_file(SECURITY_CERT_CONFIG_FILE, config);
    if (ret != OK)
    {
        result(ret);
        return;
    }
    ret = CRtspServer::instance()->updateRtspDigestAlgorithm();
    if (ret == OK)
        ret = CRtspServer::instance()->reboot();
    if (ret != OK)
    {
        // 应用失败时恢复原文件与服务，仍向调用方报告本次失败。
        if (Convert::write_file(SECURITY_CERT_CONFIG_FILE, previous) != OK || CRtspServer::instance()->updateRtspDigestAlgorithm() != OK ||
            CRtspServer::instance()->reboot() != OK)
            dlog_error("RTSP认证设置失败，原配置恢复也失败，请检查配置文件和服务状态");
        result(ret);
        return;
    }
    Log::Info_S info;
    info.nType = Log::OPERATION;
    info.user = m_user;
    info.nAction = Log::REMOTE_CONFIG_AUTH_METHOD;
    info.host = m_strUserIp;
    LogHandler::instance()->write(info);
    result(OK);
}

/* 获取onvif */
void Task::Network::GetOnvifConfigInfo::handle()
{
    ::Network::OnvifConfigInfo_S stOnvifInfo;
    Convert::read_file(ONVIF_CONFIG_FILE, stOnvifInfo);
    result(Convert::to_string(stOnvifInfo));   
}

/* 设置onvif */
void Task::Network::SetOnvifConfigInfo::handle()
{
    ::Network::OnvifConfigInfo_S stOnvifInfo;
    Convert::to_struct(m_taskData, stOnvifInfo);
    COnvifServer::instance()->set_config(stOnvifInfo);
    int nRet = Convert::write_file(ONVIF_CONFIG_FILE, stOnvifInfo);
    if (nRet == OK)
    {
        /* 操作日志-远程配置集成协议（网页"集成协议"页调 AC_SET_ONVIF_INFO） */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_CONFIG_INTEGRATION_PROTO;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
    }
    result(nRet);
}

/* 获取QOS */
void Task::Network::GetQosInfo::handle()
{
    ::Network::QosConfigInfo_S stQosInfo;
    CQosManage::instance()->get_qos_config(stQosInfo);
    result(Convert::to_string(stQosInfo));   
}
/* 设置QOS */
void Task::Network::SetQosInfo::handle()
{
    int nRet = 0;
    ::Network::QosConfigInfo_S stQosInfo;
    Convert::to_struct(m_taskData, stQosInfo);
    nRet = CQosManage::instance()->set_qos_config(stQosInfo);
    if (nRet == OK)
    {
        /* 操作日志-远程配置 QoS */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_CONFIG_QOS;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
    }

    result(nRet);
}
/* 获取BONJOUR */
void Task::Network::GetBonjourInfo::handle()
{
    ::Network::BonjourConfigInfo_S stBonjourInfo;
    Convert::read_file(BONJOUR_CONFIG_FILE, stBonjourInfo);
    result(Convert::to_string(stBonjourInfo));   
}
/* 设置BONJOUR */
void Task::Network::SetBonjourInfo::handle()
{
    ::Network::BonjourConfigInfo_S stBonjourInfo;
    Convert::to_struct(m_taskData, stBonjourInfo);
    int nRet = Convert::write_file(BONJOUR_CONFIG_FILE, stBonjourInfo);
    result(nRet);
}

#if CAP_GB35114
/**
 * @brief   : 国际证书管理（国密）
 */

/* 创建证书请求文件 */
void Task::Network::GmCreateCertRequestFile::handle()
{
    ::Network::GmCertNetworkType_E enType = ::Network::GmCertNetworkType_E::PUBLIC_SECURITY_INFORMATION_NETWORK;
    /* 解析证书持有者网络类型 */
    Json::Object *pRootJson = Json::init(m_taskData);
    Json::get(pRootJson,"CertNetworkType", (int &)enType);
    Json::deinit(pRootJson);
    std::string strFilePath =  CGmCertManage::instance()->create_cert_request(enType);

    /* 创建国标证书失败 */
    if (strFilePath.empty())
    {
        result(ERR_CREATE_CERT_REQUEST);
    }
    else
    {
        /* 返回创建好的证书请求文件路径 */
        Json::Object *pReturnRootJson = Json::init();
        Json::add(pReturnRootJson, "CertRequestPath", strFilePath);
        result(Json::to_string(pReturnRootJson));
        Json::deinit(pReturnRootJson);
    }
}

/* 上传CA证书 */
void Task::Network::GmUploadCaCert::handle()
{
    /* 证书文件路径 */
    std::string strPath;        
    /* 解析证书文件路径 */
    Json::Object *pRootJson = Json::init(m_taskData);
    Json::get(pRootJson, "Path", strPath);
    Json::deinit(pRootJson);
    ::Network::GmCertFileInfo_S stInfo;
    stInfo.strPath = GM_CA_TRUST_CERT;
    dlog_debug("strPath:%s stInfo.strPath:%s", strPath.c_str(),stInfo.strPath.c_str());

    int nRet = CGmCertManage::instance()->cert_parse(strPath, stInfo);
    if(nRet != OK)
    {
        goto exit;
    }
    nRet = CGmCertConfigure::instance()->set_configure(stInfo);
    if(nRet != OK)
    {
        goto exit;
    }

exit:
    if (nRet != OK)
    {
        cleanup_failed_gm_cert_upload(strPath);
    }
    std::set<::Network::GmCertFileInfo_S> astInfo;
    CGmCertManage::instance()->get_cert_info_list(astInfo);
    result(Convert::to_string(astInfo), nRet);
}

/* 上传平台证书 */
void Task::Network::GmUploadPlatformCert::handle()
{
    /* 证书文件路径 */
    std::string strPath;
    /* 解析证书文件路径 */
    Json::Object *pRootJson = Json::init(m_taskData);
    Json::get(pRootJson, "Path", strPath);
    Json::deinit(pRootJson);
    ::Network::GmCertFileInfo_S stInfo;
    stInfo.strPath = GM_PLATFORM_CERT;
    dlog_debug("strPath:%s stInfo.strPath:%s", strPath.c_str(), stInfo.strPath.c_str());

    int nRet = CGmCertManage::instance()->cert_parse(strPath, stInfo);
    if (nRet != OK)
    {
        goto exit;
    }
    nRet = CGmCertConfigure::instance()->set_configure(stInfo);
    if (nRet != OK)
    {
        goto exit;
    }

exit:
    if (nRet != OK)
    {
        cleanup_failed_gm_cert_upload(strPath);
    }
    std::set<::Network::GmCertFileInfo_S> astInfo;
    CGmCertManage::instance()->get_cert_info_list(astInfo);
    result(Convert::to_string(astInfo), nRet);
}

/* 上传本地设备证书 */
void Task::Network::GmUploadDeviceCert::handle()
{
    /* 证书文件路径 */
    std::string strPath;
    /* 解析证书文件路径 */
    Json::Object *pRootJson = Json::init(m_taskData);
    Json::get(pRootJson, "Path", strPath);
    Json::deinit(pRootJson);
    ::Network::GmCertFileInfo_S stInfo;
    stInfo.strPath = GM_CA_DEVICE_CERT;
    int nRet = OK;
    dlog_debug("strPath:%s stInfo.strPath:%s", strPath.c_str(), stInfo.strPath.c_str());

#if 0
    /*
     * review: 如需验证设备证书签发链，可启用本分支并依赖当前 CA 槽位。
     * 兼容部分平台设备证书 Issuer DN 不规范时，需要同步评估 verify_certificate_by_ca 的兼容策略。
     */
    if (!CGmCertManage::instance()->cert_verify(strPath, GM_CA_TRUST_CERT))
    {
        dlog_error("设备证书签名验证失败: cert=%s, issuer=%s", strPath.c_str(), GM_CA_TRUST_CERT);
        nRet = ERR_CERT_FORMAT;
        goto exit;
    }
#else
    /*
     * info: 设备证书上传只校验证书格式和终端实体用途。
     * CA 槽位保留给 CRL 验签和后续按需启用的设备证书签发链校验。
     */
#endif

    nRet = CGmCertManage::instance()->cert_parse(strPath, stInfo);
    if (nRet != OK)
    {
        goto exit;
    }
    nRet = CGmCertConfigure::instance()->set_configure(stInfo);
    if (nRet != OK)
    {
        goto exit;
    }

exit:
    if (nRet != OK)
    {
        cleanup_failed_gm_cert_upload(strPath);
    }
    std::set<::Network::GmCertFileInfo_S> astInfo;
    CGmCertManage::instance()->get_cert_info_list(astInfo);
    result(Convert::to_string(astInfo), nRet);
}

/* 上传CRL文件 */
void Task::Network::GmUploadCrlFile::handle()
{
    /* 证书文件路径 */
    std::string strPath;
    /* 解析证书文件路径 */
    Json::Object *pRootJson = Json::init(m_taskData);
    Json::get(pRootJson, "Path", strPath);
    Json::deinit(pRootJson);
    ::Network::GmCrlFileInfo_S  stInfo;
    stInfo.strPath = GM_CA_TRUST_CRL;
    int nRet = OK;
    dlog_debug("strPath:%s stInfo.strPath:%s", strPath.c_str(), stInfo.strPath.c_str());

    /*
     * info: CRL 只有由具备 CRL 签发能力的证书签发才可信。必须先验证上传临时文件，
     * 验证通过后再解析并移动到固定路径，避免坏 CRL 覆盖已有可信 CRL。
     */
    if (!CGmCertManage::instance()->crl_verify(strPath, GM_CA_TRUST_CERT))
    {
        dlog_error("CRL签名验证失败: crl=%s, ca=%s", strPath.c_str(), GM_CA_TRUST_CERT);
        nRet = ERR_CERT_FORMAT;
        goto exit;
    }
    nRet = CGmCertManage::instance()->crl_parse(strPath, stInfo);
    if (nRet != OK)
    {
        goto exit;
    }
    nRet = CGmCertConfigure::instance()->set_configure(stInfo);
    if (nRet != OK)
    {
        goto exit;
    }
exit:
    if (nRet != OK)
    {
        cleanup_failed_gm_cert_upload(strPath);
    }
    result(nRet);
}

/* 获取当前证书信息 */
void Task::Network::GmGetCertInfo::handle()
{
    std::set<::Network::GmCertFileInfo_S> astInfo;
    CGmCertManage::instance()->get_cert_info_list(astInfo);
    result(Convert::to_string(astInfo));
}

/* 删除证书文件 */
void Task::Network::GmDeleteCertFile::handle()
{
    ::Network::GmCertFileInfo_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    int nRet = OK;
    ::Network::GmCertFileInfo_S stSavedInfo;
    if (find_gm_cert_by_num(stInfo.nNum, stSavedInfo))
    {
        if (stSavedInfo.strPath == GM_CA_TRUST_CERT)
        {
            /*
             * info: CRL 依赖 CA 证书验证签名。删除 CA 证书时必须同步删除 CRL 文件和配置，
             * 否则系统会保留一份无法验证、也不应继续参与证书状态判断的吊销列表。
             */
            nRet = remove_gm_cert_file_if_exists(GM_CA_TRUST_CRL);
            if (nRet != OK)
            {
                goto exit;
            }

            nRet = reset_gm_crl_configure();
            if (nRet != OK)
            {
                goto exit;
            }
        }

        /*
         * info: 先删除实体文件，再删除配置项。若文件删除失败，保留配置，避免出现配置已删但证书仍在磁盘的状态。
         */
        nRet = remove_gm_cert_file_if_exists(stSavedInfo.strPath);
        if (nRet != OK)
        {
            goto exit;
        }
    }
    else
    {
        dlog_warn("未找到待删除的国密证书配置: Num=%d", stInfo.nNum);
    }

    nRet = CGmCertConfigure::instance()->del_configure(stInfo);
    if (nRet != OK)
    {
        goto exit;
    }

    /* 重新编号，从1开始依次递增 */
    nRet = CGmCertConfigure::instance()->sort_configure(stInfo);

exit:
    std::set<::Network::GmCertFileInfo_S> astInfo;
    CGmCertManage::instance()->get_cert_info_list(astInfo);
    result(Convert::to_string(astInfo), nRet);
}
#endif

void Task::Network::SetNetworkService::handle()
{

    ::Network::NetService_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

    {
        Convert::write_file(NETSERVICE_CONFIG_FILE, stInfo);
    }

    /* 操作日志-远程配置网络服务 */
    Log::Info_S stLogInfo;
    stLogInfo.nType = Log::OPERATION;
    stLogInfo.user = m_user;
    stLogInfo.nAction = Log::REMOTE_CONFIG_NET_SERVICE;
    stLogInfo.host = m_strUserIp;
    LogHandler::instance()->write(stLogInfo);

    result(0);
}

void Task::Network::GetNetworkService::handle()
{
    ::Network::NetService_S stInfo;
    {
        Convert::read_file(NETSERVICE_CONFIG_FILE, stInfo);
    }
    result(Convert::to_string(stInfo));
}
#if CAP_NETWORK_WIFI

void Task::Network::GetWifiStaInfo::handle()
{
    ::Network::WifiStaInfo_S stInfo;
    get_wifi_config(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Network::ScanWifiSta::handle()
{
#if CAP_BLUETOOTH
    const ::Network::WifiProvisioningOwner owner = provisioningOwnerFromRequest(
        m_data, verify_requester(Common::REQUESTER_OPERATION));
    ProvisioningOperationGuard provisioningGuard(owner);
    if (!provisioningGuard.locked())
    {
        result("{\"status\":\"provisioning_busy\"}", -1);
        return;
    }
#endif
    CWifiManager *wifiManager = CWifiManager::instance();
    if (wifiManager->init() < OK)
    {
        dlog_error("BLE WiFi扫描失败：WiFi管理模块初始化失败");
        result(-1);
        return;
    }

    std::vector<WifiInfo> scanResults = wifiManager->scanWifi();
    /* 相同SSID和加密方式只保留信号最强的一项，避免多AP占满BLE响应。 */
    std::map<std::string, WifiInfo> strongest;
    for (const WifiInfo &wifi : scanResults)
    {
        if (wifi.ssid.empty())
            continue;
        const std::string key = wifi.ssid + "\n" + wifi.security_type;
        std::map<std::string, WifiInfo>::iterator it = strongest.find(key);
        if (it == strongest.end() || wifi.signal_level > it->second.signal_level)
            strongest[key] = wifi;
    }

    std::vector<WifiInfo> filtered;
    for (std::map<std::string, WifiInfo>::const_iterator it = strongest.begin();
         it != strongest.end(); ++it)
        filtered.push_back(it->second);
    std::sort(filtered.begin(), filtered.end(),
              [](const WifiInfo &left, const WifiInfo &right) {
                  return left.signal_level > right.signal_level;
              });

    cJSON *root = cJSON_CreateObject();
    cJSON *list = cJSON_CreateArray();
    if (!root || !list)
    {
        cJSON_Delete(root);
        cJSON_Delete(list);
        result(-1);
        return;
    }

    const std::size_t maxResults = 6; /* 即使SSID需要转义，也要保证返回帧小于1024字节。 */
    const std::size_t count = std::min(filtered.size(), maxResults);
    for (std::size_t i = 0; i < count; ++i)
    {
        cJSON *item = cJSON_CreateObject();
        if (!item)
            continue;
        cJSON_AddStringToObject(item, "ssid", filtered[i].ssid.c_str());
        cJSON_AddStringToObject(item, "security", filtered[i].security_type.c_str());

        /*
         * security 继续保留旧值，避免已发布的 App 解析失败；mode/pairwise
         * 是设备根据原始 scan flags 给出的连接建议。WPA/WPA2 Personal
         * 一律建议 AUTO，App 不应把混合模式热点错误收窄成 RSN+CCMP。
         */
        cJSON_AddStringToObject(item, "mode",
                                filtered[i].recommended_mode.c_str());
        cJSON_AddStringToObject(item, "pairwise",
                                filtered[i].recommended_pairwise.c_str());
        cJSON_AddBoolToObject(item, "mixed", filtered[i].mixed_security);
        cJSON_AddItemToArray(list, item);
    }
    cJSON_AddNumberToObject(root, "count", static_cast<double>(count));
    cJSON_AddBoolToObject(root, "truncated", filtered.size() > count);
    cJSON_AddItemToObject(root, "list", list);

    char *json = cJSON_PrintUnformatted(root);
    if (!json)
    {
        cJSON_Delete(root);
        result(-1);
        return;
    }
    result(json);
    cJSON_free(json);
    cJSON_Delete(root);
}

void Task::Network::GetBleWifiCurrentInfo::handle()
{
    WifiCurrentInfo info;
    if (!CWifiManager::instance()->getCurrentWifiInfo(info))
    {
        dlog_warn("BLE获取当前WiFi信息失败：wpa_supplicant状态不可用");
        result(-1);
        return;
    }

    cJSON *root = cJSON_CreateObject();
    if (!root)
    {
        result(-1);
        return;
    }
    cJSON_AddBoolToObject(root, "connected", info.connected);
    cJSON_AddBoolToObject(root, "network_available", info.network_available);
    cJSON_AddStringToObject(root, "ssid", info.ssid.c_str());
    cJSON_AddStringToObject(root, "bssid", info.bssid.c_str());
    cJSON_AddStringToObject(root, "security", info.security.c_str());
    cJSON_AddNumberToObject(root, "frequency", info.frequency);
    cJSON_AddStringToObject(root, "ip_address", info.ip_address.c_str());
    cJSON_AddStringToObject(root, "subnet_mask", info.subnet_mask.c_str());
    cJSON_AddStringToObject(root, "gateway", info.gateway.c_str());
    cJSON_AddStringToObject(root, "dns", info.dns.c_str());

    char *json = cJSON_PrintUnformatted(root);
    if (!json)
    {
        cJSON_Delete(root);
        result(-1);
        return;
    }
    result(json);
    cJSON_free(json);
    cJSON_Delete(root);
}

void Task::Network::SetWifiStaInfo::handle()
{
#if CAP_BLUETOOTH
    ProvisioningOperationGuard provisioningGuard(
        ::Network::WIFI_PROVISIONING_WEB);
    if (!provisioningGuard.locked())
    {
        result(-1);
        return;
    }
#endif
    ::Network::WifiStaInfo_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    
    bool EnhancedMode = false; 
    std::string resultStr = "[]"; 
    
    CWifiManager::instance()->setWifiEnhancedMode(stInfo.bEnableBoost);        
    
    set_wifi_config(stInfo);

    if(stInfo.bEnableWifi)
    {
    /* wifi初始化 */
        int nRet = CWifiManager::instance()->init();
        if (nRet < OK)
        {
            dlog_error("wifi管理模块初始化失败：%d", nRet);
            result(resultStr);
            return;
        }

        auto scanResults = CWifiManager::instance()->scanWifi(); 
        std::cout << "===== WiFi 扫描开始，共发现 " << scanResults.size() << " 个热点 =====" << std::endl;
        // 1. 创建根对象 (cJSON 风格)
        cJSON* rootObj = cJSON_CreateObject();
        cJSON* apArray = cJSON_CreateArray(); // 创建数组

        for (const auto& ap : scanResults) 
        {
            cJSON* apObj = cJSON_CreateObject(); // 创建单个对象


            std::cout << "[SCAN] SSID: " << ap.ssid 
                      << " | 信号: " << ap.signal_level << " dBm"
                      << " | 加密: " << ap.security_type
                      << std::endl;
            // 添加字符串字段
            cJSON_AddStringToObject(apObj, "ssid", ap.ssid.c_str());
            cJSON_AddStringToObject(apObj, "security_type", ap.security_type.c_str());
            cJSON_AddStringToObject(apObj, "band", ap.band.c_str());
            
            // 添加布尔字段
            cJSON_AddBoolToObject(apObj, "is_current", ap.is_current);

            // 处理信号强度 (rssi)
            std::string rssiText;
            if(ap.signal_level >= -50) rssiText = "极强";
            else if(ap.signal_level >= -70) rssiText = "强";
            else if(ap.signal_level >= -80) rssiText = "较差";
            else rssiText = "极差";
            
            cJSON_AddStringToObject(apObj, "rssi", rssiText.c_str());
            // 也可以顺便加上原始数值
            cJSON_AddNumberToObject(apObj, "signal_value", ap.signal_level);

            // 将对象加入数组
            cJSON_AddItemToArray(apArray, apObj);
        }

        // 将数组加入根对象
        cJSON_AddItemToObject(rootObj, "list", apArray);

        // 处理增强模式
        // if(stInfo.bEnableBoost)
        // {
        //     EnhancedMode = CWifiManager::instance()->setWifiEnhancedMode();
        //     cJSON_AddBoolToObject(rootObj, "enhancedMode", EnhancedMode);
        // }


        // 2. 序列化为字符串
        char* jsonStr = cJSON_PrintUnformatted(rootObj);
        if (jsonStr) {
            resultStr = jsonStr;
            free(jsonStr); // cJSON_PrintUnformatted 分配的内存需要手动释放
        }

        // 3. 释放 cJSON 对象树，防止内存泄漏
        cJSON_Delete(rootObj); 
    }
    else
    {
        // WiFi 未启用
        cJSON* emptyObj = cJSON_CreateObject();
        cJSON_AddStringToObject(emptyObj, "status", "wifi_disabled");
        
        char* jsonStr = cJSON_PrintUnformatted(emptyObj);
        if (jsonStr) {
            resultStr = jsonStr;
            free(jsonStr);
        }
        cJSON_Delete(emptyObj);
    }

    result(resultStr);
}

void Task::Network::ConnectWifiSta::handle()
{
#if CAP_BLUETOOTH
    const ::Network::WifiProvisioningOwner owner = provisioningOwnerFromRequest(
        m_data, verify_requester(Common::REQUESTER_OPERATION));
    ProvisioningOperationGuard provisioningGuard(owner);
    if (!provisioningGuard.locked())
    {
        ::Network::WifiConnectResult busyResult;
        busyResult.error_code = ::Network::WIFI_CONNECT_BUSY;
        result(Convert::to_string(busyResult), -1);
        return;
    }
    if (owner == ::Network::WIFI_PROVISIONING_BLE &&
        !CWifiManager::instance()->beginBleProvisioningTransaction())
    {
        ::Network::WifiConnectResult snapshotResult;
        snapshotResult.error_code = ::Network::WIFI_CONNECT_UNKNOWN_ERROR;
        result(Convert::to_string(snapshotResult), -1);
        return;
    }
#endif
    ::Network::WifiStaConncet_S stInfo;
    Convert::to_struct(m_taskData, stInfo);

#if CAP_BLUETOOTH
    if (owner == ::Network::WIFI_PROVISIONING_BLE &&
        stInfo.mode == ::Network::WifiSecurityMode::WPA_PERSONAL)
    {
        /*
         * 兼容旧 App：旧扫描响应只返回 WPA2，App 往往固定回传 CCMP，
         * 会导致 WPA/WPA2、CCMP/TKIP 混合热点无法完成协商。BLE Personal
         * 配网由设备统一交给 wpa_supplicant 自动协商；网页等原接口不变。
         */
        if (stInfo.pairwise != "AUTO")
            dlog_info("BLE WiFi配网忽略固定pairwise[%s]，改用自动协商",
                      stInfo.pairwise.c_str());
        stInfo.pairwise = "AUTO";
    }
#endif
    
    ::Network::WifiConnectResult res  = CWifiManager::instance()-> connectToWifi(stInfo);
    result(Convert::to_string(res));
}

void Task::Network::DisconnectWifiSta::handle()
{
#if CAP_BLUETOOTH
    ProvisioningOperationGuard provisioningGuard(
        ::Network::WIFI_PROVISIONING_WEB);
    if (!provisioningGuard.locked())
    {
        result(-1);
        return;
    }
#endif
    bool nRet = CWifiManager::instance()-> disconnectWifi();
    if(nRet)
    {
        result(0);
    }else {
        result(-1);
    }
}

#endif /* CAP_NETWORK_WIFI */

void Task::Network::ReleaseBleProvisioning::handle()
{
#if CAP_BLUETOOTH && CAP_NETWORK_WIFI
    CWifiManager::instance()->releaseProvisioningOwner(
        ::Network::WIFI_PROVISIONING_BLE);
#endif
    result(0);
}

void Task::Network::CancelBleProvisioning::handle()
{
    bool restored = true;
#if CAP_BLUETOOTH && CAP_NETWORK_WIFI
    restored = CWifiManager::instance()->cancelBleProvisioningTransaction();
#endif
#if CAP_BLUETOOTH && CAP_GARBAGE_STATION_PLATFORM
    ::Network::Platform_Info_t previousPlatform;
    bool restorePlatform = false;
    {
        std::lock_guard<std::mutex> lock(g_blePlatformTransactionMutex);
        if (g_blePlatformTransactionActive)
        {
            previousPlatform = g_blePreviousPlatformConfig;
            g_blePlatformTransactionActive = false;
            restorePlatform = true;
        }
    }
    if (restorePlatform)
    {
        CPlatformManager *platform = CPlatformManager::instance();
        auto platformLock = platform->lock_platform_operation();
        bool platformRestored = platform->apply_platform_config(previousPlatform) &&
                                platform->save_config();
        if (platformRestored)
        {
            if (previousPlatform.enable)
                platformRestored = platform->reconnect_from_persisted_config() == OK;
            else
                platform->disable_mqtt_for_platform();
        }
        if (!platformRestored)
            dlog_error("BLE取消配网：恢复原平台配置失败");
        restored = restored && platformRestored;
    }
#endif
#if CAP_BLUETOOTH && CAP_NETWORK_WIFI
    CWifiManager::instance()->releaseProvisioningOwner(
        ::Network::WIFI_PROVISIONING_BLE);
#endif
    result(restored ? 0 : -1);
}

void Task::Network::CommitBleProvisioning::handle()
{
#if CAP_BLUETOOTH && CAP_NETWORK_WIFI
    CWifiManager::instance()->commitBleProvisioningTransaction();
#endif
#if CAP_BLUETOOTH && CAP_GARBAGE_STATION_PLATFORM
    {
        std::lock_guard<std::mutex> lock(g_blePlatformTransactionMutex);
        g_blePlatformTransactionActive = false;
    }
#endif
#if CAP_BLUETOOTH && CAP_NETWORK_WIFI
    CWifiManager::instance()->releaseProvisioningOwner(
        ::Network::WIFI_PROVISIONING_BLE);
#endif
    result(0);
}

#if CAP_NETWORK_WIFI

void Task::Network::SetConfigWifiIpv4::handle()
{
    // ::Network::WifiIpv4Config_S stInfo;
    // Convert::to_struct(m_taskData, stInfo);
    // int nRet = CWifiManager::instance()-> setWifiIpv4Config(stInfo);
    
    result(0);
    
}
void Task::Network::GetConfigWifiIpv4::handle()
{
    ::Network::WifiIpv4Config_S stInfo;
    bool nRet = CWifiManager::instance()-> getWifiIpv4Config(stInfo);
    result(Convert::to_string(stInfo));
}

#endif

#if CAP_NETWORK_4G
void Task::Network::Get4GInfo::handle()
{
    ::Network::SIM_Info_t info;
    int nRet = FourGManager::instance()-> init();
    if(nRet != 0)
    {
        result(-1);
        return;
    }
    nRet = FourGManager::instance()-> getSimInfo(info);
    if(nRet == 0)
    {
        const bool dataConnected = FourGManager::instance()->isDataConnected();
        const bool internetAccessible =
            FourGManager::instance()->has4GInternetAccess();
        const std::string infoJson = Convert::to_string(info);
        cJSON *root = cJSON_Parse(infoJson.c_str());
        if (!root)
        {
            result(-1);
            return;
        }
        /* 状态查询不回传APN密码；BLE会话已加密也遵守最小暴露原则。 */
        cJSON_DeleteItemFromObject(root, "password");
        cJSON_AddBoolToObject(root, "data_connected", dataConnected);
        cJSON_AddBoolToObject(root, "internet_accessible", internetAccessible);
        cJSON_AddStringToObject(root, "interface", "usb0");
        char *json = cJSON_PrintUnformatted(root);
        if (!json)
        {
            cJSON_Delete(root);
            result(-1);
            return;
        }
        result(json);
        cJSON_free(json);
        cJSON_Delete(root);
    }
    else
    {
        result(-1);
    }
}

void Task::Network::Set4GInfo::handle()
{
    ::Network::Network_4G_Config_t stInfo;
    Convert::to_struct(m_taskData, stInfo);
    int nRet = FourGManager::instance()-> init();
    if(nRet != 0)
    {
        result(-1);
        return;
    }
    nRet = FourGManager::instance()-> setConfig(stInfo);
    if(nRet == 0)
    {
        /* 操作日志-远程配置无线拨号 */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_SET_DIAL_PARAM;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
        result(0);
    }
    else
    {
        dlog_error("[4G] Set4GInfo failed, ret=%d", nRet);
        result(-1);
    }
}
#endif

#if CAP_NETWORK_WIFI
void Task::Network::SetHotspot::handle()
{
    ::Network::HotspotConfig stInfo;
    // APConfig ap_cfg;
    Convert::to_struct(m_taskData, stInfo);
    if(stInfo.enabled)
    {
        if(stInfo.password == stInfo.confirmPassword)
        {
            // ap_cfg.ssid = stInfo.ssid;
            // ap_cfg.password = stInfo.password;
            // ap_cfg.confirm_password = stInfo.confirmPassword;
            // if(stInfo.encryptionType == "AES")
            // {
            //     ap_cfg.encryption = EncryptionType::AES;
            // }else if(stInfo.encryptionType == "TKIP")
            // {
            //     ap_cfg.encryption = EncryptionType::TKIP;
            // }else if(stInfo.encryptionType == "TKIP_AES")
            // {
            //     ap_cfg.encryption = EncryptionType::TKIP_AES;
            // }
            // if (!HostapdManager::instance()->SetNetworkConfig(ap_cfg)) {
            //     std::cerr << "Config Error" << std::endl;
            //     result(1);
            //     return;
            // }
            /* 先校验参数，再关闭 WiFi STA，避免无效热点配置导致现有 WiFi 被断开。 */
            if (stInfo.ssid.empty() || stInfo.ssid.length() > 32)
            {
                printf("初始化失败：热点参数无效（SSID 长度必须为 1-32）！\n");
                result(1);
                return;
            }
            // HostapdManager::instance()->set_hostapd_config(stInfo);
            // DHCPConfig dhcp_cfg;
            // dhcp_cfg.interface = "wlan0";
            // dhcp_cfg.gateway = "192.168.4.1";
            // HostapdManager::instance()->SetDHCPConfig(dhcp_cfg);
            CWifiManager::instance()->deinit();/*关闭WiFi功能 */
            // auto ret = HostapdManager::instance()->Init("eth0");
            auto ret = HostapdManager::instance()->Init(stInfo, "eth0");
            if (ret != InitResult::SUCCESS) {
                switch (ret) {
                    case InitResult::ERR_AP_CONFIG:
                    case InitResult::ERR_SSID_EMPTY:
                        // printf("初始化失败：SSID 不能为空！\n");
                        printf("初始化失败：热点参数无效（SSID 长度必须为 1-32）！\n");
                        result(1);
                        break;
                    case InitResult::ERR_CONFIG_FILE:
                        printf("初始化失败：无法写入配置文件，请检查权限！\n");
                        result(3);
                        break;
                    case InitResult::ERR_STARTUP_FAILED:
                        printf("初始化失败：热点进程启动失败（可能是密码太短或配置冲突）！\n");
                        result(4);
                        break;
                    default:
                        printf("初始化失败：未知错误！\n");
                        result(5);
                        break;
                }
                return;
            } else {
                printf("热点启动成功！\n");
                HostapdManager::instance()->set_hostapd_config(stInfo);
                result(0);
            }
            // result(0);
        }
        else
        {
            std::cerr << "热点密码和确认密码不一致" << std::endl;
            result(2);
        }
    }
    else {
        HostapdManager::instance()->Deinit();
        // stInfo.clear();
        HostapdManager::instance()->set_hostapd_config(stInfo);
        result(0);
    }
    
    
}
void Task::Network::GetHotspot::handle()
{
    ::Network::HotspotConfig stInfo;
    HostapdManager::instance()->get_hostapd_config(stInfo);
    result(Convert::to_string(stInfo));
}
void Task::Network::GetHotspotConn::handle()
{
    auto clients = HostapdManager::instance()->GetConnectedDevices();
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        std::cerr << "Failed to  create JSON object" << std::endl;
        return;
    }

    cJSON_AddStringToObject(root, "status", "success");
    cJSON_AddNumberToObject(root, "total", clients.size());

    cJSON *devices_array = cJSON_CreateArray();
    if (devices_array == NULL) {
        cJSON_Delete(root); 
        return;
    }
    

    for (const auto& c : clients) {

        cJSON *device_item = cJSON_CreateObject();
        
        cJSON_AddNumberToObject(device_item, "index", c.index);
        cJSON_AddStringToObject(device_item, "mac", c.mac.c_str());
        cJSON_AddStringToObject(device_item, "ip", c.ip.c_str());
        cJSON_AddStringToObject(device_item, "conn_time", c.conn_time.c_str());

        cJSON_AddItemToArray(devices_array, device_item);
    }
    cJSON_AddItemToObject(root, "devices", devices_array);
    
    char *json_string = cJSON_Print(root);

    if (json_string != NULL) {
        std::cout << "=== JSON Output ===" << std::endl;
        std::cout << json_string << std::endl;
        
        result(json_string);
    }
    free(json_string);
    
    cJSON_Delete(root);
}
#endif

#if CAP_GARBAGE_STATION_PLATFORM
void Task::Network::ConnPlatform::handle()
{
    ::Network::Platform_Info_t stInfo;
    CPlatformManager::LoginResponse out_response;

    Convert::to_struct(m_taskData, stInfo);
    CPlatformManager *pPlatformManager = CPlatformManager::instance();
   
    /*
     * 网页保存与 WiFi/4G 切换重连必须串行执行，防止 HTTP 登录、MQTT 重建和配置写入混用两套参数。
     * 锁覆盖本次保存的完整业务序列，包含失败回滚、设备注册和 RTMP 更新。
     */
    auto platformOperationLock = pPlatformManager->lock_platform_operation();

#if CAP_BLUETOOTH && CAP_NETWORK_4G
    if (isBleInternalRequest(
            m_data, verify_requester(Common::REQUESTER_OPERATION)) &&
        !FourGManager::instance()->hasUsableInternetAccess())
    {
        dlog_warn("BLE平台连接被拒绝：4G和有线均无法访问公网");
        result("{\"connection_status\":false,\"reason\":\"internet_unavailable\"}", -1);
        return;
    }
#endif

#if CAP_BLUETOOTH
    if (isBleInternalRequest(
            m_data, verify_requester(Common::REQUESTER_OPERATION)))
    {
        std::lock_guard<std::mutex> lock(g_blePlatformTransactionMutex);
        if (!g_blePlatformTransactionActive)
        {
            pPlatformManager->getplatforminfo(g_blePreviousPlatformConfig);
            g_blePlatformTransactionActive = true;
            dlog_info("BLE配网：已保存平台配置回滚快照");
        }
    }
#endif

//     #if defined(ENABLE_TVSDK_SRC) && !CAP_IO_EXTERNAL_DDR_00S
//     /* 无外置 DDR 的资源受限机型才限制平台与 TVSDK 同时运行。 */
//     if (stInfo.enable &&
//         ControlManage::instance()->tvsdk_reserve_for_platform() < OK)
//     {
//         /* TVSDK 已连接时不修改平台配置，也不发起 HTTP/MQTT/RTMP 连接。 */
//         dlog_warn("平台连接请求失败：TVSDK 当前已连接");
//         result(-1);
//         return;
//     }
// #endif
   
    /* 登录失败时恢复旧运行时配置，避免旧 MQTT/RTMP 会话与新参数混用。 */
    ::Network::Platform_Info_t stPreviousInfo;
    pPlatformManager->getplatforminfo(stPreviousInfo);
    if (!pPlatformManager->apply_platform_config(stInfo))
    {
        dlog_error("网页提交的平台配置参数不完整或端口无效");
        result(-1);
        return;
    }

    bool success = pPlatformManager->login(
        stInfo.server_ip, 
        stInfo.server_port, 
        stInfo.user, 
        stInfo.password, 
        stInfo.enable,
        stInfo.Custom,
        out_response
    );
    if (!stInfo.enable) /* 关闭平台接入 */
    {
        /* login() 在 enable=false 时不会保存配置，需手动持久化禁用状态 */
        pPlatformManager->save_config();
        /* 停止 RTMP 推流 */
        pPlatformManager->relogin_and_update_stream();
        /* 在断开 MQTT 前通知平台*/
        pPlatformManager->disable_mqtt_for_platform();
        result(0);
        return;
    }
    if(success){

        /* 切换平台时必须先释放旧 MQTT 会话，才能连接新的 Broker。 */
        if(pPlatformManager->restart_mqtt() != OK)
        {
            dlog_warn("平台登陆成功，但 MQTT 初始化失败");
        }
        const bool bRegistered = pPlatformManager->register_current_device(
            out_response.data.access_token,
            stInfo.user,
            stInfo.password);

        /* 登录成功，触发 RTMP 推流地址热更新 */
        pPlatformManager->relogin_and_update_stream();

        cJSON *pRoot = cJSON_CreateObject();
        cJSON *pData = cJSON_CreateObject();
        if (pRoot == nullptr || pData == nullptr)
        {
            cJSON_Delete(pData);
            cJSON_Delete(pRoot);
            dlog_error("创建平台登录响应失败");
            result(-1);
            return;
        }
        
        cJSON_AddNumberToObject(pRoot, "status_code", out_response.status_code);
        cJSON_AddStringToObject(pRoot, "status", out_response.status.c_str());
        cJSON_AddStringToObject(pRoot, "message", out_response.message.c_str());
        cJSON_AddBoolToObject(pRoot, "connection_status", bRegistered);
        cJSON_AddItemToObject(pRoot, "data", pData);
        cJSON_AddStringToObject(pData, "access_token", out_response.data.access_token.c_str());
        cJSON_AddStringToObject(pData, "token_type", out_response.data.token_type.c_str());
        cJSON_AddNumberToObject(pData, "expires_in", out_response.data.expires_in);
        cJSON_AddStringToObject(pData, "phone", out_response.data.phone.c_str());
        cJSON_AddBoolToObject(pData, "need_modify_password", out_response.data.need_modify_password);

        char *pJson = cJSON_PrintUnformatted(pRoot);
        if (pJson == nullptr)
        {
            cJSON_Delete(pRoot);
            dlog_error("序列化平台登录响应失败");
            result(-1);
            return;
        }

        result(pJson);
        cJSON_free(pJson);
        cJSON_Delete(pRoot);
    }
    else {
        /* HTTP 登录未成功时恢复原平台参数，继续保持原有连接状态。 */
        pPlatformManager->apply_platform_config(stPreviousInfo);
        result(-1);
    }
}

void Task::Network::storePlatformDevices::handle()
{

    ::Network::Platform_Store_Info_t stInfo;
    
    Convert::to_struct(m_taskData, stInfo);
    if(!stInfo.access_token.empty()){
    
        ::System::DeviceInfo_S stDeviceInfo;
        CPlatformManager::StoreDevice req;
        CPlatformManager::StoreResponse resp;
        ::Network::Info_S NetstInfo;
        Video_NS::VideoConfig_S stVideoConfig;
        StorageManage_NS::StorageManage_S stStorageManageParam;

        SystemManage::instance()->get_device_info(stDeviceInfo);
        
        CNetworkManage::instance()->get_system_networkInfo(NetstInfo);
        
        /* 仅判断第一码流 */
        stVideoConfig.nId = 0;
        CAVConfigure::instance()->get_configure(stVideoConfig);

#if CAP_LOCAL_STORAGE
        CStorageManage::instance()->get_storageManage_param(stStorageManageParam);
#endif

        // req.sn =  std::to_string(stDeviceInfo.deviceID);
        req.sn =  stDeviceInfo.serialNumber;
        req.name = stDeviceInfo.deviceName;
        req.version = stDeviceInfo.systemVersion;
        req.account = stInfo.user;
        req.password = stInfo.password;
        req.ip = NetstInfo.stIp.ipv4Ip;
        req.port=554;
        req.mac_address =NetstInfo.stIp.physicalAddress;
        req.protocol = "rtsp"; 
        req.resolution =  std::to_string(stVideoConfig.stVideoResolution.nWidth) +"x" +  std::to_string(stVideoConfig.stVideoResolution.nHeight);
        req.storage = stStorageManageParam.strAvailableSpace;
        if (!stStorageManageParam.strAvailableSpace.empty() && !stStorageManageParam.strRecordRemainingSpace.empty()) {
            req.use_storage = std::to_string(std::stof(stStorageManageParam.strAvailableSpace)-std::stof(stStorageManageParam.strRecordRemainingSpace));
        }
        else {
            req.use_storage ="10";
            req.storage = "10";
        }
        
        CPlatformManager::instance()->storeDevice(req, stInfo.access_token,resp);
        if(resp.status=="success" && resp.status_code == 200)
        {
            result(0);
        }
        else {
            result(-1);
        }

    }
    else {
        result(-1);
    }
}

void Task::Network::GetConnPlatformInfo::handle()
{
    CPlatformManager *pPlatformManager = CPlatformManager::instance();
    auto platformOperationLock = pPlatformManager->lock_platform_operation();
    ::Network::Platform_Info_t stInfo;
    pPlatformManager->getplatforminfo(stInfo);

    /* 页面查询不受启用配置限制，每次都提交一次 MQTT 在线心跳。 */
    const int nHeartbeatRet = pPlatformManager->publish_device_status(true, "web_query");
    const bool bConnected = (nHeartbeatRet == OK);
    const std::string strConfigJson = Convert::to_string(stInfo);
    cJSON *pRoot = cJSON_Parse(strConfigJson.c_str());
    if (pRoot == nullptr)
    {
        dlog_error("解析业务平台接入配置失败");
        result(-1);
        return;
    }

    cJSON_AddStringToObject(pRoot, "status", bConnected ? "success" : "failed");
    cJSON_AddBoolToObject(pRoot, "connection_status", bConnected);
    cJSON_AddStringToObject(pRoot, "access_token", pPlatformManager->get_access_token().c_str());

    char *pJson = cJSON_PrintUnformatted(pRoot);
    if (pJson == nullptr)
    {
        cJSON_Delete(pRoot);
        dlog_error("序列化业务平台接入信息失败");
        result(-1);
        return;
    }

    result(pJson);
    cJSON_free(pJson);
    cJSON_Delete(pRoot);
}
#endif

#ifdef ENABLE_GAT1400_SRC
void Task::Network::GetGat1400Info::handle()
{
    ::Network::Gat1400Client_S stInfo;
    GAT1400::CGAT1400::instance()->getGat1400Config(stInfo);
    result(Convert::to_string(stInfo));
}

void Task::Network::SetGat1400Info::handle()
{
    ::Network::Gat1400Client_S stInfo;
    Convert::to_struct(m_taskData, stInfo);
    /* 设置的参数写入配置文件 */
    Convert::write_file(GAT1400_CONFIG_FILE, stInfo);

    int nRet = GAT1400::CGAT1400::instance()->init();
    if (nRet == OK)
    {
        /* 操作日志-远程配置智能平台（网页"智能平台"页调 AC_SET_GAT1400_INFO） */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_CONFIG_PLATFORM;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
    }
    result(nRet);
}
#endif
