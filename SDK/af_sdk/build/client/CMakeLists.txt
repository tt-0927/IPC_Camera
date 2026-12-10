# 最低CMake版本要求（适配嵌入式交叉编译环境）
cmake_minimum_required(VERSION 3.10)
set(LIB_NAME "NetTVSDK") 
# 库的名称 
project(${LIB_NAME})

#  指定C++标准（和工具链一致，C++11）
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF) # 禁用编译器扩展，保证跨平台

# 链接时省略符号信息
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -s -Os -ffunction-sections -fdata-sections")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -s -Os -ffunction-sections -fdata-sections")

# 控制 .so 和 .elf 链接行为 链接时清除未被引用的函数/变量
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--gc-sections")
set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -Wl,--gc-sections")

# 默认隐藏所有内部符号，仅保留 NET_API 标注的公共接口（与服务端构建保持一致）。
# 目的：spdlog 等第三方实现为 header-only，会随源文件编进本库；若不隐藏，
#       宿主程序若导出另一版本 spdlog，运行期会按 ELF 符号抢占规则绑定到宿主实现，
#       版本布局不一致时直接崩溃。
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)


set(SDK_BUILD_PATH  ${CMAKE_CURRENT_LIST_DIR})
set(SDK_CLIENT_PATH ${CMAKE_CURRENT_LIST_DIR}/../../sdk_client)
set(SDK_SHARE_PATH  ${CMAKE_CURRENT_LIST_DIR}/../../sdk_share)

# 收集源文件
file(GLOB_RECURSE LIB_SRC 
    "${SDK_CLIENT_PATH}/src/*.c"
    "${SDK_CLIENT_PATH}/src/*.cpp"
    "${SDK_SHARE_PATH}/*.c"
    "${SDK_SHARE_PATH}/*.cpp"
)

# ===================== 群/部门裁剪控制（不传参数 = 全量编译，零影响） =====================
# 用法：
#   默认全量：     ./build.sh all_64
#   只编指定群：   ./build.sh all_64 -DSDK_BG_GROUPS=BG6_ZHSJ
#   群内选部门：   ./build.sh all_64 -DSDK_BG_GROUPS=BG6_ZHSJ -DSDK_BG_BUSTYPES=BU_SJCL,BU_SJGZ
# 说明：SDK_CUT_DEFS 为空时（默认）完全不改变编译行为
#       目录排除仅作用于 sdk_server/sdk_client 的 src 业务树；
#       sdk_share 公共转换层（含各部门 Convert）永不裁剪，Common 业务依赖它
set(SDK_CUT_DEFS "")
if(DEFINED SDK_BG_GROUPS)
    string(REPLACE "," ";" SDK_BG_GROUPS_LIST "${SDK_BG_GROUPS}")
    if(NOT "BG6_ZHSJ" IN_LIST SDK_BG_GROUPS_LIST)
        # 群级排除：仅剔除 src 业务目录（sdk_share 不裁）；同时下发群宏 + 全部部门宏
        # （Common 代码守卫按部门宏生效，防止被裁域的实现被引用导致链接缺符号）
        list(FILTER LIB_SRC EXCLUDE REGEX "/src/.*BG6_ZHSJ/")
        list(APPEND SDK_CUT_DEFS BG6_ZHSJ_EXCLUDE BU_SJGZ_EXCLUDE BU_SJCL_EXCLUDE BU_SJLB_EXCLUDE BU_SJPT_EXCLUDE)
        message(STATUS "[裁剪] 排除群 BG6_ZHSJ（src 目录 + 群/部门宏）")
    elseif(DEFINED SDK_BG_BUSTYPES)
        # 群内部门级排除：未列出部门的 src 目录不进编译列表 + 下发部门宏（sdk_share 不裁）
        string(REPLACE "," ";" SDK_BG_BUSTYPES_LIST "${SDK_BG_BUSTYPES}")
        foreach(BU_NAME SJGZ SJCL SJLB SJPT)
            if(NOT "BU_${BU_NAME}" IN_LIST SDK_BG_BUSTYPES_LIST)
                list(FILTER LIB_SRC EXCLUDE REGEX "/src/.*BG6_ZHSJ/BU_${BU_NAME}/")
                list(APPEND SDK_CUT_DEFS BU_${BU_NAME}_EXCLUDE)
                message(STATUS "[裁剪] 排除部门 BU_${BU_NAME}（src 目录+宏）")
            endif()
        endforeach()
    endif()
    if(SDK_CUT_DEFS)
        message(STATUS "[裁剪] 编译宏: ${SDK_CUT_DEFS}")
    endif()
