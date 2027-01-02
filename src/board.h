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
#include <time.h>
#define BOARD_SITE "https://x3-scores.stdenys.workers.dev"
#define HANDS 10                                              /* so many presses or turns make it a player's game */

#define NICK 16                                               /* letters of a name; 10 until 0.2.20 */
static char nick[NICK + 1];                                         /* "" = nothing is sent */
static struct { long score; int level; } unsent;              /* the best score not sent yet */
static struct { long best; int level, hands, spoiled; } run;  /* the game being played */
static int run_low, run_out, run_done, board_told;

/* A name as the boards have it (clean in worker.js): capitals, digits, a few signs, 16 at most */
static void nick_clean(char *out, const char *in)
{
    int n = 0; for (; *in && n < NICK; in++) { const char c = *in >= 'a' && *in <= 'z' ? *in - 32 : *in; if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '!' || c == '-' || (c == ' ' && n && out[n - 1] != ' ')) out[n++] = c; }
    while (n && out[n - 1] == ' ') n--; out[n] = 0;
}
static void nick_url(char *o) { const char *i = nick; while (*i) { *o++ = *i == ' ' ? '+' : *i; i++; } *o = 0; }
/* the check of a score (check in worker.js): FNV-1a. It only keeps a score from being changed by a slip */
static uint32_t score_check(void) { char s[64]; snprintf(s, sizeof s, "%s|%ld|%d|x3-wrapper", nick, unsent.score, unsent.level); return sum((const uint8_t *)s, strlen(s)); }

