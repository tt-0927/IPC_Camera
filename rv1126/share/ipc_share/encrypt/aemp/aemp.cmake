# aemp.cmake
# 算法模型加密包解密（OpenSSL EVP）。由 IPC_CAP_ALGO_MODEL 门控，调用方已判断。

set(AEMP_KEYS_DIR ${IPC_PLATFORM_PATH}/environment/keys)
set(AEMP_KEY_FILE ${AEMP_KEYS_DIR}/algo_model.key)
if(NOT EXISTS ${AEMP_KEY_FILE})
    message(FATAL_ERROR "IPC_CAP_ALGO_MODEL=1 需要模型包密钥文件：${AEMP_KEY_FILE} 不存在")
endif()
file(READ ${AEMP_KEY_FILE} AEMP_KEY_HEX)
string(STRIP "${AEMP_KEY_HEX}" AEMP_KEY_HEX)
string(LENGTH "${AEMP_KEY_HEX}" _aemp_key_len)
# CMake 正则不支持 {64} 这种重复次数，长度单独判断
if(NOT _aemp_key_len EQUAL 64 OR NOT AEMP_KEY_HEX MATCHES "^[0-9a-fA-F]+$")
    message(FATAL_ERROR "模型包密钥必须是 64 个十六进制字符：${AEMP_KEY_FILE}")
endif()

# 版本号放在独立文件里；换密钥只改 keys/ 目录
set(AEMP_KEY_VERSION 1)
if(EXISTS ${AEMP_KEYS_DIR}/algo_model.version)
    file(READ ${AEMP_KEYS_DIR}/algo_model.version AEMP_KEY_VERSION)
    string(STRIP "${AEMP_KEY_VERSION}" AEMP_KEY_VERSION)
    if(NOT AEMP_KEY_VERSION MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR "algo_model.version 必须是正整数：${AEMP_KEYS_DIR}/algo_model.version")
    endif()
endif()

# 上一版密钥：过渡期支持，文件名为 algo_model.v<上一版>.key，没有就填 0
set(AEMP_PREV_KEY_VERSION 0)
set(AEMP_PREV_KEY_HEX "")
if(AEMP_KEY_VERSION GREATER 1)
    math(EXPR AEMP_PREV_KEY_VERSION "${AEMP_KEY_VERSION} - 1")
    set(_aemp_prev_file ${AEMP_KEYS_DIR}/algo_model.v${AEMP_PREV_KEY_VERSION}.key)
    if(EXISTS ${_aemp_prev_file})
        file(READ ${_aemp_prev_file} AEMP_PREV_KEY_HEX)
        string(STRIP "${AEMP_PREV_KEY_HEX}" AEMP_PREV_KEY_HEX)
        string(LENGTH "${AEMP_PREV_KEY_HEX}" _aemp_prev_len)
        if(NOT _aemp_prev_len EQUAL 64 OR NOT AEMP_PREV_KEY_HEX MATCHES "^[0-9a-fA-F]+$")
            message(FATAL_ERROR "上一版模型包密钥必须是 64 个十六进制字符：${_aemp_prev_file}")
        endif()
    endif()
endif()

set(AEMP_GEN_DIR ${CMAKE_BINARY_DIR}/aemp_keys)
configure_file(${CMAKE_CURRENT_LIST_DIR}/aemp_keys.cmake.in
    ${AEMP_GEN_DIR}/aemp_keys.generated.h @ONLY)

include_directories(${AEMP_GEN_DIR}
    ${CMAKE_CURRENT_LIST_DIR}
    ${IPC_SHARE_PATH}/tools/algo_model)

aux_source_directory(${CMAKE_CURRENT_LIST_DIR} AEMP_SRC_LIST)
list(APPEND SRC_LIST ${AEMP_SRC_LIST})
