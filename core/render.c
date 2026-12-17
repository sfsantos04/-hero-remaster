/* Renderer moderno do H.E.R.O. sobre o estado do núcleo (Hero).
 * Saida RGBA (por omissao 1080 x 1920): fundo escuro, paredes de rocha
 * texturizadas com luz nas arestas, sprites ilustrados (assets do bake),
 * feixe de laser com brilho e HUD moderno (POWER, dinamites, vidas, score).
 *
 * O estado de jogo (posicoes, colisoes, placar, energia) vem 100% do ROM;
 * este arquivo so troca a apresentacao.
 */
#include <stdint.h>
#include "hero.h"
#include "render.h"
#include "rom_sprites.h"
#ifdef RDBG
#include <stdio.h>
#include <stdlib.h>
#define DBG(...) do { if (getenv("RDBG")) fprintf(stderr, __VA_ARGS__); } while (0)
#else
#define DBG(...) do { } while (0)
#endif

/* ------------------------------------------------------------------ util */
static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }
static int iclamp(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }

static int hash2(int x, int y) {
    uint32_t n = (uint32_t)((uint32_t)x * 374761393u + (uint32_t)y * 668265263u);
    n = (n ^ (n >> 13)) * 1274126177u;
    return (int)(n ^ (n >> 16));
}

static void put_px(uint8_t *out, int W, int x, int y, int r, int g, int b) {
    if (x < 0 || y < 0 || x >= W) return;
    uint8_t *p = out + (y * W + x) * 4;
    p[0] = (uint8_t)iclamp(r, 0, 255);
    p[1] = (uint8_t)iclamp(g, 0, 255);
    p[2] = (uint8_t)iclamp(b, 0, 255);
    p[3] = 255;
}

static void add_px(uint8_t *out, int W, int H, int x, int y, int r, int g, int b) {
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    uint8_t *p = out + (y * W + x) * 4;
    p[0] = (uint8_t)imin(255, p[0] + r);
    p[1] = (uint8_t)imin(255, p[1] + g);
    p[2] = (uint8_t)imin(255, p[2] + b);
}

/* ------------------------------------------------------------- assets */
int renderer_scratch_bytes(int W, int H) {
    int ww = W / 4 + 2, wh = H / 4 + 2;
    return W * H * 4 + ww * wh * 2 + 1024;
}

void renderer_init(Renderer *r, int W, int H, uint8_t *scratch) {
    int i;
    uint8_t *p = (uint8_t *)r;
    for (i = 0; i < (int)sizeof(Renderer); i++) p[i] = 0;
    r->W = W; r->H = H;
    r->fw = W;
    r->fh = (int)((long)W * 192 / 160);
    if (r->fh > H * 78 / 100) r->fh = H * 78 / 100;
    r->fx = 0;
    r->fy = (int)(H * 0.10) + (W > H ? 0 : 0);
    if (r->fy + r->fh > H - 300) r->fy = H - 300 - r->fh;
    r->hud_y = r->fy + r->fh + 8;
    if (r->hud_y > H - 320) r->hud_y = H - 320;
    r->nbmp = 0;
    r->ww = W / 4 + 2; r->wh = H / 4 + 2;
    r->bg = scratch;
    r->warp = (int8_t *)(scratch + W * H * 4);
    for (i = 0; i < 128; i++) r->glyph[i] = -1;

    /* warp: ruido [-14..14] em 1/16 px TIA, suavizado por celulas de 4 px */
    for (int y = 0; y < r->wh; y++)
        for (int x = 0; x < r->ww; x++) {
            int v = hash2(x * 3 + 11, y * 3 + 7) & 31;
            r->warp[y * r->ww + x] = (int8_t)(v - 16);
        }

    /* fundo estatico */
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            float t = (float)y / (float)H;
            int r0 = (int)(6 + 8 * t), g0 = (int)(7 + 9 * t), b0 = (int)(11 + 14 * t);
            /* vinheta */
            float dx = (x - W * 0.5f) / (W * 0.62f), dy = (y - H * 0.45f) / (H * 0.62f);
            float v = 1.0f - 0.65f * (dx * dx + dy * dy);
            if (v < 0.25f) v = 0.25f;
            /* granulado */
            int n = (hash2(x >> 1, y >> 1) & 15) - 8;
            put_px(r->bg, W, x, y, (int)(r0 * v) + n / 2, (int)(g0 * v) + n / 2, (int)(b0 * v) + n / 2);
            r->bg[(y * W + x) * 4 + 3] = 255;
        }
    }
    /* painel do HUD (fundo estatico) */
    int hy = r->hud_y;
    for (int y = hy; y < H; y++) {
        for (int x = 0; x < W; x++) {
            float t = (float)(y - hy) / (float)(H - hy);
            int r0 = (int)(13 - 5 * t), g0 = (int)(15 - 6 * t), b0 = (int)(20 - 8 * t);
            int n = (hash2(x >> 2, y >> 2) & 7) - 4;
            uint8_t *q = r->bg + (y * W + x) * 4;
            q[0] = (uint8_t)iclamp(r0 + n, 0, 255);
            q[1] = (uint8_t)iclamp(g0 + n, 0, 255);
            q[2] = (uint8_t)iclamp(b0 + n, 0, 255);
            q[3] = 255;
        }
    }
    for (int x = 0; x < W; x++) {
        int d = (x * 30) % 30;
        uint8_t *q = r->bg + (hy * W + x) * 4;
        q[0] = 74; q[1] = 62; q[2] = 34;
        q = r->bg + ((hy + 1) * W + x) * 4;
        q[0] = 30; q[1] = 26; q[2] = 16;
        (void)d;
    }
}

