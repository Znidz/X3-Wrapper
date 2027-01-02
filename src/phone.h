/* The phone version (Android). Included by main.c, and only used when "phone" is 1: the handheld version runs as before.
 *
 *   1. prims()  looks at each shape the game is about to draw. It takes away the score and lives (we draw our own, clear of the web),
 *               shrinks the messages so that they fit, and measures the web, so that it can fill the screen.
 *   2. view()   works out where the game's picture goes: upright or sideways, above a FlipPad, and how much to enlarge it.
 *   3. touch()  finger down = fire, two quick taps = jump, buttons for AUTO, ZAP and the menu. In the game's menus: swipe and tap.
 *   4. thumb()  makes the claw follow a finger that slides left and right; or tilt() turns the accelerometer into the twist of the pad.
 *   5. pick a disc image the first time (Android only).
 */
#ifdef __ANDROID__
#include <jni.h>
#include <SDL2/SDL_system.h>
int unpack_7z(const char *file, const char *folder, volatile float *done);       /* unpack7z.c */
static int java_int(const char *fn) { JNIEnv *e = SDL_AndroidGetJNIEnv(); jobject a = SDL_AndroidGetActivity(); jclass c = (*e)->GetObjectClass(e, a); jmethodID m = (*e)->GetStaticMethodID(e, c, fn, "()I"); int v = m ? (*e)->CallStaticIntMethod(e, c, m) : 0; if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e); (*e)->DeleteLocalRef(e, c); (*e)->DeleteLocalRef(e, a); return v; }
static void java_do(const char *fn, int n, int arg) { JNIEnv *e = SDL_AndroidGetJNIEnv(); jobject a = SDL_AndroidGetActivity(); jclass c = (*e)->GetObjectClass(e, a); jmethodID m = (*e)->GetStaticMethodID(e, c, fn, n ? "(I)V" : "()V"); if (m) { if (n) (*e)->CallStaticVoidMethod(e, c, m, arg); else (*e)->CallStaticVoidMethod(e, c, m); } if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e); (*e)->DeleteLocalRef(e, c); (*e)->DeleteLocalRef(e, a); }
#else
static int java_int(const char *fn) { const char *s = getenv(fn); return s ? atoi(s) : 0; }              /* on a PC, for tests: rotation, cutout and heightMm from the environment */
static void java_do(const char *fn, int n, int arg) { (void)fn; (void)n; (void)arg; }
#endif

static int land;                                                              /* 1 = the phone is on its side */

/* ---- 1. the game's shapes. A shape is a list of 32-bit words: the first says what it is, others are places (x in the low half, y in the high half) */
static struct { int digit, paused, words, mesh, dots, up, smear, x0, x1, y0, y1, lines; } P0, P1;      /* being counted; the last frame's */
static float bx0 = 0, bx1 = 320, by0 = 0, by1 = 240;                            /* the part of the game's scene we enlarge to fill its picture: the web, with a margin */
static float tb[4] = { 0, 320, 0, 240 };                                        /* where that part is going: bx0.. take it over at the start of each picture, and keep it until the next, so that a picture is all of one size */
static float ub[4][4] = { { 0, 320, 0, 240 }, { 0, 320, 0, 240 }, { 0, 320, 0, 240 }, { 0, 320, 0, 240 } }; static int shown_lag = 2;      /* the part used for the last few pictures: what we see now is the one shown_lag pictures before the newest */
static float txt_x = 160, txt_y = 120, txt_kx = 1, txt_ky = 1; static int lift; /* where messages go, and their size */
static const uint8_t plen[256] = { [0x02] = 2, [0x20] = 3, 3, 3, 3, 6, 6, 6, 6, 4, 4, 4, 4, 8, 8, 8, 8, 5, 5, 5, 5, 8, 8, 8, 8, 7, 7, 7, 7, 11, 11, 11, 11, 2, 2, 2, 2, 2, 2, 2, 2, [0x50] = 3, 3, 3, 3, 3, 3, 3, 3,
    [0x60] = 2, 2, 2, 2, 3, 3, 3, 3, 1, 1, 1, 1, 2, 2, 2, 2, 1, 1, 1, 1, 2, 2, 2, 2, 1, 1, 1, 1, 2, 2, 2, 2 };        /* how many more words each command has */
static int X_(uint32_t w) { return (int16_t)(w << 5) >> 5; } static int Y_(uint32_t w) { return (int16_t)(w >> 16 << 5) >> 5; }
static uint32_t XY(float x, float y) { const int a = (int)lrintf(clampf(x, -1000, 1000)), b = (int)lrintf(clampf(y, -1000, 1000)); return (a & 0xffff) | (uint32_t)(b & 0xffff) << 16; }
static uint32_t cam(uint32_t w) { return XY((X_(w) - bx0) * 320 / (bx1 - bx0), (Y_(w) - by0) * 240 / (by1 - by0)); }
static void bbox(uint32_t w) { int x = X_(w), y = Y_(w); if (x < P0.x0) P0.x0 = x; if (x > P0.x1) P0.x1 = x; if (y < P0.y0) P0.y0 = y; if (y > P0.y1) P0.y1 = y; }
/* The game leaves out web lines below its own screen's bottom edge, though it still sends the panels between them. We show that part, so
   low[] remembers the panels' corners down there; lines cut off at the edge are made whole, and missing ones go in where the score was. */
/* The coloured pattern behind the game's menus is a wheel of panels that reaches far past its screen, which cuts it off. We take it out of the
   game's picture and draw all of it ourselves, over the whole phone. The picture is seen later than its shapes, so we keep three sets (see section 1b). */
#define PANELS 2900
static float solid, wheel_[3][PANELS * 6][6]; static int n_[3], m_[3], w0, wheel_on, weave_on;     /* each corner: x, y, red, green, blue, and 1 if it hides what is behind it, 0 if it adds to it (solid) */
#define wheel(age) wheel_[(w0 + 3 - (age)) % 3]
#define n_wheel(age) n_[(w0 + 3 - (age)) % 3]
#define n_mesh(age) m_[(w0 + 3 - (age)) % 3]                                   /* the first so many corners are the pattern, the rest are rays and sparks */
static uint32_t dim_[3];
#define dim(age) dim_[(w0 + 3 - (age)) % 3]                                    /* in some scenes the game starts each picture with a dimmed copy of the last: this dim, 128 = as bright (0 = it does not) */
static void corner(float x, float y, uint32_t c) { float *q = wheel(0)[n_wheel(0)++]; q[0] = x; q[1] = y; q[2] = (c & 255) / 255.f; q[3] = (c >> 8 & 255) / 255.f; q[4] = (c >> 16 & 255) / 255.f; q[5] = solid; }
static void wheel_add(const uint32_t *p) { solid = 0; static const int o[6] = { 0, 1, 2, 1, 3, 2 }; if (n_wheel(0) + 6 > PANELS * 6) return; for (int i = 0; i < 6; i++) { const uint32_t w = p[1 + o[i] * 2]; float x = (int16_t)w, y = (int16_t)(w >> 16); if (lift) { x = (x - bx0) * 320 / (bx1 - bx0); y = (y - by0) * 240 / (by1 - by0); } corner(x, y, p[o[i] * 2]); } n_mesh(0) = n_wheel(0); }
/* The console leaves out any triangle more than 1023 dots wide or 511 high, and our enlarging makes some that big. Those we draw whole. */
static float huge_[3][60 * 6][5]; static int h_[3];
#define huge(age) huge_[(w0 + 3 - (age)) % 3]
#define n_huge(age) h_[(w0 + 3 - (age)) % 3]
static int too_big(float (*q)[2], int nv) { for (int t = 0; t < nv - 2; t++) for (int i = 0; i < 3; i++) for (int k = 0; k < i; k++) if (fabsf(q[t + i][0] - q[t + k][0]) >= 1023 || fabsf(q[t + i][1] - q[t + k][1]) >= 511) return 1; return 0; }
/* Near its edge the game's picture fades into our own drawing of the same shapes, so that no edge shows. BX, BY: how wide that band is, in the picture's 320 x 240 dots */
#define BX 16
#define BY 12
static int inner(float x, float y) { return x >= BX + 2 && x <= 318 - BX && y >= BY + 2 && y <= 238 - BY; }
/* Zap rays, sparks and the like: anything plain that goes past the picture's edge. Returns 1 if the game should not draw it */
static int never(const uint32_t *p, int nv, int step) { float q[4][2]; for (int i = 0; i < nv; i++) { q[i][0] = (int16_t)p[1 + i * step]; q[i][1] = (int16_t)(p[1 + i * step] >> 16); } return too_big(q, nv); }      /* so big even before our enlarging that the console leaves it out: so must we */
static int ray_add(const uint32_t *p, int nv, int step)
{
    if (never(p, nv, step)) return 0; solid = !(p[0] >> 25 & 1); float q[4][2]; int out = 0; for (int i = 0; i < nv; i++) { q[i][0] = ((int16_t)p[1 + i * step] - bx0) * 320 / (bx1 - bx0); q[i][1] = ((int16_t)(p[1 + i * step] >> 16) - by0) * 240 / (by1 - by0); out |= !inner(q[i][0], q[i][1]); }
    static const int o[6] = { 0, 1, 2, 1, 3, 2 }; if (!out) return 0; const int n = nv == 4 ? 6 : 3;
    if (too_big(q, nv) && n_huge(0) + 6 <= 60 * 6) { for (int i = 0; i < n; i++) { const uint32_t c = p[step == 2 && o[i] ? o[i] * 2 : 0]; float *v = huge(0)[n_huge(0)++]; v[0] = q[o[i]][0]; v[1] = q[o[i]][1]; for (int k = 0; k < 3; k++) v[2 + k] = (c >> 8 * k & 255) / 255.f; } return 1; }
    if (n_wheel(0) + 6 > PANELS * 6) return 0; for (int i = 0; i < n; i++) corner(q[o[i]][0], q[o[i]][1], p[step == 2 && o[i] ? o[i] * 2 : 0]); return 0;
}
/* Lines: the droid and other wire-frame things. a, b: where the ends are in the game's own scene. On whole dots, as the game draws them, so that the two match where they meet. Returns 1 if the game should not draw it, as the console leaves out very long lines */
static int line_add(uint32_t a, uint32_t b, uint32_t ca, uint32_t cb)
{
    const float x0 = rintf((X_(a) - bx0) * 320 / (bx1 - bx0)), y0 = rintf((Y_(a) - by0) * 240 / (by1 - by0)), x1 = rintf((X_(b) - bx0) * 320 / (bx1 - bx0)), y1 = rintf((Y_(b) - by0) * 240 / (by1 - by0));
    if (inner(x0, y0) && inner(x1, y1)) return 0;
    if (abs(X_(a) - X_(b)) >= 1023 || abs(Y_(a) - Y_(b)) >= 511) return 0; solid = !(ca >> 25 & 1); const float w = .64f, dx = fabsf(x1 - x0) < fabsf(y1 - y0) ? w : 0, dy = dx ? 0 : w; const int big = fabsf(x1 - x0) >= 1023 || fabsf(y1 - y0) >= 511; const float ex = dx ? 0 : x1 > x0 ? w : -w, ey = dx ? y1 > y0 ? w : -w : 0;      /* one dot thick, and it covers its last dot too */
    const float ox = dx ? .18f : 0, oy = dx ? 0 : .18f, X0 = x0 + ox, Y0 = y0 + oy, X1 = x1 + ex + ox, Y1 = y1 + ey + oy, q[6][2] = { { X0, Y0 }, { X1, Y1 }, { X0 + dx, Y0 + dy }, { X1, Y1 }, { X1 + dx, Y1 + dy }, { X0 + dx, Y0 + dy } }; static const int e[6] = { 0, 1, 0, 1, 1, 0 };
    if (big) { if (n_huge(0) + 6 > 60 * 6) return 0; for (int i = 0; i < 6; i++) { const uint32_t c = e[i] ? cb : ca; float *v = huge(0)[n_huge(0)++]; v[0] = q[i][0]; v[1] = q[i][1]; for (int k = 0; k < 3; k++) v[2 + k] = (c >> 8 * k & 255) / 255.f; } return 1; }
    if (n_wheel(0) + 6 <= PANELS * 6) for (int i = 0; i < 6; i++) corner(q[i][0], q[i][1], e[i] ? cb : ca); return 0;
}
/* A chain of lines. Returns how many words it has, or 0 if its end has not arrived yet */
static int chain(uint32_t *p, int n)
{
    const int sh = p[0] >> 24 & 16, st = sh ? 2 : 1; int e = 2 + sh / 16; while (e < n && !(e >= 2 + st && (p[e] & 0xf000f000u) == 0x50005000u)) e += st; if (e >= n) return 0;
    if (lift) { uint32_t a = p[1], ca = p[0]; p[1] = cam(a); for (int i = 1 + st; i < e; i += st) { const uint32_t b = p[i], cb = sh ? p[i - 1] : ca; line_add(a, b, ca, cb); p[i] = cam(b); a = b; ca = cb; } } return e + 1;
}
/* Things with a picture on them: rings, sparks, enemies, letters. The pictures are 256 x 256 pages in the console's video memory, coloured by a list of up to
   256 colours. We unpack the few that are needed. In ours, alpha 0 = nothing there, 128 = may be see-through, 255 = solid. */
