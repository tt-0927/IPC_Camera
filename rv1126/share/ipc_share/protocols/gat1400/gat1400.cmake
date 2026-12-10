# 门控：外部 -DENABLE_GAT1400 兼容保留；hi3516 设备画像经 IPC_CAP_GAT1400 开启
if(ENABLE_GAT1400 OR IPC_CAP_GAT1400)
    include(${CMAKE_CURRENT_LIST_DIR}/viid/viid.cmake)
    message("==========> [${PROJECT_NAME}] 使用[GAT1400]模块 (ProtocolAccess) <===========")
    # 使能GAT1400代码相关宏定义
    add_compile_definitions(ENABLE_GAT1400_SRC)

    set (GAT1400_PATH
        ${CMAKE_CURRENT_LIST_DIR}/
    )
    #源文件
    foreach(item ${GAT1400_PATH})
        aux_source_directory (${item} GAT1400_LIST)
    endforeach()
    #头文件
    set (GAT1400_INCLUDE
        ${CMAKE_CURRENT_LIST_DIR}/
    )
    foreach(item ${GAT1400_INCLUDE})
        include_directories ( ${item} ) 
    endforeach()

    list(APPEND SRC_LIST ${GAT1400_LIST})
endif()