int renderer_asset_slot(Renderer *r) { return r->nbmp < RENDER_MAX_BMP ? r->nbmp++ : -1; }

static int name_eq(const char *a, const char *b) {
    while (*a && *b) { if (*a != *b) return 0; a++; b++; }
    return *a == *b;
}

void renderer_bind_asset(Renderer *r, int slot, const char *name, const uint8_t *rgba, int w, int h) {
    if (slot < 0 || slot >= RENDER_MAX_BMP) return;
    r->bmp[slot].px = rgba; r->bmp[slot].w = w; r->bmp[slot].h = h;
    if (name[0] == 'g' && name[1] == 'l' && name[2] == 'y' && name[3] == 'p' && name[4] == 'h' && name[5] == '_' && name[6]) {
        unsigned char c = (unsigned char)name[6];
        if (c < 128) r->glyph[c] = slot;
    } else if (name_eq(name, "hero")) r->art_hero = slot;
    else if (name_eq(name, "bat")) r->art_bat = slot;
    else if (name_eq(name, "snake")) r->art_snake = slot;
    else if (name_eq(name, "spider")) r->art_spider = slot;
    else if (name_eq(name, "dynamite")) r->art_dyn = slot;
    else if (name_eq(name, "explosion")) r->art_expl = slot;
    else if (name_eq(name, "miner")) r->art_miner = slot;
    else if (name_eq(name, "lamp")) r->art_lamp = slot;
    else if (name_eq(name, "rock")) r->art_rock = slot;
}

/* ---------------------------------------------------------------- blits */
/* bilinear com alpha; tint multiplica RGB (0x100 = neutro); additive soma */
static void blit(Renderer *r, uint8_t *out, int id, int dx, int dy, int dw, int dh,
                 int flip, int tint_r, int tint_g, int tint_b, int alpha, int additive) {
    if (id < 0 || id >= r->nbmp) return;
    const RBmp *b = &r->bmp[id];
    if (!b->px || b->w < 1 || b->h < 1 || dw < 1 || dh < 1) return;
    int W = r->W, H = r->H;
    for (int y = 0; y < dh; y++) {
        int oy = dy + y;
        if (oy < 0 || oy >= H) continue;
        int sy = y * b->h / dh;
        if (sy >= b->h) sy = b->h - 1;
        const uint8_t *row = b->px + (sy * b->w) * 4;
        for (int x = 0; x < dw; x++) {
            int ox = dx + x;
            if (ox < 0 || ox >= W) continue;
            int sx = x * b->w / dw;
            if (flip) sx = b->w - 1 - sx;
            if (sx >= b->w) sx = b->w - 1;
            const uint8_t *s = row + sx * 4;
            int a = s[3] * alpha / 256;
            if (a <= 0) continue;
            int rgb[3] = { s[0] * tint_r / 256, s[1] * tint_g / 256, s[2] * tint_b / 256 };
            if (additive) {
                add_px(out, W, H, ox, oy, rgb[0] * a / 255, rgb[1] * a / 255, rgb[2] * a / 255);
            } else {
                uint8_t *p = out + (oy * W + ox) * 4;
                p[0] = (uint8_t)((rgb[0] * a + p[0] * (255 - a)) / 255);
                p[1] = (uint8_t)((rgb[1] * a + p[1] * (255 - a)) / 255);
                p[2] = (uint8_t)((rgb[2] * a + p[2] * (255 - a)) / 255);
            }
        }
    }
}

