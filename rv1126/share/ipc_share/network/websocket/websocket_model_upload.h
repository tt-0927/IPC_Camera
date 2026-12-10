/**
 * @FilePath     : websocket_model_upload.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 14:05:36
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:40:00
 * @Description  : 模型上传会话（两个 WebSocket 后端共用）：收到密文后边解边把
 *                 明文追加到暂存文件，收齐后通知业务层安装。业务层的校验和
 *                 安装通过 websocket_model_hooks 注册。
 */
#pragma once

#include <memory>
#include <string>

namespace AlgoModel_NS
{
class CAempDecryptor;
}

namespace Net
{
/**
 * @brief 一个 WebSocket 连接对应一个会话，负责解密和明文暂存。
 * @note  只在 websocket 回调线程调用，本类不加锁；
 *        密文只存在于内存分片和 m_decryptor 内部，不写磁盘；
 *        状态顺序固定为 begin -> feed 多次 -> finish，连接中断调 abort。
 */
class CModelUploadSession
{
public:
    /**
     * @brief 创建未开始的会话
     * @return {void}
     */
    CModelUploadSession();
    /**
     * @brief 释放会话；不删除暂存文件，清理由 abort 或业务层负责
     * @return {void}
     */
    ~CModelUploadSession();

    /**
     * @brief 核对上传凭证，确定暂存路径并初始化解密器
     * @param taskId 平台下发的任务号
     * @param token 上传凭证
     * @param size 密文总字节数
     * @param stagingPath 输出：业务层指定的明文暂存路径
     * @return {int} 0=成功，其他为业务层或解密器返回的错误码
     * @note   成功后会先删掉同路径的历史残留；失败时调用方不得继续 feed。
     */
    int begin(const std::string &taskId, const std::string &token, unsigned long long size,
              std::string *stagingPath);
    /**
     * @brief 喂入一段密文，解出的明文立即追加到暂存文件
     * @param data 密文分片
     * @param len 分片字节数
     * @return {int} 0=成功，-1=失败（已通知业务层并清理暂存）
     * @note   收到超过声明大小的数据、解密失败或写盘失败都会终止本次会话；
     *         解密缓冲固定 64KB，不随分片大小在栈上增长。
     */
    int feed(const char *data, size_t len);
    /**
     * @brief 判断是否已收齐并解到结尾
     * @return {bool} true=密文字节数到达声明值且解密器已结束
     */
    bool eof() const;
    /**
     * @brief 把暂存路径移交给业务层安装线程
     * @return {int} 0=成功，ERR_MODEL_VERIFY=未收齐或重复移交
     * @note   只发通知，不 rename 也不删除暂存；移交后本会话不再接受数据。
     */
    int finish();
    /**
     * @brief 连接中断或解码失败时终止会话
     * @param errorCode 上报给业务层的错误码
     * @param message 错误说明，允许为 NULL
     * @return {void}
     * @note   幂等：已移交或已失败时直接返回；执行时删除暂存并回调 failed。
     */
    void abort(int errorCode, const char *message);

    /**
     * @brief 是否已经把暂存路径交给业务层
     * @return {bool} true=已移交，暂存文件不再由本类删除
     */
    bool transferred() const;
    /**
     * @brief 取声明的密文总字节数
     * @return {unsigned long long} 单位字节；begin 前为 0
     */
    unsigned long long size() const;
    /**
     * @brief 取已写入暂存的明文字节数
     * @return {unsigned long long} 单位字节；也是上报给业务层的进度值
     */
    unsigned long long plainWritten() const;

private:
    /* 平台任务号；回调业务层时原样带回。 */
    std::string m_taskId;
    /* 明文暂存路径；路径由业务层指定，本类只追加和删除。 */
    std::string m_path;
    /* 声明的密文总字节数；feed 累计超过即判失败。 */
    unsigned long long m_size;
    /* 已收到的密文字节数；到达 m_size 才允许 finish。 */
    unsigned long long m_received;
    /* 业务层声明的明文总字节数，用于校验 AEMP 包头。 */
    unsigned long long m_plainSize;
    /* 已写入暂存的明文字节数。 */
    unsigned long long m_plainWritten;
    /* 解密器；begin 成功后才创建，生命周期跟随会话。 */
    std::shared_ptr<AlgoModel_NS::CAempDecryptor> m_decryptor;
    /* begin 成功后为 true；未开始时 feed/finish/abort 直接返回。 */
    bool m_begun;
    /* 已移交暂存；置位后不再接受数据，也不删除暂存。 */
    bool m_transferred;
    /* 已因错误终止；防止 abort 重复回调业务层。 */
    bool m_failed;
};
}
