# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""Exercise an installed BPC on its real host; generates but never builds an engine."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

p = argparse.ArgumentParser()
p.add_argument("--cli", required=True)
p.add_argument("--gui", required=True)
p.add_argument("--preview", required=True)
a = p.parse_args()
cli, gui = Path(a.cli).resolve(), Path(a.gui).resolve()
with tempfile.TemporaryDirectory(prefix="bpc native ") as directory:
    root = Path(directory) / "引擎 with spaces"

    def put(name, data):
        file = root / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(json.dumps(data, ensure_ascii=False) if not isinstance(data, str) else data, encoding="utf-8")

    put("bpc/extensions/test.bpc", {
        "format": 1, "backends": [{"id": "vs", "driver": "msbuild"}],
        "targets": [{"id": "windows-target", "os": "Windows", "arch": "AMD64", "toolchain": "v143",
                     "backend": "vs", "hosts": ["windows", "linux", "macos"], "configurations": ["Release"],
                     "scopes": ["full"], "msbuild_platform": "x64", "platform_toolset": "v143",
                     "public_libraries": {"engine": {"path": "engine/lib/public"}}}]})
    put("bpc/branches/current.bpc", {"id": "current", "workspace": "bpc/projects/all.bpc", "targets": ["windows-target"]})
    put("bpc/projects/all.bpc", {
        "projects": [{"id": "tiny", "kind": "static", "sources": ["src with spaces/文件.cpp"],
                      "library_set": "engine", "abi": "windows-amd64-release"}],
        "scopes": {"full": ["tiny"]}})
    put("src with spaces/文件.cpp", "int tiny() { return 1; }\n")
    env = os.environ.copy()
    env["BPC_ROOT"] = str(root)
    subprocess.run([str(cli), "--list"], check=True, env=env)
    subprocess.run([str(cli), "--branch", "current", "--target", "windows-target", "--scope", "full"], check=True, env=env)
    project = next(root.glob("bpc/generated/**/*.vcxproj"))
    data = project.read_text(encoding="utf-8")
    assert "$(MSBuildThisFileDirectory)" in data and "$(BpcExecutable)" in data
    assert str(root) not in data and str(root).replace("/", "\\") not in data
    assert "bpc-cli.exe" in data, "Windows target must reference a Windows publisher on every host"
    subprocess.run([str(gui), "--preview", str(Path(a.preview).resolve())], check=True, env=env, timeout=30)
    assert Path(a.preview).stat().st_size > 0
    artifact = root / "native lib.a"
    artifact.write_bytes(b"native publication test")
    public = root / "engine/lib/public/native lib.a"
    subprocess.run([str(cli), "--publish", "--source", str(artifact), "--destination", str(public), "--abi", "native-fixture"], check=True, env=env)
    subprocess.run([str(cli), "--check-library", "--source", str(public), "--abi", "native-fixture"], check=True, env=env)
    assert public.read_bytes() == artifact.read_bytes()
print("PASS: installed native CLI/GUI, Unicode paths, relocatable Windows generation, publication and ABI verification")
