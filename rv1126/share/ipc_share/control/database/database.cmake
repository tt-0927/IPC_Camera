# database.cmake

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

# 抓拍/事件/录像文件数据库随本地存储能力裁剪（IPC_CAP_LOCAL_STORAGE，兜底在 ipc_share.cmake 顶部）
if(NOT IPC_CAP_LOCAL_STORAGE)
    list(REMOVE_ITEM SOURCE_LIST
        ${CMAKE_CURRENT_LIST_DIR}/capture_database.cpp
        ${CMAKE_CURRENT_LIST_DIR}/event_database.cpp
        ${CMAKE_CURRENT_LIST_DIR}/record_file_database.cpp)
endif()

list(APPEND SRC_LIST ${SOURCE_LIST})