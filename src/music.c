/* The live soundtrack: a composer on top of GROOVE-36's sound engine (src/groove). GPL-3.0-or-later.
 *
 * How a tune is made:
 *   1. chords()  picks a progression of four chords that is known to work and voices it so that each note moves little.
 *   2. hook()    writes 600 one-bar tunes at random, marks each by some rules of thumb, and keeps the best.
 *   3. build()   lays drums, bass, chords and hook out in sections, from bare to full.
 *   4. next()    chooses the next two bars while playing, by how heated the game is.
 * Ten styles share all this: jungle, rave, ambient, 8-bit, glitch hop, Detroit techno, synthwave, electro, psytrance and radiophonic. An eleventh, which is what MIX plays, blends them all. They differ in their drums, bass, sounds, rhythms and tempo.
 *
 * How it learns: every tune is described by a few traits (see T_ below). GOOD adds a point to each trait the tune has, BAD takes one
 * away. Traits with more points are picked more often in new tunes, but nothing is ever ruled out. It is all in save/music.txt. */
#include <SDL2/SDL.h>
#include <math.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "groove/song.h"
#include "music.h"
#include "oldskool.h"
extern int mz_pads; extern float mz_level, mz_cut, mz_soft, mz_band; void mz_chord(const int *); extern void (*mz_extra)(float *, float *, float *, float *, int);
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
static int R(int a, int b) { return a + rand() % (b - a + 1); }
static void nolock(int on) { (void)on; }                      /* only our thread touches the engine */

/* ---------------------------------------------------------------- samples: read once, copied when a tune needs them */
static Sample kit909[NDRUM], kitCR[NDRUM], kitCH[NDRUM], kit808[NDRUM], kitGATE[NDRUM], kitPSY[NDRUM], kitTAPE[NDRUM], brk[8]; static char base[300];
static const char *const BR[8] = { "ROLLER", "SHUFFLER", "CHOPPER", "STEAMER", "TUMBLE", "GHOSTS", "TAMBO", "HALF STEP" };
static Sample dup(const Sample *s) { Sample t = *s; if (!s->d) return t; const size_t n = sizeof(float) * (s->frames + 4) * s->ch; t.d = malloc(n); if (t.d) memcpy(t.d, s->d, sizeof(float) * (s->frames + 2) * s->ch), memset(t.d + (s->frames + 2) * s->ch, 0, sizeof(float) * 2 * s->ch); return t; }
/* The drums of an 8-bit console, worked out here: a triangle that falls in pitch, and noise from a shift register clocked slowly, all in 16 steps of loudness. */
static void chip_kit(void)
{
    enum { KICK, SNARE, CLAP, BLIP, HAT, OPEN, TOM, CRASH }; static const float len[NDRUM] = { .16f, .17f, .12f, .05f, .035f, .13f, .20f, .75f };
    for (int k = 0; k < NDRUM; k++) { const int n = len[k] * SR; float *d = calloc(n + 4, sizeof *d); if (!d) continue; unsigned reg = 1; float ph = 0, cl = 0, nz = 1;
        for (int i = 0; i < n; i++) { const float t = (float)i / SR, u = floorf(t * 60) / 60, left = 1 - t / len[k];      /* consoles changed pitch and loudness 60 times a second */
            const float f = k == KICK ? 48 + 260 * expf(-t * 42) : k == TOM ? 90 + 190 * expf(-t * 13) : k == SNARE ? 150 + 130 * expf(-t * 50) : k == BLIP ? 1480 : 0, rate = k == HAT || k == OPEN ? 22000 : k == CRASH ? 15000 - 5000 * t : k == CLAP ? 7000 : 11000 - 26000 * u;
            ph += f / SR; ph -= (int)ph; cl += rate / SR; while (cl >= 1) { cl -= 1; const unsigned b = (reg ^ reg >> 1) & 1; reg = reg >> 1 | b << 14; nz = reg & 1 ? 1 : -1; }
            const float tri = roundf((4 * fabsf(ph - .5f) - 1) * 7.5f) / 7.5f, vol = roundf(15 * (k == CRASH || k == OPEN ? left * left : k == KICK || k == TOM ? sqrtf(left) : left)) / 15;
            d[i] = (k == KICK ? tri * .95f + (t < .006f ? nz * .3f : 0) : k == TOM ? tri * .8f : k == SNARE ? nz * .42f + tri * .35f * (t < .06f) : k == BLIP ? (ph < .25f ? .4f : -.13f) : nz * .36f) * vol * (i > n - 60 ? (n - i) / 60.f : 1); }
        kitCH[k] = (Sample){ .d = d, .frames = n + 2, .ch = 1, .rate = 1, .beats = 4 }; }
}
/* Three more kits, worked out here too: the booming 808 for electro, big gated drums for synthwave, and a short, hard kick for psytrance.
   A drum is a tone that falls in pitch, and noise. hold: the noise stays full for so long and then stops dead, which is what a gate does. */
typedef struct { float len, hz, fall, fallk, tone, toned, noise, noised, low, hold; } Drum;      /* low: how much of the bass is left in the noise, 0 = hiss only */
enum { D_PLAIN, D_CLAP, D_BELL };
static void make_kit(Sample *kit, const Drum *D, int bell)
{
    for (int k = 0; k < NDRUM; k++) { const Drum *a = &D[k]; const int n = a->len * SR, kind = k == 2 ? D_CLAP : k == 3 && bell ? D_BELL : D_PLAIN; float *d = calloc(n + 4, sizeof *d), pk = 1e-6f; if (!d) continue; unsigned g = 77 + k; float ph = 0, p2 = 0, l1 = 0, l2 = 0;
        for (int i = 0; i < n; i++) { const float t = (float)i / SR; g = g * 1664525u + 1013904223u; const float w = (int)g / 2147483648.f; l1 += (w - l1) * .55f; l2 += (w - l2) * .12f;
            ph += (a->hz + a->fall * expf(-t * a->fallk)) / SR; float x, y = (w - l2) * (1 - a->low) + l1 * a->low * 1.4f, e = a->hold > 0 ? (t < a->hold ? 1 - .35f * t / a->hold : .65f * expf(-(t - a->hold) * 160)) : expf(-t * a->noised);
            if (kind == D_CLAP) { e = t < .03f ? expf(-fmodf(t, .01f) * 210) : e; y = l1 - l2; }      /* a few hands, not quite together */
            if (kind == D_BELL) { p2 += 800.f / SR; x = (sinf(ph * 6.2832f) > 0 ? .5f : -.5f) + (sinf(p2 * 6.2832f) > 0 ? .5f : -.5f); } else x = sinf(ph * 6.2832f);
            d[i] = tanhf(x * a->tone * expf(-t * a->toned) * 1.5f + y * a->noise * e) * (i > n - 200 ? (n - i) / 200.f : 1); if (fabsf(d[i]) > pk) pk = fabsf(d[i]); }
        for (int i = 0; i < n; i++) d[i] *= .9f / pk; kit[k] = (Sample){ .d = d, .frames = n + 2, .ch = 1, .rate = 1, .beats = 4 }; }
}
static void more_kits(void)
{
    static const Drum E[NDRUM] = { { .80f, 47, 95, 55, 1, 4.5f, .03f, 200, .5f }, { .26f, 182, 60, 50, .6f, 20, .6f, 17, .2f }, { .32f, 1, 0, 1, 0, 1, 1, 15, .5f }, { .30f, 540, 0, 1, .5f, 13, 0, 1, 0 }, { .06f, 1, 0, 1, 0, 1, 1, 70, 0 }, { .34f, 1, 0, 1, 0, 1, 1, 10, 0 }, { .40f, 105, 45, 20, 1, 9, .04f, 40, .5f }, { 1.1f, 1, 0, 1, 0, 1, 1, 4, .1f } },
        G[NDRUM] = { { .32f, 52, 130, 48, 1, 9, .2f, 70, .6f }, { .36f, 178, 70, 34, .7f, 13, .75f, 1, .5f, .24f }, { .34f, 1, 0, 1, 0, 1, 1, 12, .5f }, { .05f, 900, 300, 90, .7f, 60, .3f, 80, .2f }, { .05f, 1, 0, 1, 0, 1, 1, 80, 0 }, { .28f, 1, 0, 1, 0, 1, 1, 12, 0 }, { .50f, 98, 120, 13, 1, 5.5f, .3f, 1, .6f, .20f }, { 1.4f, 1, 0, 1, 0, 1, 1, 3.2f, .2f } },
        P[NDRUM] = { { .19f, 48, 480, 75, 1, 10, .10f, 260, .3f }, { .16f, 200, 90, 60, .5f, 30, .7f, 28, .3f }, { .22f, 1, 0, 1, 0, 1, 1, 22, .4f }, { .06f, 1250, 500, 70, .6f, 60, .1f, 90, 0 }, { .04f, 1, 0, 1, 0, 1, 1, 95, 0 }, { .13f, 1, 0, 1, 0, 1, 1, 24, 0 }, { .24f, 130, 180, 22, 1, 14, .05f, 50, .5f }, { 1.2f, 1, 0, 1, 0, 1, 1, 3.6f, .1f } };
    make_kit(kit808, E, 1); make_kit(kitGATE, G, 0); make_kit(kitPSY, P, 0);
}
/* Percussion the way the tape studios of the 1960s made it: things struck and recorded, then played at other speeds or backwards. The metal ones ring at C, so that they can be tuned. */
static void tape_kit(void)
{
    enum { THUMP, SNAP, SWELL, WOOD, SHAKE, TWANG, METAL, WASH }; static const float len[NDRUM] = { .34f, .14f, .62f, .12f, .09f, .55f, 1.3f, 2.4f }, lamp[7] = { 1, 1.51f, 2.0f, 2.74f, 3.76f, 4.7f, 6.1f };
    for (int k = 0; k < NDRUM; k++) { const int n = len[k] * SR; float *d = calloc(n + 4, sizeof *d), pk = 1e-6f, l1 = 0, l2 = 0, ph = 0; if (!d) continue; unsigned g = 991 + k;
        for (int i = 0; i < n; i++) { const float t = (float)i / SR, back = len[k] - t; g = g * 1664525u + 1013904223u; const float w = (int)g / 2147483648.f; l1 += (w - l1) * .30f; l2 += (w - l2) * .05f; const float band = l1 - l2; float x = 0;
            if (k == THUMP) { ph += (58 + 70 * expf(-t * 40)) / SR; x = sinf(ph * 6.2832f) * expf(-t * 11) + band * .3f * expf(-t * 120); }
            else if (k == SNAP) x = band * expf(-t * 34) + sinf(t * 6.2832f * 330) * .25f * expf(-t * 50);
            else if (k == WOOD) x = (sinf(t * 6.2832f * 1046.5f) + .5f * sinf(t * 6.2832f * 2730)) * expf(-t * 48);
            else if (k == SHAKE) x = (w - l1) * sinf(3.1416f * t / len[k]);
            else if (k == TWANG) { ph += (261.6f + 26 * expf(-t * 9)) / SR; const float q = ph - (int)ph; x = (2 * q - 1) * expf(-t * 7) + .4f * sinf(ph * 6.2832f * 3) * expf(-t * 12); l1 += 0; }
            else { const float T = k == SWELL ? back : t, f = k == WASH ? 261.6f : 523.25f, slow = k == WASH ? 1.5f : k == SWELL ? 5 : 3.2f; for (int j = 0; j < 7; j++) x += sinf(T * 6.2832f * f * lamp[j]) * expf(-T * slow * (1 + j * .45f)) / (1 + j * .35f); x += band * (k == SWELL ? .9f : .25f) * expf(-T * slow * 1.6f); }
            d[i] = x * (i < 60 ? i / 60.f : 1) * (i > n - 300 ? (n - i) / 300.f : 1); if (fabsf(d[i]) > pk) pk = fabsf(d[i]); }
        for (int i = 0; i < n; i++) d[i] *= .85f / pk; kitTAPE[k] = (Sample){ .d = d, .frames = n + 2, .ch = 1, .rate = 1, .beats = 4 }; }
}
static int cache(void)
{
    char p[400]; int ok; snprintf(p, sizeof p, "%s/kits/909", base); ok = load_kit(p) > 5; for (int i = 0; i < NDRUM; i++) kit909[i] = dup(eng_sample(i));
    snprintf(p, sizeof p, "%s/kits/CR-78", base); ok &= load_kit(p) > 3; for (int i = 0; i < NDRUM; i++) kitCR[i] = dup(eng_sample(i));
    for (int i = 0; i < 8; i++) { snprintf(p, sizeof p, "%s/kits/JUNGLE BREAKS/%s 165 BPM.wav", base, BR[i]); ok &= load_sample(0, p); brk[i] = dup(eng_sample(0)); }
    chip_kit(); more_kits(); tape_kit(); return ok;
}
/* Everything: the drums, the bass and the colour (chords, lead and extras) can each come from another style. In the ten plain styles all three are the same. */
static int dr, bs, mx; static const int MM_OF[10] = { MM_JUNGLE, MM_RAVE, MM_AMBIENT, MM_CHIP, MM_GLITCH, MM_DETROIT, MM_SYNTH, MM_ELECTRO, MM_PSY, MM_RADIO };
static int si_of(int mm) { for (int i = 0; i < 10; i++) if (MM_OF[i] == mm) return i; return 0; }
static int dry; static struct { const Sample *kit; signed char b[2]; int blip; } kn;      /* the kit in use; dry: only note which, load nothing */
static void use_kit(const Sample *k) { kn.kit = k; kn.b[0] = kn.b[1] = -1; kn.blip = 0; if (!dry) for (int i = 0; i < NDRUM; i++) eng_set_sample(i, dup(&k[i])); }
static void use_break(int t, int b, int level) { kn.b[t] = b; if (!dry) eng_set_sample(t, dup(&brk[b])); PJ.p[t][P_BRK] = 1; PJ.p[t][P_LEVEL] = level; PJ.p[t][P_REVERB] = 10; PJ.p[t][P_FIT] = 1; }

