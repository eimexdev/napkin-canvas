// The window on Linux, with X11; on a Wayland desktop it is a window of Xwayland. libX11 is opened when a window is, so that a
// server or a container needs none, and `napkin serve` starts where there is no screen.
#define _GNU_SOURCE
#include "window.h"
#if __has_include(<X11/Xlib.h>)
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xresource.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/eventfd.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

// From X11/extensions/XShm.h and shape.h, which are in another package than Xlib's headers.
typedef struct {
    unsigned long shmseg;
    int shmid;
    char *shmaddr;
    Bool readOnly;
} XShmSegmentInfo;
enum { ShmCompletion = 0, ShapeInput = 2, ShapeSet = 0 };
extern Bool XShmQueryExtension(Display*);
extern XImage* XShmCreateImage(Display*, Visual*, unsigned, int, char*, XShmSegmentInfo*, unsigned, unsigned);
extern Bool XShmAttach(Display*, XShmSegmentInfo*);
extern Bool XShmDetach(Display*, XShmSegmentInfo*);
extern Bool XShmPutImage(Display*, Drawable, GC, XImage*, int, int, int, int, unsigned, unsigned, Bool);
extern void XShapeCombineRectangles(Display*, Window, int, int, int, XRectangle*, int, int, int);

extern char** environ;

#define X11_CALLS(F) \
    F(XOpenDisplay) F(XCloseDisplay) F(XCreateWindow) F(XDestroyWindow) F(XMapWindow) F(XRaiseWindow) F(XInternAtom) \
    F(XGetAtomName) F(XSetWMProtocols) F(XChangeProperty) F(XGetWindowProperty) F(XDeleteProperty) F(XSetWMNormalHints) \
    F(XSetClassHint) F(XStoreName) F(XPending) F(XNextEvent) F(XPeekEvent) F(XFilterEvent) F(XFlush) F(XSync) F(XFree) \
    F(XCreateGC) F(XFreeGC) F(XCreateImage) F(XPutImage) F(XGetVisualInfo) F(XSendEvent) F(XTranslateCoordinates) \
    F(XSetErrorHandler) F(XCreateFontCursor) F(XDefineCursor) F(XFreeCursor) F(XSetSelectionOwner) F(XGetSelectionOwner) \
    F(XConvertSelection) F(XSelectInput) F(XLookupString) F(XRefreshKeyboardMapping) F(Xutf8LookupString) F(XOpenIM) F(XCloseIM) F(XCreateIC) F(XDestroyIC) \
    F(XSetICFocus) F(XUnsetICFocus) F(XSetICValues) F(XVaCreateNestedList) F(XSetLocaleModifiers) F(XkbSetDetectableAutoRepeat) \
    F(XResourceManagerString) F(XrmInitialize) F(XrmGetStringDatabase) F(XrmGetResource) F(XrmDestroyDatabase) \
    F(XMaxRequestSize) F(XExtendedMaxRequestSize) F(XSetInputFocus) F(XCheckTypedWindowEvent)
#define XEXT_CALLS(F) F(XShmQueryExtension) F(XShmCreateImage) F(XShmAttach) F(XShmDetach) F(XShmPutImage) F(XShapeCombineRectangles)

static struct {
#define FIELD(name) __typeof__(&name) name;
    X11_CALLS(FIELD) XEXT_CALLS(FIELD)
} x;

enum {
    A_WM_PROTOCOLS, A_WM_DELETE_WINDOW, A_NET_WM_PING, A_NET_WM_NAME, A_NET_WM_PID, A_NET_WM_STATE, A_NET_WM_STATE_FULLSCREEN,
    A_NET_WM_STATE_BELOW, A_NET_WM_STATE_SKIP_TASKBAR, A_NET_WM_STATE_HIDDEN, A_NET_ACTIVE_WINDOW, A_NET_WM_USER_TIME,
    A_NET_WM_WINDOW_OPACITY, A_GTK_THEME_VARIANT, A_UTF8_STRING, A_CLIPBOARD, A_TARGETS, A_TEXT_PLAIN, A_TEXT_UTF8, A_CARDS, A_PNG,
    A_URI_LIST, A_INCR, A_NAPKIN_PASTE, A_XDND_AWARE, A_XDND_ENTER, A_XDND_POSITION, A_XDND_STATUS, A_XDND_LEAVE, A_XDND_DROP,
    A_XDND_FINISHED, A_XDND_SELECTION, A_XDND_ACTION_COPY, A_XDND_TYPE_LIST, ATOMS,
};
static const char* const atom_names[ATOMS] = {
    "WM_PROTOCOLS", "WM_DELETE_WINDOW", "_NET_WM_PING", "_NET_WM_NAME", "_NET_WM_PID", "_NET_WM_STATE", "_NET_WM_STATE_FULLSCREEN",
    "_NET_WM_STATE_BELOW", "_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_HIDDEN", "_NET_ACTIVE_WINDOW", "_NET_WM_USER_TIME",
    "_NET_WM_WINDOW_OPACITY", "_GTK_THEME_VARIANT", "UTF8_STRING", "CLIPBOARD", "TARGETS", "text/plain", "text/plain;charset=utf-8",
    "application/x-napkin-canvas-cards", "image/png", "text/uri-list", "INCR", "NAPKIN_PASTE", "XdndAware", "XdndEnter", "XdndPosition",
    "XdndStatus", "XdndLeave", "XdndDrop", "XdndFinished", "XdndSelection", "XdndActionCopy", "XdndTypeList",
};

// What goes out in pieces, to a program that asked for more than fits one request.
typedef struct Sending { struct Sending* next; Window to; Atom property, type; uint8_t* bytes; size_t len, at; } Sending;

static struct {
    Display* d;
    Window w;
    GC gc;
    Visual* visual;
    Atom a[ATOMS];
    uint32_t width, height;
    double scale, rate;
    uint32_t mods;
    uint8_t down[256];
    Cursor cursors[16];
    int cursor;
    int mapped, focused, inside;
    XIM im;
    XIC ic;
    int ime_on;
    // The picture that the server reads.
    XImage* image;
    XShmSegmentInfo shm;
    int can_share, broken;
    // What was copied here, by kind.
    uint8_t* copied[NW_KINDS];
    size_t copied_len[NW_KINDS];
    Sending* sending;
    // A drag over the window.
    Window dragger;
    Atom drag_type;
    double drag_x, drag_y;
    uint32_t drag_count;
    int drag_seen;
    Time drag_time, last_time;
    struct sigaction was[3];
} s;

static _Atomic int bell = -1, woken, ended;
static const int ends[3] = { SIGTERM, SIGINT, SIGHUP };
// A folder that was chosen, from the thread that asked for it.
static struct { pthread_mutex_t lock; int up, done, chosen; uint64_t token; char* path; } panel = { .lock = PTHREAD_MUTEX_INITIALIZER };

static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
static NwEvent event_of(int kind) { NwEvent e = { .kind = kind, .mods = s.mods, .scale = s.scale }; return e; }
static void push(NwEvent e) { nw_push(e, NULL, 0); }

