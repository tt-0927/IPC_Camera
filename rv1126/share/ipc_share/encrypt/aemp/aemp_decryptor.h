/**
 * @FilePath     : aemp_decryptor.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 模型包流式解密器：解析并核对明文包头，再边收边解
 *
 * 调用方提供输出缓冲区；任何包头不符都在写出第一个明文字节之前返回错误。
 * 包头里的 plain_sha256 只用于整包自检，信任基准是固件 manifest（见设计 8.3）。
 */
#pragma once

#include <stddef.h>

#include "aemp_crypt.h"
#include "aemp_format.h"

namespace AlgoModel_NS
{
struct AempHeaderInfo_S
{
    /* 包格式版本，不认识的版本在解析时直接拒绝 */
    unsigned int formatVersion;
    /* 整个包头字节数（含固定部分、model_id 和 nonce） */
    unsigned int headerSize;
    /* 打包使用的密钥版本，决定选哪把内置密钥 */
    unsigned int keyVersion;
    /* 加密算法编号，当前只支持 AES-256-CTR */
    unsigned int algorithm;
    /* 明文总字节数，必须与 manifest 一致 */
    unsigned long long plainSize;
    /* 打包工具算出的明文 SHA-256，只用于整包自检 */
    unsigned char plainSha256[32];
    /* 模型文件名，最多 AEMP_MODEL_ID_MAX 字节，以 '\0' 结尾 */
    char modelId[65];
    /* CTR 的 16 字节计数器：前 12 字节固定，后 4 字节按大端作为计数器初值 */
    unsigned char nonce[16];
};

/**
 * @brief 一个模型包对应的解密状态机。
 *
 * 先喂包头并核对，再喂密文；状态从“收包头”到“收数据”再到“收齐”。实例不共享、
 * 不加锁，一个上传连接用一个实例。
 */
class CAempDecryptor
{
public:
    /**
     * @brief   : 构造空状态机
     * @return   {void}
     * @note    : 构造后处于 kStateHeader，必须先 start() 再 feed()。
     */
    CAempDecryptor();

    /**
     * @brief   : 释放内部解密上下文
     * @return   {void}
     */
    ~CAempDecryptor();

    /**
     * @brief   : 开始一个新包，记录 manifest 期望值
     * @param    {const char *} expectedModelId：固件清单里的模型名；传 NULL 表示不核对
     * @param    {unsigned long long} expectedPlainSize：固件清单里的明文字节数
     * @return   {int} AEMP_OK：可以开始 feed；AEMP_ERR_PARAM：模型名为空或超长
     * @note    : 会先 reset()，之前喂过的数据全部丢弃。
     */
    int start(const char *expectedModelId, unsigned long long expectedPlainSize);

    /**
     * @brief   : 断点续传：把头已收完、还没产出明文的位置跳到 plainOffset
     * @param    {unsigned long long} plainOffset：已下载的明文字节数
     * @return   {int} AEMP_OK：已跳转；AEMP_ERR_STATE：包头未完成、已有明文产出或超出 plainSize；其他：解密器重置失败
     * @note    : 密文从相同偏移接上，因此密文不落盘也能续传；跳完后再 feed 剩余密文。
     */
    int skipTo(unsigned long long plainOffset);

    /**
     * @brief   : 喂入数据，包头完成后边收边解
     * @param    {const unsigned char *} data：本次收到的字节，先包头后密文
     * @param    {size_t} len：本次字节数
     * @param    {unsigned char *} out：调用方提供的明文缓冲区
     * @param    {size_t} outCap：out 容量，必须不小于本段可能产出的明文长度
     * @param    {size_t *} outLen：输出参数，返回本次产出的明文字节数
     * @return   {int} AEMP_OK：本段处理完成；负值：包头不符、缓冲区不足或密文超长，状态转为失败
     * @note    : 包头核对失败时 outLen 为 0，调用方不需要清理输出。失败后再次 feed 返回同一个错误码。
     */
    int feed(const unsigned char *data, size_t len, unsigned char *out, size_t outCap, size_t *outLen);

    /**
     * @brief   : 包头是否已经解析完成
     * @return   {bool} true：已进入收数据或收齐状态
     */
    bool headerReady() const;

    /**
     * @brief   : 明文是否已经收齐
     * @return   {bool} true：已产出 plainSize 字节
     */
    bool finished() const;

    /**
     * @brief   : 是否已经进入失败状态
     * @return   {bool} true：后续 feed 只会返回同一个错误码
     */
    bool failed() const;

    /**
     * @brief   : 查询已产出的明文字节数
     * @return   {unsigned long long} 累计明文长度，用于进度和续传
     */
    unsigned long long plainWritten() const;

    /**
     * @brief   : 读取解析出的包头字段
     * @return   {const AempHeaderInfo_S &} 包头内容；只有 headerReady() 为 true 后才有意义
     */
    const AempHeaderInfo_S &header() const;

    /**
     * @brief   : 回到收包头状态，准备处理下一个包
     * @return   {void}
     * @note    : 同时清空期望值和解密上下文。
     */
    void reset();

private:
    enum State_E
    {
        kStateHeader = 0, /* 正在收包头 */
        kStateData,       /* 包头已核对，正在解密密文 */
        kStateDone,       /* 已产出 plainSize 字节 */
        kStateFailed,     /* 出错，m_error 保存错误码 */
    };

    int parseFixedHeader();
    int parseFullHeader();

    State_E m_state;
    /* 进入失败状态时保存的错误码 */
    int m_error;
    /* 包头缓冲区，最大 AEMP_HEADER_MAX_SIZE；跨多次 feed 拼接 */
    unsigned char m_header[AEMP_HEADER_MAX_SIZE];
    /* m_header 里已收到的字节数 */
    size_t m_headerHave;
    size_t m_headerNeed; /* 0 表示还没读到固定部分 */
    /* 已产出的明文字节数，用于判断收齐和续传位置 */
    unsigned long long m_plainWritten;
    /* 固件清单给的明文字节数，包头里的值必须一致 */
    unsigned long long m_expectedPlainSize;
    /* 固件清单给的模型名，m_checkModelId 为 false 时不用 */
    char m_expectedModelId[65];
    /* 是否核对包头里的 model_id */
    bool m_checkModelId;
    /* 解析出的包头字段，headerReady() 后有效 */
    AempHeaderInfo_S m_info;
    /* 实际的 AES-CTR 解密上下文，包头核对通过后才 init */
    CAempCrypt m_crypt;
};
}
