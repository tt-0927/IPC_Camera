/**
 * @FilePath     : aemp_crypt.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型包流式解密（OpenSSL EVP，AES-256-CTR）
 *
 * 只负责“给定密钥版本、nonce 和密文偏移，把密文解成明文”。包头解析在
 * aemp_decryptor 里。输入输出都用调用方缓冲区，内部分配与模型大小无关。
 */
#pragma once

#include <stddef.h>

namespace AlgoModel_NS
{
/* 解密链路的错误码。设备对外统一映射成 ERR_MODEL_*，测试按这些值区分原因 */
enum AempError_E
{
    AEMP_OK = 0,                     /* 成功 */
    AEMP_ERR_MAGIC = -1001,          /* magic 不是 AEMP */
    AEMP_ERR_FORMAT_VERSION = -1002, /* 不认识的包格式版本 */
    AEMP_ERR_KEY_VERSION = -1003,    /* 不认识的密钥版本 */
    AEMP_ERR_ALGORITHM = -1004,      /* 不支持的加密算法 */
    AEMP_ERR_MODEL_ID = -1005,       /* model_id 与期望不一致 */
    AEMP_ERR_PLAIN_SIZE = -1006,     /* plain_size 与期望不一致 */
    AEMP_ERR_HEADER = -1007,         /* 包头字段自相矛盾或截断 */
    AEMP_ERR_OVERRUN = -1008,        /* 密文超过 plain_size 对应的长度 */
    AEMP_ERR_STATE = -1009,          /* 状态机顺序错误 */
    AEMP_ERR_PARAM = -1010,          /* 调用参数错误（缓冲区太小等） */
};

/**
 * @brief 一个模型包对应的流式解密上下文。
 *
 * 实例不共享、不加锁，一个解密流用一个实例；init() 成功后才能 decrypt()。
 * 密钥只保存在实例里，reset() 和析构会清零。
 */
class CAempCrypt
{
public:
    /**
     * @brief   : 构造空上下文
     * @return   {void}
     * @note    : 此时 inited() 为 false，不能直接 decrypt()。
     */
    CAempCrypt();

    /**
     * @brief   : 释放 OpenSSL 上下文并清零密钥
     * @return   {void}
     */
    ~CAempCrypt();
    CAempCrypt(const CAempCrypt &) = delete;
    CAempCrypt &operator=(const CAempCrypt &) = delete;

    /**
     * @brief   : 按包头字段选择密钥并初始化解密器
     * @param    {unsigned int} keyVersion：包头里的密钥版本
     * @param    {unsigned int} algorithm：包头里的算法编号
     * @param    {const unsigned char *} nonce：包头里的 16 字节 nonce
     * @return   {int} AEMP_OK：成功；AEMP_ERR_PARAM/ALGORITHM/KEY_VERSION：参数或字段不受支持
     * @note    : 只接受固件编译进去的当前版和上一版密钥；nonce 内容被复制，调用方缓冲区可以复用。
     */
    int init(unsigned int keyVersion, unsigned int algorithm, const unsigned char *nonce);

    /**
     * @brief   : 把解密位置跳到密文偏移
     * @param    {unsigned long long} cipherOffset：从密文开头算起的字节偏移，不含包头
     * @return   {int} AEMP_OK：成功；AEMP_ERR_STATE：还没 init；AEMP_ERR_OVERRUN：块号超出 32 位计数器
     * @note    : 只能用于从某个位置续解；调用后之前的流位置失效。
     */
    int seek(unsigned long long cipherOffset);

    /**
     * @brief   : 解密一段密文
     * @param    {const unsigned char *} in：密文缓冲区
     * @param    {size_t} inLen：密文字节数，可为 0
     * @param    {unsigned char *} out：明文输出缓冲区，不能与 in 重叠
     * @param    {size_t} outCap：out 的容量，必须不小于 inLen
     * @param    {size_t *} outLen：输出参数，返回本次写出的明文字节数
     * @return   {int} AEMP_OK：成功；AEMP_ERR_PARAM：缓冲区不足或指针为空；AEMP_ERR_STATE：还没 init
     * @note    : CTR 模式密文与明文等长，不会额外分配内存；outLen 每次调用先清零。
     */
    int decrypt(const unsigned char *in, size_t inLen, unsigned char *out, size_t outCap, size_t *outLen);

    /**
     * @brief   : 释放 OpenSSL 上下文并清零密钥
     * @return   {void}
     * @note    : 复位后要重新 init() 才能继续解密。
     */
    void reset();

    /**
     * @brief   : 查询是否已完成 init
     * @return   {bool} true：可以 decrypt()
     */
    bool inited() const;

private:
    int reinit(unsigned long long cipherOffset);

    void *m_pCtx; /* EVP_CIPHER_CTX*，头文件不暴露 OpenSSL */
    /* 包头里的 16 字节 nonce，init() 时复制 */
    unsigned char m_nonce[16];
    /* 当前密钥明文，reset() 和析构时清零 */
    unsigned char m_key[32];
    /* 当前密钥版本，仅用于排查 */
    unsigned int m_keyVersion;
};
}
