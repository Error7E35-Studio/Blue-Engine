# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""Read-only library architecture and source-evidence inventory. No tool execution."""
import collections
import datetime
import json
from pathlib import Path
import re
import struct
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / "source-sdk-2013-master"
OUT = ROOT / "diagnostics/sdk-library-audit"
COFF = {0x14C: "x86", 0x8664: "AMD64", 0xAA64: "ARM64", 0xA641: "ARM64EC", 0xA64E: "ARM64X", 0x1C0: "ARM", 0x1C4: "ARMv7"}
ELF = {3: "x86", 62: "AMD64", 183: "ARM64", 40: "ARM", 21: "PPC64", 243: "RISC-V"}
MACH = {7: "x86", 0x1000007: "AMD64", 12: "ARM", 0x100000C: "ARM64", 18: "PPC", 0x1000012: "PPC64"}


def header(data):
    if data.startswith(b"\x7fELF") and len(data) >= 20:
        endian = "<" if data[5] == 1 else ">"
        return "ELF", ELF.get(struct.unpack_from(endian + "H", data, 18)[0], "unknown"), None
    if data[:4] in (b"\xcf\xfa\xed\xfe", b"\xce\xfa\xed\xfe", b"\xfe\xed\xfa\xcf", b"\xfe\xed\xfa\xce"):
        endian = "<" if data[:1] in (b"\xcf", b"\xce") else ">"
        return "Mach-O", MACH.get(struct.unpack_from(endian + "I", data, 4)[0], "unknown"), None
    if data[:4] in (b"\xca\xfe\xba\xbe", b"\xbe\xba\xfe\xca", b"\xca\xfe\xba\xbf", b"\xbf\xba\xfe\xca"):
        return "Mach-O-fat", "unparsed-universal", None
    if data.startswith(b"MZ") and len(data) > 64:
        off = struct.unpack_from("<I", data, 60)[0]
        if data[off:off+4] == b"PE\0\0":
            return "PE", COFF.get(struct.unpack_from("<H", data, off+4)[0], "unknown"), None
    if len(data) >= 20 and data[:4] == b"\0\0\xff\xff":
        version, machine = struct.unpack_from("<HH", data, 4)
        if machine in COFF:
            if version == 0:
                fields = data[20:].split(b"\0")
                dll = fields[1].decode("utf-8", "replace") if len(fields) > 1 else ""
                return "COFF-import", COFF[machine], dll
            return "COFF-bigobj/LTCG", COFF[machine], None
    if len(data) >= 20:
        machine = struct.unpack_from("<H", data)[0]
        if machine in COFF:
            return "COFF-object", COFF[machine], None
    if data[:4] in (b"BC\xc0\xde", b"\xde\xc0\x17\x0b"):
        return "LLVM-bitcode", "unknown", None
    return "unknown", "unknown", None


def inspect(path):
    data = path.read_bytes()
    record = {"path": path.relative_to(ROOT).as_posix(), "bytes": len(data),
              "architectures": {}, "member_formats": {}, "import_dlls": [],
              "member_count": 0, "unknown_members": [], "member_samples": [], "default_libraries": []}
    record["object_stems"] = []
    record["nested_archives"] = []
    architectures, formats, dlls, defaults = collections.Counter(), collections.Counter(), set(), set()

    def member(body, name):
        if body.startswith(b"!<arch>\n"):
            record["nested_archives"].append(name)
            archive(body, name + "!")
            return
        fmt, arch, dll = header(body)
        formats[fmt] += 1
        architectures[arch] += 1
        if dll:
            dlls.add(dll)
        record["member_count"] += 1
        if len(record["member_samples"]) < 10:
            record["member_samples"].append(name)
        if arch == "unknown" and len(record["unknown_members"]) < 10:
            record["unknown_members"].append(name)
        base = name.replace("\\", "/").rsplit("/", 1)[-1]
        if base.lower().endswith((".obj", ".o")):
            stem = base.rsplit(".", 1)[0].lower()
            if stem not in record["object_stems"]:
                record["object_stems"].append(stem)
        for value in re.findall(rb'/DEFAULTLIB:(?:"([^"\x00]+)"|([^\s\x00]+))', body, re.I):
            defaults.add((value[0] or value[1]).decode("ascii", "replace"))

    def archive(data, prefix=""):
        offset, longnames = 8, b""
        while offset < len(data):
            raw = data[offset:offset+60]
            if len(raw) < 60 or raw[58:60] != b"`\n":
                raise ValueError(f"Invalid archive header: {path}:{offset}")
            size = int(raw[48:58].strip())
            body = data[offset+60:offset+60+size]
            if len(body) != size:
                raise ValueError(f"Truncated archive: {path}:{offset}")
            name = raw[:16].decode("ascii", "replace").strip()
            if name == "//":
                longnames = body
            elif name not in ("/", "/SYM64/", "__.SYMDEF", "__.SYMDEF SORTED"):
                if name.startswith("#1/"):
                    count = int(name[3:])
                    name, body = body[:count].rstrip(b"\0").decode("utf-8", "replace"), body[count:]
                elif name.startswith("/") and name[1:].isdigit():
                    start = int(name[1:])
                    name = re.split(rb'\x00|/\n', longnames[start:], maxsplit=1)[0].decode("utf-8", "replace")
                else:
                    name = name.rstrip("/")
                if not name.startswith("__.SYMDEF"):
                    member(body, prefix + name)
            offset += 60 + size + (size % 2)
    if data.startswith(b"!<arch>\n"):
        record["container"] = "ar/COFF archive"
        archive(data)
    else:
        record["container"] = "binary"
        member(data, path.name)
    record["architectures"] = dict(architectures)
    record["member_formats"] = dict(formats)
    record["import_dlls"] = sorted(dlls)
    record["default_libraries"] = sorted(defaults)
    if dlls:
        record["linkage"] = "import" if formats["COFF-object"] <= 3 * len(dlls) else "mixed-static-and-import"
    else:
        record["linkage"] = "static-or-shared"
    return record


