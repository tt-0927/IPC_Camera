#!/usr/bin/env python3
"""把一个型号的所有 .aemp 打成单个模型集合包（.bin），供平台按 Range 下载成员。

容器格式：
  0   magic "AMOD"       4 字节
  4   format_version     u16
  6   manifest_size      u32（大端）
  10  manifest JSON      manifest_size 字节，无填充
  10+manifest_size 起   依次拼接各 .aemp 成员

manifest 里每个模型记录绝对偏移、密文大小/哈希、明文大小/哈希。
成员紧跟在 manifest 之后，偏移按实际 manifest 长度计算。

用法：
  python3 pack_container.py --aemp-dir /tmp/aemp --device TV-3852T \
      --version V1.10 --out TV-3852T-models-V1.10.bin
"""

import argparse
import hashlib
import json
import struct
import sys

import aemp_format

MAGIC = b"AMOD"
FORMAT_VERSION = 1
# manifest 上限只防异常包占用内存，正常型号远小于此值
MANIFEST_MAX = 1024 * 1024
HEADER_SIZE = 10


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    parser = argparse.ArgumentParser(description="打包型号模型集合包")
    parser.add_argument("--aemp-dir", required=True, help="存放 <model_id>.aemp 的目录")
    parser.add_argument("--device", required=True, help="型号，例如 TV-3852T")
    parser.add_argument("--version", default="V1.0", help="容器版本")
    parser.add_argument("--out", required=True, help="输出 .bin 路径")
    args = parser.parse_args()

    import os
    names = sorted(name for name in os.listdir(args.aemp_dir) if name.endswith(".aemp"))
    if not names:
        raise SystemExit("目录里没有 .aemp：%s" % args.aemp_dir)

    entries = []
    for name in names:
        path = os.path.join(args.aemp_dir, name)
        header = aemp_format.read_header_file(path)
        data = open(path, "rb").read()
        if header["model_id"] + ".aemp" != name:
            raise SystemExit("文件名与包头 model_id 不一致：%s / %s" % (name, header["model_id"]))
        entries.append({
            "model_id": header["model_id"],
            "cipher_size": len(data),
            "cipher_sha256": sha256_file(path),
            "plain_size": header["plain_size"],
            "plain_sha256": header["plain_sha256"],
            "data": data,
        })

    # manifest 记录成员的绝对偏移，而偏移起点取决于 manifest 自身长度，
    # 迭代到长度稳定；通常两次即可收敛
    member_start = HEADER_SIZE
    for _ in range(10):
        models = []
        offset = member_start
        for entry in entries:
            models.append({
                "model_id": entry["model_id"],
                "offset": offset,
                "cipher_size": entry["cipher_size"],
                "cipher_sha256": entry["cipher_sha256"],
                "plain_size": entry["plain_size"],
                "plain_sha256": entry["plain_sha256"],
            })
            offset += entry["cipher_size"]
        manifest = {
            "format_version": 1,
            "device_type": args.device,
            "container_version": args.version,
            "models": models,
        }
        manifest_bytes = json.dumps(manifest, ensure_ascii=False, separators=(",", ":")).encode()
        if len(manifest_bytes) > MANIFEST_MAX:
            raise SystemExit("manifest 超过 %d 字节：%d" % (MANIFEST_MAX, len(manifest_bytes)))
        new_start = HEADER_SIZE + len(manifest_bytes)
        if new_start == member_start:
            break
        member_start = new_start
    else:
        raise SystemExit("manifest 偏移迭代未收敛")

    with open(args.out, "wb") as out:
        out.write(MAGIC)
        out.write(struct.pack(">H", FORMAT_VERSION))
        out.write(struct.pack(">I", len(manifest_bytes)))
        out.write(manifest_bytes)
        for entry in entries:
            out.write(entry["data"])

    total = HEADER_SIZE + len(manifest_bytes) + sum(entry["cipher_size"] for entry in entries)
    print("已生成 %s：%d 个模型，manifest %d 字节，成员起始 %d，总大小 %d" %
          (args.out, len(models), len(manifest_bytes), member_start, total))
    for item in models:
        print("  %s offset=%d cipher=%d plain=%d" %
              (item["model_id"], item["offset"], item["cipher_size"], item["plain_size"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
