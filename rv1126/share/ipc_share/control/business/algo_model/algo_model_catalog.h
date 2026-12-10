/**
 * @FilePath     : algo_model_catalog.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-30 17:30:55
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 算法模型目录接口（共享层）
 *
 * 模型清单属于业务能力：业务仓用 gen_manifest.py 生成当前型号的静态表，
 * 在 ControlManage::init() 前注入。共享层只消费接口，不反向依赖业务仓。
 */
#pragma once

namespace AlgoModel_NS
{
/* 清单格式版本，与 YAML 的 manifest_version 对应 */
const unsigned int MANIFEST_VERSION = 1;

/* 一个模型条目，字段与 devices/*.yaml 一一对应，由 gen_manifest.py 生成 */
struct ModelEntry_S
{
    const char *modelId;                  /* 仓库里的模型文件名去掉扩展名 */
    const char *displayName;              /* 网页显示名 */
    const char *installPath;              /* 设备上的绝对路径 */
    unsigned long long expectedSizeBytes; /* 明文字节数 */
    const char *sha256Hex;                /* 明文 SHA-256，64 位小写十六进制 */
    unsigned int keyVersion;              /* 打包密钥版本，设备按包头里的版本选密钥 */
    const char *configFile;               /* 随固件打包的算法配置文件名，无则为空串 */
    const int *eventValues;               /* 依赖这个模型的事件枚举值 */
    /* eventValues 指向的数组长度；为 0 表示该模型不对应任何事件 */
    unsigned int eventCount;
    /* 与 eventValues 一一对应；true：算法库可单独安装/删除，false：固件内置，不展示 */
    const bool *installableFlags;
    /* true：内置模型，不允许整模型或单个算法删除 */
    bool factory;
};

/* 当前型号的模型目录 */
struct Catalog_S
{
    /* 清单格式版本，必须等于 MANIFEST_VERSION，否则注入被拒绝 */
    unsigned int manifestVersion;
    /* 芯片型号，仅用于日志和 7110 展示 */
    const char *chip;
    /* 业务层型号名，用于日志区分固件变体 */
    const char *deviceType;
    /* memory: 非拥有指针，指向业务仓生成的静态数组，进程生命周期内有效 */
    const ModelEntry_S *models;
    /* models 数组元素个数，至少为 1 才允许注入 */
    unsigned int modelCount;
};

/**
 * @brief   : 注入当前型号的模型目录
 * @param    {const Catalog_S *} catalog：业务仓生成的静态表；传 NULL 表示清空
 * @return   {bool} true：已生效，false：表为空或清单版本不受支持，原目录保持不变
 * @note    : 必须在 ControlManage::init() 前调用；只保存指针，调用方要保证
 *            catalog 指向的内存在进程运行期间一直有效。运行期只读，不加锁。
 */
bool set_algo_model_catalog(const Catalog_S *catalog);

/**
 * @brief   : 读取已注入的模型目录
 * @return   {const Catalog_S *} 当前目录；未注入时返回 NULL，调用方必须先判空
 * @note    : 返回的是注入时保存的指针，不做拷贝。
 */
const Catalog_S *get_algo_model_catalog();
}
