/* Testes do núcleo H.E.R.O. (rodam com o ROM em ref/full/hero.a26 ou $HERO_ROM).
 * gcc -std=c99 -Wall -Wextra -Werror -O2 -Icore -Iassets/bin -o hero_test core/hero.c core/render.c core/appglue.c core/hero_test.c -lm
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hero.h"
#include "render.h"

static int fails = 0, total = 0;
static void check(int cond, const char *what) {
    total++;
    if (!cond) { fails++; printf("FALHA: %s\n", what); }
    else printf("ok: %s\n", what);
}

static uint8_t rom[8192];
static void load_rom(void) {
    const char *p = getenv("HERO_ROM");
    if (!p) p = "ref/full/hero.a26";
    FILE *f = fopen(p, "rb");
    if (!f || fread(rom, 1, 8192, f) != 8192) { fprintf(stderr, "ROM ausente: %s\n", p); exit(2); }
    fclose(f);
}

static void inputs(Hero *h, int f) {
    h->swchb = 0x3F; h->swcha = 0xFF; h->inpt4 = 0x80;
    if (f >= 5 && f < 10) h->swchb &= (uint8_t)~1;          /* RESET */
    if (f >= 20 && f < 140) h->swcha &= (uint8_t)~0x10;     /* segura "cima" para entrar no jogo */
}

int main(void) {
    static Hero h;
    load_rom();
    hero_init(&h, rom);
    check(h.pc == 0xF000, "vetor de reset aponta para $F000 (banco 1)");
    check(h.bank == 1, "bankswitch F8: banco 1 no boot");

    int f;
    for (f = 0; f < 60; f++) { inputs(&h, f); hero_run_frame(&h); }
    check(h.frames >= 59, "quadros avancam (VSYNC)");
    check(h.ram[0xAD & 0x7F] != 0, "intro ativo antes de comecar (ram_AD != 0)");
    for (; f < 260; f++) { inputs(&h, f); hero_run_frame(&h); }
    check(h.ram[0xAD & 0x7F] == 0, "jogo comeca (ram_AD == 0)");
    check(h.ram[0xB2 & 0x7F] == 6, "dinamites iniciais = 6");
    check(h.ram[0xB3 & 0x7F] == 4, "vidas iniciais = 4 (3 icones)");
    int power0 = h.ram[0xAB & 0x7F];
    check(power0 >= 60 && power0 <= 81, "barra de energia carregada (ram_AB)");
    check(!h.illegal, "nenhum opcode ilegal executado");

    for (f = 0; f < 400; f++) { inputs(&h, f); hero_run_frame(&h); }
    int power1 = h.ram[0xAB & 0x7F];
    check(power1 < power0, "energia drena com o tempo");
    check(h.ram[0xF5 & 0x7F] == 0, "nivel 1 (levelNum 0)");
    check(h.ram[0x9C & 0x7F] == 0, "sala 0");

    /* determinismo */
    static Hero a, b;
    hero_init(&a, rom); hero_init(&b, rom);
    for (f = 0; f < 300; f++) { inputs(&a, f); hero_run_frame(&a); }
    for (f = 0; f < 300; f++) { inputs(&b, f); hero_run_frame(&b); }
    check(memcmp(&a, &b, sizeof(Hero)) == 0, "determinismo (2 execucoes identicas)");

    /* renderer */
    int sb = renderer_scratch_bytes(540, 960);
    uint8_t *scratch = (uint8_t *)malloc((size_t)sb);
    uint8_t *out = (uint8_t *)malloc(540 * 960 * 4);
    static Renderer R;
    renderer_init(&R, 540, 960, scratch);
    renderer_frame(&R, &a, out);
    long nonzero = 0;
    for (int i = 0; i < 540 * 960 * 4; i += 4) if (out[i] || out[i + 1] || out[i + 2]) nonzero++;
    check(nonzero > 540 * 960 / 4, "renderer desenha a cena");
    free(scratch); free(out);

    printf("\n%d/%d checagens\n", total - fails, total);
    return fails ? 1 : 0;
}
