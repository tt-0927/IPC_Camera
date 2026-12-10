/***
 * @FilePath     : upnp_manage.cpp
 * @Author       : tianl (tianl@kfb.cn)
 * @Date         : 2025-03-19 14:16:09
 * @LastEditors  : huangjunda
 * @LastEditTime : 2025-07-21 09:05:11
 * @Description  : upnp管理实现
 */

#include <algorithm>
#include <set>
#include <sys/stat.h>
#include <ostream>
#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "edukit_network.h"
#include "upnp_manage.h"

#include "network_convert.h"
#include "convert_interface.h"
#include "path_define.h"
#include "IpcRet.h"

CUpnpManage::CUpnpManage() : m_upnpFile(UPNP_CONFIG_FILE), m_portFile(PORT_CONFIG_FILE)
{
}

CUpnpManage::~CUpnpManage()
{
}

bool CUpnpManage::file_exists(const std::string &strFilename)
{
    struct stat stFile;
    return (stat(strFilename.c_str(), &stFile) == 0) && S_ISREG(stFile.st_mode);
}

/* 端口类型转中文名，日志和状态打印给现场调试看 */
static const char *port_type_name(Network::PortType_E enPortType)
{
    switch (enPortType)
    {
    case Network::PortType_E::HTTP_PORT_TYPE:
        return "HTTP端口";
    case Network::PortType_E::RTSP_PORT_TYPE:
        return "RTSP端口";
    case Network::PortType_E::HTTPS_PORT_TYPE:
        return "HTTPS端口";
    case Network::PortType_E::SERVER_PORT_TYPE:
        return "服务端口";
    default:
        return "未知端口类型";
    }
}

void CUpnpManage::set_auto_extern_port(std::vector<Network::PortMap_S> &vecPortMap)
{
    for (auto &port : vecPortMap)
    {
        switch (port.enPortType)
        {
        case Network::PortType_E::HTTP_PORT_TYPE:
            port.nExternPort = UPNP_HTTP_PORT;
            break;
        case Network::PortType_E::RTSP_PORT_TYPE:
            port.nExternPort = UPNP_RTSP_PORT;
            break;
        case Network::PortType_E::HTTPS_PORT_TYPE:
            port.nExternPort = UPNP_HTTPS_PORT;
            break;
        case Network::PortType_E::SERVER_PORT_TYPE:
            port.nExternPort = UPNP_SERVER_PORT;
            break;
        default:
            break;
        }
    }
}

bool CUpnpManage::is_supported_port_type(Network::PortType_E enPortType) const
{
    return std::any_of(m_currentConfig.portMap.begin(),
                       m_currentConfig.portMap.end(),
                       [enPortType](const Network::PortMap_S &stPort)
                       {
                           return stPort.enPortType == enPortType;
                       });
}

int CUpnpManage::check_port_map(const Network::PortMapConfig_S &stPortMapConfig)
{
    /* 关闭映射时不校验：否则界面上残留的重复端口会把关闭操作一起卡住，用户没法改回合法值 */
    if (!stPortMapConfig.bEnablePortMap)
    {
        return OK;
    }

    std::set<int> setExternPort;
    for (const auto &port : stPortMapConfig.portMap)
    {
        /* 设备侧没有这类端口的内部端口，不会真下发映射，也就不参与重复校验 */
        if (!is_supported_port_type(port.enPortType))
        {
            continue;
        }

        if (port.nExternPort < 1 || port.nExternPort > 65535)
        {
            dlog_error("外部端口超出范围，%s 外部端口:%d 合法范围:1-65535", port_type_name(port.enPortType), port.nExternPort);
            return ERR_PARAM;
        }

        /* 网关上"外部端口+协议"是映射条目的唯一键，协议固定为 TCP，所以同一外部端口只能出现一次 */
        if (!setExternPort.insert(port.nExternPort).second)
        {
            dlog_error("外部端口重复，%s 外部端口:%d；同一外部端口只能映射一个内部服务，"
                       "重复时网关上后一次映射会覆盖前一次，导致前面的服务无法从外网访问",
                       port_type_name(port.enPortType),
                       port.nExternPort);
            return ERR_WEB_PORT_MAP_REPEAT;
        }
    }

    return OK;
}

/* 静态函数-完成命令回调 */
static int action_callback(Upnp_EventType eventType, const void *event, void *cookie)
{
    if (eventType == UPNP_CONTROL_ACTION_COMPLETE)
    {
        /* 提取上下文中的端口信息 */
        auto *pPortMap = static_cast<Network::PortMap_S *>(cookie);
        CUpnpManage::instance()->process_action_complete(event, *pPortMap);
    }
    return UPNP_E_SUCCESS;
}
/* 静态函数事件回调 */
int CUpnpManage::event_callback(int eventType, void *event, void *cookie)
{
    CUpnpManage::instance()->handle_event(eventType, event);
    return UPNP_E_SUCCESS;
}

