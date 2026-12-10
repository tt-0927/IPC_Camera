#!/usr/bin/env python3
"""在临时根目录调用生产 C++ 安装入口，禁止调用设备重启入口。"""
import hashlib
import io
import json
import os
from pathlib import Path
import shlex
import struct
import subprocess
import sys
import tarfile
import tempfile

DRIVER = sys.argv[1]
TAR = str(Path(sys.argv[2]).resolve())
COUNT = 0
BASE = None
WEB = "var/www/html/"
MANIFEST = "opt/cam/manifest/manifest_app.txt"


def put(root, path, data=b"old"):
    path = root / path
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return path


def root(name):
    result = BASE / name
    result.mkdir()
    put(result, "etc/resolv.conf", b"nameserver 192.0.2.1\n")
    put(result, "etc/init.d/S80network", b"user-network\n")
    put(result, "opt/cam/manifest/manifest_all.txt", b"invalid historical manifest")
    put(result, "opt/cam/manifest/manifest_lib.txt", b"invalid historical lib manifest")
    put(result, WEB + "old.html")
    return result


def manifest(files, web="full", scope="app", extra=""):
    flag = "" if web is None else " web=" + web
    raw = f"# META format=1 scope={scope} device=TV-HOST version=1{flag}{extra}\n"
    raw += "".join(hashlib.sha256(data).hexdigest() + "  " + name + "\n" for name, data in files.items())
    return raw.encode()


def archive(name, files, text=None, member=MANIFEST, extras=()):
    path = BASE / (name + ".tar.gz")
    with tarfile.open(path, "w:gz", format=tarfile.GNU_FORMAT) as out:
        for key, value in list(files.items()) + ([] if text is None else [(member, text)]) + list(extras):
            info = tarfile.TarInfo(key)
            if isinstance(value, tuple):
                kind, target = value
                info.type = tarfile.SYMTYPE if kind == "link" else tarfile.DIRTYPE
                info.linkname = target
                info.mode = 0o755
                out.addfile(info)
            else:
                info.size = len(value)
                info.mode = 0o644
                out.addfile(info, io.BytesIO(value))
    return path


def package(name, archives, bad_md5=None, stamp="TV-HOST", ident=b"hi16"):
    path = BASE / (name + ".bin")
    with path.open("wb") as out:
        for i, tar in enumerate(archives):
            data = tar.read_bytes()
            digest = hashlib.md5(data).hexdigest().encode()
            if i == bad_md5:
                digest = b"0" * 32
            header = struct.pack("<4s48s33sqi", ident, b"\0" + stamp.encode() + b"|v1", digest, len(data), 0)
            assert len(header) == 97
            out.write(header + data)
    return path


def run(action, source, target, expect=True, tar=TAR, env=None):
    args = [DRIVER, action, str(source), str(target)]
    if action in ("read", "install"):
        args.append(tar)
    actual = os.environ.copy()
    actual.update(env or {})
    output = subprocess.run(args, capture_output=True, text=True, timeout=45, env=actual)
    if (output.returncode == 0) != expect:
        raise AssertionError(f"{args}: exit={output.returncode}\n{output.stdout}\n{output.stderr}")
    return output


def stage_in(output, stage):
    return f"阶段[{stage}]" in output.stderr


def preserved(r):
    assert (r / WEB / "old.html").exists()
    assert (r / "etc/resolv.conf").read_bytes() == b"nameserver 192.0.2.1\n"
    assert (r / "etc/init.d/S80network").read_bytes() == b"user-network\n"


def completed(r):
    assert not (r / "etc/resolv.conf.bak").exists()
    assert not (r / "etc/init.d/S80network.bak").exists()


PRUNE_MEMBER = "opt/cam/prune.txt"
ALL_MANIFEST_PATH = "opt/cam/manifest/manifest_all.txt"