/* ---------------------------------------------------------------- what you like */
enum { T_CHORDS, T_LEAD, T_BREAK, T_TOPS, T_TEMPO, T_RHYTHM, T_KEY, T_MOVE, T_BASS, T_SQUELCH, T_KEYS, T_WHO, T_LOW, T_ROLL, T_FEEL, T_JAZZ, NTRAIT };      /* new ones go last, with 0 for how it was before: tunes already marked good then stay as they are */
#define NST 11                                                /* styles: jungle, rave, ambient, 8-bit, glitch hop, Detroit, synthwave, electro, psytrance, radiophonic, everything. New ones go last: save/music.txt knows them by number */
static const int nval[NST][NTRAIT] = { { 6, 8, 8, 8, 8, 5, 7, 3, 2, 1, 5, 2, 2, 3, 3, 3 }, { 6, 8, 1, 8, 8, 4, 7, 3, 2, 4, 5, 2, 1, 3, 3, 3 }, { 6, 8, 1, 1, 8, 3, 7, 3, 1, 1, 3, 1, 1, 3, 3, 3 },
    { 6, 8, 5, 3, 8, 5, 7, 3, 3, 1, 4, 1, 1, 3, 2, 2 }, { 6, 8, 5, 8, 8, 5, 7, 3, 4, 3, 5, 1, 1, 3, 3, 3 },
    { 6, 8, 4, 3, 8, 5, 7, 3, 3, 1, 5, 1, 1, 3, 3, 3 }, { 6, 8, 4, 3, 8, 5, 7, 3, 3, 1, 1, 1, 1, 3, 2, 2 }, { 6, 8, 5, 3, 8, 5, 7, 3, 3, 2, 4, 1, 1, 3, 2, 2 }, { 6, 8, 3, 3, 8, 5, 7, 3, 4, 1, 3, 1, 1, 3, 2, 1 },
    { 6, 8, 4, 3, 8, 5, 7, 3, 3, 1, 3, 1, 1, 2, 2, 2 },
    { 6, 8, 8, 8, 8, 5, 7, 3, 6, 4, 5, 2, 2, 3, 3, 3 } };          /* how many choices each trait has */
#define NLV 101
typedef struct { signed char t[NTRAIT]; unsigned seed; } Recipe;
static float like[NST][NTRAIT][8]; static Recipe kept[NST][NLV]; static unsigned char keep[NST][NLV], variant[NST][NLV]; static Recipe now_; static int now_i, now_l;
char mus_name[64]; volatile int mus_mark; static SDL_atomic_t aRate;
static const char *const TASTE = "save/music.txt";
static void taste_load(void)
{
    FILE *f = fopen(TASTE, "r"); char w[16]; if (!f) return;
    while (fscanf(f, "%15s", w) == 1) { int s, a, b; float x;
        if (!strcmp(w, "like")) { if (fscanf(f, "%d %d %d %f", &s, &a, &b, &x) == 4 && s >= 0 && s < NST && a >= 0 && a < NTRAIT && b >= 0 && b < 8) like[s][a][b] = x < -4 ? -4 : x > 4 ? 4 : x; }
        else if (!strcmp(w, "keep")) { Recipe r; int ok = fscanf(f, "%d %d %u", &s, &a, &r.seed) == 3; char ln[160] = "", *q = ln; if (!fgets(ln, sizeof ln, f)) ok = 0; for (int i = 0; i < NTRAIT; i++) { char *e; b = strtol(q, &e, 10); if (e != q) r.t[i] = b; else if (i == T_SQUELCH && s >= 0 && s < NST) r.t[i] = r.seed % nval[s][i]; else if (i >= T_KEYS) r.t[i] = 0; else ok = 0; q = e; }      /* tunes kept before there was a squelch trait get one from their seed, and none of the later instruments */
            if (ok && s >= 0 && s < NST && a >= 0 && a < NLV) { for (int i = 0; i < NTRAIT; i++) if (r.t[i] < 0 || r.t[i] >= nval[s][i]) ok = 0; if (ok) { kept[s][a] = r; keep[s][a] = 1; } } }
        else if (!strcmp(w, "next")) { if (fscanf(f, "%d %d %d", &s, &a, &b) == 3 && s >= 0 && s < NST && a >= 0 && a < NLV) variant[s][a] = b; } }
    fclose(f);
}
static void taste_save(void)
{
    FILE *f = fopen("save/music.tmp", "w"); if (!f) return;
    for (int s = 0; s < NST; s++) { for (int i = 0; i < NTRAIT; i++) for (int k = 0; k < nval[s][i]; k++) if (like[s][i][k] != 0) fprintf(f, "like %d %d %d %.2f\n", s, i, k, like[s][i][k]);
        for (int l = 0; l < NLV; l++) { if (keep[s][l]) { fprintf(f, "keep %d %d %u", s, l, kept[s][l].seed); for (int i = 0; i < NTRAIT; i++) fprintf(f, " %d", kept[s][l].t[i]); fprintf(f, "\n"); } if (variant[s][l]) fprintf(f, "next %d %d %d\n", s, l, variant[s][l]); } }
    if (!fclose(f)) rename("save/music.tmp", TASTE);
}
static int pick(int s, int i)                                 /* a loaded dice: two points either way make a choice four times as likely, or a quarter */
{
    float w[8], sum = 0, r; const int n = nval[s][i]; for (int k = 0; k < n; k++) sum += w[k] = exp2f(like[s][i][k]) * (i == T_WHO && k ? (s ? .3f : .14f) : i == T_KEYS && !k && s < 5 ? .6f : 1);      /* the hoover is strong stuff: not too often */ r = R(0, 9999) / 10000.f * sum;
    for (int k = 0; k < n; k++) if ((r -= w[k]) < 0) return k; return n - 1;
}
static unsigned fresh; static int slot = -1;                     /* fresh: different each time a tune is made. slot: where the tune now playing is kept, if you marked it good */
static Recipe recipe(int s, int l)                            /* a new tune, or now and then one of those you marked good */
{
    static Recipe old[NST]; Recipe r; srand((s + 1) * 7919 + l * 131 + fresh); r.seed = rand(); slot = -1;
    int n = 0, w = R(0, 99); for (int i = 0; i < NLV; i++) n += keep[s][i]; if (fresh && n && w < (n > 4 ? 40 : 10 * n)) { int k = R(0, n - 1); for (int i = 0; i < NLV; i++) if (keep[s][i] && k-- == 0) { slot = i; return old[s] = kept[s][i]; } }
    for (int i = 0; i < NTRAIT; i++) { r.t[i] = pick(s, i); for (int k = 0; k < 3 && fresh && nval[s][i] > 2 && r.t[i] == old[s].t[i]; k++) r.t[i] = pick(s, i); }      /* and not too much like the last one */
    return old[s] = r;
}
static void mark(float by) { for (int i = 0; i < NTRAIT; i++) if (nval[now_i][i] > 1) { float *p = &like[now_i][i][now_.t[i]]; *p += by; if (*p > 4) *p = 4; if (*p < -4) *p = -4; } }
static int judge(int good)                                    /* returns 1 if the tune must go */
{
    if (good) { if (slot >= 0) return 0; mark(1); int k = now_l; if (keep[now_i][k]) for (k = 0; k < NLV - 1 && keep[now_i][k]; k++) {} kept[now_i][k] = now_; keep[now_i][k] = 1; slot = k; mus_mark = 1; }
    else { mark(slot >= 0 ? -2 : -1); if (slot >= 0) keep[now_i][slot] = 0; slot = -1; mus_mark = 0; }
    taste_save(); return !good;
}

/* ---------------------------------------------------------------- 1. chords */
static int key, ch[4], voic[4][4]; static const int MIN[7] = { 0, 2, 3, 5, 7, 8, 10 };
static int deg(int d) { int o = 0; while (d < 0) { d += 7; o--; } while (d > 6) { d -= 7; o++; } return MIN[d] + 12 * o; }      /* step of the minor scale, in semitones above the key note */
static void chords(int pr, int centre, int ninths)             /* ninths: the bass has the root, so the chord can have the ninth in its place, where that is not a semitone above */
{
    static const int PROG[6][4] = { {0,5,2,6}, {0,3,5,4}, {0,5,3,6}, {0,2,5,3}, {0,3,6,2}, {0,5,1,4} };      /* the last two are jazz: round in fourths, and two-five-one */
    memcpy(ch, PROG[pr], sizeof ch); int prev[4] = { centre - 9, centre - 3, centre + 2, centre + 7 };
    for (int c = 0; c < 4; c++) { int best = 1 << 30; const int t[4] = { ninths && deg(ch[c] + 1) - deg(ch[c]) == 2 ? 8 : 0, 2, 4, 6 };
        for (int perm = 0; perm < 24; perm++) { int p[4], q = perm, u[4] = { 0, 1, 2, 3 }; for (int i = 0; i < 4; i++) { const int k = q % (4 - i); q /= 4 - i; p[i] = u[k]; for (int j = k; j < 3; j++) u[j] = u[j + 1]; }
            int n[4], cost = 0; for (int i = 0; i < 4; i++) { int m = 48 + key + deg(ch[c] + t[p[i]]); while (m < prev[i] - 6) m += 12; while (m > prev[i] + 6) m -= 12; n[i] = m; cost += abs(m - prev[i]); }
            for (int i = 0; i < 3; i++) if (n[i + 1] - n[i] < 2) cost += 30;                     /* no crossing, no clashing */
            for (int i = 0; i < 4; i++) cost += abs(n[i] - (centre - 9 + (int[]){ 0, 6, 11, 16 }[i])) / 3;
            if (cost < best) { best = cost; memcpy(voic[c], n, sizeof n); } }
        memcpy(prev, voic[c], sizeof prev); }
}
/* ---------------------------------------------------------------- 2. the hook */
typedef struct { int n, at[12], len[12], d[12]; } Hook;          /* d: place in the five-note minor scale, 0 = the key note */
static int pen(int d) { static const int P[5] = { 0, 3, 5, 7, 10 }; int o = 0; while (d < 0) { d += 5; o--; } while (d > 4) { d -= 5; o++; } return P[d] + 12 * o; }
static int in_chord(int semi, int c) { semi = ((semi % 12) + 12) % 12; for (int k = 0; k < 4; k++) if (((deg(ch[c] + 2 * k) % 12) + 12) % 12 == semi) return k == 3 ? 1 : 2; return 0; }
static Hook hook(const char *r, int move, int drafts)           /* move: 0 calm, 1 between, 2 leaping about */
{
    Hook best = {0}; float bs = -1e9;
    for (int z = 0; z < drafts; z++) { Hook h = {0}; const int L = strlen(r); for (int i = 0; r[i]; i++) if (r[i] == 'x' && h.n < 12) h.at[h.n++] = i;
        for (int i = 0; i < h.n; i++) h.len[i] = (i < h.n - 1 ? h.at[i + 1] : L) - h.at[i];
        h.d[0] = R(2, 6); for (int i = 1; i < h.n; i++) h.d[i] = h.d[i - 1] + (int[]){ -2, -1, -1, 0, 1, 1, 2, 3 }[R(0, 7)];
        float s = 0; int lo = 99, hi = -99, rep = 0, leaps = 0, turns = 0, top = 0;
        for (int i = 0; i < h.n; i++) { const int d = h.d[i]; if (d < lo) lo = d; if (d > hi) hi = d; const float w = h.at[i] % 8 == 0 ? 1.6f : h.at[i] % 4 == 0 ? 1 : .4f;
            for (int c = 0; c < 4; c++) s += w * (in_chord(pen(d), c) - .8f) * (h.len[i] > 2 ? 1.5f : 1);      /* strong beats should belong to the chords */
            if (d < 0 || d > 9) s -= 6;
            if (i) { const int j = d - h.d[i - 1]; rep += !j; leaps += abs(j) > 1; if (i > 1 && j * (h.d[i - 1] - h.d[i - 2]) < 0) turns++; } }
        s -= 2.5f * fabsf(hi - lo - 3.f - move * 1.5f) + 2 * fabsf(leaps - (float)move) + 1.5f * fabsf(turns - 2.f); if (rep > 1) s -= 3 * (rep - 1);
        for (int i = 0; i < h.n; i++) top += h.d[i] == hi; if (top == 1) s += 2;                  /* one clear high point */
        const int e = h.d[h.n - 1] % 5; if (e == 0 || e == 3) s += 2; s += R(0, 100) / 60.f; if (s > bs) { bs = s; best = h; } }
    return best;
}
/* ---------------------------------------------------------------- 3. building the tune */
enum { S_AIR, S_GROOVE, S_TUNE, S_FULL, S_FULL2, NSEC };      /* each section is four patterns of two bars, one per chord */
#define FILLPAT 24                                            /* and S_GROOVE.. have a last pattern with a drum fill, from here */
static int style, acd[16], aca[16], acs[16], aco[16]; static float cut_[NSEC] = { .8f, 1, 1.15f, 1.4f, 1.5f };
static void note(int p, int t, int i, int n, int len, int vel, int sl) { Step *s = &PJ.pat[p].s[t][i]; step_default(t, s); s->on = 1; s->note = n; s->len = len < 1 ? 1 : len; s->vel = vel; s->slide = sl; }
static void row(int p, int t, const char *s) { for (int i = 0; s[i]; i++) { step_default(t, &PJ.pat[p].s[t][i]); if (s[i] != '.') { note(p, t, i, 60, 1, s[i] == 'X' ? 122 : s[i] == 'o' ? 58 : 96, 0); if (s[i] >= '2' && s[i] <= '4') PJ.pat[p].s[t][i].ratch = s[i] - '0'; } } }
static void chop(int p, int t, const char *s)                 /* "step:slice", then r = backwards, x3 = three times, -5 = lower */
{
    for (int i = 0; i < NSTEP; i++) step_default(t, &PJ.pat[p].s[t][i]);
    int st, sl, u; while (sscanf(s, " %d:%d%n", &st, &sl, &u) == 2) { s += u; note(p, t, st, 60, 1, 115, 0); Step *k = &PJ.pat[p].s[t][st]; k->cut = sl - 1; if (*s == 'r') { k->rev = 1; s++; } if (*s == 'x') { k->ratch = s[1] - '0'; s += 2; } if (*s == '-') { char *e; k->note = 60 - strtol(s + 1, &e, 10); s = e; } }
}
static int broot(int c) { int n = 24 + key + deg(ch[c]); while (n < 29) n += 12; while (n > 40) n -= 12; return n; }
/* The lead's sounds. The number after the name is one of GROOVE-36's presets; then filter and decay (-1 = as they are), and level, set so that all sound equally loud */
static const struct { const char *name; signed char pre, cut, dec; unsigned char lev; } LD[] = { { "pluck", 5, 75, 63, 90 }, { "bell", 9, -1, -1, 67 }, { "SID lead", 11, -1, -1, 52 }, { "SID arp", 12, -1, -1, 57 }, { "SID hollow", 15, -1, -1, 56 }, { "soft lead", 7, 70, -1, 81 }, { "SID sync", 13, -1, 60, 82 }, { "synth", 4, 76, 60, 116 }, { "303", 17, 56, -1, 80 }, { "SID ring", 14, -1, -1, 74 }, { "bleep", 20, -1, -1, 100 }, { "square", 11, -1, -1, 52 }, { "thin pulse", 11, -1, -1, 60 } };
enum { LD_SQUARE = 11, LD_THIN };
static const unsigned char LSET[NST][8] = { { 0, 1, 2, 3, 4, 5, 6, 10 }, { 7, 0, 6, 2, 3, 8, 5, 4 }, { 1, 0, 4, 5, 9, 2, 3, 10 }, { 11, 12, 2, 4, 6, 3, 9, 10 }, { 7, 0, 10, 6, 5, 8, 1, 4 },
    { 7, 0, 1, 5, 10, 4, 6, 8 }, { 5, 7, 2, 0, 1, 4, 6, 11 }, { 10, 6, 9, 7, 12, 0, 3, 4 }, { 8, 3, 6, 10, 7, 0, 9, 2 }, { 7, 5, 0, 1, 4, 9, 2, 6 }, { 0 } };      /* in the order of nval. The first few are in their old places, for tunes marked good before */
