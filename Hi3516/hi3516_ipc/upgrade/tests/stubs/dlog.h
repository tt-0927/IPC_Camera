/**
 * @FilePath     : dlog.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-20 11:49:16
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-20 14:42:00
 * @Description  : 主机测试日志桩：error/warn 走 stderr 保留现场，info/trace 静默
 */
#pragma once
#include <stdio.h>

/* 错误进 stderr 而非 stdout，避免污染 test_upgrade.py 逐行断言的结果输出。 */
#define dlog_error(...)                                                                                                                    \
    do                                                                                                                                     \
    {                                                                                                                                      \
        fprintf(stderr, __VA_ARGS__);                                                                                                      \
        fputc('\n', stderr);                                                                                                               \
    }                                                                                                                                      \
    while (0)
#define dlog_warn(...) dlog_error(__VA_ARGS__)
/* 主机测试不验证 info/trace 文案，静默可减少注入场景下的输出噪音。 */
#define dlog_info(...)                                                                                                                     \
    do                                                                                                                                     \
    {                                                                                                                                      \
    }                                                                                                                                      \
    while (0)
#define dlog_trace(...)                                                                                                                    \
    do                                                                                                                                     \
    {                                                                                                                                      \
    }                                                                                                                                      \
    while (0)
