#include "hero.h"
#include "render.h"
int hero_art_count(void);
const char *hero_art_name(int i);
int hero_art_w(int i);
int hero_art_h(int i);
unsigned char hero_peek(const Hero *h, int addr);
