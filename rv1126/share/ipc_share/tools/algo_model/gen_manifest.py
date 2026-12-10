#!/usr/bin/env python3
"""按型号生成算法模型清单（manifest）。

业务仓提供 devices/<DEVICE_TYPE>.yaml，本脚本重算模型文件的大小和 SHA-256，
校验清单后生成 C++ 表。表文件是 .cpp，因为里面要引用 C++ 枚举 Event::Type
写 static_assert，事件枚举值被改动时构建直接失败。

用法（在仓库根执行）：
  python3 share/ipc_share/tools/algo_model/gen_manifest.py \
      --platform hi3516_ipc --device TV-3852T --check
  python3 share/ipc_share/tools/algo_model/gen_manifest.py \
      --platform hi3516_ipc --check-all
  python3 share/ipc_share/tools/algo_model/gen_manifest.py \
      --platform hi3516_ipc --device TV-3852T --out <生成目录>

默认模型根目录和算法配置目录取业务仓同级的 ipc_platform：
  <platform>/../ipc_platform/environment/model
  <platform>/../ipc_platform/environment/config/design_data
rv1126b 等平台层不在同一目录时用 --model-root / --design-data-root 指定。
"""

import argparse
import hashlib
import json
import os
import re
import sys

import yaml

MANIFEST_VERSION = 1
KNOWN_KEY_VERSIONS = (1,)
MAX_ID_LEN = 64
MODEL_INSTALL_PREFIX = "/opt/cam/model/"
ID_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_.-]*$")
SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
CONFIG_FILE_RE = re.compile(r"^[A-Za-z0-9_.-]+\.json$")
REQUIRED_MODEL_KEYS = {
    "id",
    "display_name",
    "install_path",
    "expected_size_bytes",
    "sha256",
    "key_version",
    "events",
}
OPTIONAL_MODEL_KEYS = {"config_file", "factory"}


class ManifestError(Exception):
    pass


def fail(msg):
    raise ManifestError(msg)


def load_yaml(path):
    try:
        with open(path, "r", encoding="utf-8") as f:
            return yaml.safe_load(f)
    except FileNotFoundError:
        fail("找不到清单文件 %s" % path)
    except yaml.YAMLError as e:
        fail("%s 不是合法的 YAML：%s" % (path, e))


def parse_event_enum(header_path):
    """从 event_define.h 的 Event::Type 枚举里取出 名字 -> 数值。"""
    try:
        text = open(header_path, "r", encoding="utf-8").read()
    except FileNotFoundError:
        fail("找不到事件枚举头文件 %s" % header_path)
    start = text.find("typedef enum class Type")
    end = text.find("} Type_E;", start)
    if start < 0 or end < 0:
        fail("%s 里找不到 Event::Type 枚举" % header_path)
    events = {}
    for name, value in re.findall(r"^\s*([A-Z][A-Z0-9_]*)\s*=\s*(-?\d+)\s*,", text[start:end], re.M):
        value = int(value)
        if name in events and events[name] != value:
            fail("事件枚举 %s 出现两个不同数值：%d / %d" % (name, events[name], value))
        events[name] = value
    if not events:
        fail("%s的 Event::Type 枚举为空" % header_path)
    return events