static int glyph_ref_h(Renderer *r) {
    int id = r->glyph['H'];
    if (id < 0) id = r->glyph['0'];
    if (id < 0) return 70;
    int h = r->bmp[id].h;
    return h > 0 ? h : 70;
}

static int text_width(Renderer *r, const char *s, int hpx) {
    int refh = glyph_ref_h(r);
    int w = 0;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == ' ') { w += hpx * 30 / 100; continue; }
        int id = c < 128 ? r->glyph[c] : -1;
        if (id < 0) { w += hpx / 2; continue; }
        w += r->bmp[id].w * hpx / refh + hpx * 8 / 100;
    }
    return w;
}

static void draw_text(Renderer *r, uint8_t *out, const char *s, int x, int y, int hpx, int cr, int cg, int cb, int right_align, int alpha) {
    int refh = glyph_ref_h(r);
    if (right_align) x -= text_width(r, s, hpx);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == ' ') { x += hpx * 30 / 100; continue; }
        int id = c < 128 ? r->glyph[c] : -1;
        if (id < 0) { x += hpx / 2; continue; }
        int gw = r->bmp[id].w * hpx / refh;
        int gh = r->bmp[id].h * hpx / refh;
        if (gw < 1) gw = 1;
        if (gh < 1) gh = 1;
        blit(r, out, id, x, y + (hpx - gh), gw, gh, 0, cr, cg, cb, alpha, 0);
        x += gw + hpx * 8 / 100;
    }
}

/* --------------------------------------------------------------- campo */
#define SPR_MAXQ 40
typedef struct { int x0, x1, y0, y1, player, open; } Quad;

static void draw_glow(Renderer *r, uint8_t *out, int cx, int cy, int rad, int cr, int cg, int cb, int strength) {
    int W = r->W, H = r->H;
    int x0 = imax(0, cx - rad), x1 = imin(W - 1, cx + rad);
    int y0 = imax(0, cy - rad), y1 = imin(H - 1, cy + rad);
    for (int y = y0; y <= y1; y++) {
        int dy = y - cy;
        for (int x = x0; x <= x1; x++) {
            int dx = x - cx;
            int d2 = dx * dx + dy * dy;
            if (d2 > rad * rad) continue;
            double t = (double)((long long)rad * rad - d2) / ((double)rad * (double)rad);
            int i = (int)(strength * t * t);   /* 0..strength, queda suave */
            add_px(out, W, H, x, y, i * cr / 255, i * cg / 255, i * cb / 255);
        }
    }
}

static const RomPat *match_pat(const uint8_t *rows, int len) {
    for (int k = 0; k < ROM_PATS_N; k++) {
        const RomPat *p = &ROM_PATS[k];
        if (p->len != len) continue;
        int eq = 1;
        for (int i = 0; i < len; i++) if (rows[i] != p->rows[i]) { eq = 0; break; }
        if (eq) return p;
        eq = 1;
        for (int i = 0; i < len; i++) if (rows[i] != p->rows[len - 1 - i]) { eq = 0; break; }
        if (eq) return p;
    }
    return 0;
}

