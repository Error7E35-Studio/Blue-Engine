# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""Export a small BPC-only source workspace for native-host validation.

Whitelists sources and project metadata; never exports .git, game data, compiled
libraries, credentials, build caches or downloaded dependencies.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import zipfile

ROOT = Path(__file__).resolve().parents[3]
PREFIX = "BPC-Mac-validation"

START = """# 在 M4 Mac 上验收 BPC

这是 BPC 工具的源码验收包，不是完整 Blue Engine 源码。
包含 BPC 源码、扩展和当前工程描述快照；不包含引擎 C++ 源码、公共库二进制、
Windows 程序、下载依赖或构建缓存。可以构建和测试 BPC，不能用这个包构建引擎。

1. 解压 ZIP，保留目录结构。
2. 在 Mac 的 Codex 中打开这个文件夹。
3. 将下面这段话发送给 Codex：

> 这是从 Windows 当前工作区导出的 BPC 源码验收包。请在这台 M4 Mac 上完成
> Qt 版 BPC 的 ARM64 原生构建、打包和实际 GUI/CLI 验收。先读
> tools/bpc/NATIVE.md 和本文件，检查本机开发工具与 Qt 5.15，再运行
> sh tools/bpc/scripts/verify-macos-m4.sh。遇到 BPC 代码或打包错误就修复并复测。
> 不要编译引擎，也不要把缺少引擎源码的这个验收包当作完整引擎仓库。
> 报告实际测试结果、.app 输出位置，以及需要带回 Windows 的源文件修改。

如果自行执行，准备好 Xcode Command Line Tools、CMake、Python 3 和 ARM64 Qt 5.15
后，在本目录运行：

```sh
sh tools/bpc/scripts/verify-macos-m4.sh
```

`SOURCE-MANIFEST.json` 记录本包每个源文件的 SHA-256；这是一次快照。
Mac 上修改的 BPC 文件需要单独传回 Windows，不会自动双向同步。
"""


def export(destination):
    selected = set()
    for file in (ROOT / "tools/bpc").rglob("*"):
        relative = file.relative_to(ROOT / "tools/bpc")
        if file.is_file() and "dist" not in relative.parts and "__pycache__" not in relative.parts:
            selected.add(file)
    for folder in ("bpc/branches", "bpc/extensions", "bpc/projects"):
        selected.update((ROOT / folder).rglob("*.bpc"))
    selected.update(ROOT / name for name in ("everything.sln", ".gitattributes", ".github/workflows/bpc-native.yml"))
    solution = (ROOT / "everything.sln").read_text(encoding="utf-8-sig")
    for name in re.findall(r'", "([^"\n]+\.vcxproj)"', solution):
        project = ROOT / name.replace("\\", "/")
        if not project.is_file():
            raise FileNotFoundError(project)
        selected.add(project)
        filters = Path(str(project) + ".filters")
        if filters.is_file():
            selected.add(filters)
    # Preserve project-local MSBuild property/target descriptions as metadata.
    for folder in ("Blue Engine Core", "Bridge", "source-sdk-2013-master/src/vpc_scripts"):
        for pattern in ("*.props", "*.targets"):
            selected.update((ROOT / folder).rglob(pattern))
    # Keep generated build trees out even if they contain CMake-produced metadata.
    selected = {p for p in selected if not any(
        part in {"build", "Build", "install", "_deps", "dist", ".git"} for part in p.relative_to(ROOT).parts
    )}
    manifest = {}
    destination.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(destination, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for file in sorted(selected):
            name = file.relative_to(ROOT).as_posix()
            data = file.read_bytes()
            if file.suffix == ".sh" or file.name == "bpc-cli-macos":
                data = data.replace(b"\r\n", b"\n")
            manifest[name] = hashlib.sha256(data).hexdigest()
            archive.writestr(f"{PREFIX}/{name}", data)
        archive.writestr(f"{PREFIX}/MAC_START_HERE.md", START.encode("utf-8"))
        archive.writestr(f"{PREFIX}/SOURCE-MANIFEST.json", json.dumps(manifest, ensure_ascii=False, indent=2).encode("utf-8"))
    with zipfile.ZipFile(destination) as archive:
        assert archive.testzip() is None
        for name, digest in manifest.items():
            assert hashlib.sha256(archive.read(f"{PREFIX}/{name}")).hexdigest() == digest
    print(f"{destination}\n{len(manifest)} source/metadata files; {destination.stat().st_size:,} bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, default=ROOT / "tools/bpc/dist/BPC-Mac-validation.zip")
    export(parser.parse_args().output.resolve())