def prune_archive(name, files, prune_text, scope="all", **kwargs):
    text = manifest(files, scope=scope, **kwargs)
    return archive(name, files, text, member=ALL_MANIFEST_PATH, extras=[(PRUNE_MEMBER, prune_text)])


def prune_cleanup():
    r = root("prune-cleanup")
    put(r, "opt/cam/lib/libRtspServer.so", b"old-rtsp")
    put(r, "opt/cam/lib/libkeep.so", b"keep")
    put(r, "opt/cam/third-party/ttf/simhei.ttf", b"font")
    put(r, "opt/cam/third-party/ttf/sub/x.bin", b"x")
    put(r, "opt/cam/manifest/manifest_prune.txt", b"legacy-location")
    fs = {"opt/cam/lib/libnew.so": b"new"}
    prune = b"opt/cam/lib/libRtspServer.so\nopt/cam/third-party/ttf\nopt/cam/manifest/manifest_prune.txt\n"
    tar = prune_archive("prune-cleanup", fs, prune, web=None)
    run("install", package("prune-cleanup", [tar]), r)
    assert not (r / "opt/cam/lib/libRtspServer.so").exists()
    assert not (r / "opt/cam/manifest/manifest_prune.txt").exists()
    assert not (r / "opt/cam/third-party/ttf").exists()
    assert (r / "opt/cam/lib/libkeep.so").read_bytes() == b"keep"
    assert (r / "opt/cam/lib/libnew.so").read_bytes() == b"new"
    preserved(r)


def prune_absent_entries():
    r = root("prune-absent")
    fs = {"opt/cam/new-file": b"x"}
    tar = prune_archive("prune-absent", fs, b"opt/cam/lib/libRtspServer.so\n", web=None)
    run("install", package("prune-absent", [tar]), r)
    assert (r / "opt/cam/new-file").exists()
    preserved(r)


def prune_rejected(kind):
    r = root("prune-rejected-" + kind)
    fs = {"opt/cam/new-file": b"x"}
    if kind == "whitelist":
        prune = b"etc/resolv.conf\n"
        tar = prune_archive("prune-rejected", fs, prune, web=None)
    elif kind == "escape":
        prune = b"opt/cam/lib/../../etc/passwd\n"
        tar = prune_archive("prune-rejected", fs, prune, web=None)
    elif kind == "duplicate":
        prune = b"opt/cam/lib/libRtspServer.so\nopt/cam/lib/libRtspServer.so\n"
        tar = prune_archive("prune-rejected", fs, prune, web=None)
    else:
        # 局部包携带 prune：scope=app 不允许触发删除
        tar = prune_archive("prune-rejected", fs, b"opt/cam/lib/libRtspServer.so\n", scope="app", web=None)
    run("install", package("prune-rejected", [tar]), r, False)
    assert not (r / "opt/cam/new-file").exists()
    preserved(r)


def prune_failure():
    r = root("prune-failure")
    put(r, "opt/cam/lib/libRtspServer.so", b"old-rtsp")
    fs = {"opt/cam/lib/libnew.so": b"new"}
    prune = b"opt/cam/lib/libRtspServer.so\n"
    tar = prune_archive("prune-failure", fs, prune, web=None)
    output = run("install", package("prune-failure", [tar]), r, False, env={"FAIL_UNLINK": "libRtspServer.so"})
    assert stage_in(output, "prune")
    assert (r / "opt/cam/lib/libRtspServer.so").exists()
    preserved(r)


def prune_special_file():
    r = root("prune-special")
    (r / "opt/cam/third-party/ttf").mkdir(parents=True)
    os.mkfifo(r / "opt/cam/third-party/ttf/pipe")
    fs = {"opt/cam/new-file": b"x"}
    prune = b"opt/cam/third-party/ttf\n"
    tar = prune_archive("prune-special", fs, prune, web=None)
    run("install", package("prune-special", [tar]), r, False)
    assert (r / "opt/cam/third-party/ttf/pipe").exists()
    preserved(r)


