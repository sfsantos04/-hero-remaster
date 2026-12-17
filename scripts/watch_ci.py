#!/usr/bin/env python3
"""Espera o run do CI terminar, baixa o IPA da release e embute o ROM."""
import json, os, time, urllib.request, subprocess, hashlib, sys, zipfile

REPO = "sfsantos04/-hero-remaster"
RUN_ID = sys.argv[1]
OUT_DIR = os.path.expanduser("~/hero-serve")
ROM = "/opt/data/hero-remaster/ref/full/hero.a26"


def api(url):
    req = urllib.request.Request(url, headers={"User-Agent": "curl/8"})
    with urllib.request.urlopen(req, timeout=30) as r:
        return json.loads(r.read())


def download(url, dst):
    req = urllib.request.Request(url, headers={"User-Agent": "curl/8"})
    with urllib.request.urlopen(req, timeout=120) as r, open(dst, "wb") as f:
        while True:
            b = r.read(1 << 16)
            if not b:
                break
            f.write(b)


run = api(f"https://api.github.com/repos/{REPO}/actions/runs/{RUN_ID}")
for _ in range(60):
    if run["status"] == "completed":
        break
    time.sleep(30)
    run = api(f"https://api.github.com/repos/{REPO}/actions/runs/{RUN_ID}")
    print(time.strftime("%H:%M:%S"), run["status"], run["conclusion"], flush=True)

print("RUN", run["status"], run["conclusion"], flush=True)
if run["conclusion"] != "success":
    print("CI nao terminou com sucesso:", run["conclusion"], run["html_url"], flush=True)
    sys.exit(2)

rel = api(f"https://api.github.com/repos/{REPO}/releases?per_page=5")
tag = None
for r in rel:
    if r.get("target_commitish") and RUN_ID:
        pass
# pega a release mais recente com um ipa
cand = None
for r in rel:
    for a in r.get("assets", []):
        if a["name"].endswith(".ipa"):
            cand = (r["tag_name"], a)
            break
    if cand:
        break
assert cand, "nenhum IPA nas releases"
tag, asset = cand
os.makedirs(OUT_DIR, exist_ok=True)
raw = os.path.join(OUT_DIR, f"HERO-{tag}-raw.ipa")
embedded = os.path.join(OUT_DIR, "HERO-embedded.ipa")
download(asset["browser_download_url"], raw)
subprocess.check_call([sys.executable, "/opt/data/hero-remaster/scripts/inject_rom.py", raw, ROM, embedded])
print("TAG", tag, "SHA", hashlib.sha256(open(embedded, "rb").read()).hexdigest(),
      "SIZE", os.path.getsize(embedded), flush=True)
z = zipfile.ZipFile(embedded)
print("ROM in ipa:", any(n.endswith("hero.a26") and z.getinfo(n).file_size == 8192 for n in z.namelist()), flush=True)
