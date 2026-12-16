#!/usr/bin/env python3
"""Prepara os assets do renderer moderno em assets/bin/<nome>.rgba + manifest.json.

Fontes:
  - assets/raw/<nome>.jpg  arte gerada por IA (fundo verde -> keying)
  - tools/hero_tables.json bitmaps 8 px do ROM (fallback / fallback estilizado)
  - fonte DejaVuSans-Bold  glifos para o HUD

Chamado por scripts/make_assets.sh; sem argumentos gera tudo.
"""
import json, os, sys
from collections import deque
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAW = os.path.join(ROOT, 'assets', 'raw')
BIN = os.path.join(ROOT, 'assets', 'bin')
TAB = os.path.join(ROOT, 'tools', 'hero_tables.json')
os.makedirs(BIN, exist_ok=True)
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'

manifest = {}


def save_raw(name, img):
    img = img.convert('RGBA')
    out = os.path.join(BIN, name + '.rgba')
    open(out, 'wb').write(img.tobytes())
    manifest[name] = {'w': img.width, 'h': img.height}


def largest_component(mask, thresh=128):
    w, h = mask.size
    sc = 160.0 / max(w, h)
    sm = mask.resize((max(8, int(w * sc)), max(8, int(h * sc))), Image.BILINEAR)
    sw, sh = sm.size
    px = sm.load()
    seen = [[False] * sw for _ in range(sh)]
    best = []
    for y0 in range(sh):
        for x0 in range(sw):
            if seen[y0][x0] or px[x0, y0] <= thresh:
                continue
            q = deque([(x0, y0)])
            seen[y0][x0] = True
            comp = []
            while q:
                x, y = q.popleft()
                comp.append((x, y))
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    nx, ny = x + dx, y + dy
                    if 0 <= nx < sw and 0 <= ny < sh and not seen[ny][nx] and px[nx, ny] > thresh:
                        seen[ny][nx] = True
                        q.append((nx, ny))
            if len(comp) > len(best):
                best = comp
    keep = Image.new('L', (sw, sh), 0)
    kp = keep.load()
    for x, y in best:
        kp[x, y] = 255
    keep = keep.filter(ImageFilter.MaxFilter(3)).resize((w, h), Image.BILINEAR)
    return ImageChops.multiply(mask, keep)


def key_green(img):
    """Remove o fundo por flood-fill a partir das bordas (segue gradiente suave)
    e mantem apenas o maior componente conexo do objeto."""
    rgb = img.convert('RGB')
    w, h = rgb.size
    px = rgb.load()
    small = 256.0 / max(w, h)
    sw, sh = max(16, int(w * small)), max(16, int(h * small))
    sm = rgb.resize((sw, sh), Image.BILINEAR)
    sp = sm.load()
    bg = [[False] * sw for _ in range(sh)]
    q = deque()
    def diff(c1, c2):
        return abs(c1[0]-c2[0]) + abs(c1[1]-c2[1]) + abs(c1[2]-c2[2])
    for x in range(sw):
        for y in (0, sh-1):
            if not bg[y][x]:
                bg[y][x] = True; q.append((x, y))
    for y in range(sh):
        for x in (0, sw-1):
            if not bg[y][x]:
                bg[y][x] = True; q.append((x, y))
    # cor de referencia do fundo = mediana dos cantos
    corners = [sp[0,0], sp[sw-1,0], sp[0,sh-1], sp[sw-1,sh-1]]
    ref = min(corners, key=lambda c: sum(c))
    while q:
        x, y = q.popleft()
        c = sp[x, y]
        for dx, dy in ((1,0),(-1,0),(0,1),(0,-1)):
            nx, ny = x+dx, y+dy
            if 0 <= nx < sw and 0 <= ny < sh and not bg[ny][nx]:
                if diff(c, sp[nx, ny]) < 12:
                    bg[ny][nx] = True
                    q.append((nx, ny))
    mask = Image.new('L', (sw, sh), 0)
    mp = mask.load()
    for y in range(sh):
        for x in range(sw):
            mp[x, y] = 0 if bg[y][x] else 255
    mask = largest_component(mask, 128)
    mask = mask.resize((w, h), Image.BILINEAR)
    a = mask.filter(ImageFilter.GaussianBlur(0.8))
    a = a.point(lambda v: 255 if v > 200 else (0 if v < 90 else int((v - 90) * 255 / 110)))
    out = rgb.convert('RGBA')
    out.putalpha(a)
    return out


