/**
 * @file SdkHttpServer.h
 * @author tianl (tianl@kfb.cn)
 * @date 2026-07-28
 * @LastEditors  : qinjt@kfb.cn
 * @LastEditTime : 2026-11-19
 *
 * @brief SdkHttpServer 模块接口与类型定义
 * 功能说明：
 * 1. 声明 SdkHttpServer 模块对外接口和数据类型
 * 2. 定义模块依赖的常量、回调或辅助类型
 * 3. 为调用方提供明确且稳定的编译期契约
 */
#pragma once
#include <string>
#include <functional>
#include <unordered_map>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <atomic>
#include <memory>
#include <iostream>

#include "Singleton.h"

/* 启用端口复用(SO_REUSEADDR)，允许服务端在TIME_WAIT状态下快速重启绑定同一端口 */
/* Enable port reuse (SO_REUSEADDR), allowing the server to quickly rebind the same port during TIME_WAIT */
/* #define SDK_HTTP_DISABLE_PORT_REUSE */

#include "tvsdkhttplib.h"
#include "HttpBasicCommand.hpp"
#include "RouteRegistry.h"


constexpr char NETSDK_HTTP_DEFAULT_HOST[] = "0.0.0.0";
constexpr uint16_t NETSDK_HTTP_DEFAULT_PORT = 80U;
constexpr std::size_t NETSDK_HTTP_THREAD_POOL_SIZE = 16U;
constexpr int NETSDK_HTTP_READ_TIMEOUT_SECONDS = 300;
constexpr int NETSDK_HTTP_WRITE_TIMEOUT_SECONDS = 30;
constexpr int NETSDK_HTTP_KEEP_ALIVE_MAX_COUNT = 100;
constexpr int NETSDK_HTTP_START_RETRY_COUNT = 50;
constexpr int NETSDK_HTTP_START_RETRY_INTERVAL_MILLISECONDS = 10;
constexpr int NETSDK_HTTP_WINDOWS_ADDRESS_IN_USE_ERROR = 10048;
class CSdkHttpServer : public CSingleton<CSdkHttpServer>
{

	CSdkHttpServer();
public:

	~CSdkHttpServer();
	friend class CSingleton<CSdkHttpServer>;

public:
	/**
 * @author tianl (tianl@kfb.cn)
	 * @brief 启动 HTTP 服务器
	 * @param host 监听地址（默认 "0.0.0.0"）
	 * @param port 监听端口（如 80
	 * @return 0=启动成功，< 0 端口占用/初始化失败
	 */
	int startServer(uint32_t uPort = NETSDK_HTTP_DEFAULT_PORT);
	int StopServer();
	void InitSession();

	/**
	 * @brief 查询监听套接字的真实运行状态
	 * @return true=正在监听；false=已停止或监听线程已异常退出
	 * @note 与 m_bRunning 的区别：监听线程因 accept 层致命错误退出时
	 *       m_bRunning 会被置 false，但外部缓存的状态可能仍是"运行中"，
	 *       上层固件应以本接口的返回值判断服务是否存活。
	 */
	bool IsRunning() const;

private:
	uint16_t m_nPort{0U};

	/*
	 * httplib::Server 一旦发生 accept 层致命错误，内部 is_decommissioned 会被
	 * 永久置位，同一个对象后续 bind/listen 都会直接失败，无法原地恢复；因此每次
	 * startServer() 都重建整个对象，用智能指针保证旧对象在监听线程退出后释放。
	 */
	std::unique_ptr<httplib::Server> m_pstServer;

	std::thread m_stServerThread;      	/* 服务器运行线程 */

	/* 保护 m_pstServer / m_bRunning / m_stServerThread 的启停时序；
	 * 声明为 mutable 以便 const 的 IsRunning() 也能加锁读取。 */
	mutable std::mutex m_stLifecycleMutex;

	std::atomic<bool> m_bRunning{false};
};