#define PAGES 16
static struct { uint32_t key; int used, stale, dirty; GLuint tex; uint32_t px[65536]; } *page_; static int page_t;
static int page_get(uint32_t page, uint32_t clut, const uint16_t *vram)
{
    const uint32_t key = (page & 0x19f) << 16 | clut | 1u << 31; int k = 0; if (!page_ && !(page_ = calloc(PAGES, sizeof *page_))) return -1;
    for (k = 0; k < PAGES && page_[k].key != key; k++) {} if (k < PAGES) { page_[k].used = page_t; if (page_t - page_[k].stale < 90) return k; } else { k = 0; for (int i = 1; i < PAGES; i++) if (page_[i].used < page_[k].used) k = i; if (page_[k].used >= page_t - 3 && page_[k].key) return -1; }
    const int tx = (page & 15) * 64, ty = (page >> 4 & 1) * 256, bits = page >> 7 & 3; const uint16_t *pal = vram + (clut >> 6 & 511) * 1024 + (clut & 63) * 16; uint32_t col[256]; if (bits > 1) return -1;
    for (int i = 0; i < 256; i++) { const int c = (clut & 63) * 16 + i < 1024 ? pal[i] : 0, r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31; col[i] = c ? (uint32_t)(r << 3 | r >> 2) | (uint32_t)(g << 3 | g >> 2) << 8 | (uint32_t)(b << 3 | b >> 2) << 16 | (c & 0x8000 ? 128u : 255u) << 24 : 0; }
    for (int y = 0; y < 256; y++) { const uint16_t *v = vram + (ty + y) * 1024; uint32_t *o = page_[k].px + y * 256; if (bits) for (int x = 0; x < 256; x++) o[x] = col[v[(tx + x / 2) & 1023] >> (x & 1) * 8 & 255]; else for (int x = 0; x < 256; x++) o[x] = col[v[(tx + x / 4) & 1023] >> (x & 3) * 4 & 15]; }
    page_[k].key = key; page_[k].used = page_[k].stale = page_t; page_[k].dirty = 1; return k;
}
static void page_bind(int k) { if (!page_[k].tex) { gGenTextures(1, &page_[k].tex); page_[k].dirty = 1; } bind(0, page_[k].tex); if (page_[k].dirty) { page_[k].dirty = 0; gTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, page_[k].px); gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST); gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); gTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); } }
#define SPRITES 600
struct spv { float x, y, u, v, r, g, b, f, a; };                              /* a corner. f, a: how the see-through dots mix: f times ours, plus 1 - a times what was there */
static struct sprites { int n, at[SPRITES]; short page[SPRITES]; struct spv v[SPRITES * 6]; } spr_[3], msg_;
#define spr(age) spr_[(w0 + 3 - (age)) % 3]
static void sprite_add(struct sprites *S, const uint32_t *p, int nv, int step, const float (*q)[2], const uint16_t *vram)
{
    static const int o[6] = { 0, 1, 2, 1, 3, 2 }; if (S->n >= SPRITES || (nv == 4 ? 0 : 1)) { if (S->n >= SPRITES) return; } const uint32_t page = p[2 + step] >> 16; const int k = page_get(page, p[2] >> 16 & 0x7fff, vram); if (k < 0) return;
    static const float F_[4] = { .5f, 1, 1, .25f }, A_[4] = { .5f, 0, 0, 0 }; const int semi = p[0] >> 25 & 1, mode = page >> 5 & 3, raw = p[0] >> 24 & 1; if (semi && mode == 2) return; S->page[S->n] = k; S->at[S->n] = n_wheel(0); struct spv *v = S->v + S->n++ * 6;
    for (int i = 0; i < 6; i++) { const int j = nv == 4 ? o[i] : i < 3 ? i : 2; const uint32_t c = raw ? 0x808080 : p[step == 3 ? j * 3 : 0], w = p[2 + j * step]; v[i] = (struct spv){ q[j][0], q[j][1], ((w & 255) + .02f) / 256, ((w >> 8 & 255) + .02f) / 256, (c & 255) / 128.f, (c >> 8 & 255) / 128.f, (c >> 16 & 255) / 128.f, semi ? F_[mode] : 1, semi ? A_[mode] : 1 }; }
}
static void pic_add(const uint32_t *p, int nv, int step, const uint16_t *vram)      /* only if it goes past the edge of the picture, but not if it is all on the far side of it */
{
    float q[4][2], x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9; for (int i = 0; i < nv; i++) { q[i][0] = ((int16_t)p[1 + i * step] - bx0) * 320 / (bx1 - bx0); q[i][1] = ((int16_t)(p[1 + i * step] >> 16) - by0) * 240 / (by1 - by0); if (q[i][0] < x0) x0 = q[i][0]; if (q[i][0] > x1) x1 = q[i][0]; if (q[i][1] < y0) y0 = q[i][1]; if (q[i][1] > y1) y1 = q[i][1]; }
    if ((inner(x0, y0) && inner(x1, y1)) || never(p, nv, step)) return; sprite_add(&spr(0), p, nv, step, (const float (*)[2])q, vram);
}
static void sprites_part(const struct sprites *S, int from, int to, float a, float b, float c, float d, float bright)
{
    if (from >= to) return; gUseProgram(pr_pic); gUniform4f(U(pr_pic, "fit"), a, b, c, d); gUniform1f(U(pr_pic, "bright"), bright); gEnable(GL_BLEND); gBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); gEnableVertexAttribArray(1); gEnableVertexAttribArray(2);
    gVertexAttribPointer(0, 4, GL_FLOAT, 0, sizeof *S->v, S->v); gVertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof *S->v, &S->v->r); gVertexAttribPointer(2, 2, GL_FLOAT, 0, sizeof *S->v, &S->v->f);
    for (int i = from; i < to;) { int n = 1; while (i + n < to && S->page[i + n] == S->page[i]) n++; page_bind(S->page[i]); gDrawArrays(GL_TRIANGLES, i * 6, n * 6); i += n; } gDisableVertexAttribArray(1); gDisableVertexAttribArray(2);
}
static void sprites_draw(const struct sprites *S, float a, float b, float c, float d, float bright) { sprites_part(S, 0, S->n, a, b, c, d, bright); }
/* Messages ("Collect powerups"). We take the letters out of the game's picture and let them fly out of the web, to float in the free space below it. */
static struct { uint32_t sum; int age, gone; float mx, my, hh; struct sprites s; } M; static uint32_t msg_sum; static float msg_y; static uint32_t now_page; static struct sprites life;      /* the game's own picture of a life */
static void letter_add(const uint32_t *p, int nv, int step, const uint16_t *vram) { float q[4][2]; for (int i = 0; i < nv; i++) { q[i][0] = (int16_t)p[1 + i * step]; q[i][1] = (int16_t)(p[1 + i * step] >> 16); msg_sum = msg_sum * 31 + (p[2 + i * step] & 0xffff); } sprite_add(&msg_, p, nv, step, (const float (*)[2])q, vram); }
static void msg_step(void)                                                    /* once a step, after the game's shapes */
{
    if (msg_.n) { if (msg_sum != M.sum || M.gone > 12) { M.sum = msg_sum; M.age = 0; } M.gone = 0; M.s = msg_; float x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9; for (int i = 0; i < msg_.n * 6; i++) { const struct spv *v = &msg_.v[i]; if (v->x < x0) x0 = v->x; if (v->x > x1) x1 = v->x; if (v->y < y0) y0 = v->y; if (v->y > y1) y1 = v->y; }
        if (!M.age) M.mx = (x0 + x1) / 2; M.mx += ((x0 + x1) / 2 - M.mx) * .1f; M.my = (y0 + y1) / 2; M.hh = (y1 - y0) / 2; } else M.gone++;
    M.age++; msg_.n = 0; msg_sum = 7; page_t++;
}
static void dot_add(uint32_t c, uint32_t w)
{
    const float x = ((int16_t)w - bx0) * 320 / (bx1 - bx0), y = ((int16_t)(w >> 16) - by0) * 240 / (by1 - by0); if (inner(x, y) || n_wheel(0) + 6 > PANELS * 6) return;
    solid = 1; const float a = .9f; corner(x, y, c); corner(x + a, y, c); corner(x, y + a, c); corner(x + a, y, c); corner(x + a, y + a, c); corner(x, y + a, c);
}
/* The Configuration screen's pattern is 320 upright lines and 240 level ones, each shading from one colour to another. We carry it on in mirror image. */
static void weave_add(uint32_t c, float x0, float y0, float x1, float y1, uint32_t c0, uint32_t c1)
{
    (void)c; solid = 0; const int across = y0 != y1;          /* an upright line? */
    for (int k = -2; k <= 2; k++) { if (n_wheel(0) + 6 > PANELS * 6) return; float a0 = x0, b0 = y0, a1 = x1, b1 = y1; const int m = k & 1;
        if (land) { a0 = (m ? 320 - x0 : x0) + k * 320; a1 = (m ? 320 - x1 : x1) + k * 320; } else { b0 = (m ? 240 - y0 : y0) + k * 240; b1 = (m ? 240 - y1 : y1) + k * 240; }
        const float w = across ? (land && m ? -1 : 1) : 0, h = across ? 0 : (!land && m ? -1 : 1);
        corner(a0, b0, c0); corner(a1, b1, c1); corner(a0 + w, b0 + h, c0); corner(a1, b1, c1); corner(a1 + w, b1 + h, c1); corner(a0 + w, b0 + h, c0); }
    n_mesh(0) = n_wheel(0);
}
/* The high scores' sparks each fall down a column of their own, and come in again at the top. We carry them on above and below. */
static struct { int x; float y, v; uint32_t c; } spark[80]; static int n_spark;
static uint32_t low[24], edge[8][2], webcol; static int nlow, nedge;
static uint32_t whole_line(uint32_t in, uint32_t cut) { if (Y_(cut) != 239) return cut; const float dx = X_(cut) - X_(in), dy = Y_(cut) - Y_(in); float best = 3; uint32_t r = cut; for (int i = 0; i < nlow; i++) { const float ex = X_(low[i]) - X_(in), ey = Y_(low[i]) - Y_(in), off = fabsf(ex * dy - ey * dx) / (sqrtf(dx * dx + dy * dy) + .1f); if (ex * dx + ey * dy > 0 && off < best) { best = off; r = low[i]; } } return r; }
/* Video feedback, as behind GAME OVER: the game draws its last picture again, turned and a little bigger, under the new one. Its copy stops at the edge of its
   screen. We work out the turn from where the corners go, and main.c does the same to the whole of ours. */
