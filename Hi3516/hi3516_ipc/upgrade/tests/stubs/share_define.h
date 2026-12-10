/**
 * @FilePath     : share_define.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-20 11:49:16
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-20 14:42:00
 * @Description  : 主机测试型号桩：固定型号串与测试包包头一致
 */
#pragma once
/* 测试包按 TV-HOST + hi16 生成包头；两者必须同时匹配才判定子包适用。 */
#define DEVICE_CODE "TV-HOST"
#define UPGRADE_ID  "hi16"
