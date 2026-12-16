#!/usr/bin/env python3
"""Extrai sprites e tabelas do disassembly do H.E.R.O. (Omegamatrix) e confere
cada byte contra a ROM (8 KB, bankswitch F8).

Gera tools/hero_tables.json. Uso: python3 tools/extract_hero.py [rom.a26]
"""
import json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASM = os.path.join(ROOT, 'ref', 'hero.asm')
ROM = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'ref', 'full', 'hero.a26')
OUT = os.path.join(ROOT, 'tools', 'hero_tables.json')

# blocos: nome -> (endereco, tamanho)
SPRITES = {
    'hero':      (0xDAE3, 25),   # Roderick Hero: helice + corpo (24 linhas + 0)
    'survivor':  (0xDACB, 13),   # rosto do sobrevivente/minerador
    'bat_0':     (0xDB41, 12),
    'bat_1':     (0xDB4D, 12),
    'bat_2':     (0xDB59, 12),
    'spider':    (0xDB1C, 13),
    'creature':  (0xDB06, 12),
    'dynamite_0': (0xDA26, 13),
    'dynamite_1': (0xDA33, 13),
    'dynamite_2': (0xDA40, 13),
    'explosion_0': (0xDA4D, 11),
    'explosion_1': (0xDA58, 13),
    'explosion_2': (0xDA65, 12),
    'light':     (0xDB64, 12),   # LightGfx (14 bytes no asm; 12 uteis)
    'lives':     (0xDDA9, 14),   # LivesGfx
    'power_0':   (0xDE72, 5),    # PowerOne
    'power_1':   (0xDE77, 5),    # PowerTwo
    'power_2':   (0xDE7C, 5),    # PowerThree
    'raft':      (0xDA97, 2),
}
DIGITS = {'0': 0xDF00, '1': 0xDF08, '2': 0xDF10, '3': 0xDF18, '4': 0xDF20,
          '5': 0xDF28, '6': 0xDF30, '7': 0xDF38, '8': 0xDF40, '9': 0xDF48}
TABLES = {
    'PF0': (0xF700, 256), 'PF1': (0xF800, 256), 'PF2': (0xF900, 256),
    'MidPF1': (0xFA00, 256), 'TopBotPF1': (0xFB00, 256),
    'MidPF2': (0xFC00, 256), 'TopBotPF2': (0xFD00, 256), 'BreakableWallTab': (0xFE00, 256),
    'screen_start': (0xFF00, 20), 'screen_end': (0xFF14, 20), 'last_room': (0xFF28, 20),
    'color_base': (0xFF6A, 3), 'score_power': (0xD03D, 20), 'score_level': (0xD051, 20),
    'last_survivor_room': (0xD065, 20), 'select_level': (0xFF6D, 5),
    'init_ram': (0xFF72, 25), 'rise_table': (0xFFB0, 8), 'nu_siz': (0xFF3E, 4),
}


def main():
    rom = open(ROM, 'rb').read()
    assert len(rom) == 8192, len(rom)
    lines = open(ASM, 'rb').read().decode('latin-1').split('\n')
    mem = {}
    for l in lines:
        code = l.split(';')[0].strip()
        if not code.startswith('.byte'):
            continue
        addrs = re.findall(r'\$([0-9A-Fa-f]{4})', l)
        if not addrs:
            continue
        addr = int(addrs[-1], 16)
        toks = [t.strip() for t in code[len('.byte'):].split(',') if t.strip()]
        if all(re.fullmatch(r'\$[0-9A-Fa-f]{2}', t) for t in toks):
            for i, t in enumerate(toks):
                mem[addr + i] = int(t[1:], 16)

    def block(addr, n):
        # usa o byte do .asm quando o listing traz o endereco; senao le da ROM
        out = []
        for i in range(n):
            out.append(mem[addr + i] if (addr + i) in mem else rom_byte(addr + i))
        return out

    def rom_byte(addr):
        # $D000-$DFFF = banco 0 (offset 0); $F000-$FFFF = banco 1 (offset 0x1000)
        if addr < 0xE000:
            return rom[addr - 0xD000]
        return rom[0x1000 + (addr - 0xF000)]

    checked = matched = 0
    sprites = {}
    for name, (a, n) in SPRITES.items():
        b = block(a, n)
        sprites[name] = b
        for i, v in enumerate(b):
            if (a + i) in mem:
                checked += 1
                matched += (rom_byte(a + i) == v)
    digits = {}
    for d, a in DIGITS.items():
        b = block(a, 8)
        digits[d] = b
        for i, v in enumerate(b):
            if (a + i) in mem:
                checked += 1
                matched += (rom_byte(a + i) == v)
    tables = {}
    for name, (a, n) in TABLES.items():
        try:
            b = block(a, n)
        except KeyError as e:
            print('aviso tabela', name, e)
            continue
        tables[name] = b
        for i, v in enumerate(b):
            if (a + i) in mem:
                checked += 1
                matched += (rom_byte(a + i) == v)

    out = {'source': 'Third Party/H.E.R.O. (1984) (Activision) - Omegamatrix.asm',
           'rom_sha1': '282f94817401e3725c622b73a0c05685ce761783',
           'sprites': sprites, 'digits': digits, 'tables': tables,
           'bytes_checked': checked, 'bytes_match': matched}
    json.dump(out, open(OUT, 'w'))
    print(f'sprites={len(sprites)} digits={len(digits)} tabelas={len(tables)}')
    print(f'bytes conferidos contra a ROM: {matched}/{checked}')


if __name__ == '__main__':
    main()
