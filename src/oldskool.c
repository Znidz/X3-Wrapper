/* Instruments of the old samplers. GPL-3.0-or-later.
 *
 * Piano: each string is a row of sine waves, slightly out of tune with each other as in a real one (a stiff string's overtones are sharp), the high
 * ones dying away first; three strings to a note, a knock from the hammer. That is a clean piano. What makes it sound like a 1990 record is what we
 * do next: push it too hard, keep only 22,050 readings a second and only 8 bits for each, and play other notes by running it faster or slower.
 *
 * Arpeggio synth: two buzzing waves a hair apart, plucked, so the bright part goes first. Kept to 8 bits too, but not pushed.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "oldskool.h"
#define SR 44100
#define OSR 22050
#define ZONES 7                                                     /* a sample every 6 semitones, from 42 */
#define LEN (OSR * 2)
#define NV 20
static float *smp[OS_N][ZONES]; float os_level = 1;
static struct voice { const float *s; float ds, rs;  float pos, step, amp, l, r, lp, lpk, env, rel; int left, on; } vo[NV];

static void piano(int z)
{
    const int note = 42 + z * 6; const float f0 = 440 * powf(2, (note - 69) / 12.f), B = .00012f * powf(2, (note - 42) / 9.f); float *o = calloc(LEN, sizeof *o); if (!o) return;
    static const float det[3] = { -.00055f, 0, .00075f };
    for (int st = 0; st < 3; st++) for (int k = 1; k <= 28; k++) {
        const float f = k * f0 * (1 + det[st]) * sqrtf(1 + B * k * k); if (f > OSR * .47f) break;
        const float strike = fabsf(sinf(3.14159f * k / 7.6f)) + .12f, a = strike * powf(k, -.85f) * (k == 1 ? .8f : 1), t = (note < 60 ? 1.7f : 1.25f) / (1 + .22f * k) + .06f;       /* where the hammer hits decides which overtones ring */
        const double w = 6.283185307 * f / OSR, c = 2 * cos(w); double y1 = sin(-w + st * 1.3 + k * .7), y2 = sin(-2 * w + st * 1.3 + k * .7); const float d1 = expf(-1 / (t * OSR)), d2 = expf(-1 / (t * .25f * OSR)); float e1 = .45f * a, e2 = .55f * a;      /* a quick drop, then a slow one */
        for (int i = 0; i < LEN; i++) { const double y = c * y1 - y2; y2 = y1; y1 = y; o[i] += (float)y * (e1 + e2); e1 *= d1; e2 *= d2; }
    }
    unsigned r = 1234 + z; float n1 = 0; for (int i = 0; i < OSR / 25; i++) { r = r * 1664525u + 1013904223u; n1 += ((int)r / 2147483648.f - n1) * .35f; o[i] += n1 * 1.6f * expf(-i / (OSR * .006f)); }
    float pk = 0; for (int i = 0; i < LEN; i++) if (fabsf(o[i]) > pk) pk = fabsf(o[i]);
    for (int i = 0; i < LEN; i++) { float x = tanhf(o[i] / pk * 3.4f) * .97f; const float in = i < 12 ? i / 12.f : 1, out = i > LEN - 2000 ? (LEN - i) / 2000.f : 1; o[i] = roundf(x * in * out * 110) / 110; }      /* too loud on purpose, then 8 bits */
    smp[OS_PIANO][z] = o;
}
static void arp(int z)
{
    const float f0 = 440 * powf(2, (42 + z * 6 - 69) / 12.f); float *o = calloc(LEN, sizeof *o), pk = 0; if (!o) return;
    for (int st = 0; st < 2; st++) for (int k = 1; k <= 24; k++) { const float f = k * f0 * (st ? 1.0035f : .9975f); if (f > 7000) break;
        const double w = 6.283185307 * f / OSR, c = 2 * cos(w); double y1 = sin(st * 2.1), y2 = sin(st * 2.1 - w); float e = (k % 2 ? 1 : .55f) / k; const float d = expf(-1 / ((.05f + .42f / (1 + .35f * k)) * OSR));
        for (int i = 0; i < LEN; i++) { const double y = c * y1 - y2; y2 = y1; y1 = y; o[i] += (float)y * e; e *= d; } }
    for (int i = 0; i < LEN; i++) if (fabsf(o[i]) > pk) pk = fabsf(o[i]);
    for (int i = 0; i < LEN; i++) o[i] = roundf(tanhf(o[i] / pk * 1.4f) * (i < 40 ? i / 40.f : 1) * 120) / 120; smp[OS_ARP][z] = o;
}
void os_init(void) { if (!smp[0][0]) for (int z = 0; z < ZONES; z++) { piano(z); arp(z); } }
void os_note(int inst, int note, float vel, float pan, float secs)
{
    int z = (note - 39) / 6; z = z < 0 ? 0 : z >= ZONES ? ZONES - 1 : z; if (!smp[inst][z]) return; struct voice *v = &vo[0]; for (int i = 0; i < NV; i++) { if (!vo[i].on) { v = &vo[i]; break; } if (vo[i].env * vo[i].amp < v->env * v->amp) v = &vo[i]; }
    *v = (struct voice){ .s = smp[inst][z], .step = powf(2, (note - 42 - z * 6) / 12.f) * OSR / SR, .amp = .06f + .94f * vel * vel, .l = pan > 0 ? 1 - pan : 1, .r = pan < 0 ? 1 + pan : 1, .lpk = .16f + .34f * vel, .env = 1, .rel = 1, .left = secs * SR, .on = 1, .ds = inst == OS_ARP ? .42f : .16f, .rs = inst == OS_ARP ? .22f : .30f };
    if (inst == OS_ARP) { v->lpk = .05f + .32f * vel; v->amp = (.35f + .5f * vel) * 1.7f; }
}
void os_stop(void) { for (int i = 0; i < NV; i++) if (vo[i].on && vo[i].left > 0) vo[i].left = 0; }
void os_render(float *L, float *R, float *delay, float *reverb, int n)
{
    static float lev; for (int k = 0; k < NV; k++) { struct voice *v = &vo[k]; if (!v->on) continue; float lv = lev;
        for (int i = 0; i < n; i++) { const int p = (int)v->pos; if (p >= LEN - 1) { v->on = 0; break; } lv += (os_level - lv) * .002f;
            const float f = v->pos - p, x = f < .5f ? v->s[p] : v->s[p] + (v->s[p + 1] - v->s[p]) * (f * 2 - 1);      /* half holding each reading, half gliding: some of the grit, not all of it */
            v->lp += (x - v->lp) * v->lpk; if (v->left-- <= 0 && (v->env *= .9992f) < .003f) { v->on = 0; break; } const float y = v->lp * v->amp * v->env * lv; L[i] += y * v->l; R[i] += y * v->r; delay[i] += y * v->ds; reverb[i] += y * v->rs; v->pos += v->step; } }
    for (int i = 0; i < n; i++) lev += (os_level - lev) * .002f;
}
