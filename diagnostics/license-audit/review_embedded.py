# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""Record reviewed embedded notices, hashes and literal project references.

This is an evidence index, not a detector of every dependency or a legal verdict.
Project references are declarations; no build is run to infer active linkage.
"""
import hashlib
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
REVIEWED = [
    ('SDK Snappy', 'BSD-3-Clause', 'source-sdk-2013-master/src/tier1/snappy.cpp'),
    ('SDK ToGL representative header', 'MIT-like TOGL CODE LICENSE; per-file scope', 'source-sdk-2013-master/src/public/togl/rendermechanism.h'),
    ('SDK zlib public header', 'Zlib; 1.2.5 header', 'source-sdk-2013-master/src/public/zlib/zlib.h'),
    ('SDK VMPI zlib header', 'Zlib; separate older copy', 'source-sdk-2013-master/src/utils/vmpi/ZLib/zlib.h'),
    ('SDK XZip implementation', 'Info-ZIP and modification notices', 'source-sdk-2013-master/src/public/XZip.cpp'),
    ('SDK SHA-1 implementation', 'public-domain origin; Valve wrapper notice retained', 'source-sdk-2013-master/src/tier1/checksum_sha1.cpp'),
    ('SDK ICE implementation', 'public-domain origin per source header', 'source-sdk-2013-master/src/mathlib/IceKey.cpp'),
    ('SDK qsort implementation', 'public-domain origin per source header', 'source-sdk-2013-master/src/tier1/qsort_s.cpp'),
    ('SDK LZMA decoder wrapper', 'public-domain origin; Valve wrapper notice retained', 'source-sdk-2013-master/src/tier1/lzmaDecoder.cpp'),
    ('SDK strptime portion', 'Apache-2.0 for the identified Google portion; other code separate', 'source-sdk-2013-master/src/gcsdk/steamextra/rtime.cpp'),
    ('SDK NvTriStrip README', 'no complete grant located in this local component; not assumed unrestricted', 'source-sdk-2013-master/src/utils/nvtristriplib/readme.txt'),
    ('bgfx progressive mesh example', 'MIT', 'Blue Engine Core/bgfx/bgfx-master/examples/42-bunnylod/progmesh.c'),
]


def main():
    tracked = set(subprocess.check_output(['git', 'ls-files', '-z'], cwd=ROOT).decode('utf-8').strip('\0').split('\0'))
    # Limit to ordinary existing project descriptions; generated BPC copies are redundant.
    projects = [(ROOT/p, (ROOT/p).read_text(encoding='utf-8-sig', errors='replace'))
                for p in tracked if p.endswith(('.vcxproj', '.vpc')) and (ROOT/p).is_file() and '.bpc.' not in p]
    records = []
    for component, license_name, path in REVIEWED:
        file = ROOT/path
        data = file.read_bytes()
        declared = []
        for project, text in projects:
            # Resolve literal MSBuild Include paths only. VPC/macro selection remains unproven.
            for value in re.findall(r'\bInclude="([^"]+)"', text):
                if '$' in value or '%' in value:
                    continue
                if (project.parent/value.replace('\\', '/')).resolve() == file.resolve():
                    declared.append(project.relative_to(ROOT).as_posix())
                    break
        records.append({'component': component, 'license_summary': license_name,
                        'path': path, 'sha256': hashlib.sha256(data).hexdigest(),
                        'tracked': path in tracked, 'declared_in_projects': declared})
    patterns = {
        'Stanford bunny derivatives': ['Blue Engine Core/bgfx/bgfx-master/examples/runtime/meshes/bunny*.bin'],
        'Light Transport Orb derivative': ['Blue Engine Core/bgfx/bgfx-master/examples/runtime/meshes/orb.bin'],
        'Normal map derivative': ['Blue Engine Core/bgfx/bgfx-master/examples/assets/textures/normalmap.png'],
        'Poly Haven aerial rocks derivatives': ['Blue Engine Core/bgfx/bgfx-master/examples/assets/textures/aerial_rocks*', 'Blue Engine Core/bgfx/bgfx-master/examples/runtime/textures/aerial_rocks*'],
        'Uffizi light probe derivatives': ['Blue Engine Core/bgfx/bgfx-master/examples/assets/textures/uffizi*', 'Blue Engine Core/bgfx/bgfx-master/examples/runtime/textures/uffizi*'],
        'Gutenberg excerpt': ['Blue Engine Core/bgfx/bgfx-master/examples/runtime/text/sherlock_holmes*'],
    }
    assets = []
    for group, globs in patterns.items():
        for file in sorted({p for glob in globs for p in ROOT.glob(glob) if p.is_file()}):
            path = file.relative_to(ROOT).as_posix()
            assets.append({'group': group, 'path': path, 'tracked': path in tracked,
                           'sha256': hashlib.sha256(file.read_bytes()).hexdigest(), 'bytes': file.stat().st_size})
    result = {'review_date': '2026-12-14', 'scope': 'selected embedded SDK notices and bgfx asset groups; not exhaustive',
              'source_notices': records, 'assets': assets}
    Path(__file__).with_name('embedded-review.json').write_text(json.dumps(result, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print(f'{len(records)} reviewed embedded sources, {len(assets)} mapped asset files')


if __name__ == '__main__':
    main()
