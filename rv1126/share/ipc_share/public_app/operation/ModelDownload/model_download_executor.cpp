/**
 * @FilePath     : model_download_executor.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 17:14:22
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:40:00
 * @Description  : 模型包下载执行器实现：查询集合包 manifest、按 Range 断点续传、
 *                 边下边解和失败续传，明文写入 .staging，密文不落盘。
 */

#include "model_download_executor.h"

#if CAP_ALGO_MODEL

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "aemp_decryptor.h"
#include "action_code.h"
#include "dlog.h"
#include "IpcRet.h"
#include "Json.h"
#include "sha256.h"

extern "C" {
#include "curl.h"
#include "http_communicate.h"
}

namespace ModelDownload
{
namespace
{
/* 解密输出缓冲大小；固定 64KB，避免按 curl 回调长度在栈上分配。 */
const size_t kOutputBufferSize = 64 * 1024;
/* 明文暂存目录；doStart 拒绝此目录以外的 stagingPath。 */
const char *const kStagingPrefix = "/opt/cam/model/.staging/";

/* 明文文件旁的续传记录，记录已落盘偏移和上次的 ETag/包头。 */
struct Sidecar_S
{
    /* 已落盘的明文字节数；续传时作为跳过长度。 */
    unsigned long long offset;
    /* 上次下载的 ETag；与服务器不一致时整包重下。 */
    std::string etag;
    /* AEMP 包头十六进制；续传时先回放给解密器恢复状态。 */
    std::string headerHex;
};

/* 一次 curl 下载的上下文；回调都在 worker 线程内同步执行。 */
struct DownloadCtx_S
{
    /* 明文输出文件；续传用 ab+，整包用 wb。 */
    FILE *file;
    /* memory: 非拥有指针，指向 doStart 栈上的解密器，生命周期覆盖本次请求。 */
    AlgoModel_NS::CAempDecryptor *dec;
    /* 本次下载参数副本。 */
    StartParams_S params;
    /* 解密输出缓冲，固定 kOutputBufferSize。 */
    unsigned char outBuf[kOutputBufferSize];
    /* 包头原文；续传时写入 sidecar 供下次回放。 */
    unsigned char rawHeader[AEMP_HEADER_MAX_SIZE];
    /* rawHeader 已收集字节数。 */
    size_t rawHeaderHave;
    /* 包头已解析并通过校验。 */
    bool headerReady;
    /* 包头校验结果；false 时写回调返回 0 中止。 */
    bool headerValid;
    /* 本次是断点续传（请求带 Range）。 */
    bool resume;
    /* 需要计算密文 SHA-256；只有整包下载才校验。 */
    bool hashCipher;
    /* 密文哈希上下文。 */
    Sha256Context_T cipherCtx;
    /* 已收到密文字节数（含包头）。 */
    unsigned long long cipherReceived;
    /* 已解出并写入文件的明文字节数。 */
    unsigned long long plainWritten;
    /* 服务器本次返回的 ETag。 */
    std::string etag;
    /* 服务器忽略 Range 返回 200，需要清空重下。 */
    bool restartFull;
    /* 本次请求必须返回 206；返回 200 说明 Range 无效。 */
    bool expectRange;
    /* Range 响应不是 206，按错误处理。 */
    bool rangeViolation;
    /* 最近一次 HTTP 状态码。 */
    long httpCode;
    /* 非 0 表示写回调已失败；-2 表示被取消。 */
    int error;
    /* memory: 非拥有指针，指向执行器的取消标记，只在本次 doStart 内有效。 */
    std::atomic<bool> *cancel;
    /* 上次上报进度的秒级时间；同一秒只写 sidecar 和回包一次。 */
    time_t lastProgress;
    /* 每秒保存 sidecar 的回调；为空表示不保存。 */
    std::function<void()> saveSidecar;
    /* 每秒上报已下载明文字节数的回调。 */
    std::function<void(unsigned long long)> reportProgress;
};

/**
 * @brief  把二进制转成小写十六进制串
 * @param  data 二进制数据
 * @param  len 字节数
 * @return {std::string} 长度为 len*2 的十六进制串；用于和平台下发的哈希值比较
 */
std::string bytesToHex(const unsigned char *data, size_t len)
{
    static const char *kHex = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i)
    {
        out.push_back(kHex[data[i] >> 4]);
        out.push_back(kHex[data[i] & 0x0F]);
    }
    return out;
}

/**
 * @brief  把十六进制串还原成二进制
 * @param  hex 小写或大写十六进制串，长度必须为偶数
 * @param  out 输出缓冲，至少 cap 字节
 * @param  cap 输出缓冲容量
 * @param  len 输出：实际写入字节数
 * @return {bool} true=解析成功；false=长度为奇数、超容量或有非法字符
 */
bool hexToBytes(const std::string &hex, unsigned char *out, size_t cap, size_t *len)
{
    if (hex.size() % 2 != 0 || hex.size() / 2 > cap)
    {
        return false;
    }
    for (size_t i = 0; i < hex.size() / 2; ++i)
    {
        char *end = NULL;
        const std::string pair = hex.substr(i * 2, 2);
        const long value = strtol(pair.c_str(), &end, 16);
        if (end == NULL || *end != '\0')
        {
            return false;
        }
        out[i] = (unsigned char) value;
    }
    *len = hex.size() / 2;
    return true;
}

bool sha256Matches(const AlgoModel_NS::AempHeaderInfo_S &info, const std::string &expectHex)
{
    return bytesToHex(info.plainSha256, sizeof(info.plainSha256)) == expectHex;
}

/**
 * @brief  校验 AEMP 包头与本次参数是否对应
 * @param  ctx 下载上下文，包头已由解密器解析
 * @return {bool} true=模型 ID、明文大小、密文长度和明文 SHA-256 全部一致
 * @note   密文长度允许 0（整文件下载，长度未知），其余字段必须匹配；
 *         校验失败说明 URL 或平台元数据被换过，不能继续写暂存。
 */
bool checkHeader(DownloadCtx_S *ctx)
{
    const AlgoModel_NS::AempHeaderInfo_S &info = ctx->dec->header();
    if (strcmp(info.modelId, ctx->params.modelId.c_str()) != 0 || info.plainSize != ctx->params.plainSize)
    {
        return false;
    }
    if ((unsigned long long) info.headerSize + info.plainSize != ctx->params.cipherSize && ctx->params.cipherSize != 0)
    {
        return false;
    }
    return sha256Matches(info, ctx->params.plainSha256);
}

/**
 * @brief  curl 数据回调：密文分片边解边写入暂存文件
 * @param  ptr 本次收到的数据
 * @param  size 单个元素大小
 * @param  nmemb 元素个数
 * @param  userdata 指向 DownloadCtx_S
 * @return {size_t} 已处理字节数；返回 0 让 curl 中止本次传输
 * @note   返回 0 的三种情况：收到取消、Range 失效需要整包重下、解密或写盘失败；
 *         具体原因记录在 ctx->error / restartFull / rangeViolation。
 */
size_t downloadWriteCallback(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    DownloadCtx_S *ctx = static_cast<DownloadCtx_S *>(userdata);
    const size_t len = size * nmemb;
    if (ctx->cancel->load() || ctx->restartFull || ctx->rangeViolation)
    {
        return 0;
    }

    if (!ctx->headerReady)
    {
        size_t copy = len;
        if (copy > AEMP_HEADER_MAX_SIZE - ctx->rawHeaderHave)
        {
            copy = AEMP_HEADER_MAX_SIZE - ctx->rawHeaderHave;
        }
        memcpy(ctx->rawHeader + ctx->rawHeaderHave, ptr, copy);
        ctx->rawHeaderHave += copy;
    }
    if (ctx->hashCipher)
    {
        sha256_update(&ctx->cipherCtx, reinterpret_cast<const unsigned char *>(ptr), len);
    }

    /* 边下边解：密文分片直接喂解密器，明文追加到暂存文件，内存里不留整包 */
    size_t offset = 0;
    while (offset < len)
    {
        size_t part = len - offset;
        if (part > sizeof(ctx->outBuf))
        {
            part = sizeof(ctx->outBuf);
        }
        size_t outLen = 0;
        const int ret = ctx->dec->feed(reinterpret_cast<const unsigned char *>(ptr) + offset,
                                       part,
                                       ctx->outBuf,
                                       sizeof(ctx->outBuf),
                                       &outLen);
        if (ret != 0)
        {
            ctx->error = ret;
            return 0;
        }
        if (outLen > 0 && fwrite(ctx->outBuf, 1, outLen, ctx->file) != outLen)
        {
            ctx->error = -1;
            return 0;
        }
        ctx->plainWritten += outLen;
        offset += part;
    }
    ctx->cipherReceived += len;

    if (!ctx->headerReady && ctx->dec->headerReady())
    {
        ctx->headerReady = true;
        ctx->rawHeaderHave = ctx->dec->header().headerSize;
        if (!checkHeader(ctx))
        {
            ctx->headerValid = false;
            ctx->error = AlgoModel_NS::AEMP_ERR_HEADER;
            return 0;
        }
        ctx->headerValid = true;
    }
    return len;
}

/**
 * @brief  curl 响应头回调：记录状态码和 ETag
 * @param  buffer 一行响应头
 * @param  size 单个元素大小
 * @param  nitems 元素个数
 * @param  userdata 指向 DownloadCtx_S
 * @return {size_t} 已处理字节数，始终等于本行长度
 * @note   续传请求收到 200 说明服务器没有按 Range 返回：可能 ETag 变了，
 *         标记 restartFull 后由 doStart 清空暂存改整包下载。
 */
size_t downloadHeaderCallback(char *buffer, size_t size, size_t nitems, void *userdata)
{
    DownloadCtx_S *ctx = static_cast<DownloadCtx_S *>(userdata);
    const size_t len = size * nitems;
    std::string line(buffer, len);
    if (line.compare(0, 5, "HTTP/") == 0)
    {
        int code = 0;
        if (sscanf(line.c_str(), "HTTP/%*s %d", &code) == 1)
        {
            ctx->httpCode = code;
            if (ctx->resume && code == 200)
            {
                ctx->restartFull = true;
            }
            if (ctx->expectRange && code == 200)
            {
                /* 要成员片段却拿到 200：服务器不支持 Range，按整包错误处理 */
                ctx->rangeViolation = true;
            }
        }
    }
    else if (line.size() > 5)
    {
        std::string key = line.substr(0, 5);
        for (size_t i = 0; i < key.size(); ++i)
        {
            key[i] = (char) tolower(key[i]);
        }
        if (key == "etag:")
        {
            std::string value = line.substr(5);
            while (!value.empty() && (value[0] == ' ' || value[0] == '\t'))
            {
                value.erase(0, 1);
            }
            while (!value.empty() && (value[value.size() - 1] == '\r' || value[value.size() - 1] == '\n' || value[value.size() - 1] == ' '))
            {
                value.erase(value.size() - 1);
            }
            ctx->etag = value;
        }
    }
    return len;
}

/**
 * @brief  curl 进度回调：按秒保存断点和回包
 * @param  clientp 指向 DownloadCtx_S
 * @param  dltotal 总下载字节数（未使用）
 * @param  dlnow 已下载字节数（未使用）
 * @param  ultotal 上传总字节数（未使用）
 * @param  ulnow 已上传字节数（未使用）
 * @return {int} 0=继续，1=用户取消，curl 立即中止
 * @note   只在秒数变化时写 sidecar 和回包，避免高频写 flash。
 */
int downloadProgressCallback(void *clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    DownloadCtx_S *ctx = static_cast<DownloadCtx_S *>(clientp);
    if (ctx->cancel->load())
    {
        return 1;
    }
    const time_t now = time(NULL);
    if (now != ctx->lastProgress)
    {
        ctx->lastProgress = now;
        if (ctx->saveSidecar)
        {
            ctx->saveSidecar();
        }
        if (ctx->reportProgress)
        {
            ctx->reportProgress(ctx->plainWritten);
        }
    }
    return 0;
}

std::string sidecarPath(const std::string &stagingPath)
{
    return stagingPath + ".meta";
}

/**
 * @brief  读取明文文件旁的续传记录
 * @param  path sidecar 文件路径
 * @param  out 输出：偏移、ETag 和包头十六进制
 * @return {bool} true=记录完整（偏移大于 0、ETag 和包头都非空）
 */
bool loadSidecar(const std::string &path, Sidecar_S *out)
{
    FILE *file = fopen(path.c_str(), "rb");
    if (file == NULL)
    {
        return false;
    }
    char buffer[1024] = { 0 };
    const size_t read = fread(buffer, 1, sizeof(buffer) - 1, file);
    fclose(file);
    if (read == 0)
    {
        return false;
    }
    Json::Object *pRoot = Json::init(std::string(buffer, read));
    if (pRoot == NULL)
    {
        return false;
    }
    long long offset = 0;
    Json::get(pRoot, "offset", offset);
    Json::get(pRoot, "etag", out->etag);
    Json::get(pRoot, "header", out->headerHex);
    Json::deinit(pRoot);
    out->offset = (unsigned long long) offset;
    return out->offset > 0 && !out->etag.empty() && !out->headerHex.empty();
}

/**
 * @brief  原子写入续传记录
 * @param  path sidecar 文件路径
 * @param  offset 已落盘的明文字节数
 * @param  etag 本次响应 ETag
 * @param  header AEMP 包头原文
 * @param  headerLen 包头字节数
 * @return {void}
 * @note   先写 .tmp 并 fsync 再 rename，断电后不会留下半截记录；
 *         写入失败只丢续传能力，不影响本次下载。
 */
void saveSidecar(const std::string &path, unsigned long long offset, const std::string &etag, const unsigned char *header, size_t headerLen)
{
    Json::Object *pRoot = Json::init();
    Json::add(pRoot, "offset", (long long) offset);
    Json::add(pRoot, "etag", etag);
    Json::add(pRoot, "header", bytesToHex(header, headerLen));
    const std::string text = Json::to_string(pRoot);
    Json::deinit(pRoot);

    const std::string tmp = path + ".tmp";
    FILE *file = fopen(tmp.c_str(), "wb");
    if (file == NULL)
    {
        return;
    }
    const bool ok = fwrite(text.data(), 1, text.size(), file) == text.size();
    fflush(file);
    fsync(fileno(file));
    fclose(file);
    if (ok)
    {
        rename(tmp.c_str(), path.c_str());
    }
    else
    {
        unlink(tmp.c_str());
    }
}

void unlinkIfExists(const std::string &path)
{
    if (!path.empty())
    {
        unlink(path.c_str());
    }
}
}

