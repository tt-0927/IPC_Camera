#!/usr/bin/env python3
"""本地 HTTPS 运维平台模拟服务，用于模型下载的异常矩阵测试。

设备把 oam.itc-pa.cn 指向本机后，operation 会按真实平台链路登录、查
software_list、取 download_software 地址并下载 .aemp 或集合包。

用法：
  python3 fake_platform.py --model-dir /tmp/aemp --port 443 \
      --cert /tmp/cert.pem --key /tmp/key.pem --mode normal

模式：
  normal / token_expired / meta_mismatch / hash_mismatch / tamper /
  no_range / etag_change / timeout / drop_after / slow / dns_failure / no_space

  dns_failure：download_software 返回不可解析的域名，模拟下载主机 DNS 失败。
  timeout：集合包成员 Range 下载定住 20 秒，触发客户端低速超时；manifest 读取不受影响。
  no_space：模型下载请求直接返回 507，模拟远端存储不足；设备本机 flash
  预检（7111 时的 statvfs）不在服务端能力内，需在板端单独验证。
  hash_mismatch：集合包 manifest 里的 cipher_sha256 改成全零，模拟包哈希不符。
"""

import argparse
import hashlib
import json
import os
import re
import ssl
import struct
import subprocess
import sys
import tempfile
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, quote, unquote, urlparse


class Platform:
    def __init__(self, model_dir, mode, drop_after, mode_file=None):
        self.mode = mode
        self.mode_file = mode_file
        self.drop_after = drop_after
        self.files = {}
        self.containers = {}
        for name in sorted(os.listdir(model_dir)):
            if name.endswith(".aemp"):
                model_id = name[: -len(".aemp")]
                self.files[model_id] = os.path.join(model_dir, name)
            elif name.endswith(".bin"):
                # 交付容器命名固定用 -MODEL-；型号取标记前的前缀，
                # 长包名里再去掉 -Hi3516... 段，得到平台查询用的 DEVICE_CODE
                marker = "-MODEL-"
                if marker in name:
                    prefix, version = name.split(marker, 1)
                    device = prefix.split("-Hi3516", 1)[0]
                    self.containers.setdefault(device, []).append({
                        "file": os.path.join(model_dir, name),
                        "file_name": name,
                        "version": version[: -len(".bin")],
                    })
        for infos in self.containers.values():
            # 平台按创建时间倒序返回；测试用文件修改时间模拟
            infos.sort(key=lambda item: os.path.getmtime(item["file"]), reverse=True)
        if not self.files and not self.containers:
            raise SystemExit("模型目录里没有 .aemp 或 *-MODEL-*.bin：%s" % model_dir)
        self.id_files = {}
        next_id = 1
        for model_id, path in sorted(self.files.items()):
            self.id_files[next_id] = ("model", model_id, path)
            next_id += 1
        for device in sorted(self.containers):
            for info in self.containers[device]:
                info["id"] = next_id
                self.id_files[next_id] = ("container", info["file_name"], info["file"])
                next_id += 1
        self.served_once = set()

    def current_mode(self):
        if self.mode_file:
            try:
                text = open(self.mode_file, "r", encoding="utf-8").read().strip()
                if text:
                    return text
            except OSError:
                pass
        return self.mode

    def id_for(self, kind, name):
        for item_id, (item_kind, item_name, _) in self.id_files.items():
            if item_kind == kind and item_name == name:
                return item_id
        return 0


PLATFORM = None


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def modified_cipher(data):
    if not data:
        return data
    buf = bytearray(data)
    buf[-1] ^= 0x01
    return bytes(buf)


def zero_container_cipher_hashes(data):
    """把集合包 manifest 里每个成员的 cipher_sha256 改成同长度的全零。

    只替换 64 个十六进制字符的值，JSON 长度不变，manifest 槽位布局保持原样。
    """
    if len(data) < 10 or data[:4] != b"AMOD":
        return data
    manifest_size = struct.unpack(">I", data[6:10])[0]
    if manifest_size == 0 or len(data) < 10 + manifest_size:
        return data
    manifest = data[10:10 + manifest_size]
    patched = re.sub(rb'("cipher_sha256"\s*:\s*")[0-9a-fA-F]{64}',
                     lambda match: match.group(1) + b"0" * 64, manifest)
    if patched == manifest:
        return data
    return data[:10] + patched + data[10 + manifest_size:]


