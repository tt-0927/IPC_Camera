#!/usr/bin/env python3
"""算法模型加密包工具：明文模型 → .aemp，若干 .aemp + 清单 → 模型分发包。

加密不自己实现，直接调 `openssl enc -aes-256-ctr`，命令行同时充当独立真值。
生成后立刻用 `openssl enc -d` 解一遍并与明文 SHA-256 比对，工具本身不会产出
解不开的包。

单模型：
  python3 pack_model.py --plain det.bin --model-id det_hvf_normal \
      --key-file ipc_platform/environment/keys/algo_model.key --out det_hvf_normal.aemp

按型号出一个分发包（读 devices/<DEVICE_TYPE>.yaml）：
  python3 pack_model.py --platform hi3516_ipc --device TV-3852T \
      --key-file ipc_platform/environment/keys/algo_model.key \
      --out TV-3852T-models-1.zip
"""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

import yaml

import aemp_format

INSTALL_PREFIX = "/opt/cam/model/"


class PackError(Exception):
    pass


def fail(msg):
    raise PackError(msg)


def read_key(path, version):
    try:
        text = open(path, "r", encoding="utf-8").read().strip()
    except OSError as e:
        fail("读取密钥失败：%s（%s）" % (path, e))
    if len(text) != 64 or any(c not in "0123456789abcdefABCDEF" for c in text):
        fail("密钥文件必须是 64 个十六进制字符：%s" % path)
    if version <= 0 or version > 0xFFFF:
        fail("key_version 非法：%d" % version)
    return text.lower()


