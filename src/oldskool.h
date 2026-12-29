/* Instruments of the old samplers, made from nothing when the music starts. music.c says which notes; the sound engine mixes them in. */
#ifndef OLDSKOOL_H
#define OLDSKOOL_H
enum { OS_PIANO, OS_ARP, OS_N };
void os_init(void);                                                 /* works out the samples: a moment's work, once */
void os_note(int inst, int note, float vel, float pan, float secs); /* note: 60 = middle C. vel 0..1. It is let go after secs */
void os_stop(void);                                                 /* everything fades quickly */
void os_render(float *L, float *R, float *delay, float *reverb, int n);
extern float os_level;
#endif
