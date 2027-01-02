/* Tx3. GPL-3.0-or-later.
 *
 * Runs Tempest X3 (your own disc) in the PCSX-ReARMed emulator and draws new effects over it.
 *
 * How it works, top to bottom:
 *   1. The emulator is a separate file (core.so) that we load. Each time we call retro_run() it plays 1/60 second.
 *   2. It hands back a picture (video_cb), some sound (audio_cb) and asks for the buttons (input_cb).
 *   3. watch() looks at the picture to see what is going on: lives, score, big flashes.
 *      follow() reads the game's memory for the rest: level, lives, score, where the enemies are.
 *   4. draw() sends the picture to the graphics chip, which adds trails, glow, backdrop and shockwaves.
 *   5. music.c composes and plays the soundtrack on a thread of its own.
 *   6. phone.h is the Android version: tilt, touch, and a picture that fills the phone.
 */
#include <SDL2/SDL.h>
#include <SDL2/SDL_opengles2.h>
#include <dlfcn.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __ANDROID__
#define printf(...) SDL_Log(__VA_ARGS__)                       /* there is no terminal: adb logcat shows these */
#endif
#include "libretro.h"
#include "font.h"
#include "shaders.h"
#include "music.h"

#define VERSION "0.2.22"
#define COUNT(a) ((int)(sizeof(a)/sizeof((a)[0])))
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }

static int phone;                                            /* 1 = the Android version (phone.h) */

/* ---------------------------------------------------------------- settings */
enum { O_LOOK, O_TRAILS, O_ZOOM, O_COLOUR, O_GLOW, O_BACK, O_REACT, O_SCAN, O_SOFT, O_MUSIC, O_MVOL, O_SVOL, O_BEND, O_BULLET, O_SHARP, O_STICK, O_CURVE, O_REV, O_SWAP, O_RUMBLE, O_RESUME, O_FPS, /* phone only: */ O_AUTO, O_STEER, O_THUMB, O_PIC, O_TURN, O_TSPEED, O_TDEAD, O_TREV, O_PAD, O_PADEDGE, O_HAPT, O_LANES, O_N };
#define O_PHONE O_AUTO
static const char *onoff[] = { "OFF", "ON" }, *looks[] = { "ORIGINAL", "NEON", "MELT", "TRIPPY", "TEMPEST 3000", "CUSTOM" }, *pics[] = { "WHOLE", "FILL" }, *haptics[] = { "OFF", "LIGHT", "MEDIUM", "STRONG" }, *steers[] = { "THUMB", "TILT" }, *turns[] = { "UPRIGHT", "SIDEWAYS" }, *musics[] = { "ORIGINAL", "MIX", "JUNGLE", "RAVE", "AMBIENT", "8-BIT", "GLITCH HOP", "DETROIT", "SYNTHWAVE", "ELECTRO", "PSYTRANCE", "RADIOPHONIC" };
#define CUSTOM 5
static struct opt { const char *key, *name; int v, max; const char **names; } O[O_N] = {
    { "style", "Look", 2, 5, looks }, { "trails", "Trails", 6, 10 }, { "zoom", "Trail zoom", 3, 10 }, { "colour", "Trail colour shift", 3, 10 },
    { "glow", "Glow", 5, 10 }, { "backdrop", "Backdrop", 4, 10 }, { "react", "Shockwaves and flashes", 1, 1, onoff }, { "scanlines", "Scanlines", 0, 5 }, { "soft", "Soft blur", 0, 10 },
    { "music", "Music", 1, 11, musics }, { "musicvol", "Music volume", 7, 10 }, { "effectsvol", "Effects volume", 7, 10 }, { "bend", "Right stick bends music", 0, 1, onoff }, { "bullet", "Bullet time", 1, 1, onoff },
    { "sharp", "Double resolution", 0, 1, onoff }, { "stick", "Stick speed", 6, 10 }, { "curve", "Stick fine control", 5, 10 }, { "reverse", "Reverse stick", 0, 1, onoff },
    { "swap", "Swap A/B and X/Y", 0, 1, onoff }, { "rumble", "Rumble", 1, 1, onoff }, { "resume", "Resume where I left off", 1, 1, onoff }, { "fps", "Show speed", 1, 1, onoff },
    { "autofire", "Autofire", 0, 1, onoff }, { "steer", "Steer with", 0, 1, steers }, { "thumbspeed", "Thumb speed", 5, 10 }, { "picture", "Picture", 1, 1, pics }, { "turn", "Phone held", 0, 1, turns }, { "tiltspeed", "Tilt sensitivity", 5, 10 }, { "tiltdead", "Tilt dead zone", 3, 10 }, { "tiltreverse", "Reverse steering", 0, 1, onoff }, { "flippad", "FlipPad mode", 0, 1, onoff }, { "padedge", "FlipPad edge", 6, 12 }, { "vibration", "Vibration", 2, 3, haptics }, { "lanetick", "Tick on every lane", 1, 1, onoff } };
static const int preset[CUSTOM][8] = { /* trails zoom colour glow back react scan soft */ {0,0,0,0,0,0,0,0}, {2,0,0,6,0,1,0,0}, {6,3,3,5,4,1,0,0}, {9,6,7,7,8,1,0,0}, {8,2,2,6,3,1,0,9} };
static void use_look(int l) { O[O_LOOK].v = l; if (l < CUSTOM) for (int i = 0; i < 8; i++) O[O_TRAILS + i].v = preset[l][i]; }
static void cfg_load(void) { FILE *f = fopen("save/settings.txt", "r"); char k[64]; int v, rev = 0; if (!f) return;
    while (fscanf(f, "%63s %d", k, &v) == 2) for (int i = 0; i < O_N; i++) if (!strcmp(k, O[i].key)) O[i].v = v < 0 ? 0 : v > O[i].max ? O[i].max : v; else if (!strcmp(k, "revision")) rev = v; fclose(f);
    if (rev < 1 && !phone) O[O_SHARP].v = 0;
    if (rev < 2 && !phone && O[O_LOOK].v == CUSTOM && !O[O_TRAILS].v) for (int l = 1; l < CUSTOM; l++) { int same = 1; for (int i = 1; i < 8; i++) same &= O[O_TRAILS + i].v == preset[l][i]; if (same) use_look(l); }      /* 0.2.5 could switch the trails off by itself, and saved that: put them back */
    }                /* up to 0.2 double resolution was on, which is too much for an R36S: turn it off once */
static void cfg_save(void) { FILE *f = fopen("save/settings.txt", "w"); if (!f) return; fprintf(f, "revision 2\n"); for (int i = 0; i < O_N; i++) fprintf(f, "%s %d\n", O[i].key, O[i].v); fclose(f); }

/* ---------------------------------------------------------------- shared state */
static int skipping;                                         /* more than 0 while we hurry past the films at the start: how many more steps we will try */
static int no_trails;                                        /* 1 = left out for now, to keep up. Not saved */
static int quit, menu, menu_at, opts_dirty = 1, started, xa_off; static char toast[80]; static int toast_t;
static void say(const char *s) { snprintf(toast, sizeof toast, "%s", s); toast_t = 150; }
static uint16_t frame[1024 * 512]; static int fw = 320, fh = 240, fresh; static int pixfmt = RETRO_PIXEL_FORMAT_0RGB1555;

/* ---------------------------------------------------------------- the emulator core */
static struct { void *h; void (*init)(void), (*deinit)(void), (*run)(void), (*reset)(void), (*unload)(void); bool (*load)(const struct retro_game_info *);
    void (*port)(unsigned, unsigned); size_t (*ssize)(void); bool (*ser)(void *, size_t), (*unser)(const void *, size_t); void *(*mem)(unsigned); size_t (*msize)(unsigned);
    void (*av)(struct retro_system_av_info *); void (*env)(retro_environment_t), (*vid)(retro_video_refresh_t), (*as)(retro_audio_sample_t), (*ab)(retro_audio_sample_batch_t), (*ip)(retro_input_poll_t), (*is)(retro_input_state_t); } K;

static void (**core_prims)(uint32_t *, int, const uint16_t *);     /* set this, and the core shows us each shape before it draws it */

static bool env_cb(unsigned c, void *d)
{
    switch (c) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: pixfmt = *(int *)d; return pixfmt != RETRO_PIXEL_FORMAT_XRGB8888;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char **)d = "bios"; return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)d = "save"; return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)d = true; return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *)d = opts_dirty; opts_dirty = 0; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: { struct retro_variable *v = d; static const char *t[][2] = { { "pcsx_rearmed_frameskip_type", "disabled" }, { "pcsx_rearmed_dithering", "disabled" },
        { "pcsx_rearmed_spu_interpolation", "simple" }, { "pcsx_rearmed_negcon_deadzone", "0" }, { "pcsx_rearmed_negcon_response", "linear" }, { "pcsx_rearmed_bios", "auto" },
        { "pcsx_rearmed_gpu_thread_rendering", "enabled" } };        /* draw on another processor core: with double resolution it takes well over half the work off this one */
        if (!v->key) return false;
        if (!strcmp(v->key, "pcsx_rearmed_neon_enhancement_enable")) { v->value = O[O_SHARP].v ? "enabled" : "disabled"; return true; }
        if (!strcmp(v->key, "pcsx_rearmed_noxadecoding")) { v->value = xa_off ? "disabled" : "enabled"; return true; }      /* the game's own music (the emulator's wording is back to front) */
        if (getenv("X3_ONECORE") && !strcmp(v->key, "pcsx_rearmed_gpu_thread_rendering")) { v->value = "disabled"; return true; }      /* for tests */
        for (int i = 0; i < COUNT(t); i++) if (!strcmp(v->key, t[i][0])) { v->value = t[i][1]; return true; }
        v->value = NULL; return false; }
    }
    return false;
}
static void video_cb(const void *d, unsigned w, unsigned h, size_t pitch)
{
    if (!d || w > 1024 || h > 512) return;
    fw = w; fh = h; fresh = 1;
    for (unsigned y = 0; y < h; y++) {
        const uint16_t *s = (const uint16_t *)((const char *)d + y * pitch); uint16_t *o = frame + y * w;
        if (pixfmt == RETRO_PIXEL_FORMAT_RGB565) memcpy(o, s, w * 2); else for (unsigned x = 0; x < w; x++) o[x] = (s[x] & 0x7fe0) << 1 | (s[x] & 31);
    }
}

/* ---------------------------------------------------------------- sound: a ring buffer between the game and the sound card.
   How full it is also tells the main loop whether to hurry up or wait, which keeps speed right on any screen. */
#define RING 16384
static int16_t ring[RING][2]; static SDL_atomic_t rd, wr; static float bass, lowp, bassavg, beat; static int rate = 44100; static SDL_AudioDeviceID adev; static int underruns;
static int fill(void) { return SDL_AtomicGet(&wr) - SDL_AtomicGet(&rd); }
static size_t audio_cb(const int16_t *d, size_t n)
{
    int w = SDL_AtomicGet(&wr); float pk = 0;
    for (size_t i = 0; i < n; i++) {
        float m = (d[i * 2] + d[i * 2 + 1]) * (1 / 65536.f); lowp += (m - lowp) * 0.018f; pk += lowp * lowp;       /* keep only the bass (below ~130 Hz) */
        if (w - SDL_AtomicGet(&rd) < RING - 1) { ring[w & (RING - 1)][0] = d[i * 2]; ring[w & (RING - 1)][1] = d[i * 2 + 1]; w++; SDL_AtomicSet(&wr, w); }
    }
    if (n) bass += (sqrtf(pk / n) - bass) * 0.5f;
    return n;
}
static void sample_cb(int16_t l, int16_t r) { int16_t a[2] = { l, r }; audio_cb(a, 1); }
static volatile float rate_now = 1;                           /* below 1 in bullet time: sound and music slow down together */
static void sdl_audio(void *u, Uint8 *s, int len)
{
    (void)u; int16_t *o = (int16_t *)s; static double pos; static int16_t la, lb; static float mb[2048 * 2]; int n = len / 4; if (n > 2048) n = 2048;
    const float rt = rate_now, sv = O[O_SVOL].v * O[O_SVOL].v * .0163f, mv = O[O_MVOL].v * O[O_MVOL].v * .0122f; mus_pull(mb, n, rt);
    double step = (1.0 + clampf((fill() - 2600) / 2600.f, -1, 1) * 0.006) * rt;                /* stretch time by up to 0.6%, too little to hear */
    for (int i = 0; i < n; i++) {
        int r = SDL_AtomicGet(&rd); if (SDL_AtomicGet(&wr) - r < 3) { la = la * 0.98f; lb = lb * 0.98f; if (i == 0 && !menu) underruns++; }
        else { const int16_t *a = ring[r & (RING - 1)], *b = ring[(r + 1) & (RING - 1)]; la = a[0] + (b[0] - a[0]) * pos; lb = a[1] + (b[1] - a[1]) * pos; pos += step; while (pos >= 1) { pos -= 1; r++; } SDL_AtomicSet(&rd, r); }
        for (int k = 0; k < 2; k++) { float x = (k ? lb : la) * (1 / 32768.f) * sv + mb[i * 2 + k] * mv; const float y = fabsf(x); if (y > .7f) x = (x < 0 ? -1 : 1) * (.7f + .29f * tanhf((y - .7f) / .29f)); o[i * 2 + k] = x * 32767; }    /* bend the peaks instead of clipping */
    }
}

