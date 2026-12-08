#!/usr/bin/env python3
"""mod.json and src/settings_defs.hpp must describe the same settings with the same defaults and danger flags, every default
must be one of the offered options / inside the range, and every key read by config::fromSettings must exist."""
import json, re, sys, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
mod = json.load(open(root / 'mod.json'))['settings']
hdr = (root / 'src/settings_defs.hpp').read_text()
defs = {m[0]: m for m in re.findall(r'\{"([\w-]+)", \'(\w)\', (true|false), (-?\d+), "([^"]*)", (true|false)\}', hdr)}
bad = []
for key, (k, kind, b, i, s, danger) in defs.items():
    d = mod.get(key)
    if not d: bad.append(f'{key}: missing from mod.json'); continue
    t = {'b': 'bool', 'i': 'int', 's': 'string'}[kind]
    if d['type'] != t: bad.append(f'{key}: type {d["type"]} != {t}')
    want = (b == 'true') if kind == 'b' else int(i) if kind == 'i' else s
    if d['default'] != want: bad.append(f'{key}: default {d["default"]!r} != {want!r}')
    if kind == 's' and d['default'] not in d['one-of']: bad.append(f'{key}: default not in one-of')
    if kind == 'i' and not d['min'] <= d['default'] <= d['max']: bad.append(f'{key}: default outside min/max')
    red = 'ADVANCED' in d['name'] and '<cr>' in d['description']
    if red != (danger == 'true'): bad.append(f'{key}: danger flag {danger} but name/description {"are" if red else "are not"} marked')
cfg = (root / 'src/config.hpp').read_text()
for key in re.findall(r'\b[bis]\("([\w-]+)"\)', cfg):
    if key not in mod: bad.append(f'{key}: read by config.hpp but not in mod.json')
for key, d in mod.items():
    if d['type'] not in ('title', 'info', 'button') and key not in defs: bad.append(f'{key}: in mod.json but not in settings_defs.hpp')
ph = (root / 'src/presets.hpp').read_text()
pres = re.findall(r'\{"([^"]+)", R"JSON\((.*?)\)JSON"\}', ph)
if [n for n, _ in pres] != mod['preset']['one-of']: bad.append(f"preset dropdown {mod['preset']['one-of']} != presets.hpp {[n for n, _ in pres]}")
for name, text in pres:
    for k, v in json.loads(text).items():
        d = mod.get(k)
        if not d or d['type'] in ('button', 'title', 'info'): bad.append(f'preset {name}: {k} is not a setting'); continue
        t = {bool: 'bool', int: 'int', str: 'string'}[type(v)]
        if d['type'] != t: bad.append(f'preset {name}: {k} is {t}, mod.json says {d["type"]}'); continue
        if t == 'string' and v not in d['one-of']: bad.append(f'preset {name}: {k}={v!r} is not an option')
        if t == 'int' and not d['min'] <= v <= d['max']: bad.append(f'preset {name}: {k}={v} outside {d["min"]}..{d["max"]}')
print('FAIL ' + '; '.join(bad) if bad else f'PASS settings: {len(defs)} settings agree between mod.json, settings_defs.hpp and config.hpp, {len(pres)} presets valid ({sum(1 for k in defs.values() if k[5]=="true")} marked advanced/red)')
sys.exit(1 if bad else 0)
