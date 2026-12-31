/* The live soundtrack. main.c says what is happening in the game; a thread of its own composes and plays. */
#ifndef MUSIC_H
#define MUSIC_H
enum { MM_ORIGINAL, MM_MIX, MM_JUNGLE, MM_RAVE, MM_AMBIENT, MM_CHIP, MM_GLITCH, MM_DETROIT, MM_SYNTH, MM_ELECTRO, MM_PSY, MM_RADIO, MM_ALL };           /* the Music setting. MM_ALL is not on the menu: it is what MIX plays, every style blended */
enum { SC_MENU, SC_WARP, SC_PLAY };                                     /* menus; between levels; playing */
int  mus_start(const char *folder);                                     /* where "kits" is; 0 = files missing */
void mus_stop(void);
void mus_scene(int mode, int scene, int level, float heat);             /* every frame. heat 0..1 */
void mus_zap(void);
void mus_death(void);
void mus_last(int yes);                                                   /* down to the last life */
void mus_rate(int good);                                                /* 1: more like this, and keep it to come back now and then. 0: less like this, and skip it */
extern char mus_name[64]; extern volatile int mus_mark;                 /* the tune now, and its mark: 1 good, 0 none */
void mus_stick(float x, float y);                                       /* right stick: filter, and echo throw */
void mus_pull(float *lr, int frames, float rate);                       /* called by the sound card's callback; rate < 1 = slowed down */
extern volatile int mus_gaps; extern volatile float mus_beat, mus_cost;
#endif