void CUpnpManage::print_status()
{
    std::lock_guard<std::mutex> lock(m_deviceMutex);

    std::cout << "\n=== UPnP 状态报告 ===" << std::endl;
    std::cout << "外部IP: " << m_externalIP << std::endl;
    std::cout << "发现设备数量: " << m_mapdevices.size() << std::endl;

    // 打印端口映射状态
    std::cout << "\n端口映射配置：" << std::endl;
    for (const auto &port : m_currentConfig.portMap)
    {
        std::cout << "类型:" << port_type_name(port.enPortType) << " 外埠:" << port.nExternPort << "->内埠:" << port.nInternalPort
                  << " 状态:" << (port.nStatus ? "已映射" : "未映射") << " 外部IP:" << port.externIp << std::endl;
    }

    // 打印设备列表
    if (!m_mapdevices.empty())
    {
        std::cout << "\n已发现设备：" << std::endl;
        for (const auto &stDeviceItem : m_mapdevices)
        {
            std::cout << "UDN: " << stDeviceItem.first << "\n  服务类型: " << stDeviceItem.second.strServiceType
                      << "\n  控制地址: " << stDeviceItem.second.strControlURL << "\n"
                      << std::endl;
        }
    }
    std::cout << "============================\n" << std::endl;
}

int CUpnpManage::init()
{
    /* 内部端口；先给默认值，配置文件缺项时不至于读未初始化的栈内存 */
    int nHttpPort = UPNP_HTTP_PORT, nRtspPort = UPNP_RTSP_PORT, nHttpsPort = UPNP_HTTPS_PORT, nServerPort = UPNP_SERVER_PORT;
    /* 外部映射端口，同样给默认值兜底 */
    int nEHttpPort = UPNP_HTTP_PORT, nERtspPort = UPNP_RTSP_PORT, nEHttpsPort = UPNP_HTTPS_PORT, nEServerPort = UPNP_SERVER_PORT;
    Network::PortConfig_S stPortConfig;
    if (!file_exists(m_upnpFile))
    {
        dlog_info("upnp外部端口获取默认端口");
        /* 默认不启用端口映射 */
        m_currentConfig.bEnablePortMap = false;
        /*  默认映射类型设为自动 */
        m_currentConfig.nMapType = 1;
        /* 默认端口 */
        nEHttpPort = UPNP_HTTP_PORT;
        nERtspPort = UPNP_RTSP_PORT;
        nEHttpsPort = UPNP_HTTPS_PORT;
        nEServerPort = UPNP_SERVER_PORT;
    }
    else
    {
        dlog_info("upnp外部端口获取已配置端口");
        Network::PortMapConfig_S stConfig;
        Convert::read_file(m_upnpFile, stConfig);
        m_currentConfig.strName = stConfig.strName;
        m_currentConfig.bEnablePortMap = stConfig.bEnablePortMap;
        m_currentConfig.nMapType = stConfig.nMapType;
        for (auto &port : stConfig.portMap)
        {
            switch (port.enPortType)
            {
            case Network::PortType_E::HTTP_PORT_TYPE:
                nEHttpPort = port.nExternPort;
                break;
            case Network::PortType_E::RTSP_PORT_TYPE:
                nERtspPort = port.nExternPort;
                break;
            case Network::PortType_E::HTTPS_PORT_TYPE:
                nEHttpsPort = port.nExternPort;
                break;
            case Network::PortType_E::SERVER_PORT_TYPE:
                nEServerPort = port.nExternPort;
                break;
            default:
                break;
            }
        }
    }

    if (!file_exists(m_portFile))
    {
        dlog_info("upnp内部端口获取默认端口");
        /* 默认端口 */
        nHttpPort = UPNP_HTTP_PORT;
        nRtspPort = UPNP_RTSP_PORT;
        nHttpsPort = UPNP_HTTPS_PORT;
        nServerPort = UPNP_SERVER_PORT;

        stPortConfig.nHttpPort = nHttpPort;
        stPortConfig.nRtspPort = nRtspPort;
        stPortConfig.nHttpsPort = nHttpsPort;
        stPortConfig.nServerPort = nServerPort;
        Convert::write_file(m_portFile, stPortConfig);
    }
    else
    {
        dlog_info("upnp内部端口获取已配置端口");
        Convert::read_file(m_portFile, stPortConfig);
        nHttpPort = stPortConfig.nHttpPort;
        nRtspPort = stPortConfig.nRtspPort;
        nHttpsPort = stPortConfig.nHttpsPort;
        nServerPort = stPortConfig.nServerPort;
    }
    dlog_info("初始化映射端口 http(%d->%d) rtsp(%d->%d) https(%d->%d) server(%d->%d)",
              nHttpPort,
              nEHttpPort,
              nRtspPort,
              nERtspPort,
              nHttpsPort,
              nEHttpsPort,
              nServerPort,
              nEServerPort);
    /* 初始化默认端口映射项；服务端口当前没有本地服务，仅保留默认 8000 的映射槽位 */
    m_currentConfig.portMap = {
        {  Network::PortType_E::HTTP_PORT_TYPE,  nEHttpPort, UPNP_EMTPY_IP,  nHttpPort, 0 },
        {  Network::PortType_E::RTSP_PORT_TYPE,  nERtspPort, UPNP_EMTPY_IP,  nRtspPort, 0 },
        { Network::PortType_E::HTTPS_PORT_TYPE, nEHttpsPort, UPNP_EMTPY_IP, nHttpsPort, 0 },
        {  Network::PortType_E::SERVER_PORT_TYPE, nEServerPort, UPNP_EMTPY_IP, nServerPort, 0 }
    };
    /* 老版本固件可能已经存下重复外部端口，配置文件不带校验，这里只告警提示重新保存，不改变原有加载行为 */
    if (check_port_map(m_currentConfig) != OK)
    {
        dlog_error("upnp配置文件中的外部端口存在重复，请在端口映射页面重新保存一份合法配置");
    }
    int nRet = 0;
    if (m_currentConfig.bEnablePortMap)
    {
        nRet = init_upnp();
        if (0 == nRet)
        {
            search_device(UPNP_TIMEOUT);
        }
    }
    return nRet;
}

