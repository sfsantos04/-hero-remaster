#!/usr/bin/env python3
"""Baixa a arte moderna (Pollinations / FLUX) por prompt e salva em assets/raw/."""
import os, sys, time, urllib.parse, urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAW = os.path.join(ROOT, 'assets', 'raw')
os.makedirs(RAW, exist_ok=True)

KEY = (" isolated on a solid flat pure bright green background (#00FF00), centered, full subject visible, "
       "no shadow on background, no text, no watermark, no border")
STYLE = "2D painted game sprite illustration, detailed, dramatic rim lighting, "
ASSETS = {
    'hero':   (640, 1024, STYLE + "full body of a small retro-futuristic cave rescuer in a white and red spacesuit with a glowing helmet lamp, "
               "a small propeller backpack on his back, holding a laser rifle, side view facing right" + KEY),
    'bat':    (768, 768, STYLE + "a large brown cave bat with spread wings, side view" + KEY),
    'snake':  (768, 768, STYLE + "a coiled brown and green pit viper snake, side view" + KEY),
    'spider': (768, 768, STYLE + "a black cave spider hanging from a silk thread" + KEY),
    'dynamite': (512, 768, STYLE + "a bundle of red dynamite sticks with a burning fuse" + KEY),
    'lamp':   (512, 768, STYLE + "a glowing brass miner's lantern, lit" + KEY),
    'miner':  (640, 1024, STYLE + "full body of a trapped miner wearing a yellow hard hat and holding a lantern, standing" + KEY),
    'explosion': (768, 768, STYLE + "a fiery explosion burst with sparks and debris" + KEY),
    'rock':   (1024, 1024, "dark cave rock wall texture, brown and ochre weathered stone, deep cracks, rough surface, photorealistic, flat lighting, no text, no watermark"),
}

def fetch(name, w, h, prompt, seed):
    dst = os.path.join(RAW, f'{name}.jpg')
    if os.path.exists(dst) and os.path.getsize(dst) > 8000:
        print('ja existe', name, flush=True)
        return
    url = ('https://image.pollinations.ai/prompt/' + urllib.parse.quote(prompt)
           + f'?width={w}&height={h}&nologo=true&seed={seed}&model=flux')
    for attempt in range(25):
        try:
            req = urllib.request.Request(url, headers={'User-Agent': 'Mozilla/5.0'})
            with urllib.request.urlopen(req, timeout=180) as r:
                data = r.read()
            if len(data) > 8000 and (data[:2] == b'\xff\xd8' or data[:4] == b'\x89PNG'):
                open(dst, 'wb').write(data)
                print('ok', name, len(data), flush=True)
                return
            print('bad', name, len(data), flush=True)
        except Exception as e:
            print('err', name, str(e)[:90], flush=True)
        time.sleep(50)
    print('FALHOU', name, flush=True)

if __name__ == '__main__':
    names = sys.argv[1:] or list(ASSETS)
    for i, n in enumerate(names):
        w, h, p = ASSETS[n]
        fetch(n, w, h, p, 100 + i * 37)
        time.sleep(1.5)
