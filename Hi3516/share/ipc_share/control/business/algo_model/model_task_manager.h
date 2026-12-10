/**
 * @FilePath     : model_task_manager.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 14:05:42
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型任务（导入、删除）与 7110/7112 数据
 *
 * 同一时刻只运行一个任务；任务状态只放内存，重启后不保留。上传凭证由 7115
 * 受理时发出，只能用一次、60 秒有效。
 */
#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "IpcRet.h"

namespace AlgoModel
{
enum ModelTaskType_E
{
    kModelTaskDownload = 0, /* 从平台下载，一个任务可包含多个模型 */
    kModelTaskDelete,       /* 删除已安装的模型 */
    kModelTaskImport,       /* 本地导入：网页上传到设备后再安装 */
};

enum ModelTaskStage_E
{
    kModelStageResolving = 0, /* 正在向 operation 查询下载地址和校验值 */
    kModelStageWaitingUpload, /* 导入任务已受理，等待网页上传，60 秒内没有开始就失败 */
    kModelStageUploading,     /* 正在接收上传的加密包 */
    kModelStageDownloading,   /* operation 正在按分段下载 */
    kModelStageVerifying,     /* 正在核对明文大小和 SHA-256 */
    kModelStageInstalling,    /* 正在写安装目录和注册表 */
    kModelStageDeleting,      /* 正在删除模型文件 */
    kModelStageCancelling,    /* 已收到取消请求，等待下载侧停下 */
    kModelStageCompleted,     /* 全部模型处理完成 */
    kModelStageCancelled,     /* 用户取消，未完成的模型标记 skipped */
    kModelStageFailed,        /* 任一步失败，errorCode 给出原因 */
};

/**
 * @brief   : 向网络层注册上传回调，把 HTTP 上传事件转给任务管理器
 * @return   {void}
 * @note    : 进程启动时调用一次；回调运行在上传连接所在线程。
 */
void registerModelUploadHooks();

/* 下载任务里的单个模型条目；导入/删除任务不用 */
struct ModelDownloadItem_S
{
    /* 清单里的模型文件名 */
    std::string modelId;
    std::string status; /* resolving / downloading / verifying / installing / completed / failed / skipped */
    /* 已下载字节数，只用于展示进度，不代表已校验 */
    unsigned long long downloadedBytes;
    /* 清单里的明文字节数，进度百分比的分母 */
    unsigned long long expectedBytes;
    /* 本条目失败时的 IpcRet_E 负值，其余状态为 0 */
    int errorCode;
    /* 给网页看的中文失败原因 */
    std::string errorMessage;
    /* 失败后 operation 能否从已下载位置续传 */
    bool canResume;
    /* 本次下载请求要标记为已安装的事件；为空表示安装后标记该模型全部事件 */
    std::vector<unsigned int> events;
};

/* 7111 请求里的一个“算法行”：要下载/打开的模型和事件 */
struct AlgorithmRequest_S
{
    /* 模型 ID */
    std::string modelId;
    /* 事件枚举值；0 表示没有指定 */
    unsigned int event;
};

struct ModelTask_S
{
    /* 任务编号，形如 m<秒级时间戳>-<进程内序号> */
    std::string taskId;
    /* ModelTaskType_E 的取值 */
    int type;
    /* ModelTaskStage_E 的取值，决定 7112 的 status 字符串 */
    int stage;
    /* 单模型任务的模型名；下载任务用 items 里的列表 */
    std::string modelId;
    /* 7115 一次性上传凭证；beginUpload() 核对后立即清空 */
    std::string uploadToken;
    /* 上传明文写到这个暂存文件，安装成功或失败后删除 */
    std::string stagingPath;
    /* 单模型任务已写入字节数，只用于展示进度 */
    unsigned long long writtenBytes;
    /* 单模型任务的期望明文字节数 */
    unsigned long long expectedBytes;
    /* 任务级失败码，取第一个失败条目的 errorCode */
    int errorCode;
    /* 任务级中文失败原因 */
    std::string errorMessage;
    std::vector<ModelDownloadItem_S> items; /* 仅 download 任务 */
};

/**
 * @brief 模型任务队列和 7110/7112 数据组装，进程内单例。
 *
 * 对外方法都从网页命令线程和上传回调线程进入，内部用一把 mutex 串行化；
 * 下载和安装由单独的 worker 线程执行。任务状态只在内存，重启后丢失。
 */
class CModelTaskManager
{
public:
    /**
     * @brief   : 获取进程内唯一的任务管理器
     * @return   {CModelTaskManager &} 单例引用，首次调用时构造
     */
    static CModelTaskManager &instance();

