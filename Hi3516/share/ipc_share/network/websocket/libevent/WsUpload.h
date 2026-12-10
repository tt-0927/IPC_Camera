/**
 * @FilePath     : WsUpload.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-09-20 11:12:27
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:40:00
 * @Description  : websocket 文件上传会话管理（evws 后端）：解析 Query 或首条
 *                 TEXT 参数，把 BINARY 分片按序追加到 .part 文件，收齐后同目录
 *                 rename 落地；模型上传交给 CModelUploadSession 解密后写明文。
 * @note         : 与 libwebsockets/WsUpload.h 的差异：连接句柄由 struct lws* 改为
 *                 void*（evws_connection*）；Query 由 EvwsServer 在握手前解析，
 *                 经 parse_param(pConn, mapQuery) 传入，会话期已拿不到 URI。
 */

#pragma once
#include <memory>

#if CAP_ALGO_MODEL
namespace Net { class CModelUploadSession; }
#endif
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

/**
 * @brief 按连接维护上传条目、参数缓存和错误原因。
 * @note  只能在 websocket 回调线程调用，本类不加锁；连接断开时必须调用 erase，
 *        否则条目和暂存文件会一直留在进程里。
 */
class CWsUpload
{
public:
    typedef struct UpgradePackage
    {
        /* 升级包声明的文件总数，用于按文件数折算整体进度。 */
        int totalFiles = 0;
        /* 已收到 stream_end 的文件数。 */
        int filesSent = 0;
        /* 升级包声明的总字节数，单位字节。 */
        int totalSize = 0;
        /* upgrade_start 到 upgrade_end 之间为 true。 */
        bool inProgress = false;
    } UpgradePackage_S;
    typedef struct UploadInfo
    {
        int nChunk = 0;            /* 当前第几分片 */
        int nChunks = 0;           /* 总分片数 */
        std::string chunkFilename; /* 文件分片名 */
        std::string chunkMd5;      /* 分片的名前缀=md5值 */
        int nChunkSize = 0;        /* 分片大小 */
        std::string filename;      /* 文件真实名称 */
        int nFileSize = 0;         /* 文件大小 */
        int nTotalFiles = 1;       /* 总文件数 */
        int nLen = 0;              /* 已追加到 .part 的字节数，用于判断是否收齐 */
        bool bUpload = false;      /* 预留标记，当前上传流程未使用 */
        bool bMerge = false;       /* 已 rename 落地或模型已移交，后续数据跳过 */
#if CAP_ALGO_MODEL
        /* 模型上传：一个会话管解密与明文落盘，收齐后只移交不 rename */
        bool bAlgoModel = false;
        /* 模型任务的 task_id，回包和业务层回调都用它定位任务。 */
        std::string taskId;
        /* 模型上传会话；非空时由它接收密文并写明文。 */
        std::shared_ptr<Net::CModelUploadSession> session;
#endif
        bool operator<(const UploadInfo &other) const
        {
            return filename < other.filename;
        }
    } UploadInfo_S;