/* ---------------------------------------------------------------- controls */
enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_SOUTH, B_EAST, B_WEST, B_NORTH, B_L1, B_R1, B_L2, B_R2, B_L3, B_SEL, B_START, B_N };
static int held[B_N], sel_combo; static float axis[4]; static SDL_GameController *gc; static SDL_Joystick *js;
static int phone_twist(void); static uint16_t phone_bits(void), tilt_bits(void);
static uint16_t test_pad; static int test_lx, testing, auto_on, auto_pad;     /* auto_: the wrapper presses buttons itself, for Restart Best */
static int place(int b) { if (O[O_SWAP].v) { if (b == B_SOUTH) return B_EAST; if (b == B_EAST) return B_SOUTH; if (b == B_WEST) return B_NORTH; if (b == B_NORTH) return B_WEST; } return b; }

/* Tempest X3 has hidden support for the neGcon, a pad you twist. It ignores small twists and is flat out by a quarter turn.
   So we use only that narrow band, spread over the whole stick, and turn it round to match the D-pad. */
#define TW_MIN 3300.f
static int twist(void)
{
    if (menu || auto_on) return 0;
    if (testing) return test_lx;
    if (held[B_LEFT] != held[B_RIGHT]) return held[B_LEFT] ? 6000 : -6000;                      /* the original D-pad speed */
    float a = axis[0], m = fabsf(a); if (m < 0.16f) return phone ? phone_twist() : 0;
    m = powf(clampf((m - 0.16f) / 0.80f, 0, 1), 1 + O[O_CURVE].v * 0.15f);
    float t = TW_MIN + m * (1200 + O[O_STICK].v * 350); return (int)((a > 0) == !O[O_REV].v ? -t : t);
}
static uint16_t pad_bits(void)
{
    if (menu) return 0; if (auto_on) return auto_pad; if (testing) return test_pad;
    uint16_t p = 0; static const int m[B_N] = { [B_UP] = 4, [B_DOWN] = 5, [B_LEFT] = 6, [B_RIGHT] = 7, [B_SOUTH] = 0, [B_EAST] = 8, [B_WEST] = 1, [B_NORTH] = 9, [B_L1] = 10, [B_R1] = 0, [B_L2] = 1, [B_R2] = 0, [B_L3] = -1, [B_SEL] = -1, [B_START] = 3 };
    for (int i = 0; i < B_N; i++) if (held[i] && m[i] >= 0 && !(i == B_START && held[B_SEL])) p |= 1 << m[i];
    if (phone) p |= phone_bits() | tilt_bits();
    if (axis[1] < -0.6f) p |= 1 << 4; if (axis[1] > 0.6f) p |= 1 << 5;
    return p;
}
static int given_pad, given_twist;                            /* the last that the game was told */
static void poll_cb(void) {}
static int16_t input_cb(unsigned port, unsigned dev, unsigned idx, unsigned id)
{
    if (port) return 0; dev &= RETRO_DEVICE_MASK;
    if (dev == RETRO_DEVICE_JOYPAD) { uint16_t p = pad_bits(); given_pad = p; return id == RETRO_DEVICE_ID_JOYPAD_MASK ? (int16_t)p : p >> id & 1; }
    if (dev == RETRO_DEVICE_ANALOG && idx == RETRO_DEVICE_INDEX_ANALOG_LEFT && id == RETRO_DEVICE_ID_ANALOG_X) return given_twist = twist();
    return 0;
}
static SDL_Haptic *hap;
/* What the phone's own motor can do. Later in the list is more important: a tick never cuts off the Superzapper. */
enum { H_TICK, H_POP, H_CLICK, H_EDGE, H_LAND, H_JUMP, H_WARN, H_SLOW, H_GOT, H_LIFE, H_WARP, H_ZAP, H_DEATH, H_N };
static void haptic(int kind, float strength); static void lane_feel(float at, int depth);      /* phone.h */
static void rumble(int lo, int hi, int ms) { if (!O[O_RUMBLE].v || (phone && !gc)) return; if (gc) SDL_GameControllerRumble(gc, lo, hi, ms); else if (hap) SDL_HapticRumblePlay(hap, (lo > hi ? lo : hi) / 65535.f, ms); }

/* ---------------------------------------------------------------- saves */
static void state_save(const char *f) { size_t n = K.ssize(); void *b = malloc(n); if (K.ser(b, n)) { char t[128]; snprintf(t, sizeof t, "%s.tmp", f); FILE *o = fopen(t, "wb"); if (o) { size_t w = fwrite(b, 1, n, o); if (!fclose(o) && w == n) rename(t, f); } } free(b); }
static int state_load(const char *f) { FILE *i = fopen(f, "rb"); if (!i) return 0; fseek(i, 0, SEEK_END); long n = ftell(i); rewind(i); void *b = malloc(n > 0 ? n : 1); int ok = n > 0 && fread(b, 1, n, i) == (size_t)n && K.unser(b, n); fclose(i); free(b); return ok; }
static uint32_t card_sum;
static uint32_t sum(const uint8_t *p, size_t n) { uint32_t h = 2166136261u; while (n--) h = (h ^ *p++) * 16777619u; return h; }
static void card_load(void) { size_t n = K.msize(0); uint8_t *m = K.mem(0); if (!m) return; FILE *f = fopen("save/card.srm", "rb"); if (f) { if (fread(m, 1, n, f)) {} fclose(f); } card_sum = sum(m, n); }
static void card_save(void) { size_t n = K.msize(0); uint8_t *m = K.mem(0); if (!m) return; uint32_t s = sum(m, n); if (s == card_sum) return; card_sum = s; FILE *f = fopen("save/card.srm", "wb"); if (f) { fwrite(m, 1, n, f); fclose(f); } }

static void board_step(int playing, long score, int level, int lives, int ours, int gone_on), run_end(int spoiled), run_save(void);      /* board.h */

/* ---------------------------------------------------------------- watching the game */
static float ingame, wave_r = 9, wave_a, flash, kick, wave_x = .5f, wave_y = .55f, heat, slow = 1, charge = 1; static int lives = -1, level, playing_, danger, bt_left; static long score;
static void shock(float a) { wave_r = 0; wave_a = a; }
static uint16_t px(int x, int y) { return frame[(y * fh / 240) * fw + x * fw / 320]; }

/* Where the American disc keeps things (found by comparing memory with the screen) */
enum { A_SCORE = 0x99130,       /* one digit in each byte, ones first */ A_NODES = 0x99234, /* chain of everything on the web; the claw comes first */
       A_LEVEL = 0x992ec, A_LEVEL2 = 0x992ea, A_TYPE = 0x992fa, /* 4 = Tempest X */ A_LIVES = 0x9931a, A_SELECT = 0x99346, /* 1 = choosing a level, and until the first one is done if you start above level 1 */ A_ZAP = 0x99348, A_STATE = 0x992a4, /* what the game is doing: 0x2012 = sliding to the level before, 0x2002 = level chosen */ A_MODE = 0x992fe, A_CLAW = 0x99120, A_PAUSED = 0x991f6, A_POWER = 0x992d8 /* how many power-ups you have picked up on this level */ };
static uint8_t *ram; static int r16(uint32_t a) { return (int16_t)(ram[a] | ram[a + 1] << 8); } static void w16(uint32_t a, int v) { ram[a] = v; ram[a + 1] = v >> 8; } static uint32_t r32(uint32_t a) { return ram[a] | ram[a + 1] << 8 | ram[a + 2] << 16 | (uint32_t)ram[a + 3] << 24; }
static long get_score(void) { long s = 0; for (int i = 7; i >= 0; i--) s = s * 10 + (ram[A_SCORE + i] < 10 ? ram[A_SCORE + i] : 0); return s; }
static void set_score(long s) { for (int i = 0; i < 8; i++, s /= 10) ram[A_SCORE + i] = s % 10; }