int CUpnpManage::set_port_map(Network::PortMapConfig_S stPortMapConfig)
{
    /* 自动映射模式的外部端口由默认值决定；先套用默认值再校验，避免拿界面上的历史值误判重复 */
    if (stPortMapConfig.bEnablePortMap && stPortMapConfig.nMapType == 1)
    {
        set_auto_extern_port(stPortMapConfig.portMap);
    }

    /* 校验放在改动 m_currentConfig 和网关映射之前：不通过时设备侧配置保持原样 */
    int nRet = check_port_map(stPortMapConfig);
    if (nRet != OK)
    {
        return nRet;
    }

    /* 开启upnp搜索 */
    if (stPortMapConfig.bEnablePortMap && !m_currentConfig.bEnablePortMap)
    {
        dlog_info("==========开启upnp功能==========");
        if (stPortMapConfig.bEnablePortMap)
        {
            if (0 == init_upnp())
            {
                search_device(UPNP_TIMEOUT);
            }
        }
    }
    /* 关闭upnp功能 */
    else if (!stPortMapConfig.bEnablePortMap && m_currentConfig.bEnablePortMap)
    {
        dlog_info("==========关闭upnp功能==========");
        /* 取消设备映射 */
        if (!m_currentConfig.portMap.empty())
        {
            for (auto &port : m_currentConfig.portMap)
            {
                if (port.nStatus)
                {
                    remove_port_mapping(port);
                }
            }
        }
        /* 取消设备搜索 */
        stop_search();
        deinit();
    }
    /* 清空当前的配置信息 */
    else if (stPortMapConfig.bEnablePortMap && m_currentConfig.bEnablePortMap)
    {
        dlog_info("==========重新开启upnp功能==========");
        /* 取消设备映射 */
        if (!m_currentConfig.portMap.empty())
        {
            for (auto &port : m_currentConfig.portMap)
            {
                if (port.nStatus)
                {
                    remove_port_mapping(port);
                    port.nStatus = 0;
                }
            }
        }
        stop_search();
        deinit();
        if (stPortMapConfig.bEnablePortMap)
        {
            if (0 == init_upnp())
            {
                search_device(UPNP_TIMEOUT);
            }
        }
    }

    if (!m_currentConfig.portMap.empty())
    {
        for (auto &port : m_currentConfig.portMap)
        {
            if (port.nStatus)
            {
                port.nStatus = 0;
            }
        }
    }

    /* 更新别名 */
    if (!stPortMapConfig.strName.empty() && 0 != m_currentConfig.strName.compare(stPortMapConfig.strName))
    {
        m_currentConfig.strName = stPortMapConfig.strName;
    }
    m_currentConfig.bEnablePortMap = stPortMapConfig.bEnablePortMap;
    m_currentConfig.nMapType = stPortMapConfig.nMapType;

    /* 按端口类型对齐写入：客户端行数、顺序都可能变，
       按类型匹配既能避免 .at(i) 越界抛异常，也不会把类型和端口错位写进别的槽位 */
    for (const auto &stNewPort : stPortMapConfig.portMap)
    {
        auto itPort = std::find_if(m_currentConfig.portMap.begin(),
                                   m_currentConfig.portMap.end(),
                                   [&stNewPort](const Network::PortMap_S &stPort)
                                   {
                                       return stPort.enPortType == stNewPort.enPortType;
                                   });
        if (itPort == m_currentConfig.portMap.end())
        {
            dlog_warn("客户端下发%s，设备侧暂无对应内部端口配置，本次已忽略", port_type_name(stNewPort.enPortType));
            continue;
        }
        *itPort = stNewPort;
    }

    Convert::write_file(UPNP_CONFIG_FILE, m_currentConfig);

    return 0;
}

int CUpnpManage::get_port_map(Network::PortMapConfig_S &stPortMapConfig)
{
    /* 发送搜索命令 */
    if (m_currentConfig.bEnablePortMap)
    {
        if (m_handle == -1)
        {
            if (0 == init_upnp())
            {
                search_device(UPNP_TIMEOUT);
            }
        }
        else if (m_handle != -1 && m_upnpStaus == OPENED)
        {
            search_device(UPNP_TIMEOUT);
        }
        else
        {
            dlog_info("upnp正在去初始化");
        }
    }

    if (m_currentConfig.portMap.empty())
    {
        dlog_error("获取upnp配置失败");
        return -1;
    }

    stPortMapConfig.strName = m_currentConfig.strName;
    stPortMapConfig.bEnablePortMap = m_currentConfig.bEnablePortMap;
    stPortMapConfig.nMapType = m_currentConfig.nMapType;
    stPortMapConfig.portMap.resize(m_currentConfig.portMap.size());
    for (int i = 0; i < m_currentConfig.portMap.size(); i++)
    {
        stPortMapConfig.portMap.at(i).enPortType = m_currentConfig.portMap.at(i).enPortType;
        stPortMapConfig.portMap.at(i).nExternPort = m_currentConfig.portMap.at(i).nExternPort;
        stPortMapConfig.portMap.at(i).externIp = m_currentConfig.portMap.at(i).externIp;
        stPortMapConfig.portMap.at(i).nInternalPort = m_currentConfig.portMap.at(i).nInternalPort;
        stPortMapConfig.portMap.at(i).nStatus = m_currentConfig.portMap.at(i).nStatus;
    }

    return 0;
}