static void ring(void) {
    int fd = atomic_load(&bell);
    uint64_t one = 1;
    if (fd >= 0) { ssize_t n = write(fd, &one, sizeof one); (void)n; }
}
void nw_wake(void) { atomic_store(&woken, 1); ring(); }
static void on_end(int sig) { (void)sig; int was = errno; atomic_store(&ended, 1); ring(); errno = was; }

static int load_x11(void) {
    static int loaded;
    if (loaded) return loaded > 0;
    loaded = -1;
    void* lib = dlopen("libX11.so.6", RTLD_NOW | RTLD_GLOBAL);
    void* ext = dlopen("libXext.so.6", RTLD_NOW);
    if (!lib || !ext) return 0;
#define LOAD_X11(name) if (!(*(void**)&x.name = dlsym(lib, #name))) return 0;
#define LOAD_XEXT(name) if (!(*(void**)&x.name = dlsym(ext, #name))) return 0;
    X11_CALLS(LOAD_X11)
    XEXT_CALLS(LOAD_XEXT)
    loaded = 1;
    return 1;
}
// Windows of other programs go away between two calls: that is no reason to end, as Xlib would.
static int on_error(Display* d, XErrorEvent* e) { (void)d; (void)e; s.broken = 1; return 0; }

// -- opening and closing ----------------------------------------------------------------------

static double find_scale(void) {
    const char* asked = getenv("NAPKIN_SCALE");
    double v = asked ? atof(asked) : 0;
    if (!(v > 0)) {
        const char* gdk = getenv("GDK_SCALE");
        v = gdk ? atof(gdk) : 0;
    }
    if (!(v > 0)) {
        char* all = x.XResourceManagerString(s.d);
        if (all) {
            x.XrmInitialize();
            XrmDatabase db = x.XrmGetStringDatabase(all);
            char* type = NULL;
            XrmValue value;
            if (db && x.XrmGetResource(db, "Xft.dpi", "Xft.Dpi", &type, &value) && value.addr) v = atof(value.addr) / 96;
            if (db) x.XrmDestroyDatabase(db);
        }
    }
    if (!(v > 0)) v = 1;
    // Quarters: finer steps only blur lines.
    v = (double)(int)(v * 4 + 0.5) / 4;
    return v < 0.5 ? 0.5 : v > 4 ? 4 : v;
}
static double find_rate(void) {
    double rate = 60;
    void* lib = dlopen("libXrandr.so.2", RTLD_NOW);
    if (!lib) return rate;
    void* (*info)(Display*, Window) = (void* (*)(Display*, Window))dlsym(lib, "XRRGetScreenInfo");
    short (*of)(void*) = (short (*)(void*))dlsym(lib, "XRRConfigCurrentRate");
    void (*let_go)(void*) = (void (*)(void*))dlsym(lib, "XRRFreeScreenConfigInfo");
    void* c = info && of && let_go ? info(s.d, DefaultRootWindow(s.d)) : NULL;
    if (c) {
        short r = of(c);
        if (r >= 24 && r <= 500) rate = r;
        let_go(c);
    }
    return rate;
}
static void set_atoms(Window w, int property, const Atom* list, int n) {
    x.XChangeProperty(s.d, w, s.a[property], XA_ATOM, 32, PropModeReplace, (const unsigned char*)list, n);
}
static void set_number(Window w, int property, unsigned long v) {
    x.XChangeProperty(s.d, w, s.a[property], XA_CARDINAL, 32, PropModeReplace, (const unsigned char*)&v, 1);
}

