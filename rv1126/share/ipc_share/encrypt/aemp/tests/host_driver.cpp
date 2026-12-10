/**
 * @FilePath     : host_driver.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 解密器主机测试：流式、续解、坏包头、超长密文、与打包工具交叉校验
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "aemp_decryptor.h"
#include "aemp_format.h"

using AlgoModel_NS::AempError_E;
using AlgoModel_NS::AEMP_ERR_ALGORITHM;
using AlgoModel_NS::AEMP_ERR_FORMAT_VERSION;
using AlgoModel_NS::AEMP_ERR_KEY_VERSION;
using AlgoModel_NS::AEMP_ERR_MAGIC;
using AlgoModel_NS::AEMP_ERR_MODEL_ID;
using AlgoModel_NS::AEMP_ERR_OVERRUN;
using AlgoModel_NS::AEMP_ERR_PLAIN_SIZE;
using AlgoModel_NS::AEMP_OK;
using AlgoModel_NS::CAempDecryptor;

static int g_failed = 0;

#define CHECK(cond, ...)                          \
    do                                            \
    {                                             \
        if (!(cond))                              \
        {                                         \
            fprintf(stderr, "FAIL %s:%d ", __FILE__, __LINE__); \
            fprintf(stderr, __VA_ARGS__);         \
            fprintf(stderr, "\n");                \
            ++g_failed;                           \
        }                                         \
    } while (0)

static bool readFile(const char *path, std::vector<unsigned char> *out)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
    {
        return false;
    }
    out->clear();
    unsigned char buf[64 * 1024];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
    {
        out->insert(out->end(), buf, buf + n);
    }
    fclose(f);
    return true;
}

static std::string joinPath(const std::string &dir, const std::string &name)
{
    return dir + "/" + name;
}

static unsigned int headerSizeOf(const std::vector<unsigned char> &pkg)
{
    return aemp_read_u16(&pkg[AEMP_OFF_HEADER_SIZE]);
}

/* 整包解密；返回最后一次 feed 的返回值，产出写入 out */
static int decryptWhole(const std::vector<unsigned char> &pkg, const char *modelId,
                        unsigned long long plainSize, size_t chunk,
                        std::vector<unsigned char> *out)
{
    CAempDecryptor dec;
    out->clear();
    int ret = dec.start(modelId, plainSize);
    if (ret != AEMP_OK)
    {
        return ret;
    }
    std::vector<unsigned char> buf(chunk > 0 ? chunk : 1);
    size_t pos = 0;
    while (pos < pkg.size())
    {
        size_t take = pkg.size() - pos;
        if (take > chunk)
        {
            take = chunk;
        }
        size_t produced = 0;
        ret = dec.feed(&pkg[pos], take, &buf[0], buf.size(), &produced);
        out->insert(out->end(), buf.begin(), buf.begin() + produced);
        pos += take;
        if (ret != AEMP_OK)
        {
            return ret;
        }
    }
    if (!dec.finished())
    {
        return AlgoModel_NS::AEMP_ERR_STATE;
    }
    return AEMP_OK;
}

/* 包头逐字节喂，然后再按 chunk 解；用于覆盖状态机的分包边界 */
static int decryptHeaderBytewise(const std::vector<unsigned char> &pkg, const char *modelId,
                                 unsigned long long plainSize, std::vector<unsigned char> *out)
{
    const unsigned int headerSize = headerSizeOf(pkg);
    CAempDecryptor dec;
    out->clear();
    int ret = dec.start(modelId, plainSize);
    if (ret != AEMP_OK)
    {
        return ret;
    }
    unsigned char dummy[1];
    for (unsigned int i = 0; i < headerSize; ++i)
    {
        size_t produced = 0;
        ret = dec.feed(&pkg[i], 1, dummy, sizeof(dummy), &produced);
        if (ret != AEMP_OK)
        {
            return ret;
        }
        CHECK(produced == 0, "包头期间不应产出明文（第 %u 字节）", i);
    }
    std::vector<unsigned char> buf(4096);
    size_t pos = headerSize;
    while (pos < pkg.size())
    {
        const size_t take = (pkg.size() - pos > buf.size()) ? buf.size() : (pkg.size() - pos);
        size_t produced = 0;
        ret = dec.feed(&pkg[pos], take, &buf[0], buf.size(), &produced);
        out->insert(out->end(), buf.begin(), buf.begin() + produced);
        pos += take;
        if (ret != AEMP_OK)
        {
            return ret;
        }
    }
    return dec.finished() ? AEMP_OK : AlgoModel_NS::AEMP_ERR_STATE;
}