static int lead_a, lead_b, lead_now, roll; static float lead_gain = 1;
static void lead_set(int k)                                    /* the lead sits back: rounder and softer at the start than the preset, and less above 2 kHz */
{
    lead_now = k; preset_apply(T_SYN2, LD[k].pre); int16_t *l = PJ.p[T_SYN2]; if (LD[k].cut >= 0) l[P_CUTOFF] = LD[k].cut; if (LD[k].dec >= 0) l[P_DECAY] = LD[k].dec; l[P_LEVEL] = LD[k].lev * lead_gain * (mx == MM_CHIP && LD[k].pre != 20 ? 1.33f : mx > MM_CHIP && LD[k].pre >= 11 && LD[k].pre <= 15 ? 1.2f : 1); l[P_RESO] = l[P_RESO] * 6 / 10; l[P_FENV] = l[P_FENV] * 3 / 4; l[P_DRIVE] /= 2; if (l[P_ATTACK] < 10) l[P_ATTACK] = 10;
    if (l[P_ENGINE] == 2) { l[P_ACCENT] = 45; l[P_DIST] = 0; l[P_DELAY] = 45; } if (l[P_ARP]) { l[P_ARP] = 1 + now_.seed / 5 % 2; l[P_ARPSPD] = 2; } if (k >= LD_SQUARE) { l[P_PW] = k == LD_SQUARE ? 64 : 24; l[P_PWM] = 0; } mz_soft = 1 - expf(-6.2832f * (mx == MM_CHIP ? 5200 : 2300) / SR);
}
/* How the tune is played. The hook is what is written down; each time round it is phrased afresh, the way a player would:
   notes left out, moved off the beat, leaned into from a semitone away. The same phrasing holds for eight bars, so it still sounds meant. */
static Hook hk[2]; static int hk_bars, hk_oct, feel, jazz, pass; static unsigned pr;      /* pass: how many times the four chords have come round */
static int P100(void) { pr = pr * 1664525u + 1013904223u; return (pr >> 12) % 100; }
static void lead(int p, int c, int sec, int vary)              /* the first note bends to fit the chord; the last time round ends differently */
{
    const Hook *h = &hk[sec == S_FULL2]; const int amb = style == MM_AMBIENT, bars = sec == S_AIR && !amb ? 2 : hk_bars, root = 60 + key - (key > 6 ? 12 : 0) + 12 * (amb ? 0 : hk_oct);
    struct { int at, n, len, v, on; } e[32]; int n = 0; for (int i = 0; i < 32; i++) step_default(T_SYN2, &PJ.pat[p].s[T_SYN2][i]);
    pr = now_.seed ^ (pass + 1) * 2654435761u ^ (c % 2) * 40503u; for (int i = 0; i < 4; i++) P100();
    const int loose = feel || jazz, keepit = !loose ? 100 : amb ? 72 : sec == S_AIR ? 60 : sec == S_TUNE ? 62 + (pass > 2) * 8 : 78, rest = loose && c % 2 && P100() < 35;      /* rest: leaves the end of its answer empty */
    for (int b = 0; b < 2; b += bars) for (int i = 0; i < h->n; i++) {
        int d = h->d[i], at = b * 16 + h->at[i]; if (at > 31) continue; const int last = i == h->n - 1; if (vary && b == 2 - bars && i >= h->n - 2) d += last ? 2 : 1;
        int s = pen(d); if ((h->at[i] % 8 == 0 || h->len[i] > 3) && !in_chord(s, c)) for (int k = 1; k < 3; k++) { if (in_chord(s - k, c)) { s -= k; break; } if (in_chord(s + k, c)) { s += k; break; } }
        const int drop = P100(), move = P100(), up = P100(); int len = h->len[i], v = h->at[i] % 4 ? 84 : 106;
        if (i && drop >= keepit) continue; if (rest && at >= 20) continue;                      /* the note that starts a phrase stays */
        if (jazz && len > 3 && up < 20 + jazz * 12) { const int nine = deg(ch[c] + 1) - deg(ch[c]) == 2 ? deg(ch[c] + 1) % 12 : -1; if (nine >= 0) { int k = s - s % 12 + nine; if (k > s + 6) k -= 12; if (k < s - 6) k += 12; if (k >= 0) s = k; } }      /* long notes like to sit on the ninth */
        if (at % 4 == 0) { if (feel == 1 && move < 85 && at < 30) { at += 2; len -= 2; v = 98; } else if (feel == 2 && at && move < 75) { at -= move < 40 ? 1 : 2; len++; v = 104; } }      /* off the beat, or ahead of it */
        else if (feel == 1 && at % 2 && move < 50) at++, len--;
        e[n].at = at; e[n].n = root + s > 90 ? root + s - 12 : root + s; e[n].len = len < 1 ? 1 : len; e[n].v = v; e[n++].on = 1; }
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (e[j].at < e[i].at) { int k = e[i].at; e[i].at = e[j].at; e[j].at = k; k = e[i].n; e[i].n = e[j].n; e[j].n = k; }
    for (int i = 0; i < n; i++) { if (i && e[i].at == e[i - 1].at) { e[i].on = 0; continue; } int nx = 32; for (int j = i + 1; j < n; j++) if (e[j].at > e[i].at) { nx = e[j].at; break; }
        int len = e[i].len; const int at = e[i].at, n0 = e[i].n, gap = nx - at, r = P100(); if (len > gap) len = gap; if (len > 6) len = 6; if (feel == 1 && !amb && len > 2 && r < 60) len = 2;      /* off-beat notes are short ones */
        note(p, T_SYN2, at, n0, len, e[i].v, 0);
        if (roll == 1 && (!loose || r < 45)) for (int k = 1; k < len && k < 6 && at + k < 32; k++) { const int t = k % 3 == 1 ? 12 : k % 3 == 2 ? (in_chord(n0 - root + 7, c) ? 7 : 0) : 0; note(p, T_SYN2, at + k, n0 + t > 88 ? n0 : n0 + t, 1, 78 - k * 6, 0); PJ.pat[p].s[T_SYN2][at].len = 1; }      /* rolling: long notes break up into sixteenths, leaping an octave */
        if (roll == 2 && gap > 3 && (!loose || r < 40) && at + 3 < 32) { note(p, T_SYN2, at + 3, n0, 1, 58, 0); if (len > 2) PJ.pat[p].s[T_SYN2][at].len = 2; if (gap > 6 && at + 6 < 32) note(p, T_SYN2, at + 6, n0 + 12 > 88 ? n0 : n0 + 12, 1, 44, 0); } }      /* answering itself, softer */
    if (jazz) for (int i = 0; i < n; i++) if (e[i].on) { const int at = e[i].at, r = P100(), below = P100() < 65; if (r >= 14 + jazz * 16 || at < 1) continue; Step *q = PJ.pat[p].s[T_SYN2]; if (q[at - 1].on) continue;
        if (jazz == 2 && r < 16 && at > 1 && !q[at - 2].on) { note(p, T_SYN2, at - 2, scale_snap(e[i].n + 2, 1), 1, 70, 0); note(p, T_SYN2, at - 1, e[i].n - 1, 1, 66, 0); }      /* from above, from below, then the note itself */
        else note(p, T_SYN2, at - 1, e[i].n + (below ? -1 : 1), 1, 64, 0); for (int k = 1; k < 7 && at - 1 - k >= 0; k++) if (q[at - 1 - k].on) { if (q[at - 1 - k].len > k) q[at - 1 - k].len = k; break; } }
}
static int has_lead_now(int sec);
/* The 303 bass. How far its filter "squelches" goes from 0 (round and soft) to 1 (screaming). Each tune has a range of its own, and moves about in
   it: more in the busy parts and in the thick of the action, and slowly up and down over sixteen bars. */
/* The part of the piano, the organ or the stab: a rhythm over the chords. C a chord, l the low note alone. In the quiet sections, and taking turns with the tune in the full ones. */
static int piano_on; static const char *riff;                 /* piano_on: 0, or 1 + the instrument */
static void keys_step(int sec, int c, int pos)
{
    if (!piano_on || !(sec == S_AIR || sec == S_TUNE || sec == S_FULL2)) return; const int q = pos % 16; const char w = riff[q]; if (w == '.' || (pos > 27 && w == 'l')) return;
    int len = 1; while (q + len < 16 && riff[q + len] == '.') len++; const float st = 15.f / PJ.g[G_BPM], v = (q % 8 == 0 ? .86f : q % 4 == 2 ? .78f : .68f) * (sec == S_AIR ? .85f : 1) + R(-4, 4) * .01f, secs = st * (sec == S_AIR ? len * .95f : len > 2 ? 2.1f : len * .8f);
    const int inst = piano_on - 1, root = key + deg(ch[c]), low = 36 + root + (root < 5 ? 12 : 0); if (inst != OS_STAB && (w == 'l' || q == 0)) os_note(inst, low, v * .9f, -.15f, secs * 1.3f); if (w == 'l' && inst != OS_STAB) return;
    if (inst == OS_STAB) {                                         /* one minor seventh chord, moved about as a sampler does. Over a major chord, the one three semitones below holds all its notes */
        const int maj = (deg(ch[c] + 2) - deg(ch[c])) == 4; int n = 48 + root - (maj ? 3 : 0); while (n < 50) n += 12; while (n > 61) n -= 12; os_note(OS_STAB, n, v * (w == 'l' ? .6f : .95f), q % 4 ? .12f : -.12f, w == 'l' ? .09f : .5f); return; }
    for (int i = 0; i < 4; i++) os_note(inst, voic[c][i], v * (i == 3 ? 1 : .86f), i * .12f - .18f, secs); if (inst == OS_PIANO) os_note(inst, voic[c][3] + 12 > 88 ? voic[c][3] : voic[c][3] + 12, v * .72f, .2f, secs);
}
/* The hoover takes the lead's notes, an octave down and only the longer or stronger ones; the choir holds the chords */
static int hoover_on, choir_on, reese_on;
static void hoover_step(int p, int pos) { const Step *t = &PJ.pat[p].s[T_SYN2][pos]; if (hoover_on && t->on && (t->len > 1 || pos % 4 == 0)) os_note(OS_HOOVER, t->note - 12 < 41 ? t->note : t->note - 12, t->vel > 100 ? .8f : .62f, pos % 8 ? .15f : -.15f, 15.f / PJ.g[G_BPM] * (t->len * .92f)); }
static void choir_chord(int c, float v, float secs) { for (int i = 0; i < 4; i++) os_note(OS_CHOIR, voic[c][i], v, i * .3f - .45f, secs); }
/* The arpeggiator: runs through the chord's notes one at a time, over two or three octaves, in one of six orders. Its filter opens and closes over eight bars. */
static int arp_on, arp_way, arp_oct, arp_every;
static void arp_step(int sec, int c, int pos, float heat)
{
    if (!arp_on || pos % arp_every || (sec == S_GROOVE && mx != MM_AMBIENT && mx != MM_SYNTH)) return; static unsigned n; static float sweep; sweep += arp_every / 128.f; n = pos ? n + 1 : 0; const int len = 4 * arp_oct; int k;
    static const signed char zig[4] = { 0, 2, 1, 3 }, tre[8] = { 0, 1, 2, 0, 1, 2, 0, 3 };
    switch (arp_way) { case 0: k = n % len; break; case 1: k = len - 1 - n % len; break; case 2: { const int m = n % (2 * len - 2); k = m < len ? m : 2 * len - 2 - m; break; }
        case 3: k = zig[n % 4] + 4 * (n / 4 % arp_oct); break; case 4: k = tre[n % 8] + 4 * (n / 8 % arp_oct); break; default: k = n % 2 ? 0 : n / 2 % len; }
    const int note = voic[c][k % 4] + 12 * (k / 4) + (arp_oct < 3 && mx != MM_AMBIENT ? 12 : 0); const float open = .5f - .5f * cosf(sweep * 6.2832f), v = .22f + .42f * open + .16f * heat + (pos % 4 == 0 ? .10f : 0) - (sec == S_AIR ? .06f : 0);
    os_note(OS_ARP, note > 90 ? note - 12 : note, v, n % 2 ? .45f : -.45f, 15.f / PJ.g[G_BPM] * arp_every * (mx == MM_AMBIENT ? 1.6f : .85f));
}
/* 8-bit. A console had three voices to play with, so chords were faked: one voice running through the notes 50 times a second, too quick to hear apart. */
static int chip_way;                                          /* how the chords are played: 0 long, 1 off the beat, 2 galloping, 3 one note at a time with an echo */
static void chip_chord(int c, float v, float pan, float secs, int fast) { int n[4]; for (int i = 0; i < 4; i++) n[i] = voic[c][i] + (voic[c][0] < 55 ? 12 : 0); os_arp(n, 3 + (jazz > 0), v, pan, secs, fast ? .02f : .04f); }
static void chip_step(int sec, int c, int pos)
{
    if (mx != MM_CHIP) return; const float st = 15.f / PJ.g[G_BPM], v = has_lead_now(sec) ? .50f : .66f; const int q = pos % 16;
    if (sec == S_AIR || chip_way == 0) { if (q % 8 == 0 || (q == 14 && sec >= S_FULL)) chip_chord(c, v, q ? .25f : -.25f, st * (q == 14 ? 1.5f : 7), 1); if (chip_way != 3) return; }
    if (chip_way == 1 && q % 4 == 2) chip_chord(c, v * 1.1f, q % 8 == 2 ? -.3f : .3f, st * 1.4f, 1);
    if (chip_way == 2 && q % 4 != 1) chip_chord(c, q % 4 ? v * .85f : v * 1.1f, q % 8 < 4 ? -.25f : .25f, st * .8f, 1);
    if (chip_way == 3) { static const signed char w[8] = { 0, 1, 2, 3, 2, 1, 3, 2 }; const int n = voic[c][w[pos % 8]] + (pos % 16 > 7 ? 12 : 0), e = voic[c][w[(pos + 5) % 8]] + ((pos + 13) % 16 > 7 ? 12 : 0); os_note(OS_PULSE, n + 12, v, -.5f, st * .8f); if (pos % 2) os_note(OS_PULSE, e + 12, v * .45f, .7f, st * .7f); }
}
/* Radiophonic: three kinds of early electronic music in one, and the game's pace decides which is in front.
   Quiet: a new age cassette, with a harp, a choir and the sea. Next: a tape studio, with tuned metal, sounds played backwards and a galloping bass.
   Then baroque counterpoint on a modular synth: a steady stream of notes under the tune, and a second voice that answers it. In the thick of it, all at once. */
