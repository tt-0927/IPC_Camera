/**
 * @FilePath     : picture_task.cpp
 * @Author       : cyc
 * @Date         : 2025-06-13 14:15:14
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-07-17 13:40:47
 * @Description  : 图像任务
 */

#include "picture_task.h"
#include "IpcRet.h"
#include "dlog.h"
#include "osd_configure.h"
#include "isp_configure.h"
#include "convert_interface.h"
#include "isp_manage.h"
#include "log_handler.h"

/* 写操作日志（本文件多个图像配置 handler 共用）：操作者 + 子类型即可定位一条操作记录 */
static void write_pic_operation_log(const std::string &strUser, const std::string &strUserIp, Log::Action_E enAction)
{
    Log::Info_S stLogInfo;
    stLogInfo.nType = Log::OPERATION;
    stLogInfo.user = strUser;
    stLogInfo.host = strUserIp;
    stLogInfo.nAction = enAction;
    LogHandler::instance()->write(stLogInfo);
}

/// @brief 获取日夜切换参数
void Task::Pic::GetDayNight::handle()
{
    ISP::DayNightAttr_S stDayNightAttr;
    int nRet = CIspConfigure::instance()->get_configure(stDayNightAttr);
    if (nRet != IpcRet_E::OK)
    {
        dlog_error("获取日夜配置失败: %d", nRet);
        result(nRet);
        return;
    }

    result(Convert::to_string(stDayNightAttr));
}

/// @brief 设置日夜切换参数
void Task::Pic::SetDayNight::handle()
{
    ISP::DayNightAttr_S stDayNightAttr;
    Convert::to_struct(m_taskData, stDayNightAttr);
    int nRet = CIspManage::instance()->set_daynight_config(stDayNightAttr);
    if (nRet == IpcRet_E::OK)
    {
        /* 操作日志-远程配置图像显示参数 */
        write_pic_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_IMAGE_DISPLAY);
    }
    result(nRet);
}

/// @brief 获取图像参数
void Task::Pic::GetImageParam::handle()
{
    ISP::ImageParam_S stImage;
    dlog_debug("nBrightness:%u", stImage.nBrightness);
    CIspConfigure::instance()->get_configure(stImage);
    dlog_debug("nBrightness:%u", stImage.nBrightness);
    result(Convert::to_string(stImage));
}

/// @brief 设置图像参数
void Task::Pic::SetImageParam::handle()
{
    ISP::ImageParam_S stImage;
    Convert::to_struct(m_taskData, stImage);
    int nRet = CIspManage::instance()->set_image_config(stImage);
    if (nRet == IpcRet_E::OK)
    {
        /* 操作日志-远程配置图像显示参数 */
        write_pic_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_IMAGE_DISPLAY);
    }
    result(nRet);
}

/// @brief 获取曝光参数
void Task::Pic::GetExposureParam::handle()
{
    ISP::ExposureAttr_S stExpAttr;
    CIspConfigure::instance()->get_configure(stExpAttr);
    result(Convert::to_string(stExpAttr));
}

/// @brief 设置曝光参数
void Task::Pic::SetExposureParam::handle()
{
    ISP::ExposureAttr_S stExpAttr;
    Convert::to_struct(m_taskData, stExpAttr);
    int nRet = CIspManage::instance()->set_exposure_config(stExpAttr);
    if (nRet == IpcRet_E::OK)
    {
        /* 操作日志-远程配置图像显示参数 */
        write_pic_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_IMAGE_DISPLAY);
    }
    result(nRet);
}

/// @brief 获取背光参数
void Task::Pic::GetBackLightParam::handle()
{
    ISP::BackLightArrt_S stBackAttr;
    CIspConfigure::instance()->get_configure(stBackAttr);
    result(Convert::to_string(stBackAttr));
}

/// @brief 设置背光参数
void Task::Pic::SetBackLightParam::handle()
{
    ISP::BackLightArrt_S stBackAttr;
    Convert::to_struct(m_taskData, stBackAttr);
    int nRet = CIspManage::instance()->set_backlight_config(stBackAttr);
    if (nRet == IpcRet_E::OK)
    {
        /* 操作日志-远程配置图像显示参数 */
        write_pic_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_IMAGE_DISPLAY);
    }
    result(nRet);
}

/// @brief 获取白平衡参数
void Task::Pic::GetAwbParam::handle()
{
    ISP::AwbAttr_S stAwbInfo;
    CIspConfigure::instance()->get_configure(stAwbInfo);
    result(Convert::to_string(stAwbInfo));
}

/// @brief 设置白平衡参数
void Task::Pic::SetAwbParam::handle()
{
    ISP::AwbAttr_S stAwbInfo;
    Convert::to_struct(m_taskData, stAwbInfo);
    int nRet = CIspManage::instance()->set_awb_config(stAwbInfo);
    if (nRet == IpcRet_E::OK)
    {
        /* 操作日志-远程配置图像显示参数 */
        write_pic_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_IMAGE_DISPLAY);
    }
    result(nRet);
}