def case(name, fn):
    global COUNT
    fn()
    COUNT += 1
    print(f"PASS {COUNT:02d} {name}", flush=True)


def wrapper(name, after):
    path = BASE / name
    command = shlex.quote(TAR)
    if Path(TAR).name == "busybox":
        command += " tar"
    path.write_text("#!/bin/sh\n" + command + ' "$@"\nrc=$?\n[ "$rc" -eq 0 ] || exit "$rc"\n' +
                    'if [ "$1" = "-zxf" ]; then\n' + after + "\nfi\n")
    path.chmod(0o755)
    return str(path)


def full_upgrade():
    r = root("full")
    outside = BASE / "outside"
    outside.mkdir()
    put(outside, "sentinel")
    (r / WEB / "opt").symlink_to(outside, target_is_directory=True)
    (r / WEB / "stale-link").symlink_to(outside, target_is_directory=True)
    put(r, WEB + "obsolete/sub.js")
    files = {WEB + "index.html": b"new-brand", WEB + "assets/new.hash.js": b"new-js"}
    tar = archive("full", files, manifest(files))
    pkg = package("full", [tar])
    run("install", pkg, r)
    completed(r)
    assert not (r / WEB / "old.html").exists()
    assert not (r / WEB / "obsolete").exists()
    assert not (r / WEB / "stale-link").exists()
    assert (r / WEB / "opt").is_symlink()
    assert (outside / "sentinel").exists()
    assert (r / "opt/cam/manifest/manifest_all.txt").read_bytes() == b"invalid historical manifest"
    assert (r / "opt/cam/manifest/manifest_lib.txt").read_bytes() == b"invalid historical lib manifest"
    put(r, WEB + "old.html")
    run("install", pkg, r)
    assert not (r / WEB / "old.html").exists()
    completed(r)


def partial(web, name):
    r = root(name)
    files = {WEB + "patch.js": b"patch", "opt/cam/lib/libx.so": b"lib"}
    tar = archive(name, files, None if web == "no-manifest" else manifest(files, web))
    run("install", package(name, [tar]), r)
    preserved(r)
    completed(r)


def malformed(name, text=None, member=MANIFEST, extras=(), files=None):
    r = root(name)
    fs = files if files is not None else {"opt/cam/new-file": b"new"}
    if text is None:
        text = manifest(fs, "none")
    tar = archive(name, fs, text, member, extras)
    run("install", package(name, [tar]), r, False)
    preserved(r)
    assert not (r / "opt/cam/new-file").exists()


def later_invalid(kind):
    r = root("later-" + kind)
    files = {WEB + "index.html": b"new"}
    a = archive("later-a-" + kind, files, manifest(files))
    other = {"opt/cam/later": b"second"}
    b = archive("later-b-" + kind, other, manifest(other, "none") if kind != "manifest" else b"bad")
    pkg = package("later-" + kind, [a, b], 1 if kind == "md5" else None)
    if kind == "header":
        with pkg.open("ab") as output:
            output.write(b"partial")
    run("install", pkg, r, False)
    preserved(r)
    assert not (r / WEB / "index.html").exists()


def web_conflict(second_full):
    r = root("conflict-" + str(second_full))
    files = {WEB + "index.html": b"index"}
    a = archive("conflict-a" + str(second_full), files, manifest(files))
    b = archive("conflict-b" + str(second_full), files, manifest(files) if second_full else None)
    run("install", package("conflict" + str(second_full), [a, b]), r, False)
    preserved(r)
    assert not (r / WEB / "index.html").exists()


def network_backup_failure():
    r = root("backup-failure")
    (r / "etc/init.d/S80network").unlink()
    fs = {"opt/cam/new-file": b"new"}
    tar = archive("backup-failure", fs, manifest(fs, "none"))
    output = run("install", package("backup-failure", [tar]), r, False)
    assert not (r / "etc/resolv.conf.bak").exists()
    assert (r / "etc/resolv.conf").read_bytes() == b"nameserver 192.0.2.1\n"
    assert not (r / "opt/cam/new-file").exists()
    assert stage_in(output, "backup")


