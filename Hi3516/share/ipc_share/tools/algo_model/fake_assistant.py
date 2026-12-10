#!/usr/bin/env python3
"""模拟交付助手：把模型分发包里的加密模型推到设备。

交付助手本身不解密、不持有密钥；这里只用 Python 标准库实现一个最小的
WebSocket 客户端，作为对接文档的参考实现。

用法：
  python3 fake_assistant.py --host 192.168.1.100 --package TV-3852T-models-1.zip
  python3 fake_assistant.py --host 127.0.0.1 --port 9009 --no-tls --package ...
"""

import argparse
import base64
import json
import os
import select
import socket
import ssl
import struct
import sys
import time
import zipfile


class WsError(Exception):
    pass


class WsClient:
    """最小 WebSocket 客户端：只支持本脚本用到的文本/二进制帧。"""

    def __init__(self, host, port, path, tls, subprotocol=None, timeout=10):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        if tls:
            # 设备是自签名证书；与本模块/升级链现有行为一致，测试脚本不校验证书。
            # 生产对接应改为信任设备证书或走受控 CA。
            ctx = ssl._create_unverified_context()
            self.sock = ctx.wrap_socket(self.sock, server_hostname=host)
        key = base64.b64encode(os.urandom(16)).decode()
        request = [
            "GET %s HTTP/1.1" % path,
            "Host: %s:%d" % (host, port),
            "Upgrade: websocket",
            "Connection: Upgrade",
            "Sec-WebSocket-Key: %s" % key,
            "Sec-WebSocket-Version: 13",
        ]
        if subprotocol:
            request.append("Sec-WebSocket-Protocol: %s" % subprotocol)
        self.sock.sendall(("\r\n".join(request) + "\r\n\r\n").encode())
        response = b""
        while b"\r\n\r\n" not in response:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise WsError("握手连接被关闭")
            response += chunk
        status = response.split(b"\r\n", 1)[0]
        if b" 101 " not in status:
            raise WsError("握手失败：%s" % status.decode("utf-8", "replace"))

    def _send_frame(self, opcode, payload):
        header = bytearray([0x80 | opcode])
        length = len(payload)
        if length < 126:
            header.append(0x80 | length)
        elif length < 65536:
            header.append(0x80 | 126)
            header += struct.pack(">H", length)
        else:
            header.append(0x80 | 127)
            header += struct.pack(">Q", length)
        mask = os.urandom(4)
        header += mask
        masked = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
        self.sock.sendall(bytes(header) + masked)

    def send_text(self, text):
        self._send_frame(0x1, text.encode())

    def send_binary(self, data):
        self._send_frame(0x2, data)

    def _recv_exact(self, n):
        data = b""
        while len(data) < n:
            chunk = self.sock.recv(n - len(data))
            if not chunk:
                raise WsError("连接已关闭")
            data += chunk
        return data

    def recv_message(self):
        """返回完整文本/二进制消息；控制帧在内部处理。"""
        fragments = b""
        frag_opcode = None
        while True:
            first = self._recv_exact(2)
            fin = first[0] & 0x80
            opcode = first[0] & 0x0F
            masked = first[1] & 0x80
            length = first[1] & 0x7F
            if length == 126:
                length = struct.unpack(">H", self._recv_exact(2))[0]
            elif length == 127:
                length = struct.unpack(">Q", self._recv_exact(8))[0]
            mask = self._recv_exact(4) if masked else None
            payload = self._recv_exact(length) if length else b""
            if mask:
                payload = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
            if opcode == 0x9:  # ping
                self._send_frame(0xA, payload)
                continue
            if opcode == 0x8:  # close
                raise WsError("服务端关闭连接")
            if opcode in (0x1, 0x2):
                fragments = payload
                frag_opcode = opcode
            elif opcode == 0x0 and frag_opcode is not None:
                fragments += payload
            if fin:
                return fragments

    def close(self):
        try:
            self._send_frame(0x8, b"")
        except OSError:
            pass
        try:
            self.sock.close()
        except OSError:
            pass


