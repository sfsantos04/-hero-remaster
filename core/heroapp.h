/* Fachada do app: structs opacos para o Swift (sem tuplas gigantes). */
#ifndef HEROAPP_H
#define HEROAPP_H

#include <stdint.h>

typedef struct HeroApp HeroApp;

HeroApp *heroapp_create(int W, int H);
int heroapp_art_count(void);
const char *heroapp_art_name(int i);
int heroapp_art_w(int i);
int heroapp_art_h(int i);
int heroapp_bind_art(HeroApp *a, int i, const uint8_t *rgba);
int heroapp_start(HeroApp *a, const uint8_t *rom8k);
void heroapp_input(HeroApp *a, int swchb, int swcha, int inpt4);
void heroapp_frame(HeroApp *a);
const uint8_t *heroapp_pixels(HeroApp *a);
int heroapp_frames(HeroApp *a);
int heroapp_peek(HeroApp *a, int addr);

#endif
