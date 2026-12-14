# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""Build a tiny BPC-generated fixture, never the engine (requires Windows MSBuild)."""
import argparse
import json
import os
from pathlib import Path
import subprocess

p = argparse.ArgumentParser()
p.add_argument("--bpc-cli", required=True)
p.add_argument("--msbuild", required=True)
p.add_argument("--work", required=True)
a = p.parse_args()
root = Path(a.work).resolve()
root.mkdir(parents=True, exist_ok=True)


def put(name, content):
    path = root / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content if isinstance(content, str) else json.dumps(content), encoding="utf-8")


put("bpc/extensions/fixture.bpc", {
    "format": 1,
    "backends": [{"id": "vs", "driver": "msbuild"}],
    "targets": [{"id": "amd64", "os": "windows", "arch": "AMD64", "toolchain": "v143",
                 "backend": "vs", "hosts": ["windows"], "configurations": ["Release"],
                 "scopes": ["full"], "msbuild_platform": "x64", "platform_toolset": "v143",
                 "public_libraries": {"engine": {"path": "engine/lib/public"},
                                      "sdk": {"path": "sdk/lib/public/x64"}}}]})
put("bpc/branches/fixture.bpc", {"id": "fixture", "workspace": "bpc/projects/all.bpc", "targets": ["amd64"]})
put("bpc/projects/all.bpc", {
    "projects": [
        {"id": "tiny", "kind": "static", "sources": ["tiny.cpp"], "library_set": "engine",
         "artifact_name": "tiny.lib", "abi": "windows-amd64-msvc143-Release-MD"},
        {"id": "consumer", "kind": "executable", "sources": ["consumer.cpp"],
         "source_dependencies": ["tiny"], "libraries": ["engine/lib/public/tiny.lib"]}],
    "scopes": {"full": ["consumer"]}})
put("tiny.cpp", "int tiny() { return 17; }\n")
put("consumer.cpp", "int tiny(); int main() { return tiny() == 17 ? 0 : 1; }\n")
env = os.environ.copy()
(root / "tmp").mkdir(exist_ok=True)
env["TEMP"] = env["TMP"] = str(root / "tmp")
subprocess.run([str(Path(a.bpc_cli).resolve()), "--root", str(root), "--branch", "fixture",
                "--target", "amd64", "--scope", "full"], check=True, env=env)
solution = root / "BPC-fixture-amd64-Release-full.sln"
subprocess.run([a.msbuild, str(solution), "/m:4", "/nologo", "/verbosity:minimal",
                "/p:Configuration=Release;Platform=x64"], check=True, env=env)
assert (root / "engine/lib/public/tiny.lib").is_file()
assert (root / "engine/lib/public/.bpc-abi/tiny.lib.json").is_file()
assert not (root / "sdk/lib/public/x64/tiny.lib").exists()
subprocess.run([str(root / "bpc/out/fixture-amd64/Release/consumer.exe")], check=True, env=env)
print("PASS: native .bpc -> parallel MSBuild -> public library publication -> downstream link -> executable")