static struct feed { int any, on, soft, n; double s[13]; float m[6], gain, x0, x1, y0, y1; } feed_[3];     /* any: the game drew something in this step. soft: it drew a picture of its picture, so soften the edge at least. m: new x = m0 x + m1 y + m2, new y = m3 x + m4 y + m5 */
#define feed(age) feed_[(w0 + 3 - (age)) % 3]
static int org[2][2] = { { 0, 0 }, { 0, 256 } }, org_at;                       /* where in video memory the game's two pictures are */
static void org_add(uint32_t w) { const int x = w & 1023, y = w >> 10 & 511; if (x % 64 || (org[0][0] == x && org[0][1] == y) || (org[1][0] == x && org[1][1] == y)) return; org[org_at][0] = x; org[org_at][1] = y; org_at ^= 1; }
static void feed_add(const uint32_t *p, int nv, int step)
{
    struct feed *f = &feed(0); f->soft = 1; const uint32_t page = p[2 + step] >> 16; const int px = (page & 15) * 64, py = (page >> 4 & 1) * 256; int mx = 0, my = 0, k; float s[4][2];
    for (int i = 0; i < nv; i++) { s[i][0] = px + (p[2 + i * step] & 255); s[i][1] = py + (p[2 + i * step] >> 8 & 255); mx += s[i][0]; my += s[i][1]; } mx /= nv; my /= nv;
    for (k = 0; k < 2 && !(mx >= org[k][0] && mx < org[k][0] + 320 && my >= org[k][1] && my < org[k][1] + 240); k++) {} if (k == 2) return;      /* not from one of the pictures */
    static const float F_[4] = { .5f, 1, 0, .25f }; float g = 0; for (int i = 0; i < nv; i++) { const uint32_t c = p[0] >> 24 & 1 ? 0x808080 : p[step == 3 ? i * 3 : 0]; g += ((c & 255) + (c >> 8 & 255) + (c >> 16 & 255)) / 384.f / nv; } if (p[0] >> 25 & 1) g *= F_[page >> 5 & 3];
    for (int i = 0; i < nv; i++) { const double x = s[i][0] - org[k][0], y = s[i][1] - org[k][1], a = X_(p[1 + i * step]), b = Y_(p[1 + i * step]); const double v[13] = { x * x, x * y, y * y, x, y, a * x, a * y, a, b * x, b * y, b, a * a, b * b }; for (int q = 0; q < 13; q++) f->s[q] += v[q]; if (!(f->n + i)) { f->x0 = f->x1 = x; f->y0 = f->y1 = y; } f->x0 = fminf(f->x0, x); f->x1 = fmaxf(f->x1, x); f->y0 = fminf(f->y0, y); f->y1 = fmaxf(f->y1, y); } f->n += nv; f->gain += g * nv;
}
static void feed_step(void)                                                   /* the turn that fits all the corners best */
{
    struct feed *f = &feed(0); if (f->n < 4 || f->x1 - f->x0 < 180 || f->y1 - f->y0 < 140) return; const double n = f->n, *s = f->s, xm = s[3] / n, ym = s[4] / n, xx = s[0] / n - xm * xm, xy = s[1] / n - xm * ym, yy = s[2] / n - ym * ym, det = xx * yy - xy * xy; if (xx < 1600 || yy < 900 || det < .2 * xx * yy) return;
    for (int k = 0; k < 2; k++) { const double *t = s + 5 + k * 3, am = t[2] / n, aa = s[11 + k] / n - am * am, ax = t[0] / n - am * xm, ay = t[1] / n - am * ym; float *m = f->m + k * 3; m[0] = (ax * yy - ay * xy) / det; m[1] = (ay * xx - ax * xy) / det; m[2] = am - m[0] * xm - m[1] * ym; if (aa - m[0] * ax - m[1] * ay > 20) return; }      /* it bends, or there are several: leave it */
    const float size = f->m[0] * f->m[4] - f->m[1] * f->m[3]; f->gain = clampf(f->gain / n, 0, .985f); f->on = size > .4f && size < 2.5f && f->gain > .2f;
}
/* The warp triangles you have collected: small pyramids, red at the top, green below and white in the middle. The game shows them at the top right of its
   own picture, which our enlarging pushes into the web's space or off the screen. So we take them out, and draw them up by the score. */
#define WARPS (48 * 3)
static struct { float v[2][WARPS][5]; int n[2], now, gone, ok, calm, bad; float top, tall; } warp = { .gone = 99 };      /* being collected; the last whole set. ok: sure it is them, as something of their colours has stood still there beside a web. Other things are green too, such as the path of a bonus round */
static int warp_hue(uint32_t c) { const int r = c & 255, g = c >> 8 & 255, b = c >> 16 & 255, m = r > g ? r > b ? r : b : g > b ? g : b; if (m < 80) return 0; if (r * 10 > m * 7 && g * 10 > m * 7 && b * 10 > m * 7) return 4; if (b * 2 > m) return 0; return r == m && g * 2 < m ? 1 : g == m && r * 2 < m ? 2 : 0; }
static int warp_add(const uint32_t *p, int nv)                                /* 1 = it is part of one */
{
    int hues = 0; for (int i = 0; i < nv; i++) { const int h = warp_hue(p[i * 2]), x = X_(p[1 + i * 2]), y = Y_(p[1 + i * 2]); if (!h || x < 170 || x > 340 || y < 0 || y > 90 || (warp.ok && (y < warp.top - 6 || y > warp.top + warp.tall + 6))) return 0; hues |= h; for (int k = 0; k < i; k++) if (abs(x - X_(p[1 + k * 2])) > 60 || abs(y - Y_(p[1 + k * 2])) > 60) return 0; }
    static const int o[6] = { 0, 1, 2, 1, 3, 2 }; int *n = &warp.n[warp.now]; const int m = nv == 4 ? 6 : 3; if (!(hues & (hues - 1)) || *n + m > WARPS) return 0;
    for (int i = 0; i < m; i++) { float *q = warp.v[warp.now][(*n)++]; const uint32_t c = p[o[i] * 2], w = p[1 + o[i] * 2]; q[0] = X_(w); q[1] = Y_(w); for (int k = 0; k < 3; k++) q[2 + k] = (c >> 8 * k & 255) / 255.f; } return warp.ok;
}
static void warp_step(void)
{
    const int n = warp.n[warp.now]; if (n) { float y0 = 1e9, y1 = -1e9; for (int i = 0; i < n; i++) { const float y = warp.v[warp.now][i][1]; y0 = fminf(y0, y); y1 = fmaxf(y1, y); }
        const int same = y1 - y0 > 8 && y1 - y0 < 50 && fabsf(y0 - warp.top) < 6 && fabsf(y1 - y0 - warp.tall) < 8; if (same) { warp.calm++; warp.bad = 0; warp.top += (y0 - warp.top) * .1f; warp.tall += (y1 - y0 - warp.tall) * .1f; } else if (!warp.ok || ++warp.bad > 10) { warp.calm = warp.ok = warp.bad = 0; warp.top = y0; warp.tall = y1 - y0; }
        if (warp.calm > 15 && P0.lines >= 8) warp.ok = 1; if (same || !warp.ok) warp.now ^= 1; warp.gone = 0; } else if (++warp.gone > 4) warp.calm = warp.ok = 0;
    warp.n[warp.now] = 0;
}
/* x, y: the top corner, in units; the right one if right = 1. h: how high */
static int SW, SH; static float un;
static void warp_draw(float x, float y, float h, int right)
{
    const int w = warp.now ^ 1, n = warp.n[w]; if (!n || !warp.ok) return; float x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9; for (int i = 0; i < n; i++) { const float *q = warp.v[w][i]; x0 = fminf(x0, q[0]); x1 = fmaxf(x1, q[0]); y0 = fminf(y0, q[1]); y1 = fmaxf(y1, q[1]); }
    static float tall = 1; tall += (fmaxf(y1 - y0, 8) - tall) * (tall < 2 ? 1 : .05f); const float k = h / tall * un, l = x * un - (right ? x1 : x0) * k, t = y * un - y0 * k;      /* an even size, though they turn */
    gUseProgram(pr_wheel); gUniform4f(U(pr_wheel, "fit"), 2 * k / SW, -2 * k / SH, 2 * l / SW - 1, 1 - 2 * t / SH); gDisable(GL_BLEND); gEnableVertexAttribArray(1); gVertexAttribPointer(0, 2, GL_FLOAT, 0, 20, warp.v[w]); gVertexAttribPointer(1, 3, GL_FLOAT, 0, 20, &warp.v[w][0][2]); gDrawArrays(GL_TRIANGLES, 0, n);
    gDisableVertexAttribArray(1); gUseProgram(pr_txt); bind(0, tex_font); gEnable(GL_BLEND); gBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}
