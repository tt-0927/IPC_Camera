#!/usr/bin/env bash
set -euo pipefail
upgrade_test_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
upgrade_repo_root=$(cd -- "$upgrade_test_dir/../../.." && pwd)
upgrade_test_tar=/usr/bin/tar
if [[ $# -gt 0 ]]; then
    if [[ $# != 2 || $1 != --tar ]]; then
        echo "用法：$0 [--tar /path/to/tar-or-busybox]" >&2
        exit 2
    fi
    upgrade_test_tar=$2
fi
upgrade_test_build=$(mktemp -d /tmp/upgrade-host-tests.XXXXXX)
trap 'rm -rf -- "$upgrade_test_build"' EXIT
upgrade_test_flags=(-std=c++11 -Wall -Wextra -Werror -pthread
    -I"$upgrade_test_dir/stubs" -I"$upgrade_test_dir/../manage" -I"$upgrade_test_dir/../common"
    -I"$upgrade_repo_root/share/ipc_share/ret" -I"$upgrade_repo_root/share/ipc_share/encrypt/md5"
    -I"$upgrade_repo_root/share/ipc_share/encrypt/sha256" -I"$upgrade_repo_root/share/ipc_share/shared_library/json/cJSON")
cc -c "$upgrade_repo_root/share/ipc_share/encrypt/md5/md5lib.c" -o "$upgrade_test_build/md5.o"
cc -c "$upgrade_repo_root/share/ipc_share/encrypt/sha256/sha256.c" -o "$upgrade_test_build/sha.o"
cc -c "$upgrade_repo_root/share/ipc_share/shared_library/json/cJSON/cJSON.c" -o "$upgrade_test_build/json.o"
${CXX:-c++} "${upgrade_test_flags[@]}" "$upgrade_test_dir/host_driver.cpp" \
    "$upgrade_test_dir/../manage/manifest_manage.cpp" "$upgrade_test_dir/../manage/package_manifest_reader.cpp" \
    "$upgrade_test_dir/../manage/upgrade_logic.cpp" \
    "$upgrade_test_build/md5.o" "$upgrade_test_build/sha.o" "$upgrade_test_build/json.o" \
    -Wl,--wrap=fsync -Wl,--wrap=syncfs -Wl,--wrap=unlinkat -Wl,--wrap=pread -Wl,--wrap=getmntent_r -Wl,--wrap=open -o "$upgrade_test_build/host_driver"
python3 "$upgrade_test_dir/test_upgrade.py" "$upgrade_test_build/host_driver" "$upgrade_test_tar"
