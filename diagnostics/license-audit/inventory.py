# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""Read-only license/notice inventory and tracked font metadata; no uploads.

Labels are evidence, not automatic license compatibility decisions.
"""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
OUT = Path(__file__).resolve().parent
SKIP = {'.git', '.vs', '_deps', 'build', 'Build', 'dist', 'install',
        'bridge-staging', '__pycache__', 'CMakeFiles', 'Debug', 'Release'}


def font_names(path):
    data = path.read_bytes()
    result = {}
    count = struct.unpack_from('>H', data, 4)[0]
    for i in range(count):
        tag, _, offset, size = struct.unpack_from('>4sIII', data, 12 + 16*i)
        if tag != b'name':
            continue
        _, entries, strings = struct.unpack_from('>HHH', data, offset)
        for j in range(entries):
            platform, encoding, language, name, length, start = struct.unpack_from(
                '>HHHHHH', data, offset + 6 + 12*j)
            if name not in (0, 1, 8, 13, 14):
                continue
            raw = data[offset+strings+start:offset+strings+start+length]
            text = raw.decode('utf-16-be' if platform in (0, 3) else 'mac_roman', errors='replace')
            result.setdefault(str(name), [])
            if text not in result[str(name)]:
                result[str(name)].append(text)
    return result


def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    tracked = set(subprocess.check_output(['git', 'ls-files', '-z'], cwd=ROOT)
                  .decode('utf-8').strip('\0').split('\0'))
    notices = []
    for directory, folders, files in os.walk(ROOT):
        folders[:] = sorted(f for f in folders if f not in SKIP)
        for name in sorted(files):
            lower = name.lower()
            file = Path(directory) / name
            relative = file.relative_to(ROOT).as_posix()
            if relative == 'THIRD_PARTY_LICENSE_INDEX.md':
                continue
            if file.suffix.lower() in {'.py', '.json', '.ps1', '.sh'}:
                # Audit scripts/receipts mentioning "license" are not license texts.
                continue
            saved_notice = relative.startswith('LICENSES/') and lower.endswith('.txt')
            if not saved_notice and not any(word in lower for word in ('license', 'licence', 'copying', 'copyright', 'legalnotice')) and not lower.startswith('notice'):
                continue
            data = file.read_bytes()
            notices.append({'path': relative, 'tracked': relative in tracked,
                            'sha256': hashlib.sha256(data).hexdigest(),
                            'opening': data.decode('utf-8-sig', errors='replace')[:900]})
    fonts = []
    # Some components carry the complete notice in source headers, not LICENSE files.
    reviewed_path = OUT / 'embedded-review.json'
    if reviewed_path.is_file():
        known = {item['path'] for item in notices}
        for item in json.loads(reviewed_path.read_text(encoding='utf-8'))['source_notices']:
            relative = item['path']
            if relative in known:
                continue
            data = (ROOT / relative).read_bytes()
            notices.append({'path': relative, 'tracked': relative in tracked,
                            'sha256': hashlib.sha256(data).hexdigest(),
                            'opening': data.decode('utf-8-sig', errors='replace')[:900],
                            'reviewed_summary': item['license_summary']})
        notices.sort(key=lambda item: item['path'])
    for relative in sorted(tracked):
        path = ROOT / relative
        if path.suffix.lower() in ('.ttf', '.otf') and path.is_file():
            try:
                fonts.append({'path': relative, 'names': font_names(path)})
            except (ValueError, struct.error, IndexError) as exc:
                fonts.append({'path': relative, 'error': str(exc)})
    binaries = sorted(p for p in tracked if Path(p).suffix.lower() in
                      {'.lib', '.dll', '.a', '.so', '.dylib', '.exe'})
    result = {'scope': 'working tree excluding generated/download/staging directories; tracked fonts and native libraries separately',
              'tracked_paths': len(tracked), 'notices': notices,
              'tracked_native_binaries': binaries, 'tracked_fonts': fonts}
    (OUT / 'inventory.json').write_text(json.dumps(result, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print(f'{len(notices)} notice candidates; {len(fonts)} tracked fonts; {len(binaries)} tracked native binaries')
    for font in fonts:
        names = font.get('names', {})
        selected = names.get('13', []) + names.get('14', [])
        if not selected:
            selected = names.get('0', [])
        print(font['path'] + ': ' + ' / '.join(selected).replace('\n', ' ')[:350])


if __name__ == '__main__':
    main()
