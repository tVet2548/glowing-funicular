#!/usr/bin/env python3
"""Things that silently break a release: the mod id the other mods look for, a version that does not match the changelog,
a missing translation. Exit code 1 on any problem."""
import json, pathlib, re, sys
root = pathlib.Path(__file__).resolve().parent.parent
mod = json.load(open(root / 'mod.json'))
bad = []
if mod['id'] != 'eclipse.ffmpeg-api': bad.append(f"id is {mod['id']!r}: Echo, XdBot and Eclipse test for 'eclipse.ffmpeg-api' and refuse to render without it")
if mod['name'] != 'FFmpeg API Extended' or mod.get('developer') != 'Luminol': bad.append('name/developer must be FFmpeg API Extended / Luminol')
v = re.fullmatch(r'v(\d+)\.(\d+)\.(\d+)', mod['version'])
if not v or (int(v[1]), int(v[2])) < (2, 0): bad.append(f"version {mod['version']} must be >= v2.0.0 (Echo asks for >=v2.0.0)")
if mod['id'] in (mod.get('incompatibilities') or {}): bad.append('mod is incompatible with itself')
if mod.get('gd') != {'win': '*', 'android': '*', 'mac': '*'}: bad.append('gd must be "*" on win/android/mac (the mod uses no GD bindings)')
if 'include/*.hpp' not in mod.get('api', {}).get('include', []): bad.append('api.include must export include/*.hpp')
if not re.search(rf"^# {re.escape(mod['version'])}\b", (root / 'changelog.md').read_text(), re.M): bad.append(f"changelog.md has no '# {mod['version']}' heading")
for f in ('logo.png', 'about.md', 'support.md', 'LICENSE'):
    if not (root / f).exists(): bad.append(f'{f} is missing')
pairs = ['README', 'BUILD_GUIDE', 'TODO'] + sorted({'docs/' + re.sub(r'(\.vi)?\.md$', '', p.name) for p in (root / 'docs').glob('*.md')})
for base in pairs:
    for suffix in ('.md', '.vi.md'):
        if not (root / (base + suffix)).exists(): bad.append(f'{base}{suffix} is missing (every document exists in English and Vietnamese)')
print('FAIL ' + '; '.join(bad) if bad else f"PASS project: id {mod['id']}, {mod['name']} by {mod['developer']} {mod['version']}, changelog matches, {len(pairs)} documents in both languages")
sys.exit(1 if bad else 0)
