# ffmpeg.cmake

# 图像编码工具随能力裁剪（IPC_CAP_FFMPEG_IMAGE，兜底在 ipc_share.cmake 顶部）
if(IPC_CAP_FFMPEG_IMAGE)
    include(${CMAKE_CURRENT_LIST_DIR}/image/image.cmake)
endif()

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