CModelDownloadExecutor &CModelDownloadExecutor::instance()
{
    static CModelDownloadExecutor s_instance;
    return s_instance;
}

CModelDownloadExecutor::CModelDownloadExecutor() : m_stop(false), m_cancelFlag(false)
{
}

CModelDownloadExecutor::~CModelDownloadExecutor()
{
    deinit();
}

void CModelDownloadExecutor::init()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_worker.joinable())
    {
        return;
    }
    curl_global_init(CURL_GLOBAL_DEFAULT);
    m_stop = false;
    m_worker = std::thread(&CModelDownloadExecutor::workerLoop, this);
}

void CModelDownloadExecutor::deinit()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
    }
    m_cv.notify_all();
    if (m_worker.joinable())
    {
        m_worker.join();
    }
}

void CModelDownloadExecutor::setSender(std::function<void(int, const std::string &)> sender)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_sender = sender;
}

void CModelDownloadExecutor::resolve(const std::string &taskId, const std::string &modelId,
                                     unsigned long long plainSize, const std::string &plainSha256)
{
    Command_S command = Command_S();
    command.type = kCommandResolve;
    command.taskId = taskId;
    command.modelId = modelId;
    command.plainSize = plainSize;
    command.plainSha256 = plainSha256;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_queue.push_back(command);
    }
    m_cv.notify_one();
}