int32_t nw_open(const char* title, double w, double h, double min_w, double min_h, uint32_t flags) {
    if (s.d) return 2;
    if (!load_x11()) return 1;
    // Input methods and dead keys go by the locale. Numbers stay as C writes them.
    setlocale(LC_CTYPE, "");
    s.d = x.XOpenDisplay(NULL);
    if (!s.d) return 1;
    x.XSetErrorHandler(on_error);
    int screen = DefaultScreen(s.d);
    Window root = RootWindow(s.d, screen);
    XVisualInfo want = { .visualid = 0, .screen = screen, .depth = 24, .class = TrueColor };
    int found = 0;
    XVisualInfo* v = x.XGetVisualInfo(s.d, VisualScreenMask | VisualDepthMask | VisualClassMask, &want, &found);
    for (int i = 0; i < found && !s.visual; i++) if (v[i].red_mask == 0xff0000 && v[i].blue_mask == 0xff) s.visual = v[i].visual;
    if (v) x.XFree(v);
    if (!s.visual || ImageByteOrder(s.d) != LSBFirst) {
        x.XCloseDisplay(s.d);
        s.d = NULL;
        return 1;
    }
    for (int i = 0; i < ATOMS; i++) s.a[i] = x.XInternAtom(s.d, atom_names[i], False);
    s.scale = find_scale();
    s.rate = find_rate();
    double most_w = DisplayWidth(s.d, screen), most_h = DisplayHeight(s.d, screen);
    double px_w = w * s.scale, px_h = h * s.scale;
    if (px_w > most_w) px_w = most_w;
    if (px_h > most_h) px_h = most_h;
    s.width = (uint32_t)px_w;
    s.height = (uint32_t)px_h;
    XSetWindowAttributes set = { 0 };
    set.bit_gravity = NorthWestGravity;
    set.colormap = DefaultVisual(s.d, screen) == s.visual ? DefaultColormap(s.d, screen) : 0;
    set.event_mask = ExposureMask | StructureNotifyMask | FocusChangeMask | KeyPressMask | KeyReleaseMask | ButtonPressMask |
        ButtonReleaseMask | PointerMotionMask | EnterWindowMask | LeaveWindowMask | PropertyChangeMask | VisibilityChangeMask;
    unsigned long mask = CWBitGravity | CWEventMask | (set.colormap ? CWColormap : 0);
    int left = (int)((most_w - px_w) / 2), top = (int)((most_h - px_h) / 2);
    s.w = x.XCreateWindow(s.d, root, left, top, s.width, s.height, 0, 24, InputOutput, s.visual, mask, &set);
    s.gc = x.XCreateGC(s.d, s.w, 0, NULL);

    Atom protocols[2] = { s.a[A_WM_DELETE_WINDOW], s.a[A_NET_WM_PING] };
    x.XSetWMProtocols(s.d, s.w, protocols, 2);
    XClassHint class = { .res_name = (char*)"napkin-canvas", .res_class = (char*)"napkin-canvas" };
    x.XSetClassHint(s.d, s.w, &class);
    XSizeHints size = { 0 };
    size.flags = PMinSize;
    size.min_width = (int)((min_w > 0 ? min_w : 480) * s.scale);
    size.min_height = (int)((min_h > 0 ? min_h : 320) * s.scale);
    if (!(flags & NW_RESIZABLE)) {
        size.flags |= PMaxSize;
        size.min_width = size.max_width = (int)s.width;
        size.min_height = size.max_height = (int)s.height;
    }
    x.XSetWMNormalHints(s.d, s.w, &size);
    set_number(s.w, A_NET_WM_PID, (unsigned long)getpid());
    unsigned long version = 5;
    x.XChangeProperty(s.d, s.w, s.a[A_XDND_AWARE], XA_ATOM, 32, PropModeReplace, (unsigned char*)&version, 1);
    nw_title(title);

    Atom state[3];
    int states = 0;
    if (flags & NW_BEHIND) state[states++] = s.a[A_NET_WM_STATE_BELOW];
    if (flags & NW_ACCESSORY) state[states++] = s.a[A_NET_WM_STATE_SKIP_TASKBAR];
    if (states) set_atoms(s.w, A_NET_WM_STATE, state, states);
    if (!(flags & NW_ACTIVATE)) set_number(s.w, A_NET_WM_USER_TIME, 0);
    if (flags & NW_TRANSPARENT) set_number(s.w, A_NET_WM_WINDOW_OPACITY, 0);
    if (flags & NW_IGNORE_MOUSE) x.XShapeCombineRectangles(s.d, s.w, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);

    x.XkbSetDetectableAutoRepeat(s.d, True, NULL);
    x.XSetLocaleModifiers("");
    s.im = x.XOpenIM(s.d, NULL, NULL, NULL);
    if (!s.im) {
        x.XSetLocaleModifiers("@im=none");
        s.im = x.XOpenIM(s.d, NULL, NULL, NULL);
    }
    if (s.im) {
        s.ic = x.XCreateIC(s.im, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, s.w, XNFocusWindow, s.w, NULL);
        if (s.ic) x.XUnsetICFocus(s.ic);
    }
    s.can_share = x.XShmQueryExtension(s.d);
    s.cursor = -1;
    x.XMapWindow(s.d, s.w);
    x.XFlush(s.d);

    atomic_store(&bell, eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
    struct sigaction on = { 0 };
    on.sa_handler = on_end;
    // A second one ends the program at once.
    on.sa_flags = (int)SA_RESETHAND;
    for (int i = 0; i < 3; i++) {
        sigaction(ends[i], NULL, &s.was[i]);
        if (s.was[i].sa_handler != SIG_IGN) sigaction(ends[i], &on, NULL);
    }
    nw_frame.last_ns = 0;
    NwEvent e = event_of(NW_RESIZED);
    e.width = s.width;
    e.height = s.height;
    push(e);
    nw_redraw();
    return 0;
}

static void drop_image(void) {
    if (!s.image) return;
    if (s.shm.shmaddr) {
        x.XShmDetach(s.d, &s.shm);
        x.XSync(s.d, False);
        shmdt(s.shm.shmaddr);
    } else {
        free(s.image->data);
    }
    s.image->data = NULL;
    s.image->f.destroy_image(s.image);
    s.image = NULL;
    memset(&s.shm, 0, sizeof s.shm);
}
static void drop_sending(Sending** at) {
    Sending* gone = *at;
    *at = gone->next;
    free(gone->bytes);
    free(gone);
}

void nw_close(void) {
    if (!s.d) return;
    for (int i = 0; i < 3; i++) if (s.was[i].sa_handler != SIG_IGN) sigaction(ends[i], &s.was[i], NULL);
    int fd = atomic_exchange(&bell, -1);
    if (fd >= 0) close(fd);
    drop_image();
    while (s.sending) drop_sending(&s.sending);
    if (s.ic) x.XDestroyIC(s.ic);
    if (s.im) x.XCloseIM(s.im);
    for (int i = 0; i < 16; i++) if (s.cursors[i]) x.XFreeCursor(s.d, s.cursors[i]);
    x.XFreeGC(s.d, s.gc);
    x.XDestroyWindow(s.d, s.w);
    x.XCloseDisplay(s.d);
    for (int i = 0; i < NW_KINDS; i++) free(s.copied[i]);
    memset(&s, 0, sizeof s);
    nw_forget();
}

// -- the look of the window -------------------------------------------------------------------

NwMetrics nw_metrics(void) { NwMetrics m = { s.width, s.height, s.scale > 0 ? s.scale : 1 }; return m; }
double nw_rate(void) { return s.rate > 0 ? s.rate : 60; }
uint64_t nw_id(void) { return s.w; }

void nw_title(const char* title) {
    if (!s.d) return;
    x.XStoreName(s.d, s.w, title);
    x.XChangeProperty(s.d, s.w, s.a[A_NET_WM_NAME], s.a[A_UTF8_STRING], 8, PropModeReplace, (const unsigned char*)title, (int)strlen(title));
}
void nw_theme(int32_t dark) {
    if (!s.d) return;
    const char* name = dark ? "dark" : "light";
    x.XChangeProperty(s.d, s.w, s.a[A_GTK_THEME_VARIANT], s.a[A_UTF8_STRING], 8, PropModeReplace, (const unsigned char*)name, (int)strlen(name));
}

// Starts a program and reads what it says; -1 when it cannot be started. With a `most` of 0 ms it waits for as long as it takes.
static int run(char* const argv[], char* out, size_t room, int most_ms) {
    int ends_of[2];
    if (pipe2(ends_of, O_CLOEXEC)) return -1;
    posix_spawn_file_actions_t to;
    posix_spawn_file_actions_init(&to);
    posix_spawn_file_actions_addopen(&to, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&to, ends_of[1], 1);
    posix_spawn_file_actions_addopen(&to, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid;
    int failed = posix_spawnp(&pid, argv[0], &to, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&to);
    close(ends_of[1]);
    if (failed) { close(ends_of[0]); return -1; }
    size_t at = 0;
    for (;;) {
        struct pollfd p = { ends_of[0], POLLIN, 0 };
        int ready = poll(&p, 1, most_ms > 0 ? most_ms : -1);
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0) { kill(pid, SIGKILL); break; }
        ssize_t n = read(ends_of[0], out + at, room - 1 - at);
        if (n <= 0) break;
        at += (size_t)n;
        if (at + 1 >= room) break;
    }
    out[at] = 0;
    close(ends_of[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}
int32_t nw_system_dark(void) {
    char said[256];
    char* ask[] = { "gsettings", "get", "org.gnome.desktop.interface", "color-scheme", NULL };
    if (run(ask, said, sizeof said, 500) == 0 && strstr(said, "dark")) return 1;
    const char* theme = getenv("GTK_THEME");
    return theme && strstr(theme, "dark") ? 1 : 0;
}

static void tell_manager(Atom type, long a, long b, long c, long d) {
    XEvent e = { 0 };
    e.xclient.type = ClientMessage;
    e.xclient.window = s.w;
    e.xclient.message_type = type;
    e.xclient.format = 32;
    e.xclient.data.l[0] = a;
    e.xclient.data.l[1] = b;
    e.xclient.data.l[2] = c;
    e.xclient.data.l[3] = d;
    x.XSendEvent(s.d, DefaultRootWindow(s.d), False, SubstructureNotifyMask | SubstructureRedirectMask, &e);
    x.XFlush(s.d);
}
void nw_focus(void) {
    if (!s.d) return;
    x.XRaiseWindow(s.d, s.w);
    tell_manager(s.a[A_NET_ACTIVE_WINDOW], 1, (long)s.last_time, 0, 0);
}
static int has_state(int atom) {
    Atom type;
    int format, on = 0;
    unsigned long n = 0, left;
    unsigned char* list = NULL;
    if (x.XGetWindowProperty(s.d, s.w, s.a[A_NET_WM_STATE], 0, 64, False, XA_ATOM, &type, &format, &n, &left, &list) == Success && list) {
        if (format == 32) for (unsigned long i = 0; i < n; i++) if (((Atom*)list)[i] == s.a[atom]) on = 1;
        x.XFree(list);
    }
    return on;
}
int32_t nw_is_fullscreen(void) { return s.d ? has_state(A_NET_WM_STATE_FULLSCREEN) : 0; }
void nw_fullscreen(int32_t on) { if (s.d) tell_manager(s.a[A_NET_WM_STATE], on ? 1 : 0, (long)s.a[A_NET_WM_STATE_FULLSCREEN], 0, 1); }

// In the order of `CursorIcon`. The names are those of cursor themes, the shapes those every server has.
static const struct { const char* name; unsigned shape; } cursors[11] = {
    { "default", XC_left_ptr }, { "pointer", XC_hand2 }, { "grab", XC_hand1 }, { "grabbing", XC_fleur }, { "crosshair", XC_crosshair },
    { "text", XC_xterm }, { "move", XC_fleur }, { "nwse-resize", XC_bottom_right_corner }, { "nesw-resize", XC_bottom_left_corner },
    { "ns-resize", XC_sb_v_double_arrow }, { "ew-resize", XC_sb_h_double_arrow },
};
void nw_cursor(int32_t icon) {
    if (!s.d || icon < 0 || icon > 10 || icon == s.cursor) return;
    if (!s.cursors[icon]) {
        static Cursor (*themed)(Display*, const char*);
        static int looked;
        if (!looked++) {
            void* lib = dlopen("libXcursor.so.1", RTLD_NOW);
            if (lib) themed = (Cursor (*)(Display*, const char*))dlsym(lib, "XcursorLibraryLoadCursor");
        }
        if (themed) s.cursors[icon] = themed(s.d, cursors[icon].name);
        if (!s.cursors[icon]) s.cursors[icon] = x.XCreateFontCursor(s.d, cursors[icon].shape);
    }
    s.cursor = icon;
    x.XDefineCursor(s.d, s.w, s.cursors[icon]);
    x.XFlush(s.d);
}

static int make_image(uint32_t w, uint32_t h) {
    if (s.image && s.image->width == (int)w && s.image->height == (int)h) return 1;
    drop_image();
    if (s.can_share) {
        s.image = x.XShmCreateImage(s.d, s.visual, 24, ZPixmap, NULL, &s.shm, w, h);
        if (s.image) {
            s.shm.shmid = shmget(IPC_PRIVATE, (size_t)s.image->bytes_per_line * h, IPC_CREAT | 0600);
            s.shm.shmaddr = s.shm.shmid < 0 ? (char*)-1 : shmat(s.shm.shmid, NULL, 0);
            if (s.shm.shmaddr != (char*)-1) {
                s.image->data = s.shm.shmaddr;
                s.shm.readOnly = True;
                s.broken = 0;
                x.XShmAttach(s.d, &s.shm);
                x.XSync(s.d, False);
            }
            // Gone once both sides have let go of it, however this program ends.
            if (s.shm.shmid >= 0) shmctl(s.shm.shmid, IPC_RMID, NULL);
            if (s.shm.shmaddr != (char*)-1 && !s.broken && s.image->bits_per_pixel == 32) return 1;
            if (s.shm.shmaddr != (char*)-1) shmdt(s.shm.shmaddr);
            s.image->data = NULL;
            s.image->f.destroy_image(s.image);
            s.image = NULL;
        }
        memset(&s.shm, 0, sizeof s.shm);
        // A server on another machine.
        s.can_share = 0;
    }
    char* data = malloc((size_t)w * h * 4);
    if (!data) return 0;
    s.image = x.XCreateImage(s.d, s.visual, 24, ZPixmap, 0, data, w, h, 32, (int)(w * 4));
    if (s.image && s.image->bits_per_pixel == 32) return 1;
    if (s.image) { s.image->data = NULL; s.image->f.destroy_image(s.image); s.image = NULL; }
    free(data);
    return 0;
}
void nw_present(const uint8_t* px, size_t len, uint32_t w, uint32_t h) {
    if (!s.d || !w || !h || len < (size_t)w * h * 4 || !make_image(w, h)) return;
    size_t row = (size_t)w * 4;
    if ((size_t)s.image->bytes_per_line == row) memcpy(s.image->data, px, row * h);
    else for (uint32_t y = 0; y < h; y++) memcpy(s.image->data + (size_t)s.image->bytes_per_line * y, px + row * y, row);
    if (s.shm.shmaddr) x.XShmPutImage(s.d, s.w, s.gc, s.image, 0, 0, 0, 0, w, h, False);
    else x.XPutImage(s.d, s.w, s.gc, s.image, 0, 0, 0, 0, w, h);
    // The next frame is written into the same memory.
    x.XSync(s.d, False);
}

// -- keys -------------------------------------------------------------------------------------

static uint32_t mods_of(unsigned state) {
    return ((state & ShiftMask) ? NW_SHIFT : 0) | ((state & Mod1Mask) ? NW_ALT : 0) | ((state & ControlMask) ? NW_META : 0);
}
static void set_mods(uint32_t mods) {
    if (mods == s.mods) return;
    s.mods = mods;
    push(event_of(NW_MODS));
}
static uint32_t mod_of(KeySym k) {
    switch (k) {
        case XK_Shift_L: case XK_Shift_R: return NW_SHIFT;
        case XK_Control_L: case XK_Control_R: return NW_META;
        case XK_Alt_L: case XK_Alt_R: case XK_Meta_L: case XK_Meta_R: return NW_ALT;
        default: return 0;
    }
}
static void on_key(XKeyEvent* k) {
    int pressed = k->type == KeyPress;
    char small[64], *text = small;
    KeySym sym = 0;
    Status status = XLookupBoth;
    int n = 0;
    if (pressed && s.ic && s.ime_on && !(k->state & ControlMask)) {
        n = x.Xutf8LookupString(s.ic, k, small, sizeof small, &sym, &status);
        if (status == XBufferOverflow && (text = malloc((size_t)n + 1))) n = x.Xutf8LookupString(s.ic, k, text, n, &sym, &status);
        if (!text) return;
        if (status == XLookupKeySym || status == XLookupNone) n = 0;
        // From an input method, or a letter made of several presses.
        if (n > 0 && (status == XLookupChars || !k->keycode)) {
            nw_push(event_of(NW_COMMIT), text, (size_t)n);
            if (text != small) free(text);
            return;
        }
    } else {
        // Without Ctrl, which makes control codes of letters.
        XKeyEvent plain = *k;
        plain.state &= ~(unsigned)(ControlMask | Mod4Mask);
        plain.type = KeyPress;
        if (s.ic) n = x.Xutf8LookupString(s.ic, &plain, small, sizeof small, &sym, &status);
        if (!s.ic || status == XBufferOverflow) n = x.XLookupString(&plain, small, sizeof small, &sym, NULL);
        else if (status == XLookupKeySym || status == XLookupNone) n = 0;
    }
    uint32_t mod = mod_of(sym), mods = mods_of(k->state);
    set_mods(pressed ? mods | mod : mods & ~mod);
    unsigned code = k->keycode & 255;
    NwEvent e = event_of(NW_KEY);
    e.code = code >= 8 ? (int)code - 8 : 0;
    e.flag = pressed;
    e.repeat = pressed && s.down[code];
    s.down[code] = (uint8_t)pressed;
    nw_push(e, text, n > 0 ? (size_t)n : 0);
    if (text != small) free(text);
}
void nw_ime(int32_t on) {
    if (!s.d || s.ime_on == on) return;
    s.ime_on = on;
    if (!s.ic) return;
    if (on && s.focused) x.XSetICFocus(s.ic); else x.XUnsetICFocus(s.ic);
}
void nw_ime_at(double px, double py, double w, double h) {
    (void)w;
    if (!s.ic) return;
    XPoint at = { (short)(px * s.scale), (short)((py + h) * s.scale) };
    XVaNestedList list = x.XVaCreateNestedList(0, XNSpotLocation, &at, NULL);
    if (!list) return;
    x.XSetICValues(s.ic, XNPreeditAttributes, list, NULL);
    x.XFree(list);
}

// -- copying and pasting ----------------------------------------------------------------------

static int kind_of(Atom target) {
    if (target == s.a[A_CARDS]) return NW_CARDS;
    if (target == s.a[A_PNG]) return NW_PNG;
    if (target == s.a[A_UTF8_STRING] || target == s.a[A_TEXT_UTF8] || target == s.a[A_TEXT_PLAIN]) return NW_TEXT;
    return -1;
}
int32_t nw_copy(int32_t kind, const uint8_t* bytes, size_t len, int32_t first) {
    if (!s.d || kind < 0 || kind >= NW_KINDS) return 0;
    if (first) for (int i = 0; i < NW_KINDS; i++) { free(s.copied[i]); s.copied[i] = NULL; s.copied_len[i] = 0; }
    uint8_t* own = malloc(len ? len : 1);
    if (!own) return 0;
    if (len) memcpy(own, bytes, len);
    free(s.copied[kind]);
    s.copied[kind] = own;
    s.copied_len[kind] = len;
    x.XSetSelectionOwner(s.d, s.a[A_CLIPBOARD], s.w, CurrentTime);
    x.XFlush(s.d);
    return x.XGetSelectionOwner(s.d, s.a[A_CLIPBOARD]) == s.w;
}
static size_t piece(void) {
    long most = x.XExtendedMaxRequestSize(s.d);
    if (!most) most = x.XMaxRequestSize(s.d);
    // Counted in four bytes, with room for the head of the request.
    size_t bytes = (size_t)most * 4 - 256;
    return bytes > 1 << 20 ? 1 << 20 : bytes;
}
static void answer(const XSelectionRequestEvent* r) {
    XEvent reply = { 0 };
    reply.xselection.type = SelectionNotify;
    reply.xselection.requestor = r->requestor;
    reply.xselection.selection = r->selection;
    reply.xselection.target = r->target;
    reply.xselection.time = r->time;
    Atom to = r->property ? r->property : r->target;
    int kind = kind_of(r->target);
    if (r->target == s.a[A_TARGETS]) {
        Atom list[6];
        int n = 0;
        list[n++] = s.a[A_TARGETS];
        if (s.copied[NW_TEXT]) { list[n++] = s.a[A_UTF8_STRING]; list[n++] = s.a[A_TEXT_UTF8]; list[n++] = s.a[A_TEXT_PLAIN]; }
        if (s.copied[NW_CARDS]) list[n++] = s.a[A_CARDS];
        if (s.copied[NW_PNG]) list[n++] = s.a[A_PNG];
        x.XChangeProperty(s.d, r->requestor, to, XA_ATOM, 32, PropModeReplace, (unsigned char*)list, n);
        reply.xselection.property = to;
    } else if (kind >= 0 && s.copied[kind]) {
        size_t len = s.copied_len[kind];
        if (len <= piece()) {
            x.XChangeProperty(s.d, r->requestor, to, r->target, 8, PropModeReplace, s.copied[kind], (int)len);
            reply.xselection.property = to;
        } else {
            Sending* out = calloc(1, sizeof *out);
            uint8_t* own = out ? malloc(len) : NULL;
            if (own) {
                memcpy(own, s.copied[kind], len);
                *out = (Sending){ s.sending, r->requestor, to, r->target, own, len, 0 };
                s.sending = out;
                long size = (long)len;
                x.XSelectInput(s.d, r->requestor, PropertyChangeMask);
                x.XChangeProperty(s.d, r->requestor, to, s.a[A_INCR], 32, PropModeReplace, (unsigned char*)&size, 1);
                reply.xselection.property = to;
            } else {
                free(out);
            }
        }
    }
    x.XSendEvent(s.d, r->requestor, False, 0, &reply);
    x.XFlush(s.d);
}
// The other program took a piece: here is the next one, and an empty one at the end.
static void send_on(Window to, Atom property) {
    for (Sending** at = &s.sending; *at; at = &(*at)->next) {
        Sending* o = *at;
        if (o->to != to || o->property != property) continue;
        size_t n = o->len - o->at, most = piece();
        if (n > most) n = most;
        x.XChangeProperty(s.d, to, property, o->type, 8, PropModeReplace, o->bytes + o->at, (int)n);
        x.XFlush(s.d);
        o->at += n;
        if (!n) drop_sending(at);
        return;
    }
}

static void handle(XEvent* e);
// Waits for an event of one kind about our window. Requests for what we copied are answered meanwhile: the owner of the clipboard
// may be a program that waits for us.
static int wait_for(int type, XEvent* out, uint64_t until) {
    for (;;) {
        if (x.XCheckTypedWindowEvent(s.d, s.w, type, out)) return 1;
        XEvent other;
        if (type != SelectionRequest && x.XCheckTypedWindowEvent(s.d, s.w, SelectionRequest, &other)) { handle(&other); continue; }
        uint64_t now = now_ns();
        if (now >= until) return 0;
        struct pollfd p = { ConnectionNumber(s.d), POLLIN, 0 };
        poll(&p, 1, (int)((until - now) / 1000000) + 1);
    }
}
// Adds what is in a property to `out`, and removes it there. False when it would be more than `most`.
static int take_property(Atom property, Atom* type, uint8_t** out, size_t* len, uint64_t most) {
    unsigned long left = 1;
    for (long at = 0; left; ) {
        int format;
        unsigned long n = 0;
        unsigned char* got = NULL;
        if (x.XGetWindowProperty(s.d, s.w, property, at, 1 << 18, False, AnyPropertyType, type, &format, &n, &left, &got) != Success) return 0;
        size_t bytes = format == 32 ? n * sizeof(long) : format == 16 ? n * 2 : n;
        uint8_t* more = *len + bytes <= most ? realloc(*out, *len + bytes + 1) : NULL;
        if (!more) { if (got) x.XFree(got); x.XDeleteProperty(s.d, s.w, property); return 0; }
        *out = more;
        if (bytes) memcpy(*out + *len, got, bytes);
        *len += bytes;
        if (got) x.XFree(got);
        if (!n) break;
        at += (long)(n * (unsigned)format / 32);
    }
    x.XDeleteProperty(s.d, s.w, property);
    return 1;
}
// Asks whoever has `selection` for it. 0 when there is none, 1 when it is in `out`, 2 when it is more than `most`.
static int fetch(Atom selection, Atom target, uint64_t most, Time when, uint8_t** out, size_t* len) {
    *out = NULL;
    *len = 0;
    if (!x.XGetSelectionOwner(s.d, selection)) return 0;
    x.XDeleteProperty(s.d, s.w, s.a[A_NAPKIN_PASTE]);
    x.XConvertSelection(s.d, selection, target, s.a[A_NAPKIN_PASTE], s.w, when);
    x.XFlush(s.d);
    XEvent e;
    uint64_t until = now_ns() + 2000000000u;
    do {
        if (!wait_for(SelectionNotify, &e, until)) return 0;
    } while (e.xselection.selection != selection || e.xselection.target != target);
    if (!e.xselection.property) return 0;
    while (x.XCheckTypedWindowEvent(s.d, s.w, PropertyNotify, &e)) {}
    Atom type = 0;
    if (!take_property(s.a[A_NAPKIN_PASTE], &type, out, len, most)) goto too_much;
    if (type != s.a[A_INCR]) return 1;
    *len = 0;
    for (;;) {
        do {
            if (!wait_for(PropertyNotify, &e, now_ns() + 2000000000u)) { free(*out); *out = NULL; return 0; }
        } while (e.xproperty.atom != s.a[A_NAPKIN_PASTE] || e.xproperty.state != PropertyNewValue);
        size_t before = *len;
        if (!take_property(s.a[A_NAPKIN_PASTE], &type, out, len, most)) goto too_much;
        if (*len == before) return 1;
    }
too_much:
    free(*out);
    *out = NULL;
    *len = 0;
    return 2;
}
static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
// `file://` addresses, a line each, to paths with a NUL after each. The result is never longer.
static size_t paths_of(uint8_t* list, size_t len, uint32_t* count) {
    size_t to = 0, at = 0;
    *count = 0;
    while (at < len) {
        size_t end = at;
        while (end < len && list[end] != '\n' && list[end] != '\r' && list[end]) end++;
        const char* line = (const char*)list + at;
        if (end - at > 7 && !memcmp(line, "file://", 7)) {
            size_t p = at + 7;
            // The name of this machine may stand before the path.
            while (p < end && list[p] != '/') p++;
            if (p < end) {
                for (; p < end; p++) {
                    int high = list[p] == '%' && p + 2 < end + 0 + 1 ? hex((char)list[p + 1]) : -1;
                    int low = high >= 0 && p + 2 < end ? hex((char)list[p + 2]) : -1;
                    if (low >= 0) { list[to++] = (uint8_t)(high * 16 + low); p += 2; } else list[to++] = list[p];
                }
                list[to++] = 0;
                ++*count;
            }
        }
        at = end + 1;
    }
    return to;
}
// How many bytes wait for nw_text; all ones when there would be more than `most`.
uint64_t nw_paste(int32_t kind, uint64_t most) {
    nw_say(NULL, 0);
    if (!s.d || kind < 0 || kind >= NW_KINDS) return 0;
    if (x.XGetSelectionOwner(s.d, s.a[A_CLIPBOARD]) == s.w) {
        size_t len = s.copied_len[kind];
        if (!s.copied[kind]) return 0;
        if (len > most) return UINT64_MAX;
        char* own = malloc(len ? len : 1);
        if (!own) return 0;
        memcpy(own, s.copied[kind], len);
        nw_say(own, len);
        return len;
    }
    static const int targets[NW_KINDS] = { A_UTF8_STRING, A_CARDS, A_PNG, A_URI_LIST };
    uint8_t* got;
    size_t len;
    int how = fetch(s.a[A_CLIPBOARD], s.a[targets[kind]], most, CurrentTime, &got, &len);
    if (how == 2) return UINT64_MAX;
    if (how == 0) return 0;
    uint32_t count;
    if (kind == NW_FILES) len = paths_of(got, len, &count);
    nw_say((char*)got, len);
    return nw_said_len;
}

// -- files dragged here -----------------------------------------------------------------------

static void tell_dragger(int type, long b, long e) {
    XEvent m = { 0 };
    m.xclient.type = ClientMessage;
    m.xclient.window = s.dragger;
    m.xclient.message_type = s.a[type];
    m.xclient.format = 32;
    m.xclient.data.l[0] = (long)s.w;
    m.xclient.data.l[1] = b;
    if (type == A_XDND_FINISHED) m.xclient.data.l[2] = e; else m.xclient.data.l[4] = e;
    x.XSendEvent(s.d, s.dragger, False, 0, &m);
    x.XFlush(s.d);
}
static void end_drag(void) {
    if (s.drag_seen) push(event_of(NW_HOVER_LEFT));
    s.dragger = 0;
    s.drag_type = 0;
    s.drag_seen = 0;
    s.drag_count = 0;
}
static void on_drag(const XClientMessageEvent* m) {
    if (m->message_type == s.a[A_XDND_ENTER]) {
        end_drag();
        s.dragger = (Window)m->data.l[0];
        Atom listed[64];
        unsigned long n = 0;
        if (m->data.l[1] & 1) {
            Atom type;
            int format;
            unsigned long left;
            unsigned char* list = NULL;
            if (x.XGetWindowProperty(s.d, s.dragger, s.a[A_XDND_TYPE_LIST], 0, 64, False, XA_ATOM, &type, &format, &n, &left, &list) == Success && list) {
                if (format != 32) n = 0;
                if (n > 64) n = 64;
                memcpy(listed, list, n * sizeof(Atom));
                x.XFree(list);
            }
        } else {
            for (int i = 2; i < 5; i++) listed[n++] = (Atom)m->data.l[i];
        }
        for (unsigned long i = 0; i < n; i++) if (listed[i] == s.a[A_URI_LIST]) s.drag_type = listed[i];
    } else if (m->message_type == s.a[A_XDND_POSITION] && (Window)m->data.l[0] == s.dragger) {
        int px, py;
        Window child;
        x.XTranslateCoordinates(s.d, DefaultRootWindow(s.d), s.w, (int)((m->data.l[2] >> 16) & 0xffff), (int)(m->data.l[2] & 0xffff), &px, &py, &child);
        s.drag_x = px / s.scale;
        s.drag_y = py / s.scale;
        s.drag_time = (Time)m->data.l[3];
        if (s.drag_type) {
            if (!s.drag_seen) {
                uint8_t* got;
                size_t len;
                if (fetch(s.a[A_XDND_SELECTION], s.drag_type, 1 << 20, s.drag_time, &got, &len) == 1) { paths_of(got, len, &s.drag_count); free(got); }
            }
            if (s.drag_count) {
                NwEvent e = event_of(NW_HOVERED);
                e.x = s.drag_x;
                e.y = s.drag_y;
                e.count = s.drag_count;
                push(e);
                s.drag_seen = 1;
            }
        }
        int yes = s.drag_count > 0;
        tell_dragger(A_XDND_STATUS, yes, yes ? (long)s.a[A_XDND_ACTION_COPY] : 0);
    } else if (m->message_type == s.a[A_XDND_LEAVE]) {
        end_drag();
    } else if (m->message_type == s.a[A_XDND_DROP] && (Window)m->data.l[0] == s.dragger) {
        uint8_t* got = NULL;
        size_t len = 0;
        uint32_t count = 0;
        if (s.drag_type && fetch(s.a[A_XDND_SELECTION], s.drag_type, 1 << 20, (Time)m->data.l[2], &got, &len) == 1) len = paths_of(got, len, &count);
        tell_dragger(A_XDND_FINISHED, count > 0, count ? (long)s.a[A_XDND_ACTION_COPY] : 0);
        if (count) {
            s.drag_seen = 0;
            NwEvent e = event_of(NW_DROPPED);
            e.x = s.drag_x;
            e.y = s.drag_y;
            e.count = count;
            nw_push(e, (char*)got, len);
        }
        free(got);
        end_drag();
    }
}

// -- events -----------------------------------------------------------------------------------

static void on_button(const XButtonEvent* b) {
    set_mods(mods_of(b->state));
    // 4 to 7 are the wheel: up, down, left, right.
    if (b->button >= 4 && b->button <= 7) {
        if (b->type != ButtonPress) return;
        NwEvent e = event_of(NW_WHEEL);
        e.x = b->x / s.scale;
        e.y = b->y / s.scale;
        e.dy = b->button == 4 ? 1 : b->button == 5 ? -1 : 0;
        e.dx = b->button == 6 ? 1 : b->button == 7 ? -1 : 0;
        push(e);
        return;
    }
    NwEvent e = event_of(NW_BUTTON);
    e.x = b->x / s.scale;
    e.y = b->y / s.scale;
    e.flag = b->type == ButtonPress;
    // Left, right, middle, back, forward.
    e.code = b->button == 1 ? 0 : b->button == 3 ? 1 : b->button == 2 ? 2 : b->button == 8 ? 3 : b->button == 9 ? 4 : (int)b->button;
    push(e);
}
static void on_pointer(int kind, int px, int py) {
    NwEvent e = event_of(kind);
    e.x = px / s.scale;
    e.y = py / s.scale;
    push(e);
}

static void handle(XEvent* e) {
    if (e->type == SelectionRequest) { answer(&e->xselectionrequest); return; }
    if (e->type == PropertyNotify && e->xproperty.window != s.w) {
        if (e->xproperty.state == PropertyDelete) send_on(e->xproperty.window, e->xproperty.atom);
        return;
    }
    if (e->xany.window != s.w) return;
    switch (e->type) {
        case ConfigureNotify: {
            XEvent next;
            while (x.XCheckTypedWindowEvent(s.d, s.w, ConfigureNotify, &next)) *e = next;
            uint32_t w = (uint32_t)e->xconfigure.width, h = (uint32_t)e->xconfigure.height;
            if (w == s.width && h == s.height) break;
            s.width = w;
            s.height = h;
            NwEvent r = event_of(NW_RESIZED);
            r.width = w;
            r.height = h;
            push(r);
            nw_redraw();
            break;
        }
        case Expose:
            if (!e->xexpose.count) nw_redraw();
            break;
        case MapNotify: case UnmapNotify: case VisibilityNotify: {
            if (e->type == MapNotify) s.mapped = 1;
            if (e->type == UnmapNotify) s.mapped = 0;
            NwEvent o = event_of(NW_OCCLUDED);
            o.flag = !s.mapped || (e->type == VisibilityNotify && e->xvisibility.state == VisibilityFullyObscured);
            push(o);
            if (!o.flag) nw_redraw();
            break;
        }
        case FocusIn: case FocusOut: {
            if (e->xfocus.detail == NotifyPointer || e->xfocus.mode == NotifyGrab || e->xfocus.mode == NotifyUngrab) break;
            s.focused = e->type == FocusIn;
            if (s.ic && s.ime_on) { if (s.focused) x.XSetICFocus(s.ic); else x.XUnsetICFocus(s.ic); }
            if (!s.focused) { set_mods(0); memset(s.down, 0, sizeof s.down); }
            NwEvent f = event_of(NW_FOCUSED);
            f.flag = s.focused;
            push(f);
            break;
        }
        case KeyPress: case KeyRelease:
            s.last_time = e->xkey.time;
            on_key(&e->xkey);
            break;
        case ButtonPress: case ButtonRelease:
            s.last_time = e->xbutton.time;
            on_button(&e->xbutton);
            break;
        case MotionNotify:
            set_mods(mods_of(e->xmotion.state));
            on_pointer(NW_MOVED, e->xmotion.x, e->xmotion.y);
            break;
        case EnterNotify: case LeaveNotify:
            // A press grabs the pointer, and the server says that it left and came back.
            if (e->xcrossing.mode != NotifyNormal) break;
            s.inside = e->type == EnterNotify;
            on_pointer(s.inside ? NW_ENTERED : NW_LEFT, e->xcrossing.x, e->xcrossing.y);
            break;
        case MappingNotify:
            x.XRefreshKeyboardMapping(&e->xmapping);
            break;
        // Another program closed it by force.
        case DestroyNotify:
            if (!nw_has(NW_QUIT)) push(event_of(NW_QUIT));
            break;
        case ClientMessage:
            if (e->xclient.message_type == s.a[A_WM_PROTOCOLS]) {
                Atom what = (Atom)e->xclient.data.l[0];
                if (what == s.a[A_WM_DELETE_WINDOW]) push(event_of(NW_CLOSE));
                if (what == s.a[A_NET_WM_PING]) {
                    e->xclient.window = DefaultRootWindow(s.d);
                    x.XSendEvent(s.d, e->xclient.window, False, SubstructureNotifyMask | SubstructureRedirectMask, e);
                }
            } else {
                on_drag(&e->xclient);
            }
            break;
        default: break;
    }
}

static void take_wakes(void) {
    int fd = atomic_load(&bell);
    uint64_t n;
    if (fd >= 0) while (read(fd, &n, sizeof n) > 0) {}
    if (atomic_exchange(&ended, 0) && !nw_has(NW_QUIT)) push(event_of(NW_QUIT));
    if (atomic_exchange(&woken, 0) && !nw_has(NW_WOKEN)) push(event_of(NW_WOKEN));
    pthread_mutex_lock(&panel.lock);
    if (panel.done) {
        NwEvent e = event_of(NW_DIALOG);
        e.token = panel.token;
        e.flag = panel.chosen;
        nw_push(e, panel.path, panel.path ? strlen(panel.path) : 0);
        free(panel.path);
        panel.path = NULL;
        panel.done = panel.up = 0;
    }
    pthread_mutex_unlock(&panel.lock);
}

void nw_redraw(void) { if (s.d) nw_frame.asked = 1; }

int32_t nw_poll(uint64_t timeout_ns, NwEvent* out) {
    if (!s.d) return 0;
    uint64_t start = now_ns(), end = timeout_ns > UINT64_MAX - start ? UINT64_MAX : start + timeout_ns;
    for (;;) {
        // No more than a screenful of events at a time, so that a frame gets its turn.
        for (int i = 0; i < 256 && x.XPending(s.d) > 0; i++) {
            XEvent e;
            x.XNextEvent(s.d, &e);
            if (!x.XFilterEvent(&e, None)) handle(&e);
        }
        take_wakes();
        uint64_t now = now_ns();
        if (nw_take_frame(now, s.rate, out)) return 1;
        if (nw_pop(out)) return 1;
        if (now >= end) return 0;
        uint64_t until = end;
        if (nw_frame.asked && nw_frame_due(s.rate) < until) until = nw_frame_due(s.rate);
        struct pollfd p[2] = { { ConnectionNumber(s.d), POLLIN, 0 }, { atomic_load(&bell), POLLIN, 0 } };
        struct timespec left = { 0, 0 };
        if (until != UINT64_MAX && until > now) { left.tv_sec = (time_t)((until - now) / 1000000000u); left.tv_nsec = (long)((until - now) % 1000000000u); }
        if (ppoll(p, 2, until == UINT64_MAX ? NULL : &left, NULL) > 0 && (p[0].revents & (POLLERR | POLLHUP))) {
            // The screen is gone. What is being edited can still be saved.
            push(event_of(NW_QUIT));
            nw_pop(out);
            return 1;
        }
    }
}
// Nothing here runs a loop of its own while the window is dragged larger.
void nw_live(void (*handler)(uint64_t), uint64_t ctx) { (void)handler; (void)ctx; }

// -- choosing a folder ------------------------------------------------------------------------

typedef struct { char *title, *dir; uint64_t token; } Asked;
static void* ask_folder(void* given) {
    Asked* a = given;
    char said[4096 + 2] = "";
    size_t dir_len = strlen(a->dir);
    char* start = malloc(dir_len + 14);
    int how = -1;
    if (start) {
        sprintf(start, "--filename=%s/", a->dir);
        char* zenity[] = { "zenity", "--file-selection", "--directory", "--title", a->title, start, NULL };
        how = run(zenity, said, sizeof said, 0);
        if (how < 0) {
            char* kde[] = { "kdialog", "--title", a->title, "--getexistingdirectory", a->dir, NULL };
            how = run(kde, said, sizeof said, 0);
        }
        free(start);
    }
    said[strcspn(said, "\n")] = 0;
    pthread_mutex_lock(&panel.lock);
    panel.chosen = how == 0 && said[0];
    panel.path = panel.chosen ? strdup(said) : NULL;
    panel.done = 1;
    pthread_mutex_unlock(&panel.lock);
    free(a->title);
    free(a->dir);
    free(a);
    ring();
    return NULL;
}
static int on_path(const char* name) {
    const char* p = getenv("PATH");
    char full[4096];
    while (p && *p) {
        size_t n = strcspn(p, ":");
        if (n && n + strlen(name) + 2 < sizeof full) {
            sprintf(full, "%.*s/%s", (int)n, p, name);
            if (!access(full, X_OK)) return 1;
        }
        p += n;
        if (*p) p++;
    }
    return 0;
}
// 0 when one is up already, or when the desktop has no program that asks.
uint64_t nw_pick_folder(const char* title, const char* dir) {
    static uint64_t tokens;
    if (!on_path("zenity") && !on_path("kdialog")) return 0;
    pthread_mutex_lock(&panel.lock);
    int up = panel.up;
    if (!up) { panel.up = 1; panel.token = ++tokens; }
    uint64_t token = panel.token;
    pthread_mutex_unlock(&panel.lock);
    if (up) return 0;
    Asked* a = calloc(1, sizeof *a);
    pthread_t t;
    if (a && (a->title = strdup(title)) && (a->dir = strdup(dir)) && !pthread_create(&t, NULL, ask_folder, a)) {
        pthread_detach(t);
        return token;
    }
    if (a) { free(a->title); free(a->dir); free(a); }
    pthread_mutex_lock(&panel.lock);
    panel.up = 0;
    pthread_mutex_unlock(&panel.lock);
    return 0;
}

uint64_t nw_local_time(uint8_t* out, size_t room) {
    time_t now = time(NULL);
    struct tm t;
    return localtime_r(&now, &t) ? strftime((char*)out, room, "%Y-%m-%d-%H%M%S", &t) : 0;
}

#else // Built without the headers of X11: everything works but the window.
int32_t nw_open(const char* title, double w, double h, double min_w, double min_h, uint32_t flags) {
    (void)title, (void)w, (void)h, (void)min_w, (void)min_h, (void)flags;
    return 3;
}
void nw_close(void) { (void)nw_has, (void)nw_push, (void)nw_take_frame, nw_forget(); }
int32_t nw_poll(uint64_t t, NwEvent* out) { (void)t, (void)out; return 0; }
void nw_wake(void) {}
void nw_redraw(void) {}
NwMetrics nw_metrics(void) { NwMetrics m = { 0, 0, 1 }; return m; }
double nw_rate(void) { return 60; }
uint64_t nw_id(void) { return 0; }
void nw_present(const uint8_t* px, size_t len, uint32_t w, uint32_t h) { (void)px, (void)len, (void)w, (void)h; }
void nw_title(const char* t) { (void)t; }
void nw_theme(int32_t d) { (void)d; }
int32_t nw_system_dark(void) { return 0; }
void nw_focus(void) {}
void nw_fullscreen(int32_t on) { (void)on; }
int32_t nw_is_fullscreen(void) { return 0; }
void nw_cursor(int32_t i) { (void)i; }
void nw_ime(int32_t on) { (void)on; }
void nw_ime_at(double x, double y, double w, double h) { (void)x, (void)y, (void)w, (void)h; }
void nw_live(void (*f)(uint64_t), uint64_t c) { (void)f, (void)c; }
int32_t nw_copy(int32_t k, const uint8_t* b, size_t n, int32_t f) { (void)k, (void)b, (void)n, (void)f; return 0; }
uint64_t nw_paste(int32_t k, uint64_t m) { (void)k, (void)m; return 0; }
uint64_t nw_pick_folder(const char* t, const char* d) { (void)t, (void)d; return 0; }
uint64_t nw_local_time(uint8_t* out, size_t room) { (void)out, (void)room; return 0; }
#endif
