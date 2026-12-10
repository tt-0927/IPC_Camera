/**
 * @FilePath     : hp_log.c
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-17 18:00:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-17 18:00:00
 * @Description  : hi_pipeline 日志接入点实现
 */

#include "hp_log.h"

#include <stdarg.h>
#include <stdio.h>

/* 单条日志格式化缓冲区长度：栈上固定分配，超长截断，禁止动态内存 */
#define HP_LOG_MSG_BUF_LEN 256

/* 单写多读：hp_log_set_sink/set_level 须在任何媒体线程启动之前调用 */
static hp_log_sink_fn s_sink;
static void *s_sink_user;
static int s_level = HP_LOG_INFO;

void hp_log_set_sink(hp_log_sink_fn sink, void *user)
{
    s_sink = sink;
    s_sink_user = user;
}

void hp_log_set_level(int level)
{
    if (level < HP_LOG_TRACE || level > HP_LOG_FAULT)
    {
        return;
    }
    s_level = level;
}

int hp_log_get_level(void)
{
    return s_level;
}

void hp_log_message(int level, const char *mod, const char *file, int line, const char *func, const char *fmt, ...)
{
    hp_log_sink_fn sink = s_sink;
    char buf[HP_LOG_MSG_BUF_LEN];
    va_list ap;

    /* 门限前置：级别不足时直接返回，不做任何格式化 */
    if (level < s_level)
    {
        return;
    }
    if (mod == NULL || file == NULL || func == NULL || fmt == NULL)
    {
        return;
    }

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (sink != NULL)
    {
        sink(s_sink_user, level, mod, file, line, func, buf);
        return;
    }

    /* 未注入 sink 时的回退输出：与 mpi 系日志同风格，带同步刷新便于重定向调试；
     * 生产环境注入 dlog 后不走此分支 */
    printf("[%s][Func]:%s [Line]:%d %s\n", mod, func, line, buf);
    fflush(stdout);
}
