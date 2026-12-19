#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The Blueberry Pie OS Authors
# Usage: tools/update-copyright.py [SCAN_OUTPUT]
#        tools/update-copyright.py --check-patches
from pathlib import Path
from fnmatch import fnmatchcase
import re
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parent.parent
tracked = subprocess.run(['git', 'ls-files'], cwd=root, text=True, capture_output=True, check=True).stdout.split('\n')
files = sorted(path for path in tracked if path
               and path.split('/')[0] not in {'.github', 'LICENSES'}
               and not Path(path).name.startswith('.git')
               and path not in {'tools/check-licenses.sh', 'tools/update-copyright.py'})

def paragraphs(text):
    result = []
    for block in text.split('\n\n'):
        values = {}; key = None
        for line in block.splitlines():
            if line.startswith(' ') and key:
                values[key] += '\n' + line[1:]
            elif ':' in line:
                key, value = line.split(':', 1); values[key] = value.lstrip()
        if values:
            result.append(values)
    return result

check_patches = sys.argv[1:] == ['--check-patches']
if check_patches:
    files = [path for path in files if path.startswith('patches/linux/')]
previous = paragraphs((root / 'debian/copyright').read_text())
notices = [p for p in previous if 'Files' in p]
try:
    scan = subprocess.run(['licensecheck', '--copyright', '--machine', '--shortname-scheme=spdx', '--lines=0',
                           '--check=.*', '--ignore=^$'] + files, cwd=root, text=True, capture_output=True, check=True)
except (OSError, subprocess.CalledProcessError) as error:
    raise SystemExit('licensecheck failed: %s' % error)
if len(sys.argv) > 1 and not check_patches:
    Path(sys.argv[1]).write_text(scan.stdout)
results = {}
for line in scan.stdout.splitlines():
    row = line.split('\t', 2)
    if len(row) == 3:
        results[row[0]] = row[1:]

def canonical(path):
    found = None
    for stanza in notices:
        if any(fnmatchcase(path, pattern) for pattern in stanza['Files'].split()):
            found = stanza
    return found

def expression(value):
    return value.replace('GPL-2.0+', 'GPL-2.0-or-later').replace('GPL-2.0 WITH', 'GPL-2.0-only WITH').replace('GPL-2.0 ', 'GPL-2.0-only ') if value != 'GPL-2.0' else 'GPL-2.0-only'

def declared(text):
    found = re.search(r'SPDX-License-Identifier:\s*([^\r\n]+)', text[:4000])
    if not found:
        return None
    value = found[1].split('*/')[0].split('-->')[0].strip()
    value = expression(value)
    value = value.replace('GPL-2.0)', 'GPL-2.0-only)').replace('GPL-1.0+', 'GPL-1.0-or-later')
    return value

def patch_license(text):
    values = []
    for path in re.findall(r'^\+\+\+ b/(\S+)', text, re.M):
        source = root / 'third_party/linux' / path
        if source.exists():
            source_expr = declared(source.read_text())
            if not source_expr:
                old = canonical('third_party/linux/' + path)
                source_expr = old['License'].split('\n')[0] if old else None
        else:
            source_expr = 'GPL-2.0-only'
        if source_expr:
            values.append(source_expr)
    if any('GPL-2.0-only' in v or v == 'GPL-2.0' for v in values):
        return 'BSD-2-Clause AND GPL-2.0-only'
    if any('GPL-2.0-or-later' in v for v in values):
        return 'BSD-2-Clause AND GPL-2.0-or-later'
    permissive = sorted({name for v in values for name in ('MIT', 'X11', 'HPND-sell-variant') if name in v.replace('(', ' ').replace(')', ' ').split()})
    if permissive:
        return 'BSD-2-Clause AND ' + ' AND '.join(permissive)
    return 'BSD-2-Clause'

def patch_targets(text):
    return [path for path in re.findall(r'^\+\+\+ b/(\S+)', text, re.M) if (root / 'third_party/linux' / path).is_file()]

def licence_block(text):
    lines = []
    comment = False
    for line in text.split('\n'):
        stripped = line.strip()
        if comment or not stripped or stripped.startswith(('//', '/*', '*')):
            lines.append(line)
            if stripped.startswith('/*'):
                comment = '*/' not in stripped[2:]
            elif comment and '*/' in stripped:
                comment = False
            continue
        break
    return '\n'.join(lines) + '\n'

