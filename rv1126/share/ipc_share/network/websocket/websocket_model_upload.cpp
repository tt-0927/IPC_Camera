/**
 * @FilePath     : websocket_model_upload.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 14:05:36
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:40:00
 * @Description  : 模型上传会话实现：调用业务层核对凭证，喂密文给解密器，
 *                 把明文追加到暂存文件，并在失败时清理暂存。
 */

#include "websocket_model_upload.h"

#if CAP_ALGO_MODEL

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "aemp_decryptor.h"
#include "IpcRet.h"
#include "websocket_model_hooks.h"

namespace
{
/* 单次解密输出的上限；固定大小避免按分片长度在栈上分配。 */
const size_t kPlainBufferSize = 64 * 1024;
}

namespace Net
{
CModelUploadSession::CModelUploadSession()
    : m_size(0), m_received(0), m_plainSize(0), m_plainWritten(0), m_begun(false),
      m_transferred(false), m_failed(false)
{
}

CModelUploadSession::~CModelUploadSession()
{
}

bool CModelUploadSession::transferred() const
{
    return m_transferred;
}

unsigned long long CModelUploadSession::size() const
{
    return m_size;
}

unsigned long long CModelUploadSession::plainWritten() const
{
    return m_plainWritten;
}

int CModelUploadSession::begin(const std::string &taskId, const std::string &token,
                               unsigned long long size, std::string *stagingPath)
{
    const ModelUploadHooks_S *hooks = model_upload_hooks();
    if (hooks == NULL || !hooks->begin || stagingPath == NULL || taskId.empty() || token.empty())
    {
        return ERR_MODEL_TASK_NOT_FOUND;
    }
    std::string modelId;
    const int ret = hooks->begin(taskId, token, size, stagingPath, &modelId, &m_plainSize);
    if (ret != 0)
    {
        return ret;
    }
    m_taskId = taskId;
    m_path = *stagingPath;
    m_size = size;
    m_received = 0;
    m_plainWritten = 0;
    m_begun = true;
    /* 暂存目录是本次上传专用的固定路径，首片到达前清掉历史残留 */
    unlink(m_path.c_str());
    m_decryptor.reset(new AlgoModel_NS::CAempDecryptor());
    if (m_decryptor->start(modelId.c_str(), m_plainSize) != 0)
    {
        m_begun = false;
        return ERR_MODEL_VERIFY;
    }
    return 0;
}

int CModelUploadSession::feed(const char *data, size_t len)
{
    if (!m_begun || m_transferred || m_failed || data == NULL)
    {
        return -1;
    }
    if (m_received + len > m_size)
    {
        abort(ERR_MODEL_FORMAT, "收到的数据超过声明大小");
        return -1;
    }
    uint8_t plain[kPlainBufferSize];
    size_t pos = 0;
    FILE *file = fopen(m_path.c_str(), "ab");
    if (file == NULL)
    {
        abort(ERR_MODEL_IO, "暂存文件打开失败");
        return -1;
    }
    /* 一次 feed 可能带多个分片，按 64KB 切给解密器：输出缓冲固定，避免栈溢出 */
    while (pos < len)
    {
        const size_t take = (len - pos > kPlainBufferSize) ? kPlainBufferSize : (len - pos);
        size_t produced = 0;
        const int ret = m_decryptor->feed(reinterpret_cast<const unsigned char *>(data) + pos, take,
                                          plain, sizeof(plain), &produced);
        if (produced > 0 && fwrite(plain, 1, produced, file) != produced)
        {
            fclose(file);
            abort(ERR_MODEL_IO, "暂存文件写入失败");
            return -1;
        }
        m_plainWritten += produced;
        pos += take;
        if (ret != 0)
        {
            fclose(file);
            abort(ERR_MODEL_FORMAT, "模型包头或密文校验失败");
            return -1;
        }
    }
    fclose(file);
    m_received += len;
    const ModelUploadHooks_S *hooks = model_upload_hooks();
    if (hooks != NULL && hooks->progress)
    {
        hooks->progress(m_taskId, m_plainWritten);
    }
    return 0;
}

bool CModelUploadSession::eof() const
{
    return m_begun && m_decryptor && m_decryptor->finished() && m_received == m_size;
}

int CModelUploadSession::finish()
{
    if (!eof() || m_transferred)
    {
        return ERR_MODEL_VERIFY;
    }
    m_transferred = true;
    const ModelUploadHooks_S *hooks = model_upload_hooks();
    if (hooks != NULL && hooks->finished)
    {
        hooks->finished(m_taskId);
    }
    return 0;
}

void CModelUploadSession::abort(int errorCode, const char *message)
{
    if (m_failed || m_transferred || !m_begun)
    {
        return;
    }
    m_failed = true;
    unlink(m_path.c_str());
    const ModelUploadHooks_S *hooks = model_upload_hooks();
    if (hooks != NULL && hooks->failed)
    {
        hooks->failed(m_taskId, errorCode, message != NULL ? message : "");
    }
}
}
#endif /* CAP_ALGO_MODEL */