def network_restore_failure():
    r = root("restore-failure")
    fs = {WEB + "index.html": b"index", "etc/resolv.conf": b"packaged-network"}
    tar = archive("restore-failure", fs, manifest(fs))
    bad_tar = wrapper("fail-restore", 'rm -f "$TEST_ROOT/etc/resolv.conf"\nmkdir "$TEST_ROOT/etc/resolv.conf"')
    pkg = package("restore-failure", [tar])
    output = run("install", pkg, r, False, bad_tar, {"TEST_ROOT": str(r)})
    assert (r / "etc/resolv.conf.bak").read_bytes() == b"nameserver 192.0.2.1\n"
    assert not (r / "etc/init.d/S80network.bak").exists()
    assert stage_in(output, "restore")
    assert (r / WEB / "old.html").exists()
    output = run("install", pkg, r, False)
    assert (r / "etc/resolv.conf.bak").read_bytes() == b"nameserver 192.0.2.1\n"
    assert stage_in(output, "backup")


def after_install_failure(kind):
    r = root("post-" + kind)
    fs = {WEB + "index.html": b"index", "etc/resolv.conf": b"package-network"}
    tar = archive("post-" + kind, fs, manifest(fs))
    commands = {"sha": 'printf corrupted > "$TEST_ROOT/var/www/html/index.html"',
                "tar": 'exit 9'}
    custom = wrapper("post-tar-" + kind, commands[kind])
    pkg = package("post-" + kind, [tar])
    output = run("install", pkg, r, False, custom, {"TEST_ROOT": str(r)})
    preserved(r)
    assert "升级未完成" in output.stderr
    # 同包重试仍需校验，不能靠清单哈希是否改变跳过。
    run("install", pkg, r, False, custom, {"TEST_ROOT": str(r)})
    preserved(r)


def second_install_failure():
    r = root("second-failure")
    web = {WEB + "index.html": b"index"}
    other = {"opt/cam/fail-second": b"later"}
    a = archive("second-first", web, manifest(web))
    b = archive("second-next", other, manifest(other, "none"))
    custom = wrapper("second-tar", '[ ! -f "$TEST_ROOT/opt/cam/fail-second" ] || exit 8')
    run("install", package("second-failure", [a, b]), r, False, custom, {"TEST_ROOT": str(r)})
    preserved(r)


def cleanup_failure():
    r = root("cleanup-failure")
    fs = {WEB + "index.html": b"index"}
    tar = archive("cleanup-failure", fs, manifest(fs))
    output = run("install", package("cleanup-failure", [tar]), r, False, env={"FAIL_UNLINK": "old.html"})
    preserved(r)
    assert stage_in(output, "cleaning")
    assert (WEB + "old.html") in output.stderr


def sync_failure():
    r = root("sync-failure")
    fs = {"opt/cam/new": b"new"}
    tar = archive("sync-failure", fs, manifest(fs, "none"))
    output = run("install", package("sync-failure", [tar]), r, False, env={"FAIL_SYNC": "1"})
    assert stage_in(output, "sync")


def cleanup_direct(kind):
    r = root("clean-" + kind)
    put(r, WEB + "index.html", b"index")
    text = put(BASE, "clean-" + kind + ".txt", manifest({WEB + "index.html": b"index"}))
    if kind == "opt-directory":
        put(r, WEB + "opt/private/data")
        run("clean", text, r)
        assert (r / WEB / "opt/private/data").exists()
        assert not (r / WEB / "old.html").exists()
    elif kind == "root-link":
        real = BASE / "linked-web"
        (r / WEB).rename(real)
        (r / WEB).symlink_to(real, target_is_directory=True)
        run("clean", text, r, False)
        assert (real / "old.html").exists()
    elif kind == "listed-link":
        (r / WEB / "index.html").unlink()
        external = put(BASE, "external-index", b"index")
        (r / WEB / "index.html").symlink_to(external)
        run("clean", text, r, False)
        assert external.read_bytes() == b"index"
        assert (r / WEB / "old.html").exists()
    elif kind == "special":
        os.mkfifo(r / WEB / "unknown-fifo")
        run("clean", text, r, False)