static void set_step(void); static void set_place(uint32_t w);
static void prims(uint32_t *d, int n, const uint16_t *vram)
{
    for (int i = 0; i < n;) {
        uint32_t *p = d + i; const int c = p[0] >> 24, l = 1 + plen[c]; if ((c >= 0x48 && c < 0x50) || (c >= 0x58 && c < 0x60)) { set_step(); const int m = chain(p, n - i); if (!m) return; i += m; continue; } if ((c >= 0x80 && c < 0xe0) || i + l > n) return;
        if (c == 0xe3) set_place(p[0]); if (c >= 0x20 && c < 0x80) set_step();
        if ((c == 0x50 || c == 0x52) && (c == 0x50 ? X_(p[1]) == X_(p[3]) && Y_(p[3]) - Y_(p[1]) == 240 : Y_(p[1]) == Y_(p[3]) && X_(p[3]) - X_(p[1]) == 320)) { P0.up++; if (weave_on) { weave_add(c, X_(p[1]), Y_(p[1]), X_(p[3]), Y_(p[3]), p[0], p[2]); memset(p, 0, l * 4); } }
        else if (c == 0x3a && ++P0.mesh && wheel_on) { wheel_add(p); memset(p, 0, l * 4); }
        else if (c >= 0x20 && c < 0x40) {                                          /* a triangle or a four-sided shape */
            const int step = 1 + !!(c & 4) + !!(c & 16), nv = c & 8 ? 4 : 3, page = c & 4 ? p[2 + step] >> 16 & 0x1ff : 0; const int cover = nv == 4 && X_(p[1]) <= 0 && Y_(p[1]) <= 0 && X_(p[1 + 3 * step]) >= 319 && Y_(p[1 + 3 * step]) >= 239; if (lift && step == 2 && (c & 20) == 16 && warp_add(p, nv)) { memset(p, 0, l * 4); i += l; continue; } if (lift && !(c & 4) && !cover && ray_add(p, nv, step)) { memset(p, 0, l * 4); i += l; continue; }
            if (lift && page == 0xb0 && (p[2] >> 8 & 255) >= 128) { letter_add(p, nv, step, vram); memset(p, 0, l * 4); i += l; continue; }      /* a letter of a message */
            if (lift && c & 4 && page != 0xb0 && ((c & 0xfc) != 0x3c || P1.lines < 8) && !cover) pic_add(p, nv, step, vram);
            if (!lift && c & 4 && (page >> 7 & 3) == 2) feed_add(p, nv, step);
            if (c == 0x3c) { static const int o[5] = { 0, 1, 3, 2, 0 }; for (int k = 0; k < 4; k++) { const uint32_t a = p[1 + o[k] * 3], b = p[1 + o[k + 1] * 3]; if (Y_(a) > 239 && Y_(a) < 420) { if (nlow < 24) low[nlow++] = a; bbox(a); if (Y_(b) > 239 && nedge < 8) { edge[nedge][0] = a; edge[nedge++][1] = b; } } } }
            if (lift && page == 0xb0) for (int k = 0; k < nv; k++) p[1 + k * step] = XY(txt_x + (X_(p[1 + k * step]) - 160) * txt_kx, txt_y + (Y_(p[1 + k * step]) - 120) * txt_ky);      /* a letter of a message */
            else if (lift && !cover) for (int k = 0; k < nv; k++) p[1 + k * step] = cam(p[1 + k * step]);
        } else if (c >= 0x40 && c < 0x58) {                                   /* a line: the web */
            const int q = c & 16 ? 3 : 2; if (c & 16) { P0.lines++; if (nlow) { const uint32_t a = p[1], b = p[q]; p[q] = whole_line(a, b); p[1] = whole_line(b, a); } if (!webcol) webcol = p[0] & 0xffffff; bbox(p[1]); bbox(p[q]); } if (lift) { const int gone = line_add(p[1], p[q], p[0], c & 16 ? p[2] : p[0]); p[1] = cam(p[1]); p[q] = cam(p[q]); if (gone) memset(p, 0, l * 4); }
        } else if ((c & 0xf8) == 0x68) { if (P0.dots < 80) { const int k = P0.dots; const float y = Y_(p[1]); if (spark[k].x != X_(p[1])) spark[k].v = 0; else if (y >= spark[k].y) spark[k].v += (y - spark[k].y - spark[k].v) * .2f; spark[k].x = X_(p[1]); spark[k].y = y; spark[k].c = p[0]; } P0.dots++; if (lift) dot_add(p[0], p[1]); if (lift) p[1] = cam(p[1]); }        /* a dot: stars and sparks */
        else if (lift && ((c & 0xfc) == 0x70 || (c & 0xfc) == 0x78 || ((c & 0xfc) == 0x60 && (p[2] & 0xffff) <= 32 && p[2] >> 16 <= 32))) {      /* a small plain square: bits of an explosion */
            const int w = c < 0x64 ? p[2] & 0xffff : c < 0x78 ? 8 : 16, h = c < 0x64 ? p[2] >> 16 : w; const int x = X_(p[1]), y = Y_(p[1]); const uint32_t k = p[0] & 0xffffff, f[5] = { k | 0x28000000, XY(x, y), XY(x + w, y), XY(x, y + h), XY(x + w, y + h) }; ray_add(f, 4, 1); p[1] = cam(p[1]);
            if (c < 0x64) { const int a = lrintf(w * 320 / (bx1 - bx0)), b = lrintf(h * 240 / (by1 - by0)); p[2] = (a < 1 ? 1 : a) | (b < 1 ? 1 : b) << 16; }
        } else if ((c & 0xfc) == 0x64) {
            const int x = X_(p[1]), y = Y_(p[1]), w = p[3] & 0xffff, h = p[3] >> 16; int hud = 0;
            if (h == 18 && y == 16 && w == 16) { hud = 1; if (x == 24) P0.digit = 1; } else if (h == 18 && y == 40 && w == 24) { hud = 1; if (lift && !life.n) { const uint32_t u = p[2] & 255, v = p[2] >> 8 & 255, cl = p[2] & 0xffff0000u, pg = now_page << 16; const uint32_t q[9] = { 0x2c808080, 0, u | v << 8 | cl, 0, (u + 24) | v << 8 | pg, 0, u | (v + 18) << 8, 0, (u + 24) | (v + 18) << 8 }; static const float at[4][2] = { { 0, 0 }, { 24, 0 }, { 0, 18 }, { 24, 18 } }; sprite_add(&life, q, 4, 2, at, vram); } } else if (w == 255 && h == 42) { P0.paused = 1; hud = 1; } else if (w < 40) P0.words++; else if (h > 200) { P0.smear = 1; dim(0) = p[0] & 0xffffff; }
            if (hud && lift) { memset(p, 0, l * 4); if (nedge) { nedge--; p[0] = 0x50000000 | webcol; p[1] = cam(edge[nedge][0]); p[2] = webcol; p[3] = cam(edge[nedge][1]); } }
        }
        if (c == 0xe1) now_page = p[0] & 0x1ff; if (c == 0xe3) org_add(p[0]); if (c >= 0x20 && c < 0x80) feed(0).any = 1;
        i += l;
    }
}
/* On a very tall phone the wheel can just miss the corners, so we give its rim (the last 16 of 256 panels) one more ring, shading back inwards */
static void wheel_rim(void)
{
    if (n_wheel(0) != 256 * 6) return; float (*w)[6] = wheel(0); const float cx = w[1][0], cy = w[1][1];
    for (int q = 240; q < 256; q++) { static const int in[4] = { 1, 1, 4, 4 }; float v[4][6]; for (int i = 0; i < 4; i++) { const float *a = w[q * 6 + (i < 2 ? 0 : 2)], g = i & 1 ? 1.7f : 1; v[i][0] = cx + (a[0] - cx) * g; v[i][1] = cy + (a[1] - cy) * g; memcpy(v[i] + 2, i & 1 ? w[q * 6 + in[i]] + 2 : a + 2, 16); }
        static const int o[6] = { 0, 1, 2, 1, 3, 2 }; for (int i = 0; i < 6; i++) memcpy(w[n_wheel(0)++], v[o[i]], sizeof v[0]); }
}
/* 1b. Which shapes belong to which picture. In a busy scene, such as a bonus round, the game draws a new picture only every second or third step. So a set
   of shapes lasts from one picture to the next, however many steps that takes, and we show the set of the picture now on the screen. The game draws into two
   places in turn, and the core tells us which of them it shows (show). */
static int set_n, set_seen = -1, set_at[3] = { -1, -1, -1 }, set_open, step_new, idle, spot = -1, places, can_show, show_new;
static int place_of(unsigned x, unsigned y) { return x / 64 | (y >= 240) << 4; }
static void set_end(void) { if (!set_open) return; set_open = 0; wheel_rim(); feed_step(); warp_step(); msg_step(); P1 = P0; lift = phone && P1.digit; wheel_on = P1.mesh >= 40; weave_on = !P1.digit && P1.up >= 500; n_spark = !P1.digit && P1.dots == 64 ? 64 : 0; }
static void set_begin(void)
{
    set_end(); set_open = 1; set_n++; if (set_seen >= 0 && can_show) shown_lag = set_n - set_seen > 2 ? 2 : set_n - set_seen; bx0 = tb[0]; bx1 = tb[1]; by0 = tb[2]; by1 = tb[3];
    memset(&P0, 0, sizeof P0); P0.x0 = P0.y0 = 999; P0.x1 = P0.y1 = -999; nlow = nedge = 0; webcol = 0; w0 = (w0 + 1) % 3; memset(&feed(0), 0, sizeof feed(0)); n_wheel(0) = n_mesh(0) = n_huge(0) = spr(0).n = 0; if (P1.digit) life.n = 0; dim(0) = 0; memmove(ub[1], ub[0], sizeof ub[0] * 3); const float b[4] = { lift ? bx0 : 0, lift ? bx1 : 320, lift ? by0 : 0, lift ? by1 : 240 }; memcpy(ub[0], b, sizeof b); set_at[w0] = spot;
}
/* before each shape: does it start a new picture? */
static void set_step(void)
{
    if (!can_show) return; if (!set_open || (spot >= 0 && spot != set_at[w0]) || (step_new && set_seen == set_n) || idle > 12) set_begin(); step_new = idle = 0;
}
static void set_place(uint32_t w) { const int p = place_of(w & 1023, w >> 10 & 511); if (places >> p & 1) spot = p; }      /* somewhere never shown is not a picture */
static void show(int x, int y)
{
    const int p = place_of(x & 1023, y & 511); can_show = 1; if (!(places >> p & 1)) { places |= 1 << p; if (spot < 0) spot = p; }
    for (int a = 0; a < 3 && a < set_n; a++) if (set_at[(w0 + 3 - a) % 3] == p) { if (!a) set_end(); if (set_seen != set_n - a) show_new = 1; set_seen = set_n - a; shown_lag = a; return; }
}
static void prims_start(void) { step_new = 1; if (!can_show) { set_begin(); show_new = 1; } }
static void prims_end(void) { if (!can_show) set_end(); else if (++idle == 12) { set_begin(); set_end(); set_seen = set_n; shown_lag = 0; show_new = 1; } else if (idle > 1 && M.s.n) M.age++; }

