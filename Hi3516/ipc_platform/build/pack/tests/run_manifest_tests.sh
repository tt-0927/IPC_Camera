#!/bin/bash
# 只加载真实打包函数，在临时目录验证，不读取或修改本地型号配置。
set -euo pipefail

PACK_TEST_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
PACK_TEST_TMP=$(mktemp -d)
trap 'rm -rf "$PACK_TEST_TMP"' EXIT

python3 - "$PACK_TEST_DIR/make_packet.sh" "$PACK_TEST_TMP/functions.sh" <<'PY'
from pathlib import Path
import re
import sys

text = Path(sys.argv[1]).read_text()
functions = re.findall(r"^[A-Za-z_][A-Za-z_0-9]*\(\) \{\n.*?^\}", text, re.M | re.S)
dispatch = re.search(r'^case "\$PACKET_TYPE" in\n.*?^esac$', text, re.M | re.S)
default = re.search(r'^WEB_MANIFEST_MODE=.*$', text, re.M)
assert functions and dispatch and default
Path(sys.argv[2]).write_text("\n\n".join(functions) + "\n" + default.group() +
                            "\ndispatch_packet() {\n" + dispatch.group() + "\n}\n")
PY
source "$PACK_TEST_DIR/../log.conf"
source "$PACK_TEST_TMP/functions.sh"

# 这些拷贝与本测试无关，避免测试触发固件编译或读取真实产品资源。
copy_config_files() { :; }
copy_executable_files() { printf 'program' > "$UPGRADE_PATH/opt/cam/bin/operation"; }
copy_cert_files() { :; }
copy_tool_files() { :; }
copy_shell_files() { :; }
copy_system_scripts() { :; }
copy_model_files() { printf 'model' > "$UPGRADE_PATH/opt/cam/model/model.bin"; }
copy_lib_files() { printf 'library' > "$UPGRADE_PATH/opt/cam/lib/libtest.so"; }

make_fixture() {
    local case_name=$1
    UPGRADE_PATH="$PACK_TEST_TMP/$case_name/package"
    THIRD_PARTY_PATH="$PACK_TEST_TMP/$case_name/source"
    ETC_PATH="$PACK_TEST_TMP/$case_name/etc"
    FONT_PATH="$THIRD_PARTY_PATH/dotfont"
    NGINX_PATH="$THIRD_PARTY_PATH/nginx"
    RUN_PATH=/opt/cam
    PROJECT_TYPE=itc
    VERSION_NUM=Vtest
    DEVICE_STAMP=TV-test
    WEB_MANIFEST_MODE=none
    create_upgrade_directories
    mkdir -p "$THIRD_PARTY_PATH/html/.assets" "$FONT_PATH" "$ETC_PATH/init.d"
    printf 'entry' > "$THIRD_PARTY_PATH/html/index.html"
    printf 'asset' > "$THIRD_PARTY_PATH/html/.assets/hidden.js"
    printf 'license' > "$THIRD_PARTY_PATH/softwareLicense.txt"
    printf 'font' > "$FONT_PATH/font.bin"
    printf '#!/bin/sh\n' > "$ETC_PATH/init.d/S90upgrade"
    cp -a "$THIRD_PARTY_PATH/html" "$THIRD_PARTY_PATH/html-中性"
    mkdir -p "$NGINX_PATH/conf" "$NGINX_PATH/sbin" "$NGINX_PATH/logs" \
        "$NGINX_PATH/cache" "$NGINX_PATH/client_body_temp" "$NGINX_PATH/proxy_cache"
    printf 'config' > "$NGINX_PATH/conf/nginx.conf"
    printf 'binary' > "$NGINX_PATH/sbin/nginx"
    touch "$NGINX_PATH/logs/error.log" "$NGINX_PATH/nginx.lock.accept" \
        "$NGINX_PATH/nginx.pid" "$NGINX_PATH/cache/data" \
        "$NGINX_PATH/client_body_temp/data" "$NGINX_PATH/proxy_cache/data"
}

for packet in all app model lib custom script; do
    set +e
    (
        set -e
        make_fixture "type-$packet"
        PACKET_TYPE=$packet
        dispatch_packet
        generate_manifest
        manifest="$UPGRADE_PATH/opt/cam/manifest/manifest_$packet.txt"
        expected=none
        if [[ $packet == all || $packet == app ]]; then
            expected=full
            [[ -f "$UPGRADE_PATH/var/www/html/.assets/hidden.js" ]]
            [[ -f "$UPGRADE_PATH/opt/cam/third-party/nginx/conf/nginx.conf" ]]
            [[ ! -e "$UPGRADE_PATH/opt/cam/third-party/nginx/logs" ]]
        fi
        head -n 1 "$manifest" | grep -q "^# META format=1 scope=$packet .* web=$expected$"
        # 废弃清理清单只在 all 包生成，局部包不得携带删除指令。
        prune="$UPGRADE_PATH/opt/cam/prune.txt"
        if [[ $packet == all ]]; then
            [[ -f "$prune" ]]
            [[ $(grep -vc '^#' "$prune") -eq 80 ]]
            ! grep -q 'svp_aicpu' "$prune"
            grep -qx 'opt/cam/lib/libRtspServer.so' "$prune"
            grep -qx 'opt/cam/lib/libss_mpi.so' "$prune"
            grep -qx 'opt/cam/lib/libbnr.so' "$prune"
            grep -qx 'opt/cam/lib/libonvif.so' "$prune"
            ! grep -q 'libsns_' "$prune"
            grep -qx 'opt/cam/third-party/ttf' "$prune"
        else
            [[ ! -e "$prune" ]]
        fi
        (cd "$UPGRADE_PATH" && grep -v '^#' "$manifest" | sha256sum -c -)
        tar -czf "$PACK_TEST_TMP/type-$packet.tar.gz" -C "$UPGRADE_PATH" .
        if tar -tzf "$PACK_TEST_TMP/type-$packet.tar.gz" | grep -E 'nginx/.*(logs/|cache/|_temp/|_cache/|\.lock|\.pid)'; then
            exit 1
        fi
        # 清理只作用于打包树，源资源不得被删除。
        [[ -f "$NGINX_PATH/nginx.lock.accept" && -f "$NGINX_PATH/logs/error.log" ]]
    ) > "$PACK_TEST_TMP/type-$packet.log" 2>&1
    case_status=$?
    set -e
    if [[ $case_status != 0 ]]; then
        cat "$PACK_TEST_TMP/type-$packet.log"
        exit 1
    fi
    printf 'PASS 包类型 %s\n' "$packet"