def heavy_pipe():
    fs = {f"opt/cam/files/{i:05d}-" + os.urandom(20).hex(): os.urandom(80) for i in range(4000)}
    tar = archive("large-pipe", fs, manifest(fs, "none"))
    assert tar.stat().st_size > 65536
    output = run("read", tar, "ignored", env={"SHORT_INPUT": "1"})
    assert "count=4000" in output.stdout


def tar_failures():
    tar = archive("bad-reader", {"opt/cam/file": b"x"})
    run("read", tar, "ignored", False, "/bin/false")
    run("read", tar, "ignored", False, str(BASE / "nonexistent-tar"))
    truncated = BASE / "truncated.tar.gz"
    truncated.write_bytes(tar.read_bytes()[:20])
    run("read", truncated, "ignored", False)


def boundaries():
    r = root("boundary")
    a = archive("boundary-a", {"opt/cam/a": b"a"})
    b = archive("boundary-b", {"opt/cam/b": b"b"})
    run("install", package("boundary", [a, b]), r)
    assert (r / "opt/cam/a").read_bytes() == b"a"
    assert (r / "opt/cam/b").read_bytes() == b"b"
    preserved(r)


def too_many():
    r = root("too-many")
    tar = archive("too-many", {"opt/cam/new-file": b"x"})
    run("install", package("too-many", [tar] * 33), r, False)
    preserved(r)
    assert not (r / "opt/cam/new-file").exists()


def source_mutation():
    r = root("mutated")
    tar = archive("mutated", {"opt/cam/new-file": b"x"})
    pkg = package("mutated", [tar])
    command = shlex.quote(TAR) + (" tar" if Path(TAR).name == "busybox" else "")
    custom = BASE / "mutating-tar"
    custom.write_text('#!/bin/sh\n' + command + ' "$@"\nrc=$?\ntouch "$SOURCE_BIN"\nexit "$rc"\n')
    custom.chmod(0o755)
    run("install", pkg, r, False, str(custom), {"SOURCE_BIN": str(pkg)})
    preserved(r)
    assert not (r / "opt/cam/new-file").exists()


def mount_boundary(opt):
    r = root("mount-" + str(opt))
    put(r, WEB + "index.html", b"index")
    name = "opt" if opt else "external-bind"
    put(r, WEB + name + "/sentinel")
    text = put(BASE, "mount-" + str(opt) + ".txt", manifest({WEB + "index.html": b"index"}))
    assert (r / WEB / name).stat().st_dev == (r / WEB).stat().st_dev
    run("clean", text, r, opt, env={"TEST_WEB_MOUNT": str(r / WEB / name)})
    assert (r / WEB / name / "sentinel").exists()
    assert (r / WEB / "old.html").exists() != opt


def protected_alias(kind):
    r = root("alias-" + kind)
    if kind == "backup":
        (r / "alias").symlink_to(r / "etc", target_is_directory=True)
        path = "alias/resolv.conf.bak"
    else:
        (r / WEB / "opt").symlink_to(r / "opt", target_is_directory=True)
        path = WEB + "opt/cam/keep.js"
    tar = archive("alias-" + kind, {path: b"overwrite"})
    run("install", package("alias-" + kind, [tar]), r, False)
    if kind == "backup":
        assert not (r / "etc/resolv.conf.bak").exists()
    else:
        assert not (r / "opt/cam/keep.js").exists()
    preserved(r)


