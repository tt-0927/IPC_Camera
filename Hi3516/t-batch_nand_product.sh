#!/bin/sh

NAND_PRODUCT="/home/itc/workdir/hisi/Hi3516cv610/HI16CV610SDK020/Hi3516CV610_SDK_V1.0.2.0/smp/a7_linux/source/bsp/tools/pc/nand_production/fmc_nand_ecc_product_v100/nand_product"

BASE_DIR="$(pwd)"

if [ ! -x "$NAND_PRODUCT" ]; then
    echo "错误: nand_product 不存在或不可执行: $NAND_PRODUCT"
    exit 1
fi

echo "工作目录: $BASE_DIR"
echo "nand_product: $NAND_PRODUCT"
echo

find "$BASE_DIR" -type f -path "*/firmware/Merge_images" | sort | while IFS= read -r MERGE_IMAGE
do
    PACKAGE_DIR="$(dirname "$(dirname "$MERGE_IMAGE")")"
    PACKAGE_NAME="$(basename "$PACKAGE_DIR")"
    OUT_BIN="$BASE_DIR/${PACKAGE_NAME}.bin"

    echo "========================================"
    echo "输入: $MERGE_IMAGE"
    echo "输出: $OUT_BIN"

    if [ -f "$OUT_BIN" ]; then
        echo "提示: 输出文件已存在，将覆盖: $OUT_BIN"
        rm -f "$OUT_BIN"
    fi

    "$NAND_PRODUCT" "$MERGE_IMAGE" "$OUT_BIN" 0 3 128 0 0 64 1

    RET=$?
    if [ $RET -ne 0 ]; then
        echo "失败: $PACKAGE_NAME, 返回值: $RET"
        exit $RET
    fi

    if [ ! -f "$OUT_BIN" ]; then
        echo "失败: 未生成输出文件: $OUT_BIN"
        exit 1
    fi

    echo "成功: $OUT_BIN"
done

echo
echo "全部处理完成。"