def control_request(client, action, data):
    client.send_text(json.dumps({"ActionCode": action, "DeviceName": "", "UserName": "admin",
                                 "Data": data}))
    while True:
        message = client.recv_message()
        try:
            reply = json.loads(message.decode("utf-8", "replace"))
        except ValueError:
            continue
        if reply.get("ActionCode") == action:
            return reply


def upload_model(args, task_id, token, cipher_text, size):
    if args.delay_upload > 0:
        print("等待 %d 秒后再上传" % args.delay_upload)
        time.sleep(args.delay_upload)
    if args.bad_token:
        token = "0" * 32
    query = "upload_type=algo_model&task_id=%s&upload_token=%s&size=%d" % (task_id, token, size)
    client = WsClient(args.host, args.port, "%s?%s" % (args.upload_path, query), not args.no_tls,
                      subprotocol="file-upload")
    chunk_size = 64 * 1024
    for offset in range(0, size, chunk_size):
        if args.abort_after and offset >= args.abort_after:
            print("按 --abort-after 在 %d 字节处断开" % offset)
            client.close()
            return
        client.send_binary(cipher_text[offset:offset + chunk_size])
    client.close()


def wait_task(args, control, task_id, timeout=120):
    deadline = time.time() + timeout
    while time.time() < deadline:
        reply = control_request(control, 7112, {"task_id": task_id})
        if reply.get("Return", 0) != 0:
            return reply
        status = (reply.get("Data") or {}).get("status")
        if status in ("completed", "failed", "cancelled"):
            return reply
        time.sleep(1)
    raise WsError("等待任务 %s 超时" % task_id)


def push_missing(args, control, package, models, missing):
    for model_id in missing:
        if model_id not in models:
            print("分发包里没有 %s，跳过" % model_id)
            continue
        entry = models[model_id]
        accept = control_request(control, 7115, {"model_id": model_id})
        data = accept.get("Data") or {}
        if accept.get("Return", 0) != 0:
            print("7115 拒绝 %s：Return=%s" % (model_id, accept.get("Return")))
            continue
        if data.get("status") == "already_installed":
            print("%s 已安装，跳过" % model_id)
            continue
        task_id = data.get("task_id")
        token = data.get("upload_token")
        cipher_text = package.read(entry["file"])
        print("推送 %s（%d 字节，任务 %s）" % (model_id, len(cipher_text), task_id))
        upload_model(args, task_id, token, cipher_text, len(cipher_text))
        result = wait_task(args, control, task_id)
        stage = (result.get("Data") or {}).get("status")
        print("任务 %s 结束：%s" % (task_id, stage))
        if stage != "completed":
            print(json.dumps(result, ensure_ascii=False))
            return 1
    return 0


