/**
 * @FilePath     : http_communicate.c
 * @Author       : tianl (tianl@kfb.cn)
 * @Date         : 2025-05-27
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:40:00
 * @Description  : 运维平台 http 协议实现：登录 token 保存、升级包查询与下载、
 *                 模型包和模型集合包元数据查询。平台请求复用 libcurl。
 */
#include <unistd.h>
#include "http_communicate.h"
#include "curl.h"
#include <sys/statvfs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libgen.h>
#include <fcntl.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>
#include <sys/file.h>
#include <errno.h>
#include "bl_event.h"
#include "bussinessFormat.h"
#include "dlog.h"
#include "share_define.h"
#include "IpcRet.h"

/* 升级包下载进度；只被 libcurl 进度回调写、被日志和外部查询读。 */
typedef struct
{
    /* 本次下载的总字节数，来自服务器 Content-Length。 */
    double dltotal;
    /* 已下载字节数。 */
    double dlnow;
    /* 上一次回调时的百分比，用于只在百分比变化时打日志。 */
    int percentage_next;
    /* 当前下载百分比，0~100。 */
    int percentage;
    /* 下载完成标志；dlnow 达到 dltotal 时置 1。 */
    int done;
} DownloadProgress;

DownloadProgress g_progress = {0, 0, 0, 0}; // 初始化进度结构体

/* 存放会话标识 */
static char m_pchApiToken[128] = {0};
/* 存放管理员用户名 */
static char m_achUsername[32] = {0};
/* 存放管理员密码 */
static char m_achPasswd[32] = {0};
/* 存放会话标识 */
static char m_pchFilePath[1024] = {0};

size_t g_nUrlFileSize = 0; // 全局变量存储文件大小

/* 发送运维平台通用接口(http) */
int send_operatePlatform_with_http(const char *pHttpUrl, const int nType, const char *pToken, const cJSON *pSendData, char **pRecvMessage)
{
    int nRet = -1;
    if (NULL == pHttpUrl || NULL == pSendData)
    {
        return nRet;
    }
    char *pJsonBuf = NULL;
    pJsonBuf = cJSON_Print(pSendData);
    char *pOutJson = NULL;
    dlog_debug("发送给运维平台消息:%s", pJsonBuf);
    nRet = http_send(pHttpUrl, nType, pToken, pJsonBuf, &pOutJson);
    *pRecvMessage = pOutJson;
    if (pJsonBuf)
    {
        free(pJsonBuf);
        pJsonBuf = NULL;
    }
    if (pSendData)
    {
        cJSON_Delete(pSendData);
        pSendData = NULL;
    }
    return nRet;
}

/* 基础解析接口 */
int parse_operatePlatformBaseInfo(const char *pMessage, int *nResult, char **pData)
{
    int nRet = -1;
    cJSON *pNodeData = NULL;
    cJSON *pChildNode = NULL;
    if (NULL == pMessage)
    {
        return nRet;
    }
    /*创建操作句柄*/
    pNodeData = cJSON_Parse(pMessage);
    if (NULL == pNodeData)
    {
        dlog_error("传入的Json字符串有问题, 无法创建句柄");
        goto EXIT;
    }
    pChildNode = cJSON_GetObjectItem(pNodeData, "errcode");
    if (pChildNode)
    {
        nRet = pChildNode->valueint;
        goto EXIT;
    }

    pChildNode = cJSON_GetObjectItem(pNodeData, "result");
    if (NULL == pChildNode || (NULL != pChildNode && pChildNode->valueint != 200))
    {
        dlog_warn("接口请求返回失败了");
        goto EXIT;
    }
    else
    {
        *nResult = pChildNode->valueint;
    }

    /* 解析data */
    pChildNode = cJSON_GetObjectItem(pNodeData, "data");
    if (NULL == pChildNode)
    {
        dlog_error("获取【data】异常");
        goto EXIT;
    }
    *pData = cJSON_Print(pChildNode);
    nRet = 0;
EXIT:
    if (pNodeData)
    {
        cJSON_Delete(pNodeData);
        pNodeData = NULL;
    }
    return nRet;
}

/* 解析获取token过期错误码 */
int parse_tokenErrorCode(const char *pMessage, int *nErrorCode)
{
    int nRet = -1;
    cJSON *pNodeData = NULL;
    cJSON *pChildNode = NULL;
    if (NULL == pMessage)
    {
        dlog_error("传入参数异常");
        return nRet;
    }
    /*创建操作句柄*/
    pNodeData = cJSON_Parse(pMessage);
    if (NULL == pNodeData)
    {
        dlog_error("传入的Json字符串有问题, 无法创建句柄");
        goto EXIT;
    }
    /* token */
    pChildNode = cJSON_GetObjectItem(pNodeData, "errcode");
    if (NULL == pChildNode ||
        NULL == pChildNode->valueint)
    {
        goto EXIT;
    }
    *nErrorCode = pChildNode->valueint;
    nRet = 0;
EXIT:
    if (pNodeData)
    {
        cJSON_Delete(pNodeData);
        pNodeData = NULL;
    }
    return nRet;
}

/* 校验token是否过期 */
bool verify_apiToken(const char *pMessage)
{
    int nRet = -1;
    int nErrorCode = 0;
    nRet = parse_tokenErrorCode(pMessage, &nErrorCode);
    if (nRet == 0 && nErrorCode == 4001)
    {
        return true;
    }
    return false;
}

