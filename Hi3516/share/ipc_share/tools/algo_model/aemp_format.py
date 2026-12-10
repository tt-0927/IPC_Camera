"""算法模型加密包（.aemp）格式的 Python 侧读写。

与 aemp_format.h 保持同一份字段定义；两边是否一致由交叉校验保证：
pack_model.py 产出的包必须能被设备端解密器解开，解密器测试用的密文由
openssl 命令行生成。
"""

import hashlib
import struct

MAGIC = b"AEMP"
FORMAT_VERSION = 1
HEADER_FIXED_SIZE = 54
SHA256_SIZE = 32
NONCE_SIZE = 16
MODEL_ID_MAX = 64
ALG_AES_256_CTR = 1
ALG_SM4_CTR = 2

OFF_MAGIC = 0
OFF_FORMAT_VERSION = 4
OFF_HEADER_SIZE = 6
OFF_KEY_VERSION = 8
OFF_ALGORITHM = 10
OFF_RESERVED = 11
OFF_PLAIN_SIZE = 12
OFF_PLAIN_SHA256 = 20
OFF_MODEL_ID_SIZE = 52
OFF_MODEL_ID = 54


class AempFormatError(Exception):
    pass


def sha256_hex(data):
    return hashlib.sha256(data).hexdigest()


def build_header(model_id, key_version, plain_size, plain_sha256_hex, nonce):
    if isinstance(model_id, str):
        model_id_bytes = model_id.encode("utf-8")
    else:
        model_id_bytes = model_id
    if not model_id_bytes or len(model_id_bytes) > MODEL_ID_MAX:
        raise AempFormatError("model_id 长度必须在 1~%d 字节之间" % MODEL_ID_MAX)
    if not isinstance(nonce, (bytes, bytearray)) or len(nonce) != NONCE_SIZE:
        raise AempFormatError("nonce 必须是 %d 字节" % NONCE_SIZE)
    digest = bytes.fromhex(plain_sha256_hex)
    if len(digest) != SHA256_SIZE:
        raise AempFormatError("plain_sha256 必须是 64 个十六进制字符")
    header_size = HEADER_FIXED_SIZE + len(model_id_bytes) + NONCE_SIZE
    header = bytearray(header_size)
    header[OFF_MAGIC:OFF_MAGIC + 4] = MAGIC
    struct.pack_into(">H", header, OFF_FORMAT_VERSION, FORMAT_VERSION)
    struct.pack_into(">H", header, OFF_HEADER_SIZE, header_size)
    struct.pack_into(">H", header, OFF_KEY_VERSION, key_version)
    header[OFF_ALGORITHM] = ALG_AES_256_CTR
    header[OFF_RESERVED] = 0
    struct.pack_into(">Q", header, OFF_PLAIN_SIZE, plain_size)
    header[OFF_PLAIN_SHA256:OFF_PLAIN_SHA256 + SHA256_SIZE] = digest
    struct.pack_into(">H", header, OFF_MODEL_ID_SIZE, len(model_id_bytes))
    header[OFF_MODEL_ID:OFF_MODEL_ID + len(model_id_bytes)] = model_id_bytes
    nonce_off = OFF_MODEL_ID + len(model_id_bytes)
    header[nonce_off:nonce_off + NONCE_SIZE] = nonce
    return bytes(header)


def parse_header(data):
    """解析包头，data 至少包含完整包头。返回字段字典。"""
    if len(data) < HEADER_FIXED_SIZE:
        raise AempFormatError("包头不完整")
    if data[OFF_MAGIC:OFF_MAGIC + 4] != MAGIC:
        raise AempFormatError("magic 不是 AEMP")
    format_version = struct.unpack_from(">H", data, OFF_FORMAT_VERSION)[0]
    if format_version != FORMAT_VERSION:
        raise AempFormatError("不支持的格式版本 %d" % format_version)
    header_size = struct.unpack_from(">H", data, OFF_HEADER_SIZE)[0]
    key_version = struct.unpack_from(">H", data, OFF_KEY_VERSION)[0]
    algorithm = data[OFF_ALGORITHM]
    plain_size = struct.unpack_from(">Q", data, OFF_PLAIN_SIZE)[0]
    plain_sha256 = bytes(data[OFF_PLAIN_SHA256:OFF_PLAIN_SHA256 + SHA256_SIZE]).hex()
    model_id_size = struct.unpack_from(">H", data, OFF_MODEL_ID_SIZE)[0]
    if model_id_size == 0 or model_id_size > MODEL_ID_MAX:
        raise AempFormatError("model_id 长度非法：%d" % model_id_size)
    expected_size = HEADER_FIXED_SIZE + model_id_size + NONCE_SIZE
    if header_size != expected_size:
        raise AempFormatError("header_size 与 model_id/nonce 长度不一致：%d / %d" % (header_size, expected_size))
    if len(data) < header_size:
        raise AempFormatError("包头不完整（缺 model_id 或 nonce）")
    model_id = bytes(data[OFF_MODEL_ID:OFF_MODEL_ID + model_id_size]).decode("utf-8")
    nonce_off = OFF_MODEL_ID + model_id_size
    nonce = bytes(data[nonce_off:nonce_off + NONCE_SIZE])
    return {
        "format_version": format_version,
        "header_size": header_size,
        "key_version": key_version,
        "algorithm": algorithm,
        "plain_size": plain_size,
        "plain_sha256": plain_sha256,
        "model_id": model_id,
        "nonce": nonce,
    }


def read_header_file(path):
    with open(path, "rb") as f:
        fixed = f.read(HEADER_FIXED_SIZE)
        if len(fixed) < HEADER_FIXED_SIZE:
            raise AempFormatError("包头不完整")
        header_size = struct.unpack_from(">H", fixed, OFF_HEADER_SIZE)[0]
        if header_size < HEADER_FIXED_SIZE or header_size > HEADER_FIXED_SIZE + MODEL_ID_MAX + NONCE_SIZE:
            raise AempFormatError("header_size 非法：%d" % header_size)
        rest = f.read(header_size - HEADER_FIXED_SIZE)
        if len(rest) != header_size - HEADER_FIXED_SIZE:
            raise AempFormatError("包头不完整（缺 model_id 或 nonce）")
    return parse_header(fixed + rest)


def make_nonce():
    """12 字节随机数 + 4 字节 0，计数器从 0 开始。"""
    import os
    return os.urandom(12) + b"\x00\x00\x00\x00"
