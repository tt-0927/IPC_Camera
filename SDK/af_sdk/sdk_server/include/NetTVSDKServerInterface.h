

/**
 * @file NetTVSDKServerInterface.h
 * @brief SDK服务端接口头文件，定义服务端初始化、配置回调注册、设备发现、语音对讲、录像帧流等核心接口
 * @note 服务端接口采用C风格API，供宿主程序（如NVR、IPC）调用，用于注册回调和推送消息
 */
#ifndef _NET_SDKSERVER_INTERFACE_H
#define _NET_SDKSERVER_INTERFACE_H



#include "NetTVSDKCommon.h"

#ifdef __cplusplus
extern "C" {
#endif

/************************************************************************/
/*                          SDK服务端核心接口                           */
/************************************************************************/
/**
 * @brief SDK服务端初始化
 * @param [IN] uPort 服务器端口号
 * @param [IN] strUserName 用户名
 * @param [IN] strPassword 密码
 * @param [IN] strDeviceName 设备名称（响应JSON中device_name字段值）
 * @return TRUE表示成功,其他表示失败 TRUE means success, and any other value means failure.
 * @note
 */
NET_API BOOL STDCALL NET_serverInit(IN UINT32 uPort,IN CHAR strUserName[NET_LEN_132],IN CHAR strPassword[NET_LEN_132],IN CHAR strDeviceName[NET_LEN_132]);

/**
* SDK 清理  SDK cleaning
* @return TRUE表示成功,其他表示失败 TRUE means success, and any other value means failure.
* @note
*/
NET_API BOOL STDCALL NET_serverCleanup(void);

/**
 * @brief 设置日志
 * @param [IN] nLogLevel   日志输出等级（spdlog 阈值语义：消息等级 >= 设定值才输出，故数值越大输出越少）：0-TRACE 全量(trace/debug/info/warn/error 都输出，最详细)，1-DEBUG(debug 及以上)，2-INFO(info 及以上)，3-WARN(仅 warn/error)，4-ERROR(仅 error)。注意：无“关闭日志”档，0 不是关闭而是最详细的全量输出
 * @param [IN] pstrLogDir   日志路径
 * @param [IN] nLogFileSize 日志文件大小(单位：字节)
 * @param [IN] nLogFileNum 日志文件个数
 * @return TRUE表示成功,其他表示失败 TRUE means success, and any other value means failure.
 */
NET_API BOOL STDCALL NET_serverSetLogToFile(IN INT32 nLogLevel,IN CHAR  *pstrLogDir,IN INT32 nLogFileSize,IN INT32 nLogFileNum);

/**
* 获取SDK的版本信息 Get SDK version information
* @return SDK版本信息 SDK version information
* @note
* - 在两个高字节中高8位表示主版本,低八位表示次版本.两个低字节表示附加版本号如0x01080000：表示版本为1.8.0.0.
* - The two high bytes,The high-8-bit indicate the major version, and the low-8-bytes indicate the minor version.Two low bytes for additional version numbers For example, 0x01080000 means version 1.8.0.0
*/
NET_API INT32 STDCALL NET_serverGetSdkVersion(void);

/**
 * @brief 获取当前在线客户端数量（活跃会话数）
 * @return 客户端数量
 */
NET_API INT32 STDCALL NET_serverGetClientCount(void);

/**
 * @brief 设置用户名密码
 * @param [IN] strUserName 用户名
 * @param [IN] strPassword 密码
 * @return TRUE表示成功,其他表示失败 TRUE means success, and any other value means failure.
 */
NET_API BOOL STDCALL NET_serverSetUserPassword(IN CHAR strUserName[NET_LEN_132],IN CHAR strPassword[NET_LEN_132]);

/**
 * @brief 推送告警信息
 * @param [IN] pAlarmer    告警设备信息
 * @param [IN] nCommand    命令码(报警类型)，用于客户端按命令码反序列化结构体
 * @param [IN] pAlarmInfo  具体告警结构体指针（类型由 nCommand 决定）
 * @param [IN] nBufLen    pAlarmInfo 长度（一般为 sizeof(对应结构体)）
 * @return TRUE表示成功,其他表示失败 TRUE means success, and any other value means failure.
 */
NET_API BOOL STDCALL NET_serverPushAlarmInfo(IN NET_Alarmer_S *pAlarmer,
                                                    IN INT32 nCommand,
                                                    IN LPVOID pAlarmInfo,
                                                    IN INT32 nBufLen);

/**
 * @brief 推送通道上下线状态
 * @param [IN] pChannelInfo 通道信息，byOnline/nDevState 表示当前状态
 * @return TRUE表示成功,其他表示失败 TRUE means success, and any other value means failure.
 */
NET_API BOOL STDCALL NET_serverPushChannelStatusInfo(IN NET_ChannelInfo_S *pChannelInfo);

/**
 * @brief 推送人脸抓拍信息
 * @param [IN] pAlarmer 告警设备信息
 * @param [IN] pCaptureInfo 人脸抓拍信息
 * @return TRUE 表示推送请求已提交，FALSE 表示参数或服务状态异常
 */
NET_API BOOL STDCALL NET_serverPushFaceCaptureInfo(
    IN NET_Alarmer_S *pAlarmer,
    IN NET_FaceCapturePushInfo_S *pCaptureInfo);

/**
 * @brief 推送行人抓拍信息
 * @param [IN] pAlarmer 告警设备信息
 * @param [IN] pCaptureInfo 行人抓拍信息
 * @return TRUE 表示推送请求已提交，FALSE 表示参数或服务状态异常
 */
NET_API BOOL STDCALL NET_serverPushPersonCaptureInfo(
    IN NET_Alarmer_S *pAlarmer,
    IN NET_PersonCapturePushInfo_S *pCaptureInfo);

/**
 * @brief 推送机动车抓拍信息
 * @param [IN] pAlarmer 告警设备信息
 * @param [IN] pCaptureInfo 机动车抓拍信息
 * @return TRUE 表示推送请求已提交，FALSE 表示参数或服务状态异常
 */
NET_API BOOL STDCALL NET_serverPushMotorvehicleCaptureInfo(
    IN NET_Alarmer_S *pAlarmer,
    IN NET_MotorvehicleCapturePushInfo_S *pCaptureInfo);

/**
 * @brief 推送非机动车抓拍信息
 * @param [IN] pAlarmer 告警设备信息
 * @param [IN] pCaptureInfo 非机动车抓拍信息
 * @return TRUE 表示推送请求已提交，FALSE 表示参数或服务状态异常
 */
NET_API BOOL STDCALL NET_serverPushNonMotorvehicleCaptureInfo(
    IN NET_Alarmer_S *pAlarmer,
    IN NET_NonMotorvehicleCapturePushInfo_S *pCaptureInfo);

/* 注册设备信息获取回调（NVR规模/能力数量：通道数/报警端口数等，BG6_ZHSJ/BU_SJCL专用） */
NET_API BOOL STDCALL NET_serverRegisterGetDeviceInfoCb(NET_COMMON_ECODE_E (*CB)(pNET_DeviceInfo_S pInfo));

/**
 * @brief 设备基本信息回调类型（通用身份信息：型号/序列号/固件/MAC等）
 * @note  NET_DeviceBasicInfo_S 为通用设备身份属性，收口于通用设备回调
 * @param [OUT] pInfo 设备基本信息结构体指针，由回调填充
 * @return NET_E_SUCCEED 成功，其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetDeviceBasicInfo)(pNET_DeviceBasicInfo_S pInfo);

/**
 * @brief 注册获取设备基本信息回调 (NET_GET_DEVICECFG)
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterGetDeviceBasicInfoCb(NET_CB_GetDeviceBasicInfo pCb);

/**
 * @brief 设置设备基本信息回调类型（仅设备名strDeviceName可写，其余字段只读）
 * @note  身份字段(序列号/固件/MAC/型号/厂商)只读，宿主回调应仅应用strDeviceName
 * @param [IN] pInfo 设备基本信息结构体指针，含待设置字段
 * @return NET_E_SUCCEED 成功，其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_SetDeviceBasicInfo)(pNET_DeviceBasicInfo_S pInfo);

/**
 * @brief 注册设置设备基本信息回调 (NET_SET_DEVICECFG)
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterSetDeviceBasicInfoCb(NET_CB_SetDeviceBasicInfo pCb);

/**
 * @brief 设备存储信息回调类型（NVR/录播等有硬盘的设备专用）
 * @param [OUT] pInfo 设备存储信息结构体指针，由回调函数填充
 * @return NET_E_SUCCEED 成功，NET_E_NOT_SUPPORT 表示设备无存储，其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetDeviceStorageInfo)(pNET_DeviceStorageInfo_S pInfo);

/**
 * @brief 注册获取设备存储信息回调 (NET_GET_STORAGE_INFO)
 * @details 只有具备存储能力的设备才需要注册此回调。
 *          编码器、矩阵等无存储设备不注册即可，SDK 返回 NET_E_NOT_SUPPORT。
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterGetDeviceStorageInfoCb(NET_CB_GetDeviceStorageInfo pCb);

/**
 * @brief 设备控制回调类型
 * @param [IN] pstCtrlInfo 设备硬件控制参数，参见 NET_DeviceControlInfo_S
 * @return NET_E_SUCCEED 成功，其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_DeviceControl)(pNET_DeviceControlInfo_S pstCtrlInfo);

/**
 * @brief 注册设备控制回调
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterDeviceControlCb(NET_CB_DeviceControl pCb);

/**
 * @brief 修改用户密码回调类型
 * @param [IN] pPasswordInfo 修改密码参数，包含用户名、旧密码、新密码
 * @return NET_E_SUCCEED 成功，其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_SetUserPassword)(pNET_UserPasswordInfo_S pPasswordInfo);

/**
 * @brief 注册修改用户密码回调
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterSetUserPasswordCb(NET_CB_SetUserPassword pCb);

/**
 * @brief 视频编码能力集回调类型 (NET_CAP_VIDEO_ENCODE)
 * @param [IN]  nChannelID  通道号
 * @param [OUT] pCap         视频编码能力集结构体指针(多码流)
 * @return NET_E_SUCCEED 成功, 其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetVideoEncodeCap)(INT32 nChannelID,
                                                             pNET_VideoEncodeCap_S pCap);

/**
 * @brief 注册视频编码能力集回调
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterGetVideoEncodeCapCb(NET_CB_GetVideoEncodeCap pCb);

/**
 * @brief 音频编码能力集回调类型 (NET_CAP_AUDIO)
 * @param [IN]  nChannelID  通道号
 * @param [OUT] pCap         音频编码能力集结构体指针
 * @return NET_E_SUCCEED 成功, 其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetAudioEncodeCap)(INT32 nChannelID,
                                                             pNET_AudioCap_S pCap);

/**
 * @brief 注册音频编码能力集回调
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterGetAudioEncodeCapCb(NET_CB_GetAudioEncodeCap pCb);

/**
 * @brief OSD能力集回调类型 (NET_CAP_OSD)
 * @param [IN]  nChannelID  通道号
 * @param [OUT] pCap         OSD能力集结构体指针
 * @return NET_E_SUCCEED 成功, 其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetOsdCap)(INT32 nChannelID, pNET_OsdCap_S pCap);

/**
 * @brief 注册OSD能力集回调
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterGetOsdCapCb(NET_CB_GetOsdCap pCb);

/**
 * @brief 系统能力总表回调类型 (NET_CAP_SYS)
 * @param [IN]  nChannelID  通道号
 * @param [OUT] pCap         系统能力总表结构体指针
 * @return NET_E_SUCCEED 成功, 其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetSysCap)(INT32 nChannelID, pNET_SysCapability_S pCap);

/**
 * @brief 注册系统能力总表回调
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterGetSysCapCb(NET_CB_GetSysCap pCb);

/**
 * @brief 通用配置回调类型（按命令码分发）
 * @param [IN] nChannelID 通道号
 * @param [IN] nCommand 命令码（标识配置类型）
 * @param [OUT] lpOutBuffer 输出缓冲区，存放配置数据
 * @return NET_E_SUCCEED 成功，其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetDevConfig)(INT32 nChannelID,
                                                         INT32 nCommand,
                                                         LPVOID lpOutBuffer);

/**
 * @brief 通用配置设置回调类型（按命令码分发）
 * @param [IN] nChannelID 通道号
 * @param [IN] nCommand 命令码（标识配置类型）
 * @param [IN] lpInBuffer 输入缓冲区，包含要设置的配置数据
 * @return NET_E_SUCCEED 成功，其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_SetDevConfig)(INT32 nChannelID,
                                                         INT32 nCommand,
                                                         LPVOID lpInBuffer);

/**
 * @brief 按命令码注册的配置回调类型（专用回调）
 * @note 回调参数由命令码对应结构体决定，比通用回调更具体
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetDevConfigByCommand)(INT32 nChannelID, LPVOID lpOutBuffer);
typedef NET_COMMON_ECODE_E (*NET_CB_SetDevConfigByCommand)(INT32 nChannelID, LPVOID lpInBuffer);

/**
 * @brief 获取RTSP流地址回调类型 (NET_GET_RTSPURLCFG)
 * @param [INOUT] pInfo  RTSP URL 信息结构体指针，调用方填充 uChannel/uStreamIndex，回调填充 strRtspUrl
 * @return NET_E_SUCCEED 成功, 其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetRtspUrl)(pNET_RtspUrlInfo_S pInfo);

/**
 * @brief 获取回放播放地址回调类型
 * @param [INOUT] pInfo 回放查询条件和播放URL返回信息
 * @return NET_E_SUCCEED 成功, 其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetReplayUrl)(pNET_ReplayUrlInfo_S pInfo);

/**
 * @brief 回放控制回调类型
 * @param [INOUT] pInfo 回放控制输入输出参数
 * @return NET_E_SUCCEED 成功, 其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_ControlReplay)(pNET_ReplayCtrlInfo_S pInfo);

/**
 * @brief 获取回放录像时间段回调类型
 * @param [INOUT] pInfo 查询条件及结果
 * @return NET_E_SUCCEED 成功, 其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetReplayRecordList)(pNET_ReplayRecordList_S pInfo);

/**
 * @brief 分页查询真实录像文件回调类型
 * @note pInfo->pResults 由服务端 SDK 按请求页大小分配，回调填充最多 nResultCapacity 条，
 *       并返回 nResultCount、stPage.nDataTotal、stPage.nPageTotal、stPage.bHasMore
 */
typedef NET_COMMON_ECODE_E (*NET_CB_QueryRecordFiles)(LPNET_RECORD_FILE_QUERY_S pInfo);

/**
 * @brief JPEG 抓图回调类型
 * @note 宿主将 JPEG 数据写入 pOutBuffer，并通过 pnOutSize 返回实际长度。
 *       若 nOutBufferSize 不够，回调应返回 NET_E_NOT_ENOUGH_BUFFER
 */
typedef NET_COMMON_ECODE_E (*NET_CB_CaptureJPEG)(INT32 nChannelID,
                                                  INT32 nWidth,
                                                  INT32 nHeight,
                                                  INT32 nImageQuality,
                                                  LPVOID pOutBuffer,
                                                  INT32 nOutBufferSize,
                                                  LPINT32 pnOutSize);

/**
 * @brief 获取录像文件完整路径回调类型
 * @param [IN]  nChannelID  通道 ID
 * @param [IN]  pstrDate      录像日期（如 "2026-08-24"）
 * @param [IN]  nStartTime  开始时间（秒数，当天 0 点起）
 * @param [IN]  nEndTime    结束时间（秒数，当天 0 点起）
 * @param [OUT] pstrFilePath  输出完整文件路径
 * @param [IN]  nPathSize   pstrFilePath 缓冲区大小
 * @return NET_E_SUCCEED 成功，其他值失败
 */
typedef NET_COMMON_ECODE_E (*NET_CB_GetRecordFilePath)(INT32 nChannelID,
                                                        const char* pstrDate,
                                                        INT32 nStartTime,
                                                        INT32 nEndTime,
                                                        char* pstrFilePath,
                                                        INT32 nPathSize);

/**
 * @brief 注册通用配置获取回调（所有命令码统一处理）
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 * @note 当没有按命令码注册的专用回调时，会调用此通用回调
 */
NET_API BOOL STDCALL NET_serverRegisterGetDevConfigCb(NET_CB_GetDevConfig pCb);

/**
 * @brief 注册通用配置设置回调（所有命令码统一处理）
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 * @note 当没有按命令码注册的专用回调时，会调用此通用回调
 */
NET_API BOOL STDCALL NET_serverRegisterSetDevConfigCb(NET_CB_SetDevConfig pCb);

/**
 * @brief 注册设备基本信息设置回调（按命令码 NET_SET_DEVICECFG 分发）
 * @param [IN] pCb 回调函数指针，入参为 pNET_DeviceBasicInfo_S
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterSetDeviceConfigCb(NET_CB_SetDevConfigByCommand pCb);

/************************************************************************/
/*                          录播的配置回调接口                     */
/************************************************************************/

NET_API BOOL STDCALL NET_serverRegisterGetRegisterInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetRegisterInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterControlRecordInfoExCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetRecordStatusExCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterControlLiveInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetLiveStatusCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetRecordFileListCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetDirectorModeCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterControlCameraCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetPresetBitCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterControlPresetBitCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterControlExternalCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetLayoutCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterControlLayoutCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPVW2PGMCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetAppointmentInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterAddAppointmentCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetOutVolumeCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetOutVolumeCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetSshSafeInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetSshSafeInfoCb(NET_CB_SetDevConfigByCommand pCb);


/************************************************************************/
/*                          按命令码注册的配置回调接口                     */
/************************************************************************/
/**
 * @brief 注册设备基本信息获取回调 (NET_GET_DEVICECFG)
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterGetDeviceConfigCb(NET_CB_GetDevConfigByCommand pCb);

/**
 * @brief 注册设备基本信息设置回调 (NET_SET_DEVICECFG)
 * @param [IN] pCb 回调函数指针
 * @return TRUE表示成功,其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterGetNtpConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetNtpConfigCb(NET_CB_SetDevConfigByCommand pCb);
/**
 * @brief 注册设置系统时间回调（NET_SET_SYSTEM_TIME）
 * @param [IN] pCb 回调函数，输入 pNET_SystemTime_S
 * @return TRUE表示成功，其他表示失败
 */
NET_API BOOL STDCALL NET_serverRegisterSetSystemTimeCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetStreamConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetStreamConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetRtspUrlCb(NET_CB_GetRtspUrl pCb);
NET_API BOOL STDCALL NET_serverRegisterGetReplayUrlCb(NET_CB_GetReplayUrl pCb);
NET_API BOOL STDCALL NET_serverRegisterControlReplayCb(NET_CB_ControlReplay pCb);
NET_API BOOL STDCALL NET_serverRegisterGetReplayRecordListCb(NET_CB_GetReplayRecordList pCb);
NET_API BOOL STDCALL NET_serverRegisterGetOsdCapConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetOsdCapConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetImageConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetImageConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetNetworkConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetNetworkConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetConfigWifiStaCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterConnectWifiStaCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterDisconnectWifiStaCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGet4GInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSet4GInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetHotspotInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetHotspotConnCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetSecurityServicesInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetSecurityServicesInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetSshCountdownCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterFindLogCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterExportLogCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetLogServerCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetLogServerCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterTestLogServerCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterControlRecordInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetRecordStatusCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetRecordScheduleCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetRecordScheduleCb(NET_CB_SetDevConfigByCommand pCb);
/**
 * @brief 注册获取 SD 卡物理状态的回调函数。
 * @author ITC
 * @param [in] pCb 用于填充 NET_SdCardStatus_S 输出缓冲区的回调函数。
 * @param [out] 无。SDK 将回调函数保存到配置回调表。
 * @return 注册成功返回 TRUE；回调函数非法或已注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterGetSdCardStatusCb(NET_CB_GetDevConfigByCommand pCb);
/*
 * 功能描述：注册获取声音报警配置的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于填写 NET_AudibleAlarmInfo_S 输出数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterGetAudibleAlarmInfoCb(NET_CB_GetDevConfigByCommand pCb);
/*
 * 功能描述：注册设置声音报警配置的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于处理 NET_AudibleAlarmInfo_S 输入数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterSetAudibleAlarmInfoCb(NET_CB_SetDevConfigByCommand pCb);
/*
 * 功能描述：注册获取声音报警自定义音频列表的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于填写 NET_AudibleAlarmCustomAudioList_S 输出数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterGetAudibleAlarmCustomInfoCb(NET_CB_GetDevConfigByCommand pCb);
/*
 * 功能描述：注册编辑、试听、删除声音报警自定义音频的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于处理 NET_AudibleAlarmCustomOperation_S 输入数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterEditAudibleAlarmCustomInfoCb(NET_CB_SetDevConfigByCommand pCb);
/*
 * 功能描述：注册新增声音报警自定义音频的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于处理 NET_AudibleAlarmCustomOperation_S 输入数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterAddAudibleAlarmCustomInfoCb(NET_CB_SetDevConfigByCommand pCb);
/*
 * 功能描述：注册获取报警输入配置的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于填写 NET_AlarmInputInfoList_S 输出数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterGetAlarmInputInfoCb(NET_CB_GetDevConfigByCommand pCb);
/*
 * 功能描述：注册设置单个报警输入配置的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于处理 NET_AlarmInputInfo_S 输入数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterSetAlarmInputInfoCb(NET_CB_SetDevConfigByCommand pCb);
/*
 * 功能描述：注册获取报警输出配置的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于填写 NET_AlarmOutputInfoList_S 输出数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterGetAlarmOutputInfoCb(NET_CB_GetDevConfigByCommand pCb);
/*
 * 功能描述：注册设置单个报警输出配置的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于处理 NET_AlarmOutputInfo_S 输入数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterSetAlarmOutputInfoCb(NET_CB_SetDevConfigByCommand pCb);
/*
 * 功能描述：注册获取闪光报警配置的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于填写 NET_FlashingLightAlarmInfo_S 输出数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterGetFlashingLightAlarmInfoCb(NET_CB_GetDevConfigByCommand pCb);
/*
 * 功能描述：注册设置闪光报警配置的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于处理 NET_FlashingLightAlarmInfo_S 输入数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterSetFlashingLightAlarmInfoCb(NET_CB_SetDevConfigByCommand pCb);
/*
 * 功能描述：注册获取人体红外（PIR）报警配置的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于填写 NET_PirAlarmInfo_S 输出数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterGetPirAlarmInfoCb(NET_CB_GetDevConfigByCommand pCb);
/*
 * 功能描述：注册设置人体红外（PIR）报警配置的回调函数。
 * 作者：ITC
 * @param [in] pCb 用于处理 NET_PirAlarmInfo_S 输入数据的回调函数。
 * @param [out] 无。注册成功后，回调函数将保存到内部配置回调表。
 * @return 注册成功返回 TRUE；回调函数为空或重复注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterSetPirAlarmInfoCb(NET_CB_SetDevConfigByCommand pCb);

/* ===== 录像查询/抓图/路径 ===== */
NET_API BOOL STDCALL NET_serverRegisterQueryRecordFilesCb(NET_CB_QueryRecordFiles pCb);
NET_API BOOL STDCALL NET_serverRegisterCaptureJPEGCb(NET_CB_CaptureJPEG pCb);
NET_API BOOL STDCALL NET_serverRegisterGetRecordFilePathCb(NET_CB_GetRecordFilePath pCb);

/* ===== 报警联动/通道列表/抓拍叠加 ===== */
NET_API BOOL STDCALL NET_serverRegisterTriggerSoundLightAlarmCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetChannelListCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetFaceCaptureOverlayInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetFaceCaptureOverlayInfoCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterGetRecordAdvancedParamCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetRecordAdvancedParamCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterFindRecordFileInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterDownloadRecordFileCb(NET_CB_SetDevConfigByCommand pCb);

/* ===== 抓图（580）与录像锁定（581~583） ===== */
NET_API BOOL STDCALL NET_serverRegisterGetCapturePictureCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterLockRecordFileCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterUnlockRecordFileCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetRecordLockStatusCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterForceKeyFrameCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetPrivacyMaskConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPrivacyMaskConfigCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterGetTamperAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetTamperAlarmCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetMotionAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetMotionAlarmCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetCrossLineAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetCrossLineAlarmCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetIntrusionAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetIntrusionAlarmCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetLoiteringAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetLoiteringAlarmCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetAudioAnomalyAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetAudioAnomalyAlarmCb(NET_CB_SetDevConfigByCommand pCb);
/**
 * @brief 注册获取音频异常侦测实时音量的回调函数。
 * @author ITC
 * @param [in] pCb 用于填充 NET_AudioAnomalyCurrentDb_S 输出缓冲区的回调函数。
 * @param [out] 无。SDK 将回调函数保存到配置回调表。
 * @return 注册成功返回 TRUE；回调函数非法或已注册时返回 FALSE。
 */
NET_API BOOL STDCALL NET_serverRegisterGetAudioAnomalyCurrentDbCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetPreviewInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPreviewInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetChannelInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetCrowGatheringAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetCrowGatheringAlarmCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetParkingAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetParkingAlarmCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetUnattendedObjectAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetUnattendedObjectAlarmCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetObjectRemovalAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetObjectRemovalAlarmCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetSceneChangeAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetSceneChangeAlarmCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterGetGarbageExposureConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetGarbageExposureConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetGarbageOverflowConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetGarbageOverflowConfigCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterSetTalkbackStateCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetTalkbackToStreamCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetTalkbackFromStreamCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetReplayTalkbackCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterGetUpgradeStatusCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetUpgradeCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetUpgradeVersionCb(NET_CB_GetDevConfigByCommand pCb);

/* ===== 设备控制 (Common: 重启/关机/格式化/恢复默认) ===== */
NET_API BOOL STDCALL NET_serverRegisterControlRebootCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterControlShutdownCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterControlFormatDiskCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterControlResetCb(NET_CB_SetDevConfigByCommand pCb);

/* ===== SJCL: 设备状态/通道名/透明通道/串口 ===== */
NET_API BOOL STDCALL NET_serverRegisterGetDeviceStatusCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetChannelNameCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetChannelNameCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterOpenTransparentChannelCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterCloseTransparentChannelCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSendTransparentDataCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetSerialPortParamCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSendSerialDataCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSendRs232DataCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSendSerialDirectDataCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterGetCapturePlanInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetCapturePlanInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetCaptureParamInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetCaptureParamInfoCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterGetExposureInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetExposureInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetDayNightInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetDayNightInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetBackLightInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetBackLightInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetDenoiseInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetDenoiseInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetWhiteBalanceInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetWhiteBalanceInfoCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterGetAudioConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetAudioConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetEnterRegionAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetEnterRegionAlarmCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetLeaveRegionAlarmCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetLeaveRegionAlarmCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterGetFaceCaptureInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetFaceCaptureInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetFaceCompareInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterAddTargetLibCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterDelTargetLibCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetTargetLibCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetTargetLibCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterAddFaceInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterDelFaceInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetFaceInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetFaceInfoCb(NET_CB_GetDevConfigByCommand pCb);


NET_API BOOL STDCALL NET_serverRegisterGetPeopleFlowStatisticsConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPeopleFlowStatisticsConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterResetPeopleFlowStatisticsCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetPeopleDensityDetectionConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPeopleDensityDetectionConfigCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterGetManholeCoverAbnormalConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetManholeCoverAbnormalConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetSleepOnDutyConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetSleepOnDutyConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetElectricVehicleInElevatorConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetElectricVehicleInElevatorConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetPersonFallDownConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPersonFallDownConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetConstructionOccupyRoadConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetConstructionOccupyRoadConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetCongestionConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetCongestionConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetLicensePlateRecognitionConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetLicensePlateRecognitionConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetHighAltitudeSeatbeltConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetHighAltitudeSeatbeltConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetSafetyHelmetConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetSafetyHelmetConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetPersonFallConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPersonFallConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetPhoneUsageConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPhoneUsageConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetSmokingConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetSmokingConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetOpenFlameConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetOpenFlameConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetBareSoilConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetBareSoilConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetHoleProtectionBarConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetHoleProtectionBarConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetReflectiveClothingConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetReflectiveClothingConfigCb(NET_CB_SetDevConfigByCommand pCb);

/* 智能事件配置回调注册接口 */
NET_API BOOL STDCALL NET_serverRegisterGetPetRecognitionInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPetRecognitionInfoCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterGetDamageDetectConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetDamageDetectConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetPackageZoneConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPackageZoneConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetShelfPlacementConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetShelfPlacementConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetStorageSlotGoodsConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetStorageSlotGoodsConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetEmptyPalletConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetEmptyPalletConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetWorkUniformConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetWorkUniformConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetFlowHeatStatisticsConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetFlowHeatStatisticsConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetBarCounterHygieneConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetBarCounterHygieneConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetPeopleCountingConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPeopleCountingConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetRegionStayConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetRegionStayConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetClimbFenceInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetClimbFenceInfoCb(NET_CB_SetDevConfigByCommand pCb);

/* ===== 平安校园智能事件（命令码 600~613） ===== */
NET_API BOOL STDCALL NET_serverRegisterGetChannelOccupationInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetChannelOccupationInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetClimbDetectionInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetClimbDetectionInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetDangerZoneApproachInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetDangerZoneApproachInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetLongTimeStayInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetLongTimeStayInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetDangerZoneStayInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetDangerZoneStayInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetKeyAreaAbnormalStayInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetKeyAreaAbnormalStayInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetOpenFlameLeaveInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetOpenFlameLeaveInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetRooftopStayInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetRooftopStayInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetQueueCrowdingInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetQueueCrowdingInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetKitchenUnrelatedPersonInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetKitchenUnrelatedPersonInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetAccessControlAbnormalInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetAccessControlAbnormalInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetSocialRelationshipInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetSocialRelationshipInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetKitchenClothingInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetKitchenClothingInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetFireEquipmentAbnormalInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetFireEquipmentAbnormalInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetFightDetectionInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetFightDetectionInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetMouseDetectionInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetMouseDetectionInfoCb(NET_CB_SetDevConfigByCommand pCb);

NET_API BOOL STDCALL NET_serverRegisterGetDimissionInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetDimissionInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetIllegalLaneInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetIllegalLaneInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetRetrogradeInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetRetrogradeInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetNonmotorVehicleIntrusionInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetNonmotorVehicleIntrusionInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetOccupationEmergencyInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetOccupationEmergencyInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetPedestrianIntrusionInfoCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetPedestrianIntrusionInfoCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetSmokeFireConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetSmokeFireConfigCb(NET_CB_SetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterGetRoadPondingConfigCb(NET_CB_GetDevConfigByCommand pCb);
NET_API BOOL STDCALL NET_serverRegisterSetRoadPondingConfigCb(NET_CB_SetDevConfigByCommand pCb);

/************************************************************************/
/*                    设备发现 Device Discovery                           */
/************************************************************************/
/**
 * @brief 获取设备发现信息的回调
 * @param [OUT] pDeviceInfo 由宿主应用填充设备信息
 */
typedef void(STDCALL *NET_CB_GetDiscoveryDeviceInfo)(
    OUT NET_DiscoveryDeviceInfo_S* pDeviceInfo);

/**
 * @brief 免登录网络配置回调
 * @param [IN] pConfig 宿主程序实际应用的网络配置
 * @return NET_E_SUCCEED 成功，其他值失败
 */
typedef NET_COMMON_ECODE_E (STDCALL *NET_CB_SetNetwork)(
    IN const NET_PoeNetworkConfig_S* pConfig);

/**
 * @brief 注册设备发现信息回调（启动前必须调用）
 * @param [IN] cbFunc 回调函数指针
 * @return TRUE 成功，FALSE 失败
 */
NET_API BOOL STDCALL
NET_serverRegisterGetDiscoveryDeviceInfoCb(
    IN NET_CB_GetDiscoveryDeviceInfo cbFunc);

/**
 * @brief 注册免登录网络配置回调
 * @param [IN] cbFunc 回调函数指针
 * @return TRUE 成功，FALSE 失败
 */
NET_API BOOL STDCALL
NET_serverRegisterSetNetworkCb(IN NET_CB_SetNetwork cbFunc);

/**
 * @brief 启动设备发现响应服务（阻塞线程中运行 AF_PACKET 接收循环）
 * @param [IN] pstrInterfaceName 网卡名称 (如 "eth0")
 * @return TRUE 成功，FALSE 失败
 * @note 需先调用 NET_serverRegisterGetDiscoveryDeviceInfoCb 注册回调
 */
NET_API BOOL STDCALL
NET_serverStartDiscovery(IN const CHAR* pstrInterfaceName);

/**
 * @brief 停止设备发现响应服务
 * @return TRUE 成功，FALSE 失败
 */
NET_API BOOL STDCALL
NET_serverStopDiscovery(void);

/************************************************************************/
/*                       语音对讲 VoiceCom (服务端)                       */
/************************************************************************/
/** @brief 语音对讲播放回调: 收到NVR端音频时调用, 推送到扬声器 */
typedef void (STDCALL *NET_serverVoiceComPlayCallBack)(const char* pstrData, unsigned int uSize);
/**
 * @brief 语音对讲采集回调: SDK按协商参数主动拉取设备侧采集帧并发送到NVR
 * @param [IN]  pstAudioParam 当前 VoiceCom 会话协商的音频参数
 * @param [OUT] pstrBuffer    输出音频帧缓存
 * @param [IN]  uBufferSize  输出缓存长度
 * @param [IN]  lpUserData    用户数据
 * @return 实际写入的音频字节数，返回 <=0 表示当前无可用音频帧
 * @note 回调内应写入与 pstAudioParam 匹配的裸音频帧；建议每次返回 uFrameBytes 字节。
 */
typedef INT32 (STDCALL *NET_serverVoiceComCaptureCallBack)(
    IN const NET_VoiceComAudioParam_S* pstAudioParam,
    OUT CHAR* pstrBuffer,
    IN UINT32 uBufferSize,
    IN LPVOID lpUserData);

/**
 * @brief 启动语音对讲TCP监听
 * @param [IN]  uPort  监听端口, 默认9006
 * @return TRUE 成功，FALSE 失败
 */
NET_API BOOL STDCALL
NET_serverStartVoiceComServer(IN UINT32 uPort);

/**
 * @brief 停止语音对讲TCP监听
 * @return TRUE 成功，FALSE 失败
 */
NET_API BOOL STDCALL
NET_serverStopVoiceComServer(void);

/**
 * @brief 注册播放回调 (收到NVR音频 → 扬声器)
 * @param [IN]  cb  播放回调
 * @return TRUE 成功，FALSE 失败
 */
NET_API BOOL STDCALL
NET_serverRegisterVoiceComPlayCb(IN NET_serverVoiceComPlayCallBack cb);

/**
 * @brief 注册采集回调 (麦克风/LineIn -> NVR)
 * @param [IN]  cb          采集回调，传 NULL 表示注销
 * @param [IN]  lpUserData  用户数据，回调时原样透传
 * @return TRUE 成功，FALSE 失败
 * @note SDK负责按当前 VoiceCom 会话参数定时拉帧并发送，业务侧只需要提供采集帧。
 */
NET_API BOOL STDCALL
NET_serverRegisterVoiceComCaptureCb(IN NET_serverVoiceComCaptureCallBack cb,
                                         IN LPVOID lpUserData);

/**
 * @brief 发送麦克风采集的音频到NVR
 * @param [IN]  pstrData  音频帧数据，格式需与当前 VoiceCom 会话协商参数一致
 * @param [IN]  uSize 数据长度(字节)
 * @return TRUE 成功，FALSE 失败
 */
NET_API BOOL STDCALL
NET_serverSendVoiceComData(IN const CHAR* pstrData, IN UINT32 uSize);

/**
 * @brief 获取当前 VoiceCom 会话协商的音频参数
 * @param [OUT] pstAudioParam  音频参数
 * @return TRUE 成功，FALSE 表示尚未建立会话或参数未协商
 */
NET_API BOOL STDCALL
NET_serverGetVoiceComAudioParam(OUT pNET_VoiceComAudioParam_S pstAudioParam);

/************************************************************************/
/*                       录像帧流 RecordFrame (服务端)                    */
/************************************************************************/
/**
 * @brief 录像帧流开始回调: 收到客户端起止时间查询后调用, 由宿主打开录像源并填充流信息
 */
typedef NET_COMMON_ECODE_E (STDCALL *NET_serverRecordFrameStartCallBack)(
    IN pNET_RecordFrameStreamCond_S pstCond,
    INOUT pNET_RecordFrameStreamInfo_S pstInfo,
    IN LPVOID lpUserData);

/**
 * @brief 录像帧读取回调: SDK在TCP连接建立后循环拉取帧并发送给客户端
 * @return 实际写入 pstrBuffer 的负载字节数；0 表示暂时无帧；<0 表示结束/失败
 */
typedef INT32 (STDCALL *NET_serverRecordFrameReadCallBack)(
    IN const CHAR* pstrStreamId,
    OUT pNET_RecordFrameInfo_S pstFrameInfo,
    OUT CHAR* pstrBuffer,
    IN UINT32 uBufferSize,
    IN LPVOID lpUserData);

/** @brief 录像帧流停止回调: 客户端停止或流结束时调用 */
typedef NET_COMMON_ECODE_E (STDCALL *NET_serverRecordFrameStopCallBack)(
    IN const CHAR* pstrStreamId,
    IN LPVOID lpUserData);

NET_API BOOL STDCALL
NET_serverStartRecordFrameServer(IN UINT32 uPort);

NET_API BOOL STDCALL
NET_serverStopRecordFrameServer(void);

NET_API BOOL STDCALL
NET_serverRegisterRecordFrameStartCb(IN NET_serverRecordFrameStartCallBack cb,
                                         IN LPVOID lpUserData);

NET_API BOOL STDCALL
NET_serverRegisterRecordFrameReadCb(IN NET_serverRecordFrameReadCallBack cb,
                                        IN LPVOID lpUserData);

NET_API BOOL STDCALL
NET_serverRegisterRecordFrameStopCb(IN NET_serverRecordFrameStopCallBack cb,
                                        IN LPVOID lpUserData);

#ifdef __cplusplus
}
#endif

#endif
