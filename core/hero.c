/* Núcleo H.E.R.O.: 6507 (6502 sem IRQ) ciclo a ciclo + RIOT + TIA (vídeo,
 * colisões, áudio). Sem dependência de libc (para compilar em wasm também). */
#include "hero.h"
#include "tia_tables.h"

uint16_t hero_dbg_ill_pc; uint8_t hero_dbg_ill_a, hero_dbg_ill_x, hero_dbg_ill_op;
uint16_t hero_dbg_pc[65536]; uint8_t hero_dbg_op[65536]; int hero_dbg_i;
static void dbg_rec(uint16_t pc, uint8_t op){ hero_dbg_pc[hero_dbg_i & 65535]=pc; hero_dbg_op[hero_dbg_i & 65535]=op; hero_dbg_i++; }

/* ======================================================== áudio (TIA canal) */
static void ac_reset(HeroAChan *c) {
    c->audc = c->audf = c->audv = 0;
    c->clockEnable = c->noiseFeedback = c->noiseBit4 = c->pulseHold = 0;
    c->divCounter = c->pulseCounter = c->noiseCounter = 0;
}

static void ac_phase0(HeroAChan *c) {
    if (c->clockEnable) {
        c->noiseBit4 = (c->noiseCounter & 1) ? 1 : 0;
        switch (c->audc & 3) {
            case 0: case 1: c->pulseHold = 0; break;
            case 2: c->pulseHold = ((c->noiseCounter & 0x1e) != 0x02) ? 1 : 0; break;
            default: c->pulseHold = c->noiseBit4 ? 0 : 1; break;
        }
        if ((c->audc & 3) == 0) {
            c->noiseFeedback = (uint8_t)((((c->pulseCounter ^ c->noiseCounter) & 1) != 0) ||
                !(c->noiseCounter || c->pulseCounter != 0x0a) || !(c->audc & 0x0c));
        } else {
            c->noiseFeedback = (uint8_t)(((((c->noiseCounter & 0x04) ? 1 : 0) ^ (c->noiseCounter & 1)) != 0) ||
                c->noiseCounter == 0);
        }
    }
    c->clockEnable = (c->divCounter == c->audf) ? 1 : 0;
    if (c->divCounter == c->audf || c->divCounter == 0x1f) c->divCounter = 0; else c->divCounter++;
}

static void ac_phase1(HeroAChan *c) {
    if (!c->clockEnable) return;
    int feedback = 0;
    uint8_t pc = c->pulseCounter;
    switch (c->audc >> 2) {
        case 0: feedback = (((pc & 0x02) ? 1 : 0) ^ (pc & 0x01)) && pc != 0x0a && (c->audc & 0x03); break;
        case 1: feedback = !(pc & 0x08); break;
        case 2: feedback = !c->noiseBit4; break;
        case 3: feedback = !((pc & 0x02) || !(pc & 0x0e)); break;
    }
    c->noiseCounter >>= 1;
    if (c->noiseFeedback) c->noiseCounter |= 0x10;
    if (!c->pulseHold) {
        c->pulseCounter = (uint8_t)((~(pc >> 1)) & 0x07);
        if (feedback) c->pulseCounter |= 0x08;
    }
}

static int ac_volume(const HeroAChan *c) { return (c->pulseCounter & 0x01) * c->audv; }

/* ================================================================ utilidades */
static void mem_zero(void *p, int n) {
    uint8_t *b = (uint8_t *)p;
    for (int i = 0; i < n; i++) b[i] = 0;
}

uint32_t hero_tia_rgb(uint8_t color) {
    static const uint8_t hue[16][3] = {
        {0,0,0},{40,40,40},{90,90,90},{140,140,140},
        {190,190,190},{240,240,240},{240,240,240},{240,240,240},
        {200,80,20},{240,140,20},{240,220,60},{160,220,40},
        {60,220,60},{60,200,200},{80,120,240},{200,90,240}};
    int h = (color >> 4) & 0x0F, l = color & 0x0F;
    if (h == 0) { uint8_t g = (uint8_t)(l * 17); return ((uint32_t)g << 16) | ((uint32_t)g << 8) | g; }
    return ((uint32_t)(hue[h][0] * l / 15) << 16) | ((uint32_t)(hue[h][1] * l / 15) << 8) | (uint32_t)(hue[h][2] * l / 15);
}

/* ============================================================ TIA: render */
static const uint8_t PX_STARTS[8][3] = {
    {0, 0, 0}, {0, 16, 0}, {0, 32, 0}, {0, 16, 32},
    {0, 64, 0}, {0, 0, 0}, {0, 32, 64}, {0, 0, 0}
};
static const uint8_t PX_COUNT[8] = {1, 2, 2, 3, 2, 1, 3, 1};
static const uint8_t PX_SCALE[8] = {1, 1, 1, 1, 1, 2, 1, 4};

static int player_pixel(int pos, uint8_t nusiz, uint8_t refp, uint8_t grp, int x) {
    int mode = nusiz & 7;
    int st = PX_SCALE[mode];
    int w = 8 * st;
    for (int k = 0; k < PX_COUNT[mode]; k++) {
        int d = x - pos - PX_STARTS[mode][k];
        d %= 160;
        if (d < 0) d += 160;
        if (d < w) {
            int bit = d / st;
            if (refp) bit = 7 - bit;
            return (grp >> (7 - bit)) & 1;
        }
    }
    return 0;
}

static int missile_pixel(int pos, uint8_t nusiz, int x) {
    int mode = nusiz & 7;
    int mw = 1 << ((nusiz >> 4) & 3);
    int nc = (mode == 5 || mode == 7) ? 1 : PX_COUNT[mode];
    for (int k = 0; k < nc; k++) {
        int st = (mode == 5 || mode == 7) ? 0 : PX_STARTS[mode][k];
        int d = x - pos - st;
        d %= 160;
        if (d < 0) d += 160;
        if (d < mw) return 1;
    }
    return 0;
}

