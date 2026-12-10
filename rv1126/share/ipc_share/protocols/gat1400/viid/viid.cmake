# 门控：外部 -DENABLE_GAT1400 兼容保留；hi3516 设备画像经 IPC_CAP_GAT1400 开启
if(ENABLE_GAT1400 OR IPC_CAP_GAT1400)
    # 需要支持ssl
    add_compile_definitions(CPPHTTPLIB_OPENSSL_SUPPORT)

    set (VIID_PATH
        ${CMAKE_CURRENT_LIST_DIR}/
    )

    foreach(item ${VIID_PATH})
        aux_source_directory (${item} VIID_LIST)
    endforeach()
    #头文件
    set (VIID_INCLUDE
        ${CMAKE_CURRENT_LIST_DIR}/
        ${CMAKE_CURRENT_LIST_DIR}/json/
    )
    foreach(item ${VIID_INCLUDE})
        include_directories ( ${item} ) 
    endforeach()

    list(APPEND SRC_LIST ${VIID_LIST})
endif()