def base_holders():
    targets = sorted({target for path in files if path.startswith('patches/linux/')
                      for target in patch_targets((root / path).read_text())})
    if not targets:
        return {}
    with tempfile.TemporaryDirectory() as scratch:
        for target in targets:
            head = Path(scratch) / target
            head.parent.mkdir(parents=True, exist_ok=True)
            head.write_text(licence_block((root / 'third_party/linux' / target).read_text()))
        try:
            heads = subprocess.run(['licensecheck', '--copyright', '--machine', '--shortname-scheme=spdx', '--lines=0',
                                    '--check=.*', '--ignore=^$'] + targets, cwd=scratch, text=True, capture_output=True, check=True)
        except (OSError, subprocess.CalledProcessError) as error:
            raise SystemExit('licensecheck failed: %s' % error)
    found = {}
    for line in heads.stdout.splitlines():
        row = line.split('\t', 2)
        if len(row) == 3 and row[2] != '*No copyright*':
            found[row[0]] = [part.replace(' */', '').strip() for part in row[2].split(' / ')]
    return found

holders = base_holders()

def mit_notice(text):
    start = text.find('Permission is hereby granted')
    if start < 0:
        return ''
    lines = [re.sub(r'^\s*\*?\s?', '', line).rstrip() for line in text[start:text.find('*/', start)].split('\n')]
    ends = [i for i, line in enumerate(lines) if line.endswith('SOFTWARE.')]
    return '\n'.join(lines[:ends[-1] + 1]) if ends else ''

groups = {}
for path in files:
    text = (root / path).read_text()
    detected, copyright = results.get(path, ('UNKNOWN', '*No copyright*'))
    old = canonical(path)
    if path.startswith('third_party/'):
        if not old:
            raise SystemExit('missing vendored metadata: ' + path)
        licence = old['License'].split('\n')[0]
        copyright = old.get('Copyright', 'No copyright notice.')
    elif path.startswith('patches/linux/'):
        licence = patch_license(text)
        parts = [part for part in copyright.split(' / ') if part != '*No copyright*']
        if '2026 The Blueberry Pie OS Authors' not in parts:
            parts.insert(0, '2026 The Blueberry Pie OS Authors')
        parts += [holder for target in patch_targets(text) for holder in holders.get(target, [])]
        copyright = ' / '.join(parts)
    else:
        licence = declared(text) or 'BSD-2-Clause'
        head = '\n'.join(text.split('\n')[:40])
        copyright = ' / '.join(part for part in copyright.split(' / ') if part in head) or '*No copyright*'
        if licence == 'BSD-2-Clause' and copyright == '*No copyright*':
            copyright = '2026 The Blueberry Pie OS Authors'
    if path.startswith('debian/'):
        copyright = '2026 The Blueberry Pie OS Authors'
    copyright = copyright.replace(' -->', '').replace(' */', '').strip()
    if copyright == '*No copyright*':
        copyright = 'No copyright notice.'
    copyright = ' / '.join(dict.fromkeys(copyright.split(' / ')))
    notice = mit_notice(text) if path.startswith('third_party/') and licence == 'MIT' else ''
    groups.setdefault((licence, copyright, notice), []).append(path)

if check_patches:
    wrong = []
    for (licence, copyright, notice), paths in sorted(groups.items()):
        for path in paths:
            old = canonical(path)
            have = (old['License'].split('\n')[0], old.get('Copyright', '')) if old else None
            if have != (licence, copyright.replace('\n', ' / ')) and have != (licence, copyright):
                wrong.append('%s: its stanza has %s, the patch has %s' % (path, have, (licence, copyright)))
    for line in wrong:
        print(line)
    if wrong:
        raise SystemExit('patch holders differ from their stanzas; run tools/update-copyright.py')
    print('patches:', len(files), 'holders and licences match their stanzas')
    raise SystemExit(0)
header = ['Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/',
          'Upstream-Name: piegpu', 'Source: https://github.com/blueberrypieos/piegpu',
          'License: GPL-2.0-only', 'Files-Excluded: *', 'Files-Included:'] + [' ' + path for path in files]
output = ['\n'.join(header)]
def indent(text):
    return '\n'.join(' ' + line.rstrip() if line.strip() else ' .' for line in text.expandtabs().strip('\n').split('\n'))
for (licence, copyright, notice), paths in sorted(groups.items()):
    output.append('Files: ' + '\n '.join(paths) + '\nCopyright: ' + copyright.replace('\n', '\n ') + '\nLicense: ' + licence
                  + ('\n' + indent(notice) if notice else ''))
def licence_text(name):
    parts = name.split(' with ')
    texts = [(root / 'LICENSES' / (parts[0] + '.txt')).read_text().strip('\n')]
    if len(parts) == 2:
        texts.append((root / 'LICENSES' / (parts[1].removesuffix(' exception') + '.txt')).read_text().strip('\n'))
    return name + '\n' + indent('\n\n'.join(texts))
names = {part.strip('()') for licence, copyright, notice in groups for part in re.split(' AND | OR ', licence)}
for name in sorted(names):
    output.append('License: ' + licence_text(name))
(root / 'debian/copyright').write_text('\n\n'.join(output) + '\n')
print('copyright: generated', len(files), 'files in', len(groups), 'groups')