int parse_upgradePackInfoCopy(const char *pData, UpgradeDataItem_S *pUpgradeData, int *pDataSize)
{
    int nRet = -1;
    cJSON *pNodeData = NULL;
    cJSON *pArray = cJSON_CreateArray();
    cJSON *pChildData = NULL;
    cJSON *pItem = NULL;
    if (NULL == pData)
    {
        dlog_error("传入参数异常");
        return nRet;
    }
    /*创建操作句柄*/
    pNodeData = cJSON_Parse(pData);
    if (NULL == pNodeData)
    {
        dlog_error("传入的Json字符串有问题, 无法创建句柄");
        goto EXIT;
    }
    pArray = cJSON_GetObjectItem(pNodeData, "data");
    if (NULL == pArray)
    {
        dlog_error("获取节点[data]信息失败");
        goto EXIT;
    }

    int size = cJSON_GetArraySize(pArray);
    dlog_info("----------------------------");

    *pDataSize = size;
    dlog_info("size: %d", size);
    dlog_info("pArray: %s", cJSON_Print(pArray));
    for (int i = 0; i < size; i++)
    {
        pChildData = cJSON_GetArrayItem(pArray, i);
        if (NULL == pChildData)
        {
            dlog_error("获取节点信息失败");
            goto EXIT;
        }
        pItem = cJSON_GetObjectItem(pChildData, "id");
        if (NULL == pItem)
        {
            dlog_error("获取节点[id]信息失败");
            goto EXIT;
        }
        pUpgradeData[i].id = pItem->valueint;

        dlog_info("pUpgradeData[i].id:%d, i= %d", pUpgradeData[i].id, i);

        pItem = cJSON_GetObjectItem(pChildData, "version");
        if (NULL == pItem || NULL == pItem->valuestring)
        {
            dlog_error("获取节点[version]信息失败");
            goto EXIT;
        }

        strncpy(pUpgradeData[i].version, pItem->valuestring, sizeof(pUpgradeData[i].version) - 1);
        dlog_info("pUpgradeData[i].version:%s, i= %d", pUpgradeData[i].version, i);

        pItem = cJSON_GetObjectItem(pChildData, "file_path");
        if (NULL == pItem || NULL == pItem->valuestring)
        {
            dlog_error("获取节点[file_path]信息失败");
            goto EXIT;
        }
        strncpy(pUpgradeData[i].url, pItem->valuestring, sizeof(pUpgradeData[i].url) - 1);
        dlog_info("pUpgradeData[i].file_path:%s, i= %d", pUpgradeData[i].url, i);
    }

    nRet = 0;
EXIT:
    if (pNodeData)
    {
        cJSON_Delete(pNodeData);
        pNodeData = NULL;
    }
    return nRet;
}

int get_upgradePackInfoCopy(const char *pUsername, const char *pPwd, const char *pKeyWord, const int nType, int nPageId, UpgradeDataItem_S *pUpgradeData, int *pDataSize)
{
    int nRet = -1;
    char *pRecvMessage = NULL;
    int nResult = 0;
    char *pData = NULL;
    cJSON *pRootJson = NULL;
    /* 请求运维平台获取最新升级包 */
    pRootJson = cJSON_CreateObject();
    cJSON_AddNumberToObject(pRootJson, "type", nType);       /* 默认获取软件包 */
    cJSON_AddStringToObject(pRootJson, "keyword", pKeyWord); /* 搜索关键字默认传项目型号 */
    if (nPageId <= 0)
    {
        nPageId = 1;
    }
    cJSON_AddNumberToObject(pRootJson, "pageid", nPageId); /* 分页：默认第一页 */

    dlog_info("GETUPGRADEPACKURL获取token为：%s", m_pchApiToken);

    dlog_info("GETUPGRADEPACKURL获取token为：: %s\n", m_pchApiToken);

    if (m_pchApiToken[0] == '\0')
    {
        dlog_info("GETUPGRADEPACKURL获取token为空");
        return ERR_PLATFORM_TOKEN;
    }

    nRet = send_operatePlatform_with_http(GETUPGRADEPACKURL, 1, m_pchApiToken, pRootJson, &pRecvMessage);
    if (0 != nRet)
    {
        dlog_error("请求获取安装包信息失败");
        return nRet;
    }
    dlog_debug("收到运维平台返回的获取升级包信息结果:%s", pRecvMessage);
    /* 校验token是否过期 */
    if (true == verify_apiToken(pRecvMessage))
    {
        return ERR_PLATFORM_TOKEN;
    }

    nRet = parse_operatePlatformBaseInfo(pRecvMessage, &nResult, &pData);

    if (nRet == 0 && nResult != 200)
    {
        dlog_error("获取安装包信息失败");
        return nRet;
    }
    /* 解析获取软件包id及版本号 */
    nRet = parse_upgradePackInfoCopy(pData, pUpgradeData, pDataSize);
    if (0 != nRet)
    {
        dlog_error("获取软件包信息失败");
        return nRet;
    }
    return nRet;
}

