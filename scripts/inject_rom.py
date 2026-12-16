#!/usr/bin/env python3
"""Embute o ROM (hero.a26, 8 KB) dentro de um IPA ja compilado.

uso: python3 scripts/inject_rom.py HERO.ipa ref/full/hero.a26 saida.ipa
O app procura Bundle.main hero.a26 antes de olhar Documents.
"""
import sys, zipfile

def main():
    src, rom_path, dst = sys.argv[1], sys.argv[2], sys.argv[3]
    rom = open(rom_path, 'rb').read()
    assert len(rom) == 8192, len(rom)
    zin = zipfile.ZipFile(src)
    with zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED) as zout:
        app_dir = None
        for it in zin.infolist():
            zout.writestr(it, zin.read(it.filename))
            if it.filename.endswith('.app/') and app_dir is None:
                app_dir = it.filename
        if app_dir is None:
            # descobre o diretorio .app pelo Info.plist
            for n in zin.namelist():
                if n.endswith('.app/Info.plist'):
                    app_dir = n[:-len('Info.plist')]
                    break
        assert app_dir, 'nao achei o .app no IPA'
        zout.writestr(app_dir + 'hero.a26', rom)
    print('ok', dst, 'rom 8192 bytes em', app_dir + 'hero.a26')

if __name__ == '__main__':
    main()