int CUpnpManage::init_upnp()
{
    if (m_upnpStaus != CLOSED)
    {
        dlog_error("upnp已经初始化或正在去初始化");
        return -1;
    }
    m_upnpStaus = OPENING;
    int nRet = UpnpInit2(NULL, 0);
    if (nRet != UPNP_E_SUCCESS)
    {
        dlog_error("upnp初始化失败, code=%d (%s)", nRet, UpnpGetErrorMessage(nRet));
        m_upnpStaus = CLOSED;
        return -1;
    }
    /* 注册控制点 */
    nRet = UpnpRegisterClient((Upnp_FunPtr) event_callback, this, &m_handle);
    if (nRet != UPNP_E_SUCCESS)
    {
        dlog_error("客户端注册失败 (错误码: %d)", nRet);
        m_upnpStaus = CLOSING;
        UpnpFinish();
        m_upnpStaus = CLOSED;
        return -1;
    }
    m_upnpStaus = OPENED;
    dlog_info("客户端注册成功 (句柄: %d)", m_handle);
    return 0;
}

void CUpnpManage::deinit_thread()
{
    if (m_handle != -1 && m_upnpStaus == OPENED)
    {
        m_upnpStaus = CLOSING;
        UpnpUnRegisterClient(m_handle);
        UpnpFinish();
        m_handle = -1;
        m_mapdevices.clear();
        m_upnpStaus = CLOSED;
        dlog_info("UPnP资源已释放");
    }
    return;
}

int CUpnpManage::deinit()
{
    if (m_upnpStaus == OPENED)
    {
        std::thread tid(&CUpnpManage::deinit_thread, CSingleton<CUpnpManage>::instance());
        tid.detach();
    }
    return 0;
}

void CUpnpManage::start_search()
{
    if (!m_loop)
    {
        m_loop = true;
        m_worker = std::thread(
            [this]
            {
                search_device(3);
            });
    }
}

void CUpnpManage::stop_search()
{
    // if (m_loop)
    //{
    dlog_info("停止设备搜索");

    // m_loop = false;
    // if (m_worker.joinable())
    //{
    //     m_worker.join();
    //     dlog_info("设备搜索线程已停止");
    // }
    //}
}

/* 搜索设备 */
int CUpnpManage::search_device(int nTimeOut)
{
    dlog_info("==开始设备搜索 (超时: %d s)==", nTimeOut);
    // while (m_loop)
    //{
    // dlog_info("===发送搜索命令===");
    int nRet = UpnpSearchAsync(m_handle, nTimeOut, UPNP_ALL_SERVICE, nullptr);
    if (nRet != UPNP_E_SUCCESS)
    {
        dlog_error("搜索请求发送失败 (错误码: %d)", nRet);
        return -1;
    }

    /* 端口映射检测 */
    //  std::this_thread::sleep_for(std::chrono::seconds(30));
    //}
    return 0;
}
/* 添加映射 */
int CUpnpManage::add_port_mapping(Network::PortMap_S stPortMap)
{
    std::lock_guard<std::mutex> lock(m_deviceMutex);
    if (m_mapdevices.empty())
    {
        dlog_error("upnp设备为空");
        return -1;
    }
    auto device = m_mapdevices.begin();
    IXML_Document *pAction = UpnpMakeAction("AddPortMapping", device->second.strServiceType.c_str(), 0, nullptr);
    if (!pAction)
    {
        dlog_error("创建端口映射命令失败");
        return -1;
    }
    /* 获取设备ip */
    std::string strDeviceIp = get_primary_ip();
    ;

    /* 获取端口描述 */
    auto descIt = PORT_TYPE_DESCRIPTION.find(stPortMap.enPortType);
    std::string strDescription = (descIt != PORT_TYPE_DESCRIPTION.end()) ? descIt->second : "Custom Service";

    /* 端口号先落到具名 string：临时 string 在数组声明语句结束就析构，直接存 c_str() 会留下悬空指针 */
    std::string strExternPort = std::to_string(stPortMap.nExternPort);
    std::string strInternalPort = std::to_string(stPortMap.nInternalPort);

    /* 添加端口映射xml参数 */
    const char *pParams[] = { "NewRemoteHost",
                              "",
                              "NewExternalPort",
                              strExternPort.c_str(),
                              "NewProtocol",
                              UPNP_PROTOCOL,
                              "NewInternalPort",
                              strInternalPort.c_str(),
                              "NewInternalClient",
                              strDeviceIp.c_str(),
                              "NewEnabled",
                              UPNP_ENABLE,
                              "NewPortMappingDescription",
                              strDescription.c_str(),
                              "NewLeaseDuration",
                              UPNP_LEASE };

    for (size_t i = 0; i < sizeof(pParams) / sizeof(pParams[0]); i += 2)
    {
        if (UpnpAddToAction(&pAction, "AddPortMapping", device->second.strServiceType.c_str(), pParams[i], pParams[i + 1]) !=
            UPNP_E_SUCCESS)
        {
            dlog_error("添加upnp映射命令失败");
            ixmlDocument_free(pAction);
            return -1;
        }
    }
    /* 创建上下文对象保存端口信息 */
    auto *pContext = new Network::PortMap_S(stPortMap);

    int nRet = UpnpSendActionAsync(m_handle,
                                   device->second.strControlURL.c_str(),
                                   device->second.strServiceType.c_str(),
                                   nullptr,
                                   pAction,
                                   action_callback,
                                   pContext);
    if (nRet == UPNP_E_SUCCESS)
    {
        dlog_info("发送upnp映射命令成功");
    }

    ixmlDocument_free(pAction);
    return 0;
}

