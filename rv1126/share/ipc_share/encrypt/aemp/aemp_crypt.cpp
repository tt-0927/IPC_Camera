/**
 * @FilePath     : aemp_crypt.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型包流式解密（OpenSSL EVP，AES-256-CTR）
 */

#include "aemp_crypt.h"

#if CAP_ALGO_MODEL

#include <openssl/evp.h>
#include <string.h>

#include "aemp_format.h"
#include "aemp_keys.generated.h"

namespace
{
int hexValue(char c)
{
    if (c >= '0' && c <= '9')
    {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f')
    {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F')
    {
        return c - 'A' + 10;
    }
    return -1;
}

bool hexToKey(const char *hex, unsigned char key[AEMP_KEY_SIZE])
{
    if (hex == NULL || strlen(hex) != AEMP_KEY_SIZE * 2)
    {
        return false;
    }
    for (int i = 0; i < AEMP_KEY_SIZE; ++i)
    {
        const int hi = hexValue(hex[i * 2]);
        const int lo = hexValue(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0)
        {
            return false;
        }
        key[i] = (unsigned char) ((hi << 4) | lo);
    }
    return true;
}

/* 设备同时支持当前版和上一版密钥，过渡期不断档 */
bool keyForVersion(unsigned int version, unsigned char key[AEMP_KEY_SIZE])
{
    if (version == (unsigned int) AEMP_KEY_VERSION)
    {
        return hexToKey(AEMP_KEY_HEX, key);
    }
    if (AEMP_PREV_KEY_VERSION != 0 && version == (unsigned int) AEMP_PREV_KEY_VERSION)
    {
        return hexToKey(AEMP_PREV_KEY_HEX, key);
    }
    return false;
}
}

namespace AlgoModel_NS
{
CAempCrypt::CAempCrypt() : m_pCtx(NULL), m_keyVersion(0)
{
    memset(m_nonce, 0, sizeof(m_nonce));
    memset(m_key, 0, sizeof(m_key));
}

CAempCrypt::~CAempCrypt()
{
    reset();
}

void CAempCrypt::reset()
{
    if (m_pCtx != NULL)
    {
        EVP_CIPHER_CTX_free((EVP_CIPHER_CTX *) m_pCtx);
        m_pCtx = NULL;
    }
    /* 密钥是敏感材料，复位和析构都清零，避免长期留在内存里 */
    memset(m_key, 0, sizeof(m_key));
    m_keyVersion = 0;
}

bool CAempCrypt::inited() const
{
    return m_pCtx != NULL;
}

int CAempCrypt::init(unsigned int keyVersion, unsigned int algorithm, const unsigned char *nonce)
{
    if (nonce == NULL)
    {
        return AEMP_ERR_PARAM;
    }
    if (algorithm != AEMP_ALG_AES_256_CTR)
    {
        return AEMP_ERR_ALGORITHM;
    }
    if (!keyForVersion(keyVersion, m_key))
    {
        return AEMP_ERR_KEY_VERSION;
    }
    m_keyVersion = keyVersion;
    memcpy(m_nonce, nonce, sizeof(m_nonce));
    return reinit(0);
}

int CAempCrypt::seek(unsigned long long cipherOffset)
{
    if (m_pCtx == NULL)
    {
        return AEMP_ERR_STATE;
    }
    return reinit(cipherOffset);
}

/*
 * 计数器 = nonce 前 12 字节 +（后 4 字节按大端读出的数 + 块号）的 4 字节大端。
 * 只对低 4 字节做加法：逐字节加 128 位整数很容易写出移位超过类型位宽的 UB。
 */
int CAempCrypt::reinit(unsigned long long cipherOffset)
{
    if (m_pCtx == NULL)
    {
        m_pCtx = EVP_CIPHER_CTX_new();
        if (m_pCtx == NULL)
        {
            return AEMP_ERR_PARAM;
        }
    }
    const unsigned long long block = cipherOffset / AEMP_NONCE_SIZE;
    const size_t skip = (size_t) (cipherOffset % AEMP_NONCE_SIZE);
    unsigned int counter = ((unsigned int) m_nonce[12] << 24) | ((unsigned int) m_nonce[13] << 16) | ((unsigned int) m_nonce[14] << 8) |
                           (unsigned int) m_nonce[15];
    const unsigned long long sum = (unsigned long long) counter + block;
    if (sum > 0xFFFFFFFFULL)
    {
        return AEMP_ERR_OVERRUN;
    }
    unsigned char iv[AEMP_NONCE_SIZE];
    memcpy(iv, m_nonce, sizeof(iv));
    iv[12] = (unsigned char) ((sum >> 24) & 0xFF);
    iv[13] = (unsigned char) ((sum >> 16) & 0xFF);
    iv[14] = (unsigned char) ((sum >> 8) & 0xFF);
    iv[15] = (unsigned char) (sum & 0xFF);

    if (EVP_DecryptInit_ex((EVP_CIPHER_CTX *) m_pCtx, EVP_aes_256_ctr(), NULL, m_key, iv) != 1)
    {
        return AEMP_ERR_PARAM;
    }
    if (skip > 0)
    {
        /* 计数器只能按 16 字节块推进，非对齐续解先从块边界解、丢掉开头 skip 字节 */
        unsigned char zero[AEMP_NONCE_SIZE] = { 0 };
        unsigned char discard[AEMP_NONCE_SIZE];
        int outLen = 0;
        if (EVP_DecryptUpdate((EVP_CIPHER_CTX *) m_pCtx, discard, &outLen, zero, (int) skip) != 1)
        {
            return AEMP_ERR_PARAM;
        }
    }
    return AEMP_OK;
}

int CAempCrypt::decrypt(const unsigned char *in, size_t inLen, unsigned char *out, size_t outCap, size_t *outLen)
{
    if (outLen == NULL)
    {
        return AEMP_ERR_PARAM;
    }
    *outLen = 0;
    if (m_pCtx == NULL)
    {
        return AEMP_ERR_STATE;
    }
    if (inLen > 0 && (in == NULL || out == NULL || outCap < inLen))
    {
        return AEMP_ERR_PARAM;
    }
    if (inLen == 0)
    {
        return AEMP_OK;
    }
    int produced = 0;
    if (EVP_DecryptUpdate((EVP_CIPHER_CTX *) m_pCtx, out, &produced, in, (int) inLen) != 1)
    {
        return AEMP_ERR_PARAM;
    }
    *outLen = (size_t) produced;
    return AEMP_OK;
}
}
#else
/* 没编入 CAP_ALGO_MODEL 的型号保留同名符号，统一返回状态错误，调用方不用加宏判断 */
namespace AlgoModel_NS
{
CAempCrypt::CAempCrypt() : m_pCtx(NULL), m_keyVersion(0)
{
}
CAempCrypt::~CAempCrypt()
{
}
void CAempCrypt::reset()
{
}
bool CAempCrypt::inited() const
{
    return false;
}
int CAempCrypt::init(unsigned int, unsigned int, const unsigned char *)
{
    return AEMP_ERR_STATE;
}
int CAempCrypt::seek(unsigned long long)
{
    return AEMP_ERR_STATE;
}
int CAempCrypt::decrypt(const unsigned char *, size_t, unsigned char *, size_t, size_t *)
{
    return AEMP_ERR_STATE;
}
int CAempCrypt::reinit(unsigned long long)
{
    return AEMP_ERR_STATE;
}
}
#endif /* CAP_ALGO_MODEL */
