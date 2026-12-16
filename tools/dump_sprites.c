/* dump_sprites: roda o ROM e imprime os sprites/objetos desenhados no frame.
 * uso: dump_sprites <rom> <frames> <inputs>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hero.h"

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
    static Hero h; static uint8_t rom[8192];
    FILE *rf = fopen(argv[1], "rb"); if (!rf) return 1;
    if (fread(rom, 1, 8192, rf) != 8192) return 1;
    fclose(rf);
    int frames = atoi(argv[2]);
    parse_inputs(argc > 3 ? argv[3] : NULL);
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
    /* varre objetos: P0, P1, M1, M0, BL (linhas com bit) */
    const char *names[6] = {"PF", "P0", "P1", "M0", "M1", "BL"};
    const uint8_t bits[6] = {HM_PF, HM_P0, HM_P1, HM_M0, HM_M1, HM_BL};
    for (int o = 1; o < 6; o++) {
        int inrun = 0, y0 = 0, x0 = 0, x1 = 0;
        for (int y = 40; y < 40 + 192; y++) {
            int has = 0, lo = 160, hi = -1;
            for (int x = 0; x < 160; x++) if (h.fb_mask[y][x] & bits[o]) { has = 1; if (x < lo) lo = x; if (x > hi) hi = x; }
            if (has && !inrun) { inrun = 1; y0 = y; x0 = lo; x1 = hi; }
            else if (has && inrun) { if (lo < x0) x0 = lo; if (hi > x1) x1 = hi; }
            if ((!has && inrun) || (inrun && y == 40 + 191)) {
                int yend = has ? y + 1 : y;
                if (yend - y0 >= 2) {
                    printf("%s y=%d..%d x=%d..%d rows:", names[o], y0 - 40, yend - 1 - 40, x0, x1);
                    for (int yy = y0; yy < yend; yy++) {
                        uint8_t g = (o == 2) ? h.fb_g1[yy][(x0 + x1) / 2] : h.fb_g0[yy][(x0 + x1) / 2];
                        printf(" %02X", g);
                    }
                    printf("\n");
                }
                inrun = 0;
            }
        }
    }
    return 0;
}