static int ball_pixel(int pos, int width, int x) {
    int d = x - pos;
    d %= 160;
    if (d < 0) d += 160;
    return d < width;
}

/* um color clock: desenha o pixel corrente e avança hpos */
static void tia_clock(Hero *h) {
    int hp = h->hpos;
    /* movimento do HMOVE (modelo do Stella moderno): ticks a cada 4 color clocks,
       hblank = hpos < 68; para quando movement_clock == (HMP ^ 8) */
    if (h->hm_active && (hp & 3) == 0) {
        int mc = h->hm_clock > 15 ? 0 : h->hm_clock;
        int hblank = (hp < 68);
        int *pos[5] = { &h->posP0, &h->posP1, &h->posM0, &h->posM1, &h->posBL };
        uint8_t hmp[5] = { h->hmp0, h->hmp1, h->hmm0, h->hmm1, h->hmbl };
        int any = 0;
        for (int i = 0; i < 5; i++) {
            if (!h->hm_moving[i]) continue;
            if (mc == (hmp[i] ^ 8)) { h->hm_moving[i] = 0; continue; }
            if (hblank) { *pos[i] = (*pos[i] + 159) % 160; }
            any = 1;
        }
        h->hm_active = (uint8_t)any;
        h->hm_clock++;
    }
    int base = h->ext_hblank ? 76 : 68;
    if (hp >= base) {
        int x = hp - base;
        int y = h->line;
        if (y >= 0 && y < HERO_LINES) {
            uint8_t g0 = h->vdelp0 ? h->grp0_old : h->grp0;
            uint8_t g1 = h->vdelp1 ? h->grp1_old : h->grp1;
            int ebl = ((h->vdelbl ? h->enabl_old : h->enabl) & 2) ? 1 : 0;

            int u = x >> 2;
            int idx = u;
            if (u >= 20) idx = (h->ctrlpf & 1) ? (39 - u) : (u - 20);
            int pf;
            if (idx < 4) pf = (h->pf0 >> (4 + idx)) & 1;
            else if (idx < 12) pf = (h->pf1 >> (11 - idx)) & 1;
            else pf = (h->pf2 >> (idx - 12)) & 1;

            int p0 = player_pixel(h->posP0, h->nusiz0, h->refp0, g0, x);
            int p1 = player_pixel(h->posP1, h->nusiz1, h->refp1, g1, x);
            int m0 = (h->enam0 & 2) ? missile_pixel(h->posM0, h->nusiz0, x) : 0;
            int m1 = (h->enam1 & 2) ? missile_pixel(h->posM1, h->nusiz1, x) : 0;
            int bl = ebl ? ball_pixel(h->posBL, 1 << ((h->ctrlpf >> 4) & 3), x) : 0;

            int blank = (h->vblank & 0x80) != 0;
            if (!blank) {
                /* colisões */
                if (p0 && pf) h->cxp0fb |= 0x80;
                if (p0 && bl) h->cxp0fb |= 0x40;
                if (p1 && pf) h->cxp1fb |= 0x80;
                if (p1 && bl) h->cxp1fb |= 0x40;
                if (m0 && pf) h->cxm0fb |= 0x80;
                if (m0 && bl) h->cxm0fb |= 0x40;
                if (m1 && pf) h->cxm1fb |= 0x80;
                if (m1 && bl) h->cxm1fb |= 0x40;
                if (bl && pf) h->cxblpf |= 0x80;
                if (m0 && p1) h->cxm0p |= 0x80;
                if (m0 && p0) h->cxm0p |= 0x40;
                if (m1 && p0) h->cxm1p |= 0x80;
                if (m1 && p1) h->cxm1p |= 0x40;
                if (p0 && p1) h->cxppmm |= 0x80;
                if (m0 && m1) h->cxppmm |= 0x40;
            }

            uint8_t col = h->colubk;
            uint8_t pfcol = h->colupf;
            if (h->ctrlpf & 2) pfcol = (u < 20) ? h->colup0 : h->colup1;
            int prio = (h->ctrlpf & 4) != 0;   /* PF/ball na frente dos sprites */
            if (!prio) {
                if (p0) col = h->colup0;
                if (p1) col = h->colup1;
                if (m0) col = h->colup0;
                if (m1) col = h->colup1;
                if (pf) col = pfcol;
                if (bl) col = pfcol;
            } else {
                if (pf) col = pfcol;
                if (bl) col = pfcol;
                if (p0) col = h->colup0;
                if (p1) col = h->colup1;
                if (m0) col = h->colup0;
                if (m1) col = h->colup1;
            }
            if (blank) col = 0;

            h->fb[y][x] = col;
            h->fb_mask[y][x] = (uint8_t)((pf ? HM_PF : 0) | (p0 ? HM_P0 : 0) | (p1 ? HM_P1 : 0) |
                                         (m0 ? HM_M0 : 0) | (m1 ? HM_M1 : 0) | (bl ? HM_BL : 0));
            h->fb_g0[y][x] = g0;
            h->fb_g1[y][x] = g1;
            h->fb_p0x[y][x] = (uint8_t)h->posP0;
            h->fb_p1x[y][x] = (uint8_t)h->posP1;
        }
    }
    if (++h->hpos >= 228) {
        h->hpos = 0;
        h->ext_hblank = 0;
        h->line++;
        if (h->line >= HERO_LINES) h->line = 0;
    }
}

/* ============================================================= TIA: escrita */
static int resp_x(const Hero *h) {
    /* hpos atual em color clocks; ver Stella 2.8.1 TIA.cxx RESP0 */
    int hp = h->hpos;
    if (hp < 68) return 3;
    return ((hp - 68) + 5) % 160;
}

