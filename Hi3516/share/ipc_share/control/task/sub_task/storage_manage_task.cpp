/**
 * @FilePath     : storage_manage_task.cpp
 * @Author       : lianghaoyao@kfb.cn
 * @Date         : 2025-08-13 10:09:35
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-05 14:01:24
 * @Description  : 存储管理任务
 */

/* 本地 SD 存储能力裁剪：能力关闭（IPC_CAP_LOCAL_STORAGE=0）时本文件整体不参与编译 */
#if CAP_LOCAL_STORAGE

#include "storage_manage_task.h"
#include "storage_manage.h"
#include "convert_interface.h"
#include "action_code.h"
#include "storage_manage_configure.h"
#include "log_handler.h"
#include "IpcRet.h"

/* 获取储存参数 */
void Task::StorageManage::GetStorageManageInfo::handle()
{
    StorageManage_NS::StorageManage_S stStorageManageParam;
    CStorageManage::instance()->get_storageManage_param(stStorageManageParam);
    result(Convert::to_string(stStorageManageParam), 0);
}

/* 设置储存参数 */
void Task::StorageManage::SetStorageManageInfo::handle()
{
    StorageManage_NS::StorageManage_S stStorageManageParam;
    Convert::to_struct(m_taskData, stStorageManageParam);
    CStorageManage::instance()->update_storageManage_param(stStorageManageParam);
    result(Convert::to_string(stStorageManageParam), 0);
}

/* 格式化SD卡 */
void Task::StorageManage::FormatSdCard::handle()
{
    bool bIsInitSdCard = false;
    Convert::to_struct(m_taskData, bIsInitSdCard);
    int nRet = CStorageManage::instance()->format_sd_card(bIsInitSdCard);
    if (nRet == 0)
    {
        /* 操作日志-远程格式化存储卡（记录格式化已发起，完成状态见 SD 卡状态查询） */
        Log::Info_S stLogInfo;
        stLogInfo.nType = Log::OPERATION;
        stLogInfo.user = m_user;
        stLogInfo.nAction = Log::REMOTE_FORMAT_SD;
        stLogInfo.host = m_strUserIp;
        LogHandler::instance()->write(stLogInfo);
    }
    result(nRet == 0 ? IpcRet_E::OK : IpcRet_E::ERR);
}

/**
 * @brief 获取 SD 卡状态
 * @return 通过任务结果返回 SD 卡状态 JSON，任务执行成功时返回值为 0
 */
void Task::StorageManage::GetSdCardStatus::handle()
{
    StorageManage_NS::SdCardStatus_S stSdCardStatus;
    const SD_CARD_STATUS_E enSdCardStatus = CStorageManage::instance()->get_SdCardStatus();
    stSdCardStatus.nStatus = static_cast<int>(enSdCardStatus);

    switch (enSdCardStatus)
    {
        case SD_CARD_STATUS_E::WRITE_ERROR:
            stSdCardStatus.strStatusText = "write_error";
            break;
        case SD_CARD_STATUS_E::INSERT:
            stSdCardStatus.strStatusText = "initializing";
            break;
        case SD_CARD_STATUS_E::UNPLUG:
            stSdCardStatus.strStatusText = "unplugged";
            break;
        case SD_CARD_STATUS_E::FORMATING:
            stSdCardStatus.strStatusText = "formatting";
            break;
        case SD_CARD_STATUS_E::NORMAL:
            stSdCardStatus.strStatusText = "normal";
            stSdCardStatus.bReady = true;
            break;
        default:
            stSdCardStatus.strStatusText = "unknown";
            break;
    }

    result(Convert::to_string(stSdCardStatus), 0);
}

#endif /* CAP_LOCAL_STORAGE */