def main():
    files = sorted(p for p in SDK.rglob("*") if p.is_file() and (
        p.suffix.lower() in {".lib", ".a", ".so", ".dylib"} or ".so." in p.name.lower()))
    records = [inspect(p) for p in files]
    source_index = collections.defaultdict(list)
    for file in (SDK / "src").rglob("*"):
        if file.is_file() and file.suffix.lower() in {".c", ".cpp", ".cc", ".cxx"}:
            source_index[file.stem.lower()].append(file.relative_to(ROOT).as_posix())
    for record in records:
        matched, missing = {}, []
        for stem in record["object_stems"]:
            if stem in source_index:
                matched[stem] = source_index[stem]
            else:
                missing.append(stem)
        record["source_basename_matches"] = matched
        record["object_stems_without_sdk_source_match"] = missing
    refs = []
    ns = {"m": "http://schemas.microsoft.com/developer/msbuild/2003"}
    for project in sorted((SDK / "src").rglob("*.vcxproj")):
        if ".bpc.vcxproj" in project.name:
            continue
        xml = ET.parse(project).getroot()
        for lib in xml.findall(".//m:Library", ns):
            name = lib.attrib.get("Include", "")
            resolved = (project.parent / name.replace("\\", "/")).resolve()
            try:
                display = resolved.relative_to(ROOT).as_posix()
            except ValueError:
                display = str(resolved)
            refs.append({"project": project.relative_to(ROOT).as_posix(), "library": display,
                         "exists": resolved.is_file(), "conditions": [ET.tostring(c, encoding="unicode") for c in lib]})
    sources = {}
    for folder in ["appframework", "bitmap", "choreoobjects", "datamodel", "dmxloader", "gcsdk", "mathlib", "raytrace",
                   "fgdlib", "particles", "shaderlib", "vpklib", "tier0", "tier1", "tier2", "tier3", "vstdlib", "vtf",
                   "thirdparty/protobuf-2.6.1", "thirdparty/libspng", "vgui2/vgui_controls", "vgui2/matsys_controls", "vphysics_jolt", "utils/lzma"]:
        base = SDK / "src" / folder
        cpp = sorted(p.relative_to(ROOT).as_posix() for p in base.rglob("*") if p.is_file() and p.suffix.lower() in {".cpp", ".c", ".cc", ".cxx", ".s", ".asm"}) if base.exists() else []
        sources[folder] = {"implementation_count": len(cpp), "samples": cpp[:6], "directory_exists": base.exists()}
    OUT.mkdir(parents=True, exist_ok=True)
    result = {"scope": "Current local SDK checkout, all .lib/.a/.so/.dylib including thirdparty and build outputs",
              "libraries": records, "project_library_references": refs, "source_directory_evidence": sources}
    (OUT / "inventory.json").write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    public = [r for r in records if "/src/lib/public/" in r["path"]]
    lines = ["# SDK 链接库扫描", "", "范围：本地 SDK 的 .lib/.a/.so/.dylib，包括公共库、common、第三方及构建产物。", "",
             "架构来自 archive 内 COFF/ELF 对象头或共享库头，不根据目录名猜测；递归检查内嵌 archive。",
             "源码证据为当前 SDK 源码文件与对象名的对应关系，不等同于已证明源码完整或 ARM64 可构建。", "",
             "## 二进制清单", "", "| 文件（相对 SDK） | 架构 | 类型 | 导入 DLL |", "|---|---|---|---|"]
    for r in records:
        lines.append(f'| {r["path"].removeprefix("source-sdk-2013-master/")} | {", ".join(r["architectures"])} | {r["linkage"]} | {", ".join(r["import_dlls"]) or "—"} |')
    lines += ["", "## Windows 公共库源码证据", "", "对象名对应只是源码线索，不保证与该二进制版本完全相同。描述符、CRT 胶水等对象可能没有独立 SDK 源文件。", "",
              "| 库 | 找到同名源码的对象数 / 对象名数 | 未匹配对象（最多列 12 个） |", "|---|---|---|"]
    for r in public:
        if "/x64/" in r["path"]:
            lines.append(f'| {Path(r["path"]).name} | {len(r["source_basename_matches"])} / {len(r["object_stems"])} | {", ".join(r["object_stems_without_sdk_source_match"][:12]) or "—"} |')
    lines += ["", "## 当前 HL2MP 项目直接引用", "", "包含 Debug/Release 备选项；Bridge.lib 属于隔离的引擎公共库集合。", ""]
    for which in ["client", "server"]:
        suffix = f"/game/{which}/{which}_win64_hl2mp.vcxproj"
        selected = [r for r in refs if r["project"].endswith(suffix)]
        lines.append(f"### {which}")
        for r in selected:
            lines.append(f'- `{r["library"]}`' + (" **文件缺失**" if not r["exists"] else ""))
        lines.append("")
    (OUT / "README.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    total = collections.Counter()
    for r in records:
        for arch in r["architectures"]:
            total[arch] += 1
    print(json.dumps({"library_files": len(records), "files_by_architecture": total, "output": str(OUT)}, ensure_ascii=False))
    for r in records:
        print(f'{r["path"]}: {r["architectures"]}; {r["member_formats"]}; DLL={r["import_dlls"]}')
    print("SOURCE EVIDENCE:", json.dumps({k: v["implementation_count"] for k,v in sources.items()}))


if __name__ == "__main__":
    main()