/* Restart Best, as in TxK: for each level, the best score and the most lives you have ever arrived with */
#define NLEV 100
static long best_score[NLEV]; static int best_lives[NLEV], best_top, best_at; static int rs_step = -1, rs_level;
static void best_load(void) { FILE *f = fopen("save/best.txt", "r"); int l, v; long s; if (!f) return; while (fscanf(f, "%d %ld %d", &l, &s, &v) == 3) if (l >= 1 && l <= NLEV && v > 0 && v < 100) { best_score[l - 1] = s; best_lives[l - 1] = v; if (l - 1 > best_top) best_top = l - 1; } fclose(f); best_at = best_top; }
static void best_save(void) { FILE *f = fopen("save/best.tmp", "w"); if (!f) return; for (int i = 0; i < NLEV; i++) if (best_lives[i]) fprintf(f, "%d %ld %d\n", i + 1, best_score[i], best_lives[i]); if (!fclose(f)) rename("save/best.tmp", "save/best.txt"); }
static void best_arrive(void)
{
    if (level < 0 || level >= NLEV || lives < 1 || lives > 99) return; int ch = 0; if (!best_lives[level]) ch = 1; if (score > best_score[level]) { best_score[level] = score; ch = 1; } if (lives > best_lives[level]) { best_lives[level] = lives; ch = 1; }
    if (level > best_top) best_top = level; best_at = best_top; if (ch) best_save();
}
/* The first time you reach "select level" we keep a copy of that moment. Restart Best goes back to it, presses fire, and sets the level, score and lives. */
static struct { void *b; size_t n; } job; static SDL_Thread *jobt;
static int job_run(void *u) { (void)u; FILE *o = fopen("save/start.tmp", "wb"); if (o) { const size_t w = fwrite(job.b, 1, job.n, o); if (!fclose(o) && w == job.n) rename("save/start.tmp", "save/start.state"); } free(job.b); job.b = 0; return 0; }
static void start_keep(void) { if (jobt) { SDL_WaitThread(jobt, 0); jobt = 0; } job.n = K.ssize(); job.b = malloc(job.n); if (job.b && K.ser(job.b, job.n)) jobt = SDL_CreateThread(job_run, "save", 0); else { free(job.b); job.b = 0; } }
static void restart_best(int l) { if (!state_load("save/start.state")) { say("Start a Tempest X game once first"); return; } run_end(1); rs_step = 0; rs_level = l; lives = -1; char s[64]; snprintf(s, sizeof s, "Level %d: %ld points, %d lives", l + 1, best_score[l], best_lives[l] ? best_lives[l] : 3); say(s); }
static void before_step(void)
{
    auto_on = 0; if (rs_step < 0 || !ram) return; auto_on = 1; auto_pad = 0; const unsigned st = r32(A_STATE);
    /* The web is loaded as the select screen slides from one level to the next. So we say we are a step too far, and have it slide back by one. */
    if (rs_step == 2) { const int over = 2 - r16(A_MODE); w16(A_LEVEL, rs_level + over); w16(A_LEVEL2, rs_level + over); w16((r32(A_CLAW) & 0x1fffff) + 0x34, 0); w16((r32(A_CLAW) & 0x1fffff) + 0x36, 0); w16(A_STATE, 0x2012); }
    if (rs_step > 27 && rs_step < 400) { if (st == 0x2002 || st == 0x2004) rs_step = 400; else auto_pad = rs_step % 6 < 3; }      /* fire, until it listens */
    if (rs_step >= 400) { set_score(best_score[rs_level]); w16(A_LIVES, best_lives[rs_level] ? best_lives[rs_level] : 3); w16(A_SELECT, 0); }      /* and no bonus for starting high: it would swell the best scores */
    if (++rs_step > 404) { rs_step = -1; auto_on = 0; }
}
static void follow(int now)                                   /* reads the game's memory, once a step */
{
    static int zap = 9, sel, inlev, away, arrived = -1; static long last; static float en; ram = K.mem(RETRO_MEMORY_SYSTEM_RAM); if (!ram) return;
    const int in = now && ingame > .4f; level = r16(A_LEVEL); const int lv = r16(A_LIVES), z = (int8_t)ram[A_ZAP]; score = get_score();
    if (r16(A_SELECT) == 1 && !now && ingame < .2f) { started = 1; if (++sel == 40 && r16(A_TYPE) == 4 && rs_step < 0) start_keep(); arrived = -1; } else sel = 0;
    /* walk the chain: the claw, then enemies and shots */
    uint32_t n = r32(A_NODES); int claw = -1, cd = 999, near = 0; playing_ = 0;
    for (int k = 0; k < 80 && n >= 0x80085000u && n < 0x8008a000u; k++) { const uint32_t a = n & 0x1fffff; const int type = r16(a + 8), d = r16(a + 0x1e), ln = r16(a + 0x26);
        if (!k) { claw = ln; cd = d; playing_ = type >= 12303 && type <= 12310 && cd <= 40; if (phone) { static int dived; if (playing_ && in) dived = 0; else if (in && type >= 12303 && type <= 12310 && cd > 44 && cd < 400 && !dived) { dived = 1; haptic(H_WARP, 1); } lane_feel(playing_ && in ? ln + (uint16_t)r16(a + 0x28) / 65536.f : -1, d); } }
        else if (playing_ && type < 0) { int gap = abs(ln - claw); if (gap > 8) gap = 16 - gap; if ((type == -1 || type == -5 || type == -8) && d <= 41 && gap <= 1) near = 1; if (type == -3 && gap == 0 && d < 62) near = 1; }      /* a flipper on the rim beside you, or a shot about to land */
        n = r32(a); }
    playing_ = playing_ && in; { static int calm; if (near && playing_) { if (calm > 40) haptic(H_WARN, 1); calm = 0; } else calm++; } danger = near && playing_; away = playing_ ? 0 : away + 1;
    if (!in) { mus_last(0); lives = -1; if (ingame < .05f) { inlev = 0; en = 0; arrived = -1; } }
    else {
        if (lives == lv + 1) { if (O[O_REACT].v) { flash = .55f; shock(1.6f); } rumble(0xffff, 0x8000, 350); haptic(H_DEATH, 1); mus_death(); en *= .3f; inlev = 0; if (testing) printf("life lost: %d\n", lv); }
        if (lives > 0 && lv == lives + 1) haptic(H_LIFE, 1); { static int got; const int g = r16(A_POWER); if (g == got + 1 && playing_) haptic(H_GOT, 1); got = g; }
        mus_last(lv <= 1); lives = lv; if (score > last) { if (score - last >= 40 && score - last < 100000) haptic(H_POP, score - last >= 150 ? 1 : .7f); if (O[O_REACT].v) kick = .30f; en += .07f; } last = score;
        if (z == zap - 1 && zap <= 1 && z >= -1) { if (O[O_REACT].v) shock(z ? .6f : 1.3f); rumble(0x6000, 0xffff, z ? 90 : 220); haptic(H_ZAP, z ? .6f : 1); mus_zap(); if (testing) printf("superzapper %d\n", z); }
        if (playing_) { inlev++; if (arrived != level) { arrived = level; inlev = 0; if (r16(A_TYPE) == 4 && rs_step < 0) { best_arrive(); if (testing) printf("level %d: %ld points, %d lives\n", level + 1, score, lives); } } }
    }
    board_step(playing_, score, level + 1, lv, r16(A_TYPE) == 4, rs_step >= 0);
    zap = z; en *= .9965f; if (en > 1) en = 1; heat = clampf((en + inlev / 2100.f) * .55f, 0, 1);
    mus_scene(O[O_MUSIC].v && started ? O[O_MUSIC].v : MM_ORIGINAL, !in ? SC_MENU : away > 20 ? SC_WARP : SC_PLAY, level < 0 ? 0 : level, heat);
    const int xo = O[O_MUSIC].v && started; if (xo != xa_off) { xa_off = xo; opts_dirty = 1; }
    /* bullet time: about a second when something is on you, then eight seconds to recharge */
    if (bt_left > 0) { bt_left--; if (!danger && bt_left > 12) bt_left = 12; } else { charge = clampf(charge + 1 / 480.f, 0, 1); if (O[O_BULLET].v && danger && charge >= 1) { bt_left = 32; charge = 0; haptic(H_SLOW, 1); if (testing) printf("bullet time\n"); } }
}
static int phone_play(void);
static int P1_paused(void); static void rec_add(void);
static void watch(void)                                       /* is the score on the screen? that tells play from menus and films */
{
    if (!fresh || fw < 256) return; if (!(phone && P1_paused()) && !(ram && r16(A_PAUSED))) rec_add();
    int grey = 0, other = 0, bar = 0;
    for (int y = 17; y < 31; y++) for (int x = 24; x < 38; x++) { int c = px(x, y), r = c >> 11, g = c >> 6 & 31, b = c & 31; if (r > 12 && abs(r - g) < 5 && abs(g - b) < 6) grey++; }
    for (int y = 8; y < 14; y++) for (int x = 24; x < 120; x += 2) { int c = px(x, y); if ((c >> 11) > 14 && (c >> 6 & 31) > 14) other++; }
    for (int x = 40; x < 280; x += 16) { int c = px(x, 50); bar += (c >> 6 & 31) > 22 && (c >> 11) < 9 && (c & 31) < 9; } if (bar > 12) started = 1;      /* the green line of the main menu */
    int now = phone ? phone_play() : grey > 25 && grey < 150 && other < 6; ingame += ((now ? 1 : 0) - ingame) * (now ? .05f : .12f); if (now && ingame > .5f) started = 1;
    follow(now);
}

/* ---------------------------------------------------------------- drawing */
#define GLF(X) X(GLuint,CreateShader,(GLenum)) X(void,ShaderSource,(GLuint,GLsizei,const char*const*,const GLint*)) X(void,CompileShader,(GLuint)) X(void,GetShaderiv,(GLuint,GLenum,GLint*)) X(void,GetShaderInfoLog,(GLuint,GLsizei,GLsizei*,char*)) \
 X(GLuint,CreateProgram,(void)) X(void,AttachShader,(GLuint,GLuint)) X(void,BindAttribLocation,(GLuint,GLuint,const char*)) X(void,LinkProgram,(GLuint)) X(void,GetProgramiv,(GLuint,GLenum,GLint*)) X(void,UseProgram,(GLuint)) X(GLint,GetUniformLocation,(GLuint,const char*)) \
 X(void,Uniform1i,(GLint,GLint)) X(void,Uniform1f,(GLint,float)) X(void,Uniform2f,(GLint,float,float)) X(void,Uniform4f,(GLint,float,float,float,float)) X(void,UniformMatrix3fv,(GLint,GLsizei,GLboolean,const float*)) \
 X(void,GenTextures,(GLsizei,GLuint*)) X(void,BindTexture,(GLenum,GLuint)) X(void,ActiveTexture,(GLenum)) X(void,TexParameteri,(GLenum,GLenum,GLint)) X(void,TexImage2D,(GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*)) X(void,TexSubImage2D,(GLenum,GLint,GLint,GLint,GLsizei,GLsizei,GLenum,GLenum,const void*)) X(void,PixelStorei,(GLenum,GLint)) \
 X(void,DeleteFramebuffers,(GLsizei,const GLuint*)) X(void,DeleteTextures,(GLsizei,const GLuint*)) X(void,GenFramebuffers,(GLsizei,GLuint*)) X(void,BindFramebuffer,(GLenum,GLuint)) X(void,FramebufferTexture2D,(GLenum,GLenum,GLenum,GLuint,GLint)) X(GLenum,CheckFramebufferStatus,(GLenum)) X(void,Viewport,(GLint,GLint,GLsizei,GLsizei)) X(void,ClearColor,(float,float,float,float)) X(void,Clear,(GLbitfield)) \
 X(void,VertexAttribPointer,(GLuint,GLint,GLenum,GLboolean,GLsizei,const void*)) X(void,EnableVertexAttribArray,(GLuint)) X(void,DisableVertexAttribArray,(GLuint)) X(void,DrawArrays,(GLenum,GLint,GLsizei)) X(void,Enable,(GLenum)) X(void,Disable,(GLenum)) X(void,Scissor,(GLint,GLint,GLsizei,GLsizei)) X(void,BlendFunc,(GLenum,GLenum)) X(void,ReadPixels,(GLint,GLint,GLsizei,GLsizei,GLenum,GLenum,void*)) X(const GLubyte*,GetString,(GLenum))
#define X(r,n,a) static r (GL_APIENTRY *g##n) a;
GLF(X)
#undef X
static SDL_Window *win; static SDL_GLContext ctx;
static GLuint tex_game, tex_font, fb_scr; static int tw, th; static struct { GLuint t, f; int w, h; } fb[9]; enum { F_T0, F_T1, F_G0, F_G1, F_W0, F_W1, F_BACK, F_WHEEL, F_WHEEL2 };
static GLuint pr_trail[2], pr_bright, pr_blur, pr_back, pr_mix[8], pr_txt, pr_wheel, pr_copy, pr_pic; static int wheel_now;

static GLuint shader(GLenum k, const char *def, const char *src) { const char *s[2] = { def, src }; GLuint h = gCreateShader(k); gShaderSource(h, 2, s, 0); gCompileShader(h); GLint ok; gGetShaderiv(h, GL_COMPILE_STATUS, &ok); if (!ok) { char l[900]; gGetShaderInfoLog(h, 900, 0, l); printf("shader: %s\n", l); } return h; }
static GLuint prog(const char *vs, const char *def0, const char *fs)
{
    char def[120]; snprintf(def, sizeof def, "%s%s", phone ? "#define PHONE\n" : "", def0);
    GLuint p = gCreateProgram(); gAttachShader(p, shader(GL_VERTEX_SHADER, "", vs)); gAttachShader(p, shader(GL_FRAGMENT_SHADER, def, fs)); gBindAttribLocation(p, 0, "p"); gBindAttribLocation(p, 1, "c"); gBindAttribLocation(p, 2, "m"); gLinkProgram(p);
    GLint ok; gGetProgramiv(p, GL_LINK_STATUS, &ok); if (!ok) printf("shader link failed\n");
    gUseProgram(p); static const char *n[] = { "cur", "trail", "glow", "wide", "back", "prev", "wheel" }; for (int i = 0; i < 7; i++) gUniform1i(gGetUniformLocation(p, n[i]), i); return p;
}
static GLuint texture(int w, int h, GLenum f, GLenum ty, const void *d, int smooth)
{
    GLuint t; gGenTextures(1, &t); gBindTexture(GL_TEXTURE_2D, t); int q = smooth ? GL_LINEAR : GL_NEAREST;
    gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, q); gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, q); gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gTexImage2D(GL_TEXTURE_2D, 0, f, w, h, 0, f, ty, d); return t;
}
static int gl_things(void);
static int gl_init(void)
{
    SDL_SetHint("SDL_OPENGL_ES_DRIVER", "1");                    /* handhelds have GLES, not desktop OpenGL */
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0); SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    int ww = 640, wh = 480; if (getenv("X3_PHONE")) sscanf(getenv("X3_PHONE"), "%dx%d", &ww, &wh);
    win = SDL_CreateWindow("Tx3", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | (phone ? SDL_WINDOW_RESIZABLE : 0) | (getenv("X3_WINDOW") ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP));
    if (!win || !(ctx = SDL_GL_CreateContext(win))) { printf("graphics: %s\n", SDL_GetError()); return 0; }
#define X(r,n,a) if (!(g##n = (void *)SDL_GL_GetProcAddress("gl" #n))) { printf("graphics: no gl" #n "\n"); return 0; }
    GLF(X)