    /**
     * @brief   : 启动任务 worker 线程
     * @return   {void}
     * @note    : 重复调用无副作用；析构时置停止标志并 join。
     */
    void init();

    /**
     * @brief   : 注册任务状态推送回调（7116）
     * @param    {std::function<void(const std::string &)>} notifier：收到与 7112 相同的 Data JSON
     * @return   {void}
     * @note    : 回调在任务锁内执行，回调实现里不能再调用本类方法，否则会死锁。
     *            传空函数表示关闭推送。
     */
    void setStatusNotifier(std::function<void(const std::string &)> notifier);

    /**
     * @brief   : 检查在线用户编号是否存在（网页是否已登录）
     * @param    {int} onlineUserId：网页会话里的在线用户编号，0 表示未登录
     * @return   {bool} true：在线；false：编号为 0 或不在在线用户列表里
     * @note    : 每次调用都从 CUserManage 取一份在线列表，没有缓存。
     */
    static bool isLoggedIn(int onlineUserId);

    /**
     * @brief   : 检查在线用户是否管理员
     * @param    {int} onlineUserId：网页会话里的在线用户编号
     * @return   {bool} true：该用户类型是管理员；编号为 0 或找不到用户时返回 false
     */
    static bool isAdmin(int onlineUserId);

    /**
     * @brief   : 组装 7110 响应：模型目录加安装、运行状态
     * @param    {int} onlineUserId：请求者编号，必须先登录
     * @param    {std::string *} json：输出参数，返回 Data 的 JSON 文本
     * @return   {int} OK：成功；ERR_USER_PERMISSION：未登录；ERR_MODEL_NOT_READY：模型目录未注入
     * @note    : 每个模型都会读注册表和运行状态，不修改任何状态。
     */
    int catalogJson(int onlineUserId, std::string *json);

    /**
     * @brief   : 组装 7112 响应：按 taskId 查当前或上一个结束的任务
     * @param    {int} onlineUserId：请求者编号，必须先登录
     * @param    {const char *} taskId：7111/7114/7115 返回的任务编号
     * @param    {std::string *} json：输出参数，返回与 7116 推送相同的 Data JSON
     * @return   {int} OK：成功；ERR_PARAM：taskId 为空；ERR_MODEL_TASK_NOT_FOUND：任务不存在或已被新任务顶掉
     */
    int queryTaskJson(int onlineUserId, const char *taskId, std::string *json);

    /**
     * @brief   : 受理 7115 本地导入，生成一次性上传凭证
     * @param    {int} onlineUserId：请求者编号，必须是管理员
     * @param    {const char *} modelId：要导入的模型文件名
     * @param    {ModelTask_S *} task：输出参数，可为 NULL；返回新任务（含 uploadToken）
     * @param    {bool *} alreadyInstalled：输出参数，可为 NULL；true 表示已安装，无需建任务
     * @return   {int} OK：已建任务或无需建任务；其他：IpcRet_E 负值，如权限、模型不存在、被占用、空间不足
     * @note    : 凭证只能用一次，60 秒内没有开始上传就自动失败；同时启动一个 detach 的超时线程。
     */
    int createImportTask(int onlineUserId, const char *modelId, ModelTask_S *task,
                         bool *alreadyInstalled);

    /**
     * @brief   : 受理 7114 删除模型
     * @param    {int} onlineUserId：请求者编号，必须是管理员
     * @param    {const char *} modelId：要删除的模型文件名
     * @param    {ModelTask_S *} task：输出参数，可为 NULL；返回新任务
     * @param    {bool *} alreadyMissing：输出参数，可为 NULL；true 表示本来就没装，无需建任务
     * @return   {int} OK：已建任务或无需建任务；ERR_USER_PERMISSION/ERR_MODEL_UNKNOWN/ERR_MODEL_IN_USE/ERR_MODEL_TASK_BUSY
     * @note    : 建任务时就把模型标成“变更中”，worker 完成删除后才清除。
     */
    int createDeleteTask(int onlineUserId, const char *modelId, unsigned int event,
                         ModelTask_S *task, bool *alreadyMissing, bool *synchronousDone);