/* ---- 2. where everything goes. Sizes of buttons and text are in units: the short side of the screen is 400 units */
static int SW = 640, SH = 480; static float un = 1, uw = 640, uh = 480, in_t, in_l;       /* the screen; pixels in a unit; the screen in units; the room the camera's cut-out takes */
static float pad_top;                                                                                     /* the part we may use ends here, in pixels: the bottom, or a FlipPad's top edge */
static float vsx = 1, vsy = 1, vox, voy, map_[4]; static int view_snap = 1, whole;
struct btn { float x, y, w, h; }; static struct btn b_menu, b_auto, b_zap;
static int flippad(void) { return O[O_PAD].v; }
static void view_size(void)
{
    static int mm, cut, t; if (t-- <= 0) { mm = java_int("heightMm"); cut = java_int("cutout"); t = 60; }
    land = SW > SH; un = (land ? SH : SW) / 400.f; pad_top = SH; in_t = land ? 0 : cut / un; in_l = land ? cut / un : 0;
    if (flippad() && !land) {       /* an 8BitDo FlipPad: its top edge is 57 mm above the phone's bottom edge (measured on 8BitDo's drawing), and the screen starts about 3.5 mm above that */
        float px = mm > 5000 && mm < 30000 ? SH / (mm / 100.f) : SW / 68.f; pad_top = clampf(SH - (57 + 2 - 3.5f + (O[O_PADEDGE].v - 6)) * px, SH * .41f, SH * .8f);
    }
    uw = SW / un; uh = pad_top / un; if (uw < 1) uw = 1;
    b_menu = (struct btn){ uw - 62 - in_l * .4f, in_t + 8, 54, 40 }; b_auto = (struct btn){ 12 + in_l, uh - 68, 104, 54 }; b_zap = (struct btn){ uw - 116 - in_l * .4f, uh - 68, 104, 54 };
}
static void rec_view(float *b, int what) { if (!what) memcpy(b, ub[shown_lag], sizeof ub[0]); else if (what == 2) { memcpy(b, tb, sizeof tb); } else { memcpy(tb, b, sizeof tb); bx0 = b[0]; bx1 = b[1]; by0 = b[2]; by1 = b[3]; for (int i = 0; i < 4; i++) memcpy(ub[i], b, sizeof ub[0]); } }
static float preview_top(void) { return in_t + (uh - in_t) * (land ? .5f : .56f); }      /* while trying an effect the list begins here, and the picture is above it */
static void view(int stepped)
{
    const int play = ingame > .3f && P1.digit && !whole, zoom = play && O[O_PIC].v; const float W = SW, H = previewing ? preview_top() * un : pad_top; static int gone;
    float x0 = 0, x1 = 320, y0 = 0, y1 = 240; gone = playing_ && P1.lines >= 8 ? 0 : gone + stepped;
    if (zoom && gone < 25) {
        x0 = P1.x0; x1 = P1.x1; y0 = P1.y0; y1 = P1.y1; if (P1.lines < 8 || x1 - x0 > 700 || y1 - y0 > 500 || gone) { x0 = tb[0]; x1 = tb[1]; y0 = tb[2]; y1 = tb[3]; }
        else { float mx = (x1 - x0) * .075f + 4, my = (y1 - y0) * .075f + 4; x0 -= mx; x1 += mx; y0 -= my; y1 += my; if (x1 - x0 < 150) { mx = (x0 + x1) / 2; x0 = mx - 75; x1 = mx + 75; } if (y1 - y0 < 110) { my = (y0 + y1) / 2; y0 = my - 55; y1 = my + 55; } }
    }
    if (stepped && !previewing) { const float q = view_snap ? 1 : .06f, r = view_snap ? 1 : .25f; tb[0] += (x0 - tb[0]) * (x0 < tb[0] ? r : q); tb[1] += (x1 - tb[1]) * (x1 > tb[1] ? r : q); tb[2] += (y0 - tb[2]) * (y0 < tb[2] ? r : q); tb[3] += (y1 - tb[3]) * (y1 > tb[3] ? r : q); }
    /* the room for the web, in pixels */
    const int touchy = !flippad() && !previewing; float ry = in_t * un, rh = H - ry; if (play) { if (land) { rh = H; ry = 0; } else { ry = (in_t + 78) * un; rh = H - ry - (touchy ? 74 : 4) * un; } }
    /* pixels for each step of the game's scene: the same across and down, so a circle stays a circle */
    static float sc, mid_y; const float bw = tb[1] - tb[0], bh = tb[3] - tb[2], want = W / bw < rh / bh ? W / bw : rh / bh, q = view_snap ? 1 : stepped ? .2f : 0; sc += (want - sc) * q; mid_y += (ry + rh / 2 - mid_y) * q; view_snap = 0;
    const float *u = ub[shown_lag]; vsx = sc * (u[1] - u[0]) / 320; vsy = sc * (u[3] - u[2]) / 240; vox = W / 2 - 160 * vsx; voy = mid_y - 120 * vsy;
    map_[0] = W / (320 * vsx); map_[1] = SH / (240 * vsy); map_[2] = -vox / (320 * vsx); map_[3] = -voy / (240 * vsy);
    txt_kx = clampf(W * .95f / 300, 0, H * .8f / 240) / vsx; txt_ky = txt_kx * vsx / vsy; txt_x = 160; txt_y = 120;
    { static float at; const float web = mid_y + bh * sc * .5f, free_ = H - (touchy ? 74 : 4) * un - web, y = land ? H * .84f : web + clampf(free_ * .36f, 14 * un, 90 * un); at = view_snap || !at ? y : at + (y - at) * .1f; msg_y = clampf(at, 0, H - 26 * un); }
}
/* a place in the game's picture (0..1) to a place on the screen (0..1) */
static float gx(float x) { return (x - map_[2]) / map_[0]; } static float gy(float y) { return (y - map_[3]) / map_[1]; }

/* ---- the phone's motor. One thing at a time: a new one replaces what is playing, so the less important ones wait their turn or are left out. The feel of each is in X3Activity.java. */
static int hap_kind = -1; static float hap_amp;
static void haptic(int kind, float strength) { if (phone && O[O_HAPT].v && kind >= hap_kind) { hap_kind = kind; hap_amp = strength; } }
static void hap_send(void)                                                    /* at most one a step */
{
    static const short lasts[H_N] = { 12, 16, 16, 24, 40, 70, 60, 160, 170, 330, 620, 380, 620 }, apart_[H_N] = { 28, 90, 40, 250, 60, 60, 600, 600, 80, 80, 900, 80, 300 }; static Uint32 until, seen[H_N]; static int now_kind = -1;
    const int k = hap_kind; const Uint32 t = SDL_GetTicks(); hap_kind = -1; if (k < 0 || !O[O_HAPT].v || (seen[k] && t - seen[k] < (Uint32)apart_[k]) || (now_kind > k && (Sint32)(until - t) > 0)) return;
    float a = hap_amp * (float[]){ 0, .42f, .7f, 1 }[O[O_HAPT].v]; if (k == H_TICK && t - seen[k] < 70) a *= .7f;                /* racing round the web: lighter, or it is only a buzz */
    seen[k] = t ? t : 1; until = t + lasts[k]; now_kind = k; java_do("haptic", 1, k | (int)(clampf(a, .05f, 1) * 255) << 8); if (testing || getenv("X3_HAPTIC")) printf("haptic %u %d %.2f\n", t, k, a);
}
static void lane_feel(float at, int depth)                                    /* once a step: at = the claw's place, in lanes, or -1 when not playing. depth: 40 on the rim, less in a jump */
{
    static int lane = -1, up; if (at < 0) { lane = -1; up = 0; return; } if (lane < 0) lane = (int)at;
    float d = at - (lane + .5f); if (d > 8) d -= 16; if (d < -8) d += 16; if (fabsf(d) > .56f) { lane = (int)at; if (O[O_LANES].v) haptic(H_TICK, up ? .5f : 1); }      /* a little past the line, so that resting on it does not rattle */
    if (!up && depth < 37) { up = 1; haptic(H_JUMP, 1); } else if (up && depth >= 39) { up = 0; haptic(H_LAND, 1); }
}