/* 解析获得升级包下载链接 */
int parse_downUrl(const char *pData, char *pDownUrl, const int nLen)
{
    int nRet = -1;
    cJSON *pNodeData = NULL;
    cJSON *pChildNode = NULL;
    if (NULL == pData)
    {
        dlog_error("传入参数异常");
        return nRet;
    }
    /*创建操作句柄*/
    pNodeData = cJSON_Parse(pData);
    if (NULL == pNodeData)
    {
        dlog_error("传入的Json字符串有问题, 无法创建句柄");
        goto EXIT;
    }
    /* token */
    pChildNode = cJSON_GetObjectItem(pNodeData, "download_url");
    if (NULL == pChildNode ||
        NULL == pChildNode->valuestring)
    {
        dlog_error("获取节点[download_url]信息失败");
        goto EXIT;
    }
    strncpy(pDownUrl, pChildNode->valuestring, nLen);
    nRet = 0;
EXIT:
    if (pNodeData)
    {
        cJSON_Delete(pNodeData);
        pNodeData = NULL;
    }
    return nRet;
}

// 回调函数，用于写入下载的数据
size_t write_callback(void *ptr, size_t size, size_t nmemb, FILE *stream)
{
    size_t written = fwrite(ptr, size, nmemb, stream);
    return written;
}

// 进度回调函数
int progress_callback(void *ptr, double dltotal, double dlnow, double ultotal, double ulnow)
{
    // 更新进度
    g_progress.dltotal = dltotal;
    g_progress.dlnow = dlnow;
    g_progress.percentage_next = g_progress.percentage;
    g_progress.percentage = (int)((dlnow / dltotal) * 100);
    cJSON *pData = NULL;

    if (g_progress.percentage > g_progress.percentage_next)
    {
        dlog_debug("下载文件:[%s] 当前进度:[%d]", m_pchFilePath, g_progress.percentage);
        // pData = return_upgradeProgress(g_progress.percentage, m_pchFilePath);
    }

    // 如果下载完成，设置标志
    if (dlnow >= dltotal)
    {
        g_progress.done = 1;
    }

    return 0;
}

// 判断磁盘容量与文件大小关系
int isDiskSpaceGreater(const char *path)
{
    struct statvfs stat;

    // 获取指定路径的文件系统信息
    if (statvfs(path, &stat) != 0)
    {
        perror("statvfs");
        return ERR_PLATFORM_NO_PACKAGE;
    }

    // 计算磁盘总容量 (单位为字节)
    unsigned long total_space = stat.f_blocks * stat.f_frsize;

    // 判断是否大于50MB
    if (total_space > g_nUrlFileSize)
    {
        return 0;
    }
    else
    {
        return ERR_PLATFORM_NO_PACKAGE;
    }
}

size_t header_callback(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    size_t total_size = size * nmemb;
    if (strstr(ptr, "Content-Length"))
    {
        // 提取 Content-Length 中的文件大小
        sscanf(ptr, "Content-Length: %d", &g_nUrlFileSize); // 提取文件大小
        dlog_info("文件大小: %ld bytes\n", g_nUrlFileSize);   // 打印文件大小
    }
    return total_size;
}

// 获取文件大小（通过HTTP HEAD请求获取）
int get_remote_file_size(const char *pUrl)
{
    CURL *curl;
    CURLcode res;

    curl_global_init(CURL_GLOBAL_DEFAULT);
    curl = curl_easy_init();
    if (curl)
    {
        // 设置URL
        curl_easy_setopt(curl, CURLOPT_URL, pUrl);

        // 设置为HEAD请求，只获取响应头
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L); // 只请求头部信息，避免下载文件

        // 设置获取响应头回调函数
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header_callback);

        // 跳过 SSL 证书验证（仅用于测试，生产环境中不推荐）
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L); // 不验证证书
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L); // 不验证主机

        // 设置userdata为NULL或可以传递其他数据
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &g_nUrlFileSize);

        // 执行请求
        res = curl_easy_perform(curl);
        if (res != CURLE_OK)
        {
            dlog_error("请求失败: %s\n", curl_easy_strerror(res));
            return -1;
        }

        // 打印获取到的文件大小
        dlog_info("文件大小: %zu bytes\n", g_nUrlFileSize);

        // 清理资源
        curl_easy_cleanup(curl);
    }

    curl_global_cleanup();
    return 0;
}