int CUpnpManage::remove_port_mapping(Network::PortMap_S stPortMap)
{
    std::lock_guard<std::mutex> lock(m_deviceMutex);
    if (m_mapdevices.empty())
    {
        dlog_error("upnp设备为空");
        return -1;
    }

    auto device = m_mapdevices.begin();
    IXML_Document *pAction = UpnpMakeAction("DeletePortMapping", device->second.strServiceType.c_str(), 0, nullptr);
    if (!pAction)
    {
        dlog_error("创建删除端口映射响应命令失败");
        return -1;
    }
    /* 端口号先落到具名 string，避免数组里保存的是临时 string 析构后的悬空指针 */
    std::string strExternPort = std::to_string(stPortMap.nExternPort);
    /* 删除端口映射xml参数 */
    const char *pParams[] = { "NewRemoteHost", "", "NewExternalPort", strExternPort.c_str(), "NewProtocol", UPNP_PROTOCOL };

    for (size_t i = 0; i < sizeof(pParams) / sizeof(pParams[0]); i += 2)
    {
        if (UpnpAddToAction(&pAction, "DeletePortMapping", device->second.strServiceType.c_str(), pParams[i], pParams[i + 1]) !=
            UPNP_E_SUCCESS)
        {
            dlog_error("添加删除upnp映射命令失败");
            ixmlDocument_free(pAction);
            return -1;
        }
    }
    /* 创建上下文对象保存端口信息 */
    auto *pContext = new Network::PortMap_S(stPortMap);
    int nRet = UpnpSendActionAsync(m_handle,
                                   device->second.strControlURL.c_str(),
                                   device->second.strServiceType.c_str(),
                                   nullptr,
                                   pAction,
                                   action_callback,
                                   pContext);
    if (nRet == UPNP_E_SUCCESS)
    {
        dlog_info("发送upnp映射命令成功");
    }
    ixmlDocument_free(pAction);
    return 0;
}

void CUpnpManage::process_action_complete(const void *pAction, Network::PortMap_S &stPortMap)
{
    const UpnpActionComplete *pUpnpAction = (const UpnpActionComplete *) pAction;
    int errCode = UpnpActionComplete_get_ErrCode(pUpnpAction);
    if (errCode != UPNP_E_SUCCESS)
    {
        dlog_error("=========命令返回失败 错误码：%d 描述：%s========", errCode, UpnpGetErrorMessage(errCode));

        /* 获取控制地址 */
        const char *ctrlUrl = UpnpActionComplete_get_CtrlUrl_cstr(pUpnpAction);
        if (ctrlUrl)
            dlog_error("控制地址: %s", ctrlUrl);

        /* 获取 ActionRequest */
        IXML_Document *req = UpnpActionComplete_get_ActionRequest(pUpnpAction);
        if (req)
        {
            DOMString pReqStr = ixmlDocumenttoString(req);
            dlog_error("错误请求：%s", pReqStr);
            if (pReqStr)
            {
                ixmlFreeDOMString(pReqStr);
            }
        }
        /* 获取 ActionResult */
        IXML_Document *res = UpnpActionComplete_get_ActionResult(pUpnpAction);
        if (res)
        {
            DOMString pResStr = ixmlDocumenttoString(res);
            dlog_error("错误响应：%s", pResStr);
            if (pResStr)
            {
                ixmlFreeDOMString(pResStr);
            }
        }

        return;
    }
    // dlog_info("==========================命令返回成功=======================");

    /* 解析响应文档 */
    IXML_Document *pResponse = UpnpActionComplete_get_ActionResult(pUpnpAction);
    if (pResponse == NULL)
    {
        dlog_error("===upnp设备返回响应字符串为空====");
        return;
    }

    char *pResponseStr = ixmlDocumenttoString(pResponse);
    if (pResponseStr == NULL)
    {
        dlog_error("===upnp设备返回响应字符串为空====");
        return;
    }

    // dlog_debug("返回响应：%s",pResponseStr);
    /* 处理获取IP响应 */
    if (strstr(pResponseStr, "NewExternalIPAddress"))
    {
        std::string strExternIp = get_xml_nodeValue((void *) pResponse, "NewExternalIPAddress");
        dlog_debug("获取到外部ip：%s", strExternIp.c_str());
        m_externalIP = strExternIp;
    }
    /* 处理端口检测响应 */
    else if (strstr(pResponseStr, "GetSpecificPortMappingEntry"))
    {
        std::string strEnable = get_xml_nodeValue((void *) pResponse, "NewEnabled");
        std::string strInternalPort = get_xml_nodeValue((void *) pResponse, "NewInternalPort");
        if (strEnable == UPNP_ENABLE)
        {
            dlog_info("内部端口:%s 已经映射", strInternalPort.c_str());
            m_status = 1;
        }
        else if (strEnable == UPNP_DISABLE)
        {
            dlog_info("内部端口:%s 未映射", strInternalPort.c_str());
            m_status = 0;
        }
    }
    /* 处理端口映射响应 */
    else if (strstr(pResponseStr, "AddPortMapping"))
    {
        /* 更新端口状态 */
        for (auto &port : m_currentConfig.portMap)
        {
            if (port.nInternalPort == stPortMap.nInternalPort)
            {
                dlog_info("内部端口:%d 已经映射", port.nInternalPort);
                port.nStatus = 1;
                port.externIp = m_externalIP;
                break;
            }
        }
    }
    /* 处理删除端口映射响应 */
    else if (strstr(pResponseStr, "DeletePortMapping"))
    {
        m_externalIP = "0.0.0.0";
        /* 更新端口状态 */
        for (auto &port : m_currentConfig.portMap)
        {
            if (port.nInternalPort == stPortMap.nInternalPort)
            {
                dlog_info("内部端口:%d 已经取消映射", port.nInternalPort);
                port.nStatus = 0;
                port.externIp = m_externalIP;
                break;
            }
        }
    }
    if (pResponseStr)
    {
        ixmlFreeDOMString(pResponseStr);
    }
}

