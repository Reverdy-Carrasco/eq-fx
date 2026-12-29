// eq fx: the EQ of the mixer's T2 page as an effect of the unit's lists, for a synth sound, a drum sound and the master.
//
// The sound. The firmware's EQ is a function that keeps everything it remembers in an object handed to it: the unit
// itself runs it on two objects, the mixer's (0x08026614) and the synth's live input's (0x84c11b8c). This pack runs that
// same function on an object of its own, in the working memory the base gives each place, so the sound is the EQ's to the
// bit and the mixer's EQ is not touched. The three functions called on the audio thread are the ones the firmware calls
// there or before: they allocate nothing, wait for nothing, write no line and read nothing but the object, the block and
// constants.
//
// The values. low, mid and high, 0 to 32767, 16384 neutral: the numbers of the mixer's EQ. The effect stands on the
// unit's `cwo`, whose knob rows (0 to 0x7fff, a step of 0x7fff) are the EQ's own, so a turn goes as far as on the mixer.
//
// The page is the EQ's: the pack's picture is made on the unit from its own eq.svg, without the curve and with MAX EQ's
// box white; the frame function moves the four sliders, colours the box and paints the curve, which follows the sound.
// The red knob is no value: it takes the three bands away from the middle or back to it, as on the mixer. A click on a
// knob puts its band in the middle, and back; on the red one, all three.

#include "build_r6e_card.h"
#include "curve.h"

typedef unsigned int u32;
typedef unsigned short u16;

enum { ASK = 0, BANDS = 3, RED = 3, PLACES = 96, MIDDLE = 16384, FULL = 32767, BLOCK_LEVEL_8 = 44, FRAME_LEVEL_4 = 40 };

extern "C" const Op1fCard op1f_card_eq_fx OP1F_NAMED("op1f_card_eq_fx");

// ---------------------------------------------------------------- the EQ, on the audio thread

// The firmware's object, 188 bytes: the bands' gains, then the filters; at +0x78 the levels of the three bands; at +0x88
// a byte not 0 to run with the bands in the middle too, where the EQ else passes the sound by. The mixer sets it while
// its pages show, for the curve; so does this pack while its page shows.
struct Eq { int gain[3]; int inside[27]; int level[3]; int idle; unsigned char always; unsigned char pad[3]; int rest[12]; };
static_assert(sizeof(Eq) == 188, "the firmware's EQ object");
static_assert(__builtin_offsetof(Eq, level) == 0x78 && __builtin_offsetof(Eq, always) == 0x88, "its parts");

#define STOCK_EQ_MAKE ((void (*)(Eq*))0x8d507030u)               // the object made anew
#define STOCK_EQ_BAND ((void (*)(Eq*, int, int))0x8d506650u)     // a band's value: 0 high, 1 mid, 2 low; Q1.31
#define STOCK_EQ_RUN ((void (*)(Eq*, int*, int*))0x11a061e0u)    // a block of 64 frames, in place

static volatile u32 shown_where, shown_how;                      // what `shown` was told last
static volatile int heard[BANDS];                                // the bands' levels at the place shown

extern "C" void eq_fx_process(const Op1fEffectBlock* now) OP1F_NAMED("eq_fx_process");
extern "C" void eq_fx_process(const Op1fEffectBlock* now) {
    if (now->bytes < (u32)BLOCK_LEVEL_8 || now->state == 0 || now->frames != 64u) return;
    Eq* eq = (Eq*)now->state;
    if (now->fresh) STOCK_EQ_MAKE(eq);
    for (int i = 0; i < BANDS; ++i) STOCK_EQ_BAND(eq, 2 - i, (int)((u32)now->values[i] << 16));
    int seen = now->place == shown_where && shown_how != 0;
    eq->always = (unsigned char)seen;
    STOCK_EQ_RUN(eq, now->left, now->right);
    if (seen) for (int i = 0; i < BANDS; ++i) heard[i] = eq->level[i];
}

// ---------------------------------------------------------------- the knobs

// What the red knob and the clicks did, from the input function to the frame function: a turn, or CLICK + the knob.
enum { QUEUE = 32, CLICK = 0x40000000, KEY_CLICK = 54 };
static volatile int queue[QUEUE];
static volatile u32 queue_in, queue_out;

static void queued(int what) {
    u32 at = queue_in;
    if (at - queue_out >= (u32)QUEUE) return;
    queue[at & (QUEUE - 1)] = what;
    queue_in = at + 1u;
}