#undef X
    printf("graphics: %s, %s\n", gGetString(GL_RENDERER), gGetString(GL_VERSION));
    if (SDL_GL_SetSwapInterval(1)) printf("no screen sync: %s\n", SDL_GetError());
    SDL_ShowCursor(0); return gl_things();
}
static void targets(int W, int H);
static int gl_things(void)                                   /* also when Android has thrown everything away */
{
    tex_game = 0; GLint sf = 0; void (GL_APIENTRY *geti)(GLenum, GLint *) = (void *)SDL_GL_GetProcAddress("glGetIntegerv"); if (geti) geti(GL_FRAMEBUFFER_BINDING, &sf); fb_scr = sf;
    gPixelStorei(GL_UNPACK_ALIGNMENT, 1); tex_font = texture(FW, FH, GL_LUMINANCE, GL_UNSIGNED_BYTE, font_px, 0);
    memset(fb, 0, sizeof fb); if (!phone) targets(320, 240);
    pr_trail[0] = prog(VS, "", FS_TRAIL); pr_trail[1] = prog(VS, "#define SOFT\n", FS_TRAIL); pr_bright = prog(VS, "", FS_BRIGHT); pr_blur = prog(VS, "", FS_BLUR); pr_back = prog(VS, "", FS_BACK); pr_txt = prog(VS_TXT, "", FS_TXT); if (phone) pr_wheel = prog(VS_WHEEL, "", FS_WHEEL), pr_copy = prog(VS, "", FS_COPY); pr_pic = prog(VS_PIC, "", FS_PIC);
    for (int i = 0; i < 8; i++) { char d[80]; snprintf(d, sizeof d, "%s%s%s", i & 1 ? "#define WAVE\n" : "", i & 2 ? "#define SCAN\n" : "", i & 4 ? "#define SOFT\n" : ""); pr_mix[i] = prog(VS, d, FS_MIX); }
    gEnableVertexAttribArray(0); return 1;
}
static void targets(int W, int H)                             /* the pictures the effects are made in: W x H for the trails, half and a quarter of that for the glow */
{
    const int sz[9][2] = { { W, H }, { W, H }, { W / 2, H / 2 }, { W / 2, H / 2 }, { W / 4, H / 4 }, { W / 4, H / 4 }, { W / 4, H / 4 }, { W * 3, H * 3 }, { W * 3, H * 3 } };
    for (int i = 0; i < 7 + phone * 2; i++) { if (fb[i].t) { gDeleteFramebuffers(1, &fb[i].f); gDeleteTextures(1, &fb[i].t); } fb[i].w = sz[i][0]; fb[i].h = sz[i][1]; gActiveTexture(GL_TEXTURE0); fb[i].t = texture(sz[i][0], sz[i][1], GL_RGBA, GL_UNSIGNED_BYTE, 0, 1); gGenFramebuffers(1, &fb[i].f); gBindFramebuffer(GL_FRAMEBUFFER, fb[i].f);
        gFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fb[i].t, 0); if (gCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) printf("framebuffer %d incomplete\n", i); gClearColor(0, 0, 0, 1); gClear(GL_COLOR_BUFFER_BIT); }
}
static GLint U(GLuint p, const char *n)                      /* asking the driver where a setting lives is slow, so ask once */
{
    static struct { GLuint p; const char *n; GLint at; } c[256]; unsigned h = ((unsigned)((uintptr_t)n >> 0) * 31 + p * 7) & 255; for (int k = 0; k < 256; k++, h = (h + 1) & 255) { if (c[h].n == n && c[h].p == p) return c[h].at; if (!c[h].n) { c[h].n = n; c[h].p = p; return c[h].at = gGetUniformLocation(p, n); } } return gGetUniformLocation(p, n);
}
static void bind(int unit, GLuint t) { gActiveTexture(GL_TEXTURE0 + unit); gBindTexture(GL_TEXTURE_2D, t); }
static void quad(void) { static const float q[] = { 0, 0, 1, 0, 0, 1, 1, 1 }; gVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, q); gDrawArrays(GL_TRIANGLE_STRIP, 0, 4); }
static void into(int i) { gBindFramebuffer(GL_FRAMEBUFFER, fb[i].f); gViewport(0, 0, fb[i].w, fb[i].h); if (!phone) gClear(GL_COLOR_BUFFER_BIT); }      /* clearing is free on a handheld's chip, and saves it fetching what was there before */

static float vb[2048 * 6][4]; static int vn; static float vw = 640, vh = 480;      /* text and boxes are placed on a sheet this big */
static void rect(float x, float y, float w, float h, float u, float v, float tu, float tv) { if (vn + 6 > 2048 * 6) return; float p[4][4] = { { x, y, u, v }, { x + w, y, u + tu, v }, { x, y + h, u, v + tv }, { x + w, y + h, u + tu, v + tv } }; static const int o[6] = { 0, 1, 2, 1, 3, 2 }; for (int i = 0; i < 6; i++, vn++) for (int k = 0; k < 4; k++) vb[vn][k] = k < 2 ? p[o[i]][k] / (k ? vh : vw) : p[o[i]][k]; }
static void text_out(float r, float g, float b, float a) { if (!vn) return; gUniform4f(U(pr_txt, "col"), r, g, b, a); gVertexAttribPointer(0, 4, GL_FLOAT, 0, 0, vb); gDrawArrays(GL_TRIANGLES, 0, vn); vn = 0; }
static void text(float x, float y, const char *s) { for (; *s; s++, x += 10) { int c = *s - 32; if (c > 0 && c < 96) rect(x, y, 10, 20, c % 16 / 16.f, c / 16 / 6.f, 1 / 16.f, 1 / 6.f); } }
static void box(float x, float y, float w, float h, float r, float g, float b, float a) { rect(x, y, w, h, -1, -1, 0, 0); text_out(r, g, b, a); }

#define WEBSITE "megalithicenterprises.uk"
static char upd_row[40] = "Version " VERSION ": look for an update", nick_row[32] = "NICKNAME: not set";
static const char *extra[] = { "RESTART BEST", "GOOD TUNE: more like this", "BAD TUNE: less like this, skip it", "Save my place", "Go back to saved place", "Restart the console", "Quit", /* phone only: */ "This is how I hold it: centre the tilt", "Choose another disc image", /* both: */ WEBSITE, "LEADERBOARD", nick_row, upd_row };
#define HEAD 1000                                           /* rows from here on are the menu's parts: choosing one opens its own list */
static const char *const heads[] = { "GAME", "EFFECTS", "AUDIO", "CONTROLS", "ABOUT" };
static const char *const heads_help[] = { "Restart, leaderboard, nickname, saving", "Looks, trails, glow and scanlines", "Music, volume, good and bad tunes", "Steering, buttons and vibration", "Version, updates and the website" };
static int page = -1; static float list_y;                  /* the open part; -1 = the list of parts */
static int rows[O_N + COUNT(extra) + COUNT(heads)], n_rows;
static void rows_make(void)                                 /* the rows of the open part. A_(n): number n of the actions in extra */
{
#define A_(n) (O_N + (n))
    static const int all[] = { HEAD, A_(0), A_(10), A_(11), A_(3), A_(4), O_BULLET, O_RESUME, A_(8), A_(5), A_(6),
        HEAD + 1, O_LOOK, O_TRAILS, O_ZOOM, O_COLOUR, O_GLOW, O_BACK, O_REACT, O_SCAN, O_SOFT, O_SHARP, O_FPS,
        HEAD + 2, O_MUSIC, A_(1), A_(2), O_MVOL, O_SVOL, O_BEND,
        HEAD + 3, O_AUTO, O_STEER, O_THUMB, O_PIC, O_TURN, O_TSPEED, O_TDEAD, O_TREV, A_(7), O_PAD, O_PADEDGE, O_HAPT, O_LANES, O_STICK, O_CURVE, O_REV, O_SWAP, O_RUMBLE,
        HEAD + 4, A_(12), A_(9) };
    n_rows = 0; int part = 0; if (page < 0) { for (int i = 0; i < COUNT(heads); i++) rows[n_rows++] = HEAD + i; return; }
    for (int i = 0; i < COUNT(all); i++) { const int r = all[i]; if (r >= HEAD) { part = r - HEAD; continue; } if (part != page) continue; if (!phone && ((r >= O_PHONE && r < O_N) || r == A_(7) || r == A_(8))) continue; rows[n_rows++] = r; }
}
static void page_go(int p) { menu_at = p < 0 && page >= 0 ? page : 0; page = p; list_y = 0; rows_make(); }
#define MENU_N n_rows
#define ROWS (previewing ? 6 : 18)
static int menu_row(int i) { return rows[i]; }
static const char *row_help(int it);
static double shown_fps, work_ms; static float uw_(void), uh_(void);
static void menu_do(int b); static void phone_text(void); static int over; static void over_draw(void), over_tap(float x, float y), over_key(int b), over_open(int what), update_go(void);      /* board.h: over = it is shown, not the list */
/* What each line of the menu does, in the same order as the settings and then the actions */
static const char *const help[O_N] = {
    "A ready-made mix of the eight effects below", "Moving things leave fading ghosts behind them", "The ghosts stream outwards, as if down a tunnel", "The ghosts drift through the rainbow as they fade", "Bright things shine onto what is around them", "Slow patterns behind the web, new on each level", "Ripples and flashes when you zap, score or die", "Dark lines across the picture, like an old TV", "Blurs the ghosts into smoke. Needs Trails, Glow",
    "New tunes made as you play, or the game's own", "How loud the music is", "How loud the game's sounds are", "Push the right stick to twist the tune", "Time slows for a second when you are in danger", "Sharper web and shapes. Off if it slows down", "How fast the claw goes with the stick right over", "Higher: gentler for small moves of the stick", "Left goes right, and right goes left", "For consoles with the buttons the other way round", "Shakes when you zap or lose a life", "Carry on from where you were when you quit", "Shows how fast the game is running",
    "Fires all the time, without touching", "Slide your thumb, or tilt the phone", "How far the claw goes for each slide of your thumb", "FILL enlarges the web to fit the screen", "Which way up you hold the phone", "How far the claw goes for each tilt", "How far you must tilt before the claw moves", "Swaps left and right", "For an 8BitDo FlipPad clipped to the phone", "Moves the picture's end up or down to meet the pad", "How strongly the phone buzzes. Try it here", "A small tick for each line of the web you cross" };