class Handler(BaseHTTPRequestHandler):
    server_version = "FakeOam/1.0"

    def log_message(self, fmt, *args):
        sys.stdout.write("[fake_platform] " + (fmt % args) + "\n")
        sys.stdout.flush()

    def _send_json(self, payload, code=200):
        body = json.dumps(payload, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _read_body(self):
        length = int(self.headers.get("Content-Length", "0") or 0)
        return self.rfile.read(length) if length > 0 else b""

    def do_POST(self):
        path = urlparse(self.path).path
        body = self._read_body()
        if path == "/api/v2/user/login":
            parse_qs(body.decode("utf-8", "replace"))
            self._send_json({"result": 200, "data": {"api_token": "fake-token"}})
            return
        self._send_json({"errcode": 404, "msg": "not found"}, 404)

    def do_GET(self):
        parsed = urlparse(self.path)
        query = parse_qs(parsed.query)
        if parsed.path == "/api/v2/project/software_list":
            self._software_list(query)
        elif parsed.path == "/api/v2/project/download_software":
            self._download_software(query)
        elif parsed.path.startswith("/models/"):
            self._serve_model(parsed.path[len("/models/"):])
        else:
            self._send_json({"errcode": 404, "msg": "not found"}, 404)

    def _software_list(self, query):
        mode = PLATFORM.current_mode()
        if mode == "token_expired":
            self._send_json({"errcode": 4001, "msg": "token expired"})
            return
        keyword = (query.get("keyword") or [""])[0]
        items = []
        for container in PLATFORM.containers.get(keyword, []):
            items.append({
                "id": container["id"],
                "name": "模型升级包",
                "type": 2,
                "version": container["version"],
                "product_model": keyword,
                "software_model": keyword,
                "file_name": container["file_name"],
                "file_path": "/models/%s" % quote(container["file_name"]),
                "extra": "",
            })
        path = PLATFORM.files.get(keyword)
        if path is not None:
            data = open(path, "rb").read()
            size = len(data)
            digest = sha256_bytes(data)
            if mode == "meta_mismatch":
                size += 1
            if mode == "hash_mismatch":
                digest = "0" * 64
            items.append({
                "id": PLATFORM.id_for("model", keyword),
                "name": "模型升级包",
                "type": 2,
                "version": "1.0",
                "product_model": keyword,
                "software_model": keyword,
                "file_name": keyword + ".aemp",
                "file_path": "/models/%s.aemp" % quote(keyword),
                "extra": {
                    "model_id": keyword,
                    "size_bytes": size,
                    "sha256": digest,
                },
            })
        self._send_json({
            "result": 200,
            "data": {"totalpage": 1, "total": len(items), "pageid": 1, "data": items},
        })

    def _download_software(self, query):
        try:
            wanted = int((query.get("id") or ["0"])[0])
        except ValueError:
            wanted = 0
        entry = PLATFORM.id_files.get(wanted)
        if entry is None:
            self._send_json({"result": 500, "data": {}})
            return
        host = self.headers.get("Host") or "oam.itc-pa.cn"
        if PLATFORM.current_mode() == "dns_failure":
            host = "model-download.invalid"
        file_name = os.path.basename(entry[2])
        url = "https://%s/models/%s" % (host, quote(file_name))
        self._send_json({"result": 200, "data": {"download_url": url}})

    def _serve_model(self, name):
        name = unquote(name)
        mode = PLATFORM.current_mode()
        if mode == "timeout":
            range_header = self.headers.get("Range")
            if range_header and not range_header.startswith("bytes=0-"):
                time.sleep(20)
        if mode == "no_space":
            body = json.dumps({"errcode": 507, "msg": "insufficient storage"}).encode()
            self.send_response(507)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        model_id = name
        path = None
        if name.endswith(".aemp"):
            path = PLATFORM.files.get(name[: -len(".aemp")])
        elif name.endswith(".bin"):
            for infos in PLATFORM.containers.values():
                for info in infos:
                    if info["file_name"] == name:
                        path = info["file"]
                        break
                if path is not None:
                    break
        if path is None:
            self._send_json({"errcode": 404, "msg": "not found"}, 404)
            return
        data = open(path, "rb").read()
        if mode == "tamper":
            data = modified_cipher(data)
        if mode == "hash_mismatch" and name.endswith(".bin"):
            data = zero_container_cipher_hashes(data)
        etag = '"%s"' % sha256_bytes(data)

        range_header = self.headers.get("Range")
        if_range = self.headers.get("If-Range")
        self.log_message("model=%s mode=%s range=%r if_range=%r", model_id, mode, range_header, if_range)
        send_partial = bool(range_header) and mode != "no_range"
        if if_range and if_range != etag:
            send_partial = False
        if mode == "etag_change" and model_id in PLATFORM.served_once and range_header:
            data = modified_cipher(data)
            etag = '"%s"' % sha256_bytes(data)
            send_partial = False
        PLATFORM.served_once.add(model_id)

        start = 0
        end = len(data) - 1
        if send_partial:
            try:
                spec = range_header.split("=", 1)[1]
                start_text, end_text = spec.split("-", 1)
                start = int(start_text)
                if end_text:
                    end = min(int(end_text), len(data) - 1)
            except (IndexError, ValueError):
                send_partial = False
        body = data[start:end + 1]
        status = 206 if send_partial else 200
        self.send_response(status)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("ETag", etag)
        if send_partial:
            self.send_header("Content-Range", "bytes %d-%d/%d" % (start, end, len(data)))
        self.end_headers()
        if mode == "drop_after" and PLATFORM.drop_after > 0:
            cut = min(PLATFORM.drop_after, len(body))
            try:
                self.wfile.write(body[:cut])
                self.wfile.flush()
            except (BrokenPipeError, ConnectionResetError):
                pass
            self.close_connection = True
            return
        if mode == "slow":
            try:
                for offset in range(0, len(body), 16 * 1024):
                    self.wfile.write(body[offset:offset + 16 * 1024])
                    self.wfile.flush()
                    time.sleep(0.2)
            except (BrokenPipeError, ConnectionResetError):
                pass
            return
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass


def ensure_cert(cert, key):
    if cert and key:
        return cert, key
    tmp = tempfile.mkdtemp(prefix="fake-platform-cert.")
    cert = os.path.join(tmp, "cert.pem")
    key = os.path.join(tmp, "key.pem")
    subprocess.run(
        ["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2",
         "-subj", "/CN=oam.itc-pa.cn", "-keyout", key, "-out", cert],
        check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return cert, key


def main():
    global PLATFORM
    parser = argparse.ArgumentParser(description="本地 HTTPS 运维平台模拟服务")
    parser.add_argument("--model-dir", required=True, help="存放 <model_id>.aemp 的目录")
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=443)
    parser.add_argument("--cert")
    parser.add_argument("--key")
    parser.add_argument("--mode", default="normal",
                        choices=["normal", "token_expired", "meta_mismatch", "hash_mismatch",
                                 "tamper", "no_range", "etag_change", "timeout", "drop_after",
                                 "slow", "dns_failure", "no_space"])
    parser.add_argument("--mode-file", help="每次请求从这里读模式；文件为空时用 --mode")
    parser.add_argument("--drop-after", type=int, default=64 * 1024,
                        help="drop_after 模式下发送多少字节后断开")
    args = parser.parse_args()

    PLATFORM = Platform(args.model_dir, args.mode, args.drop_after, args.mode_file)
    cert, key = ensure_cert(args.cert, args.key)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)

    server = ThreadingHTTPServer((args.host, args.port), Handler)
    server.socket = context.wrap_socket(server.socket, server_side=True)
    print("fake platform: https://%s:%d 模式=%s 模型=%s" %
          (args.host, args.port, args.mode, ", ".join(PLATFORM.files)))
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except PermissionError as exc:
        print("绑定端口失败：%s（443 需要 root，可用 sudo 或改 --port）" % exc, file=sys.stderr)
        sys.exit(1)
