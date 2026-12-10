#!/usr/bin/env python3
"""生成解密器测试夹具：明文、合法包和六种坏包头包。

密文全部由 openssl 命令行生成，不用被测解密器的加密路径造。
"""

import os
import subprocess
import sys

sys.path.insert(0, sys.argv[2] if len(sys.argv) > 2 else ".")
import aemp_format  # noqa: E402

PLAIN_SIZE = 3 * 1024 * 1024 + 7
MODEL_ID = "modelA"


def run(cmd):
    subprocess.run(cmd, check=True)


def write_pkg(path, header, ciphertext):
    with open(path, "wb") as f:
        f.write(header)
        f.write(ciphertext)


def main():
    out_dir = sys.argv[1]
    key = os.environ["AEMP_TEST_KEY"]
    os.makedirs(out_dir, exist_ok=True)

    plain = os.urandom(PLAIN_SIZE)
    plain_path = os.path.join(out_dir, "plain.bin")
    open(plain_path, "wb").write(plain)
    plain_sha = aemp_format.sha256_hex(plain)
    nonce = bytes(range(12)) + b"\x00\x00\x00\x00"

    cipher_path = os.path.join(out_dir, "cipher.bin")
    run(["openssl", "enc", "-aes-256-ctr", "-K", key, "-iv", nonce.hex(),
         "-in", plain_path, "-out", cipher_path])
    cipher = open(cipher_path, "rb").read()
    os.unlink(cipher_path)
    assert len(cipher) == len(plain)

    header = aemp_format.build_header(MODEL_ID, 1, len(plain), plain_sha, nonce)
    write_pkg(os.path.join(out_dir, "valid.aemp"), header, cipher)

    bad = bytearray(header)
    bad[0:4] = b"XEMP"
    write_pkg(os.path.join(out_dir, "bad_magic.aemp"), bytes(bad), cipher)

    bad = bytearray(header)
    bad[4:6] = (2).to_bytes(2, "big")
    write_pkg(os.path.join(out_dir, "bad_format.aemp"), bytes(bad), cipher)

    bad = bytearray(header)
    bad[8:10] = (99).to_bytes(2, "big")
    write_pkg(os.path.join(out_dir, "bad_key.aemp"), bytes(bad), cipher)

    bad = bytearray(header)
    bad[10] = aemp_format.ALG_SM4_CTR
    write_pkg(os.path.join(out_dir, "bad_alg.aemp"), bytes(bad), cipher)

    other = aemp_format.build_header("modelB", 1, len(plain), plain_sha, nonce)
    write_pkg(os.path.join(out_dir, "bad_id.aemp"), other, cipher)

    bad = bytearray(header)
    bad[12:20] = (len(plain) + 1).to_bytes(8, "big")
    write_pkg(os.path.join(out_dir, "bad_size.aemp"), bytes(bad), cipher)

    write_pkg(os.path.join(out_dir, "overrun.aemp"), header, cipher + b"extra-bytes-12345")

    info = {
        "model_id": MODEL_ID,
        "plain_size": len(plain),
        "header_size": len(header),
        "nonce": nonce.hex(),
    }
    with open(os.path.join(out_dir, "fixtures.txt"), "w", encoding="utf-8") as f:
        for k, v in info.items():
            f.write("%s=%s\n" % (k, v))


if __name__ == "__main__":
    main()