// 上传文件的函数
int upload_file(const char *strUrl, const char *savePath)
{
    int nRet = -1;
    dlog_debug("下载链接:%s 保存目录：%s", strUrl, savePath);
    // 获取文件大小
    // nRet = get_remote_file_size(strUrl);
    // if (nRet != 0) {
    //    dlog_error( "无法获取文件大小\n");
    //    return nRet;
    //}
    //
    char cPathCopy[1024];        // 创建一个复制的路径
    strcpy(cPathCopy, savePath); // 复制路径到新的字符串
                                 //
    // char *pDir = dirname(savePath);  // 获取目录部分
    // nRet = isDiskSpaceGreater(pDir);
    // if(nRet != 0)
    //{
    //    dlog_error("空间不足");
    //    return nRet;
    //}

    curl_global_init(CURL_GLOBAL_DEFAULT);
    CURL *curl = curl_easy_init(); // 初始化libcurl
    curl_version_info_data *version_info = curl_version_info(CURLVERSION_NOW);
    if (!(version_info->features & CURL_VERSION_SSL))
    {
        dlog_debug("错误：libcurl 编译时未启用 SSL/TLS 支持！\n");
    }
    if (curl)
    {
        FILE *pOutputFile = fopen(cPathCopy, "wb"); // 打开要保存的文件流
        if (pOutputFile)
        {
            curl_easy_setopt(curl, CURLOPT_URL, strUrl);                   // 设置下载的URL
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback); // 设置写入数据的回调函数
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, pOutputFile);        // 设置写入数据的文件流

            // 设置下载进度回调函数
            curl_easy_setopt(curl, CURLOPT_PROGRESSFUNCTION, progress_callback);
            curl_easy_setopt(curl, CURLOPT_PROGRESSDATA, NULL);

            /* 低速限制设置为 30 字节/秒 */
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 30L);
            /* 如果低于30字节/秒，超出这个秒数断开 */
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 10L);

            // 启用进度信息
            curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

            // 启用调试输出，帮助你调试问题
            curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);

            // 跳过 SSL 证书验证（仅用于测试，生产环境中不推荐）
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L); // 不验证证书
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L); // 不验证主机

            CURLcode res = curl_easy_perform(curl); // 执行下载操作
            if (res != CURLE_OK)
            {
                dlog_error("下载文件失败, 失败原因: %s\n", curl_easy_strerror(res));
                fclose(pOutputFile);
                curl_easy_cleanup(curl); // 清理libcurl资源
                return -1;
            }
            fclose(pOutputFile);
        }
        else
        {
            dlog_error("打开文件失败\n");
            curl_easy_cleanup(curl); // 清理libcurl资源
            curl_global_cleanup();
            return -1;
        }
        curl_easy_cleanup(curl); // 清理libcurl资源
    }
    else
    {
        dlog_error("初始化libcurl失败\n");
    }
    // 全局清理 libcurl
    curl_global_cleanup();
    nRet = 0;
    return nRet;
}

void extractFileName(const char *url, char *pFileName)
{
    // 找到最后一个 '/' 出现的位置
    const char *lastSlash = strrchr(url, '/');
    if (lastSlash != NULL)
    {
        // 从 '/' 后面开始复制文件名
        strcpy(pFileName, lastSlash + 1);
    }
    else
    {
        // 如果没有 '/'，返回空字符串
        pFileName[0] = '\0';
    }
}

int judge_fileExist(const char *pFilePath)
{
    if (access(pFilePath, F_OK) == 0)
    {
        // 文件存在
        return 1;
    }
    // 文件不存在
    return 0;
}

int delete_file(const char *pFilePath)
{
    int nRet = -1;
    // 最大重试次数
    int nRetryCount = 5;
    // 没过两秒获取一次文件锁
    int nRetryInterval = 2;

    // 判断文件是否存在
    if (!judge_fileExist(pFilePath))
    {
        dlog_error("文件:%s不存在无法删除\n", pFilePath);
        return nRet;
    }

    // 尝试打开文件以获取文件锁
    int fd = open(pFilePath, O_RDONLY);
    if (fd == -1)
    {
        dlog_error("打开文件:%s失败\n", pFilePath);
        return nRet;
    }

    // 判断文件是否被其他程序占用
    while (flock(fd, LOCK_EX | LOCK_NB) == -1)
    {
        if (errno == EWOULDBLOCK)
        {
            // 文件被其他程序占用，等待重试
            if (nRetryCount-- > 0)
            {
                dlog_info("文件:%s被占用，等待 %d 秒后重试...\n", pFilePath, nRetryInterval);
                sleep(nRetryInterval); // 等待指定时间后重试
            }
            else
            {
                dlog_error("文件:%s长时间被占用，放弃删除\n", pFilePath);
                close(fd);
                return nRet;
            }
        }
        else
        {
            dlog_error("获取文件锁失败，文件:%s 错误:%d\n", pFilePath, errno);
            close(fd);
            return nRet;
        }
    }
    // 删除文件
    if (remove(pFilePath) == 0)
    {
        nRet = 0;
        dlog_info("文件:%s删除成功\n", pFilePath);
    }
    else
    {
        dlog_info("文件:%s删除失败\n", pFilePath);
    }

    // 释放文件锁
    flock(fd, LOCK_UN);
    close(fd);

    return nRet;
}

