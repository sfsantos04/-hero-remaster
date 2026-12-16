/* CLI do núcleo H.E.R.O.
 *   hero_cli <rom.a26> <frames> <out.ppm> [inputs] [dump.json]
 * inputs: lista separada por vírgula  botao:inicio:duracao
 *   botoes: reset, select, fire, right, left, down, up
 * dump.json: estado por frame (RAM do jogo) para diff/teste.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hero.h"

typedef struct { char name[16]; int start, dur; } InEv;
static InEv evs[32];
static int nevs = 0;

static void parse_inputs(const char *s) {
    if (!s || !*s || strcmp(s, "-") == 0) return;
    char buf[512];
    strncpy(buf, s, sizeof(buf) - 1); buf[sizeof(buf) - 1] = 0;
    char *tok = strtok(buf, ",");
    while (tok && nevs < 32) {
        InEv e; e.start = e.dur = 0;
        if (sscanf(tok, "%15[^:]:%d:%d", e.name, &e.start, &e.dur) >= 2) {
            if (e.dur <= 0) e.dur = 1;
            evs[nevs++] = e;
        }
        tok = strtok(NULL, ",");
    }
}

static int ev_active(const char *name, int f) {
    for (int i = 0; i < nevs; i++)
        if (strcmp(evs[i].name, name) == 0 && f >= evs[i].start && f < evs[i].start + evs[i].dur) return 1;
    return 0;
}

static void apply_input(Hero *h, int f) {
    h->swchb = 0x3F;
    h->swcha = 0xFF;
    h->inpt4 = 0x80;
    if (ev_active("reset", f)) h->swchb &= (uint8_t)~0x01;
    if (ev_active("select", f)) h->swchb &= (uint8_t)~0x02;
    if (ev_active("fire", f)) h->inpt4 = 0x00;
    if (ev_active("right", f)) h->swcha &= (uint8_t)~0x80;
    if (ev_active("left", f)) h->swcha &= (uint8_t)~0x40;
    if (ev_active("down", f)) h->swcha &= (uint8_t)~0x20;
    if (ev_active("up", f)) h->swcha &= (uint8_t)~0x10;
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "uso: %s rom.a26 frames out.ppm [inputs] [dump.csv]\n", argv[0]);
        return 1;
    }
    static Hero h;
    static uint8_t rom[8192];
    FILE *rf = fopen(argv[1], "rb");
    if (!rf) { perror("rom"); return 1; }
    if (fread(rom, 1, 8192, rf) != 8192) { fprintf(stderr, "rom curto (esperado 8192)\n"); return 1; }
    fclose(rf);
    int frames = atoi(argv[2]);
    const char *outp = argv[3];
    parse_inputs(argc > 4 ? argv[4] : NULL);
    FILE *fd = argc > 5 ? fopen(argv[5], "w") : NULL;
    if (fd) fprintf(fd, "frame,pc,bank,score,level,room,heroX,heroY,lives,extra\n");

    hero_init(&h, rom);
    int rc = 0;
    for (int f = 0; f < frames; f++) {
        apply_input(&h, f);
        hero_run_frame(&h);
        if (h.illegal) {
            fprintf(stderr, "opcode ilegal %02X no frame %d pc=%04X\n", h.illegal, f, h.pc);
            rc = 3; break;
        }
        if (fd) {
            unsigned score = ((unsigned)h.ram[0xB7 & 0x7F] << 8) | h.ram[0xB8 & 0x7F];
            fprintf(fd, "%d,%04X,%d,%04X,%d,%d,%d,%d,%d,%d\n", f, h.pc, h.bank, score,
                    h.ram[0xF5 & 0x7F], h.ram[0x9C & 0x7F], h.ram[0x9B & 0x7F], h.ram[0x9F & 0x7F], h.ram[0x9E & 0x7F], h.ram[0xE1 & 0x7F]);
        }
    }
    if (fd) fclose(fd);
    if (rc) return rc;

    /* PPM: 160 x 262 linhas completas (renderer corta a área visível) */
    FILE *fo = fopen(outp, "wb");
    if (!fo) { perror("out"); return 1; }
    fprintf(fo, "P6\n%d %d\n255\n", HERO_W, HERO_LINES);
    for (int y = 0; y < HERO_LINES; y++)
        for (int x = 0; x < HERO_W; x++) {
            uint32_t c = hero_tia_rgb(h.fb[y][x]);
            uint8_t rgb[3] = { (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c };
            fwrite(rgb, 1, 3, fo);
        }
    fclose(fo);
    fprintf(stderr, "ok %d frames, pc=%04X bank=%d cycles=%u score=%02X%02X%02X level=%d room=%d x=%d y=%d\n",
            frames, h.pc, h.bank, h.cycles, h.ram[0xB7 & 0x7F], h.ram[0xB8 & 0x7F], h.ram[0xB9 & 0x7F],
            h.ram[0xF5 & 0x7F], h.ram[0x9C & 0x7F], h.ram[0x9B & 0x7F], h.ram[0x9F & 0x7F]);
    return 0;
}