void CModelDownloadExecutor::start(const StartParams_S &params)
{
    Command_S command = Command_S();
    command.type = kCommandStart;
    command.taskId = params.taskId;
    command.modelId = params.modelId;
    command.params = params;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_queue.push_back(command);
    }
    m_cv.notify_one();
}

void CModelDownloadExecutor::cancel(const std::string &taskId)
{
    std::lock_guard<std::mutex> lock(m_cancelMutex);
    m_cancelTask = taskId;
    m_cancelFlag.store(true);
}

bool CModelDownloadExecutor::isCancelRequested(const std::string &taskId)
{
    std::lock_guard<std::mutex> lock(m_cancelMutex);
    return m_cancelFlag.load() && m_cancelTask == taskId;
}

void CModelDownloadExecutor::sendMessage(int actionCode, const std::string &data)
{
    std::function<void(int, const std::string &)> sender;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        sender = m_sender;
    }
    /* 锁外调用：发送实现可能反调执行器（例如取消），持锁调用会自锁 */
    if (sender)
    {
        sender(actionCode, data);
    }
}

void CModelDownloadExecutor::workerLoop()
{
    for (;;)
    {
        Command_S command = Command_S();
        command.type = kCommandResolve;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock,
                      [this]
                      {
                          return m_stop || !m_queue.empty();
                      });
            if (m_stop && m_queue.empty())
            {
                return;
            }
            command = m_queue.front();
            m_queue.pop_front();
        }
        if (command.type == kCommandResolve)
        {
            doResolve(command);
        }
        else if (command.type == kCommandStart)
        {
            doStart(command);
        }
    }
}

