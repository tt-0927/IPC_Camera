#!/usr/bin/env bash
# 解密器主机测试。默认用主机 g++ + 主机 libcrypto；--cross <g++> 用交叉工具链
# 编出可在板上跑的版本（步骤 3 在板端跑同一组用例）。
set -euo pipefail

test_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd -- "$test_dir/../../../../.." && pwd)
aemp_dir="$repo_root/share/ipc_share/encrypt/aemp"
tools_dir="$repo_root/share/ipc_share/tools/algo_model"
openssl_inc="$repo_root/ipc_platform/lib/openssl/include"

cxx=${CXX:-g++}
link_flags=(-l:libcrypto.so.3)
build_only=0
out_dir=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --cross)
            [[ $# -ge 2 ]] || { echo "--cross 需要 g++ 路径" >&2; exit 2; }
            cxx=$2
            link_flags=(-L"$repo_root/ipc_platform/lib/openssl/lib" -l:libcrypto.so.3)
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
    build=$(mktemp -d /tmp/aemp-host-tests.XXXXXX)
    trap 'rm -rf -- "$build"' EXIT
fi

key=$(head -c 32 /dev/urandom | od -An -tx1 | tr -d ' \n')
export AEMP_TEST_KEY="$key"
cat >"$build/aemp_keys.generated.h" <<EOF
#pragma once
#define AEMP_KEY_VERSION 1
#define AEMP_KEY_HEX "$key"
#define AEMP_PREV_KEY_VERSION 0
#define AEMP_PREV_KEY_HEX ""
EOF

python3 "$test_dir/make_fixtures.py" "$build" "$tools_dir" >/dev/null

printf '%s\n' "$key" >"$build/algo_model.key"
echo 1 >"$build/algo_model.version"
python3 "$tools_dir/pack_model.py" --plain "$build/plain.bin" --model-id modelA \
    --key-file "$build/algo_model.key" --out "$build/packed.aemp" >/dev/null

"$cxx" -std=c++11 -Wall -Wextra -Werror -DCAP_ALGO_MODEL=1 \
    -I"$build" -I"$test_dir" -I"$aemp_dir" -I"$tools_dir" -I"$openssl_inc" \
    "$test_dir/host_driver.cpp" "$aemp_dir/aemp_crypt.cpp" "$aemp_dir/aemp_decryptor.cpp" \
    "${link_flags[@]}" -o "$build/host_driver"

if [[ $build_only == 1 ]]; then
    echo "解密器测试已编译（未执行）：$build/host_driver"
    echo "上板运行：$build/host_driver $build/plain.bin $build $build/packed.aemp"
else
    "$build/host_driver" "$build/plain.bin" "$build" "$build/packed.aemp"
fi