void renderer_frame(Renderer *r, const Hero *h, uint8_t *out) {
    int W = r->W, H = r->H;
    r->frame++;
    /* 1. copia o fundo */
    for (int i = 0; i < W * H * 4; i++) out[i] = r->bg[i];

    /* 2. mascara PF (linhas TIA 0..134; HUD do TIA e substituido) */
    for (int y = 0; y < HERO_VIS_H; y++)
        for (int x = 0; x < HERO_W; x++)
            r->pf[y][x] = (y < 135 && (h->fb_mask[HERO_VIS_Y0 + y][x] & HM_PF)) ? 1 : 0;

    /* 3. paredes de rocha */
    int fw = r->fw, fh = r->fh, fx = r->fx, fy = r->fy;
    int bmp_rock = r->art_rock;
    const RBmp *rock = (bmp_rock >= 0 && bmp_rock < r->nbmp) ? &r->bmp[bmp_rock] : 0;
    for (int sy = 0; sy < fh; sy++) {
        int tyf = sy * 192 * 16 / fh;
        int wy = (sy >> 2) < r->wh ? r->warp[(sy >> 2) * r->ww + 0] : 0;
        const int8_t *wrow = &r->warp[(sy >> 2) * r->ww];
        for (int sx = 0; sx < fw; sx++) {
            int txf = sx * 160 * 16 / fw;
            int wx = wrow[(sx >> 2) % r->ww];
            int ix = (txf + wx) >> 4;
            int iy = (tyf + wy) >> 4;
            int oy = fy + sy, ox = fx + sx;
            if (ix < 0 || ix >= HERO_W || iy < 0 || iy >= HERO_VIS_H) continue;
            if (!r->pf[iy][ix]) {
                /* oco escuro da caverna: leve gradiente quente perto das paredes */
                continue;
            }
            /* sombreamento por bordas */
            int up2 = (iy >= 2) ? r->pf[iy - 2][ix] : 1;
            int up6 = (iy >= 6) ? r->pf[iy - 6][ix] : 1;
            int dn3 = (iy + 3 < 135) ? r->pf[iy + 3][ix] : 0;
            int lf = (ix >= 3) ? r->pf[iy][ix - 3] : 0;
            int rt = (ix + 3 < HERO_W) ? r->pf[iy][ix + 3] : 0;
            int shade = 200;                       /* 0..255 */
            int warm = 0;
            if (!up2) { shade = 300; warm = 70; }  /* topo iluminado */
            else if (!up6) { shade = 250; warm = 30; }
            if (!dn3) shade -= 70;                 /* sombra embaixo */
            if (!lf || !rt) shade -= 18;
            /* profundidade: escurece conforme desce do topo */
            int dtop = 0;
            while (dtop < 12 && iy - dtop > 0 && r->pf[iy - dtop][ix]) dtop++;
            shade -= dtop * 6;
            int n = (hash2(ix * 7 + 1, iy * 5 + 3) & 31) - 16;
            shade += n;
            if (shade < 40) shade = 40;
            int rr = 96, gg = 74, bb = 52;
            if (rock) {
                int tx = (sx + 13) & (rock->w - 1), ty = (sy + 7) & (rock->h - 1);
                if (rock->w == 1024 && rock->h == 1024) {
                    const uint8_t *p = rock->px + (ty * rock->w + tx) * 4;
                    rr = p[0]; gg = p[1]; bb = p[2];
                }
            }
            int r2 = rr * shade / 255 + warm;
            int g2 = gg * shade / 255 + warm * 3 / 4;
            int b2 = bb * shade / 255 + warm / 4;
            /* vinheta do campo */
            int vx = (sx - fw / 2) * 200 / fw, vy = (sy - fh / 2) * 200 / fh;
            int vg = 100 - (vx * vx + vy * vy) / 90;
            if (vg < 55) vg = 55;
            put_px(out, W, ox, oy, r2 * vg / 100, g2 * vg / 100, b2 * vg / 100);
        }
    }

    /* 4. sprites (P0/P1) no campo */
    Quad qs[SPR_MAXQ * 2];
    int nq = 0;
    int hero_q = -1;
    for (int pl = 0; pl < 2; pl++) {
        uint8_t bit = pl ? HM_P1 : HM_P0;
        int first = nq;
        for (int y = 0; y < 135; y++) {
            for (int q = first; q < nq; q++) if (qs[q].open && qs[q].y1 < y - 3) qs[q].open = 0;
            int x = 0;
            while (x < HERO_W) {
                while (x < HERO_W && !(h->fb_mask[HERO_VIS_Y0 + y][x] & bit)) x++;
                if (x >= HERO_W) break;
                int lo = x;
                while (x < HERO_W && (h->fb_mask[HERO_VIS_Y0 + y][x] & bit)) x++;
                int hi = x - 1;
                int found = -1;
                for (int q = first; q < nq; q++) {
                    if (qs[q].player != pl) continue;
                    if (qs[q].y1 < y - 3 || qs[q].y1 > y - 1) continue;
                    if (lo <= (qs[q].x1 % 160) + 4 && hi >= qs[q].x0 - 4) { found = q; break; }
                }
                if (found < 0 && lo == 0) {
                    /* run encostado na esquerda: pode ser wrap de sprite na direita */
                    for (int q = first; q < nq; q++) {
                        if (qs[q].player != pl) continue;
                        if (qs[q].y1 < y - 3 || qs[q].y1 > y - 1) continue;
                        if (qs[q].x1 >= 153) { found = q; qs[q].x1 = 160 + hi - 1 + 1; qs[q].y1 = y; qs[q].open = 1; break; }
                    }
                    if (found >= 0) continue;
                }
                if (found >= 0) {
                    if (lo < qs[found].x0) qs[found].x0 = lo;
                    if (hi > qs[found].x1 && qs[found].x1 < 160) qs[found].x1 = hi;
                    qs[found].y1 = y;
                    qs[found].open = 1;
                } else if (nq < SPR_MAXQ * 2) {
                    qs[nq].x0 = lo; qs[nq].x1 = hi; qs[nq].y0 = y; qs[nq].y1 = y; qs[nq].player = pl; qs[nq].open = 1;
                    nq++;
                }
            }
        }
        for (int q = first; q < nq; q++) qs[q].open = 0;
    }

    /* desenha sprites */
    static const int spr_draw_order[] = { 0 };
    (void)spr_draw_order;
    float scx = (float)fw / 160.0f, scy = (float)fh / 192.0f;
    for (int q = 0; q < nq; q++) {
        Quad *Q = &qs[q];
        int hgt = Q->y1 - Q->y0 + 1;
        if (hgt < 2) continue;
        int mid = ((Q->x0 + Q->x1) / 2) % 160;
        if (mid < 0) mid = 0;
        if (mid >= HERO_W) mid = HERO_W - 1;
        uint8_t rows[64];
        if (hgt > 64) hgt = 64;
        for (int i = 0; i < hgt; i++) {
            int yy = HERO_VIS_Y0 + Q->y0 + i;
            uint8_t v = 0;
            uint8_t bitm = Q->player ? HM_P1 : HM_P0;
            for (int k = 0; k < 8; k++) {
                int xx = (Q->x0 + k) % 160;
                if (xx < 0) xx += 160;
                if (h->fb_mask[yy][xx] & bitm) v |= (uint8_t)(0x80 >> k);
            }
            rows[i] = v;
        }
        /* tira linhas vazias das pontas */
        int a = 0, b = hgt - 1;
        while (a <= b && rows[a] == 0) a++;
        while (b >= a && rows[b] == 0) b--;
        if (b < a) continue;
        const RomPat *pat = match_pat(rows + a, b - a + 1);
        int art = -1;
        if (pat) art = pat->asset;
        else if (b - a + 1 >= 18) art = ART_HERO;

        DBG("quad pl=%d x=%d..%d y=%d..%d h=%d pat=%s art=%d\n", Q->player, Q->x0, Q->x1, Q->y0, Q->y1, b - a + 1,
            pat ? pat->name : "-", art);
        int dx = fx + (int)(Q->x0 * scx);
        int dy = fy + (int)(Q->y0 * scy);
        int qw = Q->x1 - Q->x0 + 1;
        if (qw > 10) qw = 8;
        int dw = (int)(qw * scx);
        int dh = (int)((Q->y1 - Q->y0 + 1) * scy);
        if (art == ART_HERO) {
            /* heroi: asset 256x768 ajustado a caixa do sprite */
            int flip = (h->ram[0xB0 & 0x7F] & 8) ? 1 : 0;
            if (dw < 10) dw = 10;
            blit(r, out, r->art_hero, dx, dy, dw, dh, flip, 256, 256, 256, 256, 0);
            /* luz do capacete */
            draw_glow(r, out, flip ? dx + dw / 4 : dx + dw * 3 / 4, dy + dh / 6, (int)(4 * scx), 255, 215, 150, 70);
            hero_q = q;
        } else if (art == ART_BAT) {
            blit(r, out, r->art_bat, dx - 4, dy - 4, dw + 8, dh + 8, 0, 256, 256, 256, 256, 0);
        } else if (art == ART_SPIDER) {
            blit(r, out, r->art_spider, dx - 4, dy - 4, dw + 8, dh + 8, 0, 256, 256, 256, 256, 0);
        } else if (art == ART_SNAKE) {
            blit(r, out, r->art_snake, dx - 4, dy - 4, dw + 8, dh + 8, 0, 256, 256, 256, 256, 0);
        } else if (art == ART_MINER) {
            blit(r, out, r->art_miner, dx - 4, dy - 4, dw + 8, dh + 8, 0, 256, 256, 256, 256, 0);
            draw_glow(r, out, dx + dw / 2, dy + dh / 2, (int)(18 * scx), 255, 200, 110, 90);
        } else if (art == ART_DYN) {
            blit(r, out, r->art_expl ? r->art_expl : r->art_dyn, dx - dw / 2, dy - dh / 2, dw * 2, dh * 2, 0, 256, 256, 256, 200, 1);
        } else if (art == ART_EXPL) {
            blit(r, out, r->art_expl, dx - dw / 2, dy - dh / 2, dw * 2, dh * 2, 0, 256, 230, 200, 230, 1);
        } else if (art == ART_LAMP) {
            blit(r, out, r->art_lamp, dx, dy, dw, dh, 0, 256, 256, 256, 256, 0);
            draw_glow(r, out, dx + dw / 2, dy + dh / 2, (int)(26 * scx), 255, 215, 130, 130);
        }
    }

    /* 5. misseis (M1/M0) -> brilho */
    for (int y = 0; y < 135; y++) {
        int x = 0;
        while (x < HERO_W) {
            while (x < HERO_W && !(h->fb_mask[HERO_VIS_Y0 + y][x] & (HM_M0 | HM_M1))) x++;
            if (x >= HERO_W) break;
            int lo = x;
            while (x < HERO_W && (h->fb_mask[HERO_VIS_Y0 + y][x] & (HM_M0 | HM_M1))) x++;
            int hi = x - 1;
            int cx = fx + (int)((lo + hi) * 0.5f * scx);
            int cy = fy + (int)(y * scy);
            draw_glow(r, out, cx, cy, (int)(7 * scx), 255, 130, 60, 200);
            put_px(out, W, cx, cy, 255, 240, 200);
        }
    }

    /* 6. laser (somente durante o jogo e enquanto o botao esta pressionado) */
    int AD = h->ram[0xAD & 0x7F];
    int F3 = h->ram[0xF3 & 0x7F];
    int in_play = (AD == 0) && (h->ram[0xBA & 0x7F] == 0) && (h->ram[0xF2 & 0x7F] == 0);
    if (in_play && hero_q >= 0 && F3 != 0xFD) {
        Quad *HQ = &qs[hero_q];
        int flip = (h->ram[0xB0 & 0x7F] & 8) ? 1 : 0;
        int ty = (HQ->y0 + HQ->y1) / 2;
        if (ty < 0) ty = 0;
        if (ty > 134) ty = 134;
        int mx = flip ? HQ->x0 : HQ->x1;
        int dirn = flip ? -1 : 1;
        int hitx = mx;
        for (int x = mx + dirn; x >= 0 && x < HERO_W; x += dirn) {
            hitx = x;
            if (r->pf[ty][x]) break;
        }
        int y0 = fy + (int)((HQ->y0 + (HQ->y1 - HQ->y0) * 42 / 100) * scy);
        int xa = fx + (int)(mx * scx), xb = fx + (int)(hitx * scx);
        if (xb < xa) { int t = xa; xa = xb; xb = t; }
        for (int x = xa; x <= xb; x++) {
            for (int dy2 = -3; dy2 <= 3; dy2++) {
                int yy = y0 + dy2;
                int core = 3 - (dy2 < 0 ? -dy2 : dy2);
                add_px(out, W, H, x, yy, 150 + core * 35, 40 + core * 25, 25 + core * 10);
                add_px(out, W, H, x, yy - 4, 90, 16, 10);
                add_px(out, W, H, x, yy + 4, 90, 16, 10);
            }
        }
        /* faiscas no ponto de impacto */
        int hx = fx + (int)(hitx * scx), hy = fy + (int)(ty * scy);
        draw_glow(r, out, hx, hy, (int)(26 * scx), 255, 210, 120, 220);
        for (int k = 0; k < 14; k++) {
            int ang = hash2(k * 7 + 3, (int)(r->frame / 3)) & 255;
            int len = 6 + (hash2(k, (int)(r->frame / 2)) & 15);
            for (int t = 0; t < len; t++) {
                int px = hx + ((ang * t) >> 6) * (k & 1 ? 1 : -1);
                int py = hy + ((hash2(k + 99, (int)(r->frame / 3)) & 63) - 32) * t / 32;
                add_px(out, W, H, px, py, 255 - t * 6, 190 - t * 5, 90);
            }
        }
    }

    /* 7. HUD moderno */
    int hy = r->hud_y;
    int power = h->ram[0xAB & 0x7F];
    if (power < 0) power = 0;
    if (power > 81) power = 81;
    int lives = (int)h->ram[0xB3 & 0x7F] - 1;
    int dyn = (int)h->ram[0xB2 & 0x7F] - 1;
    int level = (int)h->ram[0xF5 & 0x7F] + 1;
    if (lives < 0) lives = 0;
    if (dyn < 0) dyn = 0;

    draw_text(r, out, "POWER", 52, hy + 30, 44, 238, 234, 222, 0, 255);
    /* barra */
    int bx0 = 292, bx1 = W - 56, by0 = hy + 26, bh = 54;
    for (int y = by0; y < by0 + bh; y++)
        for (int x = bx0; x < bx1; x++) {
            int edge = (y == by0 || y == by0 + bh - 1 || x == bx0 || x == bx1 - 1);
            put_px(out, W, x, y, edge ? 96 : 24, edge ? 80 : 22, edge ? 34 : 14);
        }
    int fillw = (bx1 - bx0 - 8) * power / 81;
    for (int y = by0 + 4; y < by0 + bh - 4; y++)
        for (int x = bx0 + 4; x < bx0 + 4 + fillw; x++) {
            int t = (y - (by0 + 4)) * 100 / (bh - 8);
            int r2 = 236 - t / 3, g2 = 176 - t * 7 / 10, b2 = 20 + t;
            put_px(out, W, x, y, r2, g2, b2);
        }
    /* ponta vermelha */
    for (int y = by0 + 4; y < by0 + bh - 4; y++)
        for (int x = bx1 - 18; x < bx1 - 4; x++) put_px(out, W, x, y, 150, 34, 22);

    /* vidas (bonecos) */
    int icon_w = imin(110, (W - 200) / 6);
    int startx = (W - lives * icon_w) / 2;
    if (lives > 6) lives = 6;
    for (int i = 0; i < lives; i++)
        blit(r, out, r->art_hero, startx + i * icon_w, hy + 104, icon_w - 4, 112, 0, 240, 240, 250, 256, 0);
    /* dinamites */
    int dw = 44, dh = 92;
    int dx0 = (W - dyn * (dw + 6)) / 2;
    if (dyn > 10) dyn = 10;
    for (int i = 0; i < dyn; i++)
        blit(r, out, r->art_dyn, dx0 + i * (dw + 6), hy + 236, dw, dh, 0, 256, 256, 256, 256, 0);

    /* topo: score e nivel */
    unsigned sc = ((unsigned)h->ram[0xB7 & 0x7F] << 16) | ((unsigned)h->ram[0xB8 & 0x7F] << 8) | h->ram[0xB9 & 0x7F];
    char buf[16];
    for (int i = 5; i >= 0; i--) { unsigned dg = sc & 0xF; if (dg > 9) dg = 0; buf[i] = (char)('0' + dg); sc >>= 4; }
    buf[6] = 0;
    int t = (int)(hash2(1, 2) & 1);
    (void)t;
    draw_text(r, out, "SCORE", 52, 44, 30, 150, 140, 120, 0, 255);
    draw_text(r, out, buf, 52, 78, 54, 250, 244, 230, 0, 255);
    char lb[24] = "LEVEL 0";
    lb[6] = (char)('0' + (level % 10));
    if (level >= 10) { lb[5] = (char)('0' + (level / 10)); }
    draw_text(r, out, lb, W - 52, 58, 46, 244, 196, 90, 1, 255);

    /* atract: titulo moderno */
    if (h->ram[0xAD & 0x7F] != 0) {
        draw_glow(r, out, W / 2, fy + fh / 2, (int)(fh * 0.34), 70, 52, 30, 90);
        int th = 150;
        int tw = text_width(r, "H.E.R.O.", th);
        if (tw > W * 86 / 100) th = th * (W * 86 / 100) / tw;
        tw = text_width(r, "H.E.R.O.", th);
        draw_text(r, out, "H.E.R.O.", W / 2 + tw / 2, fy + fh / 2 - th, th, 255, 220, 120, 1, 255);
        int mw = text_width(r, "MOVE TO START", 44);
        draw_text(r, out, "MOVE TO START", W / 2 + mw / 2, fy + fh / 2 + 30, 44, 235, 230, 215, 1, 255);
    }
}