extern "C" int eq_fx_input(const Op1fInput* e) OP1F_NAMED("eq_fx_input");
extern "C" int eq_fx_input(const Op1fInput* e) {
    if (!e->mine) return 0;
    if (e->what == (u32)OP1F_TURN && e->key == (u32)RED) {
        if (e->turn) queued(e->turn > 32767 ? 32767 : e->turn < -32768 ? -32768 : e->turn);
        return 1;
    }
    if (e->key < (u32)KEY_CLICK || e->key > (u32)(KEY_CLICK + RED)) return 0;
    if (e->what == (u32)OP1F_DOWN) queued(CLICK + (int)(e->key - (u32)KEY_CLICK));
    return e->what != (u32)OP1F_TURN;
}

// Beside the values, by place, for the session, as the mixer keeps them for its own EQ: where the red knob goes to
// from the middle, and what a click brings back. Each as the distance from the middle.
static short away[PLACES][BANDS], kept[PLACES][BANDS];
enum { AWAY_AT_FIRST = 8192, AWAY_LEAST = 3000 };

static int band(u32 where, u32 i) {
    int v = MIDDLE;
    op1f_param_get(&op1f_card_eq_fx, ASK, where, i, &v);
    return v;
}
static void band_set(u32 where, u32 i, int v) { op1f_param_set(&op1f_card_eq_fx, ASK, where, i, v); }

// The firmware saves the mixer's settings when its own handler turns a knob; the red knob and the clicks never reach it, so
// after them the pack asks as that handler does: a mark on the mixer's saver, and the background worker woken. A sound's
// values need nothing: the base's op1f_param_set has the sound saved.
#define STOCK_SAVE_ASKED ((void (*)(void*))0x8fca1ed2u)
#define MIXER_SAVER ((void*)0x849a89ccu)

