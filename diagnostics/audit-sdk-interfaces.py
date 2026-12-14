# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""Static SDK contract audit: headers, archive exports, existing object references.

Does not preprocess C++, link, compile, or modify engine sources. Symbol matches
from existing .obj files are evidence, not a complete live call graph.
"""
import collections
import ctypes
import json
from pathlib import Path
import re
import struct
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "source-sdk-2013-master/src"
OUT = ROOT / "diagnostics/sdk-interface-audit"
GROUPS = ["appframework", "bitmap", "datamodel", "dmxloader", "gcsdk", "particles", "shaderlib", "tier0", "tier2", "tier3", "vpklib", "vstdlib", "vtf", "steam"]
COMMENT = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', re.S)


def clean(text):
    return COMMENT.sub(lambda m: re.sub(r"[^\n]", " ", m[0]) if m[0].startswith(("//", "/*")) else m[0], text)


def text(path):
    return path.read_text(encoding="utf-8-sig", errors="replace")


def relative(path):
    return path.relative_to(ROOT).as_posix()


def location(path, data, offset):
    return {"path": relative(path), "line": data.count("\n", 0, offset) + 1}


def archive_exports(path):
    data = path.read_bytes()
    if not data.startswith(b"!<arch>\n"):
        return []
    offset = 8
    while offset + 60 <= len(data):
        header = data[offset:offset+60]
        size = int(header[48:58].strip())
        if header[:16].strip() == b"/":
            body = data[offset+60:offset+60+size]
            count = struct.unpack_from(">I", body)[0]
            start = 4 + count * 4
            if start > len(body):
                raise ValueError(f"Invalid first linker member: {path}")
            strings = body[start:].split(b"\0")
            if len(strings) < count:
                raise ValueError(f"Incomplete linker names: {path}")
            return sorted(set(s.decode("ascii", "replace") for s in strings[:count]))
        offset += 60 + size + size % 2
    return []


def object_undefined(path):
    return coff_undefined(path.read_bytes())


def coff_undefined(data):
    if len(data) < 20:
        return None
    if data[:4] == b"\0\0\xff\xff":
        if len(data) < 56 or struct.unpack_from("<H", data, 4)[0] < 2:
            return None  # MSVC LTCG / import header, not a normal COFF symbol table.
        table, count = struct.unpack_from("<II", data, 48)
        stride, storage_offset, aux_offset = 20, 18, 19
    elif struct.unpack_from("<H", data)[0] in {0x8664, 0x14c, 0xaa64}:
        table, count = struct.unpack_from("<II", data, 8)
        stride, storage_offset, aux_offset = 18, 16, 17
    else:
        return None
    if not table or table + count * stride + 4 > len(data):
        return None
    strings = table + count * stride
    size = struct.unpack_from("<I", data, strings)[0]
    end = min(strings + size, len(data))
    result = set()
    index = 0
    while index < count:
        pos = table + index * stride
        row = data[pos:pos+stride]
        section = struct.unpack_from("<h" if stride == 18 else "<i", row, 12)[0]
        value = struct.unpack_from("<I", row, 8)[0]
        if row[storage_offset] == 2 and section == 0 and value == 0:
            if row[:4] == b"\0\0\0\0":
                start = strings + struct.unpack_from("<I", row, 4)[0]
                stop = data.find(b"\0", start, end)
                name = data[start:stop] if strings <= start < end and stop >= 0 else b""
            else:
                name = row[:8].split(b"\0")[0]
            if name:
                result.add(name.decode("ascii", "replace"))
        index += 1 + row[aux_offset]
    return result


def library_undefined(path):
    data = path.read_bytes()
    offset, result = 8, set()
    while offset + 60 <= len(data):
        row = data[offset:offset+60]
        size = int(row[48:58].strip())
        name = row[:16].strip()
        if name not in (b"/", b"//", b"/SYM64/"):
            symbols = coff_undefined(data[offset+60:offset+60+size])
            if symbols is not None:
                result.update(symbols)
        offset += 60 + size + size % 2
    return result


def demangler():
    try:
        fn = ctypes.WinDLL("dbghelp.dll").UnDecorateSymbolName
        fn.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint, ctypes.c_uint]
        fn.restype = ctypes.c_uint
    except (AttributeError, OSError):
        return lambda value: value

    def undecorate(value):
        raw = value.removeprefix("__imp_")
        if not raw.startswith("?"):
            return raw
        buffer = ctypes.create_string_buffer(16384)
        return buffer.value.decode("ascii", "replace") if fn(raw.encode("ascii"), buffer, len(buffer), 0) else raw
    return undecorate


def header_inventory(path):
    data = clean(text(path))
    # This intentionally records declarations without pretending to be a C++ AST.
    classes = []
    pattern = r'\b(?:abstract_class|class|struct)\s+(?:(?:[A-Z][A-Z_0-9]*|ALIGN\d+)\s+)*([A-Za-z_]\w*)\s*(?:final\s*)?(?::[^;{]+)?\{'
    for match in re.finditer(pattern, data):
        classes.append({"name": match[1], **location(path, data, match.start())})
    virtuals = []
    for match in re.finditer(r'\bvirtual\s+[^{};]{1,1800};', data):
        virtuals.append({"declaration": " ".join(match[0].split()), "pure": bool(re.search(r'=\s*0\s*;', match[0])), **location(path, data, match.start())})
    externs = []
    for match in re.finditer(r'(?m)^\s*extern\s+[^;{}\n]+;', data):
        externs.append({"declaration": " ".join(match[0].split()), **location(path, data, match.start())})
    return {"path": relative(path), "classes": classes, "virtual_declaration_candidates": virtuals, "extern_declarations": externs}


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    undecorate = demangler()
    groups = {}
    library_names = {g: g for g in GROUPS}
    library_names.update({"gcsdk": "gcsdk_sdk", "steam": "steam_api64"})
    exports, providers = {}, collections.defaultdict(list)
    for group in GROUPS:
        headers = [header_inventory(p) for p in sorted((SRC / "public" / group).rglob("*.h"))]
        library = SRC / "lib/public/x64" / (library_names[group] + ".lib")
        names = archive_exports(library) if library.is_file() else []
        exports[group] = names
        for name in names:
            if not name.startswith(("??_C@", "__real@", "__xmm@", "__IMPORT_DESCRIPTOR_", "__NULL_IMPORT_DESCRIPTOR")):
                providers[name].append(group)
        groups[group] = {"headers": headers, "library": relative(library), "archive_export_count": len(names)}
        (OUT / (group + "-symbols.tsv")).write_text("decorated\tdemangled\n" + "\n".join(n + "\t" + undecorate(n) for n in names) + "\n", encoding="utf-8")

    versions = collections.defaultdict(list)
    for path in sorted((SRC / "public").rglob("*.h")):
        data = clean(text(path))
        for match in re.finditer(r'(?m)^\s*#\s*define\s+([A-Za-z_]\w*)\s+"([^"\n]+)"', data):
            if "INTERFACE" in match[1] or "VERSION" in match[1] or re.match(r'V[A-Za-z]+\d{3}$', match[2]):
                versions[match[1]].append({"value": match[2], **location(path, data, match.start())})

    project_paths = {
        "client": SRC / "game/client/client_win64_hl2mp.vcxproj",
        "server": SRC / "game/server/server_win64_hl2mp.vcxproj",
        "shaders": SRC / "materialsystem/stdshaders/game_shader_generic_example_win64_hl2mp.vcxproj",
        "bridge": ROOT / "Bridge/Bridge/Bridge.vcxproj",
    }
    ns = {"m": "http://schemas.microsoft.com/developer/msbuild/2003"}
    uses = collections.defaultdict(lambda: collections.Counter())
    include_sites, factory_calls, registrations = [], [], []
    project_counts = {}
    for project_name, path in project_paths.items():
        xml = ET.parse(path).getroot()
        files = set()
        for item in xml.findall(".//m:ClCompile", ns):
            name = item.attrib.get("Include", "")
            if "$" in name:
                continue
            source = (path.parent / name.replace("\\", "/")).resolve()
            if source.is_file():
                files.add(source)
        project_counts[project_name] = {"explicit_translation_units": len(files), "scope": "project-listed sources, without preprocessing configuration guards"}
        for source in sorted(files):
            data = clean(text(source))
            for match in re.finditer(r'(?m)^\s*#\s*include\s*[<"]([^>"\n]+)[>"]', data):
                for group in GROUPS:
                    if match[1].lower().replace("\\", "/").startswith(group + "/"):
                        include_sites.append({"project": project_name, "group": group, "header": match[1], **location(source, data, match.start())})
            for match in re.finditer(r'\b(\w*(?:Factory|factory))\s*\(\s*([A-Za-z_]\w*|"[^"\n]+")\s*,', data):
                token = match[2]
                if token in versions or token.startswith('"'):
                    factory_calls.append({"project": project_name, "factory": match[1], "token": token,
                                          "versions": versions.get(token, [{"value": token.strip('"')}]), **location(source, data, match.start())})
            for match in re.finditer(r'\bBlueBridge_RegisterSourceTestInterface\s*\(\s*([A-Za-z_]\w*|"[^"\n]+")\s*,', data):
                token = match[1]
                if token in versions or token.startswith('"'):
                    registrations.append({"token": token, "versions": versions.get(token, [{"value": token.strip('"')}]), **location(source, data, match.start())})
        for include in include_sites:
            if include["project"] == project_name:
                uses[include["group"]][project_name] += 1

    binary_evidence = {}
    matched_symbols = collections.defaultdict(lambda: collections.defaultdict(set))
    object_directories = {"client": SRC / "game/client/Release_mod_hl2mp",
                          "server": SRC / "game/server/Release_mod_hl2mp",
                          "shaders": SRC / "materialsystem/stdshaders/Release_dx9_mod_hl2mp",
                          "bridge": ROOT / "Bridge/Bridge/x64/Release"}
    for project, directory in object_directories.items():
        objects = sorted(directory.glob("*.obj"))
        parsed, opaque, matching_objects = 0, [], []
        for obj in objects:
            undefined = object_undefined(obj)
            if undefined is None:
                opaque.append(relative(obj))
                continue
            parsed += 1
            found = {}
            for symbol in undefined:
                candidates = providers.get(symbol, [])
                if candidates:
                    found[symbol] = candidates
                    for candidate in candidates:
                        matched_symbols[candidate][project].add(symbol)
            if found:
                matching_objects.append({"object": relative(obj), "mtime_ns": obj.stat().st_mtime_ns, "candidate_library_providers": found})
        binary_evidence[project] = {"existing_objects": len(objects), "parsed_objects": parsed, "opaque_objects": opaque, "matches": matching_objects,
                                    "limitation": "Existing unrebuilt COFF undefined-symbol evidence. No runtime reachability or provider uniqueness claim."}

    for group in GROUPS:
        groups[group]["direct_include_occurrences_by_project"] = dict(uses[group])
        groups[group]["existing_object_symbol_candidates"] = {project: [{"decorated": n, "demangled": undecorate(n)} for n in sorted(names)] for project, names in matched_symbols[group].items()}
    library_edges = []
    for group in GROUPS:
        library = ROOT / groups[group]["library"]
        if not library.is_file():
            continue
        edges = collections.defaultdict(list)
        own = set(exports[group])
        for symbol in sorted(library_undefined(library) - own):
            for provider in providers.get(symbol, []):
                if provider != group:
                    edges[provider].append({"decorated": symbol, "demangled": undecorate(symbol)})
        for provider, symbols in edges.items():
            library_edges.append({"consumer": group, "candidate_provider": provider, "symbols": symbols,
                                  "limitation": "Whole-library undefined references; does not prove member selection by the final linker."})
    factory_headers = [header_inventory(ROOT / path) for path in sorted({v["path"] for entries in versions.values() for v in entries})]
    result = {"limitations": ["No C++ preprocessing or AST; header method counts are declaration candidates, not vtable slot counts.",
                               "Project-listed source scans may include conditional/other-platform code.",
                               "Existing object evidence may be stale and may omit opaque LTCG objects.",
                               "Static-library symbols may be duplicated across libraries; matches are candidate providers."],
              "groups": groups, "version_definitions": dict(versions), "factory_requests": factory_calls,
              "bridge_registration_sites": registrations, "include_sites": include_sites,
              "project_scope": project_counts, "existing_object_evidence": binary_evidence,
              "whole_library_dependency_candidates": library_edges,
              "factory_boundary_header_inventory": factory_headers}
    (OUT / "inventory.json").write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    lines = ["# SDK 接口静态扫描", "", "该报告不编译或修改引擎。扫描公开头文件、库链接器符号、项目显式源文件和已有 Release 对象。", "",
             "方法声明数是文本候选，不能当作准确 vtable 槽数；源码条件分支未预处理；旧对象可能过时。", "",
             "## 分组规模", "", "| 分组 | 头文件 | 类/结构声明候选 | virtual 声明候选 | 库符号 | Client 对象匹配候选 | Server 对象匹配候选 |", "|---|---|---|---|---|---|---|"]
    for group, g in groups.items():
        lines.append(f'| {group} | {len(g["headers"])} | {sum(len(h["classes"]) for h in g["headers"])} | {sum(len(h["virtual_declaration_candidates"]) for h in g["headers"])} | {g["archive_export_count"]} | {len(matched_symbols[group]["client"])} | {len(matched_symbols[group]["server"])} |')
    lines += ["", "## 静态库间依赖候选", "", "此处检查整个 archive 的未定义符号，不表示最终链接器会选入全部成员。直接引用为零不能据此删除库。", ""]
    for edge in library_edges:
        examples = "; ".join(s["demangled"] for s in edge["symbols"][:3])
        lines.append(f'- {edge["consumer"]} → {edge["candidate_provider"]}：{len(edge["symbols"])} 个符号候选，例如 `{examples}`')
    lines += ["", "## 工厂请求", "", "这些是请求位置；是否为该配置的必需项应检查调用处条件和失败处理。", "", "| 调用方 | 版本宏 | 版本值 | 位置 |", "|---|---|---|---|"]
    for call in factory_calls:
        values = ", ".join(sorted({v["value"] for v in call["versions"]}))
        lines.append(f'| {call["project"]} | {call["token"]} | {values} | {call["path"]}:{call["line"]} |')
    lines += ["", "## 已有 Bridge 注册点", "", "注册点存在不证明实现完整、行为正确或 ARM64 可编译。", ""]
    for entry in registrations:
        lines.append(f'- `{entry["token"]}` — {entry["path"]}:{entry["line"]}')
    for group, g in groups.items():
        lines += ["", f"## {group}", ""]
        for header in g["headers"]:
            classes = ", ".join(c["name"] for c in header["classes"])
            lines.append(f'- `{header["path"]}`：{classes or "函数/类型声明"}')
        for project, names in matched_symbols[group].items():
            if names:
                lines += ["", f"已有 {project} 对象的匹配候选（最多列 12 个）：", ""]
                lines += ["- `" + undecorate(n).replace("`", "'") + "`" for n in sorted(names)[:12]]
    (OUT / "README.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(json.dumps({"groups": len(groups), "headers": sum(len(g["headers"]) for g in groups.values()),
                      "version_macros": len(versions), "factory_requests": len(factory_calls), "bridge_registration_sites": len(registrations),
                      "object_parsing": {k: {"total": v["existing_objects"], "parsed": v["parsed_objects"]} for k,v in binary_evidence.items()}}, ensure_ascii=False))
    for group, g in groups.items():
        print(group, "headers", len(g["headers"]), "exports", g["archive_export_count"], "object_matches", {p: len(s) for p,s in matched_symbols[group].items()})


if __name__ == "__main__":
    main()
