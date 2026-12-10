#pragma once

#include <string.h>
#include <ostream>
#include <fstream>
#include <sstream>
#include <string>

#include "Json.h"
#include "config_file_io.h"
#include "path_define.h"
// #include "event_define.h"
#include "alarm_convert.h"
#include "audio_convert.h"
#include "capture_convert.h"
#include "event_convert.h"
#include "log_convert.h"
#include "layout_convert.h"
// #include "ShowParamConvert.h"
#include "web_plugin_convert.h"
#include "base_convert.h"
// #include "IpcConvert.h"
#include "network_convert.h"
// #include "RegisterConvert.h"
#include "system_convert.h"
#include "common_convert.h"
#include "preview_convert.h"
#include "record_convert.h"
#include "replay_convert.h"
#include "user_convert.h"
#include "video_convert.h"
#include "osd_convert.h"
#include "isp_convert.h"
#include "convert.h"
#include "storage_manage_convert.h"
#include "dlog.h"

#include <fcntl.h>   
#include <unistd.h>  
#include <chrono>
#ifdef ENABLE_AI_STUDENT
#include "ai_student_convert.h"
#endif

class RunTimer
{
public:
    RunTimer(const std::string &jsonData)
        : m_data(jsonData)
    {
        m_startTime = std::chrono::high_resolution_clock::now();
    }
    ~RunTimer()
    {
        auto endTime = std::chrono::high_resolution_clock::now();
        /*** 打印函数执行时间,单位为微秒 */
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(endTime - m_startTime).count();

        /* 超过1秒则打印 */
        if (duration > 1 * 1000 * 1000)
        {
            dlog_warn("RunTimer: cost %d ms, data %s", (int)(duration / 1000), m_data.c_str());
        }
    }   
private:
    // 防止悬空引用，导致程序异常,更改为拷贝
    //const std::string &m_data;
    std::string m_data;
    std::chrono::high_resolution_clock::time_point m_startTime;
};

namespace Convert
{
    // 可变模板参数的递归处理函数
    template <typename T>
    void process_data(bool bStruct, Json::Object *pRootJson, T &data)
    {
        deal(pRootJson, data, bStruct);
    }

    // 递归展开的函数模板，用于处理多个参数
    template <typename T, typename... Args>
    void process_data(bool bStruct, Json::Object *pRootJson, T &data, Args &...args)
    {
        deal(pRootJson, data, bStruct);
        process_data(bStruct, pRootJson, args...); // 递归调用处理剩余参数
    }

    // 多参模板 to_string 函数
    template <typename... Args>
    inline std::string to_string(Args &...args)
    {
        Json::Object *pRootJson = Json::init();
        process_data(false, pRootJson, args...); // 处理所有传入的参数
        std::string jsonString = Json::to_string(pRootJson);
        Json::deinit(pRootJson);
        return jsonString;
    }
    template <typename... Args>
    inline void to_struct(const std::string &jsonData, Args &...args)
    {
        Json::Object *pRootJson = Json::init(jsonData);
        process_data(true, pRootJson, args...); // 处理所有传入的参数
        Json::deinit(pRootJson);
    }
    template <typename T>
    inline void to_struct(const std::string &jsonData, T &data)
    {
        Json::Object *pRootJson = Json::init(jsonData);
        deal(pRootJson, data, true);
        Json::deinit(pRootJson);
    }

    template <typename T>
    inline int write_file(const std::string &path, T &data)
    {
        RunTimer timer(path);
        const std::string text = to_string(data);
        return text.empty() ? -1 : ConfigFile_NS::write_atomic(path, text + "\n");
    }

    template <typename T>
    inline int read_file(const std::string &path, T &data)
    {
        ConfigFile_NS::JsonPtr root = ConfigFile_NS::read_json(path);
        if (!root)
            return -1;
        deal(root.get(), data, true);
        return 0;
    }
}
