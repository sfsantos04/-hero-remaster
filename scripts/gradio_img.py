#!/usr/bin/env python3
"""Cliente genérico para Spaces Gradio do HF (FLUX etc.) sem chave.

uso: gradio_img.py <space> <prompt> <saida> [seed] [w] [h] [steps]
Experimenta um espaço por vez; imprime o motivo do erro.
"""
import json, sys, time, urllib.request

def req(url, payload=None, timeout=90):
    data = json.dumps(payload).encode() if payload is not None else None
    r = urllib.request.Request(url, data=data, headers={'Content-Type': 'application/json', 'User-Agent': 'Mozilla/5.0'})
    with urllib.request.urlopen(r, timeout=timeout) as resp:
        return resp.read().decode('utf-8', 'replace')

def call(space, prompt, out, seed=0, w=1024, h=1024, steps=4):
    base = 'https://' + space.lower().replace('/', '-').replace('.', '-').replace('_', '-') + '.hf.space'
    info = json.loads(req(base + '/gradio_api/info', timeout=20))
    eps = info.get('named_endpoints', {})
    if not eps:
        raise RuntimeError('sem endpoints nomeados: ' + str(list(info)[:5]))
    ep = None
    for pref in ('infer', 'generate_image', 'generate', 'run', 'predict'):
        for k in eps:
            if k.strip('/').split('/')[-1] == pref:
                ep = k; break
        if ep: break
    if not ep:
        ep = list(eps)[0]
    params = eps[ep]['parameters']
    vals = []
    for p in params:
        n = (p.get('parameter_name') or p.get('label') or '').lower()
        d = p.get('parameter_default')
        if 'prompt' in n: vals.append(prompt)
        elif 'seed' in n: vals.append(int(seed))
        elif 'width' in n: vals.append(int(w))
        elif 'height' in n: vals.append(int(h))
        elif 'step' in n: vals.append(int(steps))
        elif 'guidance' in n: vals.append(0.0 if 'schnell' in space.lower() or 'realtime' in space.lower() else 3.5)
        elif 'random' in n and isinstance(d, bool): vals.append(False)
        elif isinstance(d, bool): vals.append(False)
        elif isinstance(d, (int, float)): vals.append(d)
        elif p.get('type', {}).get('type') == 'string' and 'prompt' in (p.get('type', {}).get('description') or ''): vals.append('')
        else: vals.append('')
    eid = json.loads(req(base + '/gradio_api/call' + ep if ep.startswith('/') else base + '/gradio_api/call/' + ep, {'data': vals}, timeout=60)).get('event_id')
    if not eid:
        raise RuntimeError('sem event_id')
    url = (base + '/gradio_api/call' + ep if ep.startswith('/') else base + '/gradio_api/call/' + ep) + '/' + eid
    r = urllib.request.Request(url, headers={'User-Agent': 'Mozilla/5.0'})
    lines = []
    with urllib.request.urlopen(r, timeout=180) as resp:
        for raw in resp:
            lines.append(raw.decode('utf-8', 'replace').strip())
            if any(l.startswith('event: error') for l in lines[-2:]):
                raise RuntimeError('evento de erro: ' + ' | '.join(lines[-4:]))
    data_lines = [l[5:].strip() for l in lines if l.startswith('data:')]
    if not data_lines:
        raise RuntimeError('sem data: ' + ' | '.join(lines[-6:]))
    data = json.loads(data_lines[-1])
    img = None
    def find(o):
        nonlocal img
        if isinstance(o, dict):
            if o.get('url') and ('.png' in o['url'] or '.jpg' in o['url'] or '.webp' in o['url'] or 'file' in o['url']):
                img = img or o['url']
            elif o.get('path'): img = img or o['path']
            for v in o.values(): find(v)
        elif isinstance(o, list):
            for v in o: find(v)
        elif isinstance(o, str) and (o.startswith('http') or o.startswith('/')):
            img = img or o
    find(data)
    if not img:
        raise RuntimeError('resposta sem imagem: ' + str(data)[:200])
    if img.startswith('/'):
        img = base + img
    with urllib.request.urlopen(urllib.request.Request(img, headers={'User-Agent': 'Mozilla/5.0'}), timeout=120) as resp:
        blob = resp.read()
    open(out, 'wb').write(blob)
    print('ok', space, out, len(blob))
    return out

if __name__ == '__main__':
    a = sys.argv
    call(a[1], a[2], a[3], int(a[4]) if len(a) > 4 else 0, int(a[5]) if len(a) > 5 else 1024,
         int(a[6]) if len(a) > 6 else 1024, int(a[7]) if len(a) > 7 else 4)
