#!/usr/bin/env python3
"""按设备现有升级链路查询运维平台的软件升级包，并探测下载链接能力。

链路与 operation 现有代码一致：
  1. POST /api/v2/user/login（multipart，字段 username/pwd）
  2. GET  /api/v2/project/software_list?type=0&keyword=<DEVICE_CODE>&pageid=1
  3. GET  /api/v2/project/download_software?type=download&id=<包ID>&style=1
  4. 对返回的 download_url 做 Range/ETag 探测

账号密码从环境变量读，不落命令行：
  OAM_USER=... OAM_PASS=... python3 probe_upgrade.py --device TV-3852T

只打印包 ID、版本和脱敏后的地址，不打印 token。
"""

import argparse
import json
import os
import ssl
import sys
import urllib.error
import urllib.parse
import urllib.request
import uuid

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import probe_platform


BASE = "https://oam.itc-pa.cn"


def http_request(url, method="GET", headers=None, body=None, insecure=False, timeout=25):
    request = urllib.request.Request(url, data=body, method=method, headers=headers or {})
    context = ssl._create_unverified_context() if insecure else None
    try:
        response = urllib.request.urlopen(request, timeout=timeout, context=context)
        payload = response.read()
        return response.status, response.headers, payload, None
    except urllib.error.HTTPError as exc:
        return exc.code, exc.headers, exc.read(), "HTTP %d" % exc.code
    except Exception as exc:  # noqa: BLE001
        return 0, {}, b"", str(exc)


def multipart(fields):
    boundary = "----probe" + uuid.uuid4().hex
    lines = []
    for name, value in fields.items():
        lines.append("--" + boundary)
        lines.append('Content-Disposition: form-data; name="%s"' % name)
        lines.append("")
        lines.append(value)
    lines.append("--" + boundary + "--")
    lines.append("")
    body = "\r\n".join(lines).encode()
    return body, "multipart/form-data; boundary=" + boundary


def mask_url(url):
    return probe_platform.safe_url(url)


def login(user, password, insecure):
    body, content_type = multipart({"username": user, "pwd": password})
    status, _, payload, error = http_request(
        BASE + "/api/v2/user/login", "POST", {"Content-Type": content_type}, body, insecure)
    if error:
        raise SystemExit("登录请求失败：%s" % error)
    try:
        data = json.loads(payload.decode("utf-8", "replace"))
    except ValueError:
        raise SystemExit("登录响应不是 JSON（HTTP %s）" % status)
    token = (data.get("data") or {}).get("api_token")
    if not token:
        raise SystemExit("登录响应没有 api_token：%s" % json.dumps(data, ensure_ascii=False)[:300])
    return token


def query_software_list(token, device, upgrade_type, insecure, pageid=1):
    query = urllib.parse.urlencode({"type": upgrade_type, "keyword": device, "pageid": pageid})
    status, _, payload, error = http_request(
        BASE + "/api/v2/project/software_list?" + query, "GET", {"ApiToken": token}, None, insecure)
    if error:
        raise SystemExit("software_list 请求失败：%s" % error)
    try:
        data = json.loads(payload.decode("utf-8", "replace"))
    except ValueError:
        raise SystemExit("software_list 响应不是 JSON（HTTP %s）" % status)
    return data


def download_url(token, package_id, insecure):
    query = urllib.parse.urlencode({"type": "download", "id": package_id, "style": 1})
    status, _, payload, error = http_request(
        BASE + "/api/v2/project/download_software?" + query, "GET", {"ApiToken": token}, None,
        insecure)
    if error:
        raise SystemExit("download_software 请求失败：%s" % error)
    data = json.loads(payload.decode("utf-8", "replace"))
    inner = data.get("data")
    if isinstance(inner, dict):
        return inner.get("download_url")
    if isinstance(inner, str):
        return inner
    return None


