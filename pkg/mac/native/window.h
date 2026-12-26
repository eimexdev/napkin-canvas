// The window of Linux and Windows, in calls that Blood can make: `native.blood` has their other half. One window, one thread,
// but for nw_wake. What happens waits in a queue here until nw_poll is asked for it.
#ifndef NAPKIN_WINDOW_H
#define NAPKIN_WINDOW_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum {
    NW_WOKEN = 1, NW_REDRAW, NW_CLOSE, NW_QUIT, NW_RESIZED, NW_SCALED, NW_FOCUSED, NW_OCCLUDED, NW_THEME, NW_MOVED, NW_ENTERED,
    NW_LEFT, NW_BUTTON, NW_WHEEL, NW_PINCH, NW_KEY, NW_MODS, NW_PREEDIT, NW_COMMIT, NW_HOVERED, NW_HOVER_LEFT, NW_DROPPED, NW_DIALOG,
};
// Held keys. Ctrl is told as META: it does here what Command does on a Mac.
enum { NW_SHIFT = 1, NW_ALT = 4, NW_META = 8 };
enum { NW_ACTIVATE = 1, NW_ACCESSORY = 2, NW_IGNORE_MOUSE = 4, NW_BEHIND = 8, NW_TRANSPARENT = 16, NW_RESIZABLE = 32 };
enum { NW_TEXT = 0, NW_CARDS = 1, NW_PNG = 2, NW_FILES = 3, NW_KINDS = 4 };

// The same fields as `NativeEvent` in native.blood.
typedef struct {
    int32_t kind, code, flag, repeat;
    uint32_t mods, count, width, height;
    double x, y, dx, dy, scale;
    uint64_t token, text_len;
} NwEvent;
typedef struct { uint32_t width, height; double scale; } NwMetrics;

int32_t nw_open(const char* title, double w, double h, double min_w, double min_h, uint32_t flags);
void nw_close(void);
int32_t nw_poll(uint64_t timeout_ns, NwEvent* out);
uint64_t nw_text(uint8_t* out, size_t room);
void nw_wake(void);
void nw_redraw(void);
NwMetrics nw_metrics(void);
double nw_rate(void);
uint64_t nw_id(void);
void nw_present(const uint8_t* px, size_t len, uint32_t w, uint32_t h);
void nw_title(const char* title);
void nw_theme(int32_t dark);
int32_t nw_system_dark(void);
void nw_focus(void);
void nw_fullscreen(int32_t on);
int32_t nw_is_fullscreen(void);
void nw_cursor(int32_t icon);
void nw_ime(int32_t on);
void nw_ime_at(double x, double y, double w, double h);
void nw_live(void (*handler)(uint64_t), uint64_t ctx);
int32_t nw_copy(int32_t kind, const uint8_t* bytes, size_t len, int32_t first);
uint64_t nw_paste(int32_t kind, uint64_t most);
uint64_t nw_pick_folder(const char* title, const char* dir);
uint64_t nw_local_time(uint8_t* out, size_t room);
#ifdef _WIN32
// Whether the console there is came with this program, as it does for one opened from the desktop.
int32_t nw_alone(void);
#endif

// -- the queue --------------------------------------------------------------------------------

typedef struct NwItem { struct NwItem* next; NwEvent e; char* text; } NwItem;
static NwItem *nw_first, *nw_last;
// Bytes that wait for nw_text: those of the event given out last, or of a paste.
static char* nw_said;
static size_t nw_said_len;

static void nw_say(char* owned, size_t len) {
    free(nw_said);
    nw_said = owned;
    nw_said_len = owned ? len : 0;
}
uint64_t nw_text(uint8_t* out, size_t room) {
    size_t n = nw_said_len < room ? nw_said_len : room;
    if (n) memcpy(out, nw_said, n);
    nw_say(NULL, 0);
    return n;
}
static void nw_push(NwEvent e, const char* text, size_t len) {
    // The pointer is where it was last; what lies between tells nobody anything.
    if (e.kind == NW_MOVED && nw_last && nw_last->e.kind == NW_MOVED) { nw_last->e = e; return; }
    if (e.kind == NW_RESIZED && nw_last && nw_last->e.kind == NW_RESIZED) { nw_last->e = e; return; }
    NwItem* i = calloc(1, sizeof *i);
    if (!i) return;
    i->e = e;
    if (len && (i->text = malloc(len))) { memcpy(i->text, text, len); i->e.text_len = len; }
    if (nw_last) nw_last->next = i; else nw_first = i;
    nw_last = i;
}
static int nw_has(int kind) {
    for (NwItem* i = nw_first; i; i = i->next) if (i->e.kind == kind) return 1;
    return 0;
}
static int nw_pop(NwEvent* out) {
    NwItem* i = nw_first;
    if (!i) return 0;
    nw_first = i->next;
    if (!nw_first) nw_last = NULL;
    *out = i->e;
    nw_say(i->text, (size_t)i->e.text_len);
    free(i);
    return 1;
}
static void nw_forget(void) {
    NwEvent e;
    while (nw_pop(&e)) {}
    nw_say(NULL, 0);
}

// -- when a frame is due ----------------------------------------------------------------------

// Frames go out as fast as the screen shows them. `ahead` counts what was given out before a frame that was due: a stream of
// input must not hold it up for ever.
static struct { int asked; uint64_t last_ns; uint32_t ahead; } nw_frame;
enum { NW_MOST_AHEAD = 64 };

static uint64_t nw_frame_due(double rate) { return nw_frame.last_ns + (uint64_t)(1e9 / (rate > 1 ? rate : 60)); }
// Gives out a frame when one is due and nothing goes before it.
static int nw_take_frame(uint64_t now, double rate, NwEvent* out) {
    if (!nw_frame.asked || now < nw_frame_due(rate)) return 0;
    if (nw_first && nw_frame.ahead < NW_MOST_AHEAD) { nw_frame.ahead++; return 0; }
    nw_frame.asked = 0;
    nw_frame.ahead = 0;
    nw_frame.last_ns = now;
    memset(out, 0, sizeof *out);
    out->kind = NW_REDRAW;
    return 1;
}
#endif
