#ifndef RENDER_H
#define RENDER_H

#include <stdint.h>
#include "hero.h"

/* ids semanticos das artes (usados tambem por rom_sprites.h) */
enum { ART_HERO = 0, ART_BAT, ART_SNAKE, ART_SPIDER, ART_DYN, ART_EXPL, ART_MINER, ART_LAMP, ART_ROCK };

typedef struct { const uint8_t *px; int w, h; } RBmp;

#define RENDER_MAX_BMP 96

typedef struct {
    int W, H;
    int fx, fy, fw, fh;      /* retangulo do campo 160x192 na tela */
    int hud_y;               /* linha de cima do painel HUD */
    RBmp bmp[RENDER_MAX_BMP];
    int nbmp;
    int art_hero, art_bat, art_snake, art_spider, art_dyn, art_expl, art_miner, art_lamp, art_rock;
    int glyph[128];
    uint8_t *bg;             /* W*H*4 */
    int8_t *warp;            /* ww x wh */
    int ww, wh;
    uint8_t pf[HERO_VIS_H][HERO_W];
    uint32_t frame;
} Renderer;

int renderer_scratch_bytes(int W, int H);
void renderer_init(Renderer *r, int W, int H, uint8_t *scratch);
int renderer_asset_slot(Renderer *r);
void renderer_bind_asset(Renderer *r, int slot, const char *name, const uint8_t *rgba, int w, int h);
void renderer_frame(Renderer *r, const Hero *h, uint8_t *out);

#endif
