"""Copies of GROOVE-36's sound files, with six small additions for the wrapper. Run after refreshing src/groove from the GROOVE-36 repository."""
p='src/groove/evolve.c'; s=open(p).read()
def sub(s,a,b): assert a in s,a; return s.replace(a,b,1)
s=sub(s,"static Pad pad[8]; static int side;","""static Pad pad[8]; static int side;
/* X3 Wrapper: play our own four-note chords on the pad while the synths follow their patterns */
int mz_pads; float mz_level = 1, mz_cut = 1;
void mz_chord(const int *nt) { side ^= 4; for (int i = 0; i < 4; i++) { pad[(side ^ 4) | i].to = 0; Pad *q = &pad[side | i]; q->note = nt[i]; q->to = 1; q->pan = (i & 1 ? .3f : -.3f) * (1 + i * .5f); } }""")
s=sub(s,"(q->to ? mood[m].att * .5f : mood[m].rel * .4f)","(mz_pads ? (q->to ? .16f : .30f) : q->to ? mood[m].att * .5f : mood[m].rel * .4f)")
s=sub(s,"svf_coef(mood[m].cut * open","svf_coef(mood[m].cut * mz_cut * open"); s=sub(s,"lv = mood[m].lev * .105f","lv = mood[m].lev * .105f * mz_level"); open(p,'w').write(s)
p='src/groove/engine.c'; s=open(p).read()
s=sub(s,"        if (PJ.g[G_AMB]) { const int gb = gon && gto; amb_render","        if (PJ.g[G_AMB] || mz_pads) { const int gb = gon && gto; amb_render")
s=sub(s,'#include "engine.h"','#include "engine.h"\nextern int mz_pads; float mz_soft = 1, mz_band = 1; void (*mz_extra)(float *, float *, float *, float *, int);'); s=sub(s,'        if (gon) {\n            /* the glitched sound feeds','        if (mz_extra) mz_extra(mL, mR, sd, sr, n);                /* X3 Wrapper: instruments of our own */\n        if (gon) {\n            /* the glitched sound feeds'); s=sub(s,' * (audible(t) ? 1 : 0) * (t >= NDRUM ? dg : 1);',' * (audible(t) ? 1 : 0) * (t >= NDRUM ? dg : 1) * (t == T_SYN2 ? 1 : mz_band);'); s=sub(s,'                voice_render(t, L, R, n);\n','                voice_render(t, L, R, n);\n                if (t == T_SYN2 && mz_soft < 1) { static float z[4]; for (int i = 0; i < n; i++) { z[0] += (L[i] - z[0]) * mz_soft; z[1] += (z[0] - z[1]) * mz_soft; z[2] += (R[i] - z[2]) * mz_soft; z[3] += (z[2] - z[3]) * mz_soft; L[i] = z[1]; R[i] = z[3]; } }      /* X3 Wrapper: take the edge off the lead */\n'); open(p,'w').write(s)
