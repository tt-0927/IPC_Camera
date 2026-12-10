/**
 * @FilePath     : mpi_common.h
 * @Author       : zhouzirui
 * @Date         : 2025-03-19 19:49:24
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2025-10-27 09:13:05
 * @Description  : 模块公用头文件定义
 */

#ifndef _MPI_COMMON_H_
#define _MPI_COMMON_H_
#ifdef __cplusplus
extern "C"
{
#endif
#include <stdio.h>

#include "hp_log.h"

/*向上字节对齐 x:字节长度 a: 以多少字节对齐/对齐位数*/
#define MPI_ALIGN_UP(x, a) (((x) + (a) - 1) & ~((a) - 1))
/*向下字节对齐*/
#define MPI_ALIGN_BACK(x, a) (((x) / (a) * (a)))

/*封装日志：走 hp_log 门面，业务层注入 sink 后汇入产品 dlog；
 * 未注入时由 hp_log 回退 printf 直出（开发调试期可见）*/
#define mpi_log(fmt, ...) \
    hp_log_message(HP_LOG_INFO, "MPP", __FILE__, __LINE__, __FUNCTION__, fmt, ##__VA_ARGS__)

/* 基准日志宏定义：模块生命周期/参数类信息，用 Info 级别；
 * 错误路径直接用 HP_LOGE(mod, ...) 或 CHECK_API_RETURN 系 */
#define mpi_module_log(module, fmt, ...) \
    hp_log_message(HP_LOG_INFO, (module), __FILE__, __LINE__, __FUNCTION__, fmt, ##__VA_ARGS__)

/* 各模块日志宏定义 */
#define mpi_cipher_log(fmt, ...)    mpi_module_log("CIPHER", fmt, ##__VA_ARGS__)

#define mpi_adec_log(fmt, ...)      mpi_module_log("ADEC", fmt, ##__VA_ARGS__)
#define mpi_aenc_log(fmt, ...)      mpi_module_log("AENC", fmt, ##__VA_ARGS__)
#define mpi_ai_log(fmt, ...)        mpi_module_log("AI", fmt, ##__VA_ARGS__)
#define mpi_ai_detect_log(fmt, ...) mpi_module_log("AiDetect", fmt, ##__VA_ARGS__)
#define mpi_ao_log(fmt, ...)        mpi_module_log("AO", fmt, ##__VA_ARGS__)
#define mpi_resample_log(fmt, ...)  mpi_module_log("RESAMPLE", fmt, ##__VA_ARGS__)
#define mpi_rgn_log(fmt, ...)       mpi_module_log("RGN", fmt, ##__VA_ARGS__)
#define mpi_venc_log(fmt, ...)      mpi_module_log("VENC", fmt, ##__VA_ARGS__)
#define mpi_vgs_log(fmt, ...)       mpi_module_log("VGS", fmt, ##__VA_ARGS__)
#define mpi_vi_log(fmt, ...)        mpi_module_log("VI", fmt, ##__VA_ARGS__)
#define mpi_vpss_log(fmt, ...)      mpi_module_log("VPSS", fmt, ##__VA_ARGS__)

#define mpi_ive_log(fmt, ...)        mpi_module_log("IVE", fmt, ##__VA_ARGS__)
#define mpi_ld_log(fmt, ...)        mpi_module_log("LD", fmt, ##__VA_ARGS__)
#define mpi_md_log(fmt, ...)        mpi_module_log("MD", fmt, ##__VA_ARGS__)

/*检查API的返回值，失败时打印错误信息与返回码*/
#define CHECK_API_RETURN(func) \
    do { \
        td_s32 result = func; \
        if (result != 0) { \
            hp_log_message(HP_LOG_ERROR, "MPP", __FILE__, __LINE__, __FUNCTION__, \
                           "%s failed, error code: 0x%08X", #func, (unsigned int)result); \
            return result; \
        } \
    } while (0)

/*检查API的返回值，需传入用于判断的返回码、打印信息，失败时打印错误信息与返回码*/
#define CHECK_API_RETURN_PRINT(func, format, ...)   \
    do { \
        td_s32 result = func; \
        if (result != 0) { \
            hp_log_message(HP_LOG_ERROR, "MPP", __FILE__, __LINE__, __FUNCTION__, \
                           "%s failed, error code: 0x%08X", #func, (unsigned int)result); \
            hp_log_message(HP_LOG_ERROR, "MPP", __FILE__, __LINE__, __FUNCTION__, \
                           format, ##__VA_ARGS__); \
            return result; \
        } \
    } while (0)

#ifdef __cplusplus
}
#endif
#endif