/* ---- 3. fingers */
enum { R_NONE, R_FIRE, R_MENU, R_AUTO, R_ZAP, R_SWIPE, R_LIST };
static float thumb_dx;                                                        /* how far a firing finger has gone sideways since the last step */
static struct finger { SDL_FingerID id; int on, role, moved; float x, y, x0, y0; Uint32 t; float hx; } F[5]; static int hold_jump, hold_zap; static Uint32 last_tap; static float tap_x, tap_y, list_y; static int queue_[8], qn, qt;
static struct { int on; float x, y; } early;                                   /* the newest touch, kept for the screens before the game: a quick tap can be over before they look */
static int inside(const struct btn *b, float x, float y, float m) { return x >= b->x - m && x < b->x + b->w + m && y >= b->y - m && y < b->y + b->h + m; }
static void press(int bit) { if (qn < 8) queue_[qn++] = bit; }                /* press and let go, one after the other: for the game's menus */
static uint16_t phone_bits(void)                                             /* once a step */
{
    uint16_t p = 0; const int play = ingame > .3f && P1.digit; if (qn) { if (qt < 4) p |= 1 << queue_[0]; if (++qt >= 8) { qt = 0; memmove(queue_, queue_ + 1, --qn * sizeof *queue_); } }
    if (!play) { hold_jump = hold_zap = 0; return p; }
    if (O[O_AUTO].v && !flippad()) p |= 1; for (int i = 0; i < 5; i++) if (F[i].on && F[i].role == R_FIRE) p |= 1;
    if (hold_jump > 0) { hold_jump--; p |= 1 << 8; } if (hold_zap > 0) { hold_zap--; p |= 1 << 1; } return p;
}
static void list_tap(float x, float y);
static void touch(int kind, SDL_FingerID id, float nx, float ny)              /* 0 down, 1 move, 2 up; places 0..1 */
{
    const float x = nx * SW / un, y = ny * SH / un; struct finger *f = 0; for (int i = 0; i < 5; i++) if (F[i].on && F[i].id == id) f = &F[i];
    const int play = ingame > .3f && P1.digit;
    if (kind == 0) {
        if (!f) for (int i = 0; i < 5 && !f; i++) if (!F[i].on) f = &F[i]; if (!f) return; *f = (struct finger){ id, 1, R_NONE, 0, x, y, x, y, SDL_GetTicks(), x }; early.on = 1; early.x = x; early.y = y;
        if (menu) { f->role = inside(&b_menu, x, y, 6) ? R_MENU : R_LIST; }
        else if (inside(&b_menu, x, y, 8)) f->role = R_MENU;
        else if (play && flippad()) f->role = R_NONE;
        else if (play && inside(&b_auto, x, y, 4)) { f->role = R_AUTO; O[O_AUTO].v ^= 1; haptic(H_CLICK, 1); cfg_save(); say(O[O_AUTO].v ? "Autofire on" : "Autofire off: touch to fire"); }
        else if (play && inside(&b_zap, x, y, 4)) { f->role = R_ZAP; hold_zap = 6; }
        else if (play && P1.paused) press(3);
        else if (play) { f->role = R_FIRE; if (f->t - last_tap < 300 && fabsf(x - tap_x) < 90 && fabsf(y - tap_y) < 90) { hold_jump = 6; last_tap = 0; if (testing) printf("double tap: jump\n"); } else { last_tap = f->t; tap_x = x; tap_y = y; } }
        else f->role = R_SWIPE;
    } else if (f && kind == 1) {
        const float dx = x - f->x0, dy = y - f->y0;
        if (f->role == R_SWIPE && (fabsf(dx) > 34 || fabsf(dy) > 34)) { press(fabsf(dx) > fabsf(dy) ? (dx < 0 ? 6 : 7) : dy < 0 ? 4 : 5); f->x0 = x; f->y0 = y; f->moved = 1; }
        if (f->role == R_LIST) { if (f->moved || fabsf(dy) > 12) { f->moved = 1; list_y -= y - f->y; } }
        if (f->role == R_FIRE) { if (fabsf(x - f->hx) > .7f) { thumb_dx += x - f->hx; f->hx = x; } }
        f->x = x; f->y = y;
    } else if (f) {
        f->on = 0; if (f->role == R_MENU && inside(&b_menu, x, y, 20)) { menu = !menu; haptic(H_CLICK, 1); hap_send(); if (!menu) cfg_save(); }
        if (f->role == R_SWIPE && !f->moved && SDL_GetTicks() - f->t < 700) { press(0); if (!started) press(3); }
        if (f->role == R_LIST && !f->moved && menu) list_tap(x, y);
    }
}

/* Steering with a thumb. The claw follows the thumb like a dial: so far across the screen is so many lanes round the web, however fast you go.
   The game itself knows six speeds: 1, 2, 3, 4, 6 or 8 sixteenths of a lane in a step. We know exactly where the claw is (a lane, and a
   fraction of one), so each step we pick the speed that brings it to where the thumb wants it. When the thumb rests, the claw settles in the
   middle of its lane, so a shaky thumb does not make it flicker between two. */
static float claw_at, claw_want; static int claw_known, thumb_out, thumb_rest, steered;
static float thumb_x0, thumb_y0, thumb_x, thumb_y; static int thumb_down;
static void thumb(void)                                                       /* once a step, before the game runs */
{
    static float last; static int stuck; thumb_down = 0; for (int i = 0; i < 5; i++) if (F[i].on && F[i].role == R_FIRE) { thumb_down = 1; thumb_x0 = F[i].x0; thumb_y0 = F[i].y0; thumb_x = F[i].x; thumb_y = F[i].y; break; }
    const float moved = thumb_dx * (O[O_TREV].v ? -1 : 1) / (27 - O[O_THUMB].v * 2.2f); thumb_dx = 0; const int was = thumb_out; thumb_out = 0;
    if (!ram || !playing_ || O[O_STEER].v || flippad()) { claw_known = 0; return; }
    const uint32_t a = r32(A_NODES) & 0x1fffff; const float now = r16(a + 0x26) + (uint16_t)r16(a + 0x28) / 65536.f; if (!claw_known) { claw_known = 1; last = now; claw_at = claw_want = now; stuck = 0; }
    float d = now - last; if (d > 4) d -= 16; if (d < -4) d += 16; claw_at += d; last = now;
    static int edge; if (fabsf(d) > .01f) edge = 0; if (was && fabsf(d) < .01f) { if (++stuck > 2) { claw_want = claw_at; stuck = 0; if (!edge && thumb_rest < 4 && !P1.paused) { haptic(H_EDGE, 1); edge = 1; } } } else stuck = 0;       /* the end of an open web */
    if (moved) { if (thumb_rest > 7) claw_want = claw_at; claw_want = clampf(claw_want + moved, claw_at - 8, claw_at + 8); thumb_rest = 0; steered = 1; } else if (++thumb_rest == 8 || (!thumb_down && thumb_rest < 8)) { claw_want = floorf(claw_want) + .5f; thumb_rest = 8; }
    const float e = (claw_want - claw_at) * 16; const int n = (int)(fabsf(e) + .4f); static const int ax[9] = { 0, 4000, 4500, 5000, 6000, 6000, 7000, 7000, 8000 }; thumb_out = n ? (e > 0 ? -1 : 1) * ax[n > 8 ? 8 : n] : 0;
}
static int thumb_twist(void)
{
    if (flippad() || !thumb_down) return playing_ && !flippad() ? thumb_out : 0; if (playing_) return thumb_out;
    const float dx = (thumb_x - thumb_x0) * (O[O_TREV].v ? -1 : 1); return ingame > .3f && fabsf(dx) > 18 ? (dx > 0 ? -1 : 1) * (int)clampf(3300 + fabsf(dx) * 40, 0, 8000) : 0;      /* in flight between levels: like a stick */
}

/* ---- 4. tilting */
static SDL_Sensor *accel; static float acc_[3], tilt_x, tilt_y, rest_y = .6f; static int has_tilt;
static void tilt_open(void) { if (SDL_InitSubSystem(SDL_INIT_SENSOR)) { printf("sensors: %s\n", SDL_GetError()); return; } for (int i = 0; i < SDL_NumSensors(); i++) if (SDL_SensorGetDeviceType(i) == SDL_SENSOR_ACCEL && !accel) accel = SDL_SensorOpen(i); printf("tilt: %s\n", accel ? SDL_SensorGetName(accel) : "no accelerometer"); }
static void tilt_in(const float *a) { has_tilt = 1; for (int i = 0; i < 3; i++) acc_[i] += (a[i] - acc_[i]) * .45f; }
static void tilt(void)                                                      /* once a frame: -1..1 left to right, and away from or towards you */
{
    static int rot, t; if (t-- <= 0) { rot = java_int("rotation"); t = 15; } if (!has_tilt) return;
    const float g = sqrtf(acc_[0] * acc_[0] + acc_[1] * acc_[1] + acc_[2] * acc_[2]); if (g < 2) return;
    const float sx = rot == 1 ? -acc_[1] : rot == 3 ? acc_[1] : rot == 2 ? -acc_[0] : acc_[0], sy = rot == 1 ? acc_[0] : rot == 3 ? -acc_[0] : rot == 2 ? -acc_[1] : acc_[1];     /* as the screen is turned */
    tilt_x = -sx / g; const float py = atan2f(sy, fabsf(acc_[2]) + .01f); if (playing_) rest_y += (py - rest_y) * .01f; tilt_y = rest_y - py;
}
static void tilt_centre(void) { rest_y += -tilt_y; }
static int tilt_twist(void)
{
    if (!has_tilt || flippad() || ingame < .3f) return 0; const float dead = sinf((1 + O[O_TDEAD].v * .7f) * .01745f), full = sinf((34 - O[O_TSPEED].v * 2.4f) * .01745f); float m = fabsf(tilt_x); if (m < dead) return 0;
    m = powf(clampf((m - dead) / (full - dead), 0, 1), 1 + O[O_CURVE].v * .08f); const float t = TW_MIN + m * (1200 + O[O_STICK].v * 350); return (int)((tilt_x > 0) == !O[O_TREV].v ? -t : t);
}
static int phone_twist(void) { return O[O_STEER].v ? tilt_twist() : thumb_twist(); }
static uint16_t tilt_bits(void)                                              /* the flight between levels also needs up and down */
{
    if (flippad() || playing_ || ingame < .3f) return 0; uint16_t p = 0;
    if (!O[O_STEER].v) { if (!thumb_down) return 0; const float x = (thumb_x - thumb_x0) * (O[O_TREV].v ? -1 : 1), y = thumb_y - thumb_y0; if (x < -30) p |= 1 << 6; if (x > 30) p |= 1 << 7; if (y < -30) p |= 1 << 4; if (y > 30) p |= 1 << 5; return p; }
    if (!has_tilt) return 0; const float r = O[O_TREV].v ? -tilt_x : tilt_x; if (r < -.12f) p |= 1 << 6; if (r > .12f) p |= 1 << 7; if (tilt_y > .14f) p |= 1 << 4; if (tilt_y < -.14f) p |= 1 << 5; return p;
}

