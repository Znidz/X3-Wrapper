/* Instruments of the old samplers, made from nothing when the music starts. music.c says which notes; the sound engine mixes them in. */
#ifndef OLDSKOOL_H
#define OLDSKOOL_H
enum { OS_PIANO, OS_ARP, OS_ORGAN, OS_STAB, OS_ORCH, OS_HOOVER, OS_CHOIR, OS_SIREN, OS_PULSE, OS_MOOG, OS_HARP, OS_N };
void os_init(void);                                                 /* works out the samples: a few seconds on a small machine, so give it a thread. Notes asked for before their instrument is ready are left out */
void os_note(int inst, int note, float vel, float pan, float secs); /* note: 60 = middle C. vel 0..1. It is let go after secs */
void os_arp(const int *note, int n, float vel, float pan, float secs, float each);      /* one 8-bit voice running round up to six notes, a new one every "each" seconds */
void os_stop(void);                                                 /* everything fades quickly */
void os_render(float *L, float *R, float *delay, float *reverb, int n);
extern float os_level, os_wow;                                      /* os_wow: the speed of the tape, 1 = steady */
extern volatile int os_quit;
#endif