static const char *const extra_help[] = { "Start at your best level, with that score and lives", "Keeps this tune, and makes more like it", "Throws this tune away and starts another", "Remembers this exact moment", "Returns to the moment you last saved", "As if you had switched it off and on", "Saves and closes the game", "Sets level to how you hold the phone now", "Use another copy of the game",
#ifdef __ANDROID__
    "Opens the website in your browser"
#else
    "The website: visit it on a phone or computer"
#endif
    , "The best Tempest X scores, sent by players", "Your name on the leaderboard. None: nothing is sent",
#ifdef __ANDROID__
    "Gets the newest version of Tx3 from GitHub"
#else
    "Shows a code to scan for the newest version"
#endif
};
static const char *row_help(int it) { return it >= HEAD ? it == HEAD + 4 && upd_row[0] == 'U' ? upd_row : heads_help[it - HEAD] : it < O_N ? help[it] : extra_help[it - O_N]; }
/* The effects can be tried in the menu: the last two and a half seconds of your game go round and round, with the settings as they now are */
#define RECS 75
static struct { int n, at, live, t; uint16_t px[RECS][320 * 240]; float part[RECS][4]; uint16_t *keep; int kw, kh; float view[4]; } rec; static int previewing; static float menu_low;
static void rec_view(float *b, int set);                      /* phone.h: which part of the scene the picture shows */
static void rec_add(void)                                     /* once a step: every other picture, at the game's own size */
{
    static int odd; if ((odd ^= 1) || fw < 256 || fh < 200) return; uint16_t *o = rec.px[rec.at]; const int sx = fw * 65536 / 320; for (int y = 0; y < 240; y++) { const uint16_t *i = frame + y * fh / 240 * fw; if (fw == 320) memcpy(o + y * 320, i, 640); else for (int x = 0; x < 320; x++) o[y * 320 + x] = i[x * sx >> 16]; }
    if (phone) rec_view(rec.part[rec.at], 0); rec.at = (rec.at + 1) % RECS; if (rec.n < RECS) rec.n++;
}
static int preview(void)                                      /* before each drawing. 1 = there is a new picture to show */
{
    const int it = menu && menu_at < n_rows ? rows[menu_at] : -1, want = it >= O_LOOK && it <= O_SOFT && rec.n > 20; menu_low += ((want ? 1 : 0) - menu_low) * .2f;
    if (want && !previewing) { previewing = 1; rec.t = 0; rec.kw = fw; rec.kh = fh; rec.keep = malloc(fw * fh * 2); if (rec.keep) memcpy(rec.keep, frame, fw * fh * 2); if (phone) rec_view(rec.view, 2); }
    if (!want) { if (previewing) { previewing = 0; if (rec.keep) { fw = rec.kw; fh = rec.kh; memcpy(frame, rec.keep, fw * fh * 2); free(rec.keep); rec.keep = 0; fresh = 1; } if (phone) rec_view(rec.view, 1); } return 0; }
    const int k = rec.t++ / 2 % rec.n, i = (rec.at - rec.n + k + RECS) % RECS; memcpy(frame, rec.px[i], sizeof rec.px[i]); fw = 320; fh = 240; fresh = 1; if (phone) rec_view(rec.part[i], 1);
    if (it == O_REACT && O[O_REACT].v && rec.t % 75 == 20) { flash = .4f; shock(1.4f); } return 1;
}
static void draw_text(void)
{
    vw = 640; vh = 480; if (phone) { vw = uw_(); vh = uh_(); }
    gUseProgram(pr_txt); bind(0, tex_font); gEnable(GL_BLEND); gBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); char s[96]; if (phone) { phone_text(); gDisable(GL_BLEND); return; }
    if (menu && over) over_draw();
    else if (menu) {
        const float py = 10 + (previewing ? 268 * clampf(menu_low * 1.05f, 0, 1) : 0), y0 = previewing ? py + 12 : 46; box(60, py, 520, 470 - py, .01f, .01f, .06f, .86f); box(60, py, 520, 3, .2f, 1, .5f, 1);
        if (previewing) goto rows; text(80, 18, page < 0 ? "Tx3 " VERSION : heads[page]); text_out(.3f, 1, .6f, 1); if (xa_off) { snprintf(s, sizeof s, "%s%s", mus_name, mus_mark ? " *" : ""); text(560 - strlen(s) * 10, 18, s); text_out(1, .8f, .3f, 1); }
        rows:; static int top; if (menu_at < top) top = menu_at; if (menu_at >= top + ROWS) top = menu_at - ROWS + 1; if (top > MENU_N - ROWS) top = MENU_N - ROWS; if (top < 0) top = 0;
        for (int k = top; k < top + ROWS && k < MENU_N; k++) { const int i = menu_row(k); float y = y0 + (k - top) * 21; if (y > 415) break; if (i >= HEAD) { y = y0 + 20 + (k - top) * 48; if (k == menu_at) box(66, y - 10, 508, 40, .15f, .3f, .9f, .8f); text(80, y, heads[i - HEAD]); text(540, y, ">"); text_out(1, .36f, .94f, 1); continue; } if (k == menu_at) box(66, y, 508, 20, .15f, .3f, .9f, .8f);
            text(80, y, i < O_N ? O[i].name : extra[i - O_N]);
            if (i == O_N) { snprintf(s, sizeof s, "< LEVEL %d >  %ld  x%d", best_at + 1, best_score[best_at], best_lives[best_at] ? best_lives[best_at] : 3); text(250, y, s); }
            if (i < O_N) { if (O[i].names) snprintf(s, sizeof s, "%s", O[i].names[O[i].v]); else if (!O[i].v) strcpy(s, "OFF"); else snprintf(s, sizeof s, "%d", O[i].v); text(400, y, s); }
            text_out(i >= O_N ? .5f : 1, 1, i >= O_N ? .7f : 1, k == menu_at ? 1 : .8f); }
        { const int it = menu_row(menu_at); text(80, 427, row_help(it)); text_out(1, .9f, .5f, 1); }
        if (top + ROWS < MENU_N) { text(540, 449, "more"); text_out(1, .8f, .3f, 1); }
        text(80, 449, "D-pad: change   A: choose   B: back"); text_out(.6f, .7f, 1, 1);
    }
    if (O[O_FPS].v && !menu) { snprintf(s, sizeof s, "%.0f FPS %.1fms", shown_fps, work_ms); text(490, 456, s); text_out(1, 1, .3f, .8f); }
    if (O[O_BULLET].v && !menu && playing_ && charge < 1) { box(270, 470, 100, 4, 1, 1, 1, .15f); box(270, 470, bt_left ? bt_left * 100 / 32.f : charge * 100, 4, .3f, .8f, 1, .7f); }
    if (toast_t > 0) { toast_t--; float w = strlen(toast) * 10; box(320 - w / 2 - 10, 428, w + 20, 26, 0, 0, 0, .7f * clampf(toast_t / 30.f, 0, 1)); text(320 - w / 2, 431, toast); text_out(1, 1, 1, clampf(toast_t / 30.f, 0, 1)); }
    gDisable(GL_BLEND);
}
static void events(void);
#include "phone.h"
#include "board.h"
static float uw_(void) { return uw; } static float uh_(void) { return SH / un; } static int phone_play(void) { return P1.digit; }
static int feeding, softer; static float feather;      /* 1 while a web is shown: the picture's edge is soft */
static void phone_set(GLuint p) { if (!phone) return; gUniform4f(U(p, "map"), map_[0], map_[1], map_[2], map_[3]); gUniform1f(U(p, "fade"), feather); gUniform1f(U(p, "wheel_on"), n_wheel(shown_lag) > 0 || n_huge(shown_lag) > 0 || spr(shown_lag).n > 0 || dim(shown_lag) || feeding); }
static void phone_asp(GLuint p, float x, float y) { if (phone) { gUniform2f(U(p, "asp"), x, y); gUniform2f(U(p, "mid"), gx(.5f), gy(.5f)); } }
/* What reaches past the edge of the game's picture: the coloured pattern everywhere, then rays and sparks only outside the picture, since they are in it already */
/* What the game does to its last picture, done to our whole screen: the last of what we drew past the edge, and the game's last picture over it. The part inside the picture is then wiped, as the game draws that itself */
static void feed_draw(int W, int H)
{
    const struct feed *f = &feed(shown_lag); const int old = F_WHEEL + wheel_now; wheel_now ^= 1; into(F_WHEEL + wheel_now); gClearColor(0, 0, 0, 1); gClear(GL_COLOR_BUFFER_BIT); if (!tex_game) return;
    static const int o[6] = { 0, 1, 2, 1, 3, 2 }; struct spv v[12]; for (int i = 0; i < 12; i++) { const int cx = o[i % 6] & 1, cy = o[i % 6] >> 1; const float x = i < 6 ? (cx * W - vox) / vsx : cx * 320, y = i < 6 ? (cy * H - voy) / vsy : cy * 240; const float *m = f->m; v[i] = (struct spv){ m[0] * x + m[1] * y + m[2], m[3] * x + m[4] * y + m[5], cx, cy, f->gain, f->gain, f->gain, 1, 1 }; }
    gUseProgram(pr_pic); gUniform4f(U(pr_pic, "fit"), 2 * vsx / W, 2 * vsy / H, 2 * vox / W - 1, 2 * voy / H - 1); gUniform1f(U(pr_pic, "bright"), 1); gDisable(GL_BLEND); gEnableVertexAttribArray(1); gEnableVertexAttribArray(2);
    gVertexAttribPointer(0, 4, GL_FLOAT, 0, sizeof *v, v); gVertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof *v, &v->r); gVertexAttribPointer(2, 2, GL_FLOAT, 0, sizeof *v, &v->f); if (feeding) { bind(0, fb[old].t); gDrawArrays(GL_TRIANGLES, 0, 6); } bind(0, tex_game); gDrawArrays(GL_TRIANGLES, 6, 6); gDisableVertexAttribArray(1); gDisableVertexAttribArray(2);
    const float kx = (float)fb[F_WHEEL].w / W, ky = (float)fb[F_WHEEL].h / H; const int x0 = (vox + (BX + 1) * vsx) * kx, y0 = (voy + (BY + 1) * vsy) * ky, x1 = (vox + (319 - BX) * vsx) * kx, y1 = (voy + (239 - BY) * vsy) * ky; if (x1 > x0 && y1 > y0) { gEnable(GL_SCISSOR_TEST); gScissor(x0, y0, x1 - x0, y1 - y0); gClear(GL_COLOR_BUFFER_BIT); gDisable(GL_SCISSOR_TEST); }
}
/* Shapes past the edge, in the order the game sent them, so that what is in front hides what is behind: plain ones (from corner w to n) and ones with a picture */
static void past_draw(int w, int n, float a, float b, float c, float d)
{
    const struct sprites *S = &spr(shown_lag); int s = 0; while (w < n || s < S->n) {
        const int to = s < S->n && S->at[s] < n ? S->at[s] : n; if (to > w) { gUseProgram(pr_wheel); gEnable(GL_BLEND); gBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); gEnableVertexAttribArray(1); gVertexAttribPointer(0, 2, GL_FLOAT, 0, 24, wheel(shown_lag)); gVertexAttribPointer(1, 4, GL_FLOAT, 0, 24, &wheel(shown_lag)[0][2]); gDrawArrays(GL_TRIANGLES, w, to - w); w = to; }
        int e = s; while (e < S->n && (S->at[e] <= w || w >= n)) e++; sprites_part(S, s, e, a, b, c, d, 1); s = e; }
}
static void wheel_draw(int W, int H)
{
    const int next = show_new; show_new = 0; if (!next && !previewing && (feed(shown_lag).on || dim(shown_lag))) return;      /* the same picture still: what the game did to the last one is done once */
    if (feed(shown_lag).on && !previewing) { feed_draw(W, H); feeding = 1; return; } if (feeding && !feed(shown_lag).any && !previewing) return; feeding = 0; softer = feed(shown_lag).any ? feed(shown_lag).soft : softer;      /* a step in which the game drew nothing changes nothing */
    const int n = n_wheel(shown_lag), m = n_mesh(shown_lag), old = F_WHEEL + wheel_now; const uint32_t dm = dim(shown_lag); static int lit; const int big = n_huge(shown_lag); if (!n && !dm && !big && !spr(shown_lag).n) { lit = 0; return; } wheel_now ^= 1; into(F_WHEEL + wheel_now); const float kx = (float)fb[F_WHEEL].w / W, ky = (float)fb[F_WHEEL].h / H; gClearColor(0, 0, 0, 1); gClear(GL_COLOR_BUFFER_BIT);
    if (dm && lit) { gUseProgram(pr_copy); bind(0, fb[old].t); gUniform2f(U(pr_copy, "flip"), 0, 0); gUniform4f(U(pr_copy, "col"), (dm & 255) / 128.f, (dm >> 8 & 255) / 128.f, (dm >> 16 & 255) / 128.f, 1); quad(); } lit = 1; const float fx = 2 * vsx / W, fy = 2 * vsy / H, fz = 2 * vox / W - 1, fw_ = 2 * voy / H - 1;
    gUseProgram(pr_wheel); gUniform4f(U(pr_wheel, "fit"), 2 * vsx / W, 2 * vsy / H, 2 * vox / W - 1, 2 * voy / H - 1); gEnable(GL_BLEND); gBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); gEnableVertexAttribArray(1); gVertexAttribPointer(0, 2, GL_FLOAT, 0, 24, wheel(shown_lag)); gVertexAttribPointer(1, 4, GL_FLOAT, 0, 24, &wheel(shown_lag)[0][2]);
    if (m) gDrawArrays(GL_TRIANGLES, 0, m);
    if (n > m || spr(shown_lag).n) { const float ix = feather > 0 ? BX + 1 : 0, iy = feather > 0 ? BY + 1 : 0; const int x0 = (vox + ix * vsx) * kx + 2, x1 = (vox + (320 - ix) * vsx) * kx - 3, y0 = (voy + iy * vsy) * ky + 2, y1 = (voy + (240 - iy) * vsy) * ky - 3, w = fb[F_WHEEL].w, h = fb[F_WHEEL].h; const int r[4][4] = { { 0, 0, w, y0 }, { 0, y1, w, h - y1 }, { 0, y0, x0, y1 - y0 }, { x1, y0, w - x1, y1 - y0 } };
        if (m || !lift) { gEnable(GL_SCISSOR_TEST); for (int i = 0; i < 4; i++) if (r[i][2] > 0 && r[i][3] > 0) { gScissor(r[i][0], r[i][1], r[i][2], r[i][3]); past_draw(m, n, fx, fy, fz, fw_); } gDisable(GL_SCISSOR_TEST); }
        else { past_draw(m, n, fx, fy, fz, fw_); if (x1 > x0 && y1 > y0) { gEnable(GL_SCISSOR_TEST); gScissor(x0, y0, x1 - x0, y1 - y0); gClear(GL_COLOR_BUFFER_BIT); gDisable(GL_SCISSOR_TEST); gEnable(GL_BLEND); } } }
    if (big) { gUseProgram(pr_wheel); gBlendFunc(GL_ONE, GL_ONE); gEnableVertexAttribArray(1); gVertexAttribPointer(0, 2, GL_FLOAT, 0, 20, huge(shown_lag)); gVertexAttribPointer(1, 3, GL_FLOAT, 0, 20, &huge(shown_lag)[0][2]); gDrawArrays(GL_TRIANGLES, 0, big); }
    gDisableVertexAttribArray(1); gDisable(GL_BLEND);
}
static void hue_matrix(float a, float *m) { float c = cosf(a), s = sinf(a), k = (1 - c) / 3, q = s * .57735f; float t[9] = { c + k, k + q, k - q, k - q, c + k, k + q, k + q, k - q, c + k }; memcpy(m, t, sizeof t); }
static void draw(int stepped)
{
    static int cur; static float t, hue; int tr = no_trails ? 0 : O[O_TRAILS].v, gl = O[O_GLOW].v, bk = O[O_BACK].v, so = tr && gl ? O[O_SOFT].v : 0; const float soft = so * .1f * ingame; gDisable(GL_BLEND);
    int W, H; SDL_GL_GetDrawableSize(win, &W, &H); static int lw, lh; float cx = .5f, cy = .55f, wx = wave_x, wy = wave_y; const float ax = (float)W / (H ? H : 1), ls = W < H ? W : H;
    if (phone) { SW = W; SH = H; if (W != lw || H != lh || !fb[0].t) { lw = W; lh = H; const float k = 288 / ls; targets((int)(W * k) & ~3, (int)(H * k) & ~3); view_snap = 1; } view_size(); view(stepped); cx = gx(.5f); cy = gy(.5f); wx = cx; wy = cy; if (stepped) { if (previewing) { memset(n_, 0, sizeof n_); memset(m_, 0, sizeof m_); memset(h_, 0, sizeof h_); memset(dim_, 0, sizeof dim_); for (int i = 0; i < 3; i++) spr_[i].n = 0; } feather = clampf(feather + (lift || feeding || softer ? .1f : -.1f), 0, 1); wheel_draw(W, H); } bind(6, fb[F_WHEEL + wheel_now].t); }
    if (fresh) { bind(0, tex_game); if (!tex_game || tw != fw || th != fh) { tex_game = tex_game ? tex_game : texture(fw, fh, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, frame, 1); gTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, fw, fh, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, frame); tw = fw; th = fh; }
        else gTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, fw, fh, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, frame); fresh = 0; }
    if (stepped) {
        t += 1 / 60.f; hue += .0007f; bassavg += (bass - bassavg) * .02f; float b = xa_off ? mus_beat : clampf((bass / (bassavg + .004f) - .9f) * .9f, 0, 1); mus_beat = 0; beat = b > beat ? b : beat * .90f; wave_r += .028f; wave_a *= .965f; flash *= .92f; kick *= .88f;
        if (tr) { int o = cur; cur ^= 1; into(cur); const GLuint pt = pr_trail[so > 0]; gUseProgram(pt); gUniform1f(U(pt, "soft"), soft); bind(0, tex_game); bind(5, fb[o].t); float m[9]; hue_matrix(O[O_COLOUR].v * .035f, m); float an = O[O_ZOOM].v > 5 ? sinf(t * .4f) * (O[O_ZOOM].v - 5) * .004f : 0;
            phone_set(pt); phone_asp(pt, ax, 1); gUniform4f(U(pt, "z"), 1 - O[O_ZOOM].v * .0035f - beat * .004f * (O[O_ZOOM].v > 0), an, cx, cy); gUniformMatrix3fv(U(pt, "hue"), 1, 0, m); gUniform1f(U(pt, "keep"), .60f + tr * .034f); quad(); }
    }
    if (gl) {
        into(F_G0); gUseProgram(pr_bright); bind(0, tex_game); phone_set(pr_bright); gUniform2f(U(pr_bright, "px"), 1.f / fb[0].w, 1.f / fb[0].h); quad();
        gUseProgram(pr_blur); GLint px_ = U(pr_blur, "px"); into(F_G1); bind(0, fb[F_G0].t); gUniform2f(px_, 1.f / fb[F_G0].w, 0); quad(); into(F_G0); bind(0, fb[F_G1].t); gUniform2f(px_, 0, 1.f / fb[F_G0].h); quad();
        static int even; even ^= 1; if (phone || even) { into(F_W1); bind(0, fb[F_G0].t); gUniform2f(px_, 1.f / fb[F_W0].w, 0); quad(); into(F_W0); bind(0, fb[F_W1].t); gUniform2f(px_, 0, 1.f / fb[F_W0].h); quad(); }                 /* the widest glow and the backdrop move slowly: every other picture will do */
    }
    static int odd; odd ^= 1; if (bk && ingame > .02f && (phone || odd)) { into(F_BACK); gUseProgram(pr_back); phone_asp(pr_back, W / ls * 1.1f, H / ls * 1.1f); gUniform1f(U(pr_back, "t"), fmodf(t, 628.318f)); gUniform1f(U(pr_back, "beat"), beat); gUniform1f(U(pr_back, "h"), fmodf(hue + level * .13f, 1)); gUniform1f(U(pr_back, "kind"), level % 5); quad(); }
    int h = H, w = H * 4 / 3; if (w > W) { w = W; h = W * 3 / 4; } if (phone) { w = W; h = H; }
    gBindFramebuffer(GL_FRAMEBUFFER, fb_scr); gViewport(0, 0, W, H); gClearColor(0, 0, 0, 1); gClear(GL_COLOR_BUFFER_BIT); gViewport((W - w) / 2, (H - h) / 2 + (phone ? 0 : (int)(h * .2f * menu_low)), w, h);
    int wv = wave_r < 1.6f && wave_a > .02f; GLuint p = pr_mix[wv | (O[O_SCAN].v ? 2 : 0) | (so ? 4 : 0)]; gUseProgram(p); gUniform2f(U(p, "flip"), 1, 0); phone_set(p); phone_asp(p, ax, 1);
    bind(1, fb[cur].t); bind(2, fb[F_G0].t); bind(3, fb[F_W0].t); bind(4, fb[F_BACK].t); bind(0, tex_game);
    float gk = gl * .085f * (.35f + .65f * ingame) * (1 + kick + beat * .35f * (bk > 0)); gUniform4f(U(p, "amt"), tr ? ingame * (.45f + tr * .04f) : 0, gl ? gk : 0, gl ? gk * .8f : 0, bk ? bk * .055f * ingame : 0);
    gUniform4f(U(p, "fx"), flash, kick * .25f, O[O_SCAN].v * .12f, fw > 400 ? 1 : 0); gUniform4f(U(p, "wave"), wx, wy, wave_r, wave_a); gUniform2f(U(p, "res"), fw, fh); gUniform1f(U(p, "soft"), soft); gUniform1f(U(p, "slow"), clampf((1 - slow) * 1.8f, 0, 1)); quad();
    gViewport((W - w) / 2, (H - h) / 2, w, h); draw_text();
}