def selectors(kind):
    r = root("selector-" + kind)
    tar = archive("selector-" + kind, {"opt/cam/new-file": b"x"})
    params = {"wrong-id": {"ident": b"xxxx"}, "wrong-model": {"stamp": "other"},
              "empty": {"stamp": ""}, "wildcard": {"stamp": "*"}}
    pkg = package("selector-" + kind, [tar], **params[kind])
    success = kind in ("empty", "wildcard")
    run("install", pkg, r, success)
    assert (r / "opt/cam/new-file").exists() == success
    if not success:
        assert not (r / "opt/cam/new-file").exists()
    preserved(r)


def unchanged_locked_network():
    r = root("locked-dns")
    (r / "etc/resolv.conf").chmod(0o444)
    fs = {"opt/cam/lib/new.so": b"library"}
    tar = archive("locked-dns", fs, manifest(fs, "none"))
    run("install", package("locked-dns", [tar]), r, env={"DENY_NETWORK_WRITE": "1"})
    completed(r)
    preserved(r)
    assert (r / "etc/resolv.conf").stat().st_mode & 0o777 == 0o444


def backup_directory_failure():
    r = root("backup-dir-failure")
    fs = {"opt/cam/new-file": b"x"}
    tar = archive("backup-dir-failure", fs, manifest(fs, "none"))
    output = run("install", package("backup-dir-failure", [tar]), r, False, env={"FAIL_BACKUP_DIR": "1"})
    preserved(r)
    assert not (r / "etc/resolv.conf.bak").exists()
    assert not (r / "opt/cam/new-file").exists()
    assert stage_in(output, "backup")


def restore_sync_failure(removal):
    r = root("restore-sync-" + str(removal))
    fs = {"opt/cam/new": b"x", "etc/resolv.conf": b"nameserver 192.0.2.1\n"}
    tar = archive("restore-sync-" + str(removal), fs, manifest(fs, "none"))
    variable = "FAIL_REMOVAL_DIR" if removal else "FAIL_UNCHANGED_SYNC"
    output = run("install", package("restore-sync-" + str(removal), [tar]), r, False, env={variable: "1"})
    preserved(r)
    assert stage_in(output, "restore")
    assert (r / "etc/resolv.conf.bak").exists() != removal
    if removal:
        assert "备份文件已移除" in output.stderr
        assert "保留原备份" not in output.stderr


def switch_web_scopes():
    r = root("scope-switch")
    put(r, WEB + "opt/private/sentinel")
    previous = None
    for i, scope in enumerate(("all", "app", "all")):
        asset = WEB + f"assets/brand-{i}.hash.js"
        files = {WEB + "index.html": f"brand-{i}".encode(), asset: f"script-{i}".encode()}
        tar = archive("scope-switch-" + str(i), files, manifest(files, scope=scope),
                      member=f"opt/cam/manifest/manifest_{scope}.txt")
        run("install", package("scope-switch-" + str(i), [tar]), r)
        completed(r)
        assert (r / WEB / "index.html").read_bytes() == f"brand-{i}".encode()
        assert (r / asset).exists()
        if previous is not None:
            assert not (r / previous).exists()
        assert (r / WEB / "opt/private/sentinel").exists()
        previous = asset