static int held(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

// The firmware's sums (0x8c0bb294), one turn of the red knob: down, each band comes nearer the middle by a part of its
// distance; up, it goes on along the way it last had.
static void red_turned(u32 where, int turn) {
    int by = held(turn * 4, -32768, 32767);
    for (u32 i = 0; i < (u32)BANDS; ++i) {
        int v = band(where, i), far = v - MIDDLE;
        if (far > AWAY_LEAST || far < -AWAY_LEAST) away[where][i] = (short)far;
        if ((turn >> 10) > 0) far = away[where][i] ? away[where][i] : (short)AWAY_AT_FIRST;
        int part = (far * by) >> 15;
        band_set(where, i, held(v + ((part * FULL) >> 15), 0, FULL));
    }
}

static void clicked(u32 where, u32 knob) {
    u32 first = knob == (u32)RED ? 0u : knob, last = knob == (u32)RED ? (u32)RED - 1u : knob, any = 0;
    for (u32 i = first; i <= last; ++i) any |= (u32)(band(where, i) != MIDDLE);
    for (u32 i = first; i <= last; ++i) {
        if (any) kept[where][i] = (short)(band(where, i) - MIDDLE);
        band_set(where, i, any ? MIDDLE : MIDDLE + kept[where][i]);
    }
}

// ---------------------------------------------------------------- the page, on the display thread

extern "C" void eq_fx_shown(unsigned where, unsigned how) OP1F_NAMED("eq_fx_shown");
extern "C" void eq_fx_shown(unsigned where, unsigned how) {
    shown_where = where;
    shown_how = how;
}

static struct { void* document; void* slider[4]; void* card; u32 asked, card_up; int at[4]; } page;
static const char SLIDERS[4][12] = { "buttonlow", "buttonmid", "buttonhigh", "buttonclean" };

static void page_made() {
    if (page.asked) return;
    page.asked = 1;
    page.document = op1f_picture(&op1f_card_eq_fx, "eq_fx.svg");
    if (page.document == 0) return;
    for (u32 i = 0; i < 4u; ++i) { page.slider[i] = op1f_node(page.document, SLIDERS[i]); page.at[i] = -1; }
    page.card = op1f_node(page.document, "offcard");
    if (page.card) op1f_show(page.card, 0);
    op1f_page_stand_in(&op1f_card_eq_fx, ASK, page.document);
}

// The page's measures, in 1024ths of a pixel: a slider's travel, and where the curve lies with no sound.
enum { TRAVEL = 0x1cd99, GROUND = 0x2a999 + 1024 };

static void slid(u32 i, int part) {                              // part: 0 to 1024
    if (page.slider[i] == 0 || page.at[i] == part) return;
    page.at[i] = part;
    int m[9] = { 1024, 0, 0, 0, 1024, 0, 0, -((part * TRAVEL) >> 10), 1024 };
    op1f_move(page.slider[i], m);
}

// A band's level as the page's height, 0 to 1024: (ln(level / 2^31) + 16) / 8.
static int height(int level) {
    if (level <= 0) return 0;
    u32 m = (u32)level, whole = 31;
    while (!(m & 0x80000000u)) { m <<= 1; --whole; }
    m >>= 16;                                                    // 1 to 2, in 32768ths
    u32 log = whole;
    for (u32 i = 0; i < 10u; ++i) {
        m = (m * m) >> 15;
        log <<= 1;
        if (m >= 65536u) { m >>= 1; log |= 1u; }
    }
    return held((int)((log * 5678u) >> 16) - 702, 0, 1024);
}

// MAX EQ's box: white in the picture, from grey to red by how far the bands are from the middle.
enum { BOX_X = 364, BOX_Y = 1, BOX_W = 116, BOX_H = 28 };
static u16 box[BOX_W * BOX_H];

static void box_coloured(void* canvas, int part) {
    static const unsigned char GREY[3] = { 0xa2, 0xa4, 0xa6 }, FAR[3] = { 0xe5, 0x28, 0x17 };
    u32 c[3];
    for (u32 i = 0; i < 3u; ++i) c[i] = (u32)(GREY[i] * (1024 - part) + FAR[i] * part) >> 10;
    if (op1f_paint_copy(canvas, BOX_X, BOX_Y, BOX_W, BOX_H, box, BOX_W) == 0) return;
    for (u32 i = 0; i < (u32)(BOX_W * BOX_H); ++i) {
        u32 light = (box[i] >> 5) & 63u;
        if (light) { light += light >> 5; box[i] = (u16)OP1F_COLOUR((c[0] * light) >> 6, (c[1] * light) >> 6, (c[2] * light) >> 6); }
    }
    op1f_paint_block(canvas, BOX_X, BOX_Y, BOX_W, BOX_H, box, BOX_W, -1);
}

// The curve, two pixels wide, eight columns at a time: only where the picture left the page black or as good as (the
// soft edge of a line, to which it adds), so it lies under the sliders and the grid.
enum { STRIP = 8, STRIP_ROWS = 48, SIDE = 180, TOP = 40, BOTTOM = 190, SOFT = 4 };
static u16 strip[STRIP * STRIP_ROWS];

static void curve(void* canvas, const int* y) {
    for (int x = 0; x < 2 * SIDE; x += STRIP) {
        int from[STRIP], to[STRIP], top = BOTTOM, end = TOP;
        int wide = 2 * SIDE - x < STRIP ? 2 * SIDE - x : STRIP;
        for (int k = 0; k < wide; ++k) {
            int c = x + k, second = c >= SIDE;
            int at = second ? 2 * SIDE - 1 - c : c;
            int start = second ? y[2] : y[0], tall = y[1] - start;
            int middle = start + ((tall >> 3) * (int)RISE[at] >> 9);
            int steep = ((tall < 0 ? -tall : tall) >> 4) * (int)STEEP[at] >> 12;     // 1024ths of a pixel a column
            int s = (steep * steep) >> 10;                                          // half the pen: near sqrt(1 + s), s to 1.9
            int half = 1080 + ((s * (492 - ((s * 68) >> 10))) >> 10);
            from[k] = middle - half;
            to[k] = middle + half;
            if ((from[k] >> 10) < top) top = from[k] >> 10;
            if ((to[k] >> 10) + 1 > end) end = (to[k] >> 10) + 1;
        }
        int rows = end - top;
        if (rows <= 0) continue;
        if (rows > STRIP_ROWS) rows = STRIP_ROWS;
        if (op1f_paint_copy(canvas, x, top, wide, rows, strip, STRIP) == 0) continue;
        for (int r = 0; r < rows; ++r) for (int k = 0; k < wide; ++k) {
            u16* p = &strip[r * STRIP + k];
            if (((*p >> 5) & 63u) > (u32)SOFT) continue;
            int a = (top + r) << 10, b = a + 1024;
            if (from[k] > a) a = from[k];
            if (to[k] < b) b = to[k];
            if (b > a) *p = (u16)(*p + OP1F_COLOUR((0x33 * (b - a)) >> 10, (0x1c * (b - a)) >> 10, (0x29 * (b - a)) >> 10));
        }
        op1f_paint_block(canvas, x, top, wide, rows, strip, STRIP, -1);
    }
}

// The effect switched off: the unit darkens the page and lays its FX OFF card over it. The base leaves that to the pack.
// The card is a part of the pack's picture, made from the unit's own lfo_popup.svg; around it every pixel is halved and
// held to a dim 5 of 31, as the unit does.
enum { CARD_X = 107, CARD_Y = 74, CARD_RIGHT = 373, CARD_BOTTOM = 146, WIDE = 480, TALL = 224, DIM_ROWS = 8 };
static u16 dim[WIDE * DIM_ROWS];

static void darkened(void* canvas, int x, int y, int w, int h) {
    for (int top = y; top < y + h; top += DIM_ROWS) {
        int rows = y + h - top < DIM_ROWS ? y + h - top : DIM_ROWS;
        if (op1f_paint_copy(canvas, x, top, w, rows, dim, w) == 0) continue;
        for (int i = 0; i < w * rows; ++i) {
            u32 p = dim[i];
            if (p == 0) continue;
            u32 red = p >> 12, green = (p >> 7) & 15u, blue = (p >> 1) & 15u;
            dim[i] = (u16)(((red > 5u ? 5u : red) << 11) | ((green > 5u ? 5u : green) << 6) | (blue > 5u ? 5u : blue));
        }
        op1f_paint_block(canvas, x, top, w, rows, dim, w, -1);
    }
}

static void switched_off(void* canvas) {
    darkened(canvas, 0, 0, WIDE, CARD_Y);
    darkened(canvas, 0, CARD_Y, CARD_X, CARD_BOTTOM - CARD_Y);
    darkened(canvas, CARD_RIGHT, CARD_Y, WIDE - CARD_RIGHT, CARD_BOTTOM - CARD_Y);
    darkened(canvas, 0, CARD_BOTTOM, WIDE, TALL - CARD_BOTTOM);
}

extern "C" void eq_fx_frame(const Op1fFrame* now) OP1F_NAMED("eq_fx_frame");
extern "C" void eq_fx_frame(const Op1fFrame* now) {
    if (now->bytes < (u32)FRAME_LEVEL_4) return;
    page_made();
    u32 how = shown_how, where = shown_where;
    int up = (how & (u32)OP1F_SHOWN_UP) && where < (u32)PLACES;
    u32 done = queue_out;
    while (queue_out != queue_in) {
        int what = queue[queue_out & (QUEUE - 1)];
        ++queue_out;
        if (!up) continue;
        if (what >= CLICK) clicked(where, (u32)(what - CLICK));
        else red_turned(where, what);
    }
    if (up && done != queue_out && where == (u32)OP1F_PLACE_MASTER) STOCK_SAVE_ASKED(MIXER_SAVER);
    if (!up || page.document == 0) return;
    u32 off = (how & (u32)OP1F_SHOWN_OFF) != 0;
    if (page.card && page.card_up != off) { page.card_up = off; op1f_show(page.card, (int)off); }
    int sum = 0, y[BANDS];
    for (u32 i = 0; i < (u32)BANDS; ++i) {
        int v = MIDDLE;
        op1f_param_heard(&op1f_card_eq_fx, ASK, where, i, &v);   // as the sound plays it, an LFO's move and all
        slid(i, v >> 5);
        sum += v < MIDDLE ? MIDDLE - v : v - MIDDLE;
        y[i] = GROUND - (((off ? 0 : height(heard[i])) * TRAVEL) >> 10);
    }
    int part = (sum * 1365) >> 16;                               // 1024 x sum / (3 x MIDDLE)
    slid(RED, held(part, 0, 1024));
    if (now->page != &op1f_card_eq_fx || now->canvas == 0) return;
    if (off) op1f_page_hold(&op1f_card_eq_fx, 0);                // nothing moves: the picture kept while nothing changes
    if (off && op1f_frame_held(now)) return;
    box_coloured(now->canvas, held(part, 0, 1024));
    curve(now->canvas, y);
    if (off) switched_off(now->canvas);
}
