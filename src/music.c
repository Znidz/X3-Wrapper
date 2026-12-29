/* The live soundtrack: a composer on top of GROOVE-36's sound engine (src/groove). GPL-3.0-or-later.
 *
 * How a tune is made:
 *   1. chords()  picks a progression of four chords that is known to work and voices it so that each note moves little.
 *   2. hook()    writes 600 one-bar tunes at random, marks each by some rules of thumb, and keeps the best.
 *   3. build()   lays drums, bass, chords and hook out in sections, from bare to full.
 *   4. next()    chooses the next two bars while playing, by how heated the game is.
 * The same level always gets the same tune, because the dice start from the level's number.
 *
 * How it learns: every tune is described by a few traits (see T_ below). GOOD adds a point to each trait the tune has, BAD takes one
 * away. Traits with more points are picked more often in new tunes, but nothing is ever ruled out. It is all in save/music.txt. */
#include <SDL2/SDL.h>
#include <math.h>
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
static Sample kit909[NDRUM], kitCR[NDRUM], brk[8]; static char base[300];
static const char *const BR[8] = { "ROLLER", "SHUFFLER", "CHOPPER", "STEAMER", "TUMBLE", "GHOSTS", "TAMBO", "HALF STEP" };
static Sample dup(const Sample *s) { Sample t = *s; if (!s->d) return t; const size_t n = sizeof(float) * (s->frames + 4) * s->ch; t.d = malloc(n); if (t.d) memcpy(t.d, s->d, sizeof(float) * (s->frames + 2) * s->ch), memset(t.d + (s->frames + 2) * s->ch, 0, sizeof(float) * 2 * s->ch); return t; }
static int cache(void)
{
    char p[400]; int ok; snprintf(p, sizeof p, "%s/kits/909", base); ok = load_kit(p) > 5; for (int i = 0; i < NDRUM; i++) kit909[i] = dup(eng_sample(i));
    snprintf(p, sizeof p, "%s/kits/CR-78", base); ok &= load_kit(p) > 3; for (int i = 0; i < NDRUM; i++) kitCR[i] = dup(eng_sample(i));
    for (int i = 0; i < 8; i++) { snprintf(p, sizeof p, "%s/kits/JUNGLE BREAKS/%s 165 BPM.wav", base, BR[i]); ok &= load_sample(0, p); brk[i] = dup(eng_sample(0)); }
    return ok;
}
static void use_kit(const Sample *k) { for (int i = 0; i < NDRUM; i++) eng_set_sample(i, dup(&k[i])); }
static void use_break(int t, int b, int level) { eng_set_sample(t, dup(&brk[b])); PJ.p[t][P_BRK] = 1; PJ.p[t][P_LEVEL] = level; PJ.p[t][P_REVERB] = 10; PJ.p[t][P_FIT] = 1; }

