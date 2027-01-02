/* The online leaderboard. Included by main.c.
 *
 *   1. board_step()  follows the score in the game's memory, notices when a game is over, and keeps its score until it is sent.
 *   2. net_step()    Android: sends it, and asks for the boards. Nothing is sent before the player has set a NICKNAME; then the name, the score
 *                    and the level, no more. A handheld seldom has a network, so there a QR code opens the page that sends the score.
 *   3. over_...      what the menu shows for it: the boards, the QR code, and the letters of the nickname.
 *
 * The server is server/worker.js. This is the leaderboard of Retro Console Pinball Lounge, made over for Tempest X.
 *
 * A game counts if it was Tempest X (not the disc's older Tempests), someone was playing (the game's own demo scores too), and it ran from its start:
 * a game gone on with from a saved place, or started with Restart Best, does not. Going on with "Resume where I left off" is fine. */
#include "qr.h"
#define BOARD_SITE "https://x3-scores.stdenys.workers.dev"
#define HANDS 10                                              /* so many presses or turns make it a player's game */

static char nick[11];                                         /* "" = nothing is sent */
static struct { long score; int level; } unsent;              /* the best score not sent yet */
static struct { long best; int level, hands, spoiled; } run;  /* the game being played */
static int run_low, run_out, run_done, board_told;

/* A name as the boards have it (clean in worker.js): capitals, digits, a few signs, 10 at most */
static void nick_clean(char *out, const char *in)
{
    int n = 0; for (; *in && n < 10; in++) { const char c = *in >= 'a' && *in <= 'z' ? *in - 32 : *in; if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '!' || c == '-' || (c == ' ' && n && out[n - 1] != ' ')) out[n++] = c; }
    while (n && out[n - 1] == ' ') n--; out[n] = 0;
}
static void nick_url(char *o) { const char *i = nick; while (*i) { *o++ = *i == ' ' ? '+' : *i; i++; } *o = 0; }
/* the check of a score (check in worker.js): FNV-1a. It only keeps a score from being changed by a slip */
static uint32_t score_check(void) { char s[64]; snprintf(s, sizeof s, "%s|%ld|%d|x3-wrapper", nick, unsent.score, unsent.level); return sum((const uint8_t *)s, strlen(s)); }

static void board_save(void) { snprintf(nick_row, sizeof nick_row, "NICKNAME: %s", nick[0] ? nick : "not set"); FILE *f = fopen("save/board.tmp", "w"); if (!f) return; fprintf(f, "name=%s\nunsent=%ld %d\n", nick, unsent.score, unsent.level); if (!fclose(f)) rename("save/board.tmp", "save/board.txt"); }
static void board_load(void)
{
    FILE *f = fopen("save/board.txt", "r"); char l[80]; if (!f) return;
    while (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; long s; int v; if (!strncmp(l, "name=", 5)) nick_clean(nick, l + 5); else if (sscanf(l, "unsent=%ld %d", &s, &v) == 2 && s > 0 && s <= 99999999 && v >= 1 && v <= 99) { unsent.score = s; unsent.level = v; } } fclose(f); snprintf(nick_row, sizeof nick_row, "NICKNAME: %s", nick[0] ? nick : "not set");
}

