/**
 * @file CServerModule.h
 * @author tianl (tianl@kfb.cn)
 * @date 2026-07-28
 * @LastEditors  : qinjt@kfb.cn
 * @LastEditTime : 2026-11-19
 *
 * @brief CServerModule 模块接口与类型定义
 * 功能说明：
 * 1. 声明 CServerModule 模块对外接口和数据类型
 * 2. 定义模块依赖的常量、回调或辅助类型
 * 3. 为调用方提供明确且稳定的编译期契约
 */
/*
 * @Author       : chenchl
 * @Date         : 2025-01-02 16:01:20
 * @LastEditors  : chenchl
 * @LastEditTime : 2025-01-02 17:03:03
 * @FilePath     : CServerModule.h
 * @Description  : HTTP服务器管理模块，负责HTTP服务器的启动、停止和状态管理
 */

#pragma once
#include "NetTVSDKServerInterface.h"

/* 前向声明 */
class CSdkHttpServer;

/**
 * HTTP服务器管理模块类
 * 负责HTTP服务器的启动、停止和状态管理
 */
class CServerModule
{
public:
    /**
     * 构造函数
     */
    CServerModule();

    /**
     * 析构函数
     * @details 自动调用Stop()停止服务器并释放资源
     */
    ~CServerModule();

    /* 禁止拷贝 */
    CServerModule(const CServerModule&) = delete;
    CServerModule& operator=(const CServerModule&) = delete;

    /**
     * 启动HTTP服务器
     * @details 创建HTTP服务器实例，绑定指定端口，开始监听请求；
     *          若状态标志仍为运行中但监听已失效，会先清理残留状态再重启
     * @param uPort 服务器端口号
     * @return TRUE表示成功，FALSE表示失败
     */
    BOOL Start(UINT32 uPort);

    /**
     * 停止HTTP服务器
     * @details 停止HTTP服务器监听，保留单例实例以便后续重新启动
     * @return TRUE表示成功，FALSE表示失败
     */
    BOOL Stop();

    /**
     * 检查服务器是否正在运行
     * @details 除自身状态标志外，还会校验 HTTP 服务端监听套接字的真实状态，
     *          监听线程异常退出时返回 FALSE，供上层固件发现并自愈
     * @return TRUE表示运行中，FALSE表示已停止或监听已失效
     */
    BOOL IsRunning() const;

    /**
     * 获取当前服务器端口
     * @return 端口号，0表示未启动
     */
    UINT32 GetPort() const;

private:
    UINT32 m_uPort; /* 服务器端口 */
    bool m_bRunning; /* 运行状态标志 */
};
