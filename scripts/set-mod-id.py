#!/usr/bin/env python3
"""Sets the mod id / developer in mod.json.
   set-mod-id.py dropin              id eclipse.ffmpeg-api  (replaces the original mod; other mods that depend on it keep working)
   set-mod-id.py <yourname>          id <yourname>.ffmpeg-api (publishable under your own name; conflicts with the original)
Nothing else in the project depends on the id."""
import json, pathlib, re, sys
p = pathlib.Path(__file__).resolve().parent.parent / 'mod.json'
m = json.loads(p.read_text())
if len(sys.argv) != 2: sys.exit(__doc__)
who = sys.argv[1].lower()
if who == 'dropin':
    m['id'] = 'eclipse.ffmpeg-api'
    m.pop('incompatibilities', None)           # a mod cannot be incompatible with itself
else:
    if not re.fullmatch(r'[a-z0-9_-]+', who): sys.exit('name: lowercase letters, digits, - and _ only')
    m['id'] = f'{who}.ffmpeg-api'; m['developer'] = who
    m['incompatibilities'] = {'eclipse.ffmpeg-api': '*'}
p.write_text(json.dumps(m, indent='\t') + '\n')
print('id =', m['id'], '| developer =', m.get('developer'))
