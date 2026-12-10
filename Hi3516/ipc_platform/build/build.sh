#!/bin/bash

# 获取配置文件所在目录
CUR_PATH=$(dirname "$(realpath "${BASH_SOURCE[0]}")")
echo "${CUR_PATH}"
#导入环境配置
# shellcheck source=ipc_platform/build/path.conf
source "${CUR_PATH}"/path.conf
# shellcheck source=ipc_platform/build/help.conf
source "${CUR_PATH}"/help.conf

# 命令失败时立即退出
set -e

# 使用getopt来处理长选项
# :前面的需要带参数, 没有的不需要带参数
# 语言类型选项已废弃（2026-11-23）：默认中文，语言切换走网页 4009 运行时配置。
# 原 getopt 串含 lang:, 与 all-lang 选项，如需恢复：
# -l target:,build:,device:,sensor:,project:,packet_type:,extra:,version:,lang:,clean,all,help,strip,packet,img,autofile,all-focal,all-project,all-lang,batch-itc-models,daily,copyright
if ! ARGS=$(getopt -o m:b:s:d:e:v:t:cahpi -l target:,build:,device:,sensor:,project:,packet_type:,extra:,version:,clean,all,help,strip,packet,img,autofile,all-focal,all-project,batch-itc-models,daily,copyright -n "$0" -- "$@"); then
    error "选项和参数解析失败"
    error "查看帮助说明：./build.sh -h/--help"
    exit 1
fi
eval set -- "$ARGS"

# 单个编译
MAKE_MODE=false
# 要单个编译名称
MAKE_NAME=""
# 全部编译
MAKE_ALL_MODE=false
# 帮助
HELP_MODE=false
# 清空
CLEAN_MODE=false
# 打升级包
PACKET_MODE=false
# 打升级包类型 all、app、model
PACKET_TYPE="all"
# 打固件包
IMAGE_MODE=false
# 编译模式
BUILD_MODE="Release"
# 额外参数
EXTRA_PARAM=""
# 软件版本
VERSION_NUM=""
# 增加型号定义的cmake参数
# BUILD_DEVICE_TYPE="-DDEVICE_TYPE=Hi3516_IPC"
# 是否设置了设备型号
DEVICE_MODE=false
# 是否设置了镜头型号
SENSOR_MODE=false
# 是否设置了项目类型
PROJECT_MODE=false
# 设备型号
# DEVICE_TYPE=""
# 裁剪bin文件
STRIP_MODE=false
# 是否自动摆渡
AUTOFILE_MODE=false
# 是否执行过 set 操作
DID_SET=false
# 是否打包当前 sensor 前缀下的所有焦距
ALL_FOCAL_MODE=false
# 是否打包所有项目类型
ALL_PROJECT_MODE=false
# 是否打包所有语言类型（语言选项已废弃，默认中文，切换走 4009 运行时配置）
# ALL_LANG_MODE=false
# 是否通过 --lang 显式指定语言（与 --all-lang 互斥）
# LANG_SET=false
# --lang 的参数值（互斥校验通过后再写入本地文件）
# LANG_ARG=""
# 是否追加日期序号后缀（小迭代构建）
DAILY_MODE=false
# 是否启用软著打包模式
COPYRIGHT_MODE=false
# 语言类型由 path.conf 提供：本地文件(language.txt)或默认"中英文"
# LANGUAGE_TYPE=""