/* ---------------------------------------------------------------- what you like */
enum { T_CHORDS, T_LEAD, T_BREAK, T_TOPS, T_TEMPO, T_RHYTHM, T_KEY, T_MOVE, T_BASS, T_SQUELCH, T_KEYS, T_WHO, T_LOW, NTRAIT };
static const int nval[3][NTRAIT] = { { 4, 2, 8, 8, 4, 5, 7, 3, 2, 1, 5, 2, 2 }, { 4, 3, 1, 8, 4, 4, 7, 3, 2, 4, 5, 2, 1 }, { 4, 2, 1, 1, 5, 3, 7, 3, 1, 1, 3, 1, 1 } };          /* how many choices each trait has: jungle, rave, ambient */
#define NLV 101
typedef struct { signed char t[NTRAIT]; unsigned seed; } Recipe;
static float like[3][NTRAIT][8]; static Recipe kept[3][NLV]; static unsigned char keep[3][NLV], variant[3][NLV]; static Recipe now_; static int now_i, now_l;
char mus_name[64]; volatile int mus_mark; static SDL_atomic_t aRate;
static const char *const TASTE = "save/music.txt";
static void taste_load(void)
{
    FILE *f = fopen(TASTE, "r"); char w[16]; if (!f) return;
    while (fscanf(f, "%15s", w) == 1) { int s, a, b; float x;
        if (!strcmp(w, "like")) { if (fscanf(f, "%d %d %d %f", &s, &a, &b, &x) == 4 && s >= 0 && s < 3 && a >= 0 && a < NTRAIT && b >= 0 && b < 8) like[s][a][b] = x < -4 ? -4 : x > 4 ? 4 : x; }
        else if (!strcmp(w, "keep")) { Recipe r; int ok = fscanf(f, "%d %d %u", &s, &a, &r.seed) == 3; char ln[160] = "", *q = ln; if (!fgets(ln, sizeof ln, f)) ok = 0; for (int i = 0; i < NTRAIT; i++) { char *e; b = strtol(q, &e, 10); if (e != q) r.t[i] = b; else if (i == T_SQUELCH && s >= 0 && s < 3) r.t[i] = r.seed % nval[s][i]; else if (i >= T_KEYS) r.t[i] = 0; else ok = 0; q = e; }      /* tunes kept before there was a squelch trait get one from their seed, and none of the later instruments */
            if (ok && s >= 0 && s < 3 && a >= 0 && a < NLV) { for (int i = 0; i < NTRAIT; i++) if (r.t[i] < 0 || r.t[i] >= nval[s][i]) ok = 0; if (ok) { kept[s][a] = r; keep[s][a] = 1; } } }
        else if (!strcmp(w, "next")) { if (fscanf(f, "%d %d %d", &s, &a, &b) == 3 && s >= 0 && s < 3 && a >= 0 && a < NLV) variant[s][a] = b; } }
    fclose(f);
}
static void taste_save(void)
{
    FILE *f = fopen("save/music.tmp", "w"); if (!f) return;
    for (int s = 0; s < 3; s++) { for (int i = 0; i < NTRAIT; i++) for (int k = 0; k < nval[s][i]; k++) if (like[s][i][k] != 0) fprintf(f, "like %d %d %d %.2f\n", s, i, k, like[s][i][k]);
        for (int l = 0; l < NLV; l++) { if (keep[s][l]) { fprintf(f, "keep %d %d %u", s, l, kept[s][l].seed); for (int i = 0; i < NTRAIT; i++) fprintf(f, " %d", kept[s][l].t[i]); fprintf(f, "\n"); } if (variant[s][l]) fprintf(f, "next %d %d %d\n", s, l, variant[s][l]); } }
    if (!fclose(f)) rename("save/music.tmp", TASTE);
}
static int pick(int s, int i)                                 /* a loaded dice: two points either way make a choice four times as likely, or a quarter */
{
    float w[8], sum = 0, r; const int n = nval[s][i]; for (int k = 0; k < n; k++) sum += w[k] = exp2f(like[s][i][k]) * (i == T_WHO && k ? (s ? .7f : .3f) : i == T_KEYS && !k ? .6f : 1);      /* the hoover is strong stuff: not too often */ r = R(0, 9999) / 10000.f * sum;
    for (int k = 0; k < n; k++) if ((r -= w[k]) < 0) return k; return n - 1;
}
static Recipe recipe(int s, int l)
{
    if (keep[s][l]) return kept[s][l]; Recipe r; srand((s + 1) * 7919 + l * 131 + variant[s][l] * 3571 + 17); r.seed = rand(); for (int i = 0; i < NTRAIT; i++) r.t[i] = pick(s, i); return r;
}
static void mark(float by) { for (int i = 0; i < NTRAIT; i++) if (nval[now_i][i] > 1) { float *p = &like[now_i][i][now_.t[i]]; *p += by; if (*p > 4) *p = 4; if (*p < -4) *p = -4; } }
static int judge(int good)                                    /* returns 1 if the tune must go */
{
    if (good) { if (keep[now_i][now_l]) return 0; mark(1); kept[now_i][now_l] = now_; keep[now_i][now_l] = 1; mus_mark = 1; }
    else { mark(keep[now_i][now_l] ? -2 : -1); keep[now_i][now_l] = 0; variant[now_i][now_l]++; mus_mark = 0; }
    taste_save(); return !good;
}

