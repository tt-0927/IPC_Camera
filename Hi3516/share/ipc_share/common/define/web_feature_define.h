/**
 * @FilePath     : web_feature_define.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-10-28 15:00:00
 * @Description  : 网页功能可见性配置定义
 */

#pragma once

namespace WebFeature
{
/* 网页功能可见性配置（不落盘：值由下发时按设备当前语言实时计算，
   语言经网页 4009 命令切换后，网页重新拉取即可见；落盘会在跨版本
   刷机时被旧文件值盖住实时值） */
typedef struct
{
    bool bEnableGb28181 = true; /* GB28181 平台接入（网页"平台接入"页），中文可见、英文隐藏 */
    bool bEnableGb35114 = true; /* GB35114 国标证书（网页"国际证书管理"页），中文可见、英文隐藏 */
} FeatureConfig_S;
}
