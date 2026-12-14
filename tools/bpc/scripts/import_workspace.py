# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""One-time, read-only inventory of the maintained VS solution into .bpc data.

This does not run VPC/MSBuild or alter any engine project. Re-run explicitly when
the maintained solution changes, then review the generated workspace description.
"""
import json
import re
import sys
from pathlib import Path
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[3]
NS = {"m": "http://schemas.microsoft.com/developer/msbuild/2003"}


def inventory(root):
    entries = re.findall(r'^Project\("[^"\n]+"\) = "([^"]+)", "([^"\n]+\.vcxproj)", "([^"]+)"',
                         (root / "everything.sln").read_text(encoding="utf-8-sig"), re.M)
    records = []
    path_ids = {}
    for name, path, guid in entries:
        identifier = re.sub(r"[^A-Za-z0-9_.-]+", "-", name).strip("-").lower()
        file = root / path.replace("\\", "/")
        path_ids[str(file.resolve()).lower()] = identifier
        records.append((identifier, file, ET.parse(file).getroot()))
    producers = {}
    projects = []
    for identifier, file, xml in records:
        source_sdk = "source-sdk-2013-master" in file.parts
        kind = {n.text for n in xml.findall(".//m:ConfigurationType", NS)}
        project = {"id": identifier, "template": file.relative_to(root).as_posix(),
                   "template_targets": ["windows-nt6-amd64-vs2022"], "dependencies": [],
                   "link_dependencies": [], "source_dependencies": []}
        if source_sdk:
            project["remove_legacy_vpc_checks"] = True
        for ref in xml.findall(".//m:ProjectReference", NS):
            dep_path = (file.parent / ref.attrib["Include"].replace("\\", "/")).resolve()
            dep = path_ids.get(str(dep_path).lower())
            if not dep:
                raise ValueError(f"Unmapped project reference: {file}: {dep_path}")
            link = ref.find("m:LinkLibraryDependencies", NS)
            project["dependencies" if link is not None and link.text == "false" else "link_dependencies"].append(dep)
        if kind & {"StaticLibrary", "DynamicLibrary"}:
            project["library_set"] = "sdk" if source_sdk else "engine"
            # Preserve each template's CRT choices; do not force a global CRT.
            project["abi"] = "windows-amd64-msvc143-${configuration}-" + identifier
            output = [n.text for n in xml.findall(".//m:TargetName", NS) if n.text and "$" not in n.text]
            filename = file.stem.replace("_win64", "")
            if output:
                filename = output[-1]
            # Source SDK names are explicitly available in their librarian output.
            for n in xml.findall(".//m:Lib/m:OutputFile", NS):
                candidate = (n.text or "").replace("\\", "/").rsplit("/", 1)[-1]
                if candidate.endswith(".lib") and "$" not in candidate:
                    filename = candidate[:-4]
            producers[(project["library_set"], (filename + ".lib").lower())] = identifier
            project["artifact_name"] = filename + ".lib"
        projects.append(project)
    # Direct public library references need build-order dependencies as well.
    for project, (_, file, xml) in zip(projects, records):
        for lib in xml.findall(".//m:Library", NS):
            raw = lib.attrib.get("Include", "").replace("\\", "/")
            if "/lib/public/" not in raw:
                continue
            source = (file.parent / raw).resolve()
            set_name = "sdk" if "source-sdk-2013-master" in source.parts else "engine"
            dep = producers.get((set_name, source.name.lower()))
            if dep and dep != project["id"] and dep not in project["dependencies"] + project["link_dependencies"]:
                project["source_dependencies"].append(dep)
        project["source_dependencies"] = sorted(set(project["source_dependencies"]))
    return {"format": 1, "projects": projects,
            "scopes": {"game": ["client-hl2mp", "server-hl2mp", "game-shaders-hl2mp"],
                       "full": [p["id"] for p in projects]}}


if __name__ == "__main__":
    destination = ROOT / "bpc/projects/blue-engine.bpc"
    data = json.dumps(inventory(ROOT), ensure_ascii=False, indent=2) + "\n"
    if "--check" in sys.argv:
        if not destination.exists() or destination.read_text(encoding="utf-8") != data:
            raise SystemExit("BPC inventory differs from the maintained solution; review an explicit re-import")
        print("BPC inventory matches the maintained solution")
    else:
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_text(data, encoding="utf-8")
        print(destination)