endif()
# ===================== 裁剪控制结束 =====================

# 收集头文件（用于依赖追踪，修改头文件时触发重新编译）
file(GLOB_RECURSE LIB_HEADERS
    "${SDK_CLIENT_PATH}/include/*.h"
    "${SDK_CLIENT_PATH}/src/*.h"
    "${SDK_SHARE_PATH}/include/*.h"
)

file(GLOB_RECURSE LIB_INCLUDE_TMP
    LIST_DIRECTORIES true  
    "${SDK_CLIENT_PATH}/*" 
    "${SDK_SHARE_PATH}/*"      
)

set(LIB_INCLUDE "")  
foreach(path ${LIB_INCLUDE_TMP})
    # 判断当前路径是否是目录
    if(IS_DIRECTORY ${path})
        list(APPEND LIB_INCLUDE ${path})
    endif()
endforeach()

# 添加静态库（包含头文件用于依赖追踪）
add_library(${LIB_NAME}-static STATIC ${LIB_SRC} ${LIB_HEADERS})
# 设置静态库属性 
set_target_properties(${LIB_NAME}-static PROPERTIES
    OUTPUT_NAME ${LIB_NAME} # 设置静态库的输出名称（不含后缀）
)

# 添加动态库（包含头文件用于依赖追踪）
add_library(${LIB_NAME}-shared SHARED ${LIB_SRC} ${LIB_HEADERS})
# 设置动态库属性
set_target_properties(${LIB_NAME}-shared PROPERTIES
    OUTPUT_NAME ${LIB_NAME} # 设置动态库的输出名称（不含后缀）
    # 仅导出公共 C 接口 NET_*，其余全部本地化（含 STL 模板实例化残留），
    # 确保 .dynsym 里不出现 spdlog/fmt 等第三方符号，避免宿主进程符号抢占
    LINK_FLAGS "-Wl,--version-script=${CMAKE_CURRENT_LIST_DIR}/exports.map"
)

# 添加宏定义
target_compile_definitions(${LIB_NAME}-static 
    PUBLIC NET_TV_SDK_CLIENT_API
    PUBLIC CPPHTTPLIB_OPENSSL_SUPPORT
)
target_compile_definitions(${LIB_NAME}-shared  
    PUBLIC NET_TV_SDK_CLIENT_API
    PUBLIC CPPHTTPLIB_OPENSSL_SUPPORT
 )
# 裁剪宏（默认空；不传参数时本块不执行，零影响）
if(SDK_CUT_DEFS)
    target_compile_definitions(${LIB_NAME}-static PRIVATE ${SDK_CUT_DEFS})
    target_compile_definitions(${LIB_NAME}-shared PRIVATE ${SDK_CUT_DEFS})
endif()
# 添加头文件目录
target_include_directories(${LIB_NAME}-static PUBLIC 
    ${SDK_BUILD_PATH}/include
    ${LIB_INCLUDE}
    ${INCLUDE_SSL}
)
target_include_directories(${LIB_NAME}-shared PUBLIC 
    ${SDK_BUILD_PATH}/include
    ${LIB_INCLUDE}
    ${INCLUDE_SSL}
)

# 添加依赖库

if(WIN32)
    target_link_libraries(${LIB_NAME}-static PRIVATE
        "-Wl,--whole-archive"
        "-Wl,--no-whole-archive"
        ${LIB_SSL}
        ${LIB_CRYPTO}
        ws2_32
        crypt32
        iphlpapi
        bcrypt
        advapi32
        user32
        gdi32
    )

    target_link_libraries(${LIB_NAME}-shared PRIVATE
        "-Wl,--whole-archive"
        "-Wl,--no-whole-archive"
        ${LIB_SSL}
        ${LIB_CRYPTO}
        ws2_32
        crypt32
        iphlpapi
        bcrypt
        advapi32
        user32
        gdi32
    )
else()
    target_link_libraries(${LIB_NAME}-static PRIVATE
        "-Wl,--whole-archive"
        "-Wl,--no-whole-archive"
        pthread
        dl
        ${LIB_SSL}
        ${LIB_CRYPTO}
    )

    target_link_libraries(${LIB_NAME}-shared PRIVATE
        "-Wl,--whole-archive"
        "-Wl,--no-whole-archive"
        pthread
        dl
        ${LIB_SSL}
        ${LIB_CRYPTO}
    )
endif()
