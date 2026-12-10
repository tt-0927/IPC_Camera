/*** 
 * @FilePath     : production_test_task.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-07-08 11:25:00
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-07-08 11:25:00
 * @Description  : 产测任务
 */

#include "production_test_task.h"
#include "ProductionTestManager.h"
#include "operation_client.h"
#include "action_code.h"
#include "dlog.h"
#include "edukit_network.h"
#include "cJSON.h"

#include <cstdlib>
#include <sstream>

/* 读取本机 MAC：优先 eth0，其次 eth1；产测上传的序列号由 MAC 组成 */
static std::string getUploadMac()
{
    char achMac[32] = { 0 };

    if (0 == ReachMacAddrCapital(ETH0_INTERFACE, achMac))
    {
        return std::string(achMac);
    }

    if (0 == ReachMacAddrCapital(ETH1_INTERFACE, achMac))
    {
        return std::string(achMac);
    }

    return "";
}

void Task::ProductionTest::GetItems::handle()
{
    /* 获取产测项目列表 */
    std::string strJson = ProductionTestManager::instance()->getTestResult();
    result(strJson, 0);
}

void Task::ProductionTest::GetResult::handle()
{
    /* 获取产测结果 */
    std::string strJson = ProductionTestManager::instance()->getTestResult();
    result(strJson, 0);
}

void Task::ProductionTest::SaveResult::handle()
{
    /* 保存产测结果 */
    int nRet = ProductionTestManager::instance()->saveTestResult(m_taskData);
    if (nRet != 0)
    {
        dlog_error("保存产测结果失败");
    }
    result(nRet);
}

void Task::ProductionTest::UploadResult::handle()
{
    /* 获取上传数据 */
    std::string strJson = ProductionTestManager::instance()->getUploadData();
    if (strJson.empty() || strJson == "{}")
    {
        dlog_error("没有产测数据可上传");
        result(-1);
        return;
    }

    std::string strMac = getUploadMac();
    if (strMac.empty())
    {
        dlog_error("获取MAC地址失败，无法上传产测结果");
        result(-1);
        return;
    }

    /* 组装转发载荷：产测结果 + MAC，实际 HTTP(S) 上传由运维进程执行 */
    cJSON *pRoot = cJSON_CreateObject();
    cJSON *pResults = cJSON_Parse(strJson.c_str());
    if (pRoot == NULL || pResults == NULL)
    {
        dlog_error("组装产测上传数据失败");
        cJSON_Delete(pRoot);
        cJSON_Delete(pResults);
        result(-1);
        return;
    }

    cJSON_AddStringToObject(pRoot, "mac", strMac.c_str());
    cJSON_AddItemToObject(pRoot, "results", pResults);

    char *pPayload = cJSON_Print(pRoot);
    std::string strPayload = (pPayload != NULL) ? pPayload : "";
    if (pPayload != NULL)
    {
        free(pPayload);
    }
    cJSON_Delete(pRoot);

    if (strPayload.empty())
    {
        dlog_error("序列化产测上传数据失败");
        result(-1);
        return;
    }

    int nSendRet = COperationClient::instance()->send_withHead(strPayload, m_nActionCode);
    if (nSendRet < 0)
    {
        dlog_error("转发产测上传请求到运维进程失败: %d", nSendRet);
        result(nSendRet);
        return;
    }

    /* 等待运维进程回包：Return 为 0 表示上传成功 */
    deal_result([this](std::string data)
    {
        int nRet = -1;
        size_t nPos = data.find("\"Return\"");
        if (nPos != std::string::npos)
        {
            nPos = data.find(":", nPos);
            if (nPos != std::string::npos)
            {
                std::istringstream stream(data.substr(nPos + 1));
                stream >> nRet;
            }
        }

        if (nRet != 0)
        {
            dlog_error("上传产测结果到运维平台失败: %d", nRet);
        }
        result(nRet);
    });
}

void Task::ProductionTest::ResetResult::handle()
{
    /* 重置产测结果 */
    int nRet = ProductionTestManager::instance()->resetTestResult();
    result(nRet);
}