#ifdef HERO_TIA_LOG
typedef struct { int hp, line, reg, val, p0, p1; } TiaLog;
TiaLog hero_tialog[4096]; int hero_tialog_n;
#define TLOG(h, rr, vv) do { int _r=(rr), _v=(vv); if (hero_tialog_n < 4096) { hero_tialog[hero_tialog_n].hp=(h)->hpos; hero_tialog[hero_tialog_n].line=(h)->line; hero_tialog[hero_tialog_n].reg=_r; hero_tialog[hero_tialog_n].val=_v; hero_tialog[hero_tialog_n].p0=(h)->posP0; hero_tialog[hero_tialog_n].p1=(h)->posP1; hero_tialog_n++; } } while (0)
#else
#define TLOG(h, reg, v) do { } while (0)
#endif

#ifndef TIA_SHIFT
#define TIA_SHIFT 0
#endif
static void tia_write(Hero *h, uint8_t a, uint8_t v) {
    int hp_saved = h->hpos;
    if (TIA_SHIFT) h->hpos = (h->hpos + TIA_SHIFT) % 228;
    if (h->line >= 100 && h->line <= 140) TLOG(h, a & 0x3F, v);
    switch (a & 0x3F) {
        case 0x00: /* VSYNC */
            if ((v & 2) && !(h->vsync & 2)) {
                h->frame_done = 1;
                h->frames++;
                h->line = 0;
            }
            h->vsync = v;
            break;
        case 0x01: h->vblank = v; break;
        case 0x02: break; /* WSYNC tratado no wr() */
        case 0x04: h->nusiz0 = v; break;
        case 0x05: h->nusiz1 = v; break;
        case 0x06: h->colup0 = v; break;
        case 0x07: h->colup1 = v; break;
        case 0x08: h->colupf = v; break;
        case 0x09: h->colubk = v; break;
        case 0x0A: h->ctrlpf = v; break;
        case 0x0B: h->refp0 = (v & 8) ? 1 : 0; break;
        case 0x0C: h->refp1 = (v & 8) ? 1 : 0; break;
        case 0x0D: h->pf0 = v; break;
        case 0x0E: h->pf1 = v; break;
        case 0x0F: h->pf2 = v; break;
        case 0x10: h->posP0 = resp_x(h); break;
        case 0x11: h->posP1 = resp_x(h); break;
        case 0x12: h->posM0 = resp_x(h); break;
        case 0x13: h->posM1 = resp_x(h); break;
        case 0x14: h->posBL = resp_x(h); break;
        case 0x15: h->ach[0].audc = v & 0x0F; break;
        case 0x16: h->ach[1].audc = v & 0x0F; break;
        case 0x17: h->ach[0].audf = v & 0x1F; break;
        case 0x18: h->ach[1].audf = v & 0x1F; break;
        case 0x19: h->ach[0].audv = v & 0x0F; break;
        case 0x1A: h->ach[1].audv = v & 0x0F; break;
        case 0x1B: h->grp0 = v; h->grp1_old = h->grp1; break;   /* shuffle P1 */
        case 0x1C: h->grp1 = v; h->grp0_old = h->grp0; h->enabl_old = h->enabl; break; /* shuffle P0+BL */
        case 0x1D: h->enam0 = v; break;
        case 0x1E: h->enam1 = v; break;
        case 0x1F: h->enabl = v; break;
        case 0x20: h->hmp0 = (v >> 4) & 0x0F; break;
        case 0x21: h->hmp1 = (v >> 4) & 0x0F; break;
        case 0x22: h->hmm0 = (v >> 4) & 0x0F; break;
        case 0x23: h->hmm1 = (v >> 4) & 0x0F; break;
        case 0x24: h->hmbl = (v >> 4) & 0x0F; break;
        case 0x25: h->vdelp0 = (v & 1) ? 1 : 0; break;
        case 0x26: h->vdelp1 = (v & 1) ? 1 : 0; break;
        case 0x27: h->vdelbl = (v & 1) ? 1 : 0; break;
        case 0x28: h->resmp0 = (v & 1) ? 1 : 0; break;
        case 0x29: h->resmp1 = (v & 1) ? 1 : 0; break;
        case 0x2A: { /* HMOVE */
            h->hm_clock = 0;
            h->hm_active = 1;
            for (int i = 0; i < 5; i++) h->hm_moving[i] = 1;
            if (h->hpos < 68) h->ext_hblank = 1;
            break;
        }
        case 0x2B: h->hmp0 = h->hmp1 = h->hmm0 = h->hmm1 = h->hmbl = 0; break;
        case 0x2C: h->cxm0p = h->cxm1p = h->cxp0fb = h->cxp1fb = 0;
                   h->cxm0fb = h->cxm1fb = h->cxblpf = h->cxppmm = 0; break;
        default: break;
    }
    h->hpos = hp_saved;
}

static uint8_t tia_read(Hero *h, uint8_t a) {
    uint8_t rv = 0;
    switch (a & 0x3F) {
        case 0x00: rv = h->cxm0p; break;
        case 0x01: rv = h->cxm1p; break;
        case 0x02: rv = h->cxp0fb; break;
        case 0x03: rv = h->cxp1fb; break;
        case 0x04: rv = h->cxm0fb; break;
        case 0x05: rv = h->cxm1fb; break;
        case 0x06: rv = h->cxblpf; break;
        case 0x07: rv = h->cxppmm; break;
        case 0x08: case 0x09: case 0x0A: case 0x0B: rv = 0x00; break; /* paddles */
        case 0x0C: rv = h->inpt4; break;
        case 0x0D: rv = h->inpt5; break;
        default: rv = 0; break;
    }
    if ((a & 0x3F) < 8) h->dbg_coll[a & 7] |= rv;
    return rv;
}

/* ================================================================== RIOT */
static void riot_tick(Hero *h) {
    if (++h->timer_div >= h->timer_interval) {
        h->timer_div = 0;
        if (h->intim == 0) { h->intim = 255; h->instat |= 0x80; }
        else h->intim--;
    }
}