namespace
{
/* 集合包文件头魔数 "AMOD"，用于确认 URL 指向的是集合包而不是单模型包。 */
const char kContainerMagic[4] = { 'A', 'M', 'O', 'D' };
/* manifest 上限只防止异常包占用内存，正常型号远小于此值。 */
const size_t kContainerManifestMax = 1024 * 1024;
/* 首次读取头部加 16KB，常见 manifest 一次拿全；更大的再补读。 */
const size_t kContainerProbeSize = 10 + 16384;

/* manifest 里一个模型成员的下载参数。 */
struct ContainerMember_S
{
    /* 模型 ID，来自 manifest 的 model_id。 */
    std::string modelId;
    /* 成员密文在集合包文件中的起始偏移，单位字节。 */
    unsigned long long offset;
    /* 成员密文长度（含 AEMP 包头），单位字节。 */
    unsigned long long cipherSize;
    /* 解出的明文长度，单位字节。 */
    unsigned long long plainSize;
    /* 密文 SHA-256（小写十六进制）。 */
    std::string cipherSha256;
    /* 明文 SHA-256（小写十六进制）。 */
    std::string plainSha256;
};

/* manifest 请求的响应收集器；只取前 64KB，超出视为异常响应。 */
struct ManifestHttp_S
{
    /* HTTP 状态码；必须为 206。 */
    long httpCode;
    /* 响应 ETag；作为后续成员下载的 If-Range 值。 */
    std::string etag;
    /* 响应体，上限为 manifest 上限加 10 字节固定头。 */
    std::string body;
};

size_t manifestWriteCallback(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    ManifestHttp_S *ctx = static_cast<ManifestHttp_S *>(userdata);
    const size_t len = size * nmemb;
    if (ctx->body.size() + len > kContainerManifestMax + 10)
    {
        return 0;
    }
    ctx->body.append(ptr, len);
    return len;
}

size_t manifestHeaderCallback(char *buffer, size_t size, size_t nitems, void *userdata)
{
    ManifestHttp_S *ctx = static_cast<ManifestHttp_S *>(userdata);
    const size_t len = size * nitems;
    std::string line(buffer, len);
    if (line.compare(0, 5, "HTTP/") == 0)
    {
        int code = 0;
        if (sscanf(line.c_str(), "HTTP/%*s %d", &code) == 1)
        {
            ctx->httpCode = code;
        }
    }
    else if (line.size() > 5)
    {
        std::string key = line.substr(0, 5);
        for (size_t i = 0; i < key.size(); ++i)
        {
            key[i] = (char) tolower(key[i]);
        }
        if (key == "etag:")
        {
            std::string value = line.substr(5);
            while (!value.empty() && (value[0] == ' ' || value[0] == '\t'))
            {
                value.erase(0, 1);
            }
            while (!value.empty() && (value[value.size() - 1] == '\r' || value[value.size() - 1] == '\n' || value[value.size() - 1] == ' '))
            {
                value.erase(value.size() - 1);
            }
            ctx->etag = value;
        }
    }
    return len;
}

unsigned int readBe16(const unsigned char *p)
{
    return ((unsigned int) p[0] << 8) | p[1];
}

unsigned int readBe32(const unsigned char *p)
{
    return ((unsigned int) p[0] << 24) | ((unsigned int) p[1] << 16) | ((unsigned int) p[2] << 8) | p[3];
}

/**
 * @brief  读取集合包头和 manifest，找到同名成员
 * @param  url 集合包下载地址
 * @param  modelId 目标模型 ID
 * @param  member 输出：成员的偏移、长度和哈希
 * @param  etag 输出：集合包响应 ETag，后续成员下载带 If-Range
 * @param  version 输出：manifest 里的 container_version
 * @return {bool} true=找到成员；false=请求失败、格式不对或没有该模型
 * @note   只请求头部 16KB，不下载整个集合包；必须返回 206，否则说明
 *         服务器不支持 Range，无法按成员切片下载。
 */
bool fetchContainerMember(const std::string &url,
                          const std::string &modelId,
                          ContainerMember_S *member,
                          std::string *etag,
                          std::string *version)
{
    ManifestHttp_S ctx;
    ctx.httpCode = 0;
    CURL *curl = curl_easy_init();
    if (curl == NULL)
    {
        return false;
    }
    char range[64];
    snprintf(range, sizeof(range), "0-%zu", kContainerProbeSize - 1);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_RANGE, range);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, manifestWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, manifestHeaderCallback);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 30L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 10L);
    const CURLcode result = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    if (result != CURLE_OK || ctx.httpCode != 206 || ctx.body.size() < 10)
    {
        dlog_warn("模型集合包 manifest 读取失败：curl=%d http=%ld size=%zu", (int) result, ctx.httpCode, ctx.body.size());
        return false;
    }
    const unsigned char *raw = reinterpret_cast<const unsigned char *>(ctx.body.data());
    if (memcmp(raw, kContainerMagic, 4) != 0 || readBe16(raw + 4) != 1)
    {
        dlog_warn("模型集合包格式不正确");
        return false;
    }
    const unsigned int manifestSize = readBe32(raw + 6);
    if (manifestSize == 0 || manifestSize > kContainerManifestMax)
    {
        dlog_warn("模型集合包 manifest 长度异常：%u", manifestSize);
        return false;
    }
    if (ctx.body.size() < 10 + manifestSize)
    {
        /* manifest 超过首次探测范围，按精确长度重新读取头部和 manifest */
        ManifestHttp_S more;
        more.httpCode = 0;
        CURL *curl2 = curl_easy_init();
        if (curl2 == NULL)
        {
            return false;
        }
        char manifestRange[64];
        snprintf(manifestRange, sizeof(manifestRange), "0-%u", 10 + manifestSize - 1);
        curl_easy_setopt(curl2, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl2, CURLOPT_RANGE, manifestRange);
        curl_easy_setopt(curl2, CURLOPT_WRITEFUNCTION, manifestWriteCallback);
        curl_easy_setopt(curl2, CURLOPT_WRITEDATA, &more);
        curl_easy_setopt(curl2, CURLOPT_HEADERFUNCTION, manifestHeaderCallback);
        curl_easy_setopt(curl2, CURLOPT_HEADERDATA, &more);
        curl_easy_setopt(curl2, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl2, CURLOPT_SSL_VERIFYHOST, 0L);
        curl_easy_setopt(curl2, CURLOPT_CONNECTTIMEOUT, 10L);
        curl_easy_setopt(curl2, CURLOPT_LOW_SPEED_LIMIT, 30L);
        curl_easy_setopt(curl2, CURLOPT_LOW_SPEED_TIME, 10L);
        const CURLcode moreResult = curl_easy_perform(curl2);
        curl_easy_cleanup(curl2);
        if (moreResult != CURLE_OK || more.httpCode != 206 ||
            more.body.size() < 10 + manifestSize)
        {
            dlog_warn("模型集合包 manifest 补读失败：curl=%d http=%ld size=%zu manifest=%u",
                      (int) moreResult, more.httpCode, more.body.size(), manifestSize);
            return false;
        }
        ctx.body.swap(more.body);
    }
    Json::Object *pRoot = Json::init(std::string(ctx.body.data() + 10, manifestSize));
    if (pRoot == NULL)
    {
        return false;
    }
    Json::get(pRoot, "container_version", *version);
    bool found = false;
    Json::Object *pModels = Json::get(pRoot, "models");
    const int count = Json::Array::size(pModels);
    for (int i = 0; i < count; ++i)
    {
        Json::Object *pItem = Json::Array::get(pModels, i);
        if (pItem == NULL)
        {
            continue;
        }
        std::string id;
        Json::get(pItem, "model_id", id);
        if (id != modelId)
        {
            continue;
        }
        long long offset = 0;
        long long cipherSize = 0;
        long long plainSize = 0;
        Json::get(pItem, "offset", offset);
        Json::get(pItem, "cipher_size", cipherSize);
        Json::get(pItem, "plain_size", plainSize);
        Json::get(pItem, "cipher_sha256", member->cipherSha256);
        Json::get(pItem, "plain_sha256", member->plainSha256);
        member->modelId = id;
        member->offset = (unsigned long long) offset;
        member->cipherSize = (unsigned long long) cipherSize;
        member->plainSize = (unsigned long long) plainSize;
        found = true;
        break;
    }
    Json::deinit(pRoot);
    if (!found)
    {
        dlog_warn("模型集合包里没有 %s", modelId.c_str());
        return false;
    }
    *etag = ctx.etag;
    return true;
}
}