int get_upgradePack(const char *pUsername, const char *pPwd, const int nId, const char *pStoragePath, const char *pFileName)
{
    int nRet = -1;
    // 最大重下次数
    int nCount = 0;
    int nResult = 0;
    // 运维json返回的data数据
    char *pData = NULL;
    // 请求运维json
    cJSON *pRootJson = NULL;
    // 运维json返回整体数据
    char *pRecvMessage = NULL;
    char achPath[256];
    if (nId <= 0)
    {
        dlog_error("请求参数类型错误");
        return nRet;
    }
    /* 请求运维平台获取最新升级包下载链接 */
    pRootJson = cJSON_CreateObject();
    cJSON_AddStringToObject(pRootJson, "type", "download");
    cJSON_AddNumberToObject(pRootJson, "id", nId);
    cJSON_AddNumberToObject(pRootJson, "style", 1);
    nRet = send_operatePlatform_with_http(UPLOADUPGRADEPACKURL, 1, m_pchApiToken, pRootJson, &pRecvMessage);
    if (0 != nRet)
    {
        dlog_error("请求获取安装包下载路径失败");
        return nRet;
    }
    dlog_debug("收到运维平台返回的获取升级包下载路径结果:%s", pRecvMessage);
    /* 校验token是否过期 */
    if (true == verify_apiToken(pRecvMessage))
    {
        return ERR_PLATFORM_TOKEN;
    }
    nRet = parse_operatePlatformBaseInfo(pRecvMessage, &nResult, &pData);
    if (nRet == 0 && nResult != 200)
    {
        dlog_error("获取安装包下载路径失败");
        return nRet;
    }
    char achUrl[256] = {0};
    nRet = parse_downUrl(pData, achUrl, sizeof(achUrl) - 1);
    if (0 != nRet)
    {
        dlog_error("获取安装包下载路径失败");
        return nRet;
    }
    dlog_debug("安装包下载路径：%s", achUrl);
    char fileName[256]; // 假设文件名最大长度为 255
    extractFileName(achUrl, fileName);
    if (pStoragePath[strlen(pStoragePath) - 1] != '/')
    {
        strcat(pStoragePath, "/"); // 如果路径末尾没有斜杠，则添加一个斜杠
    }
    dlog_debug("存储路径:%s 文件名称:%s", pStoragePath, fileName);
    strcpy(achPath, pStoragePath); // 复制基础路径
    strcat(achPath, fileName);     // 追加文件名

    strcpy(pFileName, achPath);

    strncpy(m_pchFilePath, achPath, sizeof(m_pchFilePath) - 1);
    dlog_debug(" 拼接后的文件名称:%s", achPath);
    nRet = upload_file(achUrl, achPath);
    if (nRet == -1003)
    {
        return nRet;
    }
    // 获取下载三次
    while (nRet != 0 && nCount < 3)
    {
        delete_file(achPath);
        nRet = upload_file(achUrl, achPath);
        nCount++;
    }
    return nRet;
}

int get_autoUpdate(const char *pUsername, const char *pPwd, const char *pKeyWord, const int nType, const char *pVersion, UpgradeDataItem_S *pUpgradeData, int *pDataSize)
{
    int nRet = -1;
    // 运维平台返回json数据
    char *pRecvMessage = NULL;
    int nResult = 0;
    // json的data数据
    char *pData = NULL;
    // 最大获取升级包次数
    int nCount = 0;

    if (strlen(m_pchApiToken) <= 0)
    {
        /* token异常，重新登录 */
        // login_maintemamce_communicate();
        return -1;
    }

    while (1)
    {
        cJSON *pRootJson = NULL;
        /* 请求运维平台获取最新升级包 */
        pRootJson = cJSON_CreateObject();
        cJSON_AddNumberToObject(pRootJson, "type", nType);       /* 默认获取软件包 */
        cJSON_AddStringToObject(pRootJson, "keyword", pKeyWord); /* 搜索关键字默认传项目型号 */
        cJSON_AddNumberToObject(pRootJson, "pageid", 1);         /* 分页：默认第一页 */

        dlog_info("GETUPGRADEPACKURL获取token为：%s", m_pchApiToken);
        // 调用http接口
        nRet = send_operatePlatform_with_http(GETUPGRADEPACKURL, 1, m_pchApiToken, pRootJson, &pRecvMessage);
        if (0 != nRet)
        {
            dlog_error("请求获取安装包信息失败");
            return nRet;
        }
        dlog_debug("收到运维平台返回的获取升级包信息结果:%s", pRecvMessage);

        // 调用解析返回数据
        nRet = parse_operatePlatformBaseInfo(pRecvMessage, &nResult, &pData);

        /* token是否过期 */
        if (nRet == 4001)
        {
            /* token异常，重新登录 */
            // login_maintemamce_communicate();
            return -1;
        }

        if (nRet == 0 && nResult != 200)
        {
            dlog_error("获取安装包信息失败");
            return nRet;
        }
        /* 解析获取软件包id及版本号 */
        nRet = parse_upgradePackInfoCopy(pData, pUpgradeData, pDataSize);

        dlog_info("pDataSize: %d", *pDataSize);
        // 获取到最新升级包信息
        if (*pDataSize > 0)
        {
            break;
        }
        // 最多请求1分钟
        if (nCount > 20)
        {
            break;
        }
        nCount++;
        sleep(3);
    }
    // 如果运维有返回则发送control
    if (*pDataSize > 0 && nRet == 0)
    {
        if (strcmp(pVersion, pUpgradeData[0].version) != 0)
        {
            return 1;
        }
    }
    // 超出最大访问次数，返回control错误码
    if (nCount > 20)
    {
        return 2;
    }
    if (0 != nRet)
    {
        dlog_error("获取软件包信息失败");
        return nRet;
    }
    return nRet;
}

int set_LoginTocken(const char *pLogTocken)
{
    // 使用 strncpy 拷贝字符串，确保不会超过数组大小
    strncpy(m_pchApiToken, pLogTocken, sizeof(m_pchApiToken) - 1);

    // 确保字符串以空字符结尾
    m_pchApiToken[sizeof(m_pchApiToken) - 1] = '\0';

    // printf("m_pchApiToken: %s\n", m_pchApiToken);
    dlog_info("set_LoginTocken获取token为：%s", m_pchApiToken);

    return 0;
}

/* 比较两个版本号 */
/**
 * @brief  按数字段逐段比较两个版本号
 * @param  v1 第一个版本号
 * @param  v2 第二个版本号
 * @return {int} 1=v1 更新，-1=v2 更新，0=相同或参数为 NULL
 * @note   非数字字符跳过，适合 "V1.2.3"、"1.2.3_build4" 这类平台版本串。
 */