void CUpnpManage::handle_event(int stEventType, void *pEvent)
{
    Network::PortMap_S stPortMap;
    switch (stEventType)
    {
    /* 处理设备发现 */
    case UPNP_DISCOVERY_SEARCH_RESULT:
    case UPNP_DISCOVERY_ADVERTISEMENT_ALIVE:
        process_discovery_event(pEvent);
        break;
    /* 处理设备离线 */
    case UPNP_DISCOVERY_ADVERTISEMENT_BYEBYE:
        process_byebye_event(pEvent);
        break;
    /* 处理完成命令 */
    case UPNP_CONTROL_ACTION_COMPLETE:
        process_action_complete(pEvent, stPortMap);
        break;
    /* 处理获取设备状态命令 */
    case UPNP_CONTROL_GET_VAR_COMPLETE:

        break;
    default:
        break;
    }
}

void CUpnpManage::process_discovery_event(void *pDiscovery)
{
    const UpnpDiscovery *pUpnpDiscovery = (const UpnpDiscovery *) pDiscovery;
    // dlog_info("发现设备:%s 类型:%s 设备OS：%s", pDiscovery->DeviceId, pDiscovery->DeviceType,pDiscovery->Os);
    const char *pLocation = UpnpDiscovery_get_Location_cstr(pUpnpDiscovery);
    IXML_Document *pDoc = nullptr;
    DOMString pDocStr = nullptr;
    if (UpnpDownloadXmlDoc(pLocation, &pDoc) != UPNP_E_SUCCESS)
    {
        // dlog_error("设备xml文档下载失败");
        return;
    }
    pDocStr = ixmlDocumenttoString(pDoc);

    Network::UpnpConfigInfo_S stDevice;
    /* 添加设备 */
    if (parse_device_description((void *) pDoc, stDevice) == 0)
    {
        if (stDevice.strUdn.empty())
        {
            dlog_error("UDN无效");
            goto EXIT;
        }

        /* 获取baseURL */
        std::string strBaseUrl = extract_baseURL(pLocation);
        if (strBaseUrl.empty())
        {
            dlog_error("strBaseUrl为空");
            goto EXIT;
        }

        // dlog_info("设备BaseURL==========: %s", strBaseUrl.c_str());

        stDevice.strControlURL = strBaseUrl + stDevice.strControlURL;

        auto result = m_mapdevices.emplace(stDevice.strUdn, stDevice);
        if (result.second)
        {
            dlog_info("==upnp设备添加成功，UDN: %s ControlURL:%s==", stDevice.strUdn.c_str(), stDevice.strControlURL.c_str());

            if (m_currentConfig.bEnablePortMap && !m_currentConfig.portMap.empty())
            {
                if (m_externalIP == "0.0.0.0")
                {
                    get_external_ip();
                }

                for (auto &port : m_currentConfig.portMap)
                {
                    /* 映射端口 */
                    if (!port.nStatus)
                    {
                        add_port_mapping(port);
                    }
                }
            }
        }
        else
        {

            // dlog_warn("设备已存在，UDN: %s", stDevice.strUdn.c_str());
        }
    }
EXIT:
    if (pDocStr)
    {
        ixmlFreeDOMString(pDocStr);
    }
    if (pDoc)
    {
        ixmlDocument_free(pDoc);
    }

    return;
}