void CModelDownloadExecutor::doResolve(const Command_S &command)
{
    /* 平台按创建时间倒序返回候选；逐个读 manifest，选第一个与固件清单兼容的 */
    const int kMaxCandidates = 8;
    ModelContainerInfo_S containers[kMaxCandidates];
    const int candidateCount = get_model_container_candidates(containers, kMaxCandidates);
    if (candidateCount > 0)
    {
        for (int i = 0; i < candidateCount; ++i)
        {
            if (containers[i].url[0] == '\0')
            {
                continue;
            }
            ContainerMember_S member;
            std::string etag;
            std::string manifestVersion;
            if (!fetchContainerMember(containers[i].url, command.modelId, &member, &etag, &manifestVersion))
            {
                continue;
            }
            /* 固件清单给了明文身份时，只接受大小和 SHA-256 都一致的成员；
               否则继续看下一个容器，避免选中不兼容的新版本 */
            if (!command.plainSha256.empty() &&
                (member.plainSize != command.plainSize || member.plainSha256 != command.plainSha256))
            {
                dlog_info("模型下载：跳过不兼容的集合包 %s（模型 %s 明文校验不一致）",
                          containers[i].file_name, command.modelId.c_str());
                continue;
            }
            Json::Object *pRoot = Json::init();
            Json::add(pRoot, "task_id", command.taskId);
            Json::add(pRoot, "model_id", command.modelId);
            Json::add(pRoot, "url", std::string(containers[i].url));
            Json::add(pRoot, "offset", (long long) member.offset);
            Json::add(pRoot, "cipher_size", (long long) member.cipherSize);
            Json::add(pRoot, "cipher_sha256", member.cipherSha256);
            Json::add(pRoot, "plain_size", (long long) member.plainSize);
            Json::add(pRoot, "plain_sha256", member.plainSha256);
            Json::add(pRoot, "etag", etag);
            Json::add(pRoot, "version",
                      manifestVersion.empty() ? std::string(containers[i].version) : manifestVersion);
            const std::string data = Json::to_string(pRoot);
            Json::deinit(pRoot);
            sendMessage(AC_MODEL_DOWNLOAD_META, data);
            return;
        }
        /* 有容器但都不兼容：不回退到单模型包，避免装错内容 */
        Json::Object *pRoot = Json::init();
        Json::add(pRoot, "task_id", command.taskId);
        Json::add(pRoot, "model_id", command.modelId);
        Json::add(pRoot, "error_code", ERR_MODEL_VERIFY);
        const std::string data = Json::to_string(pRoot);
        Json::deinit(pRoot);
        dlog_warn("模型下载：平台容器都不兼容 %s", command.modelId.c_str());
        sendMessage(AC_MODEL_DOWNLOAD_META, data);
        return;
    }

    /* 过渡兼容：平台上按 file_name 存放的单模型包 */
    ModelPackageInfo_S info;
    memset(&info, 0, sizeof(info));
    const int ret = get_model_package_info(command.modelId.c_str(), &info);

    Json::Object *pRoot = Json::init();
    Json::add(pRoot, "task_id", command.taskId);
    Json::add(pRoot, "model_id", command.modelId);
    Json::add(pRoot, "offset", (long long) 0);
    Json::add(pRoot, "cipher_size", (long long) info.size_bytes);
    Json::add(pRoot, "cipher_sha256", std::string(info.sha256));
    Json::add(pRoot, "url", std::string(info.url));
    Json::add(pRoot, "etag", std::string());
    Json::add(pRoot, "version", std::string(info.version));
    if (ret != 0 || info.url[0] == '\0')
    {
        Json::add(pRoot, "error_code", (ret != 0) ? ret : ERR);
        if (ret == ERR_PLATFORM_NO_PACKAGE)
        {
            dlog_warn("模型下载：平台上没有匹配的模型包 %s", command.modelId.c_str());
        }
        else
        {
            dlog_warn("模型下载：查询平台元数据失败 %s（%d）", command.modelId.c_str(), ret);
        }
    }
    const std::string data = Json::to_string(pRoot);
    Json::deinit(pRoot);
    sendMessage(AC_MODEL_DOWNLOAD_META, data);
}