static int nick_asked;
static void board_save(void) { snprintf(nick_row, sizeof nick_row, "NICKNAME: %s", nick[0] ? nick : "not set"); FILE *f = fopen("save/board.tmp", "w"); if (!f) return; fprintf(f, "name=%s\nasked=%d\nunsent=%ld %d\n", nick, nick_asked, unsent.score, unsent.level); if (!fclose(f)) rename("save/board.tmp", "save/board.txt"); }
static void board_load(void)
{
    FILE *f = fopen("save/board.txt", "r"); char l[80]; if (!f) return;
    while (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; long s; int v; if (!strncmp(l, "name=", 5)) nick_clean(nick, l + 5); else if (!strncmp(l, "asked=", 6)) nick_asked = atoi(l + 6); else if (sscanf(l, "unsent=%ld %d", &s, &v) == 2 && s > 0 && s <= 99999999 && v >= 1 && v <= 99) { unsent.score = s; unsent.level = v; } } fclose(f); snprintf(nick_row, sizeof nick_row, "NICKNAME: %s", nick[0] ? nick : "not set");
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
static struct { int busy, want, look, status, upd, upd_look; long score; char text[6000]; SDL_atomic_t ready; } net;
static struct { char text[32]; SDL_atomic_t ready; } typed;
static char boards[2600]; static int over, tab; enum { OV_BOARD = 1, OV_NICK, OV_UPDATE };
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
    const char *at = getenv("X3_NET"); if (!at || strcmp(fn, "net")) return 0; if (strncmp(a, BOARD_SITE, strlen(BOARD_SITE))) { FILE *f = fopen("release.json", "r"); net.status = f ? 200 : 0; net.text[f ? fread(net.text, 1, sizeof net.text - 1, f) : 0] = 0; if (f) fclose(f); SDL_AtomicSet(&net.ready, 1); return 1; } char c[500]; snprintf(c, sizeof c, "curl -s -m 5 -w '\\n%%{http_code}' %s%s%s '%s%s'", *b ? "-d '" : "", b, *b ? "'" : "", at, a + strlen(BOARD_SITE));
    FILE *p = popen(c, "r"); if (!p) return 0; const size_t n = fread(net.text, 1, sizeof net.text - 1, p); pclose(p); net.text[n] = 0; char *s = strrchr(net.text, '\n'); net.status = s ? atoi(s + 1) : 0; if (s) *s = 0; SDL_AtomicSet(&net.ready, 1); return 1;
}
#endif
static void nick_set(const char *s) { nick_clean(nick, s); board_save(); net_next = 0; char t[60]; if (nick[0]) snprintf(t, sizeof t, "Your scores go to the leaderboard as %s", nick); else strcpy(t, "No nickname: no scores are sent"); say(t); }
/* The newest version, asked of GitHub: once, when the menu is first opened, and when the row is chosen. Android only */
#define RELEASES "https://github.com/Znidz/Tx3/releases"
static char upd_new[16]; static int upd_told;
static void update_answer(void)
{
    const char *p = net.status == 200 ? strstr(net.text, "for Android ") : 0; int a, b, c, x, y, z;
    if (!p || sscanf(p + 12, "%d.%d.%d", &a, &b, &c) != 3) { if (upd_told) say("GitHub did not answer. Is the phone online?"); }
    else if (sscanf(VERSION, "%d.%d.%d", &x, &y, &z) == 3 && (a != x ? a > x : b != y ? b > y : c > z)) { snprintf(upd_new, sizeof upd_new, "%d.%d.%d", a, b, c); snprintf(upd_row, sizeof upd_row, "UPDATE TO %s", upd_new); if (upd_told) { char s[60]; snprintf(s, sizeof s, "%s is out: tap again to get it", upd_new); say(s); } }
    else if (upd_told) say("You have the newest version");
    upd_told = 0;
}
static void update_go(void)
{
    if (!phone) { over = OV_UPDATE; return; } if (!upd_new[0]) { net.upd = upd_told = 1; say("Looking..."); return; }
#ifdef __ANDROID__
    cfg_save(); if (SDL_OpenURL(RELEASES "/download/android/Tx3.apk")) say("No web browser found");
#endif
}
static void net_answer(void)
{
    net.busy = 0; if (net.upd_look) { net.upd_look = 0; update_answer(); return; } if (net.look) { snprintf(boards, sizeof boards, "%s", net.status == 200 && net.text[0] == '#' ? net.text : "?"); return; }
    int rank, all, today = 0; long best; const Uint32 now = SDL_GetTicks();
    if (net.status != 200 || sscanf(net.text, "%d %d %ld", &rank, &all, &best) != 3) { net_next = now + (net.status == 400 ? 3600000 : 60000); if (net.status == 400) { char s[80]; snprintf(s, sizeof s, "Leaderboard: %.50s", net.text); say(s); } return; }      /* 400: it will not be taken later either, except under another name */
    if (unsent.score == net.score) unsent.score = 0; board_save(); const char *t = strstr(net.text, "today "); if (t) today = atoi(t + 6);
    char s[80]; if (rank && best == net.score) snprintf(s, sizeof s, "Leaderboard: number %d of all time!", rank); else if (today) snprintf(s, sizeof s, "Leaderboard: number %d today", today); else strcpy(s, "Score sent: not in the top 100 yet"); say(s);
}
static char letters[NICK + 1];
static void nick_typed(void) { if (!SDL_AtomicGet(&typed.ready)) return; char t[NICK + 1]; nick_clean(t, typed.text); if (t[0]) snprintf(letters, NICK + 1, "%-*s", NICK, t); SDL_AtomicSet(&typed.ready, 0); }      /* it is saved with SAVE */
static void net_step(void)                                    /* once a picture */
{
    nick_typed();
    if (SDL_AtomicGet(&net.ready)) { SDL_AtomicSet(&net.ready, 0); net_answer(); }
    if (!net_can() || net.busy) return; char u[160], b[120] = "", n[NICK + 1]; nick_url(n);
    { static int once; if (menu && !once) once = net.upd = 1; } net.look = net.want; net.want = 0; net.upd_look = !net.look && net.upd; if (net.upd_look) net.upd = 0;
    if (net.upd_look) strcpy(u, "https://api.github.com/repos/Znidz/Tx3/releases/tags/android"); else if (net.look) snprintf(u, sizeof u, BOARD_SITE "/boards?n=%s", n);
    else { if (!nick[0] || !unsent.score || (net_next && (Sint32)(SDL_GetTicks() - net_next) < 0)) return; net.score = unsent.score; snprintf(u, sizeof u, BOARD_SITE "/score"); snprintf(b, sizeof b, "n=%s&s=%ld&l=%d&k=%08x", n, unsent.score, unsent.level, score_check()); }
    net.busy = 1; if (!java_texts("net", u, b)) { net.status = 0; net_answer(); }
}

