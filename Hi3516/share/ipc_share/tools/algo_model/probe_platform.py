#!/usr/bin/env python3
"""探测运维平台下载链接的真实能力，给模型断点续传和元数据校验做决策。

用法：
  python3 probe_platform.py --url 'https://...'
  python3 probe_platform.py --url 'https://...' --header 'Cookie: ...' --insecure
  python3 probe_platform.py --metadata software_list.json

只发 HEAD 和小范围 Range 请求，不下载整包。输出：
  - 状态码、Content-Length、Accept-Ranges、ETag、Last-Modified
  - bytes=0-99 和 bytes=<中点>- 两种 Range 是否返回 206
  - ETag 在多次请求之间是否稳定
  - 传入 software_list JSON 时，检查 extra 里的 model_id/size_bytes/sha256
"""

import argparse
import json
import ssl
import sys
import urllib.error
import urllib.request
from urllib.parse import urlsplit


def safe_url(url):
    parts = urlsplit(url)
    return "%s://%s%s" % (parts.scheme, parts.netloc, parts.path)


def do_request(url, method="GET", headers=None, timeout=20, insecure=False):
    request = urllib.request.Request(url, method=method, headers=headers or {})
    context = ssl._create_unverified_context() if insecure else None
    try:
        response = urllib.request.urlopen(request, timeout=timeout, context=context)
        return response, None
    except urllib.error.HTTPError as exc:
        return exc, "HTTP %d" % exc.code
    except Exception as exc:  # noqa: BLE001 - 探测脚本需要把网络错误原样报告
        return None, str(exc)


def header(response, name):
    return response.headers.get(name) if response is not None else None


def probe_head(url, headers, insecure):
    response, error = do_request(url, "HEAD", headers, insecure=insecure)
    if response is None:
        return {"ok": False, "error": error}
    info = {
        "ok": True,
        "status": response.status,
        "final_url": safe_url(response.geturl()),
        "length": header(response, "Content-Length"),
        "accept_ranges": header(response, "Accept-Ranges"),
        "etag": header(response, "ETag"),
        "last_modified": header(response, "Last-Modified"),
        "content_type": header(response, "Content-Type"),
    }
    response.close()
    return info


def probe_range(url, headers, range_value, insecure, read_bytes=1024):
    request_headers = dict(headers)
    request_headers["Range"] = range_value
    response, error = do_request(url, "GET", request_headers, insecure=insecure)
    if response is None:
        return {"ok": False, "range": range_value, "error": error}
    body = response.read(read_bytes)
    info = {
        "ok": True,
        "range": range_value,
        "status": response.status,
        "content_range": header(response, "Content-Range"),
        "content_length": header(response, "Content-Length"),
        "etag": header(response, "ETag"),
        "bytes_read": len(body),
    }
    response.close()
    return info


def parse_headers(values):
    headers = {}
    for item in values or []:
        if ":" not in item:
            raise SystemExit("--header 需要 Name: value 格式：%s" % item)
        name, value = item.split(":", 1)
        headers[name.strip()] = value.strip()
    return headers


def check_metadata(path):
    data = json.load(open(path, "r", encoding="utf-8"))
    items = data.get("data") if isinstance(data, dict) else data
    if not isinstance(items, list) or not items:
        print("元数据里没有 data 数组或数组为空")
        return
    for index, item in enumerate(items):
        extra = item.get("extra")
        if isinstance(extra, str):
            try:
                extra = json.loads(extra)
            except ValueError:
                extra = None
        print("条目 %d：顶层字段=%s" % (index, ",".join(sorted(item.keys()))))
        if not isinstance(extra, dict):
            print("  extra：缺失或不是对象")
            continue
        print("  extra 字段=%s" % ",".join(sorted(extra.keys())))
        for name in ("model_id", "size_bytes", "sha256"):
            value = extra.get(name)
            print("  %s：%s" % (name, "有" if value not in (None, "") else "缺失"))


def main():
    parser = argparse.ArgumentParser(description="探测运维平台下载链接能力")
    parser.add_argument("--url", help="平台返回的下载地址")
    parser.add_argument("--header", action="append", help="附加请求头，可重复")
    parser.add_argument("--metadata", help="software_list 返回 JSON 文件")
    parser.add_argument("--insecure", action="store_true", help="跳过 TLS 证书校验")
    args = parser.parse_args()

    if args.metadata:
        check_metadata(args.metadata)
        print()

    if not args.url:
        if not args.metadata:
            parser.error("至少给 --url 或 --metadata")
        return 0

    headers = parse_headers(args.header)
    print("目标：%s" % safe_url(args.url))
    head = probe_head(args.url, headers, args.insecure)
    if head.get("ok"):
        print("HEAD：status=%s length=%s accept_ranges=%s etag=%s last_modified=%s" %
              (head["status"], head["length"], head["accept_ranges"], head["etag"],
               head["last_modified"]))
        print("最终地址：%s" % head["final_url"])
    else:
        print("HEAD 失败：%s" % head.get("error"))

    first = probe_range(args.url, headers, "bytes=0-99", args.insecure)
    print("Range 0-99：status=%s content_range=%s bytes_read=%s etag=%s" %
          (first.get("status"), first.get("content_range"), first.get("bytes_read"),
           first.get("etag")))

    length = 0
    content_range = first.get("content_range") or ""
    if "/" in content_range:
        try:
            length = int(content_range.rsplit("/", 1)[1])
        except ValueError:
            length = 0
    if length == 0:
        try:
            length = int(head.get("length") or first.get("content_length") or 0)
        except ValueError:
            length = 0
    if length > 200:
        mid = length // 2
        resume = probe_range(args.url, headers, "bytes=%d-" % mid, args.insecure)
        print("Range %d-：status=%s content_range=%s bytes_read=%s etag=%s" %
              (mid, resume.get("status"), resume.get("content_range"),
               resume.get("bytes_read"), resume.get("etag")))
        again = probe_range(args.url, headers, "bytes=%d-%d" % (mid, mid + 99),
                            args.insecure)
        print("Range 再取一段：etag=%s" % again.get("etag"))

    etags = [first.get("etag"), again.get("etag") if length > 200 else None]
    stable = bool(etags[0]) and etags[0] == etags[1]
    print()
    print("结论：")
    print("  断点续传（Range 206）：%s" % ("支持" if first.get("status") == 206 else "不支持或需确认"))
    print("  ETag：%s" % ("存在且稳定" if stable else "缺失或不稳定"))
    if first.get("status") != 206:
        print("  没有 206 时，断网只能整包重下；需要调整验收或换下载方式。")
    elif not stable:
        print("  没有稳定 ETag 时，续传前无法确认远端对象未变；可用大小/Last-Modified 兜底，但需产品确认。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