void CUpnpManage::process_byebye_event(void *pDiscovery)
{
    const UpnpDiscovery *pUpnpDiscovery = (const UpnpDiscovery *) pDiscovery;

    dlog_info("设备离线:%s 类型:%s ", UpnpDiscovery_get_DeviceID_cstr(pUpnpDiscovery), UpnpDiscovery_get_DeviceType_cstr(pUpnpDiscovery));

    std::lock_guard<std::mutex> lock(m_deviceMutex);
    if (m_mapdevices.empty())
    {
        dlog_error("upnp设备为空");
        return;
    }

    std::string strTargetUdn = UpnpDiscovery_get_DeviceID_cstr(pUpnpDiscovery);
    auto it = m_mapdevices.find(strTargetUdn);
    if (it == m_mapdevices.end())
    {
        dlog_warn("设备不存在，UDN: %s", strTargetUdn.c_str());
        return;
    }

    /* 更新状态 */
    if (!m_currentConfig.portMap.empty())
    {
        m_externalIP = "0.0.0.0";
        for (auto &port : m_currentConfig.portMap)
        {
            port.nStatus = 0;
            port.externIp = "0.0.0.0";
        }
    }

    const Network::UpnpConfigInfo_S &stDevice = it->second;
    m_mapdevices.erase(it);
    dlog_info("删除设备成功，UDN: %s", strTargetUdn.c_str());
}
/* 解析设备xml数据 */
int CUpnpManage::parse_device_description(void *pDoc, Network::UpnpConfigInfo_S &stDevice)
{
    IXML_Document *pIxmlDoc = (IXML_Document *) pDoc;
    /* 获取upnp可映射设备类型 */
    stDevice.strServiceType = get_xml_nodeValue((void *) pIxmlDoc, "serviceType");
    if (stDevice.strServiceType == UPNP_WANPPPC_SERVICE || stDevice.strServiceType == UPNP_WANIPC_SERVICE)
    {
        // dlog_info("获取到支持upnp的设备类型；%s",stDevice.strServiceType.c_str());

        std::string strPresentationURL = get_xml_nodeValue((void *) pIxmlDoc, "presentationURL");
        std::string strControlURL = get_xml_nodeValue((void *) pIxmlDoc, "controlURL");
        /* 获取控制地址 */
        stDevice.strControlURL = strControlURL;
        if (stDevice.strControlURL.empty())
        {
            dlog_error("设备【%s】控制链接获取失败", stDevice.strServiceType.c_str());
            return -1;
        }

        /* 获取唯一标识符 */
        stDevice.strUdn = get_xml_nodeValue((void *) pIxmlDoc, "UDN");
        if (stDevice.strUdn.empty())
        {
            dlog_error("设备【%s】唯一标识符获取失败", stDevice.strServiceType.c_str());
            return -1;
        }

        /* 获取设备能力地址 */
        // std::string strSCPDURL = strPresentationURL + get_xml_nodeValue((void *)pIxmlDoc,"SCPDURL");
        //
        // IXML_Document* pIxmlDoc = nullptr;
        ////dlog_info("成功解析upnp设备信息 设备服务类型【%s】
        ///控制链接【%s】唯一标识符【%s】",stDevice.strServiceType.c_str(),stDevice.strControlURL.c_str(),stDevice.strUdn.c_str());
        //
        // if (UpnpDownloadXmlDoc(strSCPDURL.c_str(), &pIxmlDoc) == UPNP_E_SUCCESS)
        //{
        //    dlog_info("设备服务描述文档链接:%s",strSCPDURL.c_str());
        //    char* pIxmlDocStr = ixmlDocumenttoString(pIxmlDoc);
        //    dlog_info("获取设备服务能力描述:%s",pIxmlDocStr);
        //}

        return 0;
    }

    return -1;
}

std::string CUpnpManage::get_xml_nodeValue(void *pDoc, std::string strNode)
{
    IXML_Document *pIxmlDoc = (IXML_Document *) pDoc;
    IXML_NodeList *pNodeList;
    IXML_Node *pNode;
    IXML_Node *pChNode;
    std::string strValue = "";
    char *pChStr = NULL;
    /* 获取指定节点链表 */
    pNodeList = ixmlDocument_getElementsByTagName(pIxmlDoc, strNode.c_str());
    if (pNodeList == NULL)
    {
        dlog_error("pNodeList链表获取失败");
        return "";
    }

    /* 从链表中取出一个节点 */
    pNode = ixmlNodeList_item(pNodeList, 0);
    if (pNode == NULL)
    {
        dlog_error("pNode节点获取失败");
        goto EXIT;
    }
    /* 取出该节点的子节点 */
    pChNode = ixmlNode_getFirstChild(pNode);
    if (pChNode == NULL)
    {
        dlog_error("pChNode子节点获取失败");
        goto EXIT;
    }
    /* 取出一个节点值 */
    pChStr = (char *) ixmlNode_getNodeValue(pChNode);
    if (pChStr == NULL)
    {
        dlog_error("pChStr节点数据获取失败");
        goto EXIT;
    }

    strValue = pChStr;

EXIT:
    // if(pChStr != NULL)
    //{
    //     ixmlFreeDOMString((char *)pChStr);
    // }
    // if(pNodeList != NULL)
    //{
    //     ixmlNodeList_free(pNodeList);
    // }

    return strValue;
}