/* ---------------------------------------------------------------- menu */
static int rechoose;
static void rate_tune(int good)
{
    if (!xa_off) { say("Only for the generated music"); return; } if (good && mus_mark) { say("Already marked good"); return; }
    mus_rate(good); say(good ? "Good: it will come back, and more like it" : "Bad: skipped, fewer like it from now on");
}
static void menu_do(int b)
{
    if (over) { over_key(b); return; }
    if (b == B_UP) menu_at = (menu_at + MENU_N - 1) % MENU_N; if (b == B_DOWN) menu_at = (menu_at + 1) % MENU_N;
    if (b == B_SOUTH && page >= 0) { page_go(-1); return; } if (b == B_SOUTH || b == B_START) { menu = 0; cfg_save(); }
    const int it = menu_row(menu_at); int d = b == B_LEFT ? -1 : b == B_RIGHT || b == B_EAST ? 1 : 0;
    if (it >= HEAD) { if (d > 0) page_go(it - HEAD); return; }
    if (it == O_N && (b == B_LEFT || b == B_RIGHT)) best_at = (best_at + d + best_top + 1) % (best_top + 1);
    if (d && it < O_N) { struct opt *o = &O[it]; int n = o->max + 1; if (it == O_LOOK) use_look((o->v + d + n) % n); else { o->v = o->names ? (o->v + d + n) % n : o->v + d < 0 ? 0 : o->v + d > o->max ? o->max : o->v + d; if (it >= O_TRAILS && it <= O_SOFT) O[O_LOOK].v = CUSTOM; } if (it == O_SHARP) opts_dirty = 1; if (it == O_TURN || it == O_PAD) { if (it == O_PAD && O[O_PAD].v) O[O_TURN].v = 0; if (it == O_TURN && O[O_TURN].v) O[O_PAD].v = 0; java_do("orient", 1, O[O_TURN].v); view_snap = 1; } }
    if (b == B_EAST && (it == O_N + 1 || it == O_N + 2)) { rate_tune(it == O_N + 1); return; }
    if (b == B_EAST && it == O_N + 9) {                       /* the menu stays open. A handheld has no web browser, so there it is only an address to read */
#ifdef __ANDROID__
        cfg_save(); if (SDL_OpenURL("https://" WEBSITE)) say("No web browser found");
#endif
        return;
    }
    if (b == B_EAST && it >= O_N + 10) { if (it == O_N + 12) update_go(); else over_open(it == O_N + 10 ? OV_BOARD : OV_NICK); return; }
    if (b == B_EAST && it >= O_N) { menu = 0; cfg_save(); switch (it - O_N) { case 0: restart_best(best_at); break; case 3: state_save("save/place.state"); say("Place saved"); break; case 4: if (state_load("save/place.state")) { run_end(1); say("Back to your saved place"); } else say("Nothing saved yet"); lives = -1; break; case 5: K.reset(); started = 0; lives = -1; skipping = 2400; break; case 6: quit = 1; break; case 7: tilt_centre(); say("Tilt centred"); break; case 8: rechoose = 1; quit = 1; } }
}
static void button(int raw, int down)
{
    if (raw < 0) return; int b = place(raw); if (held[b] == down) return; held[b] = down;
    if (b == B_SEL) { if (down) sel_combo = 0; else if (!sel_combo) { if (phone && menu && over) { over = 0; return; } if (phone && menu && page >= 0) { page_go(-1); return; } menu = !menu; if (!menu) cfg_save(); } return; }
    if (down && held[B_SEL]) { sel_combo = 1; if (b == B_START) quit = 1; if (b == B_UP) rate_tune(1); if (b == B_DOWN) rate_tune(0); if (b == B_R1 || b == B_L1) { use_look((O[O_LOOK].v % CUSTOM + (b == B_R1 ? 1 : CUSTOM - 1)) % CUSTOM); char s[40]; snprintf(s, sizeof s, "Look: %s", looks[O[O_LOOK].v]); say(s); cfg_save(); } return; }
    if (down && menu) menu_do(b);
}
static int gc_btn(int b) { switch (b) { case SDL_CONTROLLER_BUTTON_DPAD_UP: return B_UP; case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return B_DOWN; case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return B_LEFT; case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return B_RIGHT;
    case SDL_CONTROLLER_BUTTON_A: return B_SOUTH; case SDL_CONTROLLER_BUTTON_B: return B_EAST; case SDL_CONTROLLER_BUTTON_X: return B_WEST; case SDL_CONTROLLER_BUTTON_Y: return B_NORTH; case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return B_L1; case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return B_R1;
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return B_L3; case SDL_CONTROLLER_BUTTON_BACK: return B_SEL; case SDL_CONTROLLER_BUTTON_START: return B_START; } return -1; }
static int js_btn(int b) { static const int m[] = { B_SOUTH, B_EAST, B_NORTH, B_WEST, B_L1, B_R1, B_L2, B_R2, B_UP, B_DOWN, B_LEFT, B_RIGHT, B_SEL, B_START }; return b < COUNT(m) ? m[b] : -1; }
static int key_btn(int k) { switch (k) { case SDLK_UP: return B_UP; case SDLK_DOWN: return B_DOWN; case SDLK_LEFT: return B_LEFT; case SDLK_RIGHT: return B_RIGHT; case SDLK_z: return B_SOUTH; case SDLK_x: return B_EAST; case SDLK_a: return B_WEST; case SDLK_s: return B_NORTH; case SDLK_q: return B_L1; case SDLK_w: return B_R1; case SDLK_BACKSPACE: case SDLK_AC_BACK: return B_SEL; case SDLK_RETURN: return B_START; } return -1; }
static int loaded, pad_auto;
static void events(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) switch (e.type) {
        case SDL_QUIT: quit = 1; break;
        case SDL_FINGERDOWN: case SDL_FINGERMOTION: case SDL_FINGERUP: if (phone) touch(e.type == SDL_FINGERDOWN ? 0 : e.type == SDL_FINGERMOTION ? 1 : 2, e.tfinger.fingerId, e.tfinger.x, e.tfinger.y); break;
        case SDL_SENSORUPDATE: if (phone) tilt_in(e.sensor.data); break;
        case SDL_RENDER_DEVICE_RESET: ctx = SDL_GL_GetCurrentContext(); gl_things(); view_snap = 1; break;
        case SDL_APP_WILLENTERBACKGROUND: if (phone) { for (int i = 0; i < 5; i++) F[i].on = 0; memset(held, 0, sizeof held); if (loaded) { if (!skipping) menu = 1; cfg_save(); if (O[O_RESUME].v && started) state_save("save/resume.state"); run_save(); card_save(); } } break;      /* Android may close us without another word: save now */
        case SDL_CONTROLLERDEVICEREMOVED: if (gc && e.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gc))) { SDL_GameControllerClose(gc); gc = 0; memset(held, 0, sizeof held); axis[0] = axis[1] = axis[2] = axis[3] = 0; if (pad_auto) { pad_auto = 0; O[O_PAD].v = 0; view_snap = 1; } if (phone && loaded) menu = 1; } break;
        case SDL_CONTROLLERDEVICEADDED: case SDL_JOYDEVICEADDED: { int i = e.jdevice.which; if (SDL_IsGameController(i)) { if (!gc && (gc = SDL_GameControllerOpen(i))) { const char *nm = SDL_GameControllerName(gc); printf("controller: %s\n", nm); if (phone && nm && strcasestr(nm, "flippad") && !O[O_PAD].v) { pad_auto = 1; O[O_PAD].v = 1; O[O_TURN].v = 0; java_do("orient", 1, 0); view_snap = 1; say("FlipPad found"); } } } else if (!js && (js = SDL_JoystickOpen(i))) printf("joystick without a mapping: %s\n", SDL_JoystickName(js)); break; }
        case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP: button(gc_btn(e.cbutton.button), e.type == SDL_CONTROLLERBUTTONDOWN); break;
        case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP: if (!gc) button(js_btn(e.jbutton.button), e.type == SDL_JOYBUTTONDOWN); break;
        case SDL_CONTROLLERAXISMOTION: { float v = e.caxis.value / 32767.f; if (e.caxis.axis < 4) axis[e.caxis.axis] = v; else if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) button(B_L2, v > .4f); else if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) button(B_R2, v > .4f); break; }
        case SDL_JOYAXISMOTION: if (!gc && e.jaxis.axis < 4) axis[e.jaxis.axis] = e.jaxis.value / 32767.f; break;
        case SDL_KEYDOWN: case SDL_KEYUP: if (!e.key.repeat) button(key_btn(e.key.keysym.sym), e.type == SDL_KEYDOWN); break;
    }
}

