/**
 * @FilePath     : aemp_decryptor.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型包流式解密器
 */

#include "aemp_decryptor.h"

#if CAP_ALGO_MODEL

#include <string.h>

#include "aemp_format.h"

namespace AlgoModel_NS
{
CAempDecryptor::CAempDecryptor()
    : m_state(kStateHeader), m_error(AEMP_OK), m_headerHave(0), m_headerNeed(0), m_plainWritten(0), m_expectedPlainSize(0),
      m_checkModelId(false)
{
    memset(m_header, 0, sizeof(m_header));
    memset(&m_info, 0, sizeof(m_info));
    memset(m_expectedModelId, 0, sizeof(m_expectedModelId));
}

CAempDecryptor::~CAempDecryptor()
{
}

void CAempDecryptor::reset()
{
    m_state = kStateHeader;
    m_error = AEMP_OK;
    m_headerHave = 0;
    m_headerNeed = 0;
    m_plainWritten = 0;
    m_expectedPlainSize = 0;
    m_checkModelId = false;
    memset(m_header, 0, sizeof(m_header));
    memset(&m_info, 0, sizeof(m_info));
    memset(m_expectedModelId, 0, sizeof(m_expectedModelId));
    m_crypt.reset();
}

int CAempDecryptor::start(const char *expectedModelId, unsigned long long expectedPlainSize)
{
    reset();
    m_expectedPlainSize = expectedPlainSize;
    if (expectedModelId != NULL)
    {
        const size_t n = strlen(expectedModelId);
        if (n == 0 || n > AEMP_MODEL_ID_MAX)
        {
            return AEMP_ERR_PARAM;
        }
        memcpy(m_expectedModelId, expectedModelId, n);
        m_checkModelId = true;
    }
    return AEMP_OK;
}

bool CAempDecryptor::headerReady() const
{
    return m_state == kStateData || m_state == kStateDone;
}

int CAempDecryptor::skipTo(unsigned long long plainOffset)
{
    if (m_state != kStateData || m_plainWritten != 0 || plainOffset > m_info.plainSize)
    {
        return AEMP_ERR_STATE;
    }
    const int ret = m_crypt.seek(plainOffset);
    if (ret != AEMP_OK)
    {
        return ret;
    }
    m_plainWritten = plainOffset;
    if (m_plainWritten == m_info.plainSize)
    {
        m_state = kStateDone;
    }
    return AEMP_OK;
}

bool CAempDecryptor::finished() const
{
    return m_state == kStateDone;
}

bool CAempDecryptor::failed() const
{
    return m_state == kStateFailed;
}

unsigned long long CAempDecryptor::plainWritten() const
{
    return m_plainWritten;
}

const AempHeaderInfo_S &CAempDecryptor::header() const
{
    return m_info;
}

int CAempDecryptor::parseFixedHeader()
{
    const unsigned char *p = m_header;
    if (memcmp(p + AEMP_OFF_MAGIC, AEMP_MAGIC, AEMP_MAGIC_SIZE) != 0)
    {
        return AEMP_ERR_MAGIC;
    }
    m_info.formatVersion = aemp_read_u16(p + AEMP_OFF_FORMAT_VERSION);
    if (m_info.formatVersion != AEMP_FORMAT_VERSION)
    {
        return AEMP_ERR_FORMAT_VERSION;
    }
    m_info.headerSize = aemp_read_u16(p + AEMP_OFF_HEADER_SIZE);
    m_info.keyVersion = aemp_read_u16(p + AEMP_OFF_KEY_VERSION);
    m_info.algorithm = p[AEMP_OFF_ALGORITHM];
    m_info.plainSize = aemp_read_u64(p + AEMP_OFF_PLAIN_SIZE);
    memcpy(m_info.plainSha256, p + AEMP_OFF_PLAIN_SHA256, AEMP_SHA256_SIZE);
    const unsigned int modelIdSize = aemp_read_u16(p + AEMP_OFF_MODEL_ID_SIZE);
    if (modelIdSize == 0 || modelIdSize > AEMP_MODEL_ID_MAX)
    {
        return AEMP_ERR_HEADER;
    }
    /* 包头长度必须等于固定部分 + model_id + nonce，否则后面按长度切分会错位 */
    const unsigned int expectSize = (unsigned int) (AEMP_HEADER_FIXED_SIZE + modelIdSize + AEMP_NONCE_SIZE);
    if (m_info.headerSize != expectSize)
    {
        return AEMP_ERR_HEADER;
    }
    m_headerNeed = m_info.headerSize;
    return AEMP_OK;
}

int CAempDecryptor::parseFullHeader()
{
    const unsigned int modelIdSize = (unsigned int) (m_info.headerSize - AEMP_HEADER_FIXED_SIZE - AEMP_NONCE_SIZE);
    memcpy(m_info.modelId, m_header + AEMP_OFF_MODEL_ID, modelIdSize);
    m_info.modelId[modelIdSize] = '\0';
    memcpy(m_info.nonce, m_header + AEMP_OFF_MODEL_ID + modelIdSize, AEMP_NONCE_SIZE);

    if (m_checkModelId && strcmp(m_info.modelId, m_expectedModelId) != 0)
    {
        return AEMP_ERR_MODEL_ID;
    }
    if (m_info.plainSize != m_expectedPlainSize)
    {
        return AEMP_ERR_PLAIN_SIZE;
    }
    /* 所有包头字段核对通过才初始化解密器：失败时一个明文字节都不会产出 */
    return m_crypt.init(m_info.keyVersion, m_info.algorithm, m_info.nonce);
}

int CAempDecryptor::feed(const unsigned char *data, size_t len, unsigned char *out, size_t outCap, size_t *outLen)
{
    if (outLen == NULL)
    {
        return AEMP_ERR_PARAM;
    }
    *outLen = 0;
    if (m_state == kStateFailed)
    {
        return m_error;
    }
    if (m_state == kStateDone && len > 0)
    {
        /* 收齐之后又收到数据，属于坏包 */
        m_state = kStateFailed;
        m_error = AEMP_ERR_OVERRUN;
        return m_error;
    }
    if (data == NULL && len > 0)
    {
        return AEMP_ERR_PARAM;
    }

    size_t pos = 0;
    size_t produced = 0;

    if (m_state == kStateHeader)
    {
        /* 一段数据可能同时包含包头和密文：这里只吃到包头结束，剩余字节留给下面的解密分支 */
        while (pos < len && m_state == kStateHeader)
        {
            const size_t target = (m_headerNeed == 0) ? AEMP_HEADER_FIXED_SIZE : m_headerNeed;
            size_t take = target - m_headerHave;
            if (take > len - pos)
            {
                take = len - pos;
            }
            memcpy(m_header + m_headerHave, data + pos, take);
            m_headerHave += take;
            pos += take;
            if (m_headerHave == AEMP_HEADER_FIXED_SIZE && m_headerNeed == 0)
            {
                const int ret = parseFixedHeader();
                if (ret != AEMP_OK)
                {
                    m_state = kStateFailed;
                    m_error = ret;
                    return ret;
                }
            }
            if (m_headerNeed != 0 && m_headerHave == m_headerNeed)
            {
                const int ret = parseFullHeader();
                if (ret != AEMP_OK)
                {
                    m_state = kStateFailed;
                    m_error = ret;
                    return ret;
                }
                m_state = (m_info.plainSize == 0) ? kStateDone : kStateData;
            }
        }
    }

    if (m_state == kStateData && pos < len)
    {
        const unsigned long long remaining = m_info.plainSize - m_plainWritten;
        size_t chunk = len - pos;
        const bool overrun = (unsigned long long) chunk > remaining;
        if (overrun)
        {
            chunk = (size_t) remaining;
        }
        if (chunk > outCap - produced)
        {
            m_state = kStateFailed;
            m_error = AEMP_ERR_PARAM;
            return m_error;
        }
        size_t decrypted = 0;
        const int ret = m_crypt.decrypt(data + pos, chunk, out + produced, outCap - produced, &decrypted);
        if (ret != AEMP_OK)
        {
            m_state = kStateFailed;
            m_error = ret;
            return ret;
        }
        produced += decrypted;
        m_plainWritten += decrypted;
        pos += chunk;
        if (overrun)
        {
            /* 密文比 plain_size 对应的长度多：报错，但已产出的明文停在 plain_size */
            m_state = kStateFailed;
            m_error = AEMP_ERR_OVERRUN;
            *outLen = produced;
            return m_error;
        }
        if (m_plainWritten == m_info.plainSize)
        {
            m_state = kStateDone;
        }
    }

    *outLen = produced;
    return AEMP_OK;
}
}
#endif /* CAP_ALGO_MODEL */