/* ---- drawing over the game */
static void textz(float x, float y, float z, const char *s) { for (; *s; s++, x += 10 * z) { int c = *s - 32; if (c > 0 && c < 96) rect(x, y, 10 * z, 20 * z, (c % 16 + .02f) / 16.f, (c / 16 + .01f) / 6.f, .96f / 16, .98f / 6); } }
static void centre(float x, float y, float z, const char *s) { textz(x - strlen(s) * 5 * z, y, z, s); }
static void button_draw(const struct btn *b, const char *s, int lit, float r, float g, float bl)
{
    box(b->x, b->y, b->w, b->h, r, g, bl, lit ? .45f : .10f); rect(b->x, b->y, b->w, 2, -1, -1, 0, 0); rect(b->x, b->y + b->h - 2, b->w, 2, -1, -1, 0, 0); rect(b->x, b->y, 2, b->h, -1, -1, 0, 0); rect(b->x + b->w - 2, b->y, 2, b->h, -1, -1, 0, 0); text_out(r, g, bl, .75f);
    centre(b->x + b->w / 2, b->y + b->h / 2 - 13, 1.3f, s); text_out(1, 1, 1, lit ? 1 : .8f);
}
static void burger(void) { for (int i = 0; i < 3; i++) rect(b_menu.x + 14, b_menu.y + 9 + i * 9, 26, 3, -1, -1, 0, 0); text_out(1, 1, 1, .7f); }
static void stars(float show)                                                      /* the game's stars stop at the edges of its picture: these carry on */
{
    static float st[110][3]; static int init; if (!init) { init = 1; for (int i = 0; i < 110; i++) { st[i][0] = rand() % 1000 / 1000.f; st[i][1] = rand() % 1000 / 1000.f; st[i][2] = .3f + rand() % 100 / 140.f; } }
    const float cx = gx(.5f), cy = gy(.5f), top = voy / un, bot = (voy + 240 * vsy) / un, lf = vox / un, rt = (vox + 320 * vsx) / un;
    for (int i = 0; i < 110; i++) { float *q = st[i]; const float dx = q[0] - cx, dy = q[1] - cy; if (!menu) { q[0] += dx * .0014f * q[2]; q[1] += dy * .0014f * q[2]; } if (q[0] < 0 || q[0] > 1 || q[1] < 0 || q[1] > 1) { q[0] = rand() % 1000 / 1000.f; q[1] = rand() % 1000 / 1000.f; }
        const float x = q[0] * uw, y = q[1] * SH / un; if (x > lf + 8 && x < rt - 8 && y > top + 10 && y < bot - 10) continue; rect(x, y, 1 + q[2], 1 + q[2], -1, -1, 0, 0); }
    text_out(.75f, .8f, 1, .55f * show);
}
static void sparks(void)
{
    const float px = vsx / un, py = vsy / un, ox = vox / un, oy = voy / un;
    for (int q = 0; q < 6; q++) { for (int i = 0; i < n_spark; i++) for (int k = -2; k <= 2; k++) for (int j = -1; j <= 1; j++) { if (!land && j) continue; const float y = spark[i].y + k * 240 - q * (spark[i].v + .4f) * 1.3f; if (y >= 0 && y < 240 && !j) continue; const float sx = ox + (spark[i].x + j * 320) * px, sy = oy + y * py; if (sy < -4 || sy > SH / un || sx < -4 || sx > uw) continue; rect(sx, sy, px, py * (q ? 1 : 1.4f), -1, -1, 0, 0); }
        const uint32_t c = spark[0].c; text_out((c & 255) / 255.f, (c >> 8 & 255) / 255.f, (c >> 16 & 255) / 255.f, 1 - q * .16f); }
}
static void msg_draw(void)
{
    if (!M.s.n || M.gone > 14 || !(ingame > .3f && P1.digit)) return; const float k = SW < pad_top * 1.2f ? SW * .95f / 300 : pad_top * 1.05f / 300, in = clampf(M.age / 26.f, 0, 1), e = 1 - (1 - in) * (1 - in) * (1 - in), out = 1 - M.gone / 15.f;
    const float home = voy + 120 * vsy, sc = k * (.22f + .78f * e) * (1 + .12f * (1 - out)), drift = land ? 0 : clampf((M.age - 26) * .11f, 0, 34) * un + sinf(M.age * .045f) * 3 * un, y = home + (msg_y - home) * e + drift * e, x = SW / 2.f + (M.mx - 160) * sc;
    const float ax = 2 * sc / SW, ay = -2 * sc / SH, cx = 2 * x / SW - 1 - M.mx * ax, cy = 1 - 2 * y / SH - M.my * ay, b = out * clampf(M.age / 7.f, 0, 1);
    for (int i = 0; i < 8; i++) { const float r = (i & 1 ? 2.6f : 1.4f) * un, t = i * .7854f; sprites_draw(&M.s, ax, ay, cx + 2 * r * cosf(t) / SW, cy + 2 * r * sinf(t) / SH, b * .04f * (.6f + O[O_GLOW].v * .12f)); } sprites_draw(&M.s, ax, ay, cx, cy, b);      /* a soft glow, then the letters */
}
static void phone_hud(void)
{
    char s[64]; const float x = 14 + in_l, y = in_t + 8; const int play = ingame > .3f && P1.digit;
    if (play) {
        snprintf(s, sizeof s, "%ld", score); textz(x + 1, y + 1, 1.9f, s); text_out(0, 0, 0, .7f); textz(x, y, 1.9f, s); text_out(1, 1, 1, .95f);
        if (life.n) { const float k = 1.25f * un, ax = 2 * k / SW, ay = -2 * k / SH; for (int i = 0; i < lives && i < 8; i++) sprites_draw(&life, ax, ay, 2 * (x - 1 + i * 30) * un / SW - 1, 1 - 2 * (y + 36) * un / SH, 1); gUseProgram(pr_txt); bind(0, tex_font); gEnable(GL_BLEND); gBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }      /* a claw for each life */
        snprintf(s, sizeof s, "LEVEL %d", level + 1); if (land) textz(x, y + 62, 1, s); else textz(uw - 76 - strlen(s) * 10, y + 8, 1, s); text_out(.5f, .85f, 1, .8f); if (land) warp_draw(x + strlen(s) * 10 + 14, y + 58, 26, 0); else warp_draw(uw - 76, y + 32, 28, 1);
        if (!flippad()) { button_draw(&b_auto, O[O_AUTO].v ? "AUTO ON" : "AUTO", O[O_AUTO].v, .3f, 1, .5f); button_draw(&b_zap, "ZAP", hold_zap > 0, 1, .55f, .2f); if (r16(A_ZAP) <= 0) { box(b_zap.x, b_zap.y, b_zap.w, b_zap.h, 0, 0, 0, .5f); } }
        if (!steered && toast_t <= 0 && !O[O_STEER].v && !flippad() && !P1.paused) { centre(uw / 2, uh - (land ? 40 : 108), 1, "Slide your thumb to steer"); text_out(1, 1, 1, .8f); }
        if (P1.paused) { centre(uw / 2, uh / 2 - 30, 3, "PAUSED"); text_out(.4f, 1, .4f, 1); if (!flippad()) { centre(uw / 2, uh / 2 + 36, 1, "Tap to go on"); text_out(1, 1, 1, .9f); } }
        if (O[O_BULLET].v && playing_ && charge < 1) { box(x, y + 62 + (land ? 24 : 0), 100, 3, 1, 1, 1, .15f); box(x, y + 62 + (land ? 24 : 0), bt_left ? bt_left * 100 / 32.f : charge * 100, 3, .3f, .8f, 1, .8f); }
    } else if (!flippad() && !land && SDL_GetTicks() / 600 % 8 != 7) { centre(uw / 2, uh - 40, 1, started ? "Swipe to move, tap to choose" : "Tap to start"); text_out(.6f, .75f, 1, .7f); }
    burger();
}

/* the menu: big rows, scrolled with a finger; or with a pad */
#define ROW (page < 0 ? 72.f : 46.f)
static int P1_paused(void) { return P1.paused; }
static void list_area(float *top, float *bot) { *top = previewing ? preview_top() : in_t + 56; *bot = uh - 46; }
static void list_tap(float x, float y)
{
    if (over) { over_tap(x, y); return; } float top, bot; list_area(&top, &bot); if (y < top && page >= 0) { page_go(-1); haptic(H_CLICK, 1); hap_send(); return; } if (y < top || y > bot) return; const int k = (int)((y - top + list_y) / ROW); if (k < 0 || k >= n_rows ) return; menu_at = k; const int it = menu_row(k); if (it < O_N || it == O_N) { const float side = uw * .5f; if (x < side) { if (it == O_N) menu_do(B_EAST); return; } menu_do(x < uw * .75f ? B_LEFT : B_RIGHT); } else menu_do(B_EAST);
    haptic(it == O_HAPT ? H_LAND : H_CLICK, 1); hap_send();          /* in the menu the game is not running, so send it now. Changing the vibration lets you feel it */
}
static void list_draw(void)
{
    char s[96]; float top, bot; list_area(&top, &bot); const float all = n_rows * ROW; static int was; static float glide; if (list_y > all - (bot - top)) list_y = all - (bot - top); if (list_y < 0) list_y = 0;
    static int low; if (was != menu_at || low != previewing) { was = menu_at; if (low != previewing && previewing) list_y = (menu_at - 1) * ROW; low = previewing; if (list_y > all - (bot - top)) list_y = all - (bot - top); if (list_y < 0) list_y = 0; if (menu_at * ROW < list_y) list_y = menu_at * ROW; if ((menu_at + 1) * ROW > list_y + bot - top) list_y = (menu_at + 1) * ROW - (bot - top); } (void)glide;
    if (previewing) { box(0, top - 6, uw, SH / un - top + 6, .01f, .01f, .06f, .84f); box(0, top - 6, uw, 2, .2f, 1, .5f, .9f); } else box(0, 0, uw, SH / un, .01f, .01f, .06f, .84f); if (page >= 0) { const float w = 50 + strlen(heads[page]) * 13; if (previewing) box(4 + in_l, in_t + 4, w, 40, 0, 0, .05f, .75f); snprintf(s, sizeof s, "< %s", heads[page]); textz(14 + in_l, in_t + 10, 1.3f, s); text_out(1, .36f, .94f, 1); } if (!previewing) { if (page < 0) { textz(14 + in_l, in_t + 10, 1.3f, "Tx3 " VERSION); text_out(.3f, 1, .6f, 1); } if (xa_off) { snprintf(s, sizeof s, "%s%s", mus_name, mus_mark ? " *" : ""); textz(14 + in_l, in_t + 39, .75f, s); text_out(1, .8f, .3f, 1); } }
    gEnable(GL_SCISSOR_TEST); gScissor(0, (int)(SH - bot * un), SW, (int)((bot - top) * un));
    for (int k = 0; k < n_rows; k++) { const float y = top + k * ROW - list_y; if (y < top - ROW || y > bot) continue; const int i = menu_row(k), act = i >= O_N; if (i >= HEAD) { const int on = k == menu_at; box(4 + in_l, y + 3, uw - 8 - in_l, ROW - 6, on ? .12f : .3f, on ? .24f : .4f, on ? .75f : .8f, on ? .8f : .13f);
            textz(14 + in_l, y + 10, 1.5f, heads[i - HEAD]); textz(uw - 28, y + 20, 1.5f, ">"); text_out(1, .36f, .94f, 1); const char *h = row_help(i); const float w = uw - 60 - in_l, z = strlen(h) * 9 > w ? w / (strlen(h) * 10) : .9f; textz(14 + in_l, y + 43, z, h); text_out(1, 1, 1, .7f); continue; } const float hx = uw * .5f, qx = uw * .75f;
        if (k == menu_at) box(4 + in_l, y + 2, uw - 8 - in_l, ROW - 4, .12f, .24f, .75f, .8f); else box(4 + in_l, y + 2, uw - 8 - in_l, ROW - 4, .3f, .4f, .8f, .13f);
        const char *nm = act ? extra[i - O_N] : O[i].name; float z = 1.1f, room = (act && i != O_N ? uw : hx) - 24 - in_l; if (strlen(nm) * 10 * z > room) z = room / (strlen(nm) * 10); textz(14 + in_l, y + ROW / 2 - 10 * z, z, nm); text_out(act ? .5f : 1, 1, act ? .7f : 1, 1);
        if (!act || i == O_N) { if (act) snprintf(s, sizeof s, "LEVEL %d", best_at + 1); else if (O[i].names) snprintf(s, sizeof s, "%s", O[i].names[O[i].v]); else if (i == O_PADEDGE) snprintf(s, sizeof s, "%+d mm", O[i].v - 6); else if (!O[i].v) strcpy(s, "OFF"); else snprintf(s, sizeof s, "%d", O[i].v);
            textz(hx + 4, y + 8, 1.5f, "<"); textz(uw - 26, y + 8, 1.5f, ">"); text_out(.4f, .8f, 1, .9f); z = 1.1f; room = uw - hx - 60; if (strlen(s) * 10 * z > room) z = room / (strlen(s) * 10); centre(qx - 1, y + ROW / 2 - 10 * z, z, s); text_out(1, 1, .7f, 1); }
    }
    gDisable(GL_SCISSOR_TEST); { const int it = menu_row(menu_at); const char *h = page < 0 ? "" : row_help(it); const float room = (uw - 24 - in_l) / 9; char a[64]; int n = strlen(h); if (n > room) { n = room; while (n > 0 && h[n] != ' ') n--; } snprintf(a, sizeof a, "%.*s", n, h); textz(12 + in_l, bot + (h[n] ? 3 : 12), .9f, a); if (h[n]) textz(12 + in_l, bot + 23, .9f, h + n + 1); text_out(1, .9f, .5f, 1); }
    textz(b_menu.x + 15, b_menu.y + 4, 1.6f, "X"); text_out(1, 1, 1, .9f);
}
static void phone_text(void)
{
    char s[96]; static float show; show += (((P1.dots > 100 && !P1.digit) ? 1 : ingame) - show) * .1f; if (!menu && show > .02f) stars(show); if (n_spark) sparks(); if (!menu && M.s.n) { msg_draw(); gUseProgram(pr_txt); bind(0, tex_font); gEnable(GL_BLEND); gBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); } if (menu && over) { over_draw(); textz(b_menu.x + 15, b_menu.y + 4, 1.6f, "X"); text_out(1, 1, 1, .9f); } else if (menu) list_draw(); else phone_hud();
    if (O[O_FPS].v && !menu) { snprintf(s, sizeof s, "%.0f FPS %.1fms", shown_fps, work_ms); textz(uw - 8 - strlen(s) * 8, in_t + 52, .8f, s); text_out(1, 1, .3f, .8f); }
    if (toast_t > 0) { toast_t--; const float a = clampf(toast_t / 30.f, 0, 1); float z = 1; if (strlen(toast) * 10 > uw - 30) z = (uw - 30) / (strlen(toast) * 10); const float w = strlen(toast) * 10 * z, y = menu ? uh - 44 : uh - 110; box(uw / 2 - w / 2 - 10, y, w + 20, 28, 0, 0, 0, .75f * a); centre(uw / 2, y + 14 - 10 * z, z, toast); text_out(1, 1, 1, a); }
}

