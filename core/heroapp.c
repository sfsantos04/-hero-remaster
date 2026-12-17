/* HeroApp: fachada usada pelo app iOS.
   O jogo roda no nucleo Stella 2014 (libretro), que e o mesmo emulador que
   validamos contra o oraculo. A cada quadro montamos o struct Hero que o
   renderer moderno consome (mascara PF/sprites + grp + RAM). */
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>

#include "libretro.h"
#include "hero.h"
#include "render.h"
#include "manifest.h"
#include "heroapp.h"

/* ---- estado global do core libretro (uma instancia) ---- */
static int g_core_ready = 0;
static uint8_t g_rom[8192];
static int g_rom_loaded = 0;
static const void *g_fb = 0;
static unsigned g_fbw = 0, g_fbh = 0;
static size_t g_fbp = 0;
static uint8_t *g_ram = 0;
static int g_swchb = 0x3F, g_swcha = 0xFF, g_inpt4 = 0x80;

static bool cb_env(unsigned cmd, void *data) {
    if (cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) {
        int *fmt = (int *)data;
        if (fmt) *fmt = RETRO_PIXEL_FORMAT_RGB565;
        return true;
    }
    return false;
}
static void cb_video(const void *data, unsigned w, unsigned h, size_t pitch) {
    g_fb = data; g_fbw = w; g_fbh = h; g_fbp = pitch;
}
static void cb_poll(void) { }
static int16_t cb_state(unsigned port, unsigned dev, unsigned idx, unsigned id) {
    (void)port; (void)idx;
    if (dev != RETRO_DEVICE_JOYPAD) return 0;
    switch (id) {
        case RETRO_DEVICE_ID_JOYPAD_UP:    return (g_swcha & 0x10) ? 0 : 1;
        case RETRO_DEVICE_ID_JOYPAD_DOWN:  return (g_swcha & 0x20) ? 0 : 1;
        case RETRO_DEVICE_ID_JOYPAD_LEFT:  return (g_swcha & 0x40) ? 0 : 1;
        case RETRO_DEVICE_ID_JOYPAD_RIGHT: return (g_swcha & 0x80) ? 0 : 1;
        case RETRO_DEVICE_ID_JOYPAD_A:
        case RETRO_DEVICE_ID_JOYPAD_B:     return (g_inpt4 & 0x80) ? 0 : 1;
        case RETRO_DEVICE_ID_JOYPAD_START: return (g_swchb & 0x01) ? 0 : 1;  /* RESET */
        case RETRO_DEVICE_ID_JOYPAD_SELECT:return (g_swchb & 0x02) ? 0 : 1;  /* SELECT */
        default: return 0;
    }
}
static void cb_audio(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t cb_audio_batch(const int16_t *d, size_t n) { (void)d; return n; }

/* ---- reconstrucao da mascara a partir do frame RGB565 ---- */
/* cores do PF sao as marrons com muitos pixels no campo; o resto (azul do
   heroi, cinza das pernas, amarelo da lanterna, vermelho) e sprite. */
typedef struct { uint16_t c; int n; int pf; } ColCnt;
static void build_hero_view(Hero *h, const uint8_t *fb, unsigned w, unsigned hgt, size_t pitch) {
    memset(h->fb_mask, 0, sizeof h->fb_mask);
    memset(h->fb_g0, 0, sizeof h->fb_g0);
    memset(h->fb_g1, 0, sizeof h->fb_g1);
    if (!fb || w < 160 || hgt < 200) return;
    static const int OFF = 14;   /* linha 0 do campo no frame do core */
    static const int LINE0 = 40;
    ColCnt cc[512]; int ncc = 0;
    /* passada 1: histograma do campo (135 linhas visiveis do jogo) */
    for (int y = 0; y < 135; y++) {
        int sy = y + OFF; if (sy >= (int)hgt) break;
        const uint8_t *row = fb + (size_t)sy * pitch;
        for (int x = 0; x < 160; x++) {
            uint16_t p; memcpy(&p, row + x * 2, 2);
            if (!p) continue;
            int k = -1;
            for (int q = 0; q < ncc; q++) if (cc[q].c == p) { k = q; break; }
            if (k < 0) { if (ncc < 512) { cc[ncc].c = p; cc[ncc].n = 0; cc[ncc].pf = 0; k = ncc++; } else continue; }
            cc[k].n++;
        }
    }
    for (int q = 0; q < ncc; q++) {
        uint16_t p = cc[q].c;
        int R = ((p >> 11) & 31) * 255 / 31, G = ((p >> 5) & 63) * 255 / 63, B = (p & 31) * 255 / 31;
        if (cc[q].n >= 60 && R > G && G > B && R - B > 25) cc[q].pf = 1;
    }

    /* passada 2: mascara + padrao grp por run */
    for (int y = 0; y < 135; y++) {
        int sy = y + OFF; if (sy >= (int)hgt) break;
        const uint8_t *row = fb + (size_t)sy * pitch;
        int line = LINE0 + y; if (line < 0 || line >= HERO_LINES) continue;
        int x = 0;
        while (x < 160) {
            uint16_t p; memcpy(&p, row + x * 2, 2);
            int ispf = 0;
            if (p) { for (int q = 0; q < ncc; q++) if (cc[q].c == p) { ispf = cc[q].pf; break; } }
            if (ispf) { h->fb_mask[line][x] |= HM_PF; x++; }
            else if (p == 0) { x++; }
            else {
                int lo = x;
                while (x < 160) {
                    uint16_t p2; memcpy(&p2, row + x * 2, 2);
                    int ispf2 = 0;
                    if (p2) { for (int q = 0; q < ncc; q++) if (cc[q].c == p2) { ispf2 = cc[q].pf; break; } }
                    if (p2 == 0 || ispf2) break;
                    h->fb_mask[line][x] |= HM_P1;
                    x++;
                }
                int hi = x - 1, wd = hi - lo + 1;
                int step = (wd > 10) ? 2 : 1;
                uint8_t pat = 0;
                for (int k = 0; k < 8; k++) {
                    int xx = lo + k * step;
                    if (xx <= hi && (h->fb_mask[line][xx] & HM_P1)) pat |= (uint8_t)(0x80 >> k);
                }
                int span = 8 * step;
                for (int xx = lo; xx < lo + span && xx < 160; xx++) h->fb_g1[line][xx] = pat;
            }
        }
    }
}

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
    if (!g_core_ready) {
        retro_set_environment(cb_env);
        retro_set_video_refresh(cb_video);
        retro_set_input_poll(cb_poll);
        retro_set_input_state(cb_state);
        retro_set_audio_sample(cb_audio);
        retro_set_audio_sample_batch(cb_audio_batch);
        retro_init();
        g_core_ready = 1;
    }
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
    if (!a || !rom8k || !g_core_ready) return 0;
    memcpy(g_rom, rom8k, 8192);
    if (!g_rom_loaded) {
        struct retro_game_info gi;
        memset(&gi, 0, sizeof gi);
        gi.path = 0;
        gi.data = g_rom;
        gi.size = 8192;
        gi.meta = 0;
        if (!retro_load_game(&gi)) return 0;
        g_ram = (uint8_t *)retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
        retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
        g_rom_loaded = 1;
    }
    a->ready = 1;
    a->frames = 0;
    return 1;
}

void heroapp_input(HeroApp *a, int swchb, int swcha, int inpt4) {
    (void)a;
    g_swchb = swchb; g_swcha = swcha; g_inpt4 = inpt4;
}

void heroapp_frame(HeroApp *a) {
    if (!a || !a->ready || !g_rom_loaded) return;
    retro_run();
    Hero *h = &a->hero;
    if (g_ram) memcpy(h->ram, g_ram, 128);
    build_hero_view(h, (const uint8_t *)g_fb, g_fbw ? g_fbw : 160, g_fbh ? g_fbh : 210, g_fbp ? g_fbp : 320);
    renderer_frame(&a->renderer, h, a->out);
    a->frames++;
}

const uint8_t *heroapp_pixels(HeroApp *a) { return a ? a->out : 0; }
int heroapp_frames(HeroApp *a) { return a ? a->frames : 0; }
int heroapp_peek(HeroApp *a, int addr) { return a ? (int)a->hero.ram[addr & 0x7F] : 0; }
