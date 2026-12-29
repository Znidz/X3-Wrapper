/* Renders the soundtrack to a file without the game: listen MODE LEVEL SECONDS out.f32. Walks through menu, play getting hotter, a zap, a death and a warp. */
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include "../src/music.h"
int main(int c, char **v) { SDL_Init(0); if (!mus_start("music")) { puts("samples missing"); return 1; } const int m = atoi(v[1]), l = atoi(v[2]), n = atoi(v[3]) * 60; FILE *o = fopen(v[4], "wb"); static float b[1470];
    mus_scene(m, SC_PLAY, l, 0); SDL_Delay(300); if (c > 5) for (const char *q = v[5]; *q; q++) { printf("%s | %c\n", mus_name, *q); mus_rate(*q == 'g'); for (int k = 0; k < 60; k++) { mus_pull(b, 735, 1); SDL_Delay(4); } }
    printf("%s\n", mus_name); mus_gaps = 0; for (int f = 0; f < n; f++) { const float t = f / 60.f, q = (float)f / n; const int sc = q > .8f && q < .9f ? SC_WARP : SC_PLAY; mus_scene(m, sc, l + (q > .85f), q < .7f ? q : .4f); if (f == n * 5 / 10) mus_zap(); if (f == n * 7 / 10) mus_death();
        mus_pull(b, 735, 1); fwrite(b, 4, 1470, o); if (m) SDL_Delay(3); (void)t; } fclose(o); printf("mode %d level %d: gaps %d, cost %.1f%% of one core\n", m, l, mus_gaps, mus_cost); mus_stop(); return 0; }