/* ---- 3. in the menu */
static char letters[NICK + 1]; static int letter_at, nick_asked, nick_first; static const char ABC[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.!-";
/* A name to begin with: something smelly with hooves, or out of a myth. Any two together are 16 letters at most, and hold no word that the server refuses */
static void nick_random(void)
{
    static const char *const is[] = { "STINKY", "SMELLY", "WHIFFY", "PONGY", "SWEATY", "GRUBBY", "MUDDY", "SOGGY", "MUSTY", "MOULDY", "RANCID", "CHEESY", "GASSY", "BURPY", "FARTY", "CRUSTY", "GREASY", "SLIMY", "MANKY", "FUNKY", "NIFFY", "HAIRY", "SCABBY", "DRIBBLY", "WONKY", "GRUMPY", "LUMPY", "FERAL", "PUTRID" },
        *const beast[] = { "GNU", "YAK", "ELK", "MOOSE", "GOAT", "SHEEP", "LLAMA", "ALPACA", "VICUNA", "CAMEL", "BISON", "BUFFALO", "IBEX", "ORYX", "OKAPI", "TAPIR", "RHINO", "HIPPO", "GIRAFFE", "ZEBRA", "DONKEY", "MULE", "PONY", "BOAR", "WARTHOG", "PIG", "PECCARY", "OX", "KUDU", "ELAND", "IMPALA", "GAZELLE", "ANTELOPE", "REINDEER", "MUNTJAC", "SAIGA", "CHAMOIS", "DIKDIK",
            "MINOTAUR", "CENTAUR", "SATYR", "FAUN", "UNICORN", "PEGASUS", "CHIMERA", "KIRIN", "SLEIPNIR", "GORGON", "CYCLOPS" };
    static uint32_t r; if (!r) r = (uint32_t)time(0) * 2654435761u ^ (uint32_t)SDL_GetPerformanceCounter(); char s[40]; r = r * 1664525u + 1013904223u; const int a = (r >> 8) % COUNT(is); r = r * 1664525u + 1013904223u; snprintf(s, sizeof s, "%s %s", is[a], beast[(r >> 8) % COUNT(beast)]); snprintf(letters, sizeof letters, "%-*s", NICK, s); letter_at = 0;
}
static void over_open(int what)
{
    if (what == OV_NICK) { if (nick[0]) snprintf(letters, sizeof letters, "%-*s", NICK, nick); else nick_random(); letter_at = 0; }
    else if (net_can()) { boards[0] = 0; net.want = 1; }
    over = what;
}
static void nick_done(const char *s) { nick_first = 0; nick_asked = 1; nick_set(s); over = 0; }
static void over_key(int b)
{
    if (over == OV_UPDATE) { if (b == B_EAST || b == B_SOUTH || b == B_START) over = 0; return; } if (over == OV_BOARD) { if (b == B_LEFT || b == B_RIGHT) tab = (tab + (b == B_LEFT ? 3 : 1)) % 4; else if (b == B_EAST && !phone && unsent.score) { unsent.score = 0; board_save(); } else if (b == B_EAST || b == B_SOUTH || b == B_START) over = 0; return; }
    char *c = &letters[letter_at]; const int n = sizeof ABC - 1, i = strchr(ABC, *c ? *c : ' ') - ABC;
    if (b == B_UP || b == B_DOWN) *c = ABC[(i + (b == B_UP ? 1 : n - 1)) % n]; if (b == B_LEFT || b == B_RIGHT) letter_at = (letter_at + (b == B_LEFT ? NICK - 1 : 1)) % NICK; if (b == B_NORTH || b == B_WEST) nick_random();
    if (b == B_EAST || b == B_START) { char t[NICK + 1]; nick_clean(t, letters); if (t[0] || !nick_first) nick_done(letters); else nick_random(); } if (b == B_SOUTH && !nick_first) over = 0;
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
    for (p = strchr(p, '\n'); p && p[1] && p[1] != '#' && i < 10; p = strchr(p + 1, '\n'), i++) { char n[NICK + 1]; long sc; int lv; if (sscanf(p + 1, "%16[^\t]\t%ld\t%d", n, &sc, &lv) != 3) break; const int me = nick[0] && !strcmp(n, nick); const float ty = y + i * r + r / 2 - 10;
        if (me) box(x, y + i * r + 1, w, r - 2, .12f, .24f, .75f, .8f); snprintf(s, sizeof s, "%2d  %s", i + 1, n); text(x + 8, ty, s); text_out(1, i ? 1 : .4f, i ? 1 : .95f, 1); num(v, sc); right(x + w - 64, ty, v); text_out(1, .85f, .3f, 1); snprintf(s, sizeof s, "L%d", lv); right(x + w - 8, ty, s); text_out(.6f, .7f, 1, 1); }
    if (!i) { mid(x + w / 2, y + 60, 1, "No scores yet"); text_out(1, 1, 1, .8f); }
    if (!nick[0]) snprintf(s, sizeof s, "Set a NICKNAME to be here"); else if (rank) { num(v, best); snprintf(s, sizeof s, "%s: number %d, %s", nick, rank, v); } else snprintf(s, sizeof s, "%s: no score here yet", nick);
    mid(x + w / 2, y + h - 22, strlen(s) * 10 > w ? w / (strlen(s) * 10) : 1, s); text_out(1, .9f, .5f, 1);
}
static void code_draw(void)                                   /* the handheld's: 640 by 480 */
{
    static Qr q; static char made[160]; char u[160], n[NICK + 1], s[64], v[32]; nick_url(n); const int up = over == OV_UPDATE, sends = unsent.score > 0 && !up; if (up) strcpy(u, RELEASES "/latest"); else if (sends) snprintf(u, sizeof u, BOARD_SITE "/add?n=%s&s=%ld&l=%d&k=%08x", n, unsent.score, unsent.level, score_check()); else strcpy(u, BOARD_SITE "/");
    if (strcmp(u, made)) { if (!qr_make(&q, u)) return; strcpy(made, u); }
    num(v, unsent.score); if (sends) snprintf(s, sizeof s, "YOUR BEST NOT SENT YET: %s", v); else strcpy(s, up ? "THE NEWEST VERSION OF TX3" : "LEADERBOARD"); mid(320, 24, 1.3f, s); text_out(.3f, 1, .6f, 1);
    const float z = 7, x0 = 320 - 45 * z / 2, y0 = 64; box(x0, y0, 45 * z, 45 * z, 1, 1, 1, 1);      /* four white squares around it: a camera needs them */
    for (int y = 0; y < QR_SIZE; y++) for (int x = 0; x < QR_SIZE;) { if (!q.dark[y][x]) { x++; continue; } int k = x; while (k < QR_SIZE && q.dark[y][k]) k++; rect(x0 + (x + 4) * z, y0 + (y + 4) * z, (k - x) * z, z, -1, -1, 0, 0); x = k; } text_out(0, 0, 0, 1);
    mid(320, 392, 1, sends ? "Scan it with your phone to send this score" : up ? "This is " VERSION ". Scan it to see what is new" : "Scan it with your phone to see the scores"); text_out(1, 1, 1, 1); mid(320, 430, 1, sends ? "A: it is sent   B: later" : "B: back"); text_out(.6f, .7f, 1, 1);
}
static void nick_draw(void)                                   /* the handheld's: letter by letter */
{
    mid(320, 70, 1.5f, "YOUR NICKNAME"); text_out(.3f, 1, .6f, 1);
    for (int i = 0; i < NICK; i++) { const char c[2] = { letters[i], 0 }; const float x = 320 + (i - (NICK - 1) / 2.f) * 34; const int on = i == letter_at; box(x - 14, 190, 28, 3, on ? 1 : .4f, on ? .85f : .5f, on ? .3f : .8f, 1); mid(x, 144, 2, c); text_out(1, on ? .85f : 1, on ? .3f : 1, 1); }
    mid(320, 232, 1, "Up, down: letter   Left, right: next"); mid(320, 282, 1, "It's for the online leaderboard, where everyone can see it."); mid(320, 308, 1, "You can change it in the menu. No name: no leaderboard."); text_out(1, 1, 1, .9f);
    mid(320, 364, 1.2f, nick_first ? "A: play   X: random" : "A: done   X: random   B: cancel"); text_out(.3f, 1, .6f, 1);
}
/* the phone's: RANDOM, TYPE, and below them SAVE (and NO NAME, from the menu) */
static struct btn nick_btn(int k) { const float w = clampf(uw - 2 * in_l - 32, 200, 420), x = (uw - w) / 2, y = uh * .5f; return k == 0 ? (struct btn){ x, y, w / 2 - 6, 54 } : k == 1 ? (struct btn){ x + w / 2 + 6, y, w / 2 - 6, 54 } : (struct btn){ x, y + (k - 1) * 66, w, 54 }; }
static void nick_phone(void)
{
    char t[NICK + 1]; nick_clean(t, letters); mid(uw / 2, in_t + uh * .09f, 1.5f, "YOUR NICKNAME"); text_out(.3f, 1, .6f, 1);
    { const float y = uh * .24f; box(uw / 2 - 180, y - 8, 360, 52, .12f, .24f, .75f, .5f); mid(uw / 2, y, 1.8f, t[0] ? t : "..."); text_out(1, .85f, .3f, 1); mid(uw / 2, y + 58, .9f, "Your Tempest X scores go on the public"); mid(uw / 2, y + 78, .9f, "leaderboard under this name."); text_out(1, 1, 1, .9f); }
    struct btn b = nick_btn(0); button_draw(&b, "RANDOM", 0, 1, .36f, .94f); b = nick_btn(1); button_draw(&b, "TYPE", 0, .5f, .7f, 1); b = nick_btn(2); button_draw(&b, nick_first ? "PLAY" : "SAVE", 1, .3f, 1, .5f);
    if (nick_first) { mid(uw / 2, b.y + 70, .9f, "Change or remove it in the menu at any time"); text_out(1, 1, 1, .6f); } else { b = nick_btn(3); button_draw(&b, "NO NAME: SEND NOTHING", 0, .6f, .6f, .7f); }
}
static void over_draw(void)                                   /* instead of the menu's list */
{
    if (!phone) { box(0, 0, 640, 480, .01f, .01f, .06f, .93f); if (over == OV_NICK) nick_draw(); else code_draw(); return; }
    box(0, 0, uw_(), uh_(), .01f, .01f, .06f, .9f); const float x = in_l + 12, y = in_t + 10;
    if (over == OV_NICK) { nick_phone(); return; } mid(x + 95, y, 1.3f, "LEADERBOARD"); text_out(.3f, 1, .6f, 1); boards_draw(x, y + 46, uw_() - x - 12, uh_() - y - 62);
}
/* a tap, in the phone's units: on a tab. Anywhere below them it goes back to the menu */
static void over_tap(float x, float y)
{
    if (over == OV_NICK) { for (int k = 0; k < 4 - nick_first; k++) { const struct btn b = nick_btn(k); if (!inside(&b, x, y, 4)) continue; if (k == 0) nick_random(); else if (k == 1) { char t[NICK + 1]; nick_clean(t, letters); java_texts("askNick", t, ""); } else if (k == 2) over_key(B_START); else nick_done(""); return; } return; }
    const float l = in_l + 12, t = in_t + 56; if (over != OV_BOARD || y < t) return; if (y < t + 40) { const int i = (x - l) / ((uw_() - l - 12) / 4); if (i >= 0 && i < 4) tab = i; } else over = 0;
}
static void shot(const char *f);
/* The first time, before the game starts: who is playing? */
static void nick_welcome(void)
{
    if (nick[0] || nick_asked || (getenv("X3_TEST") && !getenv("X3_WELCOME"))) return; nick_first = 1; early.on = 0; over_open(OV_NICK); int n = 0;
    while (!quit && over) {
        menu = 0; events(); nick_typed(); menu = 0; SDL_GL_GetDrawableSize(win, &SW, &SH); if (phone) { view_size(); vw = uw; vh = SH / un; } else { vw = 640; vh = 480; }
        if (early.on) { early.on = 0; if (over) over_tap(early.x, early.y); } for (int k = 0; k < B_N; k++) if (held[k]) { held[k] = 0; if (over) over_key(k); }
        gBindFramebuffer(GL_FRAMEBUFFER, fb_scr); gViewport(0, 0, SW, SH); gClearColor(.01f, 0, .06f, 1); gClear(GL_COLOR_BUFFER_BIT); gUseProgram(pr_txt); bind(0, tex_font); gEnable(GL_BLEND); gBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); if (over) over_draw(); gDisable(GL_BLEND);
        if (getenv("X3_WELCOME") && ++n % 20 == 0) { char s[60]; snprintf(s, sizeof s, "shots/welcome%d.ppm", n / 20); shot(s); if (n == 20) over_key(B_WEST); if (n == 40) over_key(B_START); } SDL_GL_SwapWindow(win); SDL_Delay(12);
    }
    for (int i = 0; i < 5; i++) F[i].on = 0;
}