static int fig, gliss;                                        /* which figure the synth plays, which way the harp runs */
static void radio_step(int sec, int p, int c, int pos)
{
    if (mx != MM_RADIO) return; const float st = 15.f / PJ.g[G_BPM]; const int q = pos % 16;
    if (sec == S_AIR || sec >= S_FULL) {                      /* the harp: a run over the chord's notes, then a few left hanging */
        const int up = (c + gliss) % 2 == 0, k = up ? pos : 7 - pos; const float v = sec == S_AIR ? .62f : .46f;
        if (pos < 8) os_note(OS_HARP, voic[c][k % 4] + 12 * (k / 4) + (voic[c][0] < 56 ? 12 : 0), v * (.7f + .04f * pos), pos * .12f - .4f, st * 14);
        else if (sec == S_AIR && (pos == 14 || pos == 20 || pos == 26)) os_note(OS_HARP, voic[c][(pos / 2 + c) % 4] + 12, v * .8f, pos == 20 ? -.4f : .4f, st * 12); }
    if (pos == 0 && (sec == S_AIR || sec == S_FULL2 || choir_on)) choir_chord(c, sec == S_AIR ? .55f : .36f, st * 30);
    if (sec >= S_TUNE) {
        static const signed char F[3][16] = { { 0, 2, 1, 2, 3, 2, 1, 2, 0, 2, 1, 2, 3, 2, 1, 2 }, { 0, 1, 2, 3, 2, 1, 0, 1, 2, 3, 4, 3, 2, 1, 2, 1 }, { 3, 2, 3, 1, 3, 2, 3, 0, 3, 2, 3, 1, 3, 2, 4, 2 } };
        const int k = F[fig][q]; os_note(OS_MOOG, voic[c][k % 4] + 12 * (k / 4), q % 4 ? .40f : .54f, -.4f, st * .75f);
        const Step *l = PJ.pat[p].s[T_SYN2]; if (sec >= S_FULL && pos >= 8 && l[pos - 8].on && !l[pos].on) { int n = scale_snap(scale_snap(l[pos - 8].note - 1, -1) - 1, -1); if (!in_chord(n - 48 - key, c)) n = scale_snap(n - 1, -1); os_note(OS_MOOG, n, .72f, .45f, st * l[pos - 8].len * .85f); } }      /* the answer comes half a bar later, a third or so lower */
    if ((sec == S_GROOVE || sec >= S_FULL) && pos == 18 && R(0, 2) == 0) os_note(OS_SIREN, 58 + (key + deg(ch[c])) % 12, .34f, R(0, 1) ? .6f : -.6f, st * 7);      /* an oscillator swept by hand */
}
/* What marks the big moments: an orchestra hit, or on the console a burst of notes shooting upwards */
static void big_hit(int semis, float v, float secs)
{
    if (mx == MM_RADIO) { for (int i = 0; i < 8; i++) os_note(i % 2 ? OS_HARP : OS_MOOG, 48 + key + semis + (int[]){ 0, 7, 12, 15, 19, 24, 27, 31 }[i], v * .75f, i * .2f - .7f, secs); eng_trigger(7, 60 + (key + semis) % 12, 110, 2); return; }
    if (mx != MM_CHIP) { os_note(OS_ORCH, 48 + key + semis, v, 0, secs); return; }
    const int r = 48 + key + semis; os_arp((int[]){ r, r + 7, r + 12, r + 15, r + 19, r + 24 }, 6, v * .62f, 0, secs * .45f, .03f);
}
/* Glitch hop's bass: its filter opens and closes in time with the beat, at a speed that changes every half bar. */
static float wob[4], wob_lo, wob_hi;                          /* swings per step, for each half bar of the two */
static void wobble_roll(int sec) { static const float W[8] = { .25f, .25f, .5f, .5f, .375f, .75f, .125f, 1 }; for (int i = 0; i < 4; i++) wob[i] = W[sec < S_TUNE ? R(0, 2) : sec < S_FULL ? R(0, 4) : R(0, 7)]; if (R(0, 1)) wob[2] = wob[0]; }
static void wobble(int sec, int pos, float part, float heat)   /* part: how far into the step we are, 0..1 */
{
    const int h = pos / 8 % 4; const float x = .5f + .5f * cosf(((pos % 8) + part) * wob[h] * 6.2832f), top = wob_lo + (wob_hi - wob_lo) * (sec >= S_FULL ? 1 : .72f) + heat * 5;
    PJ.p[T_SYN1][P_CUTOFF] = lrintf(wob_lo + (top - wob_lo) * x);
}
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float squelch = -1, sq_lo, sq_hi; static int sq_rise;
static void squelch_set(float q)
{
    int16_t *b = PJ.p[T_SYN1]; b[P_CUTOFF] = 47 + q * 17; b[P_RESO] = 22 + q * 76; b[P_FENV] = 9 + q * 32; b[P_ACCENT] = 40 + q * 56; b[P_DRIVE] = 6 + q * 30; b[P_FDECAY] = 58 - q * 10; b[P_LEVEL] = b[P_ACWAVE] == 1 ? 122 - q * 22 : 104;      /* the square wave loses body when it is soft */
}
static void squelch_move(int sec, float heat, float bars)
{
    if (squelch < 0) return; const float wave = .5f - .5f * cosf(bars * 6.2832f / 16), busy = sec >= S_FULL ? 1 : sec == S_TUNE ? .55f : .2f;
    const float at = sq_rise ? clampf(bars / 24, 0, 1) * .7f + wave * .3f : busy * .35f + wave * .4f + heat * .25f; squelch += (sq_lo + (sq_hi - sq_lo) * clampf(at, 0, 1) - squelch) * .003f; squelch_set(squelch);
}
static void bass(int p, int c, int kind)
{
    const int r = broot(c), f = r + 7 > 45 ? r - 5 : r + 7, n = broot((c + 1) % 4); int ap = scale_snap(n > r ? n - 2 : n + 2, n > r ? -1 : 1); if (ap == n) ap = r;       /* ap leads into the next chord */
    if (kind == 0) { note(p,T_SYN1,0,r,6,112,0); note(p,T_SYN1,10,r,4,96,0); note(p,T_SYN1,16,r,6,112,0); note(p,T_SYN1,24,f,3,96,0); note(p,T_SYN1,28,ap,4,100,1); }
    else if (kind == 1) { note(p,T_SYN1,0,r,3,112,0); note(p,T_SYN1,3,r,3,98,0); note(p,T_SYN1,10,r+12,2,94,0); note(p,T_SYN1,12,r,4,104,0); note(p,T_SYN1,16,r,3,112,0); note(p,T_SYN1,19,r,3,98,0); note(p,T_SYN1,24,f,3,100,0); note(p,T_SYN1,28,ap,4,104,1); }
    else if (kind == 2) { for (int i = 0; i < 32; i++) if (aco[i % 16]) note(p, T_SYN1, i, scale_snap(r + acd[i % 16], 1), 1, aca[i % 16] ? 125 : 90, acs[i % 16]); }
    else if (kind == 4) { for (int i = 0; i < 32; i += 2) note(p, T_SYN1, i, (i > 27 ? ap : r) + (i % 4 ? 24 : 12), 2, i % 8 ? 98 : 112, 0); }      /* 8-bit: bouncing octaves */
    else if (kind == 5) { for (int i = 0; i < 32; i++) if (i % 4 != 1) note(p, T_SYN1, i, (i > 27 ? ap : i % 16 > 11 ? f : r) + 12, 1, i % 4 ? 92 : 114, 0); }      /* galloping */
    else if (kind == 6) { static const signed char at[10] = { 0, 3, 6, 8, 11, 14, 16, 19, 22, 28 }, up[10] = { 0, 0, 12, 0, 7, 12, 0, 0, 12, 0 }; for (int i = 0; i < 10; i++) note(p, T_SYN1, at[i], (i == 9 ? ap : up[i] == 7 ? f : r + up[i]) + 12, i == 9 ? 4 : 2, i % 3 ? 96 : 112, 0); }
    else if (kind == 3) note(p, T_SYN1, 0, r, 30, 100, 0);   /* ambient: one long note */
    else if (kind < 17) {                                     /* written out as step:length:higher by. Glitch hop: long notes for the wobble, with holes. Detroit: short, ahead of the beat. Electro: robotic jumps */
        static const char *const W[10] = { "0:6:0 7:3:0 12:2:12 16:8:0 26:2:12 28:4:9", "0:3:0 3:3:0 8:2:12 11:4:0 16:6:0 24:2:7 27:5:9", "0:10:0 14:2:12 16:4:0 22:6:0 30:2:9", "0:2:0 3:2:12 6:6:0 16:2:0 19:2:12 22:5:0 28:4:9",
            "0:1:0 3:1:0 6:1:12 10:1:0 14:2:0 16:1:0 19:1:0 22:1:12 26:1:7 28:1:0 30:2:9", "2:1:0 3:1:0 6:1:0 10:1:0 11:1:12 14:1:0 18:1:0 19:1:0 22:1:7 26:1:0 27:1:12 30:1:9", "0:2:0 6:2:0 9:1:12 12:2:0 16:2:0 22:2:0 25:1:12 28:2:7 30:2:9",
            "0:1:0 2:1:0 3:1:12 6:1:0 8:1:12 10:1:0 11:1:0 14:1:12 16:1:0 18:1:0 19:1:12 22:1:0 24:1:7 26:1:12 28:1:0 30:1:9", "0:2:0 3:1:0 6:1:12 7:1:0 10:2:0 16:2:0 19:1:0 22:1:12 23:1:0 26:1:7 28:2:9", "0:1:0 1:1:0 4:1:12 6:1:0 9:1:0 12:1:12 14:1:0 16:1:0 17:1:0 20:1:12 22:1:0 25:1:0 28:1:7 30:1:9" };
        const char *w = W[kind - 7]; int at, len, up, u; while (sscanf(w, " %d:%d:%d%n", &at, &len, &up, &u) == 3) { w += u; note(p, T_SYN1, at, up == 9 ? ap : up == 7 ? f : r + up, len, at % 8 ? 98 : 114, up == 9 || (up == 12 && at % 16 > 8)); } }
    else if (kind < 20) for (int i = 0; i < 32; i += kind == 17 ? 2 : 1) note(p, T_SYN1, i, (i > 27 ? ap : r) + (kind == 18 ? (i % 4 == 2) * 12 : kind == 19 ? (i % 8 > 5) * 12 : 0), 1, i % 4 ? 88 : 112, 0);      /* synthwave: never stops running */
    else if (kind == 24 || kind == 25) for (int i = 0; i < 32; i++) { const int q = i % 8, last = i > 27; if (kind == 24 ? q % 4 != 1 : (q == 0 || q == 3 || q == 6 || q == 7)) note(p, T_SYN1, i, last ? ap : r + (q > 5 ? 12 : 0), 1, q % 4 ? 90 : 114, q == 6); }      /* radiophonic: galloping, and swooping up the octave */
    else if (kind == 26) { int w = r; for (int i = 0; i < 32; i += 2) { note(p, T_SYN1, i, w, 2, i % 8 ? 92 : 110, 0); if (i == 28) w = ap; else if (i % 8 == 6) w = (int[]){ f, r + 12, f, r }[i / 8]; else w = scale_snap(w + (i / 8 % 2 ? -1 : 1), i / 8 % 2 ? -1 : 1); } }      /* a walking bass, step by step, as in a baroque piece */
    else if (kind < 24) { const int k = kind - 20, r0 = broot(0), n0 = c == 3 ? r : r0; for (int i = 0; i < 32; i++) if (i % 4 && !(k == 1 && i % 8 == 1) && !(k == 3 && i % 4 == 1)) note(p, T_SYN1, i, i > 29 ? ap : n0 + (k == 2 && i % 16 == 15 ? 12 : k == 3 && i % 8 == 7 ? 12 : 0), 1, i % 4 == 2 ? 112 : 98, 0); }      /* psytrance: the kick, then the bass on the three steps between. It stays on one note for three chords of the four */
}
static int tr(int i) { return now_.t[i] % nval[si_of(dr)][i]; }
static void drums(int p, int sec, int fill)                   /* rolled again each time a section comes round, so the beat keeps changing */
{
    static const char *const A[] = { "0:1", "0:1 8:5 16:9 24:13", "0:1 6:3 8:5 14:3 16:9 22:3 24:13" }, *const B[] = { "0:1 6:4 8:5 14:3 16:9 20:3 22:3 24:13", "0:1 4:3 6:3x2 8:1 10:6 14:7r 16:9 18:10 24:1 26:3 28:3", "0:1 6:3 8:5 14:3 16:9 22:3-5 24:13 30:15x2", "0:1 6:3 8:5 14:3 16:9 22:3 24:13" },
        *const F[] = { "0:1 8:5 16:9 20:3 22:3 24:13 28:15x3", "0:1 6:4 8:5 16:9 20:3 24:15 26:15x2 28:15x3 30:15x4", "0:1 4:3 6:3x2 8:1 16:9 18:10 24:1 26:3 28:3x4 30:3-12" };
    memset(PJ.pat[p].gl, 0, sizeof PJ.pat[p].gl);
    if (style == MM_ALL) for (int i = 0; i < 32; i++) { for (int t = 0; t < 7; t++) step_default(t, &PJ.pat[p].s[t][i]); step_default(T_NOISE, &PJ.pat[p].s[T_NOISE][i]); }
    const int thin = sec == S_GROOVE && !pass && !fill;      /* the beat comes in a piece at a time */
    if (dr == MM_JUNGLE) { chop(p, 0, thin ? "" : fill ? F[R(0, 2)] : sec >= S_FULL ? B[R(0, 3)] : A[R(0, sec == S_GROOVE ? 1 : 2)]); chop(p, 1, thin || sec >= S_FULL ? "0:1 16:9" : "");
        if (fill) PJ.pat[p].gl[(int[]){ L_FILTER, L_RETRIG, L_SHUFFLE }[R(0, 2)]][12] = 4; else if (sec >= S_FULL && R(0, 2) == 0) PJ.pat[p].gl[(int[]){ L_SHUFFLE, L_REVERSE, L_STRETCH }[R(0, 2)]][14] = 2; }
    if (dr == MM_RAVE) { row(p, 0, fill ? "X...X...X...X...X...X...X......." : "X...X...X...X...X...X...X...X..."); row(p, 5, thin ? "................................" : "..x...x...x...x...x...x...x...x."); row(p, 2, thin ? "................................" : fill ? "....x.......x.......x...x.x.xx22" : "....x.......x.......x.......x...");
        row(p, 4, sec >= S_TUNE ? "o.oxo.oxo.oxo.oxo.oxo.oxo.oxo.ox" : "................................"); chop(p, 1, sec >= S_FULL ? "0:1 16:9" : ""); if (fill) PJ.pat[p].gl[L_RETRIG][14] = 2; }
    static const char *const none = "................................";
    if (dr == MM_CHIP) {
        static const char *const K[5] = { "X.......X.......X.......X.......", "X...X...X...X...X...X...X...X...", "X.....x.X.......X.....x.X...x...", "X..x..x...x.....X..x..x...x.....", "X.x.....X.x.....X.x.....X.x..x.." }, *const H[3] = { "x.o.x.o.x.o.x.o.x.o.x.o.x.o.x.o.", "xooxxooxxooxxooxxooxxooxxooxxoox", "..x...x...x...x...x...x...x...x." };
        row(p, 0, K[tr(T_BREAK)]); row(p, 1, thin ? none : fill ? "....X.......X.......X...x.x.X2X4" : R(0, 2) ? "....X.......X.......X.......X..." : "....X.......X..o....X..o....X.o."); row(p, 4, H[tr(T_TOPS)]); row(p, 5, sec >= S_FULL ? "..............x...............x." : none);
        row(p, 6, fill ? (R(0, 1) ? "................x.x.x..........." : "........................x.x.....") : none); if (fill && sec >= S_FULL) PJ.pat[p].gl[L_RETRIG][14] = 2; }
    if (style >= MM_DETROIT && style != MM_RADIO) for (int i = 0; i < 32; i++) step_default(T_NOISE, &PJ.pat[p].s[T_NOISE][i]);
    if (dr == MM_DETROIT) {
        static const char *const H[3] = { "o.x.o.xoo.x.o.xoo.x.o.xoo.x.oxxo", "xoxoxoxoxoxoxoxoxoxoxoxoxoxoxoxo", "..xo..xo..xo..xo..xo..xo..xo..xo" }, *const P[4] = { "...o..x....x..o....o..x....x..o.", "..x..x..x..x..x...x..x..x..x..x.", "x..o..x..o..x..ox..o..x..o..x..o", ".......x..x............x..x..x.." };
        row(p, 0, fill && R(0, 1) ? "X...X...X...X...X...X...X......." : "X...X...X...X...X...X...X...X..."); row(p, 2, thin ? none : "....X.......X.......X.......X..."); row(p, 4, H[tr(T_TOPS)]); row(p, 5, sec >= S_TUNE ? "..x...x...x...x...x...x...x...x." : none);
        row(p, 3, thin ? none : P[tr(T_BREAK)]); row(p, 6, fill ? "..................x..x..x.x.x..." : none); }
    if (dr == MM_SYNTH) {
        static const char *const K[4] = { "X.......X.......X.......X.......", "X.......X.x.....X.......X.x.....", "X.....x.X.......X.....x.X.....x.", "X...X...X...X...X...X...X...X..." }, *const H[3] = { "x.o.x.o.x.o.x.o.x.o.x.o.x.o.x.o.", "xoxoxoxoxoxoxoxoxoxoxoxoxoxoxoxo", "..x...x...x...x...x...x...x...x." }, *const F[3] = { "....................X...X.X.XxXx", "..................x.x...x.x.x.x.", "................X.X.X.x.X.X.XxX." };
        row(p, 0, K[tr(T_BREAK)]); row(p, 1, thin ? none : fill ? "....X.......X.......X..........." : "....X.......X.......X.......X..."); row(p, 4, H[tr(T_TOPS)]); row(p, 5, sec >= S_FULL ? "......x.......x.......x.......x." : none); row(p, 6, fill ? F[R(0, 2)] : none);
        if (fill) for (int i = 0; i < 32; i++) { Step *q = &PJ.pat[p].s[6][i]; if (q->on) q->note = 67 - (i - 16) * 2 / 3; } }      /* the big run down the toms */
    if (dr == MM_ELECTRO) {
        static const char *const K[5] = { "X.....x...x.....X.....x...x.....", "X..x..x...x.....X..x..x.......x.", "X.....x.........X.....x..x......", "X..x......x..x..X..x......x.....", "X.x...x...x.....X.....x...x...x." }, *const H[3] = { "x.xxx.x2x.xxx.x.x.xxx.x2x.xxx.xx", "xoxoxoxoxoxoxoxoxoxoxoxoxoxoxoxo", "x.x.x.x.x.x.x.xxx.x.x.x.x.x.x.33" }, *const B[3] = { "..x..x....x..x....x..x....x..x..", "x.....x...x.....x.....x...x.x...", "............x.x.............x.xx" };
        row(p, 0, K[tr(T_BREAK)]); row(p, 1, thin ? none : fill ? "....X.......X.......X...X.X.X2X4" : "....X.......X.......X.......X..."); row(p, 2, sec >= S_FULL ? "....x.......x.......x.......x..." : none); row(p, 4, H[tr(T_TOPS)]); row(p, 5, "..............x...............x."); row(p, 3, sec >= S_TUNE ? B[now_.seed % 3] : none); row(p, 6, fill ? "................x..x..x........." : none);
        if (!thin) for (int i = 0; i < 1 + (sec >= S_FULL); i++) note(p, T_NOISE, (int[]){ 7, 15, 23, 27, 31 }[R(0, 4)], 60 + R(-5, 9), 1, 90, 0);                  /* zap */
        if (fill) PJ.pat[p].gl[R(0, 1) ? L_RETRIG : L_GATE][14] = 2; }
    if (dr == MM_PSY) {
        static const char *const H[3] = { "..x...x...x...x...x...x...x...x.", "..xo..xo..xo..xo..xo..xo..xo..xo", ".oxo.oxo.oxo.oxo.oxo.oxo.oxo.oxo" }, *const P[3] = { "...x..x...x..x.....x..x...x..x..", ".......x...x...........x...x..x.", "......x.......x.......x.....x.x." };
        row(p, 0, fill ? "X...X...X...X...X...X...X......." : "X...X...X...X...X...X...X...X..."); row(p, 5, thin ? none : "..x...x...x...x...x...x...x...x."); row(p, 4, H[tr(T_TOPS)]); row(p, 2, sec < S_TUNE ? none : fill ? "....x.......x.......x...x.x.xx22" : "....x.......x.......x.......x..."); row(p, 3, sec >= S_FULL ? P[tr(T_BREAK)] : none); row(p, 6, fill && R(0, 1) ? "........................x.x.xx.." : none);
        if (fill) { note(p, T_NOISE, 16, 60, 15, 90, 0); if (sec >= S_FULL) PJ.pat[p].gl[L_RETRIG][14] = 2; } }                                        /* a rush of noise into the next round */
    if (dr == MM_RADIO) {
        static const char *const K[4] = { "X.......x.......X.......x.......", "X.....x...x.....X.....x...x.....", "X.........x.....X.....x.........", "X...x...X...x...X...x...X...x..." }, *const W[3] = { "..o..x.o..o..x....o..x.o..x.o.x.", "x..o..x..o..x...x..o..x..o..x.o.", "....x.o.....x..o....x.o...x.x..o" }, *const M[4] = { "...x..x.......x....x......x..x..", "......x..x..........x..x......x.", "x.....x.....x.....x.....x.....x.", "...x...x...x...x...x...x...x...x" };
        row(p, 0, sec >= S_FULL && tr(T_BREAK) != 3 ? "X...x...X...x...X...x...X...x..." : K[tr(T_BREAK)]); row(p, 3, W[tr(T_TOPS)]); row(p, 4, thin ? none : "o.x.o.x.o.x.o.x.o.x.o.x.o.x.o.x."); row(p, 1, sec >= S_FULL ? "....x.......x.......x.......x..." : none); row(p, 5, sec == S_TUNE || thin ? none : "..............x............x....");
        row(p, 6, sec == S_TUNE ? none : M[(tr(T_BREAK) + pass) % 4]); int c = p >= FILLPAT ? 3 : p % 4, k = R(0, 3); for (int i = 0; i < 32; i++) { Step *q = &PJ.pat[p].s[6][i], *t = &PJ.pat[p].s[5][i]; if (q->on) { int n = voic[c][k++ % 4]; while (n > 71) n -= 12; q->note = n; } if (t->on) { int n = voic[c][k % 4]; while (n > 66) n -= 12; t->note = n; } }      /* the metal plays the chord's notes */
        row(p, 2, fill || c == 1 ? "...........................X...." : none); if (style == MM_ALL) note(p, T_NOISE, 0, 60, 31, 90, 0); }
    if (dr == MM_GLITCH) {
        static const char *const K[5] = { "X.....x...x.....X..x......x.....", "X..x......x.....X.....x..x......", "X.......x.x....xX.x.......x.....", "X..x..x.........X..x......x..x..", "X.........x..x..X.....x...x....." }, *const S[4] = { "....X.......X.......X.......X...", "....X..o....X.......X..o.o..X...", "....X.......X..o....X.......X.oo", "....X....o..X.......X....o..X..2" };
        row(p, 0, K[tr(T_BREAK)]); row(p, 2, thin ? none : fill ? "....X.......X.......X...x..xX3X4" : S[R(0, 3)]); row(p, 4, thin ? "x...x...x...x...x...x...x...x..." : "x.oxx.xox.oxx.x2x.oxx.xox.3xx.xo"); chop(p, 1, thin ? "" : sec >= S_FULL ? (R(0, 1) ? "0:1 16:9" : "0:1 6:4 8:5 14:3 16:9 22:3 24:13 30:15x2") : "0:1 8:5 16:9 24:13");
        row(p, 3, none); row(p, 6, none); for (int i = 0; i < 2 + 2 * (sec >= S_FULL); i++) { const int at = R(1, 15) * 2 + 1, t = R(0, 1) ? 3 : 6; if (at < 32) { note(p, t, at, 60 + (int[]){ 0, 3, 7, 12, -5 }[R(0, 4)], 1, 70, 0); PJ.pat[p].s[t][at].ratch = R(1, 4); } }
        /* The glitches. Each two bars get new ones, more of them as it heats up; the first beat stays whole, so you never lose your place. Blocks repeat in both bars. */
        const int many = thin ? 0 : sec == S_GROOVE ? 1 : sec == S_TUNE ? 2 : 3; static const signed char where[6] = { 14, 6, 10, 12, 7, 4 }; int used = 0;
        for (int i = 0; i < many + fill; i++) { const int at = where[fill && !i ? 3 : R(0, 5)], len = fill && !i ? 4 : at == 14 || at == 7 ? 2 : R(1, 2), l = (int[]){ L_RETRIG, L_RETRIG, L_SHUFFLE, L_STRETCH, L_GATE, L_CRUSH, L_REVERSE, L_TAPE }[R(0, 7)]; const int m = ((1 << len) - 1) << at; if (used & m) continue; used |= m; PJ.pat[p].gl[l][at] = len; }
        wobble_roll(sec); }
}
static float deep(void) { return now_l >= NLV - 1 ? 0 : now_l > 20 ? 1 : now_l / 20.f; }      /* how far into the game: level 100 is the menus */
static int bpm0; static float bpm_now; static int has_lead(int s) { return style == MM_AMBIENT || (s != S_GROOVE && !(piano_on && (s == S_AIR || s == S_FULL2))); }
static int has_lead_now(int s) { return has_lead(s); }
static int hit_due;                                              /* the orchestra hit still to come, when the tune first opens up */
/* How each style is set up: tempo, echo and room, its drums, its bass and its chords */
static void sounds(int si, int *oct_, int *hb_, int *bk_)
{
    const signed char *T = now_.t; int16_t *g = PJ.g; int oct = *oct_, hb = *hb_, bk = *bk_;
    if (si == 0) { g[G_BPM] = (int[]){ 164, 166, 168, 170, 158, 174, 154, 161 }[T[T_TEMPO]]; g[G_AMOOD] = 0; g[G_DTIME] = 7; g[G_RSIZE] = 88; use_kit(kit909); use_break(0, T[T_BREAK], 96); use_break(1, T[T_TOPS], 84); PJ.p[1][P_VCF] = 3; PJ.p[1][P_CUTOFF] = 66;
        preset_apply(T_SYN1, 1); PJ.p[T_SYN1][P_LEVEL] = 104; 
        mz_level = .5f; chords(T[T_CHORDS], 62, T[T_JAZZ] > 0); oct = T[T_LEAD] == 1 ? 0 : key > 6; }
    else if (si == 1) { g[G_BPM] = (int[]){ 136, 138, 140, 142, 128, 132, 146, 124 }[T[T_TEMPO]]; g[G_AMOOD] = 2; g[G_DTIME] = 7; g[G_RSIZE] = 70; g[G_DUCK] = 50; use_kit(kit909); use_break(1, T[T_TOPS], 70); PJ.p[1][P_VCF] = 3; PJ.p[1][P_CUTOFF] = 70;
        preset_apply(T_SYN1, T[T_BASS] ? 17 : 0); { static const float lo[4] = { .02f, .22f, .08f, .60f }, hi[4] = { .26f, .52f, .85f, 1 }; const int k = T[T_SQUELCH]; sq_lo = lo[k]; sq_hi = hi[k]; sq_rise = k == 2; PJ.p[T_SYN1][P_DIST] = k == 3; squelch = sq_lo; squelch_set(squelch); }      /* round, rubbery, opening up, or the full squelch */
        mz_level = .5f; chords(T[T_CHORDS], 64, T[T_JAZZ] > 0);
        for (int i = 0; i < 16; i++) { aco[i] = i % 4 == 0 || R(0, 99) < 68; acd[i] = i == 0 ? 0 : (int[]){ 0, 0, 0, 0, 12, 12, 3, 7, 10, -2 }[R(0, 9)]; aca[i] = i % 4 == 2 || R(0, 99) < 22; acs[i] = R(0, 99) < 26; }
        PJ.p[0][P_LEVEL] = 100; PJ.p[2][P_LEVEL] = 84; PJ.p[2][P_REVERB] = 30; PJ.p[4][P_LEVEL] = 70; PJ.p[5][P_LEVEL] = 80; bk = 2; }
    else if (si == 3) { g[G_BPM] = (int[]){ 140, 150, 132, 158, 126, 145, 136, 164 }[T[T_TEMPO]]; g[G_AMOOD] = 0; g[G_DTIME] = 7; g[G_RSIZE] = 30; g[G_DRIVE] = 4; g[G_COMP] = 24; use_kit(kitCH); for (int t = 0; t < NDRUM; t++) PJ.p[t][P_REVERB] = 6;
        int16_t *b = PJ.p[T_SYN1]; preset_apply(T_SYN1, 10); b[P_SIDWAVE] = 0; b[P_PWM] = 0; b[P_VCF] = 0; b[P_SUSTAIN] = 110; b[P_RELEASE] = 8; b[P_LEVEL] = 104;      /* the console's bass: a plain triangle */
        PJ.p[0][P_LEVEL] = 104; PJ.p[1][P_LEVEL] = 92; PJ.p[4][P_LEVEL] = 62; PJ.p[5][P_LEVEL] = 66; PJ.p[6][P_LEVEL] = 92; mz_level = 0; chords(T[T_CHORDS], 62, T[T_JAZZ] > 0); oct = key < 5; bk = 4 + T[T_BASS]; }
    else if (si == 4) { g[G_BPM] = (int[]){ 104, 108, 100, 112, 96, 106, 110, 92 }[T[T_TEMPO]]; g[G_AMOOD] = 0; g[G_DTIME] = 7; g[G_RSIZE] = 62; g[G_DUCK] = 42; g[G_DRIVE] = 22; g[G_COMP] = 46; g[G_GLTO] = 2; use_kit(kit909); kn.blip = 1; if (!dry) eng_set_sample(6, dup(&kitCH[3])); use_break(1, T[T_TOPS], 74); PJ.p[1][P_VCF] = 3; PJ.p[1][P_CUTOFF] = 62;
        int16_t *b = PJ.p[T_SYN1]; preset_apply(T_SYN1, 2); const int k = T[T_SQUELCH]; b[P_OSC1] = k == 1; b[P_OSC2] = k == 2; b[P_INTERVAL] = k == 2 ? 12 : 0; b[P_DETUNE] = k ? 24 : 48; b[P_SUB] = 64; b[P_VCF] = 2; b[P_RESO] = (int[]){ 44, 62, 78 }[k]; b[P_FENV] = 0; b[P_DRIVE] = 48; b[P_GLIDE] = 38; b[P_SUSTAIN] = 118; b[P_LEVEL] = 96; wob_lo = 38; wob_hi = (int[]){ 84, 80, 76 }[k];
        PJ.lp[L_RETRIG][0] = (int[]){ 3, 3, 1, 5 }[now_.seed % 4]; PJ.lp[L_RETRIG][2] = (int[]){ 0, 0, 3, -2 }[now_.seed / 4 % 4]; PJ.lp[L_SHUFFLE][0] = 1; PJ.lp[L_REVERSE][0] = 1; PJ.lp[L_GATE][0] = 3; PJ.lp[L_CRUSH][3] = 90; PJ.lp[L_TAPE][2] = 2;
        PJ.p[0][P_LEVEL] = 106; PJ.p[2][P_LEVEL] = 96; PJ.p[2][P_REVERB] = 26; PJ.p[3][P_LEVEL] = 58; PJ.p[3][P_PAN] = -30; PJ.p[4][P_LEVEL] = 64; PJ.p[6][P_LEVEL] = 58; PJ.p[6][P_PAN] = 30; PJ.p[6][P_DELAY] = 40; mz_level = .42f; chords(T[T_CHORDS], 62, T[T_JAZZ] > 0); bk = 7 + T[T_BASS]; }
    else if (si == 5) { g[G_BPM] = (int[]){ 128, 130, 126, 132, 124, 134, 129, 136 }[T[T_TEMPO]]; g[G_AMOOD] = 2; g[G_DTIME] = 7; g[G_RSIZE] = 92; g[G_DUCK] = 40; use_kit(kit909);
        int16_t *b = PJ.p[T_SYN1]; preset_apply(T_SYN1, 1); b[P_OSC1] = 0; b[P_SUB] = 70; b[P_DECAY] = 56; b[P_SUSTAIN] = 50; b[P_CUTOFF] = 50; b[P_RESO] = 28; b[P_FENV] = 22; b[P_FDECAY] = 46; b[P_DRIVE] = 18; b[P_LEVEL] = 122;
        PJ.p[0][P_LEVEL] = 100; PJ.p[2][P_LEVEL] = 76; PJ.p[2][P_REVERB] = 40; PJ.p[3][P_LEVEL] = 56; PJ.p[3][P_DELAY] = 34; PJ.p[3][P_PAN] = -24; PJ.p[4][P_LEVEL] = 60; PJ.p[5][P_LEVEL] = 70; PJ.p[6][P_REVERB] = 40; PJ.p[6][P_LEVEL] = 76; mz_level = .7f; chords(T[T_CHORDS], 64, 1); bk = 11 + T[T_BASS]; }
    else if (si == 6) { g[G_BPM] = (int[]){ 108, 112, 104, 116, 100, 110, 120, 96 }[T[T_TEMPO]]; g[G_AMOOD] = 2; g[G_DTIME] = 7; g[G_RSIZE] = 96; g[G_DUCK] = 34; use_kit(kitGATE);
        int16_t *b = PJ.p[T_SYN1]; preset_apply(T_SYN1, 2); b[P_INTERVAL] = 0; b[P_DETUNE] = 40; b[P_SUB] = 50; b[P_DECAY] = 60; b[P_SUSTAIN] = 60; b[P_CUTOFF] = 58; b[P_RESO] = 24; b[P_FENV] = 22; b[P_DRIVE] = 16; b[P_LEVEL] = 110;
        PJ.p[0][P_LEVEL] = 100; PJ.p[1][P_LEVEL] = 92; PJ.p[1][P_REVERB] = 40; PJ.p[4][P_LEVEL] = 52; PJ.p[5][P_LEVEL] = 54; PJ.p[6][P_LEVEL] = 92; PJ.p[6][P_REVERB] = 36; mz_level = .8f; chords(T[T_CHORDS], 62, T[T_JAZZ] > 0); bk = 17 + T[T_BASS]; }
    else if (si == 7) { g[G_BPM] = (int[]){ 124, 128, 120, 132, 118, 126, 130, 136 }[T[T_TEMPO]]; g[G_AMOOD] = 1; g[G_DTIME] = 7; g[G_RSIZE] = 60; g[G_DUCK] = 24; g[G_DRIVE] = 16; use_kit(kit808); preset_apply(T_NOISE, 5); PJ.p[T_NOISE][P_LEVEL] = 56;
        int16_t *b = PJ.p[T_SYN1]; preset_apply(T_SYN1, T[T_SQUELCH] ? 2 : 10); b[P_DECAY] = 54; b[P_SUSTAIN] = 40; b[P_LEVEL] = 116; if (T[T_SQUELCH]) b[P_INTERVAL] = 0, b[P_RESO] = 50; 
        PJ.p[0][P_LEVEL] = 104; PJ.p[1][P_LEVEL] = 90; PJ.p[1][P_REVERB] = 24; PJ.p[2][P_LEVEL] = 66; PJ.p[2][P_REVERB] = 36; PJ.p[3][P_LEVEL] = 46; PJ.p[3][P_PAN] = 26; PJ.p[4][P_LEVEL] = 58; PJ.p[5][P_LEVEL] = 60; PJ.p[6][P_LEVEL] = 80; mz_level = .5f; chords(T[T_CHORDS], 62, T[T_JAZZ] > 0); bk = 14 + T[T_BASS]; }
    else if (si == 8) { g[G_BPM] = (int[]){ 142, 144, 140, 145, 138, 143, 146, 148 }[T[T_TEMPO]] + deep() * 4; g[G_AMOOD] = 1; g[G_DTIME] = 7; g[G_RSIZE] = 80; g[G_DUCK] = 30; use_kit(kitPSY); preset_apply(T_NOISE, 2); PJ.p[T_NOISE][P_LEVEL] = 44;
        int16_t *b = PJ.p[T_SYN1]; preset_apply(T_SYN1, 1); b[P_OSC1] = 0; b[P_MIX] = 0; b[P_DETUNE] = 0; b[P_SUB] = 40; b[P_DECAY] = 44; b[P_SUSTAIN] = 0; b[P_RELEASE] = 8; b[P_CUTOFF] = 46; b[P_RESO] = 30; b[P_FENV] = 30; b[P_FDECAY] = 36; b[P_DRIVE] = 22; b[P_LEVEL] = 114;
        PJ.p[0][P_LEVEL] = 104; PJ.p[2][P_LEVEL] = 68; PJ.p[2][P_REVERB] = 30; PJ.p[3][P_LEVEL] = 50; PJ.p[3][P_DELAY] = 44; PJ.p[4][P_LEVEL] = 54; PJ.p[5][P_LEVEL] = 66; PJ.p[6][P_LEVEL] = 76; mz_level = .5f; chords(T[T_CHORDS], 62, 0); oct = key < 5; bk = 20 + T[T_BASS]; }
    else if (si == 9) { g[G_BPM] = (int[]){ 112, 116, 108, 120, 104, 124, 118, 100 }[T[T_TEMPO]]; g[G_AMOOD] = 0; g[G_DTIME] = 7; g[G_DFB] = 68; g[G_DWOB] = 34; g[G_RSIZE] = 108; g[G_SHIMMER] = 20; g[G_DUCK] = 0; g[G_DRIVE] = 10; use_kit(kitTAPE); preset_apply(T_NOISE, 4); PJ.p[T_NOISE][P_LEVEL] = 46;
        int16_t *b = PJ.p[T_SYN1]; preset_apply(T_SYN1, 2); b[P_INTERVAL] = 0; b[P_OSC2] = 1; b[P_DETUNE] = 16; b[P_SUB] = 50; b[P_DECAY] = 58; b[P_SUSTAIN] = 55; b[P_CUTOFF] = 48; b[P_RESO] = 40; b[P_FENV] = 34; b[P_FDECAY] = 46; b[P_DRIVE] = 14; b[P_GLIDE] = 44; b[P_LEVEL] = 104;
        PJ.p[0][P_LEVEL] = 98; PJ.p[1][P_LEVEL] = 66; PJ.p[1][P_DELAY] = 34; PJ.p[2][P_LEVEL] = 78; PJ.p[2][P_REVERB] = 50; PJ.p[3][P_LEVEL] = 74; PJ.p[3][P_DELAY] = 44; PJ.p[3][P_PAN] = -30; PJ.p[4][P_LEVEL] = 60; PJ.p[5][P_LEVEL] = 62; PJ.p[5][P_DELAY] = 56; PJ.p[5][P_PAN] = 34; PJ.p[6][P_LEVEL] = 62; PJ.p[6][P_DELAY] = 46; PJ.p[6][P_REVERB] = 44; PJ.p[6][P_PAN] = 22;
        mz_level = .8f; chords(T[T_CHORDS], 62, T[T_JAZZ] > 0); bk = 24 + T[T_BASS]; fig = now_.seed / 17 % 3; gliss = now_.seed / 29 % 2; }
    else { g[G_BPM] = (int[]){ 88, 90, 92, 94, 96, 80, 74, 102 }[T[T_TEMPO]]; g[G_AMOOD] = 0; g[G_DTIME] = 9; g[G_RSIZE] = 112; g[G_SHIMMER] = 35; use_kit(kitCR); preset_apply(T_SYN1, 1); PJ.p[T_SYN1][P_ATTACK] = 50; PJ.p[T_SYN1][P_RELEASE] = 70; PJ.p[T_SYN1][P_LEVEL] = 100; 
        mz_level = .75f; chords(T[T_CHORDS], 62, T[T_JAZZ] > 0); hb = 2; bk = 3; }
    *oct_ = oct; *hb_ = hb; *bk_ = bk;
}
static void reese(void) { int16_t *b = PJ.p[T_SYN1]; b[P_OSC1] = b[P_OSC2] = 0; b[P_INTERVAL] = 0; b[P_MIX] = 64; b[P_DETUNE] = 66; b[P_SUB] = 58; b[P_VCF] = 2; b[P_CUTOFF] = 56; b[P_RESO] = 22; b[P_FENV] = 0; b[P_LWAVE] = 1; b[P_LRATE] = 7; b[P_LDEPTH] = 26; b[P_LDEST] = 1; b[P_DRIVE] = 34; b[P_GLIDE] = 40; b[P_SUSTAIN] = 112; b[P_LEVEL] = 96; }      /* the Reese: two saws a fifth of a semitone apart, beating against each other, under a slowly moving filter */
/* The colour of a style: which instrument plays the chords, and the lead's two sounds */
static void colour(int si)
{
    const signed char *T = now_.t;
    static const char *const pf[] = { "C..C..C..C..C.C.", "C..l.C..C..l.C.C", "C.lC..C.l.C..lC.", "..C...C...C...C.", "C..C..l.C..C..C." }, *const ps[] = { "C.....C...C.....", "C..C......C.....", "C.....l.C.....C.", "C...C.....C..C..", "......C.C......." };
    static const signed char kinds[NST][5] = { { 0, 1 + OS_PIANO, -1, 1 + OS_ORGAN, 1 + OS_STAB }, { 0, 1 + OS_PIANO, -1, 1 + OS_ORGAN, 1 + OS_STAB }, { 0, -1, -2 }, { 0 }, { 0, 1 + OS_PIANO, -1, 1 + OS_ORGAN, 1 + OS_STAB }, { 1 + OS_STAB, -1, 1 + OS_ORGAN, 0, 1 + OS_PIANO }, { -1 }, { 0, -1, 1 + OS_STAB, 1 + OS_ORGAN }, { -1, 0, 1 + OS_STAB }, { 0, 0, -2 } }; const int kk = kinds[si][T[T_KEYS] % nval[si][T_KEYS]]; chip_way = si == 3 ? T[T_KEYS] % 4 : 0; piano_on = kk > 0 ? kk : 0; arp_on = kk == -1; choir_on = kk == -2; hoover_on = T[T_WHO] % nval[si][T_WHO]; arp_way = now_.seed / 11 % 6; arp_oct = 2 + now_.seed / 67 % 2; arp_every = si == 2 ? 2 : 1; if (arp_on) mz_level *= .8f; if (choir_on) mz_level *= .6f; os_wow = 1;
    riff = (si == 0 || si == 4 ? ps : pf)[now_.seed / 7 % 5]; if (piano_on) mz_level *= .55f; 
    lead_a = LSET[si][T[T_LEAD]]; lead_b = LSET[si][(T[T_LEAD] + 1 + now_.seed / 13 % 7) % 8]; lead_gain = hoover_on ? 0 : 1; roll = T[T_ROLL];       /* a second sound for the second tune */
}
typedef struct { int16_t p[NTRK][P_COUNT], lp[NLANE][NLP]; const Sample *kit; signed char b[2]; int blip, bk, low, rise; float sq, lo, hi, wl, wh, pads; } Snap;
static Snap snap[10]; static int order[10], at_[3], turn, due;      /* the ten styles in this tune's order; where drums, bass and colour are in it; whose turn it is to change; what must still be loaded: 1 drums, 2 bass */
static void take_drums(void)
{
    const Snap *q = &snap[si_of(dr)]; memcpy(PJ.p, q->p, sizeof q->p[0] * NDRUM); memcpy(PJ.p[T_NOISE], q->p[T_NOISE], sizeof q->p[0]); memcpy(PJ.lp, q->lp, sizeof q->lp);
    use_kit(q->kit); for (int t = 0; t < 2; t++) if (q->b[t] >= 0) eng_set_sample(t, dup(&brk[q->b[t]])); if (q->blip) eng_set_sample(6, dup(&kitCH[3]));
    static const float even[10] = { 1.22f, .72f, 1, 1, .80f, .74f, 1.06f, .92f, .98f, 1.18f }; for (int t = 0; t < 7; t++) { const float l = PJ.p[t][P_LEVEL] * even[si_of(dr)]; PJ.p[t][P_LEVEL] = l > 127 ? 127 : l; }      /* so that a change of drums isn't a jump in loudness */
}
static void take_bass(void) { const Snap *q = &snap[si_of(bs)]; memcpy(PJ.p[T_SYN1], q->p[T_SYN1], sizeof q->p[0]); squelch = q->sq; sq_lo = q->lo; sq_hi = q->hi; sq_rise = q->rise; wob_lo = q->wl; wob_hi = q->wh; }
static int bass_kind(int si, int s, int bk, int low) { return si == 2 ? 3 : si == 9 && s >= S_TUNE ? (s == S_FULL && bk < 26 ? bk : 26) : bk == 0 ? (s >= S_FULL) ^ (low & 1) : bk; }
/* One part moves on to the next style in the order; the other two hold the tune together. The notes change at once, the sounds at the end of the bar. */
static void all_change(void)
{
    const int w = turn++ % 3; do at_[w] = (at_[w] + 1) % 10; while (w == 0 && order[at_[w]] == 2);      /* never ambient drums: there are none */
    if (w == 0) dr = MM_OF[order[at_[0]]], due |= 1; else if (w == 1) bs = MM_OF[order[at_[1]]], due |= 2; else { mx = MM_OF[order[at_[2]]]; mz_level = snap[si_of(mx)].pads; colour(si_of(mx)); }
}
static void build(int st, int seed)
{
    static const char *const rA[] = { "x..x..x...x.....", "x.....x...x.x...", "x...x..x....x...", "x..x....x..x....", "x...x...x.x....." }, *const rB[] = { "x..x..x..x..x.x.", "x..x..x.x..x..x.", "..x..x..x..x..x.", "x.x..x..x.x..x.." }, *const rD[] = { "x.x.x..x..x.x...", "x...x.x.x..x..x.", "x..x..x.x.x.x...", "x.xx..x.x..x..x.", "x.....x.x.x...x." }, *const rE[] = { "x..x......x.x...", "x..x..x...x.....", "x.....x..x......", "..x..x....x..x..", "x.x....x..x....." }, *const rF[] = { "x.....x...x.....", "..x...x..x......", "x..x......x..x..", "x.........x.x...", "...x..x.....x..." }, *const rG[] = { "x.....x.x...x...", "x...x.....x.x...", "x.....x.....x.x.", "x..x..x.....x...", "x.......x.x.x..." }, *const rH[] = { "x..x..x.x.......", "x.x...x..x..x...", "x.....x.xx..x...", "..x.x...x..x..x.", "x..x.x..x...x..." }, *const rI[] = { "x.xx.xx.x.xx.x..", "..xx..x...xx..x.", "x..x..x..x..x.x.", "x.x.xx..x.x.xx..", "..x..x..x..x.xx." }, *const rJ[] = { "x...x.x.x...x...", "x.x.x...x.x.x...", "x.....x.x.x.x...", "x...x...x.x.x.x.", "x.xxx...x...x.x." }, *const rC[] = { "x.......x...x...........x.......", "x...x.......x...........x.......", "x.......x.......x...x..........." };
    const int si = st == MM_JUNGLE ? 0 : st == MM_RAVE ? 1 : st == MM_CHIP ? 3 : st == MM_GLITCH ? 4 : st == MM_DETROIT ? 5 : st == MM_SYNTH ? 6 : st == MM_ELECTRO ? 7 : st == MM_PSY ? 8 : st == MM_RADIO ? 9 : st == MM_ALL ? 10 : 2; now_i = si; now_l = seed < 0 ? 0 : seed >= NLV ? NLV - 1 : seed; now_ = recipe(si, now_l); mus_mark = slot >= 0; const signed char *T = now_.t; srand(now_.seed);
    squelch = -1; style = st; eng_stop(); project_new(); int16_t *g = PJ.g; mz_pads = 1; g[G_SCALE] = 1; g[G_DUCK] = 0; g[G_GLON] = 1; g[G_GLTO] = 0; g[G_VOLUME] = 92; g[G_COMP] = 34; g[G_DRIVE] = 12;
    static const int keys[7] = { 9, 4, 2, 7, 0, 5, 11 }; key = g[G_ROOT] = keys[T[T_KEY]]; int hb = 1, oct = 0, bk = 0; const char *const *rh = (const char *const *[]){ rA, rB, rC, rD, rE, rF, rG, rH, rI, rJ, (const char *const *[]){ rA, rB, rE, rF, rG, rH, rI }[now_.seed / 31 % 7] }[si]; const int nr = si == 10 ? 4 : nval[si][T_RHYTHM], r1 = T[T_RHYTHM] % nr, r2 = (r1 + R(1, nr - 1)) % nr;
    if (si == 10) {
        const Recipe was = now_; const int16_t vol[G_COUNT] = { 0 }; int16_t g0[G_COUNT]; (void)vol; memcpy(g0, g, sizeof g0); dry = 1;      /* let each style set itself up in turn, and keep what it chose */
        for (int k = 0; k < 10; k++) { for (int t = 0; t < NTRK; t++) track_defaults(t); for (int l = 0; l < NLANE; l++) for (int q = 0; q < NLP; q++) PJ.lp[l][q] = LI[l][q].def; for (int q = 0; q < NTRAIT; q++) now_.t[q] %= nval[k][q]; squelch = -1; sounds(k, &oct, &hb, &bk); if (k == 0 && was.t[T_LOW]) reese(); PJ.p[7][P_LEVEL] = 62; PJ.p[7][P_REVERB] = k == 3 ? 10 : 60;
            Snap *q = &snap[k]; memcpy(q->p, PJ.p, sizeof q->p); memcpy(q->lp, PJ.lp, sizeof q->lp); q->kit = kn.kit; q->b[0] = kn.b[0]; q->b[1] = kn.b[1]; q->blip = kn.blip; q->bk = bk; q->low = now_.t[T_BASS]; q->sq = squelch; q->lo = sq_lo; q->hi = sq_hi; q->rise = sq_rise; q->wl = wob_lo; q->wh = wob_hi; q->pads = mz_level; now_ = was; }
        dry = 0; memcpy(g, g0, sizeof g0); g[G_BPM] = (int[]){ 128, 132, 124, 136, 130, 126, 134, 138 }[T[T_TEMPO]]; g[G_AMOOD] = 0; g[G_DTIME] = 7; g[G_RSIZE] = 84; g[G_DUCK] = 34; g[G_DRIVE] = 14; g[G_COMP] = 38; hb = 1; oct = key < 5; chords(T[T_CHORDS], 62, T[T_JAZZ] > 0);
        for (int k = 0; k < 10; k++) order[k] = k; for (int k = 9; k > 0; k--) { const int q = R(0, k), x = order[k]; order[k] = order[q]; order[q] = x; } at_[0] = 0; at_[1] = 3; at_[2] = 6; turn = 0; if (order[0] == 2) at_[0] = 1; dr = MM_OF[order[at_[0]]]; bs = MM_OF[order[at_[1]]]; mx = MM_OF[order[at_[2]]]; take_drums(); take_bass(); }
    else { dr = bs = mx = st; sounds(si, &oct, &hb, &bk); if (T[T_LOW]) reese(); }
    if (si == 10) { mz_level = snap[si_of(mx)].pads; colour(si_of(mx)); } else colour(si); os_stop(); lead_set(lead_a); reese_on = si < 10 && T[T_LOW];
    hk[0] = hook(rh[r1], T[T_MOVE], 600); hk[1] = hook(rh[r2], T[T_MOVE], 600); hk_bars = hb; hk_oct = oct; feel = T[T_FEEL]; jazz = T[T_JAZZ]; pass = 0; bpm0 = g[G_BPM]; bpm_now = si == 2 ? bpm0 : bpm0 - 3; g[G_BPM] = bpm_now;
    { static const signed char sw[NST][3] = { { 0, 9, 17 }, { 0, 8, 15 }, { 0, 18, 30 }, { 0, 14 }, { 26, 32, 38 }, { 8, 14, 22 }, { 0, 0 }, { 0, 10 }, { 0 }, { 0, 10 }, { 0, 8, 14 } }; g[G_SWING] = sw[si][jazz]; }
    static const char *const nn[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, *const sn[NST] = { "Jungle", "Rave", "Ambient", "8-bit", "Glitch", "Detroit", "Synth", "Electro", "Psy", "Radio", "Mix" }; { int n = snprintf(mus_name, sizeof mus_name, "%s %sm %d", sn[si], nn[key], bpm0); const char *const w[5] = { hoover_on ? "hoover" : 0, reese_on ? "reese" : 0, piano_on ? (const char *[]){ "piano", 0, "organ", "stab" }[piano_on - 1] : 0, arp_on ? "arp" : choir_on ? "choir" : 0, hoover_on ? 0 : LD[lead_a].name }; const char *sep = ": "; int k = si == 10 ? 2 : 0; for (int i = 0; i < 5 && k < 2; i++) if (w[i]) { n += snprintf(mus_name + n, sizeof mus_name - n, "%s%s", sep, w[i]); sep = ", "; k++; } }
    due = 0; hit_due = 1;
    if (si < 10) { PJ.p[7][P_LEVEL] = 62; PJ.p[7][P_REVERB] = si == 3 ? 10 : 60; }
    for (int p = 0; p < NPAT; p++) PJ.pat[p].len = 2;
    for (int s = 0; s < NSEC; s++) for (int k = 0; k < 4; k++) for (int f = 0; f < 2; f++) { if (f && (k != 3 || s == S_AIR)) continue; const int p = f ? FILLPAT + s : s * 4 + k;
        const int amb = st == MM_AMBIENT; if (s > S_AIR || amb) bass(p, k, si == 10 ? bass_kind(si_of(bs), s, snap[si_of(bs)].bk, snap[si_of(bs)].low) : bass_kind(si, s, bk, T[T_BASS]));
        if (has_lead(s) && (amb || s != S_AIR || k)) lead(p, k, s, k % 2 || f);
        if (si == 9) note(p, T_NOISE, 0, 60, 31, 90, 0); if (!amb && s > S_AIR) { drums(p, s, f); if (k == 0 && s > S_GROOVE) note(p, 7, 0, 60, 1, 96, 0); } }
    EV.pat = 0; EV.queued = -1; eng_play(0);
}
/* ---------------------------------------------------------------- 4. playing it, on a thread of its own */
#define OS_LEVEL .27f                                         /* how loud the piano and the arpeggio are */
#define RING 8192                                             /* about a fifth of a second; we keep it a third full */
static float ring[RING][2]; static SDL_atomic_t rd, wr, aMode, aScene, aLevel, aHeat, aZap, aDeath, aSx, aSy, aQuit, aLast; static SDL_Thread *th; volatile int mus_gaps; volatile float mus_beat, mus_cost;
static int fill(void) { return SDL_AtomicGet(&wr) - SDL_AtomicGet(&rd); }

static void next(int sec, float heat)                         /* choose the two bars after these */
{
    static int run; const int k = (EV.pat >= FILLPAT ? 3 : EV.pat % 4), now = EV.pat >= FILLPAT ? EV.pat - FILLPAT : EV.pat / 4, amb = style == MM_AMBIENT; int s = now, k2 = (k + 1) % 4;
    /* A tune builds, four bars at a time (six to eight seconds): chords, and a hint of the hook; a light beat; the bass; the tune, for twelve bars; and only then everything. Hard fighting brings that last step forward. */
    if (k2 == 0) { pass++; run++; } static const signed char most[6] = { S_AIR, S_GROOVE, S_GROOVE, S_TUNE, S_TUNE, S_TUNE }; const int half = pass * 2 + (k2 >= 2); if (!amb && half < 6 && !(half > 3 && heat > .85f) && sec > most[half]) sec = most[half];
    if (k2 == 0) { if (sec == S_FULL && now >= S_FULL) sec = run % 2 ? S_FULL2 : S_FULL; s = sec; }                /* sections change where the chords come round */
    else if (k2 == 2 && sec > now) s = sec;                    /* but it may get busier half way */
    if (style == MM_ALL && pass > 1 && (k2 == 0 || (k2 == 2 && s >= S_FULL))) all_change();      /* a new style every eight bars, or every four when it is hot */
    const int fillnow = k2 == 3 && s > S_AIR && !amb; const int p = fillnow ? FILLPAT + s : s * 4 + k2;
    if (!amb && s > S_AIR) drums(p, s, fillnow);
    if (style == MM_ALL && s > S_AIR) { const Snap *q = &snap[si_of(bs)]; for (int i = 0; i < 32; i++) step_default(T_SYN1, &PJ.pat[p].s[T_SYN1][i]); bass(p, k2, bass_kind(si_of(bs), s, q->bk, q->low)); if (due & 1) note(p, 7, 0, 60, 1, 96, 0); }
    if (style == MM_ALL) for (int i = 0; i < 32; i++) step_default(T_SYN2, &PJ.pat[p].s[T_SYN2][i]);
    if (has_lead(s)) lead(p, k2, s, k2 % 2);
    EV.queued = p;
}
static int player(void *u)
{
    (void)u; SDL_SetThreadPriority(SDL_THREAD_PRIORITY_HIGH); mz_extra = os_render; int curst = -1, curlv = -1, lastpos = -1, lastpat = -1, zhold = 0, dead = 0, quick = 0, was = SC_MENU, siren_wait = 20; float fade = 0, b[128]; const double hz = SDL_GetPerformanceFrequency(); double cost = 0; int costn = 0;
    while (!SDL_AtomicGet(&aQuit)) {
        const int mode = SDL_AtomicGet(&aMode); if (mode == MM_ORIGINAL) { if (EV.playing) eng_stop(); curst = -1; SDL_Delay(20); continue; }
        if (fill() > RING / 3) { SDL_Delay(4); continue; }
        const Uint64 t0 = SDL_GetPerformanceCounter(); const int scene = SDL_AtomicGet(&aScene), level = SDL_AtomicGet(&aLevel); const float heat = SDL_AtomicGet(&aHeat) / 1000.f;
        int st = mode >= MM_CHIP && mode < MM_ALL ? mode : scene == SC_MENU || mode == MM_AMBIENT ? MM_AMBIENT : mode == MM_MIX ? MM_ALL : mode, lv = scene == SC_MENU ? 100 : level; if (scene == SC_WARP && curst >= 0) st = curst, lv = curlv;      /* between levels the old tune floats on */
        const int rt = SDL_AtomicSet(&aRate, 0); if (rt && curst >= 0 && judge(rt == 1)) { curlv = -2; if (scene == SC_WARP) lv = now_l; fade *= .3f, quick = 1; }           /* a bad one goes at once */
        if (st != curst || lv != curlv) { if (curst < 0) fade = 0; else if (fade > 0) goto play; fresh = (unsigned)SDL_GetPerformanceCounter() * 2654435761u | 1; build(st, lv); curst = st; curlv = lv; lastpos = lastpat = -1; dead = 0; fade = 0; quick = 0; mz_band = 1; }
        play:;
        const int bare = scene == SC_WARP || dead > 0; /* only chords and hook are left: at once if you die, easing out over a second or so on the way to another level */
        const float bandto = scene == SC_WARP && style != MM_AMBIENT ? 0 : 1; mz_band += (bandto - mz_band) * (bandto ? .02f : .0032f); for (int t = 0; t < NTRK; t++) PJ.mute[t] = (dead > 0 || (bandto == 0 && mz_band < .02f)) && style != MM_AMBIENT && t != T_SYN2;
        if (style != MM_AMBIENT && !pass) PJ.mute[T_SYN1] = 1;
        if (SDL_AtomicSet(&aZap, 0)) { zhold = SR * 2 / 5; if (curst >= 0) big_hit(0, .95f, 1.7f); } if (scene != was) { if (scene == SC_WARP && curst >= 0) { const int c = EV.pat >= FILLPAT ? 3 : EV.pat % 4; if (mx == MM_CHIP) chip_chord(c, .6f, 0, 2.6f, 0); else choir_chord(c, .62f, 2.6f); } was = scene; } if (SDL_AtomicSet(&aDeath, 0)) dead = SR * 3; if (zhold > 0) zhold -= 64; if (dead > 0) dead -= 64;
        PJ.g[G_GLTO] = dead > SR * 3 / 2 || dr == MM_GLITCH ? 2 : 0; EV.glive = dead > SR * 3 / 2 ? 1 << L_TAPE : zhold > 0 ? 1 << L_RETRIG : 0; EV.sx = SDL_AtomicGet(&aSx) / 1000.f; EV.sy = SDL_AtomicGet(&aSy) / 1000.f;
        if (squelch >= 0) { static float bars; static unsigned sd; if (sd != now_.seed) { sd = now_.seed; bars = 0; } bars += 64.f / SR * PJ.g[G_BPM] / 240; squelch_move(EV.pat >= FILLPAT ? EV.pat - FILLPAT : EV.pat / 4, heat, bars); }
        static float part; static int at; if (at != EV.pos) { at = EV.pos; part = 0; }      /* how far into the step we are */
        if (due && ((EV.pos == 31 && part > .55f) || EV.pos < 29)) { if (due & 1) take_drums(); if (due & 2) take_bass(); due = 0; }
        if (bs == MM_GLITCH) wobble(EV.pat >= FILLPAT ? EV.pat - FILLPAT : EV.pat / 4, EV.pos, part < 1 ? part : 1, heat);
        part += 64.f / SR * PJ.g[G_BPM] / 15;
        if (mx != MM_RADIO) os_wow = 1; else { static float a, f; a += 64.f / SR * .55f * 6.2832f; f += 64.f / SR * 5.3f * 6.2832f; if (a > 6.2832f) a -= 6.2832f; if (f > 6.2832f) f -= 6.2832f; os_wow = 1 + .0030f * sinf(a) + .0008f * sinf(f); }      /* an old cassette: a slow drift of a few hundredths of a semitone, and a quick flutter */
        if (bs == MM_PSY || mx == MM_PSY) { const float w = .5f - .5f * cosf(SDL_GetPerformanceCounter() / hz * .4f), x = heat * .65f + deep() * .35f; if (bs == MM_PSY) PJ.p[T_SYN1][P_CUTOFF] = 43 + x * 13; if (mx == MM_PSY && lead_now == 8) { PJ.p[T_SYN2][P_CUTOFF] = 48 + 14 * w + 12 * x; PJ.p[T_SYN2][P_RESO] = 60 + 34 * x; } }      /* psytrance opens up as it gets hotter, and from level to level */
        eng_render(b, 64);
        if (EV.pat != lastpat || (EV.pos == 0 && lastpos > 0)) { lastpat = EV.pat; const int s = EV.pat >= FILLPAT ? EV.pat - FILLPAT : EV.pat / 4; mz_cut = cut_[s] * (bare ? .8f : 1); mz_chord(voic[EV.pat >= FILLPAT ? 3 : EV.pat % 4]); }
        os_level = OS_LEVEL * (.3f + .7f * mz_band); if (dead > 0) os_stop();
        if (EV.pos != lastpos) { lastpos = EV.pos; if (dead <= 0) { const int s = EV.pat >= FILLPAT ? EV.pat - FILLPAT : EV.pat / 4, c = EV.pat >= FILLPAT ? 3 : EV.pat % 4; keys_step(s, c, EV.pos); arp_step(s, c, EV.pos, heat); if (scene != SC_WARP) chip_step(s, c, EV.pos), radio_step(s, EV.pat, c, EV.pos); hoover_step(EV.pat, EV.pos);
                if (EV.pos == 0) { const int k = s == S_FULL2 || (style == MM_AMBIENT && s == S_FULL) ? lead_b : lead_a; if (k != lead_now) lead_set(k); }
                if (EV.pos == 0 && choir_on && mx == MM_AMBIENT) choir_chord(c, .75f, 440.f / PJ.g[G_BPM]);
                if (EV.pos == 0 && s >= S_FULL && hit_due) { hit_due = 0; if (style != MM_AMBIENT) big_hit(deg(ch[c]) % 12, .8f, 1.6f); }
                if (SDL_AtomicGet(&aLast) && style != MM_AMBIENT && scene == SC_PLAY) { if (--siren_wait <= 0 && EV.pos == 16) { siren_wait = 250; if (mx == MM_CHIP) os_arp((int[]){ 72 + key, 78 + key }, 2, .3f, .2f, 1.2f, .15f); else os_note(OS_SIREN, 62 + key % 6, .55f, .2f, 1.9f); } } else siren_wait = 20; } if (EV.pos % 4 == 0) mus_beat = 1;
            if (EV.pos % 8 == 0 && style != MM_AMBIENT) { const float want = bpm0 - 3 + (pass < 3 ? pass : 3) + heat * 4; bpm_now += (want - bpm_now) * .12f; PJ.g[G_BPM] = lrintf(bpm_now); }      /* a few beats a minute slower at first, and faster when things hot up */
            if (EV.pos == 29) next(scene == SC_MENU && style != MM_AMBIENT ? (rand() % 3 == (style == MM_RADIO) ? S_AIR : style == MM_RADIO && rand() % 3 ? S_AIR : S_TUNE) : style == MM_AMBIENT ? (scene == SC_MENU ? S_AIR + (rand() % 3) * 2 : heat > .5f ? S_FULL : S_TUNE) : heat < .16f ? S_GROOVE : heat < .5f ? S_TUNE : S_FULL, heat); }
        const int changing = st != curst || lv != curlv; const float to = changing ? 0 : scene == SC_WARP ? .5f : 1, how = changing ? (quick ? .0004f : .00014f) : to < fade ? .00003f : .00005f; int w = SDL_AtomicGet(&wr);       /* a level ends: down to half. The next one starts: away in under a second, then the new tune comes up over one and a half */
        for (int i = 0; i < 64; i++) { fade += (to - fade) * how; if (changing && fade < .02f) fade = 0; ring[w & (RING - 1)][0] = b[i * 2] * fade; ring[w & (RING - 1)][1] = b[i * 2 + 1] * fade; w++; } SDL_AtomicSet(&wr, w);
        cost += (SDL_GetPerformanceCounter() - t0) / hz; if (++costn >= 700) { mus_cost = cost / (costn * 64.0 / SR) * 100; cost = 0; costn = 0; }
    }
    return 0;
}
static SDL_Thread *th2; static int maker(void *u) { (void)u; SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW); os_init(); return 0; }      /* makes the old instruments while the game starts */
void mus_last(int y) { SDL_AtomicSet(&aLast, y); }
int mus_start(const char *folder) { snprintf(base, sizeof base, "%s", folder); audio_lock = nolock; eng_init(); project_new(); if (!cache()) return 0; taste_load(); th2 = SDL_CreateThread(maker, "samples", 0); th = SDL_CreateThread(player, "music", 0); return th != 0; }
void mus_stop(void) { if (th) { SDL_AtomicSet(&aQuit, 1); SDL_WaitThread(th, 0); th = 0; os_quit = 1; if (th2) SDL_WaitThread(th2, 0); th2 = 0; } }
void mus_scene(int m, int s, int l, float h) { SDL_AtomicSet(&aMode, th ? m : MM_ORIGINAL); SDL_AtomicSet(&aScene, s); SDL_AtomicSet(&aLevel, l); SDL_AtomicSet(&aHeat, h * 1000); }
void mus_rate(int good) { SDL_AtomicSet(&aRate, good ? 1 : 2); }
void mus_zap(void) { SDL_AtomicSet(&aZap, 1); }
void mus_death(void) { SDL_AtomicSet(&aDeath, 1); }
void mus_stick(float x, float y) { SDL_AtomicSet(&aSx, x * 1000); SDL_AtomicSet(&aSy, y * 1000); }
void mus_pull(float *o, int n, float rate)
{
    static double pos; static float l, r; int k = SDL_AtomicGet(&rd); if (!th || SDL_AtomicGet(&aMode) == MM_ORIGINAL) { SDL_AtomicSet(&rd, SDL_AtomicGet(&wr)); memset(o, 0, n * 8); return; }
    for (int i = 0; i < n; i++) { if (SDL_AtomicGet(&wr) - k < 3) { l *= .98f; r *= .98f; if (!i) mus_gaps++; } else { const float *a = ring[k & (RING - 1)], *b = ring[(k + 1) & (RING - 1)]; l = a[0] + (b[0] - a[0]) * pos; r = a[1] + (b[1] - a[1]) * pos; pos += rate; while (pos >= 1) { pos -= 1; k++; } } o[i * 2] = l; o[i * 2 + 1] = r; }
    SDL_AtomicSet(&rd, k);
}