/* ---- 1. the game being played */
static Uint32 net_next;
static void run_count(void)                                   /* its score counts, if it is one. Once more if it goes up after all */
{
    if (run.best <= run_done || run.hands < HANDS || run.spoiled) return; run_done = run.best; if (testing || getenv("X3_TEST")) printf("game over: %ld points, level %d\n", run.best, run.level);
    if (run.best > unsent.score) { unsent.score = run.best; unsent.level = run.level; board_save(); } net_next = 0;
    if (!nick[0] && !board_told) { board_told = 1; say("Set a NICKNAME in the menu for the leaderboard"); }
}
static void run_end(int spoiled) { run_count(); memset(&run, 0, sizeof run); run.spoiled = spoiled; run_low = run_out = run_done = 0; }      /* spoiled: what comes next is not a game from its start */
/* The game being played is kept beside resume.state, and goes on with it */
static void run_save(void) { FILE *f = fopen("save/run.txt", "w"); if (!f) return; fprintf(f, "%ld %d %d %d\n", run.best, run.level, run.hands, run.spoiled); fclose(f); }
static void run_load(int resumed)
{
    FILE *f = fopen("save/run.txt", "r"); if (f) { if (fscanf(f, "%ld %d %d %d", &run.best, &run.level, &run.hands, &run.spoiled) != 4) memset(&run, 0, sizeof run); fclose(f); } else if (resumed) run.spoiled = 1;      /* (a game from before there was a leaderboard: who knows) */
    if (!resumed) { run_end(0); remove("save/run.txt"); }                                 /* it will not be gone on with, so it is over */
}
/* Once a step. playing: the claw is on the web. gone on: Restart Best is at work, and the memory is not to be trusted */
static void board_step(int playing, long score, int level, int lives, int ours, int gone_on)
{
    static long last; static int pad, tw; const int p = given_pad, t = given_twist / 1500, steady = score == last; last = score; if (gone_on) return;
    if (playing) {
        if (((p & ~pad && !(phone && O[O_AUTO].v)) || t != tw) && run.hands < 10000) run.hands++;
        if (steady && score > run.best && score <= 99999999) { run.best = score; run.level = level < 1 ? 1 : level > 99 ? 99 : level; } if (!ours) run.spoiled = 1;
        run_out = 0;
    } else if (run.best && lives <= 0 && ++run_out == 180) run_count();      /* no lives left, and three seconds have gone by */
    pad = p; tw = t;
    if (score < run.best || (run.spoiled && !score && !playing)) { if (++run_low == 30) run_end(0); } else run_low = 0;      /* back to 0: the title, or the next game */
}

