# utils.cmake

include(${CMAKE_CURRENT_LIST_DIR}/audio/audio.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/network/network.cmake)
# include(${CMAKE_CURRENT_LIST_DIR}/sdl/sdl.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/time/time.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/web_plugin/web_plugin.cmake)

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