#!/usr/bin/env bash
# 注册表与安装事务主机测试。用 -Wl,--wrap=fsync 注入写盘失败。
# --cross <g++> 用交叉工具链编出可在板上跑的版本；--out-dir 保留产物。
set -euo pipefail

test_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd -- "$test_dir/../../../../../.." && pwd)
model_dir=$(cd -- "$test_dir/.." && pwd)
cjson_dir="$repo_root/share/ipc_share/shared_library/json/cJSON"

cxx=${CXX:-g++}
cc_cmd=${CC:-cc}
build_only=0
out_dir=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --cross)
            [[ $# -ge 2 ]] || { echo "--cross 需要 g++ 路径" >&2; exit 2; }
            cxx=$2
            cc_cmd="${cxx%g++}gcc"
            shift 2
            ;;
        --build-only)
            build_only=1
            shift
            ;;
        --out-dir)
            [[ $# -ge 2 ]] || { echo "--out-dir 需要目录" >&2; exit 2; }
            out_dir=$2
            shift 2
            ;;
        *)
            echo "用法：$0 [--cross /path/to/cross-g++] [--build-only] [--out-dir 目录]" >&2
            exit 2
            ;;
    esac
done

if [[ -n $out_dir ]]; then
    build=$out_dir
    mkdir -p "$build"
else
    build=$(mktemp -d /tmp/algo-model-host-tests.XXXXXX)
    trap 'rm -rf -- "$build"' EXIT
fi

"$cc_cmd" -c "$cjson_dir/cJSON.c" -o "$build/cJSON.o"
"$cc_cmd" -c "$repo_root/share/ipc_share/encrypt/sha256/sha256.c" -o "$build/sha256.o"

"$cxx" -std=c++11 -Wall -Wextra -Werror -DCAP_ALGO_MODEL=1 \
    -I"$model_dir" -I"$repo_root/share/ipc_share/ret" \
    -I"$repo_root/share/ipc_share/common/utils" \
    -I"$repo_root/share/ipc_share/encrypt/sha256" -I"$cjson_dir" \
    "$test_dir/host_driver.cpp" "$model_dir/model_registry.cpp" "$model_dir/model_installer.cpp" \
    "$model_dir/algorithm_state.cpp" \
    "$build/cJSON.o" "$build/sha256.o" \
    -Wl,--wrap=fsync -o "$build/host_driver_registry"

if [[ $build_only == 1 ]]; then
    echo "注册表测试已编译（未执行）：$build/host_driver_registry"
else
    "$build/host_driver_registry" "$build"
fi