/* ============================================================= ciclo da CPU */
static void cyc(Hero *h) {
    h->cycles++;
    tia_clock(h);
    tia_clock(h);
    tia_clock(h);
    riot_tick(h);
    if (++h->audio_div >= 38) {
        h->audio_div = 0;
        ac_phase0(&h->ach[0]);
        ac_phase0(&h->ach[1]);
        ac_phase1(&h->ach[0]);
        ac_phase1(&h->ach[1]);
        int v = ac_volume(&h->ach[0]) + ac_volume(&h->ach[1]);
        int16_t s = (int16_t)h->mixsum[v < 31 ? v : 30];
        h->audio_ring[h->audio_head] = s;
        h->audio_head = (h->audio_head + 1) % HERO_AUDIO_BUF;
        if (h->audio_head == h->audio_tail) h->audio_tail = (h->audio_tail + 1) % HERO_AUDIO_BUF;
    }
}

static uint8_t bus_read(Hero *h, uint16_t a) {
    uint16_t m = a & 0x1FFF;
    if (m < 0x80) return tia_read(h, (uint8_t)(m & 0x3F));
    if (m < 0x200) return h->ram[m & 0x7F];
    if (m >= 0x280 && m < 0x300) {
        switch (m & 0x2FF) {
            case 0x280: return h->swcha;
            case 0x282: return h->swchb;
            case 0x284: return h->intim;
            case 0x285: return h->instat;
            default: return 0x00;
        }
    }
    if (m >= 0x1000) {
        if (m == 0x1FF8 || m == 0x1FF9) { h->bank = (uint8_t)(m & 1); return 0x00; }  /* F8 hotspot (leitura) */
        return h->rom[(h->bank ? 4096 : 0) + (m & 0x0FFF)];
    }
    return 0x00;
}

static void bus_write(Hero *h, uint16_t a, uint8_t v) {
    uint16_t m = a & 0x1FFF;
    if (m < 0x80) { tia_write(h, (uint8_t)(m & 0x3F), v); return; }
    if (m < 0x200) { h->ram[m & 0x7F] = v; return; }
    if (m >= 0x280 && m < 0x300) {
        switch (m & 0x2FF) {
            case 0x294: h->timer_interval = 1; h->intim = v; h->timer_div = 0; break;
            case 0x295: h->timer_interval = 8; h->intim = v; h->timer_div = 0; break;
            case 0x296: h->timer_interval = 64; h->intim = v; h->timer_div = 0; break;
            case 0x297: h->timer_interval = 1024; h->intim = v; h->timer_div = 0; break;
            default: break;
        }
        return;
    }
    if (m >= 0x1000) {
        if (m == 0x1FF8 || m == 0x1FF9) h->bank = (uint8_t)(m & 1);  /* F8 hotspot */
        return;
    }
}

#define FC 0x01
#define FZ 0x02
#define FI 0x04
#define FD 0x08
#define FV 0x40
#define FN 0x80

static uint8_t rd(Hero *h, uint16_t a) { uint8_t v = bus_read(h, a); cyc(h); return v; }
static void wr(Hero *h, uint16_t a, uint8_t v) {
    bus_write(h, a, v);
    cyc(h);
    uint16_t m = a & 0x1FFF;
    if (m < 0x80 && (m & 0x3F) == 0x02) {          /* WSYNC */
        while (h->hpos != 0) cyc(h);
    }
}
static void idle(Hero *h) { cyc(h); }

static uint8_t fetch(Hero *h) { return rd(h, h->pc++); }
static uint16_t fetch16(Hero *h) { uint8_t lo = fetch(h); uint8_t hi = fetch(h); return (uint16_t)(lo | (hi << 8)); }
static void push(Hero *h, uint8_t v) { wr(h, (uint16_t)(0x100 + h->sp), v); h->sp--; }
static uint8_t pull(Hero *h) { h->sp++; return rd(h, (uint16_t)(0x100 + h->sp)); }

static void setzn(Hero *h, uint8_t v) {
    h->p = (uint8_t)((h->p & ~(FN | FZ)) | (v & FN) | (v ? 0 : FZ));
}

static uint8_t adc(Hero *h, uint8_t a, uint8_t b) {
    int c = h->p & FC, r = a + b + c;
    if ((a ^ r) & (b ^ r) & 0x80) h->p |= FV; else h->p &= (uint8_t)~FV;
    if (r > 0xFF) h->p |= FC; else h->p &= (uint8_t)~FC;
    r &= 0xFF;
    setzn(h, (uint8_t)r);
    return (uint8_t)r;
}

static uint8_t sbc(Hero *h, uint8_t a, uint8_t b) {
    int c = h->p & FC, r = a - b - (1 - c);
    if ((a ^ b) & (a ^ r) & 0x80) h->p |= FV; else h->p &= (uint8_t)~FV;
    if (r >= 0) h->p |= FC; else h->p &= (uint8_t)~FC;
    r &= 0xFF;
    setzn(h, (uint8_t)r);
    return (uint8_t)r;
}

static void cmp8(Hero *h, uint8_t a, uint8_t b) {
    if (a >= b) h->p |= FC; else h->p &= (uint8_t)~FC;
    setzn(h, (uint8_t)(a - b));
}

static uint8_t asl8(Hero *h, uint8_t v) { if (v & 0x80) h->p |= FC; else h->p &= (uint8_t)~FC; v <<= 1; setzn(h, v); return v; }
static uint8_t lsr8(Hero *h, uint8_t v) { if (v & 1) h->p |= FC; else h->p &= (uint8_t)~FC; v >>= 1; setzn(h, v); return v; }
static uint8_t rol8(Hero *h, uint8_t v) { uint8_t c = (h->p & FC) ? 1 : 0; if (v & 0x80) h->p |= FC; else h->p &= (uint8_t)~FC; v = (uint8_t)((v << 1) | c); setzn(h, v); return v; }
static uint8_t ror8(Hero *h, uint8_t v) { uint8_t c = (h->p & FC) ? 0x80 : 0; if (v & 1) h->p |= FC; else h->p &= (uint8_t)~FC; v = (uint8_t)((v >> 1) | c); setzn(h, v); return v; }

