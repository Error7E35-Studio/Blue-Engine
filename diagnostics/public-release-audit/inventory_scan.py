# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""Local publication inventory and redacted secret-pattern scan. No uploads."""
import collections
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
OUT = Path(__file__).resolve().parent
PATTERNS = {
    "private-key": rb"-----BEGIN (?:RSA |EC |OPENSSH |DSA |ENCRYPTED )?PRIVATE KEY-----",
    "github-token": rb"\b(?:gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{35,})\b",
    "openai-token": rb"\bsk-(?:proj-|svcacct-)?[A-Za-z0-9_-]{32,}\b",
    "aws-access-id": rb"\b(?:AKIA|ASIA)[A-Z0-9]{16}\b",
    "slack-token": rb"\bxox[baprs]-[A-Za-z0-9-]{20,}\b",
    "credential-in-url": rb"\bhttps?://[^\s/:@\"']{1,100}:[^\s/@\"']{3,100}@",
}
EXCLUDE_PARTS = {".git", ".vs", "_deps", "bridge-staging", "build", "Build", "CMakeFiles", "dist", "__pycache__", "Debug", "Release", "x64"}


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT)


def main():
    tracked = [p.decode("utf-8", "replace") for p in git("ls-files", "-z").split(b"\0") if p]
    selected = {ROOT / p for p in tracked}
    for folder in ("Bridge", "Blue Engine Core", "tools", "bpc", "diagnostics"):
        for file in (ROOT / folder).rglob("*"):
            if file.is_file() and file.suffix.lower() in {".cpp", ".h", ".inl", ".c", ".cc", ".py", ".ps1", ".sh", ".json", ".toml", ".yml", ".bpc", ".md"}:
                if not any(part in EXCLUDE_PARTS for part in file.relative_to(ROOT).parts):
                    selected.add(file)
    matches, skipped, scanned = [], [], 0
    for file in sorted(selected):
        if not file.is_file():
            continue
        rel = file.relative_to(ROOT).as_posix()
        if file.stat().st_size > 4 * 1024 * 1024:
            skipped.append({"path": rel, "reason": "over-4MiB"})
            continue
        data = file.read_bytes()
        if b"\0" in data[:8192]:
            continue
        scanned += 1
        for label, pattern in PATTERNS.items():
            for match in re.finditer(pattern, data):
                # Never include a matching credential's bytes in reports/output.
                matches.append({"path": rel, "line": data.count(b"\n", 0, match.start()) + 1, "pattern": label})
    result = {"tracked_paths": len(tracked), "existing_selected_paths": sum(p.is_file() for p in selected),
              "scanned_text_files": scanned, "pattern_matches_redacted": matches, "size_skips": skipped,
              "history_commit_count": int(git("rev-list", "--count", "HEAD")),
              "limitation": "Pattern scan, not credential validity verification. Historical file contents not scanned. Untracked vendor/build/data directories are not publication candidates here."}
    (OUT / "publication-inventory.json").write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({k: v for k, v in result.items() if k not in {"size_skips", "limitation"}}, ensure_ascii=False))


if __name__ == "__main__":
    main()