# 解析选项
while true; do
    case "$1" in
    -m | --target) # -m 单个编译
        MAKE_MODE=true
        MAKE_NAME="$2"
        shift 2 # 移除命令行参数
        ;;
    -b | --build) # -b 编译模式
        BUILD_MODE="$2"
        shift 2
        ;;
    -d | --device) # -d 设置设备型号
        DEVICE_MODE=true
        DEVICE_TYPE="$2"
        shift 2
        ;;
    -s | --sensor) # -s 设置镜头型号
        SENSOR_MODE=true
        SENSOR_TYPE="$2"
        shift 2
        ;;
    --project) # --project 设置项目类型
        PROJECT_MODE=true
        PROJECT_TYPE="$2"
        shift 2
        ;;
    -e | --extra) # -e 额外参数
        EXTRA_PARAM="$2"
        shift 2
        ;;
    -v | --version) # 设置软件版本
        VERSION_NUM="$2"
        shift 2
        ;;
    -c | --clean) # -c 清空模式
        CLEAN_MODE=true
        shift
        ;;
    --strip) # --strip 裁剪bin文件
        STRIP_MODE=true
        shift
        ;;
    -p | --packet) # -p 打包升级包
        PACKET_MODE=true
        shift
        ;;
    -t | --packet_type) # 升级包类型如 app，model
        PACKET_TYPE="$2"
        shift 2
        ;;
    -i | --img) # -i 打固件包
        IMAGE_MODE=true
        shift
        ;;
    -a | --all) # -a 编译全部程序
        MAKE_ALL_MODE=true
        shift
        ;;
    -h | --help)
        HELP_MODE=true
        shift
        ;;
    --autofile)
        AUTOFILE_MODE=true
        shift
        ;;
    --all-focal)
        ALL_FOCAL_MODE=true
        shift
        ;;
    --all-project)
        ALL_PROJECT_MODE=true
        shift
        ;;
    # --all-lang) # 语言选项已废弃，默认中文，切换走 4009 运行时配置
    #     ALL_LANG_MODE=true
    #     shift
    #     ;;
    --batch-itc-models)
        BATCH_ITC_MODE=true
        shift
        ;;
    --daily) # 追加日期序号后缀（小迭代构建）
        DAILY_MODE=true
        shift
        ;;
    --copyright) # 软著模式：文件名用软著名称包裹，版本号转为软著格式
        COPYRIGHT_MODE=true
        shift
        ;;
    # --lang) # --lang 设置语言类型(中英文、外贸英文通用)，提前设置后打包自动使用（选项已废弃）
    #     # 先记录参数值，互斥校验通过后再写入本地文件，
    #     # 避免 --lang 与 --all-lang 同用时把本地配置改成脏值
    #     LANG_SET=true
    #     LANG_ARG="$2"
    #     shift 2
    #     ;;
    --)
        shift
        break
        ;;
    *)
        error "选项和参数未定义处理：$ARGS"
        exit 1
        ;;
    esac
done

# 序号快捷输入展开：-d/-s/--project 支持传 -h 列表中的编号，
# 如 -d 1 等价 -d TV-3852T；未设置的维度取本地文件值（非数字，原样通过）
# （原支持 --lang 编号展开，语言选项已废弃）
DEVICE_TYPE=$(expand_index_input "$DEVICE_TYPE" "${DEVICE_TYPES[@]}")
SENSOR_TYPE=$(expand_index_input "$SENSOR_TYPE" "${SENSOR_TYPES[@]}")
PROJECT_TYPE=$(expand_index_input "$PROJECT_TYPE" "${PROJECT_TYPES[@]}")
# if [ "$LANG_SET" = true ]; then
#     LANG_ARG=$(expand_index_input "$LANG_ARG" "${LANGUAGE_TYPES[@]}")
# fi

# --lang 指定单语言，--all-lang 展开全部语言类型，两者互斥（语言选项已废弃）
# if [ "$LANG_SET" = true ] && [ "$ALL_LANG_MODE" = true ]; then
#     error "--lang 与 --all-lang 不能同时使用：--lang 指定单一语言，--all-lang 自动展开所有语言类型"
#     exit 1
# fi

# 互斥校验通过后再写入本地语言文件（语言选项已废弃）
# if [ "$LANG_SET" = true ]; then
#     set_language_type "$LANG_ARG"
#     DID_SET=true
# fi

# 帮助说明
if [ "$HELP_MODE" = true ]; then
    display_help
    list_device_types
    list_sensor_types
    list_project_types
    # list_language_types # 语言选项已废弃，默认中文
    display_current_config
    exit 0
fi

# 删除临时文件
if [ "$CLEAN_MODE" = true ]; then
    "${CUR_PATH}"/make_process.sh -c
    # 删除本地型号文件
    rm -rf "$LOCAL_DEVICE_FILE"
    # 删除本地镜头文件
    rm -rf "$LOCAL_SENSOR_FILE"
    # 删除本地项目类型文件
    rm -rf "$LOCAL_PROJECT_FILE"
    # 删除本地语言类型文件（语言选项已废弃）
    # rm -rf "$LOCAL_LANGUAGE_FILE"
    info "成功清除所有临时文件"
    exit 0