static int compare_versions(const char *v1, const char *v2)
{
    if (v1 == NULL || v2 == NULL)
    {
        return 0;
    }

    while (1)
    {
        // 跳过非数字字符
        while (*v1 != '\0' && !isdigit((unsigned char)*v1))
        {
            v1++;
        }
        while (*v2 != '\0' && !isdigit((unsigned char)*v2))
        {
            v2++;
        }

        // 转换数字部分
        long num1 = 0, num2 = 0;
        if (isdigit((unsigned char)*v1))
        {
            num1 = strtol(v1, (char **)&v1, 10);
        }
        if (isdigit((unsigned char)*v2))
        {
            num2 = strtol(v2, (char **)&v2, 10);
        }

        if (num1 > num2)
        {
            return 1;
        }
        else if (num1 < num2)
        {
            return -1;
        }

        // 如果两个都处理完毕，结束循环
        if ((*v1 == '\0' || !isdigit((unsigned char)*v1)) &&
            (*v2 == '\0' || !isdigit((unsigned char)*v2)))
        {
            break;
        }
    }

    return 0; // 版本相同
}

void get_latestVersion(const UpgradeDataItem_S *pUpgrade, int num_items, char *latest_version, int *latest_id, char *url)
{
    if (pUpgrade == NULL || num_items <= 0 || latest_version == NULL || latest_id == NULL)
    {
        return;
    }

    int latest_index = 0;
    for (int i = 1; i < num_items; i++)
    {
        if (compare_versions(pUpgrade[i].version, pUpgrade[latest_index].version) > 0)
        {
            latest_index = i;
        }
    }

    // 安全复制版本号
    snprintf(latest_version, 128, "%s", pUpgrade[latest_index].version);
    snprintf(url, 128, "%s", pUpgrade[latest_index].url);
    *latest_id = pUpgrade[latest_index].id;

    return;
}

/* 查询模型包元数据：software_list 的 extra 提供 model_id/size_bytes/sha256，
   download_software?style=1 提供下载地址。大小和哈希都指加密包本身。 */

typedef struct
{
    /* 响应体，malloc 分配；由调用方 free。 */
    char *data;
    /* 已收集字节数，不含结尾 0。 */
    size_t len;
} ModelHttpBuffer_S;

/**
 * @brief  把 HTTP 响应体追加到缓冲区
 * @param  ptr 本次收到的数据
 * @param  size 单个元素大小
 * @param  nmemb 元素个数
 * @param  userdata 指向 ModelHttpBuffer_S
 * @return {size_t} 已处理字节数；返回 0 表示内存不足，libcurl 会中止传输
 */
static size_t model_http_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    ModelHttpBuffer_S *buffer = (ModelHttpBuffer_S *)userdata;
    const size_t len = size * nmemb;
    char *grown = (char *)realloc(buffer->data, buffer->len + len + 1);
    if (grown == NULL)
    {
        return 0;
    }
    buffer->data = grown;
    memcpy(buffer->data + buffer->len, ptr, len);
    buffer->len += len;
    buffer->data[buffer->len] = '\0';
    return len;
}

/* 模型下载链路沿用现有约定：不校验服务器证书和主机名；旧升级查询仍走 http_send()。 */
/**
 * @brief  带 token 请求运维平台接口并返回响应体
 * @param  url 接口地址
 * @param  query 已拼好的 query 串，不含 '?'
 * @param  out 输出：响应体，malloc 分配，调用方 free
 * @return {int} 0=成功，-1002=token 为空，-1=请求失败或响应为空
 * @note   低速 30 字节/秒持续 10 秒即断开；网络卡住时不会无限等待。
 */
static int model_platform_get(const char *url, const char *query, char **out)
{
    if (m_pchApiToken[0] == '\0')
    {
        return ERR_PLATFORM_TOKEN;
    }
    char fullUrl[1024];
    snprintf(fullUrl, sizeof(fullUrl), "%s?%s", url, query);

    curl_global_init(CURL_GLOBAL_DEFAULT);
    CURL *curl = curl_easy_init();
    if (curl == NULL)
    {
        return -1;
    }
    ModelHttpBuffer_S buffer = {NULL, 0};
    struct curl_slist *headers = NULL;
    char tokenHeader[512];
    snprintf(tokenHeader, sizeof(tokenHeader), "ApiToken: %s", m_pchApiToken);
    headers = curl_slist_append(headers, tokenHeader);
    curl_easy_setopt(curl, CURLOPT_URL, fullUrl);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, model_http_write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buffer);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 30L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 10L);
    const CURLcode result = curl_easy_perform(curl);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    if (result != CURLE_OK || buffer.data == NULL)
    {
        free(buffer.data);
        return -1;
    }
    *out = buffer.data;
    return 0;
}

/**
 * @brief  判断上传文件名去掉目录和后缀后是否等于 model_id
 * @param  fileName 平台返回的 file_name，可能带目录
 * @param  modelId 完整模型 ID
 * @return {bool} true=匹配；任一参数为 NULL 时返回 false
 * @note   平台 software_list 没有 model_id 字段，只能靠文件名反推；
 *         这是过渡匹配方式，平台补字段后应改为直接比较。
 */
