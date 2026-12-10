# task.cmake

# 头文件
set (INCLUDE_PATH
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/sub_task
)

# 源文件
set (SOURCE_PATH
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/sub_task
)

# 添加头文件
foreach(item ${INCLUDE_PATH})
    include_directories (${item}) 
endforeach()

# 添加源文件
foreach(item ${SOURCE_PATH})
    aux_source_directory (${item} SOURCE_LIST)
endforeach()

# 录制/回放/检索/抓拍/存储管理任务随本地存储能力裁剪
# （IPC_CAP_LOCAL_STORAGE，兜底在 ipc_share.cmake 顶部）
if(NOT IPC_CAP_LOCAL_STORAGE)
    list(REMOVE_ITEM SOURCE_LIST
        ${CMAKE_CURRENT_LIST_DIR}/sub_task/record_task.cpp
        ${CMAKE_CURRENT_LIST_DIR}/sub_task/replay_task.cpp
        ${CMAKE_CURRENT_LIST_DIR}/sub_task/retrieval_task.cpp
        ${CMAKE_CURRENT_LIST_DIR}/sub_task/capture_task.cpp
        ${CMAKE_CURRENT_LIST_DIR}/sub_task/storage_manage_task.cpp)
endif()

list(APPEND SRC_LIST ${SOURCE_LIST})