/* ---- 5. the disc image */
static int ends(const char *s, const char *e) { const size_t a = strlen(s), b = strlen(e); return a > b && !strcasecmp(s + a - b, e); }
static void folder_clear(const char *d) { DIR *p = opendir(d); struct dirent *e; char f[600]; if (!p) return; while ((e = readdir(p))) if (e->d_name[0] != '.') { snprintf(f, sizeof f, "%s/%s", d, e->d_name); remove(f); } closedir(p); }
static int file_has(const char *f, const char *what) { FILE *i = fopen(f, "rb"); if (!i) return 0; char *b = malloc(4 << 20); size_t n = fread(b, 1, 4 << 20, i), l = strlen(what); int ok = 0; for (size_t k = 0; k + l < n && !ok; k++) ok = b[k] == what[0] && !memcmp(b + k, what, l); free(b); fclose(i); return ok; }
static char imp_msg[96]; static volatile float imp_done; static SDL_atomic_t imp_state;      /* 0 idle, 1 working, 2 done, 3 failed */
static int import_run(void *u)                                                /* files/import -> game */
{
    (void)u; char f[600], g[600], base[300] = ""; int n = 0; mkdir("game", 0777); folder_clear("game");
    DIR *p = opendir("import"); struct dirent *e; if (p) { while ((e = readdir(p))) { if (e->d_name[0] == '.' || !strcmp(e->d_name, "DONE")) continue; snprintf(f, sizeof f, "import/%s", e->d_name); snprintf(g, sizeof g, "game/%s", e->d_name);
#ifdef __ANDROID__
        if (ends(f, ".7z")) { if (!unpack_7z(f, "game", &imp_done)) snprintf(imp_msg, sizeof imp_msg, "Could not unpack that .7z file"); else n++; remove(f); continue; }
#endif
        if (ends(f, ".cue") || ends(f, ".bin") || ends(f, ".img") || ends(f, ".iso") || ends(f, ".chd") || ends(f, ".pbp")) { if (!rename(f, g)) n++; } } closedir(p); }
    folder_clear("import"); int cue = 0, bins = 0; p = opendir("game"); if (p) { while ((e = readdir(p))) { if (ends(e->d_name, ".chd") || ends(e->d_name, ".pbp")) cue = 1; if (ends(e->d_name, ".cue")) cue = 1; if (ends(e->d_name, ".bin") || ends(e->d_name, ".img")) { bins++; snprintf(base, sizeof base, "%s", e->d_name); } } closedir(p); }
    if (!cue && bins == 1) { FILE *o = fopen("game/disc.cue", "w"); if (o) { fprintf(o, "FILE \"%s\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n", base); fclose(o); cue = 1; } }       /* a .bin on its own: write the little file that describes it */
    if (base[0]) { snprintf(f, sizeof f, "game/%s", base); if (!file_has(f, "SLUS_002.83")) snprintf(imp_msg, sizeof imp_msg, "Not the American Tempest X3 disc: it may not work"); }
    if (!cue || !n) { if (!imp_msg[0]) snprintf(imp_msg, sizeof imp_msg, !cue && !bins && n ? "The .bin file is missing: pick both files" : "That is not a disc image"); folder_clear("game"); SDL_AtomicSet(&imp_state, 3); return 0; }
    SDL_AtomicSet(&imp_state, 2); return 0;
}
static int phone_setup(void)                                                  /* the first screen: choose the disc. 1 = a game is there now */
{
    SDL_Thread *th_ = 0; int waiting = 0; const struct btn none = { 0 }; (void)none;
    while (!quit) {
        events(); menu = 0; SDL_GL_GetDrawableSize(win, &SW, &SH); view_size(); vw = uw; vh = SH / un; const struct btn b = { uw / 2 - 150, uh * .56f, 300, 64 }; int go = 0;
        if (early.on) { early.on = 0; if (inside(&b, early.x, early.y, 10)) go = 1; } if (held[B_SEL]) quit = 1; for (int k = 0; k < B_N; k++) if (held[k]) { go = 1; held[k] = 0; }
        if (go && !waiting && !SDL_AtomicGet(&imp_state)) { imp_msg[0] = 0; waiting = 1; mkdir("import", 0777); folder_clear("import"); java_do("pick", 0, 0); }
        FILE *f; if (waiting && (f = fopen("import/ERROR", "rb"))) { char t[90] = ""; if (fgets(t, sizeof t, f)) {} fclose(f); snprintf(imp_msg, sizeof imp_msg, "%s", t); waiting = 0; folder_clear("import"); }
        if (waiting && (f = fopen("import/DONE", "rb"))) { fclose(f); waiting = 0; imp_done = 0; SDL_AtomicSet(&imp_state, 1); th_ = SDL_CreateThread(import_run, "import", 0); }
        const int st = SDL_AtomicGet(&imp_state); if (st >= 2) { SDL_WaitThread(th_, 0); th_ = 0; SDL_AtomicSet(&imp_state, 0); if (st == 2) { if (imp_msg[0]) say(imp_msg); return 1; } }
        gBindFramebuffer(GL_FRAMEBUFFER, fb_scr); gViewport(0, 0, SW, SH); gClearColor(.01f, 0, .06f, 1); gClear(GL_COLOR_BUFFER_BIT); gUseProgram(pr_txt); bind(0, tex_font); gEnable(GL_BLEND); gBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        centre(uw / 2, uh * .17f, 2.6f, "Tx3"); text_out(.3f, 1, .6f, 1); centre(uw / 2, uh * .30f, 1, "This plays your own copy of"); centre(uw / 2, uh * .30f + 24, 1, "Tempest X3 for the PlayStation."); centre(uw / 2, uh * .30f + 62, 1, "Pick the disc image: .chd, .7z, .zip,"); centre(uw / 2, uh * .30f + 86, 1, "or .bin (with its .cue if you have it)"); text_out(1, 1, 1, .9f);
        if (waiting || st) { char s[60]; if (st) snprintf(s, sizeof s, "Unpacking %d%%", (int)(imp_done * 100)); else snprintf(s, sizeof s, "Copying%.*s", (int)(SDL_GetTicks() / 400 % 4), "..."); centre(uw / 2, b.y + 20, 1.2f, s); text_out(1, .8f, .3f, 1); } else button_draw(&b, "CHOOSE DISC IMAGE", 1, .3f, 1, .5f);
        if (imp_msg[0]) { float z = 1; if (strlen(imp_msg) * 10 > uw - 20) z = (uw - 20) / (strlen(imp_msg) * 10); centre(uw / 2, b.y + 90, z, imp_msg); text_out(1, .5f, .4f, 1); }
        gDisable(GL_BLEND); SDL_GL_SwapWindow(win); SDL_Delay(12);
    }
    return 0;
}
#ifdef __ANDROID__
static void phone_files(void)                                                 /* the music's samples: from the app to its folder, once for each version */
{
    const char *dir = SDL_AndroidGetInternalStoragePath(); if (!dir || chdir(dir)) printf("no folder\n"); char v[40] = ""; FILE *f = fopen("music/version", "r"); if (f) { if (!fgets(v, sizeof v, f)) v[0] = 0; fclose(f); } if (!strcmp(v, VERSION)) return;
    size_t n; char *list = SDL_LoadFile("music/files.txt", &n); if (!list) { printf("no list of samples\n"); return; }
    for (char *s = strtok(list, "\r\n"); s; s = strtok(0, "\r\n")) { char p[300]; snprintf(p, sizeof p, "music/%s", s); for (char *q = p + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(p, 0777); *q = '/'; } SDL_RWops *r = SDL_RWFromFile(p, "rb"); if (!r) { printf("sample missing: %s\n", p); continue; }
        const Sint64 k = SDL_RWsize(r); void *b = malloc(k > 0 ? k : 1); SDL_RWread(r, b, 1, k); SDL_RWclose(r); FILE *o = fopen(p, "wb"); if (o) { fwrite(b, 1, k, o); fclose(o); } free(b); }
    SDL_free(list); if ((f = fopen("music/version", "w"))) { fputs(VERSION, f); fclose(f); }
}
#endif