def sha256_of(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def scan_design_data(design_data_root):
    """返回 [(配置文件名, model_path)]，用于给 .om 自动匹配算法配置。"""
    result = []
    if not os.path.isdir(design_data_root):
        return result
    for name in sorted(os.listdir(design_data_root)):
        if not name.endswith(".json"):
            continue
        try:
            with open(os.path.join(design_data_root, name), "r", encoding="utf-8") as f:
                data = json.load(f)
        except (OSError, ValueError):
            continue
        model_path = data.get("model_path")
        if isinstance(model_path, str) and model_path:
            result.append((name, model_path))
    return result


def validate_model(entry, index, device, event_values, model_root, design_data_root, design_index):
    where = "%s 第 %d 个模型" % (device, index + 1)
    if not isinstance(entry, dict):
        fail("%s 不是映射" % where)
    unknown = set(entry) - REQUIRED_MODEL_KEYS - OPTIONAL_MODEL_KEYS
    if unknown:
        fail("%s 有未知字段：%s" % (where, ", ".join(sorted(unknown))))
    missing = REQUIRED_MODEL_KEYS - set(entry)
    if missing:
        fail("%s 缺少字段：%s" % (where, ", ".join(sorted(missing))))
    for key in ("id", "display_name", "install_path", "sha256"):
        if not isinstance(entry[key], str) or not entry[key]:
            fail("%s的 %s 必须是非空字符串" % (where, key))

    model_id = entry["id"]
    install_path = entry["install_path"]
    if len(model_id) > MAX_ID_LEN or not ID_RE.match(model_id):
        fail("%s的 id 非法（只允许字母数字和 _.-，长度不超过 %d）：%s"
             % (where, MAX_ID_LEN, model_id))
    if not install_path.startswith(MODEL_INSTALL_PREFIX) or ".." in install_path or "\\" in install_path:
        fail("%s的 install_path 必须以 %s 开头且不含 .. 或反斜杠：%s"
             % (where, MODEL_INSTALL_PREFIX, install_path))
    file_part = os.path.basename(install_path)
    if os.path.splitext(file_part)[0] != model_id:
        fail("%s的 id 必须是 install_path 文件名去掉扩展名：%s / %s"
             % (where, model_id, file_part))

    rel = install_path[len(MODEL_INSTALL_PREFIX):]
    real_path = os.path.join(model_root, rel)
    if not os.path.isfile(real_path):
        fail("%s 的模型文件不存在：%s" % (where, real_path))
    size = os.path.getsize(real_path)
    if not isinstance(entry["expected_size_bytes"], int) or entry["expected_size_bytes"] != size:
        fail("%s的 expected_size_bytes 与真实文件不一致：清单 %s，实际 %d（%s）"
             % (where, entry["expected_size_bytes"], size, real_path))
    digest = sha256_of(real_path)
    if not SHA256_RE.match(entry["sha256"]):
        fail("%s的 sha256 必须是 64 位小写十六进制" % where)
    if entry["sha256"] != digest:
        fail("%s的 sha256 与真实文件不一致：清单 %s，实际 %s"
             % (where, entry["sha256"], digest))

    key_version = entry["key_version"]
    if not isinstance(key_version, int) or key_version not in KNOWN_KEY_VERSIONS:
        fail("%s的 key_version 未知：%s" % (where, key_version))

    factory = entry.get("factory", False)
    if not isinstance(factory, bool):
        fail("%s的 factory 必须是布尔值" % where)

    config_file = entry.get("config_file")
    if config_file is None:
        # .om 的算法配置按 model_path 自动匹配，避免清单漏登记
        matched = [name for name, path in design_index if path == install_path]
        if len(matched) > 1:
            fail("%s 匹配到多份算法配置：%s" % (where, ", ".join(matched)))
        if matched:
            config_file = matched[0]
    else:
        if not isinstance(config_file, str) or not CONFIG_FILE_RE.match(config_file):
            fail("%s的 config_file 必须是不带路径的 .json 文件名：%s" % (where, config_file))
        config_path = os.path.join(design_data_root, config_file)
        if not os.path.isfile(config_path):
            fail("%s的 config_file 不存在：%s" % (where, config_path))
        try:
            with open(config_path, "r", encoding="utf-8") as f:
                config_data = json.load(f)
        except ValueError as e:
            fail("%s的 config_file 不是合法 JSON：%s（%s）" % (where, config_file, e))
        if config_data.get("model_path") != install_path:
            fail("%s的 config_file model_path 与 install_path 不一致：%s / %s"
                 % (where, config_data.get("model_path"), install_path))

    events = entry["events"]
    if not isinstance(events, list) or not events:
        fail("%s的 events 必须是非空列表" % where)
    seen = set()
    normalized = []
    for item in events:
        if not isinstance(item, dict) or not {"type", "value"} <= set(item) \
                or not set(item) <= {"type", "value", "installable"}:
            fail("%s的 events 条目必须是 {type, value} 或 {type, value, installable}" % where)
        name, value = item["type"], item["value"]
        if name not in event_values:
            fail("%s 引用了未知事件 %s" % (where, name))
        if not isinstance(value, int) or event_values[name] != value:
            fail("%s 的事件 %s 数值不一致：清单 %s，枚举 %d"
                 % (where, name, value, event_values[name]))
        if value in seen:
            fail("%s 的事件 %s 重复登记" % (where, name))
        installable = item.get("installable", True)
        if not isinstance(installable, bool):
            fail("%s 的事件 %s 的 installable 必须是布尔值" % (where, name))
        seen.add(value)
        normalized.append((name, value, installable))

    return {
        "id": model_id,
        "display_name": entry["display_name"],
        "install_path": install_path,
        "size": size,
        "sha256": digest,
        "key_version": key_version,
        "config_file": config_file or "",
        "factory": factory,
        "events": normalized,
    }


def validate_device(yaml_path, device, event_values, model_root, design_data_root, design_index):
    doc = load_yaml(yaml_path)
    if not isinstance(doc, dict):
        fail("%s 顶层必须是映射" % yaml_path)
    if doc.get("manifest_version") != MANIFEST_VERSION:
        fail("%s的 manifest_version 必须是 %d" % (yaml_path, MANIFEST_VERSION))
    chip = doc.get("chip")
    if not isinstance(chip, str) or not chip:
        fail("%s 缺少 chip" % yaml_path)
    models = doc.get("models")
    if not isinstance(models, list) or not models:
        fail("%s的 models 必须是非空列表" % yaml_path)

    parsed = []
    seen_ids = set()
    seen_paths = set()
    for i, entry in enumerate(models):
        model = validate_model(entry, i, device, event_values, model_root, design_data_root, design_index)
        if model["id"] in seen_ids:
            fail("%s 里 model_id 重复：%s" % (device, model["id"]))
        if model["install_path"] in seen_paths:
            fail("%s 里 install_path 重复：%s" % (device, model["install_path"]))
        seen_ids.add(model["id"])
        seen_paths.add(model["install_path"])
        parsed.append(model)
    return chip, parsed


def cross_check(devices):
    """同一 model_id 在不同型号里的路径、大小、哈希、配置和事件必须一致。"""
    first = {}
    for device, (chip, models) in devices.items():
        for m in models:
            key = m["id"]
            if key not in first:
                first[key] = (device, chip, m)
                continue
            ref_device, ref_chip, ref = first[key]
            if chip != ref_chip:
                fail("%s 与 %s的 chip 不一致：%s / %s" % (ref_device, device, ref_chip, chip))
            for field in ("install_path", "size", "sha256", "key_version", "config_file", "factory", "events"):
                if m[field] != ref[field]:
                    fail("模型 %s 在 %s 与 %s 里 %s 不一致"
                         % (key, ref_device, device, field))


def sanitize_macro(model_id):
    return re.sub(r"[^A-Za-z0-9_]", "_", model_id).upper()


def emit(platform, device, chip, models, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    stamp = ("// 由 share/ipc_share/tools/algo_model/gen_manifest.py 生成，勿手工修改。\n"
             "// 清单来源：%s/algo_model_manifest/devices/%s.yaml\n" % (platform, device))

    model_lines = []
    asserts = []
    for i, m in enumerate(models):
        events = ", ".join(str(v) for _, v, _ in m["events"])
        flags = ", ".join("true" if flag else "false" for _, _, flag in m["events"])
        model_lines.append("static const int kModelEvents_%d[] = {%s};" % (i, events))
        model_lines.append("static const bool kModelInstallable_%d[] = {%s};" % (i, flags))
        for name, value, _ in m["events"]:
            asserts.append(
                'static_assert(static_cast<int>(Event::Type::%s) == %d,\n'
                '              "事件枚举 %s 的值变了，请同步修改模型清单");' % (name, value, name))

    entries = []
    for i, m in enumerate(models):
        entries.append(
            '    {"%s", "%s", "%s", %dULL, "%s", %d, "%s", kModelEvents_%d, %d, kModelInstallable_%d, %s},'
            % (m["id"], m["display_name"], m["install_path"], m["size"], m["sha256"],
               m["key_version"], m["config_file"], i, len(m["events"]), i,
               "true" if m["factory"] else "false"))

    with open(os.path.join(out_dir, "algo_model_manifest.h"), "w", encoding="utf-8") as f:
        f.write(stamp)
        f.write("#pragma once\n\n")
        f.write('#include "algo_model_catalog.h"\n\n')
        f.write('/* 当前固件型号的模型目录，由 stream_main 在 ControlManage::init() 前注入 */\n')
        f.write("extern const AlgoModel_NS::Catalog_S g_algoModelCatalog;\n")

    with open(os.path.join(out_dir, "algo_model_manifest.cpp"), "w", encoding="utf-8") as f:
        f.write(stamp)
        f.write('\n#include "algo_model_manifest.h"\n')
        f.write('#include "event_define.h"\n\n')
        f.write("namespace\n{\n")
        for line in model_lines:
            f.write(line + "\n")
        f.write("\nstatic const AlgoModel_NS::ModelEntry_S kModels[] =\n{\n")
        for line in entries:
            f.write(line + "\n")
        f.write("};\n")
        f.write("}\n\n")
        for a in asserts:
            f.write(a + "\n")
        f.write("\nconst AlgoModel_NS::Catalog_S g_algoModelCatalog =\n{\n")
        f.write("    %d,\n" % MANIFEST_VERSION)
        f.write('    "%s",\n' % chip)
        f.write('    "%s",\n' % device)
        f.write("    kModels,\n")
        f.write("    %d,\n" % len(models))
        f.write("};\n")

    with open(os.path.join(out_dir, "algo_model_paths.h"), "w", encoding="utf-8") as f:
        f.write(stamp)
        f.write("#pragma once\n\n")
        f.write('/* 当前型号的模型文件路径，供算法加载使用 */\n')
        for m in models:
            f.write('#define ALGO_MODEL_PATH_%s "%s"\n' % (sanitize_macro(m["id"]), m["install_path"]))
        f.write('#define ALGO_MODEL_DEVICE_TYPE "%s"\n' % device)
        f.write("#define ALGO_MODEL_COUNT %d\n" % len(models))


def resolve_roots(args):
    platform = os.path.abspath(args.platform)
    if not os.path.isdir(platform):
        fail("业务平台目录不存在：%s" % platform)
    platform_parent = os.path.dirname(platform)
    model_root = args.model_root or os.path.join(platform_parent, "ipc_platform", "environment", "model")
    design_root = args.design_data_root or os.path.join(
        platform_parent, "ipc_platform", "environment", "config", "design_data")
    event_header = args.event_header or os.path.join(
        platform_parent, "share", "ipc_share", "common", "define", "event_define.h")
    return platform, model_root, design_root, event_header


def device_files(platform):
    devices_dir = os.path.join(platform, "algo_model_manifest", "devices")
    if not os.path.isdir(devices_dir):
        fail("找不到型号清单目录：%s" % devices_dir)
    files = sorted(f[:-5] for f in os.listdir(devices_dir) if f.endswith(".yaml"))
    if not files:
        fail("%s 里没有任何 YAML" % devices_dir)
    return devices_dir, files


def main():
    parser = argparse.ArgumentParser(description="生成算法模型清单表")
    parser.add_argument("--platform", required=True, help="业务平台目录，如 hi3516_ipc")
    parser.add_argument("--device", help="DEVICE_TYPE，如 TV-3852T")
    parser.add_argument("--model-root", help="模型文件根目录，默认取同级 ipc_platform/environment/model")
    parser.add_argument("--design-data-root", help="算法配置目录，默认取同级 ipc_platform/environment/config/design_data")
    parser.add_argument("--event-header", help="event_define.h 路径")
    parser.add_argument("--out", help="生成目录，默认 <platform>/algo_model_manifest/generated/<DEVICE_TYPE>")
    parser.add_argument("--check", action="store_true", help="只校验，不生成")
    parser.add_argument("--check-all", action="store_true", help="校验全部型号并检查跨型号一致")
    args = parser.parse_args()

    try:
        platform, model_root, design_root, event_header = resolve_roots(args)
        event_values = parse_event_enum(event_header)
        design_index = scan_design_data(design_root)
        devices_dir, all_devices = device_files(platform)

        if args.check_all:
            devices = {}
            for device in all_devices:
                chip, models = validate_device(
                    os.path.join(devices_dir, device + ".yaml"), device,
                    event_values, model_root, design_root, design_index)
                devices[device] = (chip, models)
                print("%s：%d 个模型，共 %d 字节" % (device, len(models), sum(m["size"] for m in models)))
            cross_check(devices)
            print("全部 %d 个型号校验通过，共 %d 个不同的 model_id"
                  % (len(devices), len({m["id"] for _, ms in devices.values() for m in ms})))
            return 0

        if not args.device:
            fail("生成或单型号校验必须用 --device 指定型号")
        if args.device not in all_devices:
            fail("型号 %s 没有对应的清单文件：%s" % (args.device, os.path.join(devices_dir, args.device + ".yaml")))
        yaml_path = os.path.join(devices_dir, args.device + ".yaml")
        chip, models = validate_device(yaml_path, args.device, event_values, model_root, design_root, design_index)
        # 单型号校验也要和其余型号交叉核对，避免同一模型在不同清单里漂移
        devices = {args.device: (chip, models)}
        for other in all_devices:
            if other == args.device:
                continue
            other_chip, other_models = validate_device(
                os.path.join(devices_dir, other + ".yaml"), other,
                event_values, model_root, design_root, design_index)
            devices[other] = (other_chip, other_models)
        cross_check(devices)

        if args.check:
            print("%s：%d 个模型，共 %d 字节，校验通过" % (args.device, len(models), sum(m["size"] for m in models)))
            return 0

        out_dir = args.out or os.path.join(platform, "algo_model_manifest", "generated", args.device)
        emit(platform, args.device, chip, models, out_dir)
        print("已生成 %s 的模型表：%s（%d 个模型）" % (args.device, out_dir, len(models)))
        return 0
    except ManifestError as e:
        print("错误：%s" % e, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