/* 续解：喂包头后跳到 plainOffset，再从同一偏移接密文 */
static bool decryptResume(const std::vector<unsigned char> &pkg, const char *modelId,
                          unsigned long long plainSize, unsigned long long plainOffset,
                          size_t chunk, std::vector<unsigned char> *out)
{
    const unsigned int headerSize = headerSizeOf(pkg);
    CAempDecryptor dec;
    out->clear();
    if (dec.start(modelId, plainSize) != AEMP_OK)
    {
        return false;
    }
    std::vector<unsigned char> buf(chunk);
    size_t produced = 0;
    if (dec.feed(&pkg[0], headerSize, &buf[0], buf.size(), &produced) != AEMP_OK)
    {
        return false;
    }
    if (produced != 0 || dec.skipTo(plainOffset) != AEMP_OK)
    {
        return false;
    }
    size_t pos = headerSize + (size_t)plainOffset;
    while (pos < pkg.size())
    {
        size_t take = pkg.size() - pos;
        if (take > chunk)
        {
            take = chunk;
        }
        produced = 0;
        if (dec.feed(&pkg[pos], take, &buf[0], buf.size(), &produced) != AEMP_OK)
        {
            return false;
        }
        out->insert(out->end(), buf.begin(), buf.begin() + produced);
        pos += take;
    }
    return dec.finished();
}

int main(int argc, char **argv)
{
    if (argc != 4)
    {
        fprintf(stderr, "用法：%s <plain.bin> <夹具目录> <packed.aemp>\n", argv[0]);
        return 2;
    }
    const std::string plainPath = argv[1];
    const std::string dir = argv[2];
    const std::string packedPath = argv[3];
    const char *modelId = "modelA";
    std::vector<unsigned char> plain;
    std::vector<unsigned char> pkg;
    std::vector<unsigned char> out;
    if (!readFile(plainPath.c_str(), &plain) || plain.empty())
    {
        fprintf(stderr, "读不到明文：%s\n", plainPath.c_str());
        return 2;
    }
    const unsigned long long plainSize = (unsigned long long)plain.size();
    const std::string validPath = joinPath(dir, "valid.aemp");
    if (!readFile(validPath.c_str(), &pkg))
    {
        fprintf(stderr, "读不到测试包：%s\n", validPath.c_str());
        return 2;
    }

    CHECK(decryptWhole(pkg, modelId, plainSize, 64 * 1024, &out) == AEMP_OK, "整包解密失败");
    CHECK(out == plain, "整包解密结果与明文不一致");

    CHECK(decryptHeaderBytewise(pkg, modelId, plainSize, &out) == AEMP_OK, "逐字节喂包头失败");
    CHECK(out == plain, "分包解密结果与明文不一致");

    const unsigned long long offsets[] = {
        1000003ULL,              /* 不是 16 的倍数 */
        16ULL * 256 + 3,         /* 块号跨过 256 */
        16ULL * 65536 + 5,       /* 块号跨过 65536 */
    };
    for (size_t i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i)
    {
        const unsigned long long off = offsets[i];
        CHECK(decryptResume(pkg, modelId, plainSize, off, 7001, &out), "续解失败（偏移 %llu）", off);
        std::vector<unsigned char> tail(plain.begin() + off, plain.end());
        CHECK(out == tail, "续解结果与明文尾部不一致（偏移 %llu）", off);
    }

    struct BadCase
    {
        /* 夹具文件名，位于测试夹具目录下 */
        const char *file;
        /* 期望返回的解密错误码 */
        int expect;
    } badCases[] = {
        {"bad_magic.aemp", AEMP_ERR_MAGIC},
        {"bad_format.aemp", AEMP_ERR_FORMAT_VERSION},
        {"bad_key.aemp", AEMP_ERR_KEY_VERSION},
        {"bad_alg.aemp", AEMP_ERR_ALGORITHM},
        {"bad_id.aemp", AEMP_ERR_MODEL_ID},
        {"bad_size.aemp", AEMP_ERR_PLAIN_SIZE},
    };
    for (size_t i = 0; i < sizeof(badCases) / sizeof(badCases[0]); ++i)
    {
        std::vector<unsigned char> badPkg;
        CHECK(readFile(joinPath(dir, badCases[i].file).c_str(), &badPkg), "读不到坏包 %s",
              badCases[i].file);
        const int ret = decryptWhole(badPkg, modelId, plainSize, 4096, &out);
        CHECK(ret == badCases[i].expect, "%s 期望错误 %d，实际 %d", badCases[i].file,
              badCases[i].expect, ret);
        CHECK(out.empty(), "%s 不应产出明文（实际 %zu 字节）", badCases[i].file, out.size());
    }

    std::vector<unsigned char> overrun;
    CHECK(readFile(joinPath(dir, "overrun.aemp").c_str(), &overrun), "读不到超长包");
    const int overrunRet = decryptWhole(overrun, modelId, plainSize, 8192, &out);
    CHECK(overrunRet == AEMP_ERR_OVERRUN, "超长密文未报错（实际 %d）", overrunRet);
    CHECK(out.size() == plain.size(), "超长密文的明文应停在 plain_size（实际 %zu）", out.size());
    CHECK(out == plain, "超长密文已产出的明文不一致");

    std::vector<unsigned char> packedPkg;
    CHECK(readFile(packedPath.c_str(), &packedPkg), "读不到 pack_model.py 产物");
    CHECK(decryptWhole(packedPkg, modelId, plainSize, 64 * 1024, &out) == AEMP_OK,
          "pack_model.py 产物解密失败");
    CHECK(out == plain, "pack_model.py 产物解出的明文不一致");

    if (g_failed != 0)
    {
        fprintf(stderr, "共 %d 项失败\n", g_failed);
        return 1;
    }
    printf("解密器测试全部通过（%zu 字节明文）\n", plain.size());
    return 0;
}
