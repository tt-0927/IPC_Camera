/**
 * @FilePath     : event_linkage_dict.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-04-15 16:29:58
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-04-16 14:20:33
 * @Description  : 事件联动字典与协议映射基础模块
 */

#pragma once

#include <string>

#include "event_define.h"
#include "event_linkage_types.h"
#include "system_define.h"

namespace EventLinkageDict
{
/**
 * @brief   : 获取事件名称（按设备语言）
 * @param    {System::Language_E} enLanguage 设备语言，日志context落库语言跟随4009设置
 * @param    {Event::Type_E} enType 事件类型
 * @return   {std::string} 对应语言的事件名称
 */
std::string get_event_name(System::Language_E enLanguage, Event::Type_E enType);

/**
 * @brief   : 获取事件名称（中文，兼容旧调用方：dlog调试与联动上报链路）
 * @param    {Event::Type_E} enType 事件类型
 * @return   {std::string} 中文事件名称
 */
std::string get_event_name(Event::Type_E enType);

/**
 * @brief   : 获取邮件用事件名称（按设备语言）
 * @param    {System::Language_E} enLanguage 设备语言
 * @param    {Event::Type_E} enType 事件类型
 * @return   {std::string} 邮件标题/正文使用的事件名称；人脸类使用短名
 */
std::string get_email_event_name(System::Language_E enLanguage, Event::Type_E enType);

/**
 * @brief   : 使用完整事件上下文推送 TVSDK 事件
 * @param    {EventTriggerContext_S} &stContext 事件触发上下文
 * @return   {void}
 */
void push_tvsdk_event_alarm(const EventTriggerContext_S &stContext);

/**
 * @brief   : 推送 TVSDK 事件
 * @param    {Event::Type_E} enEventType 事件类型
 * @param    {bool} bEventEnded 是否结束
 * @param    {int} nChnId 通道号
 */
void push_tvsdk_event_alarm(Event::Type_E enEventType, bool bEventEnded, int nChnId);

/**
 * @brief   : 当前 TVSDK 在线客户端数（活跃会话数）
 * @return   {int} 客户端数量；SDK 未初始化或不可用时 <0
 * @note    : 产品码判"推了有没有人听"只认这一处，不再各自 include control_manage.h
 *            直推——与两扇推送门同一方向：平台交互经框架出口。
 * @brief   : 获取当前 TVSDK 客户端数量
 * @return  {int} 客户端数量；未启用 TVSDK 时返回 -1
 */
int tvsdk_client_count();

#if defined(CAP_TV3881TJY_CLASSROOM_CONFIG) && CAP_TV3881TJY_CLASSROOM_CONFIG
/**
 * @brief   : 推送课堂统计报文（0x6200/0x6201/0x6202）
 * @param    {int} lCommand 命令码（NET_ALARM_CLASSROOM_STATISTICS_*）
 * @param    {const void*} pData 报文字节（含 64B 头，布局见 NetTVSDKServer.h）
 * @param    {int} dwBufLen 字节数
 * @return   {int} OK(>=0)=已推送；-1=无客户端/参数非法/推送失败
 * @note    : 与 push_tvsdk_event_alarm 同列的第二扇门——课堂统计是**周期性上报**而不是
 *            事件，没有 Event::Type_E 可映射，但 SDK 交互仍收口在本框架模块里
 *            （客户端闸、诊断日志、返回信号与告警门同一套纪律），产品树不直推。
 *            载荷结构体的权威定义在 share 协议头（NET_ClassroomStats*），这里只搬字节。
 * @param    {int} lCommand 命令码
 * @param    {const void *} pData 报文数据
 * @param    {int} dwBufLen 报文长度
 * @return   {int} 成功返回 0，失败返回负值
 */
int push_tvsdk_classroom_stats_alarm(int lCommand, const void *pData, int dwBufLen);
#endif
}