def main():
    parser = argparse.ArgumentParser(description="模拟交付助手推送加密模型")
    parser.add_argument("--host", required=True)
    parser.add_argument("--port", type=int, default=443)
    parser.add_argument("--no-tls", action="store_true")
    parser.add_argument("--control-path", default="/websocket")
    parser.add_argument("--upload-path", default="/file-upload")
    parser.add_argument("--package", help="模型分发包 zip（推送模式必填）")
    parser.add_argument("--list", action="store_true", help="只查询 7110 并打印")
    parser.add_argument("--watch", type=int, metavar="SECONDS", help="只监听并打印 7116 任务状态通知")
    parser.add_argument("--task", metavar="TASK_ID", help="查询一次 7112 任务状态并打印")
    parser.add_argument("--delete", metavar="MODEL_ID", help="删除一个模型（7114）并等待结果")
    parser.add_argument("--download", metavar="MODEL_ID", help="创建下载任务（7111）并等待结果")
    parser.add_argument("--event", type=int, metavar="EVENT", help="配合 --download/--delete 指定单个算法事件")
    parser.add_argument("--user", default="admin")
    parser.add_argument("--password", required=True, help="设备管理员密码（登录后才有写权限）")
    parser.add_argument("--delay-upload", type=int, default=0, help="7115 后等待多少秒再上传（测 60 秒超时）")
    parser.add_argument("--bad-token", action="store_true", help="上传时故意用错凭证")
    parser.add_argument("--abort-after", type=int, default=0, help="上传到该字节数后断开（测中断清理）")
    args = parser.parse_args()

    control = WsClient(args.host, args.port, args.control_path, not args.no_tls)
    try:
        login = control_request(control, 1000, {"Account": args.user, "Password": args.password})
        if login.get("Return", -1) != 0:
            raise WsError("登录失败：Return=%s" % login.get("Return"))
        if args.watch is not None:
            print("监听 7116 任务状态通知 %d 秒..." % args.watch)
            deadline = time.time() + args.watch
            while time.time() < deadline:
                ready, _, _ = select.select([control.sock], [], [], 1.0)
                if not ready:
                    continue
                try:
                    reply = json.loads(control.recv_message().decode("utf-8", "replace"))
                except (ValueError, WsError):
                    continue
                if reply.get("ActionCode") == 7116:
                    print(json.dumps(reply, ensure_ascii=False))
            return 0
        if args.task:
            reply = control_request(control, 7112, {"task_id": args.task})
            print(json.dumps(reply, ensure_ascii=False, indent=2))
            return 0 if reply.get("Return", 0) == 0 else 1
        reply = control_request(control, 7110, {})
        if reply.get("Return", 0) != 0:
            raise WsError("7110 失败：Return=%s" % reply.get("Return"))
        if args.list:
            print(json.dumps(reply, ensure_ascii=False, indent=2))
            return 0
        if args.delete:
            delete_data = {"model_id": args.delete}
            if args.event:
                delete_data["event"] = args.event
            deleted = control_request(control, 7114, delete_data)
            data = deleted.get("Data") or {}
            if deleted.get("Return", 0) != 0:
                raise WsError("7114 失败：Return=%s" % deleted.get("Return"))
            if data.get("status") == "already_missing":
                print("%s 已经不存在" % args.delete)
                return 0
            if data.get("status") == "completed":
                print("删除完成：%s（事件 %s）" % (args.delete, args.event))
                return 0
            result = wait_task(args, control, data.get("task_id"))
            stage = (result.get("Data") or {}).get("status")
            print("删除任务 %s 结束：%s" % (data.get("task_id"), stage))
            return 0 if stage == "completed" else 1
        if args.download:
            download_data = {"models": [args.download]}
            if args.event:
                download_data["algorithms"] = [{"event": args.event, "model_id": args.download}]
            created = control_request(control, 7111, download_data)
            data = created.get("Data") or {}
            if created.get("Return", 0) != 0:
                raise WsError("7111 失败：Return=%s" % created.get("Return"))
            if data.get("status") == "already_installed":
                print("%s 已安装，跳过" % args.download)
                return 0
            if data.get("status") == "completed":
                print("下载完成：%s（事件 %s，无需下载）" % (args.download, args.event))
                return 0
            task_id = data.get("task_id")
            print("下载任务：%s" % task_id)
            result = wait_task(args, control, task_id, timeout=180)
            stage = (result.get("Data") or {}).get("status")
            print(json.dumps(result, ensure_ascii=False))
            print("下载任务 %s 结束：%s" % (task_id, stage))
            return 0 if stage == "completed" else 1
        if not args.package:
            raise WsError("推送模式需要 --package")
        missing = [m["model_id"] for m in (reply.get("Data") or {}).get("models", [])
                   if m.get("install_status") == "missing"]
        print("设备缺失模型：%s" % (", ".join(missing) if missing else "无"))
        with zipfile.ZipFile(args.package) as package:
            index = json.loads(package.read("index.json"))
            models = {m["id"]: m for m in index["models"]}
            return push_missing(args, control, package, models, missing)
    finally:
        control.close()


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (WsError, OSError) as e:
        print("错误：%s" % e, file=sys.stderr)
        sys.exit(1)
