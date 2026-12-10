/***
 * @FilePath     : ProductionUploader.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-07-08 11:25:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-24 17:30:00
 * @Description  : 产测结果上传（由运维进程执行）
 */

#pragma once

#include <string>

class ProductionUploader
{
public:
    /**
     * @brief  上传产测结果到运维平台
     * @param  strJsonData JSON格式的测试数据（由 stream 经 UDS 转发）
     * @param  strMac 设备 MAC 地址（由 stream 获取后随消息下发）
     * @return int 0成功，非0失败
     */
    static int upload(const std::string &strJsonData, const std::string &strMac);

private:
    /**
     * @brief  登录运维平台获取token
     * @param  strToken 输出参数，返回token
     * @return int 0成功，非0失败
     */
    static int doLogin(std::string &strToken);

    /**
     * @brief  上传文件到运维平台
     * @param  strToken API token
     * @param  strFilePath 本地文件路径
     * @param  strFileName 文件名
     * @param  strMac 设备 MAC 地址，用于序列号与表单字段
     * @param  strResults 产测结果 JSON，用于判断整体结果与测试人
     * @return int 0成功，非0失败
     */
    static int doUploadFile(const std::string &strToken,
                            const std::string &strFilePath,
                            const std::string &strFileName,
                            const std::string &strMac,
                            const std::string &strResults);
};
