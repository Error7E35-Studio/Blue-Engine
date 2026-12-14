# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""Fetch fixed-version license texts from the license publishers, not code.

OFL publisher's example copyright header is excluded; actual font copyright
notices remain in the fonts and inventory. No component is relicensed here.
"""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import urllib.request

ROOT = Path(__file__).resolve().parents[2]
SOURCES = [
    ('LICENSES/Apache-2.0.txt', 'https://www.apache.org/licenses/LICENSE-2.0.txt', None),
    ('LICENSES/OFL-1.1.txt', 'https://openfontlicense.org/documents/OFL.txt', 'SIL OPEN FONT LICENSE Version 1.1'),
    ('LICENSES/assets/CC-BY-4.0.txt', 'https://creativecommons.org/licenses/by/4.0/legalcode.txt', None),
]


def fetch(item):
    name, url, start = item
    request = urllib.request.Request(url, headers={'User-Agent': 'Mozilla/5.0'})
    try:
        with urllib.request.urlopen(request, timeout=20) as response:
            raw = response.read(100000)
    except Exception as exc:
        return {'path': name, 'source': url, 'error': str(exc)}
    text = raw.decode('utf-8-sig')
    if start:
        text = text[text.index(start):]
    assert '<html' not in text.lower()
    data = text.encode('utf-8')
    path = ROOT/name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return {'path': name, 'source': url, 'source_sha256': hashlib.sha256(raw).hexdigest(),
            'saved_sha256': hashlib.sha256(data).hexdigest(), 'publisher_example_header_removed': bool(start)}


if __name__ == '__main__':
    with ThreadPoolExecutor(max_workers=3) as executor:
        evidence = list(executor.map(fetch, SOURCES))
    Path(__file__).with_name('standard-license-sources.json').write_text(json.dumps(evidence, indent=2)+'\n', encoding='utf-8')
    for item in evidence:
        print(item['path'], item.get('error', 'saved with publisher/hash evidence'))
