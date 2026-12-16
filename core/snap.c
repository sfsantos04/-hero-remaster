/* snap: roda o ROM, renderiza com o renderer moderno e grava PPM.
 * uso: snap <rom.a26> <frames> <inputs> <out.ppm> [assets_dir] [W] [H]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hero.h"
#include "render.h"
#include "manifest.h"

typedef struct { char name[16]; int start, dur; } InEv;
static InEv evs[32]; static int nevs;
static void parse_inputs(const char *s) {
    if (!s || !*s || strcmp(s, "-") == 0) return;
    char buf[512]; strncpy(buf, s, sizeof(buf) - 1); buf[sizeof(buf) - 1] = 0;
    char *tok = strtok(buf, ",");
    while (tok && nevs < 32) {
        InEv e; e.start = e.dur = 0;
        if (sscanf(tok, "%15[^:]:%d:%d", e.name, &e.start, &e.dur) >= 2) { if (e.dur <= 0) e.dur = 1; evs[nevs++] = e; }
        tok = strtok(NULL, ",");
    }
}
static int ev_on(const char *n, int f) {
    for (int i = 0; i < nevs; i++) if (!strcmp(evs[i].name, n) && f >= evs[i].start && f < evs[i].start + evs[i].dur) return 1;
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "uso: %s rom frames inputs out.ppm [assets_dir] [W] [H]\n", argv[0]); return 1; }
    static Hero h;
    static uint8_t rom[8192];
    FILE *rf = fopen(argv[1], "rb");
    if (!rf || fread(rom, 1, 8192, rf) != 8192) { fprintf(stderr, "rom ruim\n"); return 1; }
    fclose(rf);
    int frames = atoi(argv[2]);
    parse_inputs(argv[3]);
    const char *outp = argv[4];
    const char *adir = argc > 5 ? argv[5] : "assets/bin";
    int W = argc > 6 ? atoi(argv[6]) : 1080;
    int H = argc > 7 ? atoi(argv[7]) : 1920;

    static uint8_t scratch[1080 * 1920 * 4 + 400000];
    static uint8_t out[1080 * 1920 * 4];
    static Renderer R;
    renderer_init(&R, W, H, scratch);

    /* carrega todos os assets: assets/bin/<nome>.rgba */
    char path[512];
    for (int i = 0; i < ART_COUNT && i < 64; i++) {
        snprintf(path, sizeof(path), "%s/%s.rgba", adir, ART_ENTRIES[i].name);
        FILE *f = fopen(path, "rb");
        if (!f) { fprintf(stderr, "sem asset %s\n", path); continue; }
        int need = ART_ENTRIES[i].w * ART_ENTRIES[i].h * 4;
        uint8_t *buf = (uint8_t *)malloc((size_t)need);
        if (!buf || fread(buf, 1, need, f) != (size_t)need) { fclose(f); free(buf); continue; }
        fclose(f);
        int slot = renderer_asset_slot(&R);
        renderer_bind_asset(&R, slot, ART_ENTRIES[i].name, buf, ART_ENTRIES[i].w, ART_ENTRIES[i].h);
    }

    hero_init(&h, rom);
    for (int f = 0; f < frames; f++) {
        h.swchb = 0x3F; h.swcha = 0xFF; h.inpt4 = 0x80;
        if (ev_on("reset", f)) h.swchb &= (uint8_t)~0x01;
        if (ev_on("select", f)) h.swchb &= (uint8_t)~0x02;
        if (ev_on("fire", f)) h.inpt4 = 0x00;
        if (ev_on("right", f)) h.swcha &= (uint8_t)~0x80;
        if (ev_on("left", f)) h.swcha &= (uint8_t)~0x40;
        if (ev_on("down", f)) h.swcha &= (uint8_t)~0x20;
        if (ev_on("up", f)) h.swcha &= (uint8_t)~0x10;
        hero_run_frame(&h);
    }
    renderer_frame(&R, &h, out);
    FILE *fo = fopen(outp, "wb");
    fprintf(fo, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) fwrite(out + i * 4, 1, 3, fo);
    fclose(fo);
    fprintf(stderr, "snap ok %dx%d frames=%d pc=%04X score=%02X%02X%02X level=%d room=%d x=%d y=%d power=%d lives=%d dyn=%d\n",
            W, H, frames, h.pc, h.ram[0xB7 & 0x7F], h.ram[0xB8 & 0x7F], h.ram[0xB9 & 0x7F], h.ram[0xF5 & 0x7F],
            h.ram[0x9C & 0x7F], h.ram[0x9B & 0x7F], h.ram[0x9F & 0x7F], h.ram[0xAB & 0x7F], h.ram[0xB3 & 0x7F], h.ram[0xB2 & 0x7F]);
    return 0;
}