/* ---------------------------------------------------------------- start up */
static int find_in(const char *dir, char *out, size_t n)
{
    static const char *ext[] = { ".chd", ".cue", ".pbp", ".bin", ".img", ".iso" }; if (phone && strcmp(dir, "game")) return 0; DIR *d = opendir(dir); if (!d) return 0; struct dirent *e; int best = 99;
    while ((e = readdir(d))) { const char *s = e->d_name; if ((!phone && !strcasestr(s, "tempest")) || s[0] == '.') continue; const char *x = strrchr(s, '.'); if (!x) continue; for (int i = 0; i < COUNT(ext); i++) if (!strcasecmp(x, ext[i]) && i < best) { best = i; snprintf(out, n, "%s/%s", dir, s); } }
    closedir(d); return best < 99;
}
static int find_game(char *out, size_t n)
{
    const char *d[] = { "game", "../../psx", "/userdata/roms/psx", "/roms/psx", "/roms2/psx", "/storage/roms/psx", "/mnt/mmc/ROMS/PS" };
    for (int i = 0; i < COUNT(d); i++) if (find_in(d[i], out, n)) return 1;
    DIR *p = opendir("../../psx"); if (!p) p = opendir("/userdata/roms/psx"); if (!p) return 0; struct dirent *e; char s[512]; int ok = 0;       /* one folder down too */
    while (!ok && (e = readdir(p))) if (strcasestr(e->d_name, "tempest")) { snprintf(s, sizeof s, "../../psx/%s", e->d_name); ok = find_in(s, out, n); if (!ok) { snprintf(s, sizeof s, "/userdata/roms/psx/%s", e->d_name); ok = find_in(s, out, n); } } closedir(p); return ok;
}
static int core_load(const char *game)
{
#ifdef __ANDROID__
    const char *core = "libretro.so";
#else
    const char *core = "./core.so";
#endif
    if (!(K.h = dlopen(core, RTLD_NOW))) { printf("emulator: %s\n", dlerror()); return 0; }
#define S(f, n) if (!(*(void **)&K.f = dlsym(K.h, "retro_" n))) { printf("emulator: no retro_" n "\n"); return 0; }
    S(init, "init") S(deinit, "deinit") S(run, "run") S(reset, "reset") S(unload, "unload_game") S(load, "load_game") S(port, "set_controller_port_device") S(ssize, "serialize_size") S(ser, "serialize") S(unser, "unserialize") S(mem, "get_memory_data") S(msize, "get_memory_size")
    S(av, "get_system_av_info") S(env, "set_environment") S(vid, "set_video_refresh") S(as, "set_audio_sample") S(ab, "set_audio_sample_batch") S(ip, "set_input_poll") S(is, "set_input_state")
    if (phone && (core_prims = dlsym(K.h, "retro_x3_prims"))) { void (**s)(int, int) = dlsym(K.h, "retro_x3_show"); *core_prims = prims; if (s) *s = show; } else if (phone) printf("this core cannot show its shapes\n");
    K.env(env_cb); K.vid(video_cb); K.as(sample_cb); K.ab(audio_cb); K.ip(poll_cb); K.is(input_cb); K.init(); struct retro_game_info g = { .path = game };
    if (!K.load(&g)) { printf("the emulator could not open %s\n", game); return 0; }
    K.port(0, RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG, 2)); struct retro_system_av_info av; K.av(&av); rate = (int)av.timing.sample_rate; printf("game: %s, %.3f fps, sound %d Hz\n", game, av.timing.fps, rate); return 1;
}
static void message(const char *a, const char *b, const char *c)       /* a screen that says what is wrong, instead of just closing */
{
    for (int i = 0; i < 1200 && !quit; i++) { events(); for (int k = 0; k < B_N; k++) if (held[k]) quit = 1; menu = 0; vw = 640; vh = 480; gBindFramebuffer(GL_FRAMEBUFFER, fb_scr); int W, H; SDL_GL_GetDrawableSize(win, &W, &H); gViewport(0, 0, W, H); gClearColor(.02f, 0, .08f, 1); gClear(GL_COLOR_BUFFER_BIT);
        gUseProgram(pr_txt); bind(0, tex_font); gEnable(GL_BLEND); gBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); text(40, 160, a); text_out(.3f, 1, .6f, 1); text(40, 200, b); text(40, 225, c); text(40, 300, "Press any button to close"); text_out(1, 1, 1, 1); SDL_GL_SwapWindow(win); SDL_Delay(15); }
}
static void shot(const char *f) { int W, H; SDL_GL_GetDrawableSize(win, &W, &H); uint8_t *b = malloc(W * H * 4); gBindFramebuffer(GL_FRAMEBUFFER, fb_scr); gReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, b); FILE *o = fopen(f, "wb"); fprintf(o, "P6 %d %d 255\n", W, H); for (int y = H - 1; y >= 0; y--) for (int x = 0; x < W; x++) fwrite(b + (y * W + x) * 4, 1, 3, o); fclose(o); free(b); }

/* For testing on a PC: X3_TEST=frames plays by itself, with a picture in shots/ every X3_EVERY frames */
static void test_play(int f) { testing = 1; test_pad = 0; test_lx = 0; if (f < 900) return; if (f < 1900) { if (f % 60 < 6) test_pad = 1; else if (f < 1500 && f % 60 >= 30 && f % 60 < 36) test_pad = 8; return; }
    if (f % 8 < 6) test_pad |= 1; test_lx = f / 45 % 4 < 2 ? 5200 : -5200; if (f % 700 < 4) test_pad |= 2; }

/* X3_SCRIPT=file plays fingers and tilting on a PC. Lines: frame down|move|up finger x y (0..1) / frame tilt degrees / frame shot name / frame key n / frame keyup n / frame size w h / frame quit */
/* The right stick, for the music. Few handheld sticks rest exactly in the middle, and to the right means "take out the bass": so wherever it
   has stayed still for two seconds counts as its middle, and small pushes do nothing. */
static float bend(int k)
{
    static float rest[2], last[2]; static int still[2]; const float v = axis[2 + k]; if (fabsf(v - last[k]) > .03f) { last[k] = v; still[k] = 0; } else if (++still[k] == 120 && fabsf(v) < .6f) rest[k] = v;
    const float d = v - rest[k], m = fabsf(d); return m < .25f ? 0 : (d < 0 ? -1 : 1) * clampf((m - .25f) / .6f, 0, 1);
}
static void script(int f)
{
    static struct { int f, a, b; float x, y; char w[12], n[40]; } L[400]; static int n = -1; if (n < 0) { n = 0; FILE *i = fopen(getenv("X3_SCRIPT"), "r"); char s[200]; while (i && fgets(s, sizeof s, i) && n < 400) { char r[100] = ""; if (sscanf(s, "%d %11s %99[^\n]", &L[n].f, L[n].w, r) < 2) continue; if (!strcmp(L[n].w, "shot")) snprintf(L[n].n, 40, "%s", r); else sscanf(r, "%f %f %f", (float *)&L[n].a, &L[n].x, &L[n].y); L[n].b = 0; n++; } if (i) fclose(i); testing = 0; }
    static int tick; tick++; for (int k = 0; k < n; k++) { if (L[k].b || (f < L[k].f && tick < L[k].f)) continue; if (k && !L[k - 1].b) break; L[k].b = 1; float v; memcpy(&v, &L[k].a, 4); SDL_Event e = { 0 };
        if (!strcmp(L[k].w, "shot")) { char s[80]; snprintf(s, sizeof s, "shots/%s.ppm", L[k].n); draw(0); shot(s); }
        else if (!strcmp(L[k].w, "tilt")) { const float g[3] = { -9.8f * sinf(v * .01745f), 9.8f * cosf(v * .01745f) * .7f, 9.8f * cosf(v * .01745f) * .7f }; for (int i = 0; i < 12; i++) tilt_in(g); }
        else if (!strcmp(L[k].w, "key")) button((int)v, 1); else if (!strcmp(L[k].w, "keyup")) button((int)v, 0); else if (!strcmp(L[k].w, "quit")) quit = 1; else if (!strcmp(L[k].w, "size")) SDL_SetWindowSize(win, (int)v, (int)L[k].x);
        else { e.type = L[k].w[0] == 'd' ? SDL_FINGERDOWN : L[k].w[0] == 'm' ? SDL_FINGERMOTION : SDL_FINGERUP; e.tfinger.fingerId = (int)v; e.tfinger.x = L[k].x; e.tfinger.y = L[k].y; SDL_PushEvent(&e); } }
}
/* Straight to the main menu: run the game as fast as it will go, pressing START, with our own screen in front and the sound off */
static int skip_films(int f)
{
    const Uint64 until = SDL_GetPerformanceCounter() + SDL_GetPerformanceFrequency() / (phone ? 70 : 14); int n = 0; static int extra; static Uint32 since; if (skipping == 2400) since = SDL_GetTicks(); if (SDL_GetTicks() - since > 15000) skipping = 0;      /* a slow machine, or another disc: let it start as it likes */
    while (skipping > 0 && SDL_GetPerformanceCounter() < until) { auto_on = 1; auto_pad = !started && (f + n) % 8 < 4 ? 8 : 0; if (phone) prims_start(); K.run(); if (phone) prims_end(); watch(); SDL_AtomicSet(&wr, SDL_AtomicGet(&rd)); n++; skipping--; if (!started) extra = 0; else if (++extra > 24) { skipping = 0; extra = 0; } }
    if (skipping <= 0) { auto_on = 0; view_snap = 1; if (!phone) say("SELECT for the menu"); }
    SDL_GL_GetDrawableSize(win, &SW, &SH); if (phone) { view_size(); vw = uw; vh = SH / un; } else { vw = 640; vh = 480; } const float x = vw / 2, y = phone ? uh * .42f : 200, z = phone ? 2.4f : 2;
    gBindFramebuffer(GL_FRAMEBUFFER, fb_scr); gViewport(0, 0, SW, SH); gClearColor(0, 0, .03f, 1); gClear(GL_COLOR_BUFFER_BIT); gUseProgram(pr_txt); bind(0, tex_font); gEnable(GL_BLEND); gBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    centre(x, y, z, "Tx3"); text_out(.3f, 1, .6f, 1); const float w = 200, k = clampf(1 - (skipping - 1640) / 760.f, 0, 1); box(x - w / 2, y + 70, w, 4, 1, 1, 1, .15f); box(x - w / 2, y + 70, started ? w : w * k, 4, .3f, .8f, 1, .9f); gDisable(GL_BLEND); return n;
}
/* The game on a processor core of its own. On an R36S, showing a picture means waiting some 11 ms for the graphics chip and for the screen's
   picture to be turned round. So the next step of the game runs during that wait, and only then: the rest of the program never works on the
   same things at the same time. It shows each picture one refresh later, and has twice the time to make it. */