/* ---- 2. the network. One thing at a time; the answer comes on a thread of Java's, and waits here until the main loop takes it */
static struct { int busy, want, look, status; long score; char text[2600]; SDL_atomic_t ready; } net;
static struct { char text[32]; SDL_atomic_t ready; } typed;
static char boards[2600]; static int over, tab; enum { OV_BOARD = 1, OV_NICK };
static int net_can(void) { return phone; }
#ifdef __ANDROID__
JNIEXPORT void JNICALL Java_com_znidz_x3wrapper_X3Activity_nativeNet(JNIEnv *e, jclass c, jint status, jbyteArray b) { (void)c; int n = (*e)->GetArrayLength(e, b); if (n > (int)sizeof net.text - 1) n = sizeof net.text - 1; (*e)->GetByteArrayRegion(e, b, 0, n, (jbyte *)net.text); net.text[n] = 0; net.status = status; SDL_AtomicSet(&net.ready, 1); }
JNIEXPORT void JNICALL Java_com_znidz_x3wrapper_X3Activity_nativeNick(JNIEnv *e, jclass c, jstring s) { (void)c; const char *t = (*e)->GetStringUTFChars(e, s, 0); if (!t) return; if (!SDL_AtomicGet(&typed.ready)) { snprintf(typed.text, sizeof typed.text, "%s", t); SDL_AtomicSet(&typed.ready, 1); } (*e)->ReleaseStringUTFChars(e, s, t); }
static int java_texts(const char *fn, const char *a, const char *b)
{
    JNIEnv *e = SDL_AndroidGetJNIEnv(); jobject o = SDL_AndroidGetActivity(); jclass c = (*e)->GetObjectClass(e, o); jmethodID m = (*e)->GetStaticMethodID(e, c, fn, "(Ljava/lang/String;Ljava/lang/String;)V"); int ok = 0;
    if (m) { jstring x = (*e)->NewStringUTF(e, a), y = (*e)->NewStringUTF(e, b); (*e)->CallStaticVoidMethod(e, c, m, x, y); (*e)->DeleteLocalRef(e, x); (*e)->DeleteLocalRef(e, y); ok = 1; }
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); ok = 0; } (*e)->DeleteLocalRef(e, c); (*e)->DeleteLocalRef(e, o); return ok;
}
#else                                                         /* on a PC, for tests: X3_NET is the address of "node server/try.mjs PORT", asked with curl */
static int java_texts(const char *fn, const char *a, const char *b)
{
    const char *at = getenv("X3_NET"); if (!at || strcmp(fn, "net")) return 0; char c[500]; snprintf(c, sizeof c, "curl -s -m 5 -w '\\n%%{http_code}' %s%s%s '%s%s'", *b ? "-d '" : "", b, *b ? "'" : "", at, a + strlen(BOARD_SITE));
    FILE *p = popen(c, "r"); if (!p) return 0; const size_t n = fread(net.text, 1, sizeof net.text - 1, p); pclose(p); net.text[n] = 0; char *s = strrchr(net.text, '\n'); net.status = s ? atoi(s + 1) : 0; if (s) *s = 0; SDL_AtomicSet(&net.ready, 1); return 1;
}
#endif
static void nick_set(const char *s) { nick_clean(nick, s); board_save(); net_next = 0; char t[60]; if (nick[0]) snprintf(t, sizeof t, "Your scores go to the leaderboard as %s", nick); else strcpy(t, "No nickname: no scores are sent"); say(t); }
static void net_answer(void)
{
    net.busy = 0; if (net.look) { snprintf(boards, sizeof boards, "%s", net.status == 200 && net.text[0] == '#' ? net.text : "?"); return; }
    int rank, all, today = 0; long best; const Uint32 now = SDL_GetTicks();
    if (net.status != 200 || sscanf(net.text, "%d %d %ld", &rank, &all, &best) != 3) { net_next = now + (net.status == 400 ? 3600000 : 60000); if (net.status == 400) { char s[80]; snprintf(s, sizeof s, "Leaderboard: %.50s", net.text); say(s); } return; }      /* 400: it will not be taken later either, except under another name */
    if (unsent.score == net.score) unsent.score = 0; board_save(); const char *t = strstr(net.text, "today "); if (t) today = atoi(t + 6);
    char s[80]; if (rank && best == net.score) snprintf(s, sizeof s, "Leaderboard: number %d of all time!", rank); else if (today) snprintf(s, sizeof s, "Leaderboard: number %d today", today); else strcpy(s, "Score sent: not in the top 100 yet"); say(s);
}
static void net_step(void)                                    /* once a picture */
{
    if (SDL_AtomicGet(&typed.ready)) { nick_set(typed.text); SDL_AtomicSet(&typed.ready, 0); }
    if (SDL_AtomicGet(&net.ready)) { SDL_AtomicSet(&net.ready, 0); net_answer(); }
    if (!net_can() || net.busy) return; char u[160], b[120] = "", n[12]; nick_url(n);
    net.look = net.want; net.want = 0;
    if (net.look) snprintf(u, sizeof u, BOARD_SITE "/boards?n=%s", n);
    else { if (!nick[0] || !unsent.score || (net_next && (Sint32)(SDL_GetTicks() - net_next) < 0)) return; net.score = unsent.score; snprintf(u, sizeof u, BOARD_SITE "/score"); snprintf(b, sizeof b, "n=%s&s=%ld&l=%d&k=%08x", n, unsent.score, unsent.level, score_check()); }
    net.busy = 1; if (!java_texts("net", u, b)) { net.status = 0; net_answer(); }
}

