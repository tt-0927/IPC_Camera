/**
 * @FilePath     : algo_model_catalog.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-30 17:30:55
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 算法模型目录接口（共享层）
 */

#include "algo_model_catalog.h"

#if CAP_ALGO_MODEL

#include "dlog.h"

namespace
{
/* memory: 指向业务仓的静态表，非拥有；注入发生在 ControlManage::init() 前，之后只读 */
const AlgoModel_NS::Catalog_S *g_pCatalog = NULL;
}

namespace AlgoModel_NS
{
bool set_algo_model_catalog(const Catalog_S *catalog)
{
    if (catalog == NULL)
    {
        g_pCatalog = NULL;
        return true;
    }
    /* 空目录按接线错误处理：后续预检不能把“没有模型”当成“没有依赖”放行 */
    if (catalog->models == NULL || catalog->modelCount == 0)
    {
        dlog_error("算法模型目录注入失败：模型表为空");
        return false;
    }
    if (catalog->manifestVersion != MANIFEST_VERSION)
    {
        dlog_error("算法模型目录注入失败：清单版本 %u 不受支持（期望 %u）", catalog->manifestVersion, MANIFEST_VERSION);
        return false;
    }
    g_pCatalog = catalog;
    dlog_info("算法模型目录已注入：型号 %s，模型 %u 个", catalog->deviceType, catalog->modelCount);
    return true;
}

const Catalog_S *get_algo_model_catalog()
{
    return g_pCatalog;
}
}

#endif /* CAP_ALGO_MODEL */
