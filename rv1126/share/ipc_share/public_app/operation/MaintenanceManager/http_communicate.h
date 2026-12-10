/**
 * @FilePath     : http_communicate.h
 * @Author       : tianl (tianl@kfb.cn)
 * @Date         : 2025-05-27
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:40:00
 * @Description  : 运维平台 http 协议封装：保存登录 token，查询升级包、模型包
 *                 和模型集合包的元数据，并下载升级文件。
 */
#ifndef HTTP_COMMUNIACTE_H
#define HTTP_COMMUNIACTE_H

#include "http_send.h"

/* 模型包在平台上的类型值：生产值由平台团队分配，测试服务按 8 处理 */
#ifndef MODEL_PACKAGE_TYPE
#define MODEL_PACKAGE_TYPE 8
#endif

#define LOGINOPERATEPLATFORM "https://oam.itc-pa.cn/api/v2/user/login"
#define GETUPGRADEPACKURL "https://oam.itc-pa.cn/api/v2/project/software_list"
#define UPLOADUPGRADEPACKURL "https://oam.itc-pa.cn/api/v2/project/download_software"

/* 平台返回的模型包元数据；大小和 SHA-256 指加密包本身 */
typedef struct _ModelPackageInfo_
{
    /* 平台软件条目版本号，最长 127 字节。 */
    char version[128];
    /* 加密包下载地址（HTTPS），最长 511 字节。 */
    char url[512];
    /* 加密包字节数；下载侧用它做空间预检。 */
    unsigned long long size_bytes;
    /* 加密包 SHA-256，小写十六进制 64 字符加结尾 0。 */
    char sha256[65];
} ModelPackageInfo_S;

/* 平台上的模型集合包（一个型号一个容器） */
typedef struct _ModelContainerInfo_
{
    /* 集合包版本号，最长 127 字节。 */
    char version[128];
    /* 平台上的文件名，形如 xxx-MODEL-xxx，最长 255 字节。 */
    char file_name[256];
    /* 集合包下载地址（HTTPS），最长 511 字节。 */
    char url[512];
} ModelContainerInfo_S;

// 定义数据结构
typedef struct _UpgradeDataItem_
{
    char version[128]; /* 版本号 */
    char url[128];     /* 下载链接 */
    int id;            /* ID */
} UpgradeDataItem_S;

/* 升级包类型 */
typedef enum _UpgradePackType_
{
    ALLPACK = 0,      /* 软件包和固件包 */
    SOFTWAREPACK = 1, /* 软件包 */
    FIRMWAREPACK = 2, /* 固件包 */
} UpgradePackType_E;

/**
 * @brief  获取升级包信息列表
 * @param  [char*] pUsername - 运维平台账号
 * @param  [char*] pPwd - 运维平台密码
 * @param  [int*] pDataSize - 升级包个数
 * @param  [int] nType - 升级包类型
 * @param  [int] nPageId - 请求获取第几页的升级包列表
 * @param  [char*] pKeyWord - 搜索关键字，项目型号
 * @param  [UpgradeDataItem_S*] upgradeData - 升级包信息列表
 * @return [int] 请求结果： 成功返回0，失败返回错误码
 * @author lixl
 * @note
 */
int get_upgradePackInfoCopy(const char *pUsername, const char *pPwd, const char *pKeyWord, const int nType, const int nPageId, UpgradeDataItem_S *pUpgradeData, int *pDataSize);

/**
 * @brief  获取升级包下载路径
 * @param  [char*] pUsername - 运维平台账号
 * @param  [char*] pPwd - 运维平台密码
 * @param  [int] nId - 升级包id
 * @param  [char*] pStoragePath - 升级包下载路径
 * @return [int] 请求结果： 成功返回0，失败返回错误码
 * @author lixl
 * @note
 */
int get_upgradePack(const char *pUsername, const char *pPwd, const int nId, const char *pStoragePath, const char *pFileName);

/**
 * @brief  获取升级包下载路径
 * @param  [char*] pUsername - 运维平台账号
 * @param  [char*] pPwd - 运维平台密码
 * @param  [UpgradeDataItem_S*] pUpgradeData - 升级包信息列表
 * @param  [int] nType - 升级包类型
 * @param  [char*] pVersion - 当前版本号
 * @param  [char*] pKeyWord - 搜索关键字，项目型号
 * @return [int] 请求结果： 成功返回0，失败返回错误码
 * @author lixl
 * @note
 */
int get_autoUpdate(const char *pUsername, const char *pPwd, const char *pKeyWord, const int nType, const char *pVersion, UpgradeDataItem_S *pUpgradeData, int *pDataSize);

/**
 * @brief  保存运维平台登录后返回的 token
 * @param  [const char*] pLogTocken - 平台返回的 token，最长 127 字节，超出截断
 * @return [int] 固定返回 0
 * @note   后续所有平台请求都带这个 token；为空时查询接口直接返回 -1002。
 */
int set_LoginTocken(const char *pLogTocken);
/**
 * @brief  在升级包列表里按版本号挑出最新一项
 * @param  [const UpgradeDataItem_S*] pUpgrade - 升级包信息列表
 * @param  [int] num_items - 列表元素个数
 * @param  [char*] latest_version - 输出：最新版本号，调用方提供至少 128 字节
 * @param  [int*] latest_id - 输出：最新版本对应的升级包 id
 * @param  [char*] url - 输出：最新版本的下载链接，调用方提供至少 128 字节
 * @return {void}
 * @note   版本号按其中的数字段逐段比较，非数字字符跳过；列表为空时直接返回，
 *         输出参数保持原值。
 */
void get_latestVersion(const UpgradeDataItem_S *pUpgrade, int num_items, char *latest_version, int *latest_id, char *url);

/**
 * @brief  把 URL 指向的文件下载到本地路径（覆盖写）
 * @param  [const char*] strUrl - 下载地址
 * @param  [const char*] savePath - 本地保存路径；所在目录必须已存在
 * @return [int] 0=成功，-1=打开文件或下载失败
 * @note   下载中若速度低于 30 字节/秒持续 10 秒则断开；不校验 HTTPS 证书。
 */
int upload_file(const char *strUrl, const char *savePath);

/**
 * @brief  查询模型包元数据并取下载地址
 * @param  [const char*] modelId - 完整模型 ID
 * @param  [ModelPackageInfo_S*] out - 输出：加密包大小、SHA-256、版本和下载地址；
 *         函数入口先清零，成功时各字段为平台返回值
 * @return [int] 0 成功，-1 请求或解析失败，-1002 token 为空或已过期，-1003 平台上没有匹配的模型包
 * @note   复用运维平台登录 token、software_list 和 download_software?style=1；
 *         平台 extra 需提供 model_id、size_bytes、sha256 三个字段。
 *         这是平台上按 file_name 存放单模型包的过渡接口。
 */
int get_model_package_info(const char *modelId, ModelPackageInfo_S *out);

/**
 * @brief  查询当前型号的模型集合包候选（name=模型升级包）
 * @param  [ModelContainerInfo_S*] out - 输出数组：版本、文件名、下载地址；入口清零
 * @param  [int] maxCount - 最多返回多少条
 * @return [int] 候选条数（0 表示没有），负数表示错误，-1002 token 为空或已过期
 * @note   查询链路同软件升级包：type=0、keyword=DEVICE_CODE；
 *         平台按创建时间倒序返回，调用方按顺序逐个读 manifest 判断兼容性。
 */
int get_model_container_candidates(ModelContainerInfo_S *out, int maxCount);

#endif