    /**
     * @brief 追加保存首条 TEXT 消息的原始片段（同一连接多次收到时拼接）
     * @param pConn evws连接句柄
     * @param param 本次收到的文本片段
     * @return {void}
     */
    void store_param(void *pConn, std::string param);
    /**
     * @brief 取首条 TEXT 消息已拼好的内容
     * @param pConn evws连接句柄
     * @return {std::string} 未收到任何片段时返回空串
     */
    std::string get_param(void *pConn);
    /**
     * @brief 删除连接对应的参数缓存
     * @param pConn evws连接句柄
     * @return {void}
     */
    void del_param(void *pConn);
    /**
     * @brief Query参数解析（evws：握手前已解析好的 query map）
     * @param pConn evws连接句柄
     * @param mapQuery URI query 的 key/value 映射
     * @return {int} 0=成功，-1=缺少filename，-2=被拒绝（凭证失败或空间不足）
     */
    int parse_param(void *pConn, const std::map<std::string, std::string> &mapQuery);
    /**
     * @brief 首条 TEXT 消息的参数解析
     * @param pConn evws连接句柄
     * @param data 消息内容（JSON）
     * @param nLen 消息长度
     * @return {int} 0=成功，-1=参数非法，-2=被拒绝（空间不足或写盘失败）
     */
    int parse_param(void *pConn, const char *data, size_t nLen);
    /**
     * @brief 把本次 BINARY 数据追加到目标 .part 文件
     * @param pConn evws连接句柄
     * @param data 数据分片
     * @param nLen 分片长度
     * @return {int} 0=成功，-1=没有可写的上传条目，-2=写盘或模型校验失败
     * @note   失败原因记录在 m_errorMap，由 get_progressStr 下发给网页。
     */
    int write_data(void *pConn, const char *data, size_t nLen);
    /**
     * @brief 判断最后一个分片是否已收齐
     * @param pConn evws连接句柄
     * @return {bool} true=分片计数和字节数都到达声明值，可以 merge
     */
    bool is_eof(void *pConn);
    /**
     * @brief 把 .part 原子 rename 成目标文件；模型上传改为移交会话
     * @param pConn evws连接句柄
     * @return {int} 0=成功，-1=没有上传条目，-2=rename 失败
     */
    int merge(void *pConn);
    /**
     * @brief 删除连接的全部上传条目
     * @param pConn evws连接句柄
     * @return {void}
     * @note   未落地的 .part 或未完成的模型会话在这里清理；已落地的文件保留。
     */
    void erase(void *pConn);
    /**
     * @brief 设置上传文件落地目录
     * @param strFilePath 目录路径，末尾必须带 '/'
     * @return {void}
     */
    void set_file_path(const std::string &strFilePath);
    /**
     * @brief 取最近一个上传条目的目标文件全路径
     * @param pConn evws连接句柄
     * @return {std::string} 无条目时返回空串
     */
    std::string get_upload_filename(void *pConn);
    /**
     * @brief 计算上传百分比
     * @param pConn evws连接句柄
     * @return {int} 0~100；多文件任务按已完成文件数折算，未全部完成时最多 99
     */
    int get_progress(void *pConn);
    /**
     * @brief 生成下发给网页的进度 JSON
     * @param pConn evws连接句柄
     * @return {std::string} 正常为 {"Progress":n}；有错误时为 {"Progress":-1,"Reason":...}
     * @note   进度到 100 时顺带 erase 释放连接状态。
     */
    std::string get_progressStr(void *pConn);

private:
    /**
     * @brief 复制连接的上传条目到 uploadInfos
     * @param pConn evws连接句柄
     * @param uploadInfos 输出：条目副本，调用方修改后需整体写回 map
     * @return {int} 0=成功，-1=连接没有条目
     */
    int get_info(void *pConn, std::vector<UploadInfo_S> &uploadInfos);
    /**
     * @brief 上传目录剩余空间预检（statvfs）
     * @param nNeedBytes 本次上传的文件大小
     * @return {bool} true=空间足够（查询失败不拦截，写入失败兜底）
     */
    bool check_disk_space(size_t nNeedBytes);
    /**
     * @brief 记录上传错误（经 get_progressStr 以 Progress:-1 下发网页）
     * @param pConn evws连接句柄
     * @param strReason no_space/write_error/verify_error
     * @return {void}
     */
    void set_error(void *pConn, const std::string &strReason);
    /**
     * @brief 删除同目录其他待升级 .bin（新包 rename 成功后调用）
     * @param strKeepPath 本次上传成功的目标文件全路径（保留）
     * @return {void}
     */
    void cleanup_other_bins(const std::string &strKeepPath);

private:
    /* lock: 无锁；按连接句柄索引，只在 websocket 回调线程读写。 */
    std::map<void *, std::vector<UploadInfo_S>> m_uploadInfoMap;
    /* 首条 TEXT 消息的片段缓存；del_param 时清除。 */
    std::map<void *, std::string> m_storeParamMap;
    /* 升级包级进度，只被 upgrade_start/stream_end/upgrade_end 更新。 */
    std::map<void *, UpgradePackage_S> m_upgradePackageMap;
    /* 上传失败原因（no_space/write_error），优先于进度下发 */
    std::map<void *, std::string> m_errorMap;
    /**
     * @brief 上传的文件路径
     */
    std::string m_filePath;
};