    /**
     * @brief   : 受理 7111 下载任务
     * @param    {int} onlineUserId：请求者编号，必须是管理员
     * @param    {const std::vector<std::string> &} modelIds：要下载的模型名，可重复，内部去重
     * @param    {ModelTask_S *} task：输出参数，可为 NULL；返回新任务
     * @param    {bool *} alreadyInstalled：输出参数，可为 NULL；true 表示全部已安装，无需建任务
     * @return   {int} OK：已建任务或无需建任务；其他：IpcRet_E 负值，如权限、模型不存在、被占用、空间不足
     * @note    : 已核验安装的模型直接跳过；空间按剩余模型总大小一次性检查。
     */
    int createDownloadTask(int onlineUserId, const std::vector<std::string> &modelIds,
                           const std::vector<AlgorithmRequest_S> &algorithms,
                           ModelTask_S *task, bool *alreadyInstalled, bool *synchronousDone);

    /**
     * @brief   : 受理 7113 取消任务
     * @param    {int} onlineUserId：请求者编号，必须是管理员
     * @param    {const char *} taskId：要取消的任务编号
     * @param    {ModelTask_S *} task：输出参数，可为 NULL；返回取消后的任务快照
     * @return   {int} OK：已请求取消或任务已结束；ERR_PARAM：taskId 为空或任务类型不支持取消；ERR_MODEL_TASK_NOT_FOUND：任务不存在
     * @note    : 只有下载任务可以取消；取消是异步的，worker 收到通知后转发给 operation，
     *            30 秒内没有结果就按超时结束。
     */
    int cancelTask(int onlineUserId, const char *taskId, ModelTask_S *task);

    /**
     * @brief   : 接收 operation 进程发来的下载消息
     * @param    {int} actionCode：AC_MODEL_DOWNLOAD_META/PROGRESS/RESULT
     * @param    {const std::string &} data：消息 Data 的 JSON 文本
     * @return   {void}
     * @note    : 只在任务编号匹配且任务未结束时处理，其余消息直接丢弃。
     */
    void onOperationMessage(int actionCode, const std::string &data);

    /**
     * @brief   : 把阶段枚举转成网页使用的字符串
     * @param    {int} stage：ModelTaskStage_E 的取值
     * @return   {std::string} 形如 "downloading"；未知值返回 "unknown"
     */
    static std::string stageString(int stage);

    /**
     * @brief   : 上传开始前核对凭证并切换任务阶段
     * @param    {const char *} taskId：导入任务编号
     * @param    {const char *} token：7115 返回的一次性凭证
     * @param    {unsigned long long} size：本次上传的总字节数（加密包）
     * @param    {std::string *} stagingPath：输出参数，上传数据要写入的文件
     * @param    {std::string *} modelId：输出参数，可为 NULL；本次上传对应的模型
     * @param    {unsigned long long *} plainSize：输出参数，可为 NULL；解密后的期望明文字节数
     * @return   {int} OK：可以上传；ERR_PARAM：入参为空；ERR_MODEL_TASK_NOT_FOUND：任务或凭证不匹配；ERR_MODEL_VERIFY：上传大小超出包头范围
     * @note    : 成功后凭证立即清空，重复上传会被拒绝；包头 54~134 字节，明文长度由解密器再核对。
     */
    int beginUpload(const char *taskId, const char *token, unsigned long long size,
                    std::string *stagingPath, std::string *modelId,
                    unsigned long long *plainSize);

    /**
     * @brief   : 更新上传进度
     * @param    {const char *} taskId：导入任务编号
     * @param    {unsigned long long} received：已接收字节数
     * @return   {void}
     * @note    : 只在任务处于 uploading 阶段时更新，推送按 1 秒合并。
     */
    void uploadProgress(const char *taskId, unsigned long long received);

    /**
     * @brief   : 上传结束，把任务交给 worker 校验和安装
     * @param    {const char *} taskId：导入任务编号
     * @return   {void}
     * @note    : 任务不在 uploading 阶段时忽略，避免失败后又被推进。
     */
    void uploadFinished(const char *taskId);