static void branch(Hero *h, int cond) {
    int8_t off = (int8_t)fetch(h);
    if (cond) {
        idle(h);
        uint16_t np = (uint16_t)(h->pc + off);
        if ((np & 0xFF00) != (h->pc & 0xFF00)) idle(h);
        h->pc = np;
    }
}

/* executa uma instrução; retorna ciclos gastos */
static int step(Hero *h) {
    uint32_t c0 = h->cycles;
    dbg_rec(h->pc, bus_read(h, h->pc));
    uint8_t op = fetch(h);
    uint16_t ea;
    uint8_t v;

    switch (op) {
        /* LDA */
        case 0xA9: h->a = fetch(h); setzn(h, h->a); break;
        case 0xA5: h->a = rd(h, fetch(h)); setzn(h, h->a); break;
        case 0xB5: h->a = rd(h, (uint8_t)(fetch(h) + h->x)); setzn(h, h->a); break;
        case 0xAD: h->a = rd(h, fetch16(h)); setzn(h, h->a); break;
        case 0xBD: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->x) & 0xFF00)) idle(h); h->a = rd(h, (uint16_t)(ea + h->x)); setzn(h, h->a); break;
        case 0xB9: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->y) & 0xFF00)) idle(h); h->a = rd(h, (uint16_t)(ea + h->y)); setzn(h, h->a); break;
        case 0xA1: { uint8_t z = (uint8_t)(fetch(h) + h->x); uint16_t a = (uint16_t)(bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)); h->a = rd(h, a); setzn(h, h->a); break; }
        case 0xB1: { uint8_t z = fetch(h); uint16_t a = (uint16_t)((bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)) + h->y);
                     if ((a & 0xFF00) != (((bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8))) & 0xFF00)) idle(h);
                     h->a = rd(h, a); setzn(h, h->a); break; }
        /* LDX */
        case 0xA2: h->x = fetch(h); setzn(h, h->x); break;
        case 0xA6: h->x = rd(h, fetch(h)); setzn(h, h->x); break;
        case 0xB6: h->x = rd(h, (uint8_t)(fetch(h) + h->y)); setzn(h, h->x); break;
        case 0xAE: h->x = rd(h, fetch16(h)); setzn(h, h->x); break;
        case 0xBE: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->y) & 0xFF00)) idle(h); h->x = rd(h, (uint16_t)(ea + h->y)); setzn(h, h->x); break;
        /* LDY */
        case 0xA0: h->y = fetch(h); setzn(h, h->y); break;
        case 0xA4: h->y = rd(h, fetch(h)); setzn(h, h->y); break;
        case 0xB4: h->y = rd(h, (uint8_t)(fetch(h) + h->x)); setzn(h, h->y); break;
        case 0xAC: h->y = rd(h, fetch16(h)); setzn(h, h->y); break;
        case 0xBC: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->x) & 0xFF00)) idle(h); h->y = rd(h, (uint16_t)(ea + h->x)); setzn(h, h->y); break;
        /* STA */
        case 0x85: wr(h, fetch(h), h->a); break;
        case 0x95: wr(h, (uint8_t)(fetch(h) + h->x), h->a); break;
        case 0x8D: wr(h, fetch16(h), h->a); break;
        case 0x9D: ea = fetch16(h); idle(h); wr(h, (uint16_t)(ea + h->x), h->a); break;
        case 0x99: ea = fetch16(h); idle(h); wr(h, (uint16_t)(ea + h->y), h->a); break;
        case 0x81: { uint8_t z = (uint8_t)(fetch(h) + h->x); uint16_t a = (uint16_t)(bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)); wr(h, a, h->a); break; }
        case 0x91: { uint8_t z = fetch(h); uint16_t a = (uint16_t)((bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)) + h->y); wr(h, a, h->a); break; }
        case 0x86: wr(h, fetch(h), h->x); break;
        case 0x96: wr(h, (uint8_t)(fetch(h) + h->y), h->x); break;
        case 0x8E: wr(h, fetch16(h), h->x); break;
        case 0x84: wr(h, fetch(h), h->y); break;
        case 0x94: wr(h, (uint8_t)(fetch(h) + h->x), h->y); break;
        case 0x8C: wr(h, fetch16(h), h->y); break;
        /* transfers */
        case 0xAA: idle(h); h->x = h->a; setzn(h, h->x); break;
        case 0x8A: idle(h); h->a = h->x; setzn(h, h->a); break;
        case 0xA8: idle(h); h->y = h->a; setzn(h, h->y); break;
        case 0x98: idle(h); h->a = h->y; setzn(h, h->a); break;
        case 0xBA: idle(h); h->x = h->sp; setzn(h, h->x); break;
        case 0x9A: idle(h); h->sp = h->x; break;
        /* stack */
        case 0x48: idle(h); push(h, h->a); break;
        case 0x08: idle(h); push(h, (uint8_t)(h->p | 0x30)); break;
        case 0x68: idle(h); idle(h); h->a = pull(h); setzn(h, h->a); break;
        case 0x28: idle(h); idle(h); h->p = (uint8_t)((pull(h) & (uint8_t)~0x10) | 0x20); break;
        /* AND */
        case 0x29: h->a &= fetch(h); setzn(h, h->a); break;
        case 0x25: h->a &= rd(h, fetch(h)); setzn(h, h->a); break;
        case 0x35: h->a &= rd(h, (uint8_t)(fetch(h) + h->x)); setzn(h, h->a); break;
        case 0x2D: h->a &= rd(h, fetch16(h)); setzn(h, h->a); break;
        case 0x3D: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->x) & 0xFF00)) idle(h); h->a &= rd(h, (uint16_t)(ea + h->x)); setzn(h, h->a); break;
        case 0x39: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->y) & 0xFF00)) idle(h); h->a &= rd(h, (uint16_t)(ea + h->y)); setzn(h, h->a); break;
        case 0x21: { uint8_t z = (uint8_t)(fetch(h) + h->x); uint16_t a = (uint16_t)(bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)); h->a &= rd(h, a); setzn(h, h->a); break; }
        case 0x31: { uint8_t z = fetch(h); uint16_t a = (uint16_t)((bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)) + h->y); h->a &= rd(h, a); setzn(h, h->a); break; }
        /* EOR */
        case 0x49: h->a ^= fetch(h); setzn(h, h->a); break;
        case 0x45: h->a ^= rd(h, fetch(h)); setzn(h, h->a); break;
        case 0x55: h->a ^= rd(h, (uint8_t)(fetch(h) + h->x)); setzn(h, h->a); break;
        case 0x4D: h->a ^= rd(h, fetch16(h)); setzn(h, h->a); break;
        case 0x5D: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->x) & 0xFF00)) idle(h); h->a ^= rd(h, (uint16_t)(ea + h->x)); setzn(h, h->a); break;
        case 0x59: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->y) & 0xFF00)) idle(h); h->a ^= rd(h, (uint16_t)(ea + h->y)); setzn(h, h->a); break;
        case 0x41: { uint8_t z = (uint8_t)(fetch(h) + h->x); uint16_t a = (uint16_t)(bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)); h->a ^= rd(h, a); setzn(h, h->a); break; }
        case 0x51: { uint8_t z = fetch(h); uint16_t a = (uint16_t)((bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)) + h->y); h->a ^= rd(h, a); setzn(h, h->a); break; }
        /* ORA */
        case 0x09: h->a |= fetch(h); setzn(h, h->a); break;
        case 0x05: h->a |= rd(h, fetch(h)); setzn(h, h->a); break;
        case 0x15: h->a |= rd(h, (uint8_t)(fetch(h) + h->x)); setzn(h, h->a); break;
        case 0x0D: h->a |= rd(h, fetch16(h)); setzn(h, h->a); break;
        case 0x1D: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->x) & 0xFF00)) idle(h); h->a |= rd(h, (uint16_t)(ea + h->x)); setzn(h, h->a); break;
        case 0x19: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->y) & 0xFF00)) idle(h); h->a |= rd(h, (uint16_t)(ea + h->y)); setzn(h, h->a); break;
        case 0x01: { uint8_t z = (uint8_t)(fetch(h) + h->x); uint16_t a = (uint16_t)(bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)); h->a |= rd(h, a); setzn(h, h->a); break; }
        case 0x11: { uint8_t z = fetch(h); uint16_t a = (uint16_t)((bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)) + h->y); h->a |= rd(h, a); setzn(h, h->a); break; }
        /* BIT */
        case 0x24: v = rd(h, fetch(h)); if ((h->a & v) == 0) h->p |= FZ; else h->p &= (uint8_t)~FZ; h->p = (uint8_t)((h->p & 0x3F) | (v & 0xC0)); break;
        case 0x2C: v = rd(h, fetch16(h)); if ((h->a & v) == 0) h->p |= FZ; else h->p &= (uint8_t)~FZ; h->p = (uint8_t)((h->p & 0x3F) | (v & 0xC0)); break;
        /* ADC */
        case 0x69: h->a = adc(h, h->a, fetch(h)); break;
        case 0x65: h->a = adc(h, h->a, rd(h, fetch(h))); break;
        case 0x75: h->a = adc(h, h->a, rd(h, (uint8_t)(fetch(h) + h->x))); break;
        case 0x6D: h->a = adc(h, h->a, rd(h, fetch16(h))); break;
        case 0x7D: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->x) & 0xFF00)) idle(h); h->a = adc(h, h->a, rd(h, (uint16_t)(ea + h->x))); break;
        case 0x79: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->y) & 0xFF00)) idle(h); h->a = adc(h, h->a, rd(h, (uint16_t)(ea + h->y))); break;
        case 0x61: { uint8_t z = (uint8_t)(fetch(h) + h->x); uint16_t a = (uint16_t)(bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)); h->a = adc(h, h->a, rd(h, a)); break; }
        case 0x71: { uint8_t z = fetch(h); uint16_t a = (uint16_t)((bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)) + h->y); h->a = adc(h, h->a, rd(h, a)); break; }
        /* SBC */
        case 0xE9: h->a = sbc(h, h->a, fetch(h)); break;
        case 0xE5: h->a = sbc(h, h->a, rd(h, fetch(h))); break;
        case 0xF5: h->a = sbc(h, h->a, rd(h, (uint8_t)(fetch(h) + h->x))); break;
        case 0xED: h->a = sbc(h, h->a, rd(h, fetch16(h))); break;
        case 0xFD: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->x) & 0xFF00)) idle(h); h->a = sbc(h, h->a, rd(h, (uint16_t)(ea + h->x))); break;
        case 0xF9: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->y) & 0xFF00)) idle(h); h->a = sbc(h, h->a, rd(h, (uint16_t)(ea + h->y))); break;
        case 0xE1: { uint8_t z = (uint8_t)(fetch(h) + h->x); uint16_t a = (uint16_t)(bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)); h->a = sbc(h, h->a, rd(h, a)); break; }
        case 0xF1: { uint8_t z = fetch(h); uint16_t a = (uint16_t)((bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)) + h->y); h->a = sbc(h, h->a, rd(h, a)); break; }
        /* CMP/CPX/CPY */
        case 0xC9: cmp8(h, h->a, fetch(h)); break;
        case 0xC5: cmp8(h, h->a, rd(h, fetch(h))); break;
        case 0xD5: cmp8(h, h->a, rd(h, (uint8_t)(fetch(h) + h->x))); break;
        case 0xCD: cmp8(h, h->a, rd(h, fetch16(h))); break;
        case 0xDD: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->x) & 0xFF00)) idle(h); cmp8(h, h->a, rd(h, (uint16_t)(ea + h->x))); break;
        case 0xD9: ea = fetch16(h); if ((ea & 0xFF00) != ((ea + h->y) & 0xFF00)) idle(h); cmp8(h, h->a, rd(h, (uint16_t)(ea + h->y))); break;
        case 0xC1: { uint8_t z = (uint8_t)(fetch(h) + h->x); uint16_t a = (uint16_t)(bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)); cmp8(h, h->a, rd(h, a)); break; }
        case 0xD1: { uint8_t z = fetch(h); uint16_t a = (uint16_t)((bus_read(h, z) | (bus_read(h, (uint8_t)(z + 1)) << 8)) + h->y); cmp8(h, h->a, rd(h, a)); break; }
        case 0xE0: cmp8(h, h->x, fetch(h)); break;
        case 0xE4: cmp8(h, h->x, rd(h, fetch(h))); break;
        case 0xEC: cmp8(h, h->x, rd(h, fetch16(h))); break;
        case 0xC0: cmp8(h, h->y, fetch(h)); break;
        case 0xC4: cmp8(h, h->y, rd(h, fetch(h))); break;
        case 0xCC: cmp8(h, h->y, rd(h, fetch16(h))); break;
        /* INC/DEC */
        case 0xE6: ea = fetch(h); v = rd(h, ea); idle(h); wr(h, ea, v); wr(h, ea, (uint8_t)(v + 1)); setzn(h, (uint8_t)(v + 1)); break;
        case 0xF6: ea = (uint8_t)(fetch(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, (uint8_t)(v + 1)); setzn(h, (uint8_t)(v + 1)); break;
        case 0xEE: ea = fetch16(h); v = rd(h, ea); wr(h, ea, v); wr(h, ea, (uint8_t)(v + 1)); setzn(h, (uint8_t)(v + 1)); break;
        case 0xFE: ea = (uint16_t)(fetch16(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, (uint8_t)(v + 1)); setzn(h, (uint8_t)(v + 1)); break;
        case 0xC6: ea = fetch(h); v = rd(h, ea); idle(h); wr(h, ea, v); wr(h, ea, (uint8_t)(v - 1)); setzn(h, (uint8_t)(v - 1)); break;
        case 0xD6: ea = (uint8_t)(fetch(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, (uint8_t)(v - 1)); setzn(h, (uint8_t)(v - 1)); break;
        case 0xCE: ea = fetch16(h); v = rd(h, ea); wr(h, ea, v); wr(h, ea, (uint8_t)(v - 1)); setzn(h, (uint8_t)(v - 1)); break;
        case 0xDE: ea = (uint16_t)(fetch16(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, (uint8_t)(v - 1)); setzn(h, (uint8_t)(v - 1)); break;
        case 0xE8: idle(h); h->x++; setzn(h, h->x); break;
        case 0xC8: idle(h); h->y++; setzn(h, h->y); break;
        case 0xCA: idle(h); h->x--; setzn(h, h->x); break;
        case 0x88: idle(h); h->y--; setzn(h, h->y); break;
        /* shifts */
        case 0x0A: idle(h); h->a = asl8(h, h->a); break;
        case 0x06: ea = fetch(h); v = rd(h, ea); idle(h); wr(h, ea, v); wr(h, ea, asl8(h, v)); break;
        case 0x16: ea = (uint8_t)(fetch(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, asl8(h, v)); break;
        case 0x0E: ea = fetch16(h); v = rd(h, ea); wr(h, ea, v); wr(h, ea, asl8(h, v)); break;
        case 0x1E: ea = (uint16_t)(fetch16(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, asl8(h, v)); break;
        case 0x4A: idle(h); h->a = lsr8(h, h->a); break;
        case 0x46: ea = fetch(h); v = rd(h, ea); idle(h); wr(h, ea, v); wr(h, ea, lsr8(h, v)); break;
        case 0x56: ea = (uint8_t)(fetch(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, lsr8(h, v)); break;
        case 0x4E: ea = fetch16(h); v = rd(h, ea); wr(h, ea, v); wr(h, ea, lsr8(h, v)); break;
        case 0x5E: ea = (uint16_t)(fetch16(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, lsr8(h, v)); break;
        case 0x2A: idle(h); h->a = rol8(h, h->a); break;
        case 0x26: ea = fetch(h); v = rd(h, ea); idle(h); wr(h, ea, v); wr(h, ea, rol8(h, v)); break;
        case 0x36: ea = (uint8_t)(fetch(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, rol8(h, v)); break;
        case 0x2E: ea = fetch16(h); v = rd(h, ea); wr(h, ea, v); wr(h, ea, rol8(h, v)); break;
        case 0x3E: ea = (uint16_t)(fetch16(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, rol8(h, v)); break;
        case 0x6A: idle(h); h->a = ror8(h, h->a); break;
        case 0x66: ea = fetch(h); v = rd(h, ea); idle(h); wr(h, ea, v); wr(h, ea, ror8(h, v)); break;
        case 0x76: ea = (uint8_t)(fetch(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, ror8(h, v)); break;
        case 0x6E: ea = fetch16(h); v = rd(h, ea); wr(h, ea, v); wr(h, ea, ror8(h, v)); break;
        case 0x7E: ea = (uint16_t)(fetch16(h) + h->x); v = rd(h, ea); wr(h, ea, v); wr(h, ea, ror8(h, v)); break;
        /* jumps */
        case 0x4C: h->pc = fetch16(h); break;
        case 0x6C: ea = fetch16(h); { uint16_t lo = rd(h, ea), hi = rd(h, (uint16_t)((ea & 0xFF00) | ((ea + 1) & 0xFF))); h->pc = (uint16_t)(lo | (hi << 8)); } break;
        case 0x20: { uint16_t t = fetch16(h); idle(h); uint16_t r = (uint16_t)(h->pc - 1); push(h, (uint8_t)(r >> 8)); push(h, (uint8_t)(r & 0xFF)); h->pc = t; break; }
        case 0x60: idle(h); idle(h); { uint8_t lo = pull(h); uint8_t hi = pull(h); h->pc = (uint16_t)((lo | (hi << 8)) + 1); } idle(h); break;
        case 0x40: idle(h); idle(h); { h->p = (uint8_t)((pull(h) & (uint8_t)~0x10) | 0x20); uint8_t lo = pull(h); uint8_t hi = pull(h); h->pc = (uint16_t)(lo | (hi << 8)); } break;
        case 0x00: fetch(h); idle(h); push(h, (uint8_t)(h->pc >> 8)); push(h, (uint8_t)(h->pc & 0xFF)); push(h, (uint8_t)(h->p | 0x30)); h->p |= FI; h->pc = (uint16_t)(bus_read(h, 0xFFFE) | (bus_read(h, 0xFFFF) << 8)); break;
        /* branches */
        case 0x10: branch(h, !(h->p & FN)); break;
        case 0x30: branch(h, (h->p & FN)); break;
        case 0x50: branch(h, !(h->p & FV)); break;
        case 0x70: branch(h, (h->p & FV)); break;
        case 0x90: branch(h, !(h->p & FC)); break;
        case 0xB0: branch(h, (h->p & FC)); break;
        case 0xD0: branch(h, !(h->p & FZ)); break;
        case 0xF0: branch(h, (h->p & FZ)); break;
        /* flags */
        case 0x18: idle(h); h->p &= (uint8_t)~FC; break;
        case 0x38: idle(h); h->p |= FC; break;
        case 0x58: idle(h); h->p &= (uint8_t)~FI; break;
        case 0x78: idle(h); h->p |= FI; break;
        case 0xB8: idle(h); h->p &= (uint8_t)~FV; break;
        case 0xD8: idle(h); h->p &= (uint8_t)~FD; break;
        case 0xF8: idle(h); h->p |= FD; break;
        case 0xEA: idle(h); break;
        default:
            h->illegal = op;
            hero_dbg_ill_pc = (uint16_t)(h->pc - 1); hero_dbg_ill_a = h->a; hero_dbg_ill_x = h->x; hero_dbg_ill_op = op;
            idle(h);
            break;
    }
    return (int)(h->cycles - c0);
}

/* ==================================================================== API */
void hero_reset_regs(Hero *h) {
    mem_zero(h->ram, sizeof(h->ram));
    h->vsync = h->vblank = h->nusiz0 = h->nusiz1 = 0;
    h->colup0 = h->colup1 = h->colupf = h->colubk = 0;
    h->ctrlpf = h->refp0 = h->refp1 = h->pf0 = h->pf1 = h->pf2 = 0;
    h->grp0 = h->grp1 = h->enam0 = h->enam1 = h->enabl = 0;
    h->hmp0 = h->hmp1 = h->hmm0 = h->hmm1 = h->hmbl = 0;
    h->vdelp0 = h->vdelp1 = h->vdelbl = 0;
    h->resmp0 = h->resmp1 = 0;
    h->grp0_old = h->grp1_old = h->enabl_old = 0;
    h->cxm0p = h->cxm1p = h->cxp0fb = h->cxp1fb = 0;
    h->cxm0fb = h->cxm1fb = h->cxblpf = h->cxppmm = 0;
    h->posP0 = h->posP1 = h->posM0 = h->posM1 = h->posBL = 0;
    h->hpos = 0; h->line = 0;
    h->swcha = 0xFF; h->swchb = 0x3F; h->inpt4 = 0x80; h->inpt5 = 0x80;
    h->intim = 0; h->instat = 0; h->timer_interval = 1; h->timer_div = 0;
    ac_reset(&h->ach[0]); ac_reset(&h->ach[1]);
    h->audio_div = 0; h->audio_phase = 0;
    h->audio_head = h->audio_tail = 0;
}

void hero_init(Hero *h, const uint8_t *rom8k) {
    mem_zero(h, sizeof(*h));
    for (int i = 0; i < 8192; i++) h->rom[i] = rom8k[i];
    for (int i = 0; i < 31; i++) {
        int v = i;
        /* Stella mixingTableEntry(v, 0x1e) aproximado: v*0x7fff/30*(60/(30+v)) */
        int f = (int)((double)v / 30.0 * 0x7fff * 60.0 / (30.0 + (double)v));
        if (f > 32767) f = 32767;
        h->mixsum[i] = (int16_t)f;
    }
    hero_reset_regs(h);
    h->bank = 1;
    h->pc = (uint16_t)(bus_read(h, 0xFFFC) | (bus_read(h, 0xFFFD) << 8));
    h->p = 0x24; h->sp = 0xFD; h->a = h->x = h->y = 0;
    h->illegal = 0;
}

void hero_run_cycles(Hero *h, int n) {
    uint32_t end = h->cycles + (uint32_t)n;
    while (h->cycles < end) step(h);
}

int hero_run_frame(Hero *h) {
    int f0 = h->frames;
    for (int i = 0; i < 8; i++) h->dbg_coll[i] = 0;
    h->frame_done = 0;
    while (!h->frame_done) step(h);
    return h->frames - f0;
}

int hero_audio_pop(Hero *h, int16_t *out, int max) {
    int n = 0;
    while (n < max && h->audio_tail != h->audio_head) {
        out[n++] = h->audio_ring[h->audio_tail];
        h->audio_tail = (h->audio_tail + 1) % HERO_AUDIO_BUF;
    }
    return n;
}
