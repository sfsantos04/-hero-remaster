/* Implementação da fachada HeroApp (usada pelo app iOS; também testável no Linux). */
#include <stdlib.h>

#include "hero.h"
#include "render.h"
#include "manifest.h"
#include "heroapp.h"

struct HeroApp {
    Hero hero;
    Renderer renderer;
    uint8_t *scratch;
    uint8_t *out;
    int W, H;
    int frames;
    int ready;
};

HeroApp *heroapp_create(int W, int H) {
    HeroApp *a = (HeroApp *)calloc(1, sizeof(HeroApp));
    if (!a) return 0;
    a->W = W; a->H = H;
    a->scratch = (uint8_t *)malloc((size_t)renderer_scratch_bytes(W, H));
    a->out = (uint8_t *)malloc((size_t)W * (size_t)H * 4);
    if (!a->scratch || !a->out) { free(a->scratch); free(a->out); free(a); return 0; }
    renderer_init(&a->renderer, W, H, a->scratch);
    return a;
}

int heroapp_art_count(void) { return ART_COUNT; }
const char *heroapp_art_name(int i) { return (i >= 0 && i < ART_COUNT) ? ART_ENTRIES[i].name : 0; }
int heroapp_art_w(int i) { return (i >= 0 && i < ART_COUNT) ? ART_ENTRIES[i].w : 0; }
int heroapp_art_h(int i) { return (i >= 0 && i < ART_COUNT) ? ART_ENTRIES[i].h : 0; }

int heroapp_bind_art(HeroApp *a, int i, const uint8_t *rgba) {
    if (!a || !rgba || i < 0 || i >= ART_COUNT) return 0;
    int slot = renderer_asset_slot(&a->renderer);
    if (slot < 0) return 0;
    renderer_bind_asset(&a->renderer, slot, ART_ENTRIES[i].name, rgba, ART_ENTRIES[i].w, ART_ENTRIES[i].h);
    return 1;
}

int heroapp_start(HeroApp *a, const uint8_t *rom8k) {
    if (!a || !rom8k) return 0;
    hero_init(&a->hero, rom8k);
    a->ready = 1;
    a->frames = 0;
    return 1;
}

void heroapp_input(HeroApp *a, int swchb, int swcha, int inpt4) {
    if (!a) return;
    a->hero.swchb = (uint8_t)swchb;
    a->hero.swcha = (uint8_t)swcha;
    a->hero.inpt4 = (uint8_t)inpt4;
}

void heroapp_frame(HeroApp *a) {
    if (!a || !a->ready) return;
    hero_run_frame(&a->hero);
    renderer_frame(&a->renderer, &a->hero, a->out);
    a->frames++;
}

const uint8_t *heroapp_pixels(HeroApp *a) { return a ? a->out : 0; }
int heroapp_frames(HeroApp *a) { return a ? a->frames : 0; }
int heroapp_peek(HeroApp *a, int addr) { return a ? (int)a->hero.ram[addr & 0x7F] : 0; }