static struct { SDL_Thread *t; SDL_sem *go, *done; int n, f, tests, busy, end; double ms; } W;
static void steps_run(int n, int f, int tests)
{
    for (int i = 0; i < n; i++, f++) { if (tests && !getenv("X3_SCRIPT")) test_play(f); before_step(); if (phone) { thumb(); prims_start(); } K.run(); if (phone) { prims_end(); static int wn; wn = P1.words > 2 ? wn + 1 : 0; whole = wn > 3; } watch(); if (phone) hap_send(); }
}
static int worker(void *u) { (void)u; while (SDL_SemWait(W.go) == 0 && !W.end) { const Uint64 a = SDL_GetPerformanceCounter(); steps_run(W.n, W.f, W.tests); W.ms = (SDL_GetPerformanceCounter() - a) * 1e3 / SDL_GetPerformanceFrequency(); SDL_SemPost(W.done); } return 0; }
static void worker_wait(void) { if (W.busy) { SDL_SemWait(W.done); W.busy = 0; } }
int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    setvbuf(stdout, 0, _IOLBF, 0); printf("Tx3 " VERSION "\n");
#ifdef __ANDROID__
    phone = 1; O[O_SHARP].v = 1; SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0"); SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1"); SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0"); SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
    phone_files(); O[O_FPS].v = 0;
#else
    if (getenv("X3_PHONE")) { phone = 1; O[O_FPS].v = 0; O[O_SHARP].v = 1; }
#endif
    rows_make(); mkdir("save", 0777); if (phone) mkdir("bios", 0777); cfg_load(); if (O[O_LOOK].v < CUSTOM) use_look(O[O_LOOK].v);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER)) { printf("SDL: %s\n", SDL_GetError()); if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER)) return 1; }
    if (!gl_init()) return 1;
    if (phone) { java_do("orient", 1, O[O_TURN].v); tilt_open(); O[O_RUMBLE].name = "Controller rumble"; if (access("save/rechoose", F_OK) == 0) { remove("save/rechoose"); folder_clear("game"); } }
    char game[600]; if (phone) while (!quit && !find_game(game, sizeof game)) if (!phone_setup()) break;
    if (phone && quit) { SDL_Quit(); return 0; }
    if (!find_game(game, sizeof game)) { message("TEMPEST X3 DISC NOT FOUND", "Put your disc image (.chd, or .cue and .bin)", "in the x3wrapper/game folder or roms/psx."); return 1; }
    board_load(); nick_welcome(); if (quit) { SDL_Quit(); return 0; }
    if (!core_load(game)) { if (phone) { folder_clear("game"); message("THE GAME WOULD NOT START", "That disc image did not work.", "Open the app again and choose another."); SDL_Quit(); return 1; } message("THE GAME WOULD NOT START", "See log.txt in the x3wrapper folder.", ""); return 1; }
    loaded = 1;
    best_load(); card_load(); if (!mus_start("music")) printf("music: files missing in the music folder; the game's own is used\n");
    SDL_AudioSpec want = { .freq = rate, .format = AUDIO_S16SYS, .channels = 2, .samples = 512, .callback = sdl_audio }, got; adev = SDL_OpenAudioDevice(0, 0, &want, &got, 0); if (!adev) printf("sound: %s\n", SDL_GetError());
    int tests = getenv("X3_TEST") ? atoi(getenv("X3_TEST")) : 0, every = getenv("X3_EVERY") ? atoi(getenv("X3_EVERY")) : 300, f = 0, nf = 0, ns = 0; double worst = 0, wsum = 0, esum = 0, dsum = 0, psum = 0; const double hz = SDL_GetPerformanceFrequency(); Uint64 t0 = SDL_GetPerformanceCounter(), t_log = t0; double nextf = t0;
    if (!tests && O[O_RESUME].v) { K.run(); K.run(); if (state_load("save/resume.state")) started = 1, say(phone ? "Welcome back" : "Welcome back - SELECT for the menu"); else skipping = 2400; if (phone && !skipping && O[O_RESUME].v && access("save/resume.state", F_OK) == 0) menu = 1; }
    run_load(!tests && O[O_RESUME].v && started);
    if (getenv("X3_LOAD")) { K.run(); K.run(); state_load(getenv("X3_LOAD")); }
    const int apart = !phone && (!tests || getenv("X3_APART")) && !getenv("X3_ONECORE") && (W.go = SDL_CreateSemaphore(0)) && (W.done = SDL_CreateSemaphore(0)) && (W.t = SDL_CreateThread(worker, "game", 0)); printf("the game runs %s\n", apart ? "on a core of its own" : "with the drawing");
    while (!quit) {
        if (getenv("X3_SCRIPT")) script(f); events(); net_step(); if (!menu) { over = 0; if (page >= 0 || menu_at) { page = -1; page_go(-1); } } if (phone) tilt(); Uint64 a = SDL_GetPerformanceCounter(); int steps = 0;
        if (getenv("X3_SKIP") && !f) skipping = 2400;
        if (skipping > 0) { const int o = f; menu = 0; f += skip_films(f); if (adev && o < 6 && f >= 6) SDL_PauseAudioDevice(adev, 0); SDL_GL_SwapWindow(win); if (!skipping) { printf("menu after %d steps, %.2f s\n", f, (SDL_GetPerformanceCounter() - t_log) / hz); t0 = SDL_GetPerformanceCounter(); nextf = t0; nf = ns = 0; } continue; }
        if (!menu) {
            /* one step per screen refresh; an extra one if the sound is running dry (slow drawing or a slow screen); none if it is too full (a fast screen) */
            int n = 1; if (adev && !tests) { if (fill() > 5200) n = 0; else if (fill() < 1100 && f > 30) n = 2; }
            /* bullet time: let the game step less often than the screen; the sound is slowed to match */
            static float acc; slow += ((bt_left > 0 ? .42f : 1) - slow) * .22f; if (slow > .985f) slow = 1; rate_now = slow; acc += slow; if (n == 1 && slow < 1) n = acc >= 1; if (acc >= 1) acc -= 1; if (acc > 1) acc = 0;
            mus_stick(O[O_BEND].v ? bend(0) : 0, O[O_BEND].v ? bend(1) : 0);
            if (!apart) { const Uint64 e = SDL_GetPerformanceCounter(); steps_run(n, f, tests); W.ms = (SDL_GetPerformanceCounter() - e) * 1000 / hz; } const int o = f; f += steps = n;
            if (adev && o < 6 && f >= 6) SDL_PauseAudioDevice(adev, 0);
            if (f % 600 == 599) card_save();
        }
        static int shown; const Uint64 d0 = SDL_GetPerformanceCounter(); ns += steps; { const int again = preview(); draw(again || (apart ? shown : steps) > 0); } shown = steps; const double dm = (SDL_GetPerformanceCounter() - d0) * 1000 / hz; dsum += dm;
        if (tests && getenv("X3_SAVE") && f == tests - 1) state_save(getenv("X3_SAVE"));
        if (tests && getenv("X3_BEST") && f == (tests < 800 ? tests / 2 : 300) && rs_step < 0) { best_at = best_top; restart_best(best_at); }
        if (tests && getenv("X3_MENU") && f == tests - 1) { menu = 1; const int from = atoi(getenv("X3_MENU")); for (int m = 0; m < 3; m++) { page_go(from + m); for (int i = 0; i < 90; i++) { SDL_Event e; while (SDL_PollEvent(&e)) {} const int a = preview(); draw(a); if (i < 89) SDL_GL_SwapWindow(win); } char s[40]; snprintf(s, sizeof s, "shots/menu%d.ppm", m); shot(s); } menu = 0; }
        if (tests && f % every == 0) { char s[64]; snprintf(s, sizeof s, "shots/%05d.ppm", f); shot(s); }
        if (tests && f >= tests) break;
        const Uint64 p0 = SDL_GetPerformanceCounter(); if (apart && steps) { W.n = steps; W.f = f - steps; W.tests = tests; W.busy = 1; SDL_SemPost(W.go); }
        SDL_GL_SwapWindow(win); psum += (SDL_GetPerformanceCounter() - p0) * 1000. / hz; worker_wait(); if (steps) esum += W.ms; { const double ms = dm + (steps ? W.ms : 0); wsum += ms; if (ms > worst) worst = ms; }
        if (!tests) { Uint64 now = SDL_GetPerformanceCounter(); nextf += hz / (adev ? 61 : 60); if (nextf < now - hz / 10) nextf = now; else if (now < nextf - hz / 500) SDL_Delay((Uint32)((nextf - now) * 1000 / hz)); }     /* only matters if the screen does not make us wait */
        nf++; Uint64 now = SDL_GetPerformanceCounter(); double el = (now - t0) / hz; if (el >= 1) { shown_fps = nf / el; work_ms = wsum / nf;
            /* keep 60: if we have had to skip drawing for four seconds running, drop the costliest option */
            static int late; late = !menu && !tests && f > 900 && nf < ns - 3 ? late + 1 : 0;
            if (late >= 4) { late = 0; if (O[O_SHARP].v) { O[O_SHARP].v = 0; opts_dirty = 1; say("Double resolution off, to keep 60 FPS"); } else if (O[O_TRAILS].v && !no_trails) { no_trails = 1; say("Trails off for now, to keep up"); } }
            if ((now - t_log) / hz > 10) { printf("%.1f fps, game steps %.1f/s, game %.1f ms + drawing %.1f ms, worst %.1f ms, screen %.1f ms, sound gaps %d, music %.0f%% gaps %d, look %d, x2 %d\n", shown_fps, ns / el, esum / nf, dsum / nf, worst, psum / nf, underruns, mus_cost, mus_gaps, O[O_LOOK].v, O[O_SHARP].v); worst = 0; t_log = now; } nf = ns = 0; wsum = esum = dsum = psum = 0; t0 = now; }
    }
    worker_wait(); if (W.t) { W.end = 1; SDL_SemPost(W.go); SDL_WaitThread(W.t, 0); }
    if (adev) SDL_CloseAudioDevice(adev); mus_stop(); if (jobt) SDL_WaitThread(jobt, 0); if (!tests) { cfg_save(); if (started) state_save("save/resume.state"); run_save(); } card_save(); if (rechoose) { remove("save/resume.state"); FILE *o = fopen("save/rechoose", "w"); if (o) fclose(o); } K.unload(); K.deinit(); SDL_Quit(); printf("bye\n"); return 0;
}

