/**
 * @FilePath     : aemp_format.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 算法模型加密包（.aemp）格式定义（C 侧唯一出处）
 *
 * 包头为明文，密文与明文等长，可从任意偏移开始解密。所有多字节字段按大端
 * 存放；设备是小端，读取必须逐字节拼接，不能 memcpy 到整数类型。
 */
#ifndef AEMP_FORMAT_H
#define AEMP_FORMAT_H

/* 版本与尺寸 */
#define AEMP_MAGIC "AEMP"
#define AEMP_MAGIC_SIZE 4
#define AEMP_FORMAT_VERSION 1
/* 固定部分长度：到 model_id_size 为止，不含 model_id 和 nonce */
#define AEMP_HEADER_FIXED_SIZE 54
#define AEMP_SHA256_SIZE 32
#define AEMP_NONCE_SIZE 16
#define AEMP_KEY_SIZE 32
/* model_id 最大字节数，不含结尾 '\0' */
#define AEMP_MODEL_ID_MAX 64
/* 包头最大长度：固定部分 + 最长 model_id + nonce，接收缓冲区按它分配 */
#define AEMP_HEADER_MAX_SIZE (AEMP_HEADER_FIXED_SIZE + AEMP_MODEL_ID_MAX + AEMP_NONCE_SIZE)

/* algorithm 字段取值 */
#define AEMP_ALG_AES_256_CTR 1
#define AEMP_ALG_SM4_CTR 2 /* 编号保留，首板不实现，收到即拒绝 */

/* 包头字段偏移 */
#define AEMP_OFF_MAGIC 0
#define AEMP_OFF_FORMAT_VERSION 4
#define AEMP_OFF_HEADER_SIZE 6
#define AEMP_OFF_KEY_VERSION 8
#define AEMP_OFF_ALGORITHM 10
#define AEMP_OFF_RESERVED 11
#define AEMP_OFF_PLAIN_SIZE 12
#define AEMP_OFF_PLAIN_SHA256 20
#define AEMP_OFF_MODEL_ID_SIZE 52
#define AEMP_OFF_MODEL_ID 54
/* 可变部分起点：nonce 紧跟在 model_id 之后，位置随 model_id 长度变化 */
#define AEMP_OFF_NONCE_AFTER_ID (AEMP_OFF_MODEL_ID)

/**
 * @brief   : 按大端读 16 位整数
 * @param    {const unsigned char *} p：指向包头里的字段，至少 2 字节
 * @return   {unsigned int} 读出的值
 * @note    : 逐字节拼接，不依赖主机字节序和对齐。
 */
static inline unsigned int aemp_read_u16(const unsigned char *p)
{
    return ((unsigned int)p[0] << 8) | (unsigned int)p[1];
}

/**
 * @brief   : 按大端读 64 位整数
 * @param    {const unsigned char *} p：指向包头里的字段，至少 8 字节
 * @return   {unsigned long long} 读出的值
 * @note    : 逐字节拼接，不依赖主机字节序和对齐。
 */
static inline unsigned long long aemp_read_u64(const unsigned char *p)
{
    return ((unsigned long long)p[0] << 56) | ((unsigned long long)p[1] << 48) |
           ((unsigned long long)p[2] << 40) | ((unsigned long long)p[3] << 32) |
           ((unsigned long long)p[4] << 24) | ((unsigned long long)p[5] << 16) |
           ((unsigned long long)p[6] << 8) | (unsigned long long)p[7];
}

#endif /* AEMP_FORMAT_H */
