# network.cmake

# 引用
include(${CMAKE_CURRENT_LIST_DIR}/bonjour/bonjour.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/ddns/ddns.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/email/email.cmake)
# 国密证书管理随 GB35114 能力裁剪（兜底与 CAP_GB35114 宏导出见 gb28181.cmake，此处只判不兜）
if(IPC_CAP_GB35114)
    include(${CMAKE_CURRENT_LIST_DIR}/gm_cert/gm_cert.cmake)
endif()
include(${CMAKE_CURRENT_LIST_DIR}/https/https.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/pppoe/pppoe.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/qos/qos.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/snmp/snmp.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/upnp/upnp.cmake)
# 无线/4G/热点随能力裁剪（IPC_CAP_WIRELESS，兜底在 ipc_share.cmake 顶部）；
# 关闭时只保留头文件路径（network_task 等仍 include 对应头）
if(IPC_CAP_WIRELESS)
    include(${CMAKE_CURRENT_LIST_DIR}/wifi/wifi.cmake)
    include(${CMAKE_CURRENT_LIST_DIR}/4g/4g.cmake)
    include(${CMAKE_CURRENT_LIST_DIR}/hostapd/hostapd.cmke)
else()
    include_directories(
        ${CMAKE_CURRENT_LIST_DIR}/wifi
        ${CMAKE_CURRENT_LIST_DIR}/4g
        ${CMAKE_CURRENT_LIST_DIR}/hostapd
    )
endif()
include(${CMAKE_CURRENT_LIST_DIR}/platform/platform.cmke)

# 头文件
set (INCLUDE_PATH
    ${CMAKE_CURRENT_LIST_DIR}
)

# 源文件
set (SOURCE_PATH
    ${CMAKE_CURRENT_LIST_DIR}
)

# 添加头文件
foreach(item ${INCLUDE_PATH})
    include_directories (${item}) 
endforeach()

# 添加源文件
foreach(item ${SOURCE_PATH})
    aux_source_directory (${item} SOURCE_LIST)
endforeach()

list(APPEND SRC_LIST ${SOURCE_LIST})