/* ---------------------------------------------------------------- 1. chords */
static int key, ch[4], voic[4][4]; static const int MIN[7] = { 0, 2, 3, 5, 7, 8, 10 };
static int deg(int d) { int o = 0; while (d < 0) { d += 7; o--; } while (d > 6) { d -= 7; o++; } return MIN[d] + 12 * o; }      /* step of the minor scale, in semitones above the key note */
static void chords(int pr, int centre)
{
    static const int PROG[4][4] = { {0,5,2,6}, {0,3,5,4}, {0,5,3,6}, {0,2,5,3} }, t[4] = { 0, 2, 4, 6 };
    memcpy(ch, PROG[pr], sizeof ch); int prev[4] = { centre - 9, centre - 3, centre + 2, centre + 7 };
    for (int c = 0; c < 4; c++) { int best = 1 << 30;
        for (int perm = 0; perm < 24; perm++) { int p[4], q = perm, u[4] = { 0, 1, 2, 3 }; for (int i = 0; i < 4; i++) { const int k = q % (4 - i); q /= 4 - i; p[i] = u[k]; for (int j = k; j < 3; j++) u[j] = u[j + 1]; }
            int n[4], cost = 0; for (int i = 0; i < 4; i++) { int m = 48 + key + deg(ch[c] + t[p[i]]); while (m < prev[i] - 6) m += 12; while (m > prev[i] + 6) m -= 12; n[i] = m; cost += abs(m - prev[i]); }
            for (int i = 0; i < 3; i++) if (n[i + 1] - n[i] < 2) cost += 30;                     /* no crossing, no clashing */
            for (int i = 0; i < 4; i++) cost += abs(n[i] - (centre - 9 + (int[]){ 0, 6, 11, 16 }[i])) / 3;
            if (cost < best) { best = cost; memcpy(voic[c], n, sizeof n); } }
        memcpy(prev, voic[c], sizeof prev); }
}
/* ---------------------------------------------------------------- 2. the hook */
typedef struct { int n, at[8], len[8], d[8]; } Hook;          /* d: place in the five-note minor scale, 0 = the key note */
static int pen(int d) { static const int P[5] = { 0, 3, 5, 7, 10 }; int o = 0; while (d < 0) { d += 5; o--; } while (d > 4) { d -= 5; o++; } return P[d] + 12 * o; }
static int in_chord(int semi, int c) { semi = ((semi % 12) + 12) % 12; for (int k = 0; k < 4; k++) if (((deg(ch[c] + 2 * k) % 12) + 12) % 12 == semi) return k == 3 ? 1 : 2; return 0; }
static Hook hook(const char *r, int move, int drafts)           /* move: 0 calm, 1 between, 2 leaping about */
{
    Hook best = {0}; float bs = -1e9;
    for (int z = 0; z < drafts; z++) { Hook h = {0}; const int L = strlen(r); for (int i = 0; r[i]; i++) if (r[i] == 'x') h.at[h.n++] = i;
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
static void lead(int p, int c, const Hook *h, int bars, int oct, int vary)      /* the first note bends to fit the chord; the last time round ends differently */
{
    for (int b = 0; b < 2; b += bars) for (int i = 0; i < h->n; i++) { int d = h->d[i]; const int at = b * 16 + h->at[i]; if (at > 31) continue; if (vary && b == 2 - bars && i >= h->n - 2) d += i == h->n - 1 ? 2 : 1;
        int s = pen(d); if ((h->at[i] % 8 == 0 || h->len[i] > 3) && !in_chord(s, c)) for (int k = 1; k < 3; k++) { if (in_chord(s - k, c)) { s -= k; break; } if (in_chord(s + k, c)) { s += k; break; } }
        note(p, T_SYN2, at, 60 + key - (key > 6 ? 12 : 0) + 12 * oct + s, h->len[i] > 6 ? 6 : h->len[i], h->at[i] % 4 ? 84 : 106, 0); }
}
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
    if (!arp_on || pos % arp_every || (sec == S_GROOVE && style != MM_AMBIENT)) return; static unsigned n; static float sweep; sweep += arp_every / 128.f; n = pos ? n + 1 : 0; const int len = 4 * arp_oct; int k;
    static const signed char zig[4] = { 0, 2, 1, 3 }, tre[8] = { 0, 1, 2, 0, 1, 2, 0, 3 };
    switch (arp_way) { case 0: k = n % len; break; case 1: k = len - 1 - n % len; break; case 2: { const int m = n % (2 * len - 2); k = m < len ? m : 2 * len - 2 - m; break; }
        case 3: k = zig[n % 4] + 4 * (n / 4 % arp_oct); break; case 4: k = tre[n % 8] + 4 * (n / 8 % arp_oct); break; default: k = n % 2 ? 0 : n / 2 % len; }
    const int note = voic[c][k % 4] + 12 * (k / 4) + (arp_oct < 3 && style != MM_AMBIENT ? 12 : 0); const float open = .5f - .5f * cosf(sweep * 6.2832f), v = .22f + .42f * open + .16f * heat + (pos % 4 == 0 ? .10f : 0) - (sec == S_AIR ? .06f : 0);
    os_note(OS_ARP, note > 90 ? note - 12 : note, v, n % 2 ? .45f : -.45f, 15.f / PJ.g[G_BPM] * arp_every * (style == MM_AMBIENT ? 1.6f : .85f));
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
    else note(p, T_SYN1, 0, r, 30, 100, 0);
}
static void drums(int p, int sec, int fill)                   /* rolled again each time a section comes round, so the beat keeps changing */
{
    static const char *const A[] = { "0:1", "0:1 8:5 16:9 24:13", "0:1 6:3 8:5 14:3 16:9 22:3 24:13" }, *const B[] = { "0:1 6:4 8:5 14:3 16:9 20:3 22:3 24:13", "0:1 4:3 6:3x2 8:1 10:6 14:7r 16:9 18:10 24:1 26:3 28:3", "0:1 6:3 8:5 14:3 16:9 22:3-5 24:13 30:15x2", "0:1 6:3 8:5 14:3 16:9 22:3 24:13" },
        *const F[] = { "0:1 8:5 16:9 20:3 22:3 24:13 28:15x3", "0:1 6:4 8:5 16:9 20:3 24:15 26:15x2 28:15x3 30:15x4", "0:1 4:3 6:3x2 8:1 16:9 18:10 24:1 26:3 28:3x4 30:3-12" };
    memset(PJ.pat[p].gl, 0, sizeof PJ.pat[p].gl);
    if (style == MM_JUNGLE) { chop(p, 0, fill ? F[R(0, 2)] : sec >= S_FULL ? B[R(0, 3)] : A[R(0, sec == S_GROOVE ? 1 : 2)]); chop(p, 1, sec >= S_FULL ? "0:1 16:9" : "");
        if (fill) PJ.pat[p].gl[(int[]){ L_FILTER, L_RETRIG, L_SHUFFLE }[R(0, 2)]][12] = 4; else if (sec >= S_FULL && R(0, 2) == 0) PJ.pat[p].gl[(int[]){ L_SHUFFLE, L_REVERSE, L_STRETCH }[R(0, 2)]][14] = 2; }
    if (style == MM_RAVE) { row(p, 0, fill ? "X...X...X...X...X...X...X......." : "X...X...X...X...X...X...X...X..."); row(p, 5, "..x...x...x...x...x...x...x...x."); row(p, 2, fill ? "....x.......x.......x...x.x.xx22" : "....x.......x.......x.......x...");
        row(p, 4, sec >= S_TUNE ? "o.oxo.oxo.oxo.oxo.oxo.oxo.oxo.ox" : "................................"); chop(p, 1, sec >= S_FULL ? "0:1 16:9" : ""); if (fill) PJ.pat[p].gl[L_RETRIG][14] = 2; }
}
static int hit_due;                                              /* the orchestra hit still to come, when the tune first opens up */
static void build(int st, int seed)
{
    static const char *const rA[] = { "x..x..x...x.....", "x.....x...x.x...", "x...x..x....x...", "x..x....x..x....", "x...x...x.x....." }, *const rB[] = { "x..x..x..x..x.x.", "x..x..x.x..x..x.", "..x..x..x..x..x.", "x.x..x..x.x..x.." }, *const rC[] = { "x.......x...x...........x.......", "x...x.......x...........x.......", "x.......x.......x...x..........." };
    const int si = st == MM_JUNGLE ? 0 : st == MM_RAVE ? 1 : 2; now_i = si; now_l = seed < 0 ? 0 : seed >= NLV ? NLV - 1 : seed; now_ = recipe(si, now_l); mus_mark = keep[si][now_l]; const signed char *T = now_.t; srand(now_.seed);
    squelch = -1; style = st; eng_stop(); project_new(); int16_t *g = PJ.g; mz_pads = 1; g[G_SCALE] = 1; g[G_DUCK] = 0; g[G_GLON] = 1; g[G_GLTO] = 0; g[G_VOLUME] = 92; g[G_COMP] = 34; g[G_DRIVE] = 12;
    static const int keys[7] = { 9, 4, 2, 7, 0, 5, 11 }; key = g[G_ROOT] = keys[T[T_KEY]]; Hook h, h2; int hb = 1, oct = 0, bk = 0; const char *const *rh = si == 0 ? rA : si == 1 ? rB : rC; const int nr = nval[si][T_RHYTHM], r1 = T[T_RHYTHM], r2 = (r1 + R(1, nr - 1)) % nr;
    if (si == 0) { g[G_BPM] = 164 + T[T_TEMPO] * 2; g[G_AMOOD] = 0; g[G_DTIME] = 7; g[G_RSIZE] = 88; use_kit(kit909); use_break(0, T[T_BREAK], 96); use_break(1, T[T_TOPS], 84); PJ.p[1][P_VCF] = 3; PJ.p[1][P_CUTOFF] = 66;
        preset_apply(T_SYN1, 1); PJ.p[T_SYN1][P_LEVEL] = 104; const int bell = T[T_LEAD]; preset_apply(T_SYN2, bell ? 9 : 5); if (!bell) { PJ.p[T_SYN2][P_CUTOFF] = 74; PJ.p[T_SYN2][P_DECAY] = 66; } PJ.p[T_SYN2][P_LEVEL] = bell ? 92 : 112;
        mz_level = .5f; chords(T[T_CHORDS], 62); oct = bell ? 0 : key > 6; }
    else if (si == 1) { g[G_BPM] = 136 + T[T_TEMPO] * 2; g[G_AMOOD] = 2; g[G_DTIME] = 7; g[G_RSIZE] = 70; g[G_DUCK] = 50; use_kit(kit909); use_break(1, T[T_TOPS], 70); PJ.p[1][P_VCF] = 3; PJ.p[1][P_CUTOFF] = 70;
        preset_apply(T_SYN1, T[T_BASS] ? 17 : 0); { static const float lo[4] = { .02f, .22f, .08f, .60f }, hi[4] = { .26f, .52f, .85f, 1 }; const int k = T[T_SQUELCH]; sq_lo = lo[k]; sq_hi = hi[k]; sq_rise = k == 2; PJ.p[T_SYN1][P_DIST] = k == 3; squelch = sq_lo; squelch_set(squelch); }      /* round, rubbery, opening up, or the full squelch */
        preset_apply(T_SYN2, (int[]){ 4, 5, 13 }[T[T_LEAD]]); PJ.p[T_SYN2][P_LEVEL] = (int[]){ 122, 114, 84 }[T[T_LEAD]]; PJ.p[T_SYN2][P_DECAY] = 60; if (T[T_LEAD] < 2) PJ.p[T_SYN2][P_CUTOFF] = 76; mz_level = .5f; chords(T[T_CHORDS], 64);
        for (int i = 0; i < 16; i++) { aco[i] = i % 4 == 0 || R(0, 99) < 68; acd[i] = i == 0 ? 0 : (int[]){ 0, 0, 0, 0, 12, 12, 3, 7, 10, -2 }[R(0, 9)]; aca[i] = i % 4 == 2 || R(0, 99) < 22; acs[i] = R(0, 99) < 26; }
        PJ.p[0][P_LEVEL] = 100; PJ.p[2][P_LEVEL] = 84; PJ.p[2][P_REVERB] = 30; PJ.p[4][P_LEVEL] = 70; PJ.p[5][P_LEVEL] = 80; bk = 2; }
    else { g[G_BPM] = 88 + T[T_TEMPO] * 2; g[G_AMOOD] = 0; g[G_DTIME] = 9; g[G_RSIZE] = 112; g[G_SHIMMER] = 35; use_kit(kitCR); preset_apply(T_SYN1, 1); PJ.p[T_SYN1][P_ATTACK] = 50; PJ.p[T_SYN1][P_RELEASE] = 70; PJ.p[T_SYN1][P_LEVEL] = 100; preset_apply(T_SYN2, T[T_LEAD] ? 5 : 9); PJ.p[T_SYN2][P_LEVEL] = 100;
        mz_level = .75f; chords(T[T_CHORDS], 62); hb = 2; bk = 3; }
    static const char *const pf[] = { "C..C..C..C..C.C.", "C..l.C..C..l.C.C", "C.lC..C.l.C..lC.", "..C...C...C...C.", "C..C..l.C..C..C." }, *const ps[] = { "C.....C...C.....", "C..C......C.....", "C.....l.C.....C.", "C...C.....C..C..", "......C.C......." };
    static const signed char kinds[2][5] = { { 0, 1 + OS_PIANO, -1, 1 + OS_ORGAN, 1 + OS_STAB }, { 0, -1, -2 } }; const int kk = kinds[si == 2][T[T_KEYS]]; piano_on = kk > 0 ? kk : 0; arp_on = kk == -1; choir_on = kk == -2; hoover_on = T[T_WHO]; reese_on = T[T_LOW]; arp_way = now_.seed / 11 % 6; arp_oct = 2 + now_.seed / 67 % 2; arp_every = si == 2 ? 2 : 1; if (arp_on) mz_level *= .8f; if (choir_on) mz_level *= .6f;
    if (reese_on) { int16_t *b = PJ.p[T_SYN1]; b[P_OSC1] = b[P_OSC2] = 0; b[P_INTERVAL] = 0; b[P_MIX] = 64; b[P_DETUNE] = 66; b[P_SUB] = 58; b[P_VCF] = 2; b[P_CUTOFF] = 56; b[P_RESO] = 22; b[P_FENV] = 0; b[P_LWAVE] = 1; b[P_LRATE] = 7; b[P_LDEPTH] = 26; b[P_LDEST] = 1; b[P_DRIVE] = 34; b[P_GLIDE] = 40; b[P_SUSTAIN] = 112; b[P_LEVEL] = 96; }      /* the Reese: two saws a fifth of a semitone apart, beating against each other, under a slowly moving filter */

    riff = (si == 0 ? ps : pf)[now_.seed / 7 % 5]; if (piano_on) mz_level *= .55f; os_stop();
    { int16_t *l = PJ.p[T_SYN2]; l[P_LEVEL] = l[P_LEVEL] * 78 / 100; l[P_RESO] = l[P_RESO] * 6 / 10; l[P_FENV] = l[P_FENV] * 3 / 4; l[P_DRIVE] /= 2; if (l[P_ATTACK] < 10) l[P_ATTACK] = 10; mz_soft = 1 - expf(-6.2832f * 2300 / SR); }      /* the lead sits back: quieter, rounder, softer at the start, and less above 2 kHz */
    h = hook(rh[r1], T[T_MOVE], 600); h2 = hook(rh[r2], T[T_MOVE], 600);
    static const char *const nn[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, *const sn[3] = { "Jungle", "Rave", "Ambient" }; { int n = snprintf(mus_name, sizeof mus_name, "%s %sm %d", sn[si], nn[key], g[G_BPM]); const char *const w[4] = { hoover_on ? "hoover" : 0, reese_on ? "reese" : 0, piano_on ? (const char *[]){ "piano", 0, "organ", "stab" }[piano_on - 1] : 0, arp_on ? "arp" : choir_on ? "choir" : 0 }; const char *sep = ": "; int k = 0; for (int i = 0; i < 4 && k < 2; i++) if (w[i]) { n += snprintf(mus_name + n, sizeof mus_name - n, "%s%s", sep, w[i]); sep = ", "; k++; } }
    if (hoover_on) PJ.p[T_SYN2][P_LEVEL] = 0; hit_due = 1;
    PJ.p[7][P_LEVEL] = 62; PJ.p[7][P_REVERB] = 60;
    for (int p = 0; p < NPAT; p++) PJ.pat[p].len = 2;
    for (int s = 0; s < NSEC; s++) for (int k = 0; k < 4; k++) for (int f = 0; f < 2; f++) { if (f && (k != 3 || s == S_AIR)) continue; const int p = f ? FILLPAT + s : s * 4 + k;
        const int amb = st == MM_AMBIENT; if (s > S_AIR || amb) bass(p, k, amb ? 3 : bk == 0 ? (s >= S_FULL) ^ T[T_BASS] : bk);
        if ((s != S_GROOVE && !(piano_on && (s == S_AIR || s == S_FULL2))) || amb) lead(p, k, s == S_FULL2 ? &h2 : &h, s == S_AIR && !amb ? 2 : hb, amb ? 0 : oct, k % 2 || f);
        if (!amb && s > S_AIR) { drums(p, s, f); if (k == 0 && s > S_GROOVE) note(p, 7, 0, 60, 1, 96, 0); } }
    EV.pat = 0; EV.queued = -1; eng_play(0);
}
/* ---------------------------------------------------------------- 4. playing it, on a thread of its own */
#define OS_LEVEL .27f                                         /* how loud the piano and the arpeggio are */
#define RING 8192                                             /* about a fifth of a second; we keep it a third full */
static float ring[RING][2]; static SDL_atomic_t rd, wr, aMode, aScene, aLevel, aHeat, aZap, aDeath, aSx, aSy, aQuit, aLast; static SDL_Thread *th; volatile int mus_gaps; volatile float mus_beat, mus_cost;
static int fill(void) { return SDL_AtomicGet(&wr) - SDL_AtomicGet(&rd); }

static void next(int sec)                                     /* choose the two bars after these */
{
    static int run; const int k = (EV.pat >= FILLPAT ? 3 : EV.pat % 4), now = EV.pat >= FILLPAT ? EV.pat - FILLPAT : EV.pat / 4; int s = now, k2 = (k + 1) % 4;
    if (k2 == 0) { run++; if (sec == S_FULL && now >= S_FULL) sec = run % 2 ? S_FULL2 : S_FULL; s = sec; }                /* sections change where the chords come round */
    else if (k2 == 2 && sec > now) s = sec;                    /* but it may get busier half way */
    const int fillnow = k2 == 3 && s > S_AIR && style != MM_AMBIENT; const int p = fillnow ? FILLPAT + s : s * 4 + k2;
    if (style != MM_AMBIENT && s > S_AIR) drums(p, s, fillnow);
    EV.queued = p;
}
static int player(void *u)
{
    (void)u; SDL_SetThreadPriority(SDL_THREAD_PRIORITY_HIGH); mz_extra = os_render; int curst = -1, curlv = -1, lastpos = -1, lastpat = -1, zhold = 0, dead = 0, quick = 0, was = SC_MENU, siren_wait = 20; float fade = 0, b[128]; const double hz = SDL_GetPerformanceFrequency(); double cost = 0; int costn = 0;
    while (!SDL_AtomicGet(&aQuit)) {
        const int mode = SDL_AtomicGet(&aMode); if (mode == MM_ORIGINAL) { if (EV.playing) eng_stop(); curst = -1; SDL_Delay(20); continue; }
        if (fill() > RING / 3) { SDL_Delay(4); continue; }
        const Uint64 t0 = SDL_GetPerformanceCounter(); const int scene = SDL_AtomicGet(&aScene), level = SDL_AtomicGet(&aLevel); const float heat = SDL_AtomicGet(&aHeat) / 1000.f;
        int st = scene == SC_MENU || mode == MM_AMBIENT ? MM_AMBIENT : mode == MM_MIX ? (level % 2 ? MM_RAVE : MM_JUNGLE) : mode, lv = scene == SC_MENU ? 100 : level; if (scene == SC_WARP && curst >= 0) st = curst, lv = curlv;      /* between levels the old tune floats on */
        const int rt = SDL_AtomicSet(&aRate, 0); if (rt && curst >= 0 && judge(rt == 1)) { curlv = -2; if (scene == SC_WARP) lv = now_l; fade *= .3f, quick = 1; }           /* a bad one goes at once */
        if (st != curst || lv != curlv) { if (curst < 0) fade = 0; else if (fade > 0) goto play; build(st, lv); curst = st; curlv = lv; lastpos = lastpat = -1; dead = 0; fade = 0; quick = 0; mz_band = 1; }
        play:;
        const int bare = scene == SC_WARP || dead > 0; /* only chords and hook are left: at once if you die, easing out over a second or so on the way to another level */
        const float bandto = scene == SC_WARP && style != MM_AMBIENT ? 0 : 1; mz_band += (bandto - mz_band) * (bandto ? .02f : .0032f); for (int t = 0; t < NTRK; t++) PJ.mute[t] = (dead > 0 || (bandto == 0 && mz_band < .02f)) && style != MM_AMBIENT && t != T_SYN2;
        if (SDL_AtomicSet(&aZap, 0)) { zhold = SR * 2 / 5; if (curst >= 0) os_note(OS_ORCH, 48 + key, .95f, 0, 1.7f); } if (scene != was) { if (scene == SC_WARP && curst >= 0) choir_chord(EV.pat >= FILLPAT ? 3 : EV.pat % 4, .62f, 2.6f); was = scene; } if (SDL_AtomicSet(&aDeath, 0)) dead = SR * 3; if (zhold > 0) zhold -= 64; if (dead > 0) dead -= 64;
        PJ.g[G_GLTO] = dead > SR * 3 / 2 ? 2 : 0; EV.glive = dead > SR * 3 / 2 ? 1 << L_TAPE : zhold > 0 ? 1 << L_RETRIG : 0; EV.sx = SDL_AtomicGet(&aSx) / 1000.f; EV.sy = SDL_AtomicGet(&aSy) / 1000.f;
        if (squelch >= 0) { static float bars; static unsigned sd; if (sd != now_.seed) { sd = now_.seed; bars = 0; } bars += 64.f / SR * PJ.g[G_BPM] / 240; squelch_move(EV.pat >= FILLPAT ? EV.pat - FILLPAT : EV.pat / 4, heat, bars); }
        eng_render(b, 64);
        if (EV.pat != lastpat || (EV.pos == 0 && lastpos > 0)) { lastpat = EV.pat; const int s = EV.pat >= FILLPAT ? EV.pat - FILLPAT : EV.pat / 4; mz_cut = cut_[s] * (bare ? .8f : 1); mz_chord(voic[EV.pat >= FILLPAT ? 3 : EV.pat % 4]); }
        os_level = OS_LEVEL * (.3f + .7f * mz_band); if (dead > 0) os_stop();
        if (EV.pos != lastpos) { lastpos = EV.pos; if (dead <= 0) { const int s = EV.pat >= FILLPAT ? EV.pat - FILLPAT : EV.pat / 4, c = EV.pat >= FILLPAT ? 3 : EV.pat % 4; keys_step(s, c, EV.pos); arp_step(s, c, EV.pos, heat); hoover_step(EV.pat, EV.pos);
                if (EV.pos == 0 && choir_on && style == MM_AMBIENT) choir_chord(c, .75f, 440.f / PJ.g[G_BPM]);
                if (EV.pos == 0 && s >= S_FULL && hit_due) { hit_due = 0; if (style != MM_AMBIENT) os_note(OS_ORCH, 48 + key + deg(ch[c]) % 12, .8f, 0, 1.6f); }
                if (SDL_AtomicGet(&aLast) && style != MM_AMBIENT && scene == SC_PLAY) { if (--siren_wait <= 0 && EV.pos == 16) { siren_wait = 250; os_note(OS_SIREN, 62 + key % 6, .55f, .2f, 1.9f); } } else siren_wait = 20; } if (EV.pos % 4 == 0) mus_beat = 1;
            if (EV.pos == 29) next(style == MM_AMBIENT ? (scene == SC_MENU ? S_AIR + (rand() % 3) * 2 : heat > .5f ? S_FULL : S_TUNE) : heat < .16f ? S_GROOVE : heat < .5f ? S_TUNE : S_FULL); }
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
