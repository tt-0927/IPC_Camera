/**
 * @FilePath     : algorithm.hpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2025-06-09 11:04:21
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-07-01 14:44:05
 * @Description  : 算法基类
 */

#pragma once

#include <iostream>

#include "IpcRet.h"
#include "SignalSlot.h"
#include "dlog.h"
#include "event_define.h"
#include "alarm_define.h"
#include "stream_process_ext.hpp"
#include "face_manage_ext.hpp"
#include "event_manager.hpp"
#include "execution_timer.hpp"
#include "StatisticsTimer.hpp"
#include "event_linkage.h"
#include "event_tvsdk_payload.h"
#include "alarm_state_machine.hpp" /* CAlarmStateMachine, 事件时间宏 */
#include <opencv2/opencv.hpp>
#include "common_process.h"

/* 算法基类 */
class CAlgorithm
{
public:

    CAlgorithm()
    {
    }

    virtual ~CAlgorithm()
    {
    }

    /**
     * @brief 接受媒体数据
     * @param [MediaData_S] stMediaData:
     * @return [*]
     * @note
     */
    virtual void recvMediaData(MediaData_S stMediaData) = 0;

    /**
     * @brief 更新算法配置参数
     * @param stAlgoConfig
     */
    virtual void setAlgoEnCfg(const Event::AlgorithmConfig &stAlgoConfig) {}

    /**
     * @brief 更新检测划线数据
     * @param stRuleInfo
     */
    virtual void changeRuleInfos(const Event::RuleInfo &stRuleInfo, bool bNeedClear) {}

    /**
     * @brief 添加人脸名单库
     * @param stFaceLibData
     */
    virtual bool addFaceLibGroup(FaceDataDB_NS::FaceLibsInfo_S &stFaceLibData) { return 0; }

    /**
     * @brief 人员检索人脸比对
     * @param strPicPath
     */
    virtual bool faceRetrieval(std::string strPicPath) { return 0; }

    /**
     * @brief 两张人脸相似度比对
     * @param strPicPath1
     * @param strPicPath2
     * @return float
     */
    virtual float facesCompared(std::string strPicPath1, std::string strPicPath2) { return 0; }

    /**
     * @brief 更新算法配置参数
     * @param stAlgoCfg
     */
    // virtual void setAlgoParamCfg(const Alarm::TargetDetection_S &stAlgoCfg) {}

    /**
     * @brief   : 获取当前实时音量
     * @note    : 音频异常侦测
     * @return   {float} 当前音量(dB)
     */
    virtual float getCurrentDb() const { return 0.0f; }
};


class TVTimer
{
public:
    /* 开始计时 */
    void start()
    {
        gettimeofday(&tv_start, nullptr);
        running = true;
    }

    /* 结束计时 */
    void stop()
    {
        gettimeofday(&tv_end, nullptr);
        running = false;
    }

    /* 打印耗时（毫秒），如果未调用 stop() 则以当前时间为终点 */
    void print(const char *tag = "") const
    {
        timeval tv_now;
        if (running)
        {
            gettimeofday(&tv_now, nullptr);
        }
        else
        {
            tv_now = tv_end;
        }

        long seconds = tv_now.tv_sec - tv_start.tv_sec;
        long useconds = tv_now.tv_usec - tv_start.tv_usec;
        long ms = seconds * 1000 + useconds / 1000;

        if (*tag)
        {
            std::cout << "[" << tag << "] ";
        }
        std::cout << "Elapsed: " << ms << " ms\n";
    }

private:
    struct timeval tv_start{};
    struct timeval tv_end{};
    bool running = false;
};