/* ---- 3. in the menu */
static char letters[11]; static int letter_at; static const char ABC[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.!-";
static void over_open(int what)
{
    if (what == OV_NICK) { if (phone && java_texts("askNick", nick, "")) return; snprintf(letters, sizeof letters, "%-10s", nick); letter_at = 0; }
    else if (net_can()) { boards[0] = 0; net.want = 1; }
    over = what;
}
static void over_key(int b)
{
    if (over == OV_BOARD) { if (b == B_LEFT || b == B_RIGHT) tab = (tab + (b == B_LEFT ? 3 : 1)) % 4; else if (b == B_EAST && !phone && unsent.score) { unsent.score = 0; board_save(); } else if (b == B_EAST || b == B_SOUTH || b == B_START) over = 0; return; }
    char *c = &letters[letter_at]; const int n = sizeof ABC - 1, i = strchr(ABC, *c ? *c : ' ') - ABC;
    if (b == B_UP || b == B_DOWN) *c = ABC[(i + (b == B_UP ? 1 : n - 1)) % n]; if (b == B_LEFT || b == B_RIGHT) letter_at = (letter_at + (b == B_LEFT ? 9 : 1)) % 10;
    if (b == B_EAST || b == B_START) { nick_set(letters); over = 0; } if (b == B_SOUTH) over = 0;
}
static void mid(float x, float y, float z, const char *s) { x -= strlen(s) * 5 * z; for (; *s; s++, x += 10 * z) { const int c = *s - 32; if (c > 0 && c < 96) rect(x, y, 10 * z, 20 * z, (c % 16 + .02f) / 16.f, (c / 16 + .01f) / 6.f, .96f / 16, .98f / 6); } }
static void num(char *o, long v) { char s[24]; const int n = snprintf(s, sizeof s, "%ld", v); for (int i = 0; i < n; i++) { *o++ = s[i]; if ((n - i) % 3 == 1 && i < n - 1) *o++ = ','; } *o = 0; }
static const char *const tabs[] = { "TODAY", "WEEK", "MONTH", "ALL TIME" }, *const keys[] = { "#today", "#week", "#month", "#all" };
static void right(float x, float y, const char *s) { mid(x - strlen(s) * 5, y, 1, s); }
/* x, y, w, h: the room there is */
static void boards_draw(float x, float y, float w, float h)
{
    char s[96], v[32]; const float q = w / 4;
    for (int i = 0; i < 4; i++) { const int on = i == tab; box(x + i * q + 3, y, q - 6, 34, on ? .3f : .12f, on ? 1 : .18f, on ? .6f : .5f, on ? .9f : .6f); mid(x + i * q + q / 2, y + 7, .95f, tabs[i]); text_out(on ? 0 : .8f, on ? .1f : .9f, on ? .05f : 1, 1); } y += 46; h -= 46;
    const char *p = strstr(boards, keys[tab]); if (!p) { mid(x + w / 2, y + h / 2 - 20, 1, boards[0] ? "The leaderboard did not answer." : "Asking the leaderboard..."); if (boards[0]) mid(x + w / 2, y + h / 2 + 4, 1, "Is the phone online?"); text_out(1, 1, 1, .8f); return; }
    int rank = 0, all = 0; long best = 0; sscanf(p + strlen(keys[tab]), "%d %d %ld", &rank, &all, &best); const float r = clampf((h - 28) / 10, 20, 34); int i = 0;
    for (p = strchr(p, '\n'); p && p[1] && p[1] != '#' && i < 10; p = strchr(p + 1, '\n'), i++) { char n[16]; long sc; int lv; if (sscanf(p + 1, "%15[^\t]\t%ld\t%d", n, &sc, &lv) != 3) break; const int me = nick[0] && !strcmp(n, nick); const float ty = y + i * r + r / 2 - 10;
        if (me) box(x, y + i * r + 1, w, r - 2, .12f, .24f, .75f, .8f); snprintf(s, sizeof s, "%2d  %s", i + 1, n); text(x + 8, ty, s); text_out(1, i ? 1 : .4f, i ? 1 : .95f, 1); num(v, sc); right(x + w - 64, ty, v); text_out(1, .85f, .3f, 1); snprintf(s, sizeof s, "L%d", lv); right(x + w - 8, ty, s); text_out(.6f, .7f, 1, 1); }
    if (!i) { mid(x + w / 2, y + 60, 1, "No scores yet"); text_out(1, 1, 1, .8f); }
    if (!nick[0]) snprintf(s, sizeof s, "Set a NICKNAME to be here"); else if (rank) { num(v, best); snprintf(s, sizeof s, "%s: number %d, %s", nick, rank, v); } else snprintf(s, sizeof s, "%s: no score here yet", nick);
    mid(x + w / 2, y + h - 22, 1, s); text_out(1, .9f, .5f, 1);
}
static void code_draw(void)                                   /* the handheld's: 640 by 480 */
{
    static Qr q; static char made[160]; char u[160], n[12], s[64], v[32]; nick_url(n); const int sends = unsent.score > 0; if (sends) snprintf(u, sizeof u, BOARD_SITE "/add?n=%s&s=%ld&l=%d&k=%08x", n, unsent.score, unsent.level, score_check()); else strcpy(u, BOARD_SITE "/");
    if (strcmp(u, made)) { if (!qr_make(&q, u)) return; strcpy(made, u); }
    num(v, unsent.score); if (sends) snprintf(s, sizeof s, "YOUR BEST NOT SENT YET: %s", v); else strcpy(s, "LEADERBOARD"); mid(320, 24, 1.3f, s); text_out(.3f, 1, .6f, 1);
    const float z = 7, x0 = 320 - 45 * z / 2, y0 = 64; box(x0, y0, 45 * z, 45 * z, 1, 1, 1, 1);      /* four white squares around it: a camera needs them */
    for (int y = 0; y < QR_SIZE; y++) for (int x = 0; x < QR_SIZE;) { if (!q.dark[y][x]) { x++; continue; } int k = x; while (k < QR_SIZE && q.dark[y][k]) k++; rect(x0 + (x + 4) * z, y0 + (y + 4) * z, (k - x) * z, z, -1, -1, 0, 0); x = k; } text_out(0, 0, 0, 1);
    mid(320, 392, 1, sends ? "Scan it with your phone to send this score" : "Scan it with your phone to see the scores"); text_out(1, 1, 1, 1); mid(320, 430, 1, sends ? "A: it is sent   B: later" : "B: back"); text_out(.6f, .7f, 1, 1);
}
static void nick_draw(float cx, float y)
{
    mid(cx, y, 1.3f, "YOUR NICKNAME"); text_out(.3f, 1, .6f, 1);
    for (int i = 0; i < 10; i++) { const char c[2] = { letters[i], 0 }; const float x = cx + (i - 4.5f) * 34; const int on = i == letter_at; box(x - 14, y + 104, 28, 3, on ? 1 : .4f, on ? .85f : .5f, on ? .3f : .8f, 1); mid(x, y + 58, 2, c); text_out(1, on ? .85f : 1, on ? .3f : 1, 1); }
    mid(cx, y + 140, 1, "Up, down: letter   Left, right: next"); mid(cx, y + 168, 1, "Everyone can see it."); text_out(1, 1, 1, .9f); mid(cx, y + 206, 1, "A: done   B: cancel"); text_out(.6f, .7f, 1, 1);
}
static void over_draw(void)                                   /* instead of the menu's list */
{
    if (!phone) { box(0, 0, 640, 480, .01f, .01f, .06f, .93f); if (over == OV_NICK) nick_draw(320, 90); else code_draw(); return; }
    box(0, 0, uw_(), uh_(), .01f, .01f, .06f, .9f); const float x = in_l + 12, y = in_t + 10;
    if (over == OV_NICK) { nick_draw(uw_() / 2, uh_() * .2f); return; } mid(x + 95, y, 1.3f, "LEADERBOARD"); text_out(.3f, 1, .6f, 1); boards_draw(x, y + 46, uw_() - x - 12, uh_() - y - 62);
}
/* a tap, in the phone's units: on a tab. Anywhere below them it goes back to the menu */
static void over_tap(float x, float y) { const float l = in_l + 12, t = in_t + 56; if (over != OV_BOARD || y < t) return; if (y < t + 40) { const int i = (x - l) / ((uw_() - l - 12) / 4); if (i >= 0 && i < 4) tab = i; } else over = 0; }
