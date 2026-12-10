/**
 * @FilePath     : model_download_executor.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 16:52:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:40:00
 * @Description  : operation 进程里的模型包下载执行器：独立 worker 线程串行处理
 *                 元数据查询、HTTPS 断点续传和边下边解；消息线程只投递命令，
 *                 不阻塞。密文不落盘，明文写到 control 指定的 .staging 路径。
 */
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace ModelDownload
{
/** @brief 一次模型下载任务的全部参数，由 control 层查询平台元数据后下发。 */
struct StartParams_S
{
    /* 平台任务号；进度和结果回包时原样带回。 */
    std::string taskId;
    /* 模型 ID；必须与 AEMP 包头里的 model_id 一致，否则判校验失败。 */
    std::string modelId;
    /* 下载地址（HTTPS）；集合包成员也走这个地址，靠 Range 取片段。 */
    std::string url;
    /* 成员在集合包文件里的起始偏移，单位字节；0 表示整个 URL 就是该成员。 */
    unsigned long long rangeOffset;
    /* 成员密文长度（含 AEMP 包头），单位字节；0 表示整个 URL。 */
    unsigned long long cipherSize;
    /* 密文 SHA-256（小写十六进制）；为空表示不校验，续传时也不校验。 */
    std::string cipherSha256;
    /* 解出的明文长度，单位字节；用于包头校验和完成判定。 */
    unsigned long long plainSize;
    /* 明文 SHA-256（小写十六进制），与 AEMP 包头里的值比对。 */
    std::string plainSha256;
    /* 平台返回的 ETag；续传时带 If-Range，变化后改整包重下。 */
    std::string etag;
    /* 明文输出路径；必须位于 /opt/cam/model/.staging/ 下，worker 会校验前缀。 */
    std::string stagingPath;
};

/**
 * @brief 模型包下载执行器：一个 worker 线程串行处理查询和下载命令。
 * @note  消息线程只投递命令，不等待网络；下载、解密、写盘和回包都在 worker
 *        线程完成。init 前投递的命令会留在队列里，deinit 时按剩余顺序处理。
 */
class CModelDownloadExecutor
{
public:
    /**
     * @brief 取进程内唯一实例
     * @return {CModelDownloadExecutor &} 进程生命周期内始终有效
     * @note C++11 静态局部变量保证首次并发调用只构造一次。
     */
    static CModelDownloadExecutor &instance();

    /**
     * @brief 启动 worker 线程
     * @return {void}
     * @note 可重复调用；先 setSender 再 init，第一包回包才发得出去。
     */
    void init();
    /**
     * @brief 停止 worker 并等待线程退出
     * @return {void}
     * @note 置停止标记后 worker 会先处理完队列里的命令再退出；可重复调用。
     */
    void deinit();

    /**
     * @brief 注入 UDS 回包函数
     * @param sender 回包函数（actionCode + JSON 载荷），在 worker 线程调用
     * @return {void}
     * @note 函数对象被拷贝保存；worker 线程调用它，实现内部需要自行加锁。
     */
    void setSender(std::function<void(int, const std::string &)> sender);

    /**
     * @brief 投递元数据查询命令
     * @param taskId 平台任务号
     * @param modelId 完整模型 ID
     * @return {void}
     * @note 只入队，不检查平台是否可达；结果经 sendMessage 回包。
     */
    void resolve(const std::string &taskId, const std::string &modelId,
                 unsigned long long plainSize, const std::string &plainSha256);
    /**
     * @brief 投递下载命令
     * @param params 下载参数；stagingPath 必须位于 .staging 目录
     * @return {void}
     * @note 只入队；下载失败时 worker 内部最多自动续传 3 次再上报。
     */
    void start(const StartParams_S &params);
    /**
     * @brief 请求取消指定任务的下载
     * @param taskId 要取消的任务号
     * @return {void}
     * @note 只设置取消标记，不结束线程；正在执行的 curl 在写回调或进度回调
     *       返回 0 后中止，worker 删除暂存文件并回 cancelled。标记按 taskId
     *       匹配，不会影响随后启动的其他任务。
     */
    void cancel(const std::string &taskId);

private:
    enum CommandType_E
    {
        kCommandResolve = 0, /* 查询集合包 manifest 或单模型包元数据。 */
        kCommandStart,       /* 开始下载；取消走 m_cancelFlag，不入队。 */
        kCommandCancel,      /* 预留类型，当前没有代码投递。 */
    };

    struct Command_S
    {
        /* 命令类型，取值见 CommandType_E。 */
        int type;
        /* 任务号；回包时原样带回。 */
        std::string taskId;
        /* 模型 ID；resolve 用它查 manifest。 */
        std::string modelId;
        /* resolve 时固件清单里的明文大小和 SHA-256，用于挑选兼容的容器 */
        unsigned long long plainSize;
        std::string plainSha256;
        /* 仅 kCommandStart 使用。 */
        StartParams_S params;
    };

    /**
     * @brief 构造单例；worker 不在构造里启动，需要显式 init
     * @return {void}
     */
    CModelDownloadExecutor();
    /**
     * @brief 析构时调用 deinit，保证线程先退出
     * @return {void}
     */
    ~CModelDownloadExecutor();
    CModelDownloadExecutor(const CModelDownloadExecutor &) = delete;
    CModelDownloadExecutor &operator=(const CModelDownloadExecutor &) = delete;

    /**
     * @brief worker 主循环：阻塞取命令并串行执行
     * @return {void}
     * @note 只在 m_stop 置位且队列为空时退出。
     */
    void workerLoop();
    /**
     * @brief 查询平台元数据并回包
     * @param command kCommandResolve 命令
     * @return {void}
     * @note 在 worker 线程执行；失败也回包，error_code 说明原因。
     */
    void doResolve(const Command_S &command);
    /**
     * @brief 执行下载、解密和落盘，并回包结果
     * @param command kCommandStart 命令
     * @param retry 当前自动续传次数，首次为 0
     * @return {void}
     * @note 在 worker 线程执行；网络中断且断点可用时递归重试，最多 3 次。
     */
    void doStart(const Command_S &command, int retry = 0);
    /**
     * @brief 检查取消标记是否属于指定任务
     * @param taskId 待检查的任务号
     * @return {bool} true=该任务已被取消
     */
    bool isCancelRequested(const std::string &taskId);
    /**
     * @brief 发送一条回包
     * @param actionCode 消息码（AC_MODEL_DOWNLOAD_*）
     * @param data JSON 载荷
     * @return {void}
     * @note 锁内只拷贝回调，锁外调用；发送实现反调执行器时不会死锁。
     */
    void sendMessage(int actionCode, const std::string &data);

    /* lock: 保护 m_queue、m_stop 和 m_sender 的拷贝。 */
    std::mutex m_mutex;
    /* worker 在队列非空或 m_stop 变化时被唤醒。 */
    std::condition_variable m_cv;
    /* 待处理命令；消息线程入队、worker 取队首，没有容量上限，由 control 的请求速率约束。 */
    std::deque<Command_S> m_queue;
    /* worker 线程；init 创建，deinit join。 */
    std::thread m_worker;
    /* true 后 worker 处理完剩余命令退出。 */
    bool m_stop;
    /* 回包函数；由 OperationServer 注入，拷贝后在锁外调用。 */
    std::function<void(int, const std::string &)> m_sender;

    /* lock: 保护 m_cancelTask 与 m_cancelFlag 的配对读写。 */
    std::mutex m_cancelMutex;
    /* 最近一次被取消的任务号；与 m_cancelFlag 一起判断取消归属。 */
    std::string m_cancelTask;
    /* 取消标记；curl 写回调和进度回调据此中止当前下载。 */
    std::atomic<bool> m_cancelFlag;
};
}
