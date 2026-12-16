/* Ponte entre o app Swift e o manifesto de assets (assets/bin/manifest.h). */
#include "hero.h"
#include "manifest.h"

unsigned char hero_peek(const Hero *h, int addr) { return h->ram[addr & 0x7F]; }

int hero_art_count(void) { return ART_COUNT; }
const char *hero_art_name(int i) { return ART_ENTRIES[i].name; }
int hero_art_w(int i) { return ART_ENTRIES[i].w; }
int hero_art_h(int i) { return ART_ENTRIES[i].h; }