def main():
    parser = argparse.ArgumentParser(description="查询真实升级包并探测下载能力")
    parser.add_argument("--device", default="TV-3852T", help="software_list 的 keyword")
    parser.add_argument("--upgrade-type", type=int, default=0, help="0=ALLPACK,1=软件包,2=固件包")
    parser.add_argument("--package-id", type=int, help="直接指定包 ID；不给则探测最新一条")
    parser.add_argument("--all-pages", action="store_true", help="列出全部分页的包")
    parser.add_argument("--insecure", action="store_true", help="跳过 TLS 证书校验")
    args = parser.parse_args()

    user = os.environ.get("OAM_USER")
    password = os.environ.get("OAM_PASS")
    if not user or not password:
        raise SystemExit("请设置 OAM_USER / OAM_PASS 环境变量")

    token = login(user, password, args.insecure)
    print("登录成功")
    data = query_software_list(token, args.device, args.upgrade_type, args.insecure)
    inner = data.get("data")
    items = []
    if isinstance(inner, dict):
        items = list(inner.get("data") or [])
        total_page = int(inner.get("totalpage") or 1)
        print("分页：总条数=%s 总页数=%s 当前页=%s" %
              (inner.get("total"), inner.get("totalpage"), inner.get("pageid")))
        if args.all_pages:
            for page in range(2, total_page + 1):
                page_data = query_software_list(token, args.device, args.upgrade_type, args.insecure,
                                                page)
                page_inner = page_data.get("data") or {}
                items.extend(page_inner.get("data") or [])
    else:
        items = inner or []
    if not isinstance(items, list) or not items:
        raise SystemExit("software_list 没有返回包：%s" % json.dumps(data, ensure_ascii=False)[:300])

    print("包数量：%d" % len(items))
    for index, item in enumerate(items):
        extra = item.get("extra")
        extra_keys = ",".join(sorted(extra.keys())) if isinstance(extra, dict) else repr(extra)
        path = item.get("file_path") or ""
        print("  [%d] id=%s type=%s name=%s model=%s version=%s" %
              (index, item.get("id"), item.get("type"), item.get("name"),
               item.get("product_model"), item.get("version")))
        print("       file_name=%s" % item.get("file_name"))
        print("       writing=%s extra=%s file_path=%s" %
              (item.get("writing"), extra_keys, mask_url(path)))

    chosen = None
    if args.package_id is not None:
        for item in items:
            if item.get("id") == args.package_id:
                chosen = item
                break
    if chosen is None:
        # 优先选软件升级包（type=1），否则退回第一条
        for item in items:
            if item.get("type") == 1:
                chosen = item
                break
    if chosen is None:
        chosen = items[0]
    print("选用：id=%s type=%s version=%s name=%s" %
          (chosen.get("id"), chosen.get("type"), chosen.get("version"), chosen.get("name")))

    url = download_url(token, chosen.get("id"), args.insecure)
    if not url:
        raise SystemExit("download_software 没有返回 download_url")
    print("下载地址：%s" % mask_url(url))
    print()

    headers = {}
    head = probe_platform.probe_head(url, headers, args.insecure)
    print("HEAD：%s" % head)
    first = probe_platform.probe_range(url, headers, "bytes=0-99", args.insecure)
    print("Range 0-99：%s" % first)
    length = 0
    content_range = first.get("content_range") or ""
    if "/" in content_range:
        try:
            length = int(content_range.rsplit("/", 1)[1])
        except ValueError:
            length = 0
    if length > 200:
        mid = length // 2
        resume = probe_platform.probe_range(url, headers, "bytes=%d-" % mid, args.insecure)
        print("Range %d-：%s" % (mid, resume))
        again = probe_platform.probe_range(url, headers, "bytes=%d-%d" % (mid, mid + 99),
                                           args.insecure)
        print("Range 再取一段：%s" % again)
        stable = bool(first.get("etag")) and first.get("etag") == again.get("etag")
    else:
        stable = False
    print()
    print("结论：Range 206=%s，ETag 稳定=%s" %
          ("是" if first.get("status") == 206 else "否", "是" if stable else "否"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
