#!/usr/bin/env python3
"""Gera core/rom_sprites.h a partir de tools/hero_tables.json (padroes 8 px do ROM)."""
import json, os
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
t = json.load(open(os.path.join(ROOT, 'tools', 'hero_tables.json')))
MAP = {'hero': 'ART_HERO', 'bat_0': 'ART_BAT', 'bat_1': 'ART_BAT', 'bat_2': 'ART_BAT',
       'spider': 'ART_SPIDER', 'creature': 'ART_SNAKE', 'dynamite_0': 'ART_DYN', 'dynamite_1': 'ART_DYN',
       'dynamite_2': 'ART_DYN', 'explosion_0': 'ART_EXPL', 'explosion_1': 'ART_EXPL', 'explosion_2': 'ART_EXPL',
       'survivor': 'ART_MINER', 'light': 'ART_LAMP', 'lives': 'ART_HERO', 'raft': 'ART_ROCK'}
out = ['/* gerado por tools/gen_sprites_header.py - padroes de sprite extraidos do ROM */\n']
entries = []
for name, rows in t['sprites'].items():
    if name not in MAP:
        continue
    arr = ','.join(f'0x{b:02X}' for b in rows)
    out.append(f'static const unsigned char PAT_{name}[] = {{{arr}}};\n')
    entries.append((name, MAP[name], f'PAT_{name}', len(rows)))
out.append('typedef struct { const char *name; int asset; const unsigned char *rows; int len; } RomPat;\n')
out.append('static const RomPat ROM_PATS[] = {\n')
for n, a, p, l in entries:
    out.append(f'  {{"{n}", {a}, {p}, {l}}},\n')
out.append('};\n')
out.append(f'static const int ROM_PATS_N = {len(entries)};\n')
open(os.path.join(ROOT, 'core', 'rom_sprites.h'), 'w').write(''.join(out))
print('padroes:', len(entries))