with tempfile.TemporaryDirectory(prefix="upgrade-fixtures.") as temporary:
    BASE = Path(temporary)
    case("完整网页升级、历史清单隔离、同包重装、软链边界", full_upgrade)
    for mode in ("none", None, "no-manifest"):
        case(f"部分包兼容 web={mode}", lambda mode=mode: partial(mode, "partial-" + str(mode)))
    for name, raw in (
        ("unknown-web", manifest({}, "future")),
        ("duplicate-web", manifest({}, "none", extra=" web=full")),
        ("duplicate-same-web", manifest({}, "none", extra=" web=none")),
        ("missing-index", manifest({}, "full")),
        ("nul", manifest({}, "none") + b"\0"),
        ("too-large", b"#" * (4 * 1024 * 1024 + 1)),
        ("too-long-line", b"#" * 1024 + b"\n"),
        ("duplicate-path", manifest({"opt/cam/new-file": b"x"}, "none") + hashlib.sha256(b"x").hexdigest().encode() + b"  opt/cam/new-file\n"),
        ("parent-path", manifest({"../escape": b"x"}, "none")),
    ):
        case("预检拒绝 " + name, lambda name=name, raw=raw: malformed(name, raw))
    case("重复清单成员", lambda: malformed("duplicate-member", extras=[(MANIFEST, manifest({}, "none"))]))
    case("目录外清单", lambda: malformed("misplaced", member="tmp/manifest_app.txt"))
    case("非法 scope 不能降为旧包", lambda: malformed("bad-scope", member="tmp/manifest_App.txt"))
    case("包不能覆盖原配置备份", lambda: malformed("backup-member", files={"etc/resolv.conf.bak": b"fake"}))
    for kind in ("md5", "manifest", "header"):
        case("后续子包预检失败 " + kind, lambda kind=kind: later_invalid(kind))
    case("两个完整网页子包冲突", lambda: web_conflict(True))
    case("完整网页与旧无清单网页子包冲突", lambda: web_conflict(False))
    case("第二份配置备份失败仍恢复第一份", network_backup_failure)
    case("恢复失败保留原备份并拒绝覆盖", network_restore_failure)
    for kind in ("sha", "tar"):
        case("安装后失败仍恢复配置 " + kind, lambda kind=kind: after_install_failure(kind))
    case("第二子包安装失败不清网页", second_install_failure)
    case("删除失败不报告成功", cleanup_failure)
    case("同步失败不报告成功", sync_failure)
    for kind in ("opt-directory", "root-link", "listed-link", "special"):
        case("网页清理边界 " + kind, lambda kind=kind: cleanup_direct(kind))
    case("大输出管道与短读/EINTR不死锁", heavy_pipe)
    case("tar提前退出、exec失败、压缩输入截断", tar_failures)
    case("子包管道输入边界", boundaries)
    case("适用子包数量有界", too_many)
    case("预检期间输入文件变化", source_mutation)
    case("同文件系统bind挂载边界（挂载表注入）", lambda: mount_boundary(False))
    case("opt挂载整体保留（挂载表注入）", lambda: mount_boundary(True))
    for kind in ("backup", "web-opt"):
        case("保护路径不能经现有软链绕过 " + kind, lambda kind=kind: protected_alias(kind))
    for kind in ("wrong-id", "wrong-model", "empty", "wildcard"):
        case("包选择与旧格式兼容 " + kind, lambda kind=kind: selectors(kind))

    case("未改变的锁定DNS无需重写（禁止写入注入）", unchanged_locked_network)
    case("备份目录fsync失败停止安装并恢复", backup_directory_failure)
    case("相同配置同步失败仍保留备份", lambda: restore_sync_failure(False))
    case("删除备份后的同步失败日志准确", lambda: restore_sync_failure(True))
    case("all→app→all品牌与hash资产切换", switch_web_scopes)
    case("废弃清理删除旧库与下线目录且保留未列文件", prune_cleanup)
    case("废弃条目不存在的板照常升级", prune_absent_entries)
    for kind in ("whitelist", "escape", "duplicate", "partial-scope"):
        case("废弃清单拒绝 " + kind, lambda kind=kind: prune_rejected(kind))
    case("废弃删除失败不报告成功", prune_failure)
    case("废弃目录含特殊文件拒绝猜测", prune_special_file)
    case("manifest目录杂文件拒绝", lambda: malformed("junk-dir", extras=[("opt/cam/manifest/junk.txt", b"x")]))

print(f"全部 {COUNT} 项主机测试通过，tar={TAR}")
