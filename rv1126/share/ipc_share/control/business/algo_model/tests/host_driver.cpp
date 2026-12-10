/**
 * @FilePath     : host_driver.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-12-01 08:57:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-12-02 09:35:29
 * @Description  : 注册表与安装事务主机测试
 *
 * 用 --wrap=fsync 注入写盘失败；另外手工构造四个断电现场，验证启动恢复：
 * 只留 .new、.new+事务、已换位但注册表还是旧的、注册表已是新的但未清理。
 */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "algorithm_state.h"
#include "IpcRet.h"
#include "model_installer.h"
#include "model_registry.h"
#include "sha256.h"

namespace
{
int g_fsyncCount = 0;
int g_fsyncFailAt = 0;
int g_failed = 0;
}

extern "C" int __real_fsync(int fd);
/* 按序号让某一次 fsync 返回 EIO，用来逐个覆盖安装事务里的写盘点 */
extern "C" int __wrap_fsync(int fd)
{
    ++g_fsyncCount;
    if (g_fsyncFailAt > 0 && g_fsyncCount == g_fsyncFailAt)
    {
        errno = EIO;
        return -1;
    }
    return __real_fsync(fd);
}

/* 单条失败不中断，便于一次跑出全部问题；g_failed 汇总后由 main 决定退出码 */
#define CHECK(cond, ...)                                                                                                                   \
    do                                                                                                                                     \
    {                                                                                                                                      \
        if (!(cond))                                                                                                                       \
        {                                                                                                                                  \
            fprintf(stderr, "FAIL %s:%d ", __FILE__, __LINE__);                                                                            \
            fprintf(stderr, __VA_ARGS__);                                                                                                  \
            fprintf(stderr, "\n");                                                                                                         \
            ++g_failed;                                                                                                                    \
        }                                                                                                                                  \
    }                                                                                                                                      \
    while (0)

bool readFile(const std::string &path, std::string *out)
{
    FILE *f = fopen(path.c_str(), "rb");
    if (f == NULL)
    {
        return false;
    }
    out->clear();
    char buf[4096];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
    {
        out->append(buf, n);
    }
    fclose(f);
    return true;
}

bool writeFile(const std::string &path, const std::string &data)
{
    FILE *f = fopen(path.c_str(), "wb");
    if (f == NULL)
    {
        return false;
    }
    const bool ok = (data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size());
    fclose(f);
    return ok;
}