void CUpnpManage::get_external_ip()
{
    std::lock_guard<std::mutex> lock(m_deviceMutex);
    if (m_mapdevices.empty())
    {
        dlog_error("upnp设备为空");
        return;
    }

    auto device = m_mapdevices.begin();
    IXML_Document *pAction = UpnpMakeAction("GetExternalIPAddress", device->second.strServiceType.c_str(), 0, nullptr);

    // dlog_debug("生成的 SOAP 请求:\n%s", ixmlDocumenttoString(pAction));

    // dlog_info("==发送获取外部ip命令==ControlURL【%s】==ServiceType【%s】",device->second.strControlURL.c_str(),device->second.strServiceType.c_str());
    int nRet = UpnpSendActionAsync(m_handle,
                                   device->second.strControlURL.c_str(),
                                   device->second.strServiceType.c_str(),
                                   NULL,
                                   pAction,
                                   action_callback,
                                   this);
    if (nRet == UPNP_E_SUCCESS)
    {
        dlog_info("发送获取外部ip命令成功");
    }
    ixmlDocument_free(pAction);

    return;
}

void CUpnpManage::check_portMapping_status(int nExternalPort)
{
    std::lock_guard<std::mutex> lock(m_deviceMutex);
    if (m_mapdevices.empty())
    {
        dlog_error("upnp设备为空");
        return;
    }

    auto device = m_mapdevices.begin();

    IXML_Document *pAction = UpnpMakeAction("GetSpecificPortMappingEntry", device->second.strServiceType.c_str(), 0, nullptr);
    ;

    /* 端口号先落到具名 string，避免数组里保存的是临时 string 析构后的悬空指针 */
    std::string strExternPort = std::to_string(nExternalPort);
    const char *pParams[] = { "NewRemoteHost", "", "NewExternalPort", strExternPort.c_str(), "NewProtocol", UPNP_PROTOCOL };

    for (size_t i = 0; i < sizeof(pParams) / sizeof(pParams[0]); i += 2)
    {
        UpnpAddToAction(&pAction, "GetSpecificPortMappingEntry", device->second.strServiceType.c_str(), pParams[i], pParams[i + 1]);
    }

    int nRet = UpnpSendActionAsync(m_handle,
                                   device->second.strControlURL.c_str(),
                                   device->second.strServiceType.c_str(),
                                   nullptr,
                                   pAction,
                                   action_callback,
                                   this);
    if (nRet == UPNP_E_SUCCESS)
    {
        dlog_info("发送检测端口[%d]状态命令成功", nExternalPort);
    }
    else
    {
        dlog_error("发送检测端口[%d]状态命令失败", nExternalPort);
    }
    ixmlDocument_free(pAction);
}

int CUpnpManage::parse_sockaddr(const struct sockaddr_storage *pAddr, char *pIp, uint16_t *pPort)
{
    if (!pAddr || !pIp || !pPort)
    {
        dlog_error("Invalid arguments");
        return -1;
    }

    /* 根据地址族处理 IPv4/IPv6 */
    switch (pAddr->ss_family)
    {
    case AF_INET:
    {
        /* IPv4 地址处理 */
        struct sockaddr_in *ipv4 = (struct sockaddr_in *) pAddr;

        /* 将二进制 IP 转换为字符串 */
        if (inet_ntop(AF_INET, &(ipv4->sin_addr), pIp, INET_ADDRSTRLEN) == NULL)
        {
            dlog_error("inet_ntop() failed");
            return -1;
        }

        /* 端口号从网络字节序转为主机字节序 */
        *pPort = ntohs(ipv4->sin_port);
        break;
    }

    case AF_INET6:
    {
        /* IPv6 地址处理 */
        struct sockaddr_in6 *ipv6 = (struct sockaddr_in6 *) pAddr;

        /* 将二进制 IPv6 转换为字符串（如 "2001:db8::1"） */
        if (inet_ntop(AF_INET6, &(ipv6->sin6_addr), pIp, INET6_ADDRSTRLEN) == NULL)
        {
            dlog_error("inet_ntop() failed");
            return -1;
        }

        /* 端口号从网络字节序转为主机字节序 */
        *pPort = ntohs(ipv6->sin6_port);
        break;
    }

    default:
        /* 不支持其他地址族（如 AF_UNIX） */
        dlog_error("Unsupported address family: %d", pAddr->ss_family);
        return -1;
    }

    return 0;
}

std::string CUpnpManage::extract_baseURL(const char *pLocation)
{
    std::string strUrl(pLocation);

    /* 查找协议分隔符 */
    size_t protocol_pos = strUrl.find("://");
    if (protocol_pos == std::string::npos)
    {
        return "";
    }

    /* 提取协议部分（包含 ://） */
    std::string strBase = strUrl.substr(0, protocol_pos + 3);

    /* 查找主机结束位置（路径开始位置） */
    size_t host_end = strUrl.find_first_of("/?#", protocol_pos + 3);
    if (host_end != std::string::npos)
    {
        strBase += strUrl.substr(protocol_pos + 3, host_end - (protocol_pos + 3));
    }
    else
    {
        strBase += strUrl.substr(protocol_pos + 3);
    }

    /*  规范化处理（移除结尾斜杠） */
    if (!strBase.empty() && strBase.back() == '/')
    {
        strBase.pop_back();
    }

    return strBase;
}