def read_version(key_dir):
    path = os.path.join(key_dir, "algo_model.version")
    try:
        return int(open(path, "r", encoding="utf-8").read().strip())
    except (OSError, ValueError):
        return 1


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def run(cmd, stdin=None):
    proc = subprocess.run(cmd, input=stdin, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if proc.returncode != 0:
        fail("命令失败：%s\n%s" % (" ".join(cmd), proc.stderr.decode("utf-8", "replace")))
    return proc.stdout


def encrypt_to_aemp(plain_path, model_id, key_hex, key_version, out_path):
    """加密一个模型并写完整个 .aemp；返回包头信息。"""
    plain_sha256 = sha256_file(plain_path)
    plain_size = os.path.getsize(plain_path)
    nonce = aemp_format.make_nonce()
    header = aemp_format.build_header(model_id, key_version, plain_size, plain_sha256, nonce)
    cipher_path = out_path + ".cipher.tmp"
    try:
        run(["openssl", "enc", "-aes-256-ctr", "-K", key_hex, "-iv", nonce.hex(),
             "-in", plain_path, "-out", cipher_path])
        if os.path.getsize(cipher_path) != plain_size:
            fail("密文长度与明文不一致：%s" % plain_path)
        # 用命令行反向解一遍，证明产物可解且与明文一致
        with open(cipher_path, "rb") as f:
            decrypted = run(["openssl", "enc", "-d", "-aes-256-ctr", "-K", key_hex,
                             "-iv", nonce.hex()], stdin=f.read())
        if hashlib.sha256(decrypted).hexdigest() != plain_sha256:
            fail("自检失败：解密结果与明文不一致（%s）" % plain_path)
        with open(out_path, "wb") as out:
            out.write(header)
            with open(cipher_path, "rb") as f:
                shutil.copyfileobj(f, out)
    finally:
        if os.path.exists(cipher_path):
            os.unlink(cipher_path)
    return {
        "id": model_id,
        "plain_size": plain_size,
        "plain_sha256": plain_sha256,
        "key_version": key_version,
        "algorithm": aemp_format.ALG_AES_256_CTR,
        "header_size": len(header),
        "nonce": nonce,
    }


def pack_one(args):
    version = args.key_version or read_version(os.path.dirname(args.key_file))
    key_hex = read_key(args.key_file, version)
    info = encrypt_to_aemp(args.plain, args.model_id, key_hex, version, args.out)
    print("已生成 %s（明文 %d 字节，密文 %d 字节）"
          % (args.out, info["plain_size"], info["plain_size"] + info["header_size"]))


def resolve_model_path(model_root, install_path):
    if not install_path.startswith(INSTALL_PREFIX):
        fail("install_path 不在 %s 下：%s" % (INSTALL_PREFIX, install_path))
    return os.path.join(model_root, install_path[len(INSTALL_PREFIX):])


def load_device_yaml(platform, device):
    path = os.path.join(platform, "algo_model_manifest", "devices", device + ".yaml")
    try:
        with open(path, "r", encoding="utf-8") as f:
            doc = yaml.safe_load(f)
    except OSError as e:
        fail("读取型号清单失败：%s（%s）" % (path, e))
    if not isinstance(doc, dict) or not isinstance(doc.get("models"), list):
        fail("型号清单格式不对：%s" % path)
    return doc


def pack_dist(args):
    key_dir = os.path.dirname(args.key_file)
    version = args.key_version if args.key_version else read_version(key_dir)
    key_hex = read_key(args.key_file, version)
    platform = os.path.abspath(args.platform)
    model_root = args.model_root or os.path.join(
        os.path.dirname(platform), "ipc_platform", "environment", "model")
    doc = load_device_yaml(platform, args.device)

    work = tempfile.mkdtemp(prefix="aemp-pack-")
    try:
        index = {
            "format_version": aemp_format.FORMAT_VERSION,
            "device_type": args.device,
            "models": [],
        }
        for model in doc["models"]:
            model_id = model.get("id")
            install_path = model.get("install_path")
            plain_path = resolve_model_path(model_root, install_path)
            if not os.path.isfile(plain_path):
                fail("模型文件不存在：%s" % plain_path)
            aemp_name = model_id + ".aemp"
            aemp_path = os.path.join(work, aemp_name)
            info = encrypt_to_aemp(plain_path, model_id, key_hex, version, aemp_path)
            cipher_size = os.path.getsize(aemp_path)
            cipher_sha256 = sha256_file(aemp_path)
            index["models"].append({
                "id": model_id,
                "display_name": model.get("display_name", model_id),
                "file": aemp_name,
                "plain_size": info["plain_size"],
                "plain_sha256": info["plain_sha256"],
                "cipher_size": cipher_size,
                "cipher_sha256": cipher_sha256,
                "key_version": version,
                "algorithm": aemp_format.ALG_AES_256_CTR,
            })
        index_path = os.path.join(work, "index.json")
        with open(index_path, "w", encoding="utf-8") as f:
            json.dump(index, f, ensure_ascii=False, indent=2)
        if args.aemp_dir:
            out_dir = os.path.abspath(args.aemp_dir)
            os.makedirs(out_dir, exist_ok=True)
            shutil.copyfile(index_path, os.path.join(out_dir, "index.json"))
            for entry in index["models"]:
                shutil.copyfile(os.path.join(work, entry["file"]), os.path.join(out_dir, entry["file"]))
            print("已生成加密模型目录 %s（型号 %s，%d 个模型）" %
                  (out_dir, args.device, len(index["models"])))
            return
        # zip store：模型本来就稠密，压缩只浪费 CPU
        with zipfile.ZipFile(args.out, "w", compression=zipfile.ZIP_STORED) as zf:
            zf.write(index_path, "index.json")
            for entry in index["models"]:
                zf.write(os.path.join(work, entry["file"]), entry["file"])
        print("已生成分发包 %s（型号 %s，%d 个模型）" % (args.out, args.device, len(index["models"])))
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    parser = argparse.ArgumentParser(description="算法模型加密包工具")
    parser.add_argument("--plain", help="单个明文模型文件（单模型模式）")
    parser.add_argument("--model-id", help="模型 ID（单模型模式）")
    parser.add_argument("--platform", help="业务平台目录（分发包模式），如 hi3516_ipc")
    parser.add_argument("--device", help="DEVICE_TYPE（分发包模式）")
    parser.add_argument("--model-root", help="模型文件根目录，默认同级 ipc_platform/environment/model")
    parser.add_argument("--key-file", required=True, help="模型包密钥文件（64 个十六进制字符）")
    parser.add_argument("--key-version", type=int, help="密钥版本，默认读 keys/algo_model.version")
    parser.add_argument("--aemp-dir", help="分发包模式：只输出 .aemp 和 index.json 到该目录，不生成 zip")
    parser.add_argument("--out", help="输出 .aemp 或分发包 zip")
    args = parser.parse_args()
    try:
        if args.plain:
            if not args.model_id or not args.out:
                fail("单模型模式需要 --model-id 和 --out")
            pack_one(args)
        else:
            if not args.platform or not args.device:
                fail("分发包模式需要 --platform 和 --device")
            if not args.aemp_dir and not args.out:
                fail("分发包模式需要 --out 或 --aemp-dir")
            pack_dist(args)
        return 0
    except PackError as e:
        print("错误：%s" % e, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
