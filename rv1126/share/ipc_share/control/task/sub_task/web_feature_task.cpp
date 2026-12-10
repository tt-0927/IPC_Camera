/**
 * @FilePath     : web_feature_task.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-10-28 15:00:00
 * @Description  : 网页功能可见性配置任务
 */

#include "web_feature_task.h"
#include "web_feature_convert.h"
#include "convert_interface.h"
#include "system_manage.h"

void Task::WebFeature::GetFeatureConfig::handle()
{
    ::WebFeature::FeatureConfig_S stConfig;

    /* 功能可见性跟随设备当前语言：语言经网页 4009 命令切换并落盘后，
       此处实时读取计算，网页重新拉取即可见，无需重启 */
    System::DeviceConfig_S stDeviceConfig;
    SystemManage::instance()->get_device_config(stDeviceConfig);
    const bool bChinese = (System::Language_E::SIMP_CHINESE == stDeviceConfig.enLanguage);
    stConfig.bEnableGb28181 = bChinese;
    stConfig.bEnableGb35114 = bChinese;

    result(Convert::to_string(stConfig));
}
