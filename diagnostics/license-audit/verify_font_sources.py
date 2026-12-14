# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""Compare bundled fonts with archives linked by bgfx's attribution document.

Reads ZIP entries in memory; never extracts or executes downloaded content.
Only hashes and small README/license text evidence are retained.
"""
from concurrent.futures import ThreadPoolExecutor
import hashlib
from io import BytesIO
import json
from pathlib import Path
import sys
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[2]
FONTS = ROOT/'Blue Engine Core/bgfx/bgfx-master/examples/runtime/font'
CASES = {'bleeding-cowboys': 'bleeding_cowboys.ttf',
         'mias-scribblings': 'mias_scribblings.ttf',
         'cheap-fire': 'chp-fire.ttf', 'ruritania': 'ruritania.ttf',
         'visitor': 'visitor1.ttf'}


def inspect(case):
    slug, local = case
    url = 'https://dl.dafont.com/dl/?f=' + slug.replace('-', '_')
    result = {'font': local, 'page': 'https://www.dafont.com/'+slug+'.font',
              'archive_url': url, 'local_sha256': hashlib.sha256((FONTS/local).read_bytes()).hexdigest()}
    try:
        request = urllib.request.Request(url, headers={'User-Agent': 'BlueEngine-License-Audit/1.0'})
        with urllib.request.urlopen(request, timeout=18) as response:
            data = response.read(8*1024*1024+1)
        if len(data) > 8*1024*1024:
            raise ValueError('archive exceeds size limit')
        result['archive_sha256'] = hashlib.sha256(data).hexdigest()
        result['font_entries'] = []
        result['text_entries'] = []
        with zipfile.ZipFile(BytesIO(data)) as archive:
            for item in archive.infolist():
                if item.file_size > 2*1024*1024 or item.is_dir():
                    continue
                name = item.filename.lower()
                if name.endswith(('.ttf', '.otf')):
                    digest = hashlib.sha256(archive.read(item)).hexdigest()
                    result['font_entries'].append({'name': item.filename, 'sha256': digest,
                                                  'exact_local_match': digest == result['local_sha256']})
                elif name.endswith(('.txt', '.md', '.html', '.htm')) and item.file_size <= 65536:
                    raw = archive.read(item)
                    try:
                        text = raw.decode('utf-8-sig')
                    except UnicodeDecodeError:
                        text = raw.decode('cp1252', errors='replace')
                    result['text_entries'].append({'name': item.filename, 'text': text[:12000]})
    except Exception as exc:
        result['error'] = str(exc)
    return result


if __name__ == '__main__':
    output = Path(__file__).with_name('font-source-evidence.json')
    if '--offline' in sys.argv:
        evidence = json.loads(output.read_text(encoding='utf-8'))
    else:
        with ThreadPoolExecutor(max_workers=5) as executor:
            evidence = list(executor.map(inspect, CASES.items()))
        output.write_text(json.dumps(evidence, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    destination = ROOT/'LICENSES/fonts'
    destination.mkdir(parents=True, exist_ok=True)
    notice_names = {'mias_scribblings.ttf': 'mias-scribblings-license.txt',
                    'chp-fire.ttf': 'chp-fire.txt', 'visitor1.ttf': 'visitor.txt'}
    for entry in evidence:
        if any(f['exact_local_match'] for f in entry.get('font_entries', [])):
            for text_entry in entry.get('text_entries', []):
                if entry['font'] in notice_names:
                    # Preserve the original required filenames for Cheap Fire/Visitor.
                    text = text_entry['text'].replace('\r\r\n', '\n').replace('\r\n', '\n').replace('\r', '\n')
                    (destination/notice_names[entry['font']]).write_text(text, encoding='utf-8')
        print(entry['font'], entry.get('error', ''),
              'exact match:', any(f['exact_local_match'] for f in entry.get('font_entries', [])),
              'texts:', [f['name'] for f in entry.get('text_entries', [])])