void CModelDownloadExecutor::doStart(const Command_S &command, int retry)
{
    StartParams_S params = command.params;
    {
        std::lock_guard<std::mutex> lock(m_cancelMutex);
        if (m_cancelTask != params.taskId)
        {
            /* 残留的取消标记属于上一个任务，开工前清掉，避免误杀本次下载 */
            m_cancelTask.clear();
            m_cancelFlag.store(false);
        }
    }

    if (params.stagingPath.compare(0, strlen(kStagingPrefix), kStagingPrefix) != 0)
    {
        dlog_error("模型下载：暂存路径不合法");
        Json::Object *pRoot = Json::init();
        Json::add(pRoot, "task_id", params.taskId);
        Json::add(pRoot, "model_id", params.modelId);
        Json::add(pRoot, "status", "failed");
        Json::add(pRoot, "error_code", ERR_PARAM);
        const std::string data = Json::to_string(pRoot);
        Json::deinit(pRoot);
        sendMessage(AC_MODEL_DOWNLOAD_RESULT, data);
        return;
    }
    mkdir("/opt/cam/model", 0755);
    mkdir("/opt/cam/model/.staging", 0755);

    const std::string metaPath = sidecarPath(params.stagingPath);
    Sidecar_S sidecar;
    unsigned char savedHeader[AEMP_HEADER_MAX_SIZE] = { 0 };
    size_t savedHeaderLen = 0;
    bool resumeCandidate = loadSidecar(metaPath, &sidecar) &&
                           hexToBytes(sidecar.headerHex, savedHeader, sizeof(savedHeader), &savedHeaderLen);
    if (resumeCandidate)
    {
        struct stat st;
        if (stat(params.stagingPath.c_str(), &st) != 0 || (unsigned long long) st.st_size != sidecar.offset)
        {
            resumeCandidate = false;
        }
    }
    bool forceFull = !resumeCandidate;
    dlog_info("模型下载续传检查：候选=%d 偏移=%llu 包头=%zu ETag=%d",
              resumeCandidate ? 1 : 0,
              sidecar.offset,
              savedHeaderLen,
              sidecar.etag.empty() ? 0 : 1);
    bool delivered = false;

    for (int attempt = 0; attempt < 2 && !delivered; ++attempt)
    {
        const bool useResume = resumeCandidate && !forceFull;
        AlgoModel_NS::CAempDecryptor decryptor;
        if (decryptor.start(params.modelId.c_str(), params.plainSize) != 0)
        {
            break;
        }
        dlog_info("模型下载尝试：第%d次 续传=%d", retry + 1, useResume ? 1 : 0);

        DownloadCtx_S ctx;
        ctx.file = NULL;
        ctx.dec = &decryptor;
        ctx.params = params;
        ctx.rawHeaderHave = 0;
        ctx.headerReady = useResume;
        ctx.headerValid = useResume;
        ctx.resume = useResume;
        ctx.hashCipher = !useResume && !params.cipherSha256.empty();
        ctx.cipherReceived = 0;
        ctx.plainWritten = 0;
        ctx.restartFull = false;
        ctx.expectRange = params.cipherSize > 0;
        ctx.rangeViolation = false;
        ctx.httpCode = 0;
        ctx.error = 0;
        ctx.cancel = &m_cancelFlag;
        ctx.lastProgress = 0;

        unsigned long long cipherOffset = 0;
        if (useResume)
        {
            size_t outLen = 0;
            if (decryptor.feed(savedHeader, savedHeaderLen, ctx.outBuf, sizeof(ctx.outBuf), &outLen) != 0 || outLen != 0 ||
                decryptor.skipTo(sidecar.offset) != 0)
            {
                dlog_warn("模型下载续传初始化失败，改为整包下载");
                forceFull = true;
                continue;
            }
            memcpy(ctx.rawHeader, savedHeader, savedHeaderLen);
            ctx.rawHeaderHave = savedHeaderLen;
            ctx.plainWritten = sidecar.offset;
            ctx.cipherReceived = (unsigned long long) savedHeaderLen + sidecar.offset;
            ctx.etag = sidecar.etag;
            cipherOffset = sidecar.offset;
            if (!checkHeader(&ctx))
            {
                forceFull = true;
                unlinkIfExists(metaPath);
                continue;
            }
        }
        else
        {
            if (ctx.hashCipher)
            {
                sha256_init(&ctx.cipherCtx);
            }
        }

        ctx.file = fopen(params.stagingPath.c_str(), useResume ? "ab+" : "wb");
        if (ctx.file == NULL)
        {
            ctx.error = -1;
        }
        else
        {
            ctx.saveSidecar = [&]()
            {
                if (ctx.headerReady && !ctx.etag.empty())
                {
                    const size_t headerLen = decryptor.header().headerSize;
                    const unsigned long long offset = (ctx.cipherReceived > headerLen) ? ctx.cipherReceived - headerLen : 0;
                    if (offset > 0)
                    {
                        saveSidecar(metaPath, offset, ctx.etag, ctx.rawHeader, headerLen);
                    }
                }
            };
            ctx.reportProgress = [this, &params](unsigned long long written)
            {
                Json::Object *pRoot = Json::init();
                Json::add(pRoot, "task_id", params.taskId);
                Json::add(pRoot, "model_id", params.modelId);
                Json::add(pRoot, "downloaded_bytes", (long long) written);
                const std::string data = Json::to_string(pRoot);
                Json::deinit(pRoot);
                sendMessage(AC_MODEL_DOWNLOAD_PROGRESS, data);
            };

            CURL *curl = curl_easy_init();
            if (curl == NULL)
            {
                ctx.error = -1;
            }
            else
            {
                char range[64] = { 0 };
                struct curl_slist *headers = NULL;
                curl_easy_setopt(curl, CURLOPT_URL, params.url.c_str());
                curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
                curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
                curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 30L);
                curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 10L);
                curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
                curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, downloadProgressCallback);
                curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &ctx);
                curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, downloadWriteCallback);
                curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
                curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, downloadHeaderCallback);
                curl_easy_setopt(curl, CURLOPT_HEADERDATA, &ctx);
                curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
                curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
                const bool memberRange = params.cipherSize > 0;
                if (memberRange)
                {
                    /* Range 起点 = 成员偏移 + 包头 + 已落盘明文偏移，续传时跳过已解部分 */
                    const unsigned long long start = params.rangeOffset + (useResume ? (savedHeaderLen + cipherOffset) : 0);
                    const unsigned long long end = params.rangeOffset + params.cipherSize - 1;
                    snprintf(range, sizeof(range), "%llu-%llu", start, end);
                    curl_easy_setopt(curl, CURLOPT_RANGE, range);
                }
                else if (useResume)
                {
                    snprintf(range, sizeof(range), "%llu-", (unsigned long long) savedHeaderLen + cipherOffset);
                    curl_easy_setopt(curl, CURLOPT_RANGE, range);
                }
                if (memberRange || useResume)
                {
                    const std::string validator = useResume ? sidecar.etag : params.etag;
                    if (!validator.empty())
                    {
                        const std::string ifRange = "If-Range: " + validator;
                        headers = curl_slist_append(headers, ifRange.c_str());
                        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
                    }
                }
                const CURLcode result = curl_easy_perform(curl);
                dlog_info("模型下载请求结束：curl=%d err=%d http=%ld 续传=%d", (int) result, ctx.error, ctx.httpCode, useResume ? 1 : 0);
                if (headers != NULL)
                {
                    curl_slist_free_all(headers);
                }
                curl_easy_cleanup(curl);

                if (ctx.restartFull && useResume)
                {
                    /* ETag 变了或服务器忽略 Range：删掉 sidecar，下一轮从零重下 */
                    fclose(ctx.file);
                    ctx.file = NULL;
                    unlinkIfExists(metaPath);
                    forceFull = true;
                    continue;
                }
                if (result != CURLE_OK && ctx.error == 0)
                {
                    ctx.error = (result == CURLE_ABORTED_BY_CALLBACK) ? -2 : -1;
                }
            }
            if (ctx.file != NULL)
            {
                fflush(ctx.file);
                fsync(fileno(ctx.file));
                fclose(ctx.file);
                ctx.file = NULL;
            }
        }

        const bool cancelled = isCancelRequested(params.taskId) || ctx.error == -2;
        const size_t headerLen = ctx.headerReady ? decryptor.header().headerSize : 0;
        const unsigned long long offset = (ctx.cipherReceived > headerLen) ? ctx.cipherReceived - headerLen : 0;

        Json::Object *pRoot = Json::init();
        Json::add(pRoot, "task_id", params.taskId);
        Json::add(pRoot, "model_id", params.modelId);
        if (cancelled)
        {
            unlinkIfExists(params.stagingPath);
            unlinkIfExists(metaPath);
            Json::add(pRoot, "status", "cancelled");
            delivered = true;
        }
        else if (ctx.error != 0 || !ctx.headerReady || !ctx.headerValid || !decryptor.finished() || ctx.plainWritten != params.plainSize)
        {
            bool canResume = ctx.headerReady && ctx.headerValid && offset > 0 && !ctx.etag.empty();
            if (canResume)
            {
                saveSidecar(metaPath, offset, ctx.etag, ctx.rawHeader, headerLen);
            }
            else
            {
                unlinkIfExists(params.stagingPath);
                unlinkIfExists(metaPath);
            }
            /* 网络中断且断点可用时自动续传，最多 3 次；AEMP 校验错误不重试 */
            if (ctx.error == -1 && canResume && retry < 3 && !isCancelRequested(params.taskId))
            {
                Json::deinit(pRoot);
                sleep(2);
                doStart(command, retry + 1);
                return;
            }
            Json::add(pRoot, "status", "failed");
            Json::add(pRoot, "error_code", (ctx.error != 0) ? ctx.error : ERR_MODEL_VERIFY);
            Json::add(pRoot, "can_resume", canResume);
            delivered = true;
        }
        else
        {
            if (ctx.hashCipher)
            {
                unsigned char digest[32] = { 0 };
                sha256_final(&ctx.cipherCtx, digest);
                if (bytesToHex(digest, sizeof(digest)) != params.cipherSha256)
                {
                    unlinkIfExists(params.stagingPath);
                    unlinkIfExists(metaPath);
                    Json::add(pRoot, "status", "failed");
                    Json::add(pRoot, "error_code", ERR_MODEL_VERIFY);
                    Json::add(pRoot, "can_resume", false);
                    delivered = true;
                }
            }
            if (!delivered)
            {
                unlinkIfExists(metaPath);
                Json::add(pRoot, "status", "completed");
                Json::add(pRoot, "staging_path", params.stagingPath);
                Json::add(pRoot, "can_resume", false);
                delivered = true;
            }
        }
        const std::string data = Json::to_string(pRoot);
        Json::deinit(pRoot);
        sendMessage(AC_MODEL_DOWNLOAD_RESULT, data);
    }

    if (!delivered)
    {
        unlinkIfExists(params.stagingPath);
        unlinkIfExists(metaPath);
        Json::Object *pRoot = Json::init();
        Json::add(pRoot, "task_id", params.taskId);
        Json::add(pRoot, "model_id", params.modelId);
        Json::add(pRoot, "status", "failed");
        Json::add(pRoot, "error_code", ERR_MODEL_VERIFY);
        const std::string data = Json::to_string(pRoot);
        Json::deinit(pRoot);
        sendMessage(AC_MODEL_DOWNLOAD_RESULT, data);
    }

    {
        std::lock_guard<std::mutex> lock(m_cancelMutex);
        if (m_cancelTask == params.taskId)
        {
            m_cancelTask.clear();
            m_cancelFlag.store(false);
        }
    }
}
}
#endif /* CAP_ALGO_MODEL */
