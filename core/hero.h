/* H.E.R.O. (Activision, 1984, Atari 2600) - nucleo de emulacao 6507 + RIOT + TIA.
 *
 * Roda o cartucho original (8 KB, bankswitch F8) com CPU ciclo a ciclo e TIA
 * por color clock (video 160x192, colisoes, audio). O renderer moderno le as
 * camadas gravadas em fb_* (playfield, P0, P1, M0, M1, ball + grafismo ativo
 * em cada pixel) e desenha a arte nova por cima.
 *
 * Coordenadas nativas: 160 x 192 pixels TIA (x 0..159, y da linha visivel).
 */
#ifndef HERO_H
#define HERO_H

#include <stdint.h>

#define HERO_W 160
#define HERO_LINES 262          /* scanlines de um quadro NTSC */
#define HERO_VIS_Y0 40          /* primeira scanline visivel (apos VSYNC+VBLANK) */
#define HERO_VIS_H 192          /* scanlines visiveis */

/* bits de fb_mask */
#define HM_PF 0x01
#define HM_P0 0x02
#define HM_P1 0x04
#define HM_M0 0x08
#define HM_M1 0x10
#define HM_BL 0x20

/* eventos de audio (para o CLI drenar) */
#define HERO_AUDIO_BUF 2048

typedef struct {
    uint8_t audc, audf, audv;
    uint8_t clockEnable, noiseFeedback, noiseBit4, pulseHold;
    uint8_t divCounter, pulseCounter, noiseCounter;
} HeroAChan;

typedef struct {
    /* --- cartucho e RAM --- */
    uint8_t rom[8192];
    uint8_t bank;                 /* 0 = $1000..$1FFF -> rom[0..4095], 1 = rom[4096..8191] */
    uint8_t ram[128];

    /* --- CPU 6502 (6507) --- */
    uint16_t pc;
    uint8_t a, x, y, sp, p;
    uint8_t illegal;              /* opcode nao implementado (teste) */

    /* --- RIOT --- */
    uint8_t swcha, swchb, inpt4, inpt5;
    uint8_t intim, instat;
    uint16_t timer_interval;
    uint8_t timer_div;

    /* --- TIA registradores --- */
    uint8_t vsync, vblank, nusiz0, nusiz1, colup0, colup1, colupf, colubk, ctrlpf;
    uint8_t refp0, refp1, pf0, pf1, pf2, grp0, grp1, enam0, enam1, enabl;
    uint8_t hmp0, hmp1, hmm0, hmm1, hmbl;
    uint8_t hm_active, hm_clock, ext_hblank, hm_moving[5];
    uint8_t vdelp0, vdelp1, vdelbl, resmp0, resmp1;
    uint8_t grp0_old, grp1_old, enabl_old;

    /* colisao: bits no formato dos registradores de leitura */
    uint8_t cxm0p, cxm1p, cxp0fb, cxp1fb, cxm0fb, cxm1fb, cxblpf, cxppmm;
    uint8_t dbg_coll[8];   /* OR das leituras de colisao no frame (debug) */

    int posP0, posP1, posM0, posM1, posBL;   /* 0..159 */

    /* --- tempo --- */
    int hpos;                     /* color clocks 0..227 */
    int line;                     /* scanline desde o inicio do quadro */
    int frames;                   /* quadros completados */
    uint32_t cycles;              /* ciclos de CPU desde o reset */
    int frame_done;               /* 1 quando VSYNC sobe: quadro pronto para leitura */

    /* --- audio --- */
    HeroAChan ach[2];
    int audio_div, audio_phase;
    int16_t audio_ring[HERO_AUDIO_BUF];
    int audio_head, audio_tail;
    int16_t mixsum[31];

    /* --- camadas do quadro corrente --- */
    uint8_t fb[HERO_LINES][HERO_W];      /* cor TIA (byte COLOR) por pixel */
    uint8_t fb_mask[HERO_LINES][HERO_W]; /* HM_* */
    uint8_t fb_g0[HERO_LINES][HERO_W];   /* GRP0 ativo no pixel */
    uint8_t fb_g1[HERO_LINES][HERO_W];   /* GRP1 ativo no pixel */
    uint8_t fb_p0x[HERO_LINES][HERO_W];  /* posP0 no pixel */
    uint8_t fb_p1x[HERO_LINES][HERO_W];  /* posP1 no pixel */
} Hero;

void hero_init(Hero *h, const uint8_t *rom8k);
void hero_reset_regs(Hero *h);
/* roda ate o proximo VSYNC (um quadro). retorna frames completados. */
int hero_run_frame(Hero *h);
/* roda N ciclos de CPU (para testes de CPU). */
void hero_run_cycles(Hero *h, int n);
int hero_audio_pop(Hero *h, int16_t *out, int max);

/* constante util: cor TIA -> RGB (NTSC). Usada pelo CLI/render. */
uint32_t hero_tia_rgb(uint8_t color);

#endif