def fit_box(art, bw, bh, pad=0.96):
    """Encaixa o objeto (RGBA) no box bw x bh mantendo proporção, centrado."""
    bbox = art.split()[3].getbbox()
    if bbox:
        art = art.crop(bbox)
    sc = min(bw / art.width, bh / art.height) * pad
    nw, nh = max(1, int(art.width * sc)), max(1, int(art.height * sc))
    art = art.resize((nw, nh), Image.LANCZOS)
    out = Image.new('RGBA', (bw, bh), (0, 0, 0, 0))
    out.alpha_composite(art, ((bw - nw) // 2, (bh - nh) // 2))
    return out


def procedural_from_rows(rows, w, h, palette):
    """Fallback: amplia o bitmap 8 px do ROM com contorno suave, brilho e sombreado."""
    n = len(rows)
    sx = w / 8.0
    sy = h / max(1, n)
    im = Image.new('RGBA', (w * 2, h * 2), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for y, b in enumerate(rows):
        for x in range(8):
            if b & (0x80 >> x):
                t = y / max(1, n - 1)
                col = palette[1] if t < 0.45 else palette[2]
                d.rectangle([x * sx * 2, y * sy * 2, (x + 1) * sx * 2, (y + 1) * sy * 2], fill=col + (255,))
    im = im.filter(ImageFilter.GaussianBlur(1.6))
    # luz: gradiente vertical + contorno
    grad = Image.new('L', im.size, 0)
    gd = ImageDraw.Draw(grad)
    for y in range(im.height):
        gd.line([(0, y), (im.width, y)], fill=int(90 + 110 * (1 - y / im.height)))
    shade = Image.new('RGBA', im.size, palette[0] + (255,))
    im = Image.composite(im, shade, grad).resize((w, h), Image.LANCZOS)
    return im


def main():
    tab = json.load(open(TAB))
    spr = tab['sprites']

    def ai(name):
        p = os.path.join(RAW, name + '.jpg')
        if os.path.exists(p) and os.path.getsize(p) > 8000:
            return key_green(Image.open(p))
        return None

    # --- textura de rocha
    p = os.path.join(RAW, 'rock.jpg')
    if os.path.exists(p):
        rock = Image.open(p).convert('RGB').resize((1024, 1024), Image.LANCZOS)
    else:
        rock = Image.new('RGB', (1024, 1024), (74, 58, 42))
        d = ImageDraw.Draw(rock)
        import random
        rnd = random.Random(7)
        for _ in range(2600):
            x, y = rnd.randrange(1024), rnd.randrange(1024)
            r = rnd.randrange(6, 60)
            c = rnd.randrange(40, 96)
            d.ellipse([x - r, y - r * 0.6, x + r, y + r * 0.6],
                      fill=(c + 14, c, int(c * 0.72)))
        rock = rock.filter(ImageFilter.GaussianBlur(1.4))
    save_raw('rock', rock)

    # --- herói (box 8:24 -> 256x768)
    art = ai('hero')
    if art is not None:
        hero = fit_box(art, 256, 768)
    else:
        hero = procedural_from_rows(spr['hero'][:24], 256, 768, [(20, 14, 20), (236, 236, 240), (200, 60, 50)])
    save_raw('hero', hero)

    # --- inimigos / objetos (boxes 8 px de largura proporcional)
    specs = {
        'bat':      (256, 256, ['bat_0', 'bat_1', 'bat_2'], [(30, 18, 12), (150, 96, 54), (96, 58, 32)]),
        'snake':    (256, 256, ['creature'], [(16, 26, 14), (120, 170, 60), (60, 110, 44)]),
        'spider':   (256, 320, ['spider'], [(14, 12, 16), (70, 64, 74), (34, 30, 38)]),
        'miner':    (192, 384, ['survivor'], [(30, 24, 14), (240, 214, 120), (170, 120, 60)]),
    }
    for name, (bw, bh, labels, pal) in specs.items():
        art = ai(name)
        if art is not None:
            save_raw(name, fit_box(art, bw, bh))
        else:
            save_raw(name, procedural_from_rows(spr[labels[0]], bw, bh, pal))
            print('fallback procedural:', name)

    # --- dinamite (icone HUD 3:5 -> 96x160)
    art = ai('dynamite')
    if art is not None:
        save_raw('dynamite', fit_box(art, 96, 160))
    else:
        save_raw('dynamite', procedural_from_rows(spr['dynamite_0'], 96, 160, [(40, 8, 8), (230, 60, 40), (150, 30, 26)]))

    # --- explosao
    art = ai('explosion')
    if art is not None:
        save_raw('explosion', fit_box(art, 320, 320))
    else:
        im = Image.new('RGBA', (320, 320), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.ellipse([40, 40, 280, 280], fill=(255, 140, 30, 170))
        d.ellipse([90, 90, 230, 230], fill=(255, 230, 130, 235))
        save_raw('explosion', im.filter(ImageFilter.GaussianBlur(6)))

    # --- lanterna / luz
    art = ai('lamp')
    if art is not None:
        save_raw('lamp', fit_box(art, 128, 192))
    else:
        im = Image.new('RGBA', (128, 192), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.rectangle([34, 70, 94, 160], fill=(160, 120, 40, 255))
        d.ellipse([40, 84, 88, 140], fill=(255, 230, 130, 255))
        save_raw('lamp', im.filter(ImageFilter.GaussianBlur(1.5)))

    # --- glifos do HUD
    font = ImageFont.truetype(FONT, 96)
    chars = '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-:.'
    for ch in sorted(set(chars)):
        img = Image.new('RGBA', (140, 140), (0, 0, 0, 0))
        dr = ImageDraw.Draw(img)
        dr.text((6, 6), ch, font=font, fill=(255, 255, 255, 255))
        bbox = img.split()[3].getbbox() or (0, 0, 1, 1)
        crop = img.crop(bbox)
        save_raw('glyph_' + ch, crop)

    json.dump(manifest, open(os.path.join(BIN, 'manifest.json'), 'w'), indent=1)
    hdr = ['/* gerado por scripts/prep_art.py */\n', 'typedef struct { const char *name; int w, h; } ArtEntry;\n',
           f'static const int ART_COUNT = {len(manifest)};\n', 'static const ArtEntry ART_ENTRIES[] = {\n']
    for k in sorted(manifest):
        hdr.append(f'  {{"{k}", {manifest[k]["w"]}, {manifest[k]["h"]}}},\n')
    hdr.append('};\n')
    open(os.path.join(BIN, 'manifest.h'), 'w').write(''.join(hdr))
    print('assets:', len(manifest))
    for k in sorted(manifest):
        print(' ', k, manifest[k])


if __name__ == '__main__':
    main()