fi

# 批量编译固定的四款 ITC 设备。
# 每个型号复用单型号的 -i 流程：先生成升级包，再生成固件包，并按需自动摆渡。
if [ "$BATCH_ITC_MODE" = true ]; then
    if [ "$DEVICE_MODE" = true ] || [ "$SENSOR_MODE" = true ] || [ "$PROJECT_MODE" = true ]; then
        error "--batch-itc-models 已内置设备、镜头和项目配置，不能同时使用 -d、-s 或 --project"
        exit 1
    fi
    if [ "$PACKET_MODE" = true ] || [ "$IMAGE_MODE" = true ] || [ "$MAKE_MODE" = true ] || [ "$MAKE_ALL_MODE" = true ]; then
        error "--batch-itc-models 已包含升级包和固件包构建，不能同时使用 -p、-i、-m 或 -a"
        exit 1
    fi
    if [ "$ALL_FOCAL_MODE" = true ] || [ "$ALL_PROJECT_MODE" = true ] || [ "$STRIP_MODE" = true ]; then
        error "--batch-itc-models 使用固定镜头和 itc 项目，不能同时使用 --all-focal、--all-project 或 --strip"
        exit 1
    fi

    BATCH_DEVICES=("TV-3852HL" "TV-3852TL" "TV-3852TLW" "TV-3852TL4G")
    BATCH_PROJECT="itc"
    BATCH_OUTPUT_LINES=()

    info "============> 开始批量编译四款 ITC 设备 <============"
    for index in "${!BATCH_DEVICES[@]}"; do
        batch_device="${BATCH_DEVICES[$index]}"
        # 镜头型号从设备镜头映射表取第一个非 sc500ai 项，避免脚本里重复维护
        batch_sensor=$(get_device_batch_sensor_type "$batch_device")
        if [ $? -ne 0 ] || [ -z "$batch_sensor" ]; then
            error "批量编译：设备 $batch_device 在镜头映射表中没有可打包的镜头（sc500ai 遗留配置不参与批量）"
            exit 1
        fi
        batch_args=(-i -d "$batch_device" -s "$batch_sensor" --project "$BATCH_PROJECT" -b "$BUILD_MODE" -t "$PACKET_TYPE")
        batch_marker=$(mktemp /tmp/build-batch-output.XXXXXX)

        if [ -n "$VERSION_NUM" ]; then
            batch_args+=(-v "$VERSION_NUM")
        fi
        if [ "$AUTOFILE_MODE" = true ]; then
            batch_args+=(--autofile)
        fi
        if [ "$DAILY_MODE" = true ]; then
            batch_args+=(--daily)
        fi
        if [ "$COPYRIGHT_MODE" = true ]; then
            batch_args+=(--copyright)
        fi

        info "============> [$((index + 1))/${#BATCH_DEVICES[@]}] ${batch_device} / ${batch_sensor} / ${BATCH_PROJECT} <============"
        if ! "${CUR_PATH}/build.sh" "${batch_args[@]}"; then
            rm -f "$batch_marker"
            error "批量编译失败: ${batch_device} / ${batch_sensor} / ${BATCH_PROJECT}"
            exit 1
        fi

         # 只记录本型号本次构建新生成或更新的文件，避免把输出目录中的历史包带入汇总。
        for output_file in "$PACK_BIN_PATH"/*; do
            if [ -f "$output_file" ] && [ "$output_file" -nt "$batch_marker" ]; then
                case "$output_file" in
                *.bin | *.tar.gz)
                    BATCH_OUTPUT_LINES+=("${batch_device}|升级包|$(basename "$output_file")")
                    ;;
                esac
            fi
        done
        for output_file in "$IMAGE_BIN_PATH"/*; do
            if [ -f "$output_file" ] && [ "$output_file" -nt "$batch_marker" ]; then
                case "$output_file" in
                *.zip)
                    BATCH_OUTPUT_LINES+=("${batch_device}|固件包|$(basename "$output_file")")
                    ;;
                esac
            fi
        done
        rm -f "$batch_marker"
    done

    info "============> 四款 ITC 设备的升级包、固件包及摆渡处理全部完成 <============"
     info "============> 本次批量编译文件名汇总 <============"
    if [ "${#BATCH_OUTPUT_LINES[@]}" -eq 0 ]; then
        warn "未在输出目录中检测到本次生成的升级包或固件包"
    else
        current_output_device=""
        for output_line in "${BATCH_OUTPUT_LINES[@]}"; do
            IFS='|' read -r output_device output_type output_name <<< "$output_line"
            if [ "$output_device" != "$current_output_device" ]; then
                info "${output_device}:"
                current_output_device="$output_device"
            fi
            echo "  [${output_type}] ${output_name}" >&2
        done
    fi
    info "============> 批量编译文件名汇总结束 <============"
    exit 0
fi


# 设置设备型号与镜头型号
# -d 与 -s 一起或单独设置时，先完成单项与组合校验，全部合法后再写本地文件，
# 避免非法组合写一半（设备已更新、镜头还是旧值）留下脏配置；
# 单独设置时，未设置的维度取本地文件现值（path.conf 已读入对应变量）
if [ "$DEVICE_MODE" = true ] || [ "$SENSOR_MODE" = true ]; then
    if [ "$DEVICE_MODE" = true ]; then
        check_device_type "$DEVICE_TYPE" || exit 1
    fi
    if [ "$SENSOR_MODE" = true ]; then
        check_sensor_type "$SENSOR_TYPE" || exit 1
    fi
    # 设备与镜头都有值时校验组合；首次配置另一维度为空，跳过组合校验
    if [ -n "$DEVICE_TYPE" ] && [ -n "$SENSOR_TYPE" ]; then
        check_device_sensor_pair "$DEVICE_TYPE" "$SENSOR_TYPE" || exit 1
    fi

    # 校验全部通过，写入本地文件
    if [ "$DEVICE_MODE" = true ]; then
        write_device_type "$DEVICE_TYPE"
        DID_SET=true
    fi
    if [ "$SENSOR_MODE" = true ]; then
        write_sensor_type "$SENSOR_TYPE"
        DID_SET=true
    fi
fi

# 按设备型号切换 hi3516cv610 固件仓库分支
# TV-3852TL4G、TV-3852TLW 使用对应专属分支，TV-3852TL/TV-3852HL 共用 TV-3852TL 分支，
# 其他型号统一使用 TV-3852T 分支；固件仓库不存在时告警跳过（本地开发机未克隆固件仓库）
# git 操作放在子 shell 中：失败时不把主脚本工作目录留在固件仓库里
# if [ "$DEVICE_MODE" = true ]; then
#     FIRMWARE_PATH="${PROJECT_ROOT_PATH}/hi3516cv610"
#     if [[ -d "$FIRMWARE_PATH" ]]; then
#         info "检查固件分支..."
#         (
#             cd "$FIRMWARE_PATH" || exit 1

#             # 确定目标分支
#             case "$DEVICE_TYPE" in
#             TV-3852TL4G)
#                 TARGET_BRANCH="TV-3852TL4G-00S"
#                 ;;
#             TV-3852TLW)
#                 TARGET_BRANCH="TV-3852TLW-00S"
#                 ;;
#             TV-3852TL)
#                 TARGET_BRANCH="TV-3852TL"
#                 ;;
#             TV-3852HL)
#                 TARGET_BRANCH="TV-3852TL"
#                 ;;
#             *)
#                 TARGET_BRANCH="TV-3852T"
#                 ;;
#             esac

#             # 获取远程源名称（取第一个）
#             REMOTE_NAME=$(git remote | head -n1)
#             if [[ -z "$REMOTE_NAME" ]]; then
#                 error "hi3516cv610 仓库未配置远程源"
#                 exit 1
#             fi

#             # 获取当前分支名
#             CURRENT_BRANCH=$(git symbolic-ref --short HEAD 2>/dev/null || echo "")

#             if [[ "$CURRENT_BRANCH" != "$TARGET_BRANCH" ]]; then
#                 info "当前分支为 '$CURRENT_BRANCH'，需要切换到 '$TARGET_BRANCH'"

#                 # 检查本地分支是否存在
#                 if ! git show-ref --verify --quiet "refs/heads/${TARGET_BRANCH}"; then
#                     info "本地分支 '$TARGET_BRANCH' 不存在，从远程创建..."

#                     # 检查远程分支是否存在
#                     if ! git show-ref --verify --quiet "refs/remotes/${REMOTE_NAME}/${TARGET_BRANCH}"; then
#                         error "远程分支 '${REMOTE_NAME}/${TARGET_BRANCH}' 不存在，请先在固件仓库创建"
#                         exit 1
#                     fi

#                     # 创建本地分支并跟踪远程分支
#                     git branch --track "$TARGET_BRANCH" "${REMOTE_NAME}/${TARGET_BRANCH}"
#                     info "已创建本地分支 '$TARGET_BRANCH' 并跟踪 '${REMOTE_NAME}/${TARGET_BRANCH}'"
#                 fi

#                 # 切换分支并拉取最新代码（显式指定远程和分支，
#                 # 本地已存在的分支可能没有 upstream 跟踪，裸 git pull 会失败）
#                 git checkout "$TARGET_BRANCH"
#                 git pull "$REMOTE_NAME" "$TARGET_BRANCH"
#                 info "已切换到分支 '$TARGET_BRANCH' 并更新代码"
#             else
#                 info "当前已在分支 '$TARGET_BRANCH' 上，拉取最新代码..."
#                 git pull "$REMOTE_NAME" "$TARGET_BRANCH"
#             fi
#         )
#     else
#         warn "固件目录不存在: $FIRMWARE_PATH，跳过分支切换"
#     fi
# fi

# 生成项目类型
if [ "$PROJECT_MODE" = true ]; then
    set_project_type "$PROJECT_TYPE"
    DID_SET=true
fi

# 裁剪bin文件的调试信息
if [ "$STRIP_MODE" = true ]; then
    info "裁剪bin文件的调试信息" $LINENO
    # 直接传入型号参数
    ./make_strip.sh "$DEVICE_TYPE"
    DID_SET=true
fi

# 如果只做配置设置，则直接退出；打包升级包或固件时沿用 set_* 结果继续执行
if [ "$DID_SET" = true ] && [ "$PACKET_MODE" = false ] && [ "$IMAGE_MODE" = false ]; then
    exit 0
fi

# 判断是否存在本地设备型号文件
check_device_file
# 判断是否存在本地镜头型号文件
check_sensor_file
# 判断是否存在本地项目类型文件
check_project_file
# 检查编译类型是否有效的函数
check_buile_type "$BUILD_MODE"

# 检查语言类型（语言选项已废弃，语言固定中文）
# check_language_type "$LANGUAGE_TYPE"

# 组合打包时实际使用的镜头型号列表
PACKAGE_SENSOR_TYPES=()
# 组合打包时实际使用的项目类型列表
PACKAGE_PROJECT_TYPES=()
# 组合打包时实际使用的语言类型列表
PACKAGE_LANGUAGE_TYPES=()
# 本次成功生成的升级包文件列表
PACKET_OUTPUT_FILES=()
# 本次成功生成的固件包文件列表
IMAGE_OUTPUT_FILES=()

# ============================================================
# 函数：根据镜头型号生成包名中的镜头标识
# 参数：$1 - 镜头型号
# 输出：用于包名的镜头标识（533hai 取焦距，f2_8mm 显示为 f2.8mm）
# ============================================================
get_package_sensor_name() {
    local sensor_type=$1

    if [[ "$sensor_type" == *"533hai"* && "$sensor_type" =~ (f[0-9_]+mm) ]]; then
        normalize_focal_label "${BASH_REMATCH[1]}"
        return 0
    fi

    echo "$sensor_type"
}

# ============================================================
# 函数：根据升级包类型生成包名类型标识
# 参数：$1 - 升级包类型
# 输出：用于升级包名的类型标识
# ============================================================
get_packet_type_label() {
    local packet_type=$1

    case "$packet_type" in
    all)
        echo ""
        ;;
    app)
        echo "-APP"
        ;;
    model)
        echo "-MODEL"
        ;;
    lib)
        echo "-LIB"
        ;;
    custom)
        echo "-CUSTOM"
        ;;
    script)
        echo "-SCRIPT"
        ;;
    *)
        error "不支持的升级包类型: $packet_type"
        exit 1
        ;;
    esac
}

# ============================================================
# 函数：记录单次升级包输出文件
# 参数：$1 - 镜头型号；$2 - 项目类型；$3 - 语言类型
# ============================================================
record_packet_outputs() {
    local sensor_type=$1
    local project_type=$2
    local language_type=$3
    local chip_type="Hi3516CV610-20S"
    local software_type="升级包"
    local sensor_name
    local version_label
    local type_label
    local software_name

    sensor_name=$(get_package_sensor_name "$sensor_type")
    version_label=$(convert_version_to_short "$VERSION_NUM")
    type_label=$(get_packet_type_label "$PACKET_TYPE")
    software_name="${DEVICE_TYPE}-${chip_type}-${sensor_name}${type_label}-${version_label}-${language_type}-${software_type}-${project_type}"

    # 软著模式：用软著前缀包裹文件名
    if [ "$COPYRIGHT_MODE" = true ]; then
        software_name="${COPYRIGHT_PREFIX}(${software_name})"
    fi

    if [ -f "$PACK_BIN_PATH/${software_name}.bin" ]; then
        PACKET_OUTPUT_FILES+=("$PACK_BIN_PATH/${software_name}.bin")
    fi
    if [ -f "$PACK_BIN_PATH/${software_name}.tar.gz" ]; then
        PACKET_OUTPUT_FILES+=("$PACK_BIN_PATH/${software_name}.tar.gz")
    fi
}

# ============================================================
# 函数：记录单次固件包输出文件
# 参数：$1 - 镜头型号；$2 - 项目类型；$3 - 语言类型
# ============================================================
record_image_outputs() {
    local sensor_type=$1
    local project_type=$2
    local language_type=$3
    local chip_type="Hi3516CV610-20S"
    local software_type="固件包"
    local sensor_name
    local version_label
    local software_name

    sensor_name=$(get_package_sensor_name "$sensor_type")
    version_label=$(convert_version_to_short "$VERSION_NUM")
    software_name="${DEVICE_TYPE}-${chip_type}-${sensor_name}-${version_label}-${language_type}-${software_type}-${project_type}"

    # 软著模式：用软著前缀包裹文件名
    if [ "$COPYRIGHT_MODE" = true ]; then
        software_name="${COPYRIGHT_PREFIX}(${software_name})"
    fi

    if [ -f "$IMAGE_BIN_PATH/${software_name}.zip" ]; then
        IMAGE_OUTPUT_FILES+=("$IMAGE_BIN_PATH/${software_name}.zip")
    fi
}

# ============================================================
# 函数：打印本次打包输出文件汇总
# 说明：在批量打包结束后统一展示升级包与固件包路径
# ============================================================
print_generated_outputs() {
    local output_file

    info "============> 本次打包生成文件汇总 <============"

    if [ "${#PACKET_OUTPUT_FILES[@]}" -gt 0 ]; then
        info "升级包文件:"
        for output_file in "${PACKET_OUTPUT_FILES[@]}"; do
            echo "  $output_file" >&2
        done
    fi

    if [ "${#IMAGE_OUTPUT_FILES[@]}" -gt 0 ]; then
        info "固件包文件:"
        for output_file in "${IMAGE_OUTPUT_FILES[@]}"; do
            echo "  $output_file" >&2
        done
    fi

    info "============> 文件汇总结束 <============"
}

# ============================================================
# 函数：生成组合打包列表
# 说明：根据 --all-focal、--all-project、--all-lang 展开
#       镜头、项目类型、语言类型三个维度
# ============================================================
prepare_package_matrix() {
    local device_sensors
    local sensor_type_item

    check_device_type "$DEVICE_TYPE" || exit 1
    check_sensor_type "$SENSOR_TYPE" || exit 1
    check_project_type "$PROJECT_TYPE" || exit 1
    # 所有打包路径统一校验设备-镜头组合，
    # 覆盖不带 -d/-s 直接读本地文件的场景
    check_device_sensor_pair "$DEVICE_TYPE" "$SENSOR_TYPE" || exit 1

    PACKAGE_SENSOR_TYPES=("$SENSOR_TYPE")
    if [ "$ALL_FOCAL_MODE" = true ]; then
        # sc500ai 为遗留配置，只允许 TV-3852T 手动单打，不参与焦距展开
        if is_legacy_sensor "$SENSOR_TYPE"; then
            error "镜头 $SENSOR_TYPE 为遗留配置，仅支持 TV-3852T 手动单独打包，不能使用 --all-focal"
            exit 1
        fi

        # 从设备镜头映射表展开该型号支持的全部镜头（排除 sc500ai 遗留项）
        device_sensors=$(get_device_sensor_types "$DEVICE_TYPE")
        if [ $? -ne 0 ] || [ -z "$device_sensors" ]; then
            error "设备型号 $DEVICE_TYPE 未配置镜头映射表，无法使用 --all-focal"
            exit 1
        fi

        PACKAGE_SENSOR_TYPES=()
        for sensor_type_item in $device_sensors; do
            if is_legacy_sensor "$sensor_type_item"; then
                continue
            fi
            PACKAGE_SENSOR_TYPES+=("$sensor_type_item")
        done

        info "--all-focal: 设备 $DEVICE_TYPE 将打包 ${#PACKAGE_SENSOR_TYPES[@]} 个镜头: ${PACKAGE_SENSOR_TYPES[*]}"
    fi

    PACKAGE_PROJECT_TYPES=("$PROJECT_TYPE")
    if [ "$ALL_PROJECT_MODE" = true ]; then
        PACKAGE_PROJECT_TYPES=("${PROJECT_TYPES[@]}")
    fi

    # 包名语言段按型号取：TV-3852H/TV-3852T 为"中英文"，其他型号为"中文"
    PACKAGE_LANGUAGE_TYPES=("$(get_package_language_by_device "$DEVICE_TYPE")")
    # if [ "$ALL_LANG_MODE" = true ]; then # 语言选项已废弃，语言固定中文
    #     PACKAGE_LANGUAGE_TYPES=("${LANGUAGE_TYPES[@]}")
    #     info "--all-lang: 将打包 ${#PACKAGE_LANGUAGE_TYPES[@]} 种语言: ${PACKAGE_LANGUAGE_TYPES[*]}"
    # fi
}

# ============================================================
# 函数：执行单个升级包打包
# 参数：$1 - 镜头型号；$2 - 项目类型；$3 - 语言类型
# 说明：语言类型固定中文（选项已废弃），仅用于包名与日志展示；
#       下层 make_packet.sh 不再接收 --lang
# ============================================================
run_make_packet() {
    local sensor_type=$1
    local project_type=$2
    local language_type=$3

    (
        cd "$BUILD_ROOT_PATH"/pack/
        info "============> 打包升级包: ${sensor_type} / ${project_type} / ${language_type} <============"
        make_packet_args=(--version "$VERSION_NUM" -d "$DEVICE_TYPE" -s "$sensor_type" -b "$BUILD_MODE" -t "$PACKET_TYPE" --project "$project_type")

        if [ "$AUTOFILE_MODE" = true ]; then
            make_packet_args+=(--autofile)
        fi
        if [ "$COPYRIGHT_MODE" = true ]; then
            make_packet_args+=(--copyright)
        fi
        echo "${make_packet_args[@]}"
        if ! ./make_packet.sh "${make_packet_args[@]}"; then
            error "升级包编译失败: ${sensor_type} / ${project_type} / ${language_type}"
            exit 1
        fi
        info "打包升级包成功: ${sensor_type} / ${project_type} / ${language_type}, 执行文件生成在[$OUTPUT_DIR_NAME/packet]"
    )
    record_packet_outputs "$sensor_type" "$project_type" "$language_type"
}

# ============================================================
# 函数：执行单个固件打包
# 参数：$1 - 镜头型号；$2 - 项目类型；$3 - 语言类型
# 说明：语言类型固定中文（选项已废弃），仅用于包名与日志展示；
#       下层 make_image.sh 不再接收 --lang
# ============================================================
run_make_image() {
    local sensor_type=$1
    local project_type=$2
    local language_type=$3

    (
        cd "$BUILD_ROOT_PATH"/image/
        info "============> 打包固件: ${sensor_type} / ${project_type} / ${language_type} <============"
        make_image_args=(--version "$VERSION_NUM" -d "$DEVICE_TYPE" -s "$sensor_type" --project "$project_type")

        if [ "$AUTOFILE_MODE" = true ]; then
            make_image_args+=(--autofile)
        fi
        if [ "$COPYRIGHT_MODE" = true ]; then
            make_image_args+=(--copyright)
        fi
        echo "${make_image_args[@]}"
        if ! ./make_image.sh "${make_image_args[@]}"; then
            error "打包固件失败: ${sensor_type} / ${project_type} / ${language_type}"
            exit 1
        fi
        info "打包固件成功: ${sensor_type} / ${project_type} / ${language_type}, 执行文件生成在[$OUTPUT_DIR_NAME/image]"
    )
    record_image_outputs "$sensor_type" "$project_type" "$language_type"
}

# ============================================================
# 函数：按组合打包升级包
# 说明：支持 --all-focal、--all-project、--all-lang 同时展开
# ============================================================
run_packet_matrix() {
    local sensor_type
    local project_type
    local language_type

    prepare_package_matrix
    for sensor_type in "${PACKAGE_SENSOR_TYPES[@]}"; do
        for project_type in "${PACKAGE_PROJECT_TYPES[@]}"; do
            for language_type in "${PACKAGE_LANGUAGE_TYPES[@]}"; do
                run_make_packet "$sensor_type" "$project_type" "$language_type"
            done
        done
    done
    print_generated_outputs
}

# ============================================================
# 函数：按组合打包固件
# 说明：每个组合先生成升级内容，再生成对应固件；
#       支持 --all-focal、--all-project、--all-lang 同时展开
# ============================================================
run_image_matrix() {
    local sensor_type
    local project_type
    local language_type

    prepare_package_matrix
    for sensor_type in "${PACKAGE_SENSOR_TYPES[@]}"; do
        for project_type in "${PACKAGE_PROJECT_TYPES[@]}"; do
            for language_type in "${PACKAGE_LANGUAGE_TYPES[@]}"; do
                run_make_packet "$sensor_type" "$project_type" "$language_type"
                run_make_image "$sensor_type" "$project_type" "$language_type"
            done
        done
    done
    print_generated_outputs
}

# 打包升级包
if [ "$PACKET_MODE" = true ]; then
    info "============> 打包升级包前，先生成版本号 <============"
    # 版本号优先级：-v 手动指定 > 自动从 share_define.h 提取
    if [ -z "$VERSION_NUM" ]; then
        if ! resolve_version "$DAILY_MODE" "$COPYRIGHT_MODE"; then
            error "版本号自动提取失败，请使用 -v 手动指定版本号"
            exit 1
        fi
    else
        info "============> 使用手动指定版本号: $VERSION_NUM <============"
    fi
    run_packet_matrix
    exit 0
fi

# 打包固件
if [ "$IMAGE_MODE" = true ]; then
    info "============> 编译固件包前，先生成版本号 <============"
    # 版本号优先级：-v 手动指定 > 自动从 share_define.h 提取
    if [ -z "$VERSION_NUM" ]; then
        if ! resolve_version "$DAILY_MODE" "$COPYRIGHT_MODE"; then
            error "版本号自动提取失败，请使用 -v 手动指定版本号"
            exit 1
        fi
    else
        info "============> 使用手动指定版本号: $VERSION_NUM <============"
    fi
    run_image_matrix
    exit 0
fi

make_process_args=(-b "$BUILD_MODE" -e "$EXTRA_PARAM")
if [ "$AUTOFILE_MODE" = true ]; then
    make_process_args+=(--autofile)
fi
echo "${make_process_args[@]}"

# 编译程序
if [ "$MAKE_MODE" = true ]; then
    info "============> 程序编译 <============" $LINENO
    # set_version
    make_process_args+=(-m "$MAKE_NAME")
    if ! "${CUR_PATH}"/make_process.sh "${make_process_args[@]}"; then
        error "程序编译失败" $LINENO
        exit 1
    fi

    #裁剪掉调试信息
    #./make_strip.sh

    exit 0
fi

# 编译全部程序
if [ "$MAKE_ALL_MODE" = true ]; then
    info "============> 程序全部编译 <============" $LINENO
    # set_version
    if ! "${CUR_PATH}"/make_process.sh "${make_process_args[@]}"; then
        error "程序编译失败" $LINENO
        exit 1
    fi

    #裁剪掉调试信息
    #./make_strip.sh
    exit 0
fi

error "参数处理未定义 $0 $*"
exit 1