bool exists(const std::string &path)
{
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

std::string makeDir(const std::string &base, const std::string &name)
{
    const std::string path = base + "/" + name;
    mkdir(path.c_str(), 0755);
    return path;
}

std::string shaOf(const std::string &path)
{
    char hex[65] = { 0 };
    if (sha256_file_hex(path.c_str(), hex) != 0)
    {
        return "";
    }
    return hex;
}

AlgoModel_NS::ModelInstallRequest_S makeRequest(const std::string &id, const std::string &plainPath, const std::string &installPath)
{
    AlgoModel_NS::ModelInstallRequest_S req;
    struct stat st;
    stat(plainPath.c_str(), &st);
    req.modelId = id;
    req.plainPath = plainPath;
    req.installPath = installPath;
    req.expectedSizeBytes = (unsigned long long) st.st_size;
    req.expectedSha256 = shaOf(plainPath);
    req.source = "download";
    return req;
}

void testRegistry(const std::string &dir)
{
    AlgoModel_NS::CModelRegistry &reg = AlgoModel_NS::CModelRegistry::instance();
    const std::string path = dir + "/registry.json";

    CHECK(reg.load(path.c_str()) == OK, "空注册表应加载成功");
    CHECK(reg.count() == 0, "空注册表条数应为 0");

    AlgoModel_NS::ModelRecord_S rec;
    rec.modelId = "model.a";
    rec.sizeBytes = 123;
    rec.sha256Hex = std::string(64, 'a');
    rec.state = AlgoModel_NS::INSTALL_VERIFIED;
    rec.source = "firmware";
    rec.mtimeSec = 456;
    CHECK(reg.upsert(rec) == OK, "upsert 失败");
    CHECK(reg.save() == OK, "保存注册表失败");
    CHECK(reg.load(path.c_str()) == OK, "重新加载注册表失败");
    AlgoModel_NS::ModelRecord_S got;
    CHECK(reg.find("model.a", &got), "找不到刚写入的记录");
    CHECK(got.sizeBytes == 123 && got.mtimeSec == 456, "记录字段不一致");

    const std::string corrupt = dir + "/corrupt.json";
    writeFile(corrupt, "{not json");
    CHECK(reg.load(corrupt.c_str()) != OK, "损坏的注册表应报错");
    CHECK(reg.recoveryNeeded(), "损坏时应标记待恢复");
    std::string kept;
    CHECK(readFile(corrupt, &kept) && kept == "{not json", "损坏文件应原样保留");

    const std::string dup = dir + "/dup.json";
    writeFile(dup,
              "{\"format_version\":1,\"models\":["
              "{\"model_id\":\"a\",\"size_bytes\":1,\"sha256\":\"" +
                  std::string(64, 'b') +
                  "\",\"state\":0},"
                  "{\"model_id\":\"a\",\"size_bytes\":2,\"sha256\":\"" +
                  std::string(64, 'c') + "\",\"state\":0}]}");
    CHECK(reg.load(dup.c_str()) != OK, "重复 model_id 应报错");

    const std::string big = dir + "/big.json";
    writeFile(big, std::string(70 * 1024, 'x'));
    CHECK(reg.load(big.c_str()) != OK, "超过 64KiB 的注册表应拒绝");

    /* 写入超过 64KiB 也要拒绝，且不留下半截文件 */
    const std::string hugePath = dir + "/huge.json";
    CHECK(reg.load(hugePath.c_str()) == OK, "准备超大写入失败");
    for (int i = 0; i < 1000; ++i)
    {
        char id[32];
        snprintf(id, sizeof(id), "model.%04d", i);
        AlgoModel_NS::ModelRecord_S r;
        r.modelId = id;
        r.sizeBytes = 1;
        r.sha256Hex = std::string(64, 'a');
        r.state = AlgoModel_NS::INSTALL_VERIFIED;
        reg.upsert(r);
    }
    CHECK(reg.save() == ERR_MODEL_FORMAT, "超过 64KiB 的注册表应拒绝写入");
    CHECK(!exists(hugePath), "拒绝写入时不应生成注册表文件");
    CHECK(reg.load((dir + "/registry.json").c_str()) == OK && reg.count() == 1, "超大写入后应能回到原注册表");
}

/* 配置挪到 .config/algo_model/ 子目录后，父目录不会预先存在：save 要自己建目录 */
void testSaveCreatesParentDir(const std::string &dir)
{
    /* registry：目标目录不存在，save 后应建好目录并写出文件，且能重新 load 回来 */
    {
        AlgoModel_NS::CModelRegistry &reg = AlgoModel_NS::CModelRegistry::instance();
        const std::string nested = dir + "/cfg/algo_model/model_registry.json";
        CHECK(reg.load(nested.c_str()) == OK, "父目录不存在时空注册表应加载成功");
        AlgoModel_NS::ModelRecord_S rec;
        rec.modelId = "model.a";
        rec.sizeBytes = 7;
        rec.sha256Hex = std::string(64, 'a');
        rec.state = AlgoModel_NS::INSTALL_VERIFIED;
        rec.source = "firmware";
        rec.mtimeSec = 8;
        CHECK(reg.upsert(rec) == OK, "upsert 失败");
        CHECK(reg.save() == OK, "父目录不存在时 save 应成功建目录并落盘");
        CHECK(exists(nested), "save 后应生成注册表文件");
        CHECK(exists(dir + "/cfg/algo_model"), "save 后应建好父目录");
        CHECK(reg.load(nested.c_str()) == OK && reg.count() == 1, "重新加载应读到刚写入的记录");
    }
    /* algorithm_state：同样验证多级父目录由 save 自建，且关闭状态不被回填 */
    {
        AlgoModel_NS::CAlgorithmState &state = AlgoModel_NS::CAlgorithmState::instance();
        const std::string nested = dir + "/cfg2/algo_model/algo_algorithm_state.json";
        bool fileExisted = true;
        CHECK(state.init(nested.c_str(), &fileExisted) == OK, "父目录不存在时 init 应成功");
        CHECK(!fileExisted, "全新路径 fileExisted 应为 false");
        std::vector<AlgoModel_NS::AlgorithmInstallRecord_S> records;
        AlgoModel_NS::AlgorithmInstallRecord_S item;
        item.event = 15;
        item.modelId = "model.a";
        item.installed = false; /* 用户关掉过的事件，重启不能被回填打开 */
        records.push_back(item);
        CHECK(state.replaceAll(records) == OK, "父目录不存在时 replaceAll 应建目录并落盘");
        CHECK(exists(nested), "save 后应生成状态文件");
        CHECK(state.init(nested.c_str(), &fileExisted) == OK && fileExisted, "重新 init 应识别已存在的状态文件");
        CHECK(!state.isInstalled(15, "model.a"), "关闭状态应被保留，不能回填成已安装");
    }
}

void testInstall(const std::string &dir)
{
    AlgoModel_NS::CModelRegistry &reg = AlgoModel_NS::CModelRegistry::instance();
    const std::string regPath = dir + "/registry_install.json";
    CHECK(reg.load(regPath.c_str()) == OK, "准备注册表失败");
    AlgoModel_NS::CModelInstaller installer(reg);

    const std::string plain = dir + "/plain.bin";
    const std::string installPath = dir + "/target/model.bin";
    mkdir((dir + "/target").c_str(), 0755);
    writeFile(plain, std::string(4096, 'A'));

    AlgoModel_NS::ModelInstallRequest_S req = makeRequest("model.a", plain, installPath);
    CHECK(installer.install(req) == OK, "首次安装失败");
    std::string content;
    CHECK(readFile(installPath, &content) && content == std::string(4096, 'A'), "安装内容不一致");
    CHECK(!exists(installPath + ".new") && !exists(installPath + ".bak") && !exists(installPath + ".txn"), "安装完成后不应残留事务文件");
    AlgoModel_NS::ModelRecord_S rec;
    CHECK(reg.find("model.a", &rec) && rec.state == AlgoModel_NS::INSTALL_VERIFIED, "注册表未更新");

    /* 更新：新内容替换旧内容 */
    writeFile(plain, std::string(2048, 'B'));
    req = makeRequest("model.a", plain, installPath);
    CHECK(installer.install(req) == OK, "更新安装失败");
    CHECK(readFile(installPath, &content) && content == std::string(2048, 'B'), "更新内容不一致");

    /* 大小不符 */
    writeFile(plain, std::string(10, 'C'));
    req = makeRequest("model.a", plain, installPath);
    req.expectedSizeBytes += 1;
    CHECK(installer.install(req) == ERR_MODEL_VERIFY, "大小不符应拒绝");
    CHECK(readFile(installPath, &content) && content == std::string(2048, 'B'), "拒绝后旧文件应保留");

    /* 哈希不符 */
    writeFile(plain, std::string(10, 'D'));
    req = makeRequest("model.a", plain, installPath);
    req.expectedSha256 = std::string(64, '0');
    CHECK(installer.install(req) == ERR_MODEL_VERIFY, "哈希不符应拒绝");
    CHECK(readFile(installPath, &content) && content == std::string(2048, 'B'), "拒绝后旧文件应保留");

    /* fsync 失败注入：每个写盘点失败后，旧文件与注册表都要保持不变 */
    writeFile(plain, std::string(3000, 'E'));
    for (int failAt = 1; failAt <= 5; ++failAt)
    {
        CHECK(reg.load(regPath.c_str()) == OK, "准备注册表失败");
        g_fsyncCount = 0;
        g_fsyncFailAt = failAt;
        AlgoModel_NS::ModelInstallRequest_S failReq = makeRequest("model.a", plain, installPath);
        const int ret = installer.install(failReq);
        g_fsyncFailAt = 0;
        CHECK(ret != OK, "第 %d 个 fsync 注入应让安装失败", failAt);
        installer.recoverFor(installPath.c_str());
        CHECK(readFile(installPath, &content) && content == std::string(2048, 'B'), "fsync 失败 %d 后旧文件应恢复", failAt);
        AlgoModel_NS::ModelRecord_S after;
        CHECK(reg.find("model.a", &after) && after.sizeBytes == 2048, "fsync 失败 %d 后注册表应还是旧的", failAt);
    }
}

void writeTxn(const std::string &txnPath,
              const std::string &id,
              const std::string &installPath,
              const std::string &sha,
              unsigned long long size)
{
    char buf[1024];
    snprintf(buf,
             sizeof(buf),
             "{\"format_version\":1,\"model_id\":\"%s\",\"install_path\":\"%s\","
             "\"new_size\":%llu,\"new_sha256\":\"%s\",\"had_old\":true}",
             id.c_str(),
             installPath.c_str(),
             size,
             sha.c_str());
    writeFile(txnPath, buf);
}

void testCrashStates(const std::string &dir)
{
    AlgoModel_NS::CModelRegistry &reg = AlgoModel_NS::CModelRegistry::instance();
    AlgoModel_NS::CModelInstaller installer(reg);

    /* 现场 1：只有 .new，没有事务记录 → 恢复清掉 .new */
    {
        const std::string base = makeDir(dir, "crash1");
        const std::string path = base + "/m.bin";
        writeFile(base + "/m.bin.new", "new");
        CHECK(reg.load((base + "/r.json").c_str()) == OK, "注册表加载失败");
        CHECK(installer.recoverFor(path.c_str()) == OK, "现场1恢复失败");
        CHECK(!exists(base + "/m.bin.new") && !exists(path), "现场1应清掉新文件");
    }

    /* 现场 2：.new + 事务，尚未换位 → 恢复清掉新文件和事务 */
    {
        const std::string base = makeDir(dir, "crash2");
        const std::string path = base + "/m.bin";
        const std::string newData = "newdata";
        writeFile(base + "/m.bin.new", newData);
        writeTxn(base + "/m.bin.txn", "model.c", path, std::string(64, 'c'), newData.size());
        CHECK(reg.load((base + "/r.json").c_str()) == OK, "注册表加载失败");
        CHECK(installer.recoverFor(path.c_str()) == OK, "现场2恢复失败");
        CHECK(!exists(base + "/m.bin.new") && !exists(base + "/m.bin.txn") && !exists(path), "现场2应清掉新文件和事务");
    }

    /* 现场 3：已换成新文件，注册表还是旧的 → 恢复旧文件 */
    {
        const std::string base = makeDir(dir, "crash3");
        const std::string path = base + "/m.bin";
        const std::string oldData = "olddata-4096";
        const std::string newData = "newdata-9999";
        writeFile(path, newData);
        writeFile(base + "/m.bin.bak", oldData);
        writeTxn(base + "/m.bin.txn", "model.d", path, "dummy", newData.size());
        CHECK(reg.load((base + "/r.json").c_str()) == OK, "注册表加载失败");
        AlgoModel_NS::ModelRecord_S oldRec;
        oldRec.modelId = "model.d";
        oldRec.sizeBytes = oldData.size();
        oldRec.sha256Hex = std::string(64, 'e');
        oldRec.state = AlgoModel_NS::INSTALL_VERIFIED;
        reg.upsert(oldRec);
        CHECK(installer.recoverFor(path.c_str()) == OK, "现场3恢复失败");
        std::string content;
        CHECK(readFile(path, &content) && content == oldData, "现场3应恢复旧文件");
        CHECK(!exists(base + "/m.bin.bak") && !exists(base + "/m.bin.txn"), "现场3应清理事务");
    }

    /* 现场 4：注册表已经是新记录，只差清理 → 保留新文件 */
    {
        const std::string base = makeDir(dir, "crash4");
        const std::string path = base + "/m.bin";
        const std::string newData = "newdata-9999";
        writeFile(path, newData);
        writeFile(base + "/m.bin.bak", "olddata");
        CHECK(reg.load((base + "/r.json").c_str()) == OK, "注册表加载失败");
        AlgoModel_NS::ModelRecord_S newRec;
        newRec.modelId = "model.f";
        newRec.sizeBytes = newData.size();
        newRec.sha256Hex = std::string(64, 'f');
        newRec.state = AlgoModel_NS::INSTALL_VERIFIED;
        reg.upsert(newRec);
        writeTxn(base + "/m.bin.txn", "model.f", path, newRec.sha256Hex, newData.size());
        CHECK(installer.recoverFor(path.c_str()) == OK, "现场4恢复失败");
        std::string content;
        CHECK(readFile(path, &content) && content == newData, "现场4应保留新文件");
        CHECK(!exists(base + "/m.bin.bak") && !exists(base + "/m.bin.txn"), "现场4应清理事务");
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        fprintf(stderr, "用法：%s <临时目录>\n", argv[0]);
        return 2;
    }
    const std::string dir = argv[1];
    testRegistry(dir);
    testSaveCreatesParentDir(dir);
    testInstall(dir);
    testCrashStates(dir);
    if (g_failed != 0)
    {
        fprintf(stderr, "共 %d 项失败\n", g_failed);
        return 1;
    }
    printf("注册表与安装事务测试全部通过\n");
    return 0;
}