static bool model_file_name_matches(const char *fileName, const char *modelId)
{
    if (NULL == fileName || NULL == modelId)
    {
        return false;
    }
    const char *base = strrchr(fileName, '/');
    base = (base != NULL) ? base + 1 : fileName;
    const char *dot = strrchr(base, '.');
    const size_t nameLen = (dot != NULL) ? (size_t)(dot - base) : strlen(base);
    return nameLen == strlen(modelId) && strncmp(base, modelId, nameLen) == 0;
}

int get_model_package_info(const char *modelId, ModelPackageInfo_S *out)
{
    if (NULL == modelId || NULL == out)
    {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    if (m_pchApiToken[0] == '\0')
    {
        dlog_warn("模型包元数据查询：运维平台 token 为空");
        return ERR_PLATFORM_TOKEN;
    }

    /* 平台没有模型专用元数据：按现有软件包链路查 DEVICE_CODE，用上传文件名匹配 model_id */
    int nId = 0;
    int nTotalPage = 1;
    /* totalpage 异常时最多翻 20 页，避免接口返回错误数据导致死循环 */
    for (int page = 1; page <= nTotalPage && page <= 20 && nId <= 0; ++page)
    {
        char query[512];
        snprintf(query, sizeof(query), "type=0&keyword=%s&pageid=%d", MQTT_DEVICE_NAME, page);
        char *pRecv = NULL;
        int nRet = model_platform_get(GETUPGRADEPACKURL, query, &pRecv);
        if (nRet != 0 || NULL == pRecv)
        {
            free(pRecv);
            return (nRet != 0) ? nRet : -1;
        }
        if (verify_apiToken(pRecv))
        {
            free(pRecv);
            return ERR_PLATFORM_TOKEN;
        }
        int nResult = 0;
        char *pData = NULL;
        nRet = parse_operatePlatformBaseInfo(pRecv, &nResult, &pData);
        free(pRecv);
        if (nRet != 0 || nResult != 200 || NULL == pData)
        {
            free(pData);
            return -1;
        }
        cJSON *pRoot = cJSON_Parse(pData);
        free(pData);
        if (NULL == pRoot)
        {
            return -1;
        }
        cJSON *pTotal = cJSON_GetObjectItem(pRoot, "totalpage");
        if (pTotal != NULL && pTotal->valueint > 0)
        {
            nTotalPage = pTotal->valueint;
        }
        cJSON *pArray = cJSON_GetObjectItem(pRoot, "data");
        const int nCount = cJSON_GetArraySize(pArray);
        for (int i = 0; i < nCount; ++i)
        {
            cJSON *pItem = cJSON_GetArrayItem(pArray, i);
            cJSON *pModel = cJSON_GetObjectItem(pItem, "product_model");
            cJSON *pSoftware = cJSON_GetObjectItem(pItem, "software_model");
            const bool modelMatch = (pModel == NULL || pModel->valuestring == NULL ||
                                     strcmp(pModel->valuestring, MQTT_DEVICE_NAME) == 0 ||
                                     (pSoftware != NULL && pSoftware->valuestring != NULL &&
                                      strcmp(pSoftware->valuestring, MQTT_DEVICE_NAME) == 0));
            if (!modelMatch)
            {
                continue;
            }
            cJSON *pFile = cJSON_GetObjectItem(pItem, "file_name");
            if (pFile == NULL || pFile->valuestring == NULL ||
                !model_file_name_matches(pFile->valuestring, modelId))
            {
                continue;
            }
            cJSON *pId = cJSON_GetObjectItem(pItem, "id");
            cJSON *pVersion = cJSON_GetObjectItem(pItem, "version");
            nId = (pId != NULL) ? pId->valueint : 0;
            if (pVersion != NULL && pVersion->valuestring != NULL)
            {
                strncpy(out->version, pVersion->valuestring, sizeof(out->version) - 1);
            }
            break;
        }
        cJSON_Delete(pRoot);
    }
    if (nId <= 0)
    {
        dlog_warn("平台上没有找到模型包：%s", modelId);
        return ERR_PLATFORM_NO_PACKAGE;
    }

    char dlQuery[128];
    snprintf(dlQuery, sizeof(dlQuery), "type=download&id=%d&style=1", nId);
    char *pRecv = NULL;
    int nRet = model_platform_get(UPLOADUPGRADEPACKURL, dlQuery, &pRecv);
    if (nRet != 0 || NULL == pRecv)
    {
        free(pRecv);
        return (nRet != 0) ? nRet : -1;
    }
    if (verify_apiToken(pRecv))
    {
        free(pRecv);
        return ERR_PLATFORM_TOKEN;
    }
    int nResult = 0;
    char *pData = NULL;
    nRet = parse_operatePlatformBaseInfo(pRecv, &nResult, &pData);
    free(pRecv);
    if (nRet != 0 || nResult != 200 || NULL == pData)
    {
        free(pData);
        return -1;
    }
    nRet = parse_downUrl(pData, out->url, sizeof(out->url) - 1);
    free(pData);
    return nRet;
}

/* 查询当前型号的模型集合包候选：name=模型升级包、文件名含 -MODEL-、型号匹配。
 * 平台按创建时间倒序返回，按顺序填 url；调用方逐个读 manifest 判断兼容性。 */
int get_model_container_candidates(ModelContainerInfo_S *out, int maxCount)
{
    if (NULL == out || maxCount <= 0)
    {
        return -1;
    }
    memset(out, 0, sizeof(*out) * (size_t) maxCount);
    if (m_pchApiToken[0] == '\0')
    {
        return ERR_PLATFORM_TOKEN;
    }

    int nFound = 0;
    int nTotalPage = 1;
    for (int page = 1; page <= nTotalPage && page <= 20 && nFound < maxCount; ++page)
    {
        char query[512];
        snprintf(query, sizeof(query), "type=0&keyword=%s&pageid=%d", MQTT_DEVICE_NAME, page);
        char *pRecv = NULL;
        int nRet = model_platform_get(GETUPGRADEPACKURL, query, &pRecv);
        if (nRet != 0 || NULL == pRecv)
        {
            free(pRecv);
            return (nRet != 0) ? nRet : -1;
        }
        if (verify_apiToken(pRecv))
        {
            free(pRecv);
            return ERR_PLATFORM_TOKEN;
        }
        int nResult = 0;
        char *pData = NULL;
        nRet = parse_operatePlatformBaseInfo(pRecv, &nResult, &pData);
        free(pRecv);
        if (nRet != 0 || nResult != 200 || NULL == pData)
        {
            free(pData);
            return -1;
        }
        cJSON *pRoot = cJSON_Parse(pData);
        free(pData);
        if (NULL == pRoot)
        {
            return -1;
        }
        cJSON *pTotal = cJSON_GetObjectItem(pRoot, "totalpage");
        if (pTotal != NULL && pTotal->valueint > 0)
        {
            nTotalPage = pTotal->valueint;
        }
        cJSON *pArray = cJSON_GetObjectItem(pRoot, "data");
        const int nCount = cJSON_GetArraySize(pArray);
        for (int i = 0; i < nCount && nFound < maxCount; ++i)
        {
            cJSON *pItem = cJSON_GetArrayItem(pArray, i);
            cJSON *pName = cJSON_GetObjectItem(pItem, "name");
            if (pName == NULL || pName->valuestring == NULL ||
                strcmp(pName->valuestring, "模型升级包") != 0)
            {
                continue;
            }
            /* 集合包文件名带 "-MODEL-"，用它和普通软件包区分 */
            cJSON *pFile = cJSON_GetObjectItem(pItem, "file_name");
            if (pFile == NULL || pFile->valuestring == NULL ||
                strstr(pFile->valuestring, "-MODEL-") == NULL)
            {
                continue;
            }
            cJSON *pModel = cJSON_GetObjectItem(pItem, "product_model");
            cJSON *pSoftware = cJSON_GetObjectItem(pItem, "software_model");
            const bool modelMatch = (pModel == NULL || pModel->valuestring == NULL ||
                                     strcmp(pModel->valuestring, MQTT_DEVICE_NAME) == 0 ||
                                     (pSoftware != NULL && pSoftware->valuestring != NULL &&
                                      strcmp(pSoftware->valuestring, MQTT_DEVICE_NAME) == 0));
            if (!modelMatch)
            {
                continue;
            }
            cJSON *pId = cJSON_GetObjectItem(pItem, "id");
            const int nId = (pId != NULL) ? pId->valueint : 0;
            if (nId <= 0)
            {
                continue;
            }
            /* 翻页可能重复返回同一条，按文件名去重 */
            bool duplicated = false;
            for (int j = 0; j < nFound; ++j)
            {
                if (strcmp(out[j].file_name, pFile->valuestring) == 0)
                {
                    duplicated = true;
                    break;
                }
            }
            if (duplicated)
            {
                continue;
            }

            char dlQuery[128];
            snprintf(dlQuery, sizeof(dlQuery), "type=download&id=%d&style=1", nId);
            char *pUrlRecv = NULL;
            int nUrlRet = model_platform_get(UPLOADUPGRADEPACKURL, dlQuery, &pUrlRecv);
            if (nUrlRet != 0 || NULL == pUrlRecv)
            {
                free(pUrlRecv);
                continue;
            }
            if (verify_apiToken(pUrlRecv))
            {
                free(pUrlRecv);
                cJSON_Delete(pRoot);
                return ERR_PLATFORM_TOKEN;
            }
            int nUrlResult = 0;
            char *pUrlData = NULL;
            nUrlRet = parse_operatePlatformBaseInfo(pUrlRecv, &nUrlResult, &pUrlData);
            free(pUrlRecv);
            if (nUrlRet != 0 || nUrlResult != 200 || NULL == pUrlData)
            {
                free(pUrlData);
                continue;
            }
            char url[512] = {0};
            nUrlRet = parse_downUrl(pUrlData, url, sizeof(url) - 1);
            free(pUrlData);
            if (nUrlRet != 0 || url[0] == '\0')
            {
                continue;
            }
            cJSON *pVersion = cJSON_GetObjectItem(pItem, "version");
            if (pVersion != NULL && pVersion->valuestring != NULL)
            {
                strncpy(out[nFound].version, pVersion->valuestring, sizeof(out[nFound].version) - 1);
            }
            strncpy(out[nFound].file_name, pFile->valuestring, sizeof(out[nFound].file_name) - 1);
            strncpy(out[nFound].url, url, sizeof(out[nFound].url) - 1);
            ++nFound;
        }
        cJSON_Delete(pRoot);
    }
    if (nFound == 0)
    {
        dlog_warn("平台上没有模型集合包（name=模型升级包）");
    }
    return nFound;
}
