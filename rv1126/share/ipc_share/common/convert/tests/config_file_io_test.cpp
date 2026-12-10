/* 在ipc_share目录手动编译运行；仅使用临时目录，不读写设备配置。
 * cc -c shared_library/json/cJSON/cJSON.c -o /tmp/config_file_cjson.o
 * c++ -std=c++11 -UNDEBUG -Ishared_library/json/cJSON common/convert/tests/config_file_io_test.cpp \
 *     /tmp/config_file_cjson.o -Wl,--wrap=write -Wl,--wrap=fsync -Wl,--wrap=rename -o /tmp/config_file_io_test
 * /tmp/config_file_io_test
 */
#include "../config_file_io.h"

#include <cassert>
#include <dirent.h>

namespace
{
enum Fault
{
    NONE,
    WRITE_FAIL,
    FILE_SYNC_FAIL,
    RENAME_FAIL,
    DIR_SYNC_FAIL,
    INTERRUPT_THEN_SHORT_WRITE
};
Fault fault = NONE;
bool interrupted = false;
}

extern "C" ssize_t __real_write(int fd, const void *data, size_t size);
extern "C" int __real_fsync(int fd);
extern "C" int __real_rename(const char *from, const char *to);

extern "C" ssize_t __wrap_write(int fd, const void *data, size_t size)
{
    if (fault == WRITE_FAIL)
    {
        errno = ENOSPC;
        return -1;
    }
    if (fault == INTERRUPT_THEN_SHORT_WRITE)
    {
        if (!interrupted)
        {
            interrupted = true;
            errno = EINTR;
            return -1;
        }
        size = size > 3 ? 3 : size;
    }
    return __real_write(fd, data, size);
}

extern "C" int __wrap_fsync(int fd)
{
    struct stat st;
    assert(::fstat(fd, &st) == 0);
    if ((fault == FILE_SYNC_FAIL && S_ISREG(st.st_mode)) || (fault == DIR_SYNC_FAIL && S_ISDIR(st.st_mode)))
    {
        errno = EIO;
        return -1;
    }
    return __real_fsync(fd);
}

extern "C" int __wrap_rename(const char *from, const char *to)
{
    if (fault == RENAME_FAIL)
    {
        errno = EACCES;
        return -1;
    }
    return __real_rename(from, to);
}

int main()
{
    char directory[] = "/tmp/ipc-config-test-XXXXXX";
    assert(::mkdtemp(directory));
    const std::string path = std::string(directory) + "/config.json";
    const std::string oldText = "{\"Enable\":true}";
    const std::string newText = "{\"Enable\":false}";

    assert(!ConfigFile_NS::read_json(path));
    const std::string invalid[] = { " ",
                                    "{\"Enable\":true,",
                                    oldText + "{}",
                                    oldText + "garbage",
                                    oldText + std::string(1, '\0') + "garbage" };
    for (const auto &text : invalid)
    {
        assert(ConfigFile_NS::write_atomic(path, text) == 0);
        assert(!ConfigFile_NS::read_json(path));
    }
    assert(ConfigFile_NS::write_atomic(path, oldText + "\n \t") == 0);
    assert(ConfigFile_NS::read_json(path));
    assert(::chmod(path.c_str(), 0640) == 0);

    const Fault failures[] = { WRITE_FAIL, FILE_SYNC_FAIL, RENAME_FAIL, DIR_SYNC_FAIL };
    for (Fault failure : failures)
    {
        fault = failure;
        assert(ConfigFile_NS::write_atomic(path, newText) == -1);
        fault = NONE;
        ConfigFile_NS::JsonPtr root = ConfigFile_NS::read_json(path);
        assert(root);
        const bool enabled = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root.get(), "Enable"));
        /* 目录同步失败发生在替换之后；其余失败必须保住原文件。 */
        assert(enabled == (failure != DIR_SYNC_FAIL));
        assert(ConfigFile_NS::write_atomic(path, oldText) == 0);
        root = ConfigFile_NS::read_json(path);
        assert(root && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root.get(), "Enable")));
    }

    fault = INTERRUPT_THEN_SHORT_WRITE;
    assert(ConfigFile_NS::write_atomic(path, newText) == 0);
    fault = NONE;
    ConfigFile_NS::JsonPtr root = ConfigFile_NS::read_json(path);
    assert(root && cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(root.get(), "Enable")));
    struct stat st;
    assert(::stat(path.c_str(), &st) == 0 && (st.st_mode & 0777) == 0640);

    DIR *dir = ::opendir(directory);
    assert(dir);
    while (dirent *entry = ::readdir(dir))
    {
        assert(std::string(entry->d_name).find(".tmp.") == std::string::npos);
    }
    assert(::closedir(dir) == 0);
    assert(::unlink(path.c_str()) == 0);
    assert(::rmdir(directory) == 0);
    std::puts("配置JSON读取、短写重试、保存失败和文件恢复检查通过");
}