    /**
     * @brief   : 上传失败，结束任务并删除暂存文件
     * @param    {const char *} taskId：导入任务编号
     * @param    {int} errorCode：失败码
     * @param    {const char *} message：给网页看的原因，NULL 时用 errorCode 的中文说明
     * @return   {void}
     * @note    : 任务已结束或编号不匹配时忽略。
     */
    void uploadFailed(const char *taskId, int errorCode, const char *message);

private:
    struct PendingMeta_S
    {
        /* operation 回报的模型名，必须与当前条目的 modelId 一致 */
        std::string modelId;
        /* 加密包字节数，用于核对上传大小 */
        unsigned long long cipherSize;
        /* 加密包 SHA-256；空串表示平台没有给出 */
        std::string cipherSha256;
        /* 模型明文大小；0 表示 operation 未返回 */
        unsigned long long plainSize;
        /* 模型明文 SHA-256；空串表示 operation 未返回 */
        std::string plainSha256;
        /* 下载地址 */
        std::string url;
        /* 续传起点（加密包内偏移） */
        unsigned long long offset;
        /* HTTP ETag，用于续传时确认资源没变 */
        std::string etag;
        /* 平台侧失败码，非 0 时不再发起下载 */
        int errorCode;
    };

    struct PendingResult_S
    {
        /* 本条目的模型名 */
        std::string modelId;
        /* completed / cancelled / 其他失败值 */
        std::string status;
        /* operation 给出的失败码 */
        int errorCode;
        /* 解出的明文暂存路径；空串表示用默认的 .part 路径 */
        std::string stagingPath;
        /* 失败后能否从已下载位置续传 */
        bool canResume;
    };

    CModelTaskManager();
    ~CModelTaskManager();
    CModelTaskManager(const CModelTaskManager &) = delete;
    CModelTaskManager &operator=(const CModelTaskManager &) = delete;

    void workerLoop();
    void timeoutLoop(std::string taskId);
    void processTask(const std::string &taskId);
    void processDownloadTask(const std::string &taskId);
    void finishCurrentLocked(int stage, int errorCode, const std::string &message);
    void notifyStatusLocked(bool force);
    ModelTask_S *findLocked(const char *taskId);
    bool isModelInUse(const char *modelId);
    void ensureAlgorithmState();
    void markDownloadAlgorithms(const ModelDownloadItem_S &item);
    void setModelAlgorithms(const char *modelId, bool installed);
    bool hasEnoughSpace(const char *installPath, unsigned long long expectedSize);
    std::string buildTaskJsonLocked(const ModelTask_S &task);
    static std::string taskTypeString(int type);
    static std::string makeTaskId();

    /* lock: 保护下面所有任务状态字段；worker 和命令线程都通过它串行访问 */
    std::mutex m_mutex;
    /* lock: 串行化算法状态文件的首次加载与迁移 */
    std::mutex m_stateInitMutex;
    /* 7116 推送回调；在 m_mutex 内调用，空函数表示不推送 */
    std::function<void(const std::string &)> m_statusNotifier;
    /* 上一次推送时间，用来把进度类推送合并到 1 秒一次 */
    std::chrono::steady_clock::time_point m_lastNotify;
    /* 当前任务；m_hasCurrent 为 false 时内容无效 */
    ModelTask_S m_current;
    /* 上一个结束的任务，供 7112 建任务后再次查询；m_hasLast 为 false 时内容无效 */
    ModelTask_S m_lastFinished;
    bool m_hasCurrent;
    bool m_hasLast;
    /* 待 worker 处理的 taskId；同一时刻只有一个活动任务，队列长度实际为 0 或 1 */
    std::deque<std::string> m_queue;
    /* worker 等待队列非空或停止标志，避免空转 */
    std::condition_variable m_cv;
    /* 等待 operation 回报 META/RESULT；与 m_cv 分开，避免进度消息误唤醒 worker */
    std::condition_variable m_operationCv;
    /* 最近一条 META 消息；m_metaReady 为 true 时才有效 */
    PendingMeta_S m_pendingMeta;
    /* 最近一条 RESULT 消息；m_resultReady 为 true 时才有效 */
    PendingResult_S m_pendingResult;
    bool m_metaReady;
    bool m_resultReady;
    /* 用户已请求取消当前下载；由 worker 检查后转发给 operation */
    bool m_cancelRequested;
    /* 任务执行线程；析构时 join */
    std::thread m_worker;
    /* 停止标志，析构前置 true 唤醒 worker 后 join */
    bool m_stop;
    /* 算法安装状态是否已完成加载和迁移 */
    bool m_algoStateReady;
};
}