done

for failure in empty missing-index symlink hidden-symlink source-root-symlink destination-symlink opt-directory opt-file opt-fifo opt-dangling-link staged-opt removed-index nginx-symlink invalid-mode hash-error; do
    set +e
    (
        set -e
        make_fixture "fail-$failure"
        PACKET_TYPE=app
        case $failure in
        empty) rm -rf "$THIRD_PARTY_PATH/html"; mkdir "$THIRD_PARTY_PATH/html" ;;
        missing-index) rm "$THIRD_PARTY_PATH/html/index.html" ;;
        symlink) ln -s index.html "$THIRD_PARTY_PATH/html/link.html" ;;
        hidden-symlink) ln -s ../index.html "$THIRD_PARTY_PATH/html/.assets/link" ;;
        source-root-symlink)
            mv "$THIRD_PARTY_PATH/html" "$THIRD_PARTY_PATH/html-real"
            ln -s html-real "$THIRD_PARTY_PATH/html"
            ;;
        destination-symlink)
            rmdir "$UPGRADE_PATH/var/www/html"
            ln -s "$THIRD_PARTY_PATH/html-中性" "$UPGRADE_PATH/var/www/html"
            ;;
        opt-directory) mkdir "$THIRD_PARTY_PATH/html/opt" ;;
        opt-file) printf 'runtime-data' > "$THIRD_PARTY_PATH/html/opt" ;;
        opt-fifo) mkfifo "$THIRD_PARTY_PATH/html/opt" ;;
        opt-dangling-link) ln -s missing-runtime-data "$THIRD_PARTY_PATH/html/opt" ;;
        esac
        case $failure in
        empty|missing-index|symlink|hidden-symlink|source-root-symlink|destination-symlink|opt-directory|opt-file|opt-fifo|opt-dangling-link)
            if copy_web_files; then exit 1; fi
            [[ $WEB_MANIFEST_MODE == none ]]
            if [[ $failure == opt-* ]]; then
                [[ -e "$THIRD_PARTY_PATH/html/opt" || -L "$THIRD_PARTY_PATH/html/opt" ]]
            fi
            ;;
        *)
            copy_web_files
            case $failure in
            staged-opt) mkdir "$UPGRADE_PATH/var/www/html/opt" ;;
            removed-index) rm "$UPGRADE_PATH/var/www/html/index.html" ;;
            nginx-symlink) ln -s "$NGINX_PATH" "$UPGRADE_PATH/opt/cam/third-party/nginx" ;;
            invalid-mode) WEB_MANIFEST_MODE=invalid ;;
            hash-error)
                mkdir "$PACK_TEST_TMP/fake-bin"
                printf '#!/bin/sh\nexit 1\n' > "$PACK_TEST_TMP/fake-bin/sha256sum"
                chmod +x "$PACK_TEST_TMP/fake-bin/sha256sum"
                PATH="$PACK_TEST_TMP/fake-bin:$PATH"
                ;;
            esac
            if generate_manifest; then exit 1; fi
            [[ -f "$NGINX_PATH/nginx.lock.accept" ]]
            ;;
        esac
    ) > "$PACK_TEST_TMP/fail-$failure.log" 2>&1
    case_status=$?
    set -e
    if [[ $case_status != 0 ]]; then
        cat "$PACK_TEST_TMP/fail-$failure.log"
        exit 1
    fi
    printf 'PASS 拒绝异常 %s\n' "$failure"
done

set +e
(
    set -e
    make_fixture neutral
    PACKET_TYPE=app
    PROJECT_TYPE=中性
    printf 'neutral' > "$THIRD_PARTY_PATH/html-中性/index.html"
    copy_web_files
    generate_manifest
    [[ $(cat "$UPGRADE_PATH/var/www/html/index.html") == neutral ]]
    grep -q ' web=full$' "$UPGRADE_PATH/opt/cam/manifest/manifest_app.txt"
) > "$PACK_TEST_TMP/neutral.log" 2>&1
case_status=$?
set -e
if [[ $case_status != 0 ]]; then cat "$PACK_TEST_TMP/neutral.log"; exit 1; fi
printf 'PASS 中性网页完整声明\n'

set +e
(
    set -e
    make_fixture partial
    PACKET_TYPE=custom
    printf 'patch' > "$UPGRADE_PATH/var/www/html/patch.js"
    generate_manifest
    grep -q ' web=none$' "$UPGRADE_PATH/opt/cam/manifest/manifest_custom.txt"
) > "$PACK_TEST_TMP/partial.log" 2>&1
case_status=$?
set -e
if [[ $case_status != 0 ]]; then cat "$PACK_TEST_TMP/partial.log"; exit 1; fi
printf 'PASS 局部网页不声明完整\n'