/// @brief 获取图像降噪参数
void Task::Pic::GetDnrParam::handle()
{
    ISP::DnrAttr_S stDnrInfo;
    CIspConfigure::instance()->get_configure(stDnrInfo);
    result(Convert::to_string(stDnrInfo));
}

/// @brief 设置图像降噪参数
void Task::Pic::SetDnrParam::handle()
{
    ISP::DnrAttr_S stDnrInfo;
    Convert::to_struct(m_taskData, stDnrInfo);
    int nRet = CIspManage::instance()->set_nr_config(stDnrInfo);
    if (nRet == IpcRet_E::OK)
    {
        /* 操作日志-远程配置图像显示参数 */
        write_pic_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_IMAGE_DISPLAY);
    }
    result(nRet);
}

/// @brief 获取视频调整参数
void Task::Pic::GetVideoMirrorParam::handle()
{
    ISP::VideoAdjust_S stVideoAdjust;
    CIspConfigure::instance()->get_configure(stVideoAdjust);
    result(Convert::to_string(stVideoAdjust));
}

/// @brief 设置视频调整参数
void Task::Pic::SetVideoMirrorParam::handle()
{
    ISP::VideoAdjust_S stVideoAdjust;
    Convert::to_struct(m_taskData, stVideoAdjust);
    int nRet = CIspManage::instance()->set_mirror_config(stVideoAdjust);
    if (nRet == IpcRet_E::OK)
    {
        /* 操作日志-远程配置图像显示参数 */
        write_pic_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_IMAGE_DISPLAY);
    }
    result(nRet);
}

/// @brief 设置图像计划配置参数
void Task::Pic::SetSchedule::handle()
{
    ISP::SceneSchedule_S stSchedule;
    Convert::to_struct(m_taskData, stSchedule);
    result(CIspManage::instance()->set_scene_schedule(stSchedule));
}

/// @brief 获取图像计划配置参数
void Task::Pic::GetSchedule::handle()
{
    ISP::SceneSchedule_S stSchedule;
    Convert::to_struct(m_taskData, stSchedule);
    CIspConfigure::instance()->get_configure(stSchedule);
    result(Convert::to_string(stSchedule));
}

/// @brief 设置场景配置参数
void Task::Pic::SetScene::handle()
{
    ISP::SceneType_E enSceneType;
    Convert::to_struct(m_taskData, enSceneType);
    int nRet = CIspManage::instance()->set_user_scene(enSceneType);
    if (nRet == IpcRet_E::OK)
    {
        /* 操作日志-远程配置图像参数切换 */
        write_pic_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_IMAGE_SCENE);
    }
    result(nRet);
}

/// @brief 获取场景配置参数
void Task::Pic::GetScene::handle()
{
    ISP::SceneType_E enSceneType;
    Convert::to_struct(m_taskData, enSceneType);
    CIspConfigure::instance()->get_configure(enSceneType);
    result(Convert::to_string(enSceneType));
}

/// @brief 设置恢复默认参数
void Task::Pic::SetDefault::handle()
{
    result(CIspManage::instance()->restore_default_config());
}

/* 获取OSD配置 */
void Task::Pic::GetOsdConfigParam::handle()
{
    Osd::OsdConfig_S stOsdConfig;
    COsdConfigure::instance()->get_osd_config(stOsdConfig);
    result(Convert::to_string(stOsdConfig));
}

/* 设置OSD配置 */
void Task::Pic::SetOsdConfigParam::handle()
{
    Osd::OsdConfig_S stOsdConfig;
    Convert::to_struct(m_taskData, stOsdConfig);
    int nRet = COsdConfigure::instance()->set_osd_config(stOsdConfig);
    if (nRet == IpcRet_E::OK)
    {
        /* 操作日志-远程配置 OSD */
        write_pic_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_OSD);
    }
    result(nRet);
}

/* 获取COVER配置 */
void Task::Pic::GetCoverConfigParam::handle()
{
    Osd::CoverConfig_S stCoverConfig;
    COsdConfigure::instance()->get_cover_config(stCoverConfig);
    result(Convert::to_string(stCoverConfig));
}

/* 设置COVER配置 */
void Task::Pic::SetCoverConfigParam::handle()
{
    Osd::CoverConfig_S stCoverConfig;
    Convert::to_struct(m_taskData, stCoverConfig);
    int nRet = COsdConfigure::instance()->set_cover_config(stCoverConfig);
    if (nRet == IpcRet_E::OK)
    {
        /* 操作日志-远程配置视频遮盖 */
        write_pic_operation_log(m_user, m_strUserIp, Log::REMOTE_CONFIG_VIDEO_COVER);
    }
    result(nRet);
}
