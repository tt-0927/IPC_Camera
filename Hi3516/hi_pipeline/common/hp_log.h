/**
 * @FilePath     : hp_log.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-17 18:00:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-17 18:00:00
 * @Description  : hi_pipeline 日志接入点
 */
/*
 * 平台层不写文件：由上层（业务/共享层）在初始化时注入 sink，把日志汇入产品
 * dlog。级别数值与 dlog 的 LOG_*（0~6）完全一致，桥接层需用 static_assert
 * 校验防漂移。未注入 sink 时回退 printf 直出（开发调试期可见，风格与 mpi 系
 * 日志一致）；级别低于门限的日志在格式化之前被丢弃；热路径建议只用
 * Error/Warn。
 */
#ifndef _HP_LOG_H_
#define _HP_LOG_H_
#ifdef __cplusplus
extern "C" {
#endif

/* 日志级别：数值与产品 dlog 的 LOG_TRACE~LOG_FAULT 一一对应，数值越大级别越高 */
#define HP_LOG_TRACE 0 /* 跟踪日志 */
#define HP_LOG_DEBUG 1 /* debug 日志 */
#define HP_LOG_INFO  2 /* 信息日志（默认输出门限） */
#define HP_LOG_WARN  3 /* 警告日志 */
#define HP_LOG_ERROR 4 /* 错误日志 */
#define HP_LOG_USER  5 /* 用户操作日志 */
#define HP_LOG_FAULT 6 /* 系统故障日志 */

/**
 * 日志回调。
 *
 * @param user  注册时传入的用户指针
 * @param level HP_LOG_TRACE ~ HP_LOG_FAULT
 * @param mod   模块标签（静态字符串字面量，如 "VENC"，生命周期不限）
 * @param file  日志调用点源文件名（__FILE__，生命周期不限）
 * @param line  日志调用点行号
 * @param func  日志调用点函数名（__FUNCTION__，生命周期不限）
 * @param msg   已格式化完成的消息（回调内可立即使用，返回后失效）
 */
typedef void (*hp_log_sink_fn)(void *user, int level, const char *mod, const char *file, int line, const char *func, const char *msg);

/**
 * 注册日志 sink。
 *
 * @param sink 日志回调函数；未注入（保持 NULL）时回退 printf 直出
 * @param user 注册时透传给回调的用户指针
 * @note 须在任何媒体线程启动之前完成注册；运行期不更换
 */
void hp_log_set_sink(hp_log_sink_fn sink, void *user);

/**
 * 设置最低输出级别。
 *
 * @param level 低于该级别的日志被丢弃；默认 HP_LOG_INFO
 */
void hp_log_set_level(int level);

/**
 * 读取当前最低输出级别。
 *
 * @return 当前最低输出级别
 */
int hp_log_get_level(void);

/**
 * 按 printf 格式格式化并转发到当前 sink（一般不直接调用，使用下方宏）。
 *
 * @param level 日志级别
 * @param mod   模块标签（静态字符串，生命周期不限）
 * @param file  调用点源文件名
 * @param line  调用点行号
 * @param func  调用点函数名
 * @param fmt   printf 风格格式串，后接可变参数
 * @return {void} 无返回值
 * @note 级别低于当前门限时直接丢弃，不做任何格式化；未注入 sink 时回退 printf
 */
void hp_log_message(int level, const char *mod, const char *file, int line, const char *func, const char *fmt, ...)
    __attribute__((format(printf, 6, 7)));

/* 各级别日志宏：mod 为模块标签字面量（如 "VENC"），仅低频生命周期事件用 Info */
#define HP_LOGT(mod, ...) hp_log_message(HP_LOG_TRACE, (mod), __FILE__, __LINE__, __FUNCTION__, ##__VA_ARGS__)
#define HP_LOGD(mod, ...) hp_log_message(HP_LOG_DEBUG, (mod), __FILE__, __LINE__, __FUNCTION__, ##__VA_ARGS__)
#define HP_LOGI(mod, ...) hp_log_message(HP_LOG_INFO, (mod), __FILE__, __LINE__, __FUNCTION__, ##__VA_ARGS__)
#define HP_LOGW(mod, ...) hp_log_message(HP_LOG_WARN, (mod), __FILE__, __LINE__, __FUNCTION__, ##__VA_ARGS__)
#define HP_LOGE(mod, ...) hp_log_message(HP_LOG_ERROR, (mod), __FILE__, __LINE__, __FUNCTION__, ##__VA_ARGS__)
#define HP_LOGU(mod, ...) hp_log_message(HP_LOG_USER, (mod), __FILE__, __LINE__, __FUNCTION__, ##__VA_ARGS__)
#define HP_LOGF(mod, ...) hp_log_message(HP_LOG_FAULT, (mod), __FILE__, __LINE__, __FUNCTION__, ##__VA_ARGS__)

#ifdef __cplusplus
}
#endif
#endif /* _HP_LOG_H_ */
