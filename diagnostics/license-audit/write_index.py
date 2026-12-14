# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
"""Build the repository's linked notice appendix from local evidence.

Run inventory.py first. The index includes bundled/optional code, not just linked
runtime code; labels summarize texts and never replace the original licenses.
"""
import json
from pathlib import Path
from urllib.parse import quote

ROOT = Path(__file__).resolve().parents[2]


def label(path, text):
    value = text.lower()
    if path == 'LICENSES/assets/CC-BY-4.0.txt':
        return 'CC-BY-4.0（通用许可文本；具体作者、作品及修改见素材说明）'
    if path == 'LICENSES/fonts/chp-fire.txt':
        return 'Cheap Fire 自定义免费许可；随附说明，修改/在线收录等需作者许可或联系'
    if path == 'LICENSES/fonts/visitor.txt':
        return 'Visitor 自定义 Freeware；保留说明，修改/营利分发需另行许可'
    if path == 'LICENSES/fonts/mias-scribblings-license.txt':
        return 'Mia’s Scribblings 自定义免费使用声明；原文包含商业使用署名/副本愿望'
    if path.endswith('LICENSE.txt') and path == 'LICENSE.txt':
        return 'Blue Engine Licensing Policy（自有代码）'
    if path.endswith('thirdpartylegalnotices.txt'):
        return '多项第三方条款合集，以原文逐项为准'
    if path == 'source-sdk-2013-master/LICENSE':
        return 'Source 1 SDK License（Valve 自定义许可）'
    if '/glslang/' in path:
        return 'BSD-3-Clause 等混合条款，预处理器及附属部分另见原文'
    if '/spirv-headers/' in path:
        return 'Khronos MIT 类条款；逐文件例外及 CC BY 内容另见原文'
    if '/Assets/LICENSE' in path:
        return '原文说明所列 Guerrilla 素材获准按 MIT 发布'
    if 'pngsuite' in path.lower():
        return 'PngSuite 自定义分发声明'
    if 'python-license' in path:
        return 'PSF/Python 历史许可合集'
    if 'gnu lesser general public license' in value:
        return 'LGPL-3.0（此份文本；版本选择以对应版权头为准）' if 'version 3,' in value else 'LGPL（版本见原文）'
    if 'gnu library general public license' in value:
        return 'Library GPL v2；OpenAL 源码版权头允许 v2 或以后版本'
    if 'cc0 1.0 universal' in value:
        return 'CC0-1.0'
    if 'sil open font license' in value:
        return 'SIL OFL（版本和保留字体名称见原文）'
    if 'alternative a - mit license' in value:
        return 'MIT OR Unlicense（双许可）'
    if '/edtaa3/' in path:
        return 'MIT / 公有领域（按原文对应代码范围）'
    if 'apache license' in value and ('version 2.0' in value or 'version 2,' in value):
        return 'Apache-2.0（附属/内含代码另查文件头）'
    if 'permission is hereby granted, free of charge' in value:
        return 'MIT 类许可（附属例外以原文为准）'
    if 'origin of this software must not be misrepresented' in value:
        return 'zlib 类许可'
    if 'redistribution and use' in value and 'binary form' in value:
        if 'neither' in value or 'may not be used to endorse' in value:
            return 'BSD-3-Clause 类许可（确切措辞见原文）'
        return 'BSD 类许可（确切条款见原文）'
    return '组合/自定义声明：需按链接原文核对，未推断统一 SPDX'


def main():
    inventory = json.loads((ROOT/'diagnostics/license-audit/inventory.json').read_text(encoding='utf-8'))
    lines = ['# 第三方许可证原文索引', '',
             '由 `python diagnostics/license-audit/inventory.py` 和 `python diagnostics/license-audit/write_index.py` 生成。',
             '许可证摘要依据本地文本，原文优先。包括可选依赖、测试素材和构建工具；列入不表示每个组件都已链接。',
             '“未跟踪”表示当前工作区有文件，不保证 Git 克隆后存在；依赖纳入发布时必须同时纳入对应声明。', '',
             '| 声明原文 | 许可摘要 | Git 状态 |', '| --- | --- | --- |']
    for notice in inventory['notices']:
        path = notice['path']
        text = (ROOT/path).read_text(encoding='utf-8-sig', errors='replace')
        summary = notice.get('reviewed_summary') or label(path, text)
        lines.append(f"| [{path}]({quote(path, safe='/')}) | {summary} | {'已跟踪' if notice['tracked'] else '未跟踪'} |")
    lines += ['', '## 已跟踪字体的内嵌许可证据', '',
              '以下是字体元数据，不等同于完整分发授权。没有许可字段的字体仍需原始授权依据。', '',
              '| 字体 | 内嵌许可或版权证据（节录） |', '| --- | --- |']
    for font in inventory['tracked_fonts']:
        names = font.get('names', {})
        evidence = names.get('13', []) + names.get('14', [])
        if not evidence:
            evidence = ['未找到 name ID 13/14 许可字段；版权：'] + names.get('0', [])
        text = ' / '.join(evidence).replace('\n', ' ').replace('\r', ' ').replace('|', '\\|')[:420]
        path = font['path']
        lines.append(f'| [{path}]({quote(path, safe="/")}) | {text} |')
    (ROOT/'THIRD_PARTY_LICENSE_INDEX.md').write_text('\n'.join(lines)+'\n', encoding='utf-8')


if __name__ == '__main__':
    main()
