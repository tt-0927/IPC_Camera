/*
 * @Author: zhengxh
 * @Date: 2026-11-04
 * @Description: 检测结果注册分发器
 */

#pragma once

#include <map>
#include <memory>
#include <mutex>

/* 检测事件结果 接收类 */
template<class T>
class CDetectResultReceiver
{
public:
    virtual ~CDetectResultReceiver() = default;
    virtual void onResult(const T& stResult) = 0;
};

/* 检测事件结果 分发类 */
template<class T>
class CDetectResultDispatcher
{
public:
    /**
     * @brief   : 注册接收器
     * @return   {int} 注册ID,按 ID 注销,失败返回 -1
     */
    int attach(std::shared_ptr<CDetectResultReceiver<T>> pReceiver)
    {
        if (!pReceiver)
        {
            return -1;
        }

        std::lock_guard<std::mutex> lock(m_mutex);
        m_mapReceivers[m_nNextId] = std::move(pReceiver);
        return m_nNextId++;
    }

    /**
     * @brief   : 注销接收器
     */
    void detach(int nId)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_mapReceivers.erase(nId);
    }

    /**
     * @brief   : 分发结果
     */
    void dispatch(const T& stResult)
    {
        std::map<int, std::shared_ptr<CDetectResultReceiver<T>>> mapReceivers;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            mapReceivers = m_mapReceivers;
        }

        for (auto &item : mapReceivers)
        {
            item.second->onResult(stResult);
        }
    }

private:
    std::mutex m_mutex; /* 保护 m_mapReceivers 与 m_nNextId */
    int m_nNextId = 0; /* 自增注册 ID，不复用 */
    std::map<int, std::shared_ptr<CDetectResultReceiver<T>>> m_mapReceivers;
};
