// The window on Windows 10 (1809) and later, with Win32. Pixels come from the CPU and are kept in one bitmap, which GDI shows.
#define UNICODE
#define _UNICODE
#define COBJMACROS
#define INITGUID
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "window.h"
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <imm.h>
#include <ole2.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>
#include <wincodec.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 2
#endif

enum { LIVE_TIMER = 1, WHOLE_PICTURE = 64 * 1024 * 1024 };

static struct {
    HWND w;
    uint32_t width, height, flags;
    double scale, rate, forced_scale, min_w, min_h;
    uint32_t mods;
    HCURSOR cursor;
    int inside, focused, hidden, dark, system_dark;
    double px, py;
    // Mouse buttons that are down, a bit each.
    uint32_t buttons;
    WCHAR high;
    int ime_on, composing, false_ctrl;
    // The last frame, for when the system wants it again.
    HDC mem;
    HBITMAP bitmap;
    HGDIOBJ was_bitmap;
    uint8_t* bits;
    uint32_t bits_w, bits_h;
    int fullscreen;
    WINDOWPLACEMENT before;
    LONG_PTR style_before;
    // The system runs a loop of its own while the window is moved or sized or its menu is up.
    int modal, in_live;
    void (*live)(uint64_t);
    uint64_t live_ctx;
    HANDLE timer;
    int ole, drags;
    uint32_t drag_count;
    int drag_seen;
    LONG drag_x, drag_y;
    UINT cards, png;
} s;

static HANDLE bell;
static volatile LONG woken, ended, closed;
// A folder that was chosen, from the thread that asked for it.
static struct { SRWLOCK lock; int up, done, chosen; uint64_t token; char* path; } panel = { SRWLOCK_INIT, 0, 0, 0, 0, NULL };

static uint64_t now_ns(void) {
    static LARGE_INTEGER per_second;
    LARGE_INTEGER t;
    if (!per_second.QuadPart) QueryPerformanceFrequency(&per_second);
    QueryPerformanceCounter(&t);
    uint64_t n = (uint64_t)t.QuadPart, f = (uint64_t)per_second.QuadPart;
    return n / f * 1000000000u + n % f * 1000000000u / f;
}
static NwEvent event_of(int kind) { NwEvent e = { 0 }; e.kind = kind; e.mods = s.mods; e.scale = s.scale; return e; }
static void push(NwEvent e) { nw_push(e, NULL, 0); }
static void push_flag(int kind, int on) { NwEvent e = event_of(kind); e.flag = on; push(e); }

static void ring(void) { if (bell) SetEvent(bell); }
void nw_wake(void) { InterlockedExchange(&woken, 1); ring(); }

// -- text -------------------------------------------------------------------------------------

static WCHAR* wide_of(const char* text, int len, int* units) {
    int n = MultiByteToWideChar(CP_UTF8, 0, text, len, NULL, 0);
    WCHAR* out = malloc(((size_t)n + 1) * sizeof(WCHAR));
    if (!out) return NULL;
    if (n) MultiByteToWideChar(CP_UTF8, 0, text, len, out, n);
    out[n] = 0;
    if (units) *units = n;
    return out;
}
static char* utf8_of(const WCHAR* text, int units, size_t* len) {
    int n = units ? WideCharToMultiByte(CP_UTF8, 0, text, units, NULL, 0, NULL, NULL) : 0;
    char* out = malloc((size_t)n + 1);
    if (!out) return NULL;
    if (n) WideCharToMultiByte(CP_UTF8, 0, text, units, out, n, NULL, NULL);
    out[n] = 0;
    if (len) *len = (size_t)n;
    return out;
}
static void push_text(NwEvent e, const WCHAR* text, int units) {
    size_t len = 0;
    char* said = units > 0 ? utf8_of(text, units, &len) : NULL;
    nw_push(e, said, said ? len : 0);
    free(said);
}
// The program writes `/` between folders everywhere, which Windows takes too.
static void slashes(char* path, size_t len) { for (size_t i = 0; i < len; i++) if (path[i] == '\\') path[i] = '/'; }

// -- what the system says ---------------------------------------------------------------------

int32_t nw_system_dark(void) {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size);
    return light == 0;
}
static double scale_of(UINT dpi) { return s.forced_scale > 0 ? s.forced_scale : dpi ? dpi / 96.0 : 1; }
static double find_rate(void) {
    MONITORINFOEXW at = { 0 };
    at.cbSize = sizeof at;
    DEVMODEW mode = { 0 };
    mode.dmSize = sizeof mode;
    HMONITOR m = MonitorFromWindow(s.w, MONITOR_DEFAULTTONEAREST);
    if (GetMonitorInfoW(m, (MONITORINFO*)&at) && EnumDisplaySettingsW(at.szDevice, ENUM_CURRENT_SETTINGS, &mode)
        && mode.dmDisplayFrequency >= 24 && mode.dmDisplayFrequency <= 1000) return mode.dmDisplayFrequency;
    return 60;
}

static BOOL WINAPI on_console(DWORD what) {
    if (what == CTRL_C_EVENT || what == CTRL_BREAK_EVENT) {
        // A second one ends the program at once.
        if (InterlockedExchange(&ended, 1)) return FALSE;
        ring();
        return TRUE;
    }
    // The terminal closes or the person logs off: the system ends this program when this returns.
    InterlockedExchange(&ended, 1);
    ring();
    for (int i = 0; i < 45 && !closed; i++) Sleep(100);
    return FALSE;
}

// -- the picture ------------------------------------------------------------------------------

static void drop_picture(void) {
    if (s.mem) { SelectObject(s.mem, s.was_bitmap); DeleteDC(s.mem); }
    if (s.bitmap) DeleteObject(s.bitmap);
    s.mem = NULL;
    s.bitmap = NULL;
    s.bits = NULL;
    s.bits_w = s.bits_h = 0;
}
static int make_picture(uint32_t w, uint32_t h) {
    if (s.bits && s.bits_w == w && s.bits_h == h) return 1;
    drop_picture();
    BITMAPINFO info = { 0 };
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = (LONG)w;
    info.bmiHeader.biHeight = -(LONG)h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = NULL;
    s.bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    s.mem = s.bitmap ? CreateCompatibleDC(NULL) : NULL;
    if (!s.mem) { drop_picture(); return 0; }
    s.was_bitmap = SelectObject(s.mem, s.bitmap);
    s.bits = bits;
    s.bits_w = w;
    s.bits_h = h;
    return 1;
}
// The last frame, and the background where the window has grown since.
static void paint(HDC to) {
    RECT all;
    GetClientRect(s.w, &all);
    if (s.mem) {
        BitBlt(to, 0, 0, (int)s.bits_w, (int)s.bits_h, s.mem, 0, 0, SRCCOPY);
        ExcludeClipRect(to, 0, 0, (int)s.bits_w, (int)s.bits_h);
    }
    SetDCBrushColor(to, s.dark ? RGB(28, 28, 30) : RGB(245, 245, 247));
    FillRect(to, &all, GetStockObject(DC_BRUSH));
}
void nw_present(const uint8_t* px, size_t len, uint32_t w, uint32_t h) {
    if (!s.w || !w || !h || len / 4 / w < h || !make_picture(w, h)) return;
    // GDI may still be reading the frame before.
    GdiFlush();
    memcpy(s.bits, px, (size_t)w * h * 4);
    HDC to = GetDC(s.w);
    if (!to) return;
    BitBlt(to, 0, 0, (int)w, (int)h, s.mem, 0, 0, SRCCOPY);
    ReleaseDC(s.w, to);
}

// -- keys -------------------------------------------------------------------------------------

static int is_down(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }
static int is_alt_gr(void) { return is_down(VK_RMENU) && is_down(VK_LCONTROL); }
static void sync_mods(void) {
    uint32_t mods = is_down(VK_SHIFT) ? NW_SHIFT : 0;
    // AltGr comes as the left Ctrl and the right Alt, and types letters.
    if (!is_alt_gr()) mods |= (is_down(VK_MENU) ? NW_ALT : 0) | (is_down(VK_CONTROL) ? NW_META : 0);
    if (mods == s.mods) return;
    s.mods = mods;
    push(event_of(NW_MODS));
}
// The number Linux has for a key: that of the first PC keyboards up to 88, and one of its own for those that came later.
static int code_of(WPARAM vk, LPARAM l) {
    static const uint8_t late[256] = {
        [0x1c] = 96, [0x1d] = 97, [0x20] = 113, [0x2e] = 114, [0x30] = 115, [0x35] = 98, [0x37] = 99, [0x38] = 100, [0x46] = 119, [0x47] = 102,
        [0x48] = 103, [0x49] = 104, [0x4b] = 105, [0x4d] = 106, [0x4f] = 107, [0x50] = 108, [0x51] = 109, [0x52] = 110, [0x53] = 111,
        [0x5b] = 125, [0x5c] = 126, [0x5d] = 127, [0x5e] = 116,
    };
    static const uint8_t rare[256] = {
        [0x54] = 99, [0x59] = 117, [0x64] = 183, [0x65] = 184, [0x66] = 185, [0x67] = 186, [0x68] = 187, [0x69] = 188, [0x6a] = 189, [0x6b] = 190,
        [0x6c] = 191, [0x6d] = 192, [0x6e] = 193, [0x70] = 93, [0x73] = 89, [0x76] = 194, [0x79] = 92, [0x7b] = 94, [0x7d] = 124, [0x7e] = 121,
    };
    // Two keys that share a number, and the number pad while it moves the cursor.
    switch (vk) {
        case VK_NUMLOCK: return 69;
        case VK_PAUSE: return 119;
        case VK_HOME: return 102;
        case VK_UP: return 103;
        case VK_PRIOR: return 104;
        case VK_LEFT: return 105;
        case VK_RIGHT: return 106;
        case VK_END: return 107;
        case VK_DOWN: return 108;
        case VK_NEXT: return 109;
        case VK_INSERT: return 110;
        case VK_DELETE: return 111;
    }
    UINT scan = (l >> 16) & 0xff;
    int extended = (l >> 24) & 1;
    if (!scan) {
        // Pressed by a program that names only the key.
        scan = MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC_EX);
        extended = (scan >> 8) == 0xe0;
        scan &= 0xff;
    }
    if (extended) return late[scan];
    return rare[scan] ? rare[scan] : scan <= 88 ? (int)scan : 0;
}
// The control codes that Enter, Backspace, Escape and Ctrl type are no text.
static int without_controls(WCHAR* text, int n) {
    int to = 0;
    for (int i = 0; i < n; i++) if (text[i] >= 32 && text[i] != 127) text[to++] = text[i];
    return to;
}
// What a press types. Without Ctrl, which makes control codes of letters; dead keys stay with the system.
static int typed_by(WPARAM vk, LPARAM l, WCHAR* out, int room) {
    MSG m;
    int n = 0, alt_gr = is_alt_gr();
    while (PeekMessageW(&m, s.w, WM_CHAR, WM_DEADCHAR, PM_REMOVE)) if (m.message == WM_CHAR && n < room) out[n++] = (WCHAR)m.wParam;
    while (PeekMessageW(&m, s.w, WM_SYSCHAR, WM_SYSDEADCHAR, PM_REMOVE)) if (m.message == WM_SYSCHAR && n < room) out[n++] = (WCHAR)m.wParam;
    if (is_down(VK_CONTROL) && !alt_gr) {
        BYTE keys[256];
        if (!GetKeyboardState(keys)) return 0;
        keys[VK_CONTROL] = keys[VK_LCONTROL] = keys[VK_RCONTROL] = keys[VK_MENU] = keys[VK_LMENU] = keys[VK_RMENU] = 0;
        // 4: the state of dead keys stays as it is.
        n = ToUnicodeEx((UINT)vk, (l >> 16) & 0xff, keys, out, room, 4, GetKeyboardLayout(0));
        if (n < 0) n = 0;
    }
    return without_controls(out, n);
}
// Windows puts a press of the left Ctrl before that of AltGr, which nobody made.
static int is_false_ctrl(WPARAM vk, LPARAM l) {
    if (vk != VK_CONTROL || (l >> 24) & 1) return 0;
    MSG next;
    return PeekMessageW(&next, NULL, WM_KEYFIRST, WM_KEYLAST, PM_NOREMOVE)
        && (next.message == WM_KEYDOWN || next.message == WM_SYSKEYDOWN || next.message == WM_KEYUP || next.message == WM_SYSKEYUP)
        && next.wParam == VK_MENU && (next.lParam >> 24) & 1 && next.time == (DWORD)GetMessageTime();
}
// A letter without a key. One beyond the first 65,536 comes as two halves, each with a press of its own.
static void on_char(WCHAR c) {
    if (IS_HIGH_SURROGATE(c)) { s.high = c; return; }
    WCHAR pair[2] = { s.high, c };
    int both = s.high && IS_LOW_SURROGATE(c);
    s.high = 0;
    if (!both && (c < 32 || c == 127 || IS_LOW_SURROGATE(c))) return;
    push_text(event_of(NW_COMMIT), both ? pair : pair + 1, both ? 2 : 1);
}
static void on_key(WPARAM vk, LPARAM l, int pressed) {
    WCHAR text[32];
    int n = 0;
    if (is_false_ctrl(vk, l)) return;
    if (pressed) n = typed_by(vk, l, text, 32);
    sync_mods();
    if (vk == VK_PACKET) {
        // Letters without a key, from another program or the touch keyboard.
        for (int i = 0; i < n; i++) on_char(text[i]);
        return;
    }
    NwEvent e = event_of(NW_KEY);
    e.code = code_of(vk, l);
    e.flag = pressed;
    e.repeat = pressed && (l >> 30) & 1;
    push_text(e, text, n);
}
// -- input methods ----------------------------------------------------------------------------

static void on_composition(LPARAM what) {
    HIMC context = ImmGetContext(s.w);
    if (!context) return;
    for (int i = 0; i < 2; i++) {
        DWORD part = i ? GCS_COMPSTR : GCS_RESULTSTR;
        if (!(what & part)) continue;
        LONG bytes = ImmGetCompositionStringW(context, part, NULL, 0);
        WCHAR* text = bytes > 0 ? malloc((size_t)bytes) : NULL;
        if (text) bytes = ImmGetCompositionStringW(context, part, text, (DWORD)bytes);
        int units = text && bytes > 0 ? (int)(bytes / 2) : 0;
        if (i || s.composing) push_text(event_of(NW_PREEDIT), text, i ? units : 0);
        s.composing = i && units;
        if (!i && units) push_text(event_of(NW_COMMIT), text, units);
        free(text);
    }
    // Nothing left of what was being written.
    if (!what && s.composing) { push(event_of(NW_PREEDIT)); s.composing = 0; }
    ImmReleaseContext(s.w, context);
}
void nw_ime(int32_t on) {
    if (!s.w || s.ime_on == on) return;
    s.ime_on = on;
    if (!on) {
        HIMC context = ImmGetContext(s.w);
        if (context) { ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_CANCEL, 0); ImmReleaseContext(s.w, context); }
        s.composing = 0;
    }
    ImmAssociateContextEx(s.w, NULL, on ? IACE_DEFAULT : 0);
}
void nw_ime_at(double x, double y, double w, double h) {
    HIMC context = s.w ? ImmGetContext(s.w) : NULL;
    if (!context) return;
    RECT text = { (LONG)(x * s.scale), (LONG)(y * s.scale), (LONG)((x + (w > 1 ? w : 1)) * s.scale), (LONG)((y + h) * s.scale) };
    CANDIDATEFORM below = { 0, CFS_EXCLUDE, { text.left, text.bottom }, text };
    COMPOSITIONFORM here = { CFS_POINT, { text.left, text.top }, { 0, 0, 0, 0 } };
    ImmSetCandidateWindow(context, &below);
    ImmSetCompositionWindow(context, &here);
    ImmReleaseContext(s.w, context);
}

// -- files of others --------------------------------------------------------------------------

// Any program can hand over a list, of any length.
#define MOST_PATHS ((size_t)1 << 20)

// The paths in `list`, with a NUL after each. None when they take more than `most` bytes.
static char* paths_of(HDROP list, size_t most, uint32_t* count, size_t* len) {
    UINT n = DragQueryFileW(list, 0xffffffff, NULL, 0);
    char* out = NULL;
    *count = 0;
    *len = 0;
    for (UINT i = 0; i < n; i++) {
        UINT units = DragQueryFileW(list, i, NULL, 0);
        // A unit takes a byte or more.
        if (units >= most - *len) goto too_much;
        WCHAR* wide = malloc(((size_t)units + 1) * sizeof(WCHAR));
        size_t bytes = 0;
        char* path = wide && DragQueryFileW(list, i, wide, units + 1) ? utf8_of(wide, (int)units, &bytes) : NULL;
        if (path && bytes >= most - *len) { free(path); free(wide); goto too_much; }
        char* more = path ? realloc(out, *len + bytes + 1) : NULL;
        if (more) {
            out = more;
            slashes(path, bytes);
            memcpy(out + *len, path, bytes + 1);
            *len += bytes + 1;
            ++*count;
        }
        free(path);
        free(wide);
    }
    return out;
too_much:
    free(out);
    *count = 0;
    *len = 0;
    return NULL;
}

static HRESULT STDMETHODCALLTYPE drop_query(IDropTarget* me, REFIID id, void** out) {
    if (!IsEqualIID(id, &IID_IUnknown) && !IsEqualIID(id, &IID_IDropTarget)) { *out = NULL; return E_NOINTERFACE; }
    *out = me;
    return S_OK;
}
// There is one, and it stays.
static ULONG STDMETHODCALLTYPE drop_ref(IDropTarget* me) { (void)me; return 1; }
static int files_in(IDataObject* data, STGMEDIUM* out) {
    FORMATETC files = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    return SUCCEEDED(IDataObject_GetData(data, &files, out));
}
static void push_drag(int kind, const char* paths, size_t len) {
    POINT at = { s.drag_x, s.drag_y };
    ScreenToClient(s.w, &at);
    NwEvent e = event_of(kind);
    e.x = at.x / s.scale;
    e.y = at.y / s.scale;
    e.count = s.drag_count;
    nw_push(e, paths, len);
}
static HRESULT STDMETHODCALLTYPE drop_over(IDropTarget* me, DWORD keys, POINTL at, DWORD* effect) {
    (void)me, (void)keys;
    *effect = s.drag_count ? *effect & DROPEFFECT_COPY : DROPEFFECT_NONE;
    if (!s.drag_count || (s.drag_seen && at.x == s.drag_x && at.y == s.drag_y)) return S_OK;
    s.drag_x = at.x;
    s.drag_y = at.y;
    s.drag_seen = 1;
    push_drag(NW_HOVERED, NULL, 0);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE drop_enter(IDropTarget* me, IDataObject* data, DWORD keys, POINTL at, DWORD* effect) {
    STGMEDIUM files;
    s.drag_count = 0;
    s.drag_seen = 0;
    if (files_in(data, &files)) {
        s.drag_count = DragQueryFileW((HDROP)files.hGlobal, 0xffffffff, NULL, 0);
        ReleaseStgMedium(&files);
    }
    return drop_over(me, keys, at, effect);
}
static HRESULT STDMETHODCALLTYPE drop_leave(IDropTarget* me) {
    (void)me;
    if (s.drag_seen) push(event_of(NW_HOVER_LEFT));
    s.drag_seen = 0;
    s.drag_count = 0;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE drop_drop(IDropTarget* me, IDataObject* data, DWORD keys, POINTL at, DWORD* effect) {
    (void)keys;
    STGMEDIUM files;
    char* paths = NULL;
    size_t len = 0;
    uint32_t count = 0;
    if (files_in(data, &files)) {
        paths = paths_of((HDROP)files.hGlobal, MOST_PATHS, &count, &len);
        ReleaseStgMedium(&files);
    }
    *effect = count ? *effect & DROPEFFECT_COPY : DROPEFFECT_NONE;
    if (!count) return drop_leave(me);
    s.drag_x = at.x;
    s.drag_y = at.y;
    s.drag_count = count;
    push_drag(NW_DROPPED, paths, len);
    free(paths);
    s.drag_seen = 0;
    s.drag_count = 0;
    return S_OK;
}
static IDropTargetVtbl drop_calls = { drop_query, drop_ref, drop_ref, drop_enter, drop_over, drop_leave, drop_drop };
static IDropTarget drop_target = { &drop_calls };

// -- copying and pasting ----------------------------------------------------------------------

// Another program may hold the clipboard for a moment.
static int open_clipboard(void) {
    for (int i = 0; i < 20; i++) {
        if (OpenClipboard(s.w)) return 1;
        Sleep(5);
    }
    return 0;
}
static HGLOBAL global_of(const void* bytes, size_t len, size_t room) {
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, room ? room : 1);
    void* to = g ? GlobalLock(g) : NULL;
    if (!to) { if (g) GlobalFree(g); return NULL; }
    if (len) memcpy(to, bytes, len);
    GlobalUnlock(g);
    return g;
}
static int give(UINT format, HGLOBAL g) {
    if (g && SetClipboardData(format, g)) return 1;
    if (g) GlobalFree(g);
    return 0;
}

static IWICImagingFactory* pictures(void) {
    IWICImagingFactory* f = NULL;
    CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void**)&f);
    return f;
}
// The first picture in a file, as blue, green, red and alpha.
static IWICBitmapSource* picture_in(IWICImagingFactory* f, const uint8_t* file, size_t len, UINT* w, UINT* h) {
    IWICStream* in = NULL;
    IWICBitmapDecoder* decoder = NULL;
    IWICBitmapFrameDecode* frame = NULL;
    IWICBitmapSource* out = NULL;
    if (len <= MAXDWORD && SUCCEEDED(IWICImagingFactory_CreateStream(f, &in)) && SUCCEEDED(IWICStream_InitializeFromMemory(in, (BYTE*)file, (DWORD)len))
        && SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(f, (IStream*)in, NULL, WICDecodeMetadataCacheOnDemand, &decoder))
        && SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame)) && SUCCEEDED(IWICBitmapFrameDecode_GetSize(frame, w, h))
        && *w && *h && (uint64_t)*w * *h <= WHOLE_PICTURE) WICConvertBitmapSource(&GUID_WICPixelFormat32bppBGRA, (IWICBitmapSource*)frame, &out);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    if (decoder) IWICBitmapDecoder_Release(decoder);
    if (in) IWICStream_Release(in);
    return out;
}
// For programs that know no PNG: 32 bits a pixel, on white where one could see through.
static HGLOBAL dib_of(const uint8_t* png, size_t len) {
    IWICImagingFactory* f = pictures();
    UINT w = 0, h = 0;
    IWICBitmapSource* from = f ? picture_in(f, png, len, &w, &h) : NULL;
    HGLOBAL g = NULL;
    if (from) {
        size_t row = (size_t)w * 4, all = row * h;
        BITMAPINFOHEADER head = { sizeof head, (LONG)w, (LONG)h, 1, 32, BI_RGB, (DWORD)all, 0, 0, 0, 0 };
        uint8_t* px = malloc(all);
        g = px && SUCCEEDED(IWICBitmapSource_CopyPixels(from, NULL, (UINT)row, (UINT)all, px)) ? global_of(&head, sizeof head, sizeof head + all) : NULL;
        uint8_t* to = g ? GlobalLock(g) : NULL;
        if (to) {
            to += sizeof head;
            for (size_t i = 0; i < all; i += 4) {
                unsigned a = px[i + 3];
                for (int c = 0; c < 3; c++) px[i + c] = (uint8_t)((px[i + c] * a + 255 * (255 - a) + 127) / 255);
                px[i + 3] = 255;
            }
            for (UINT y = 0; y < h; y++) memcpy(to + row * (h - 1 - y), px + row * y, row);
            GlobalUnlock(g);
        }
        free(px);
        IWICBitmapSource_Release(from);
    }
    if (f) IWICImagingFactory_Release(f);
    return g;
}
// What a screenshot leaves on the clipboard, as a PNG file.
static uint8_t* png_of(const uint8_t* dib, size_t len, size_t* out_len) {
    BITMAPINFOHEADER head;
    if (len < sizeof head) return NULL;
    memcpy(&head, dib, sizeof head);
    if (head.biSize < sizeof head || head.biSize > len) return NULL;
    size_t colors = head.biClrUsed ? head.biClrUsed : head.biBitCount <= 8 ? (size_t)1 << head.biBitCount : 0;
    if (colors > 256) return NULL;
    size_t masks = head.biSize == sizeof head && head.biCompression == BI_BITFIELDS ? 12 : 0, start = head.biSize + masks + colors * 4;
    if (start > len) return NULL;
    uint8_t* file = malloc(14 + len);
    if (!file) return NULL;
    uint32_t size = (uint32_t)(14 + len), pixels = (uint32_t)(14 + start), none = 0;
    memcpy(file, "BM", 2);
    memcpy(file + 2, &size, 4);
    memcpy(file + 6, &none, 4);
    memcpy(file + 10, &pixels, 4);
    memcpy(file + 14, dib, len);
    IWICImagingFactory* f = pictures();
    UINT w = 0, h = 0;
    IWICBitmapSource* from = f ? picture_in(f, file, 14 + len, &w, &h) : NULL;
    IStream* to = NULL;
    IWICBitmapEncoder* encoder = NULL;
    IWICBitmapFrameEncode* frame = NULL;
    uint8_t* out = NULL;
    if (from && SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &to)) && SUCCEEDED(IWICImagingFactory_CreateEncoder(f, &GUID_ContainerFormatPng, NULL, &encoder))
        && SUCCEEDED(IWICBitmapEncoder_Initialize(encoder, to, WICBitmapEncoderNoCache)) && SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(encoder, &frame, NULL))
        && SUCCEEDED(IWICBitmapFrameEncode_Initialize(frame, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_WriteSource(frame, from, NULL))
        && SUCCEEDED(IWICBitmapFrameEncode_Commit(frame)) && SUCCEEDED(IWICBitmapEncoder_Commit(encoder))) {
        HGLOBAL g = NULL;
        STATSTG stat = { 0 };
        const uint8_t* bytes = SUCCEEDED(IStream_Stat(to, &stat, STATFLAG_NONAME)) && SUCCEEDED(GetHGlobalFromStream(to, &g)) ? GlobalLock(g) : NULL;
        if (bytes) {
            *out_len = (size_t)stat.cbSize.QuadPart;
            if ((out = malloc(*out_len ? *out_len : 1))) memcpy(out, bytes, *out_len);
            GlobalUnlock(g);
        }
    }
    if (frame) IWICBitmapFrameEncode_Release(frame);
    if (encoder) IWICBitmapEncoder_Release(encoder);
    if (to) IStream_Release(to);
    if (from) IWICBitmapSource_Release(from);
    if (f) IWICImagingFactory_Release(f);
    free(file);
    return out;
}

// Windows ends lines with two characters.
static HGLOBAL text_for_others(const uint8_t* bytes, size_t len) {
    int units = 0;
    if (len > INT_MAX) return NULL;
    WCHAR* wide = wide_of((const char*)bytes, (int)len, &units);
    if (!wide) return NULL;
    size_t lines = 0;
    for (int i = 0; i < units; i++) if (wide[i] == '\n' && (!i || wide[i - 1] != '\r')) lines++;
    HGLOBAL g = global_of(NULL, 0, ((size_t)units + lines + 1) * sizeof(WCHAR));
    WCHAR* to = g ? GlobalLock(g) : NULL;
    if (to) {
        for (int i = 0; i < units; i++) {
            if (wide[i] == '\n' && (!i || wide[i - 1] != '\r')) *to++ = '\r';
            *to++ = wide[i];
        }
        GlobalUnlock(g);
    }
    free(wide);
    return g;
}
int32_t nw_copy(int32_t kind, const uint8_t* bytes, size_t len, int32_t first) {
    if (!s.w || kind < 0 || kind >= NW_FILES) return 0;
    // Before the clipboard is held.
    HGLOBAL dib = kind == NW_PNG ? dib_of(bytes, len) : NULL;
    if (!open_clipboard()) { if (dib) GlobalFree(dib); return 0; }
    if (first) EmptyClipboard();
    int done = 0;
    if (kind == NW_TEXT) done = give(CF_UNICODETEXT, text_for_others(bytes, len));
    if (kind == NW_PNG) {
        done = give(s.png, global_of(bytes, len, len));
        if (dib && give(CF_DIB, dib)) done = 1;
    }
    if (kind == NW_CARDS) {
        // The system rounds sizes up, so the true one goes first.
        uint64_t size = len;
        HGLOBAL g = global_of(&size, sizeof size, sizeof size + len);
        uint8_t* to = g ? GlobalLock(g) : NULL;
        if (to) { if (len) memcpy(to + sizeof size, bytes, len); GlobalUnlock(g); }
        done = give(s.cards, g);
    }
    CloseClipboard();
    return done;
}
static char* text_from(const WCHAR* wide, size_t room, size_t* len) {
    size_t units = 0;
    while (units < room && wide[units]) units++;
    if (units > INT_MAX) return NULL;
    char* out = utf8_of(wide, (int)units, len);
    size_t to = 0;
    for (size_t i = 0; out && i < *len; i++) if (out[i] != '\r' || i + 1 >= *len || out[i + 1] != '\n') out[to++] = out[i];
    *len = to;
    return out;
}
// How many bytes wait for nw_text; all ones when there would be more than `most`.
uint64_t nw_paste(int32_t kind, uint64_t most) {
    nw_say(NULL, 0);
    if (!s.w || kind < 0 || kind >= NW_KINDS || !open_clipboard()) return 0;
    UINT format = kind == NW_TEXT ? CF_UNICODETEXT : kind == NW_CARDS ? s.cards : kind == NW_FILES ? CF_HDROP : s.png;
    if (kind == NW_PNG && !IsClipboardFormatAvailable(format)) format = IsClipboardFormatAvailable(CF_DIBV5) ? CF_DIBV5 : CF_DIB;
    HGLOBAL g = GetClipboardData(format);
    const uint8_t* from = g ? GlobalLock(g) : NULL;
    size_t size = from ? GlobalSize(g) : 0, len = 0;
    char* own = NULL;
    int too_much = 0;
    if (from && kind == NW_FILES) {
        uint32_t count;
        own = paths_of((HDROP)g, (size_t)most, &count, &len);
    } else if (from && kind == NW_TEXT) {
        too_much = size / 2 > most;
        if (!too_much) own = text_from((const WCHAR*)from, size / 2, &len);
    } else if (from && kind == NW_CARDS) {
        uint64_t said = 0;
        if (size >= sizeof said) memcpy(&said, from, sizeof said);
        if (said && said <= size - sizeof said) {
            too_much = said > most;
            if (!too_much && (own = malloc((size_t)said))) { len = (size_t)said; memcpy(own, from + sizeof said, len); }
        }
    } else if (from && format == s.png) {
        too_much = size > most;
        if (!too_much && (own = malloc(size))) { len = size; memcpy(own, from, size); }
    } else if (from && size <= (size_t)WHOLE_PICTURE * 4 + 4096) {
        // Turned into a file after the clipboard is let go.
        if ((own = malloc(size))) { len = size; memcpy(own, from, size); }
    } else if (from) {
        too_much = 1;
    }
    if (from) GlobalUnlock(g);
    CloseClipboard();
    if (own && kind == NW_PNG && format != s.png) {
        uint8_t* png = png_of((uint8_t*)own, len, &len);
        free(own);
        own = (char*)png;
        if (!own) len = 0;
    }
    if (too_much || (own && len > most)) { free(own); return UINT64_MAX; }
    nw_say(own, len);
    return nw_said_len;
}

// -- events -----------------------------------------------------------------------------------

static void call_live(void) {
    if (!s.live || s.in_live) return;
    s.in_live = 1;
    s.live(s.live_ctx);
    s.in_live = 0;
}
static void on_pointer(int kind, double x, double y) {
    s.px = x;
    s.py = y;
    NwEvent e = event_of(kind);
    e.x = x;
    e.y = y;
    push(e);
}
static void on_button(int code, int pressed, LPARAM at) {
    s.px = GET_X_LPARAM(at) / s.scale;
    s.py = GET_Y_LPARAM(at) / s.scale;
    sync_mods();
    uint32_t bit = 1u << code;
    if (pressed) {
        if (!s.buttons) SetCapture(s.w);
        s.buttons |= bit;
    } else {
        if (!(s.buttons & bit)) return;
        s.buttons &= ~bit;
    }
    NwEvent e = event_of(NW_BUTTON);
    e.code = code;
    e.flag = pressed;
    e.x = s.px;
    e.y = s.py;
    push(e);
    if (!pressed && !s.buttons) {
        ReleaseCapture();
        if (s.inside && (s.px < 0 || s.py < 0 || s.px * s.scale >= s.width || s.py * s.scale >= s.height)) { s.inside = 0; on_pointer(NW_LEFT, s.px, s.py); }
    }
}
// Something took the mouse in the middle of a drag, which has no end otherwise.
static void let_go_of_buttons(void) {
    for (int code = 0; code < 5; code++) {
        if (!(s.buttons & (1u << code))) continue;
        s.buttons &= ~(1u << code);
        NwEvent e = event_of(NW_BUTTON);
        e.code = code;
        e.x = s.px;
        e.y = s.py;
        push(e);
    }
}
static void on_wheel(WPARAM how, LPARAM at, int sideways) {
    POINT p = { GET_X_LPARAM(at), GET_Y_LPARAM(at) };
    ScreenToClient(s.w, &p);
    sync_mods();
    NwEvent e = event_of(NW_WHEEL);
    // Parts of a notch from touchpads and fine wheels. A pinch comes as the wheel with Ctrl held, which no key says.
    double notches = GET_WHEEL_DELTA_WPARAM(how) / (double)WHEEL_DELTA;
    if (sideways) e.dx = -notches; else e.dy = notches;
    e.x = p.x / s.scale;
    e.y = p.y / s.scale;
    if (!sideways && (GET_KEYSTATE_WPARAM(how) & MK_CONTROL) && !(s.mods & NW_META)) {
        e.kind = NW_PINCH;
        e.dx = notches * 0.25;
        e.dy = 0;
    }
    push(e);
}
static void on_size(WPARAM how, LPARAM size) {
    int hidden = how == SIZE_MINIMIZED;
    if (hidden != s.hidden) { s.hidden = hidden; push_flag(NW_OCCLUDED, hidden); if (!hidden) nw_redraw(); }
    uint32_t w = LOWORD(size), h = HIWORD(size);
    if (hidden || (w == s.width && h == s.height)) return;
    s.width = w;
    s.height = h;
    NwEvent e = event_of(NW_RESIZED);
    e.width = w;
    e.height = h;
    push(e);
    nw_redraw();
    if (s.modal) call_live();
}
static void frame_for(double w, double h, UINT dpi, LONG_PTR style, RECT* out) {
    RECT r = { 0, 0, (LONG)(w * s.scale + 0.5), (LONG)(h * s.scale + 0.5) };
    AdjustWindowRectExForDpi(&r, (DWORD)style, FALSE, (DWORD)GetWindowLongPtrW(s.w, GWL_EXSTYLE), dpi);
    *out = r;
}

static LRESULT CALLBACK on_message(HWND w, UINT m, WPARAM a, LPARAM b) {
    // Also before nw_open has it from CreateWindowEx, and while it is being destroyed.
    if (!s.w || w != s.w) return DefWindowProcW(w, m, a, b);
    switch (m) {
        case WM_CLOSE: push(event_of(NW_CLOSE)); return 0;
        // Once this is answered there may be no time left to save anything, so the end begins now.
        case WM_QUERYENDSESSION: push(event_of(NW_QUIT)); return TRUE;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT p;
            HDC to = BeginPaint(w, &p);
            if (to) paint(to);
            EndPaint(w, &p);
            return 0;
        }
        case WM_SIZE: on_size(a, b); return 0;
        case WM_GETMINMAXINFO: {
            RECT r;
            LONG_PTR style = GetWindowLongPtrW(w, GWL_STYLE);
            if (s.fullscreen) break;
            frame_for(s.min_w, s.min_h, GetDpiForWindow(w), style, &r);
            ((MINMAXINFO*)b)->ptMinTrackSize.x = r.right - r.left;
            ((MINMAXINFO*)b)->ptMinTrackSize.y = r.bottom - r.top;
            return 0;
        }
        case WM_DPICHANGED: {
            const RECT* r = (const RECT*)b;
            s.scale = scale_of(HIWORD(a));
            SetWindowPos(w, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            NwEvent e = event_of(NW_SCALED);
            e.width = s.width;
            e.height = s.height;
            push(e);
            s.rate = find_rate();
            nw_redraw();
            return 0;
        }
        case WM_DISPLAYCHANGE: s.rate = find_rate(); break;
        case WM_ENTERSIZEMOVE: case WM_ENTERMENULOOP:
            if (!s.modal++) SetTimer(w, LIVE_TIMER, USER_TIMER_MINIMUM, NULL);
            break;
        case WM_EXITSIZEMOVE: case WM_EXITMENULOOP:
            if (s.modal && !--s.modal) KillTimer(w, LIVE_TIMER);
            s.rate = find_rate();
            break;
        case WM_TIMER:
            if (a != LIVE_TIMER) break;
            if ((nw_frame.asked && now_ns() >= nw_frame_due(s.rate)) || woken) call_live();
            return 0;
        case WM_SETFOCUS: case WM_KILLFOCUS:
            s.focused = m == WM_SETFOCUS;
            s.high = 0;
            if (s.focused) sync_mods(); else if (s.mods) { s.mods = 0; push(event_of(NW_MODS)); }
            push_flag(NW_FOCUSED, s.focused);
            return 0;
        case WM_SETTINGCHANGE:
            if (b && !lstrcmpiW((const WCHAR*)b, L"ImmersiveColorSet")) {
                int dark = nw_system_dark();
                if (dark != s.system_dark) { s.system_dark = dark; push_flag(NW_THEME, dark); }
            }
            break;
        case WM_SETCURSOR:
            if (LOWORD(b) != HTCLIENT || !s.cursor) break;
            SetCursor(s.cursor);
            return TRUE;

        case WM_MOUSEMOVE: {
            double x = GET_X_LPARAM(b) / s.scale, y = GET_Y_LPARAM(b) / s.scale;
            sync_mods();
            if (!s.inside) {
                TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, w, 0 };
                TrackMouseEvent(&t);
                s.inside = 1;
                on_pointer(NW_ENTERED, x, y);
            } else if (x == s.px && y == s.py) {
                // The system says it again when windows change.
                return 0;
            }
            on_pointer(NW_MOVED, x, y);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (s.inside) { s.inside = 0; on_pointer(NW_LEFT, s.px, s.py); }
            return 0;
        case WM_LBUTTONDOWN: case WM_LBUTTONUP: on_button(0, m == WM_LBUTTONDOWN, b); return 0;
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: on_button(1, m == WM_RBUTTONDOWN, b); return 0;
        case WM_MBUTTONDOWN: case WM_MBUTTONUP: on_button(2, m == WM_MBUTTONDOWN, b); return 0;
        case WM_XBUTTONDOWN: case WM_XBUTTONUP: on_button(GET_XBUTTON_WPARAM(a) == XBUTTON1 ? 3 : 4, m == WM_XBUTTONDOWN, b); return TRUE;
        case WM_CAPTURECHANGED: let_go_of_buttons(); return 0;
        case WM_MOUSEWHEEL: on_wheel(a, b, 0); return 0;
        case WM_MOUSEHWHEEL: on_wheel(a, b, 1); return TRUE;

        case WM_KEYDOWN: case WM_KEYUP:
            // An input method has it.
            if (a != VK_PROCESSKEY) on_key(a, b, m == WM_KEYDOWN);
            return 0;
        case WM_SYSKEYDOWN: case WM_SYSKEYUP:
            // Closing the window and its menu stay the system's; Alt and F10 alone do not lead to a menu there is not.
            if (is_down(VK_MENU) && (a == VK_F4 || a == VK_SPACE)) break;
            if (a != VK_PROCESSKEY) on_key(a, b, m == WM_SYSKEYDOWN);
            return 0;
        case WM_CHAR: on_char((WCHAR)a); return 0;
        case WM_SYSCHAR: if (a == ' ') break; return 0;
        case WM_SYSCOMMAND: if ((a & 0xfff0) == SC_KEYMENU && b != ' ') return 0; break;
        case WM_INPUTLANGCHANGE: sync_mods(); break;

        case WM_IME_SETCONTEXT: b &= ~(LPARAM)ISC_SHOWUICOMPOSITIONWINDOW; break;
        case WM_IME_STARTCOMPOSITION: return 0;
        case WM_IME_COMPOSITION: on_composition(b); return 0;
        case WM_IME_ENDCOMPOSITION: if (s.composing) { push(event_of(NW_PREEDIT)); s.composing = 0; } return 0;
        default: break;
    }
    return DefWindowProcW(w, m, a, b);
}

static void take_wakes(void) {
    if (InterlockedExchange(&ended, 0) && !nw_has(NW_QUIT)) push(event_of(NW_QUIT));
    if (InterlockedExchange(&woken, 0) && !nw_has(NW_WOKEN)) push(event_of(NW_WOKEN));
    AcquireSRWLockExclusive(&panel.lock);
    if (panel.done) {
        NwEvent e = event_of(NW_DIALOG);
        e.token = panel.token;
        e.flag = panel.chosen;
        nw_push(e, panel.path, panel.path ? strlen(panel.path) : 0);
        free(panel.path);
        panel.path = NULL;
        panel.done = panel.up = 0;
    }
    ReleaseSRWLockExclusive(&panel.lock);
}

void nw_redraw(void) { if (s.w) nw_frame.asked = 1; }

// What the program may see while the system runs its own loop: sizes, wake-ups and frames. The rest waits for that to end.
static int take_live(NwEvent* out) {
    if (InterlockedExchange(&woken, 0)) { *out = event_of(NW_WOKEN); return 1; }
    for (NwItem **at = &nw_first, *before = NULL; *at; before = *at, at = &(*at)->next) {
        NwItem* i = *at;
        if (i->e.kind != NW_RESIZED) continue;
        *at = i->next;
        if (nw_last == i) nw_last = before;
        *out = i->e;
        free(i->text);
        free(i);
        return 1;
    }
    uint64_t now = now_ns();
    if (!nw_frame.asked || now < nw_frame_due(s.rate)) return 0;
    nw_frame.asked = 0;
    nw_frame.ahead = 0;
    nw_frame.last_ns = now;
    *out = event_of(NW_REDRAW);
    return 1;
}

int32_t nw_poll(uint64_t timeout_ns, NwEvent* out) {
    if (!s.w) return 0;
    if (s.in_live) return take_live(out);
    uint64_t start = now_ns(), end = timeout_ns > UINT64_MAX - start ? UINT64_MAX : start + timeout_ns;
    for (;;) {
        // No more than a screenful of events at a time, so that a frame gets its turn.
        MSG m;
        for (int i = 0; i < 256 && PeekMessageW(&m, NULL, 0, 0, PM_REMOVE); i++) {
            if (m.message == WM_QUIT) { push(event_of(NW_QUIT)); continue; }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        take_wakes();
        uint64_t now = now_ns();
        if (nw_take_frame(now, s.rate, out)) return 1;
        if (nw_pop(out)) return 1;
        if (now >= end) return 0;
        uint64_t until = end;
        if (nw_frame.asked && nw_frame_due(s.rate) < until) until = nw_frame_due(s.rate);
        HANDLE both[2] = { bell, s.timer };
        DWORD handles = 1, ms = INFINITE;
        if (until != UINT64_MAX) {
            // In tenths of a microsecond from now. The wait itself is only good for 15 ms.
            LARGE_INTEGER due;
            uint64_t left = until > now ? until - now : 0;
            due.QuadPart = -(LONGLONG)(left / 100 + 1);
            if (s.timer && SetWaitableTimer(s.timer, &due, 0, NULL, NULL, FALSE)) handles = 2;
            else ms = left / 1000000 >= INFINITE - 1 ? INFINITE - 1 : (DWORD)(left / 1000000) + 1;
        }
        MsgWaitForMultipleObjectsEx(handles, both, ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}
void nw_live(void (*handler)(uint64_t), uint64_t ctx) { s.live = handler; s.live_ctx = ctx; }

// -- opening and closing ----------------------------------------------------------------------

// Started from the desktop, with a console that is there for this program alone and says nothing to anybody.
int32_t nw_alone(void) {
    DWORD ids[2], mode;
    HWND console = GetConsoleWindow();
    return console && IsWindowVisible(console) && GetConsoleProcessList(ids, 2) == 1 && GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode);
}

int32_t nw_open(const char* title, double w, double h, double min_w, double min_h, uint32_t flags) {
    if (s.w) return 2;
    HINSTANCE me = GetModuleHandleW(NULL);
    if (nw_alone()) FreeConsole();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetCurrentProcessExplicitAppUserModelID(L"NapkinCanvas");
    if (!bell) bell = CreateEventW(NULL, FALSE, FALSE, NULL);
    const char* asked = getenv("NAPKIN_SCALE");
    double forced = asked ? atof(asked) : 0;
    s.forced_scale = forced >= 0.5 && forced <= 4 ? forced : 0;
    s.scale = scale_of(GetDpiForSystem());
    s.rate = 60;
    s.min_w = min_w > 0 ? min_w : 480;
    s.min_h = min_h > 0 ? min_h : 320;
    s.flags = flags;
    s.dark = s.system_dark = nw_system_dark();
    s.cards = RegisterClipboardFormatW(L"application/x-napkin-canvas-cards");
    s.png = RegisterClipboardFormatW(L"PNG");
    s.ole = SUCCEEDED(OleInitialize(NULL));

    WNDCLASSEXW class = { 0 };
    class.cbSize = sizeof class;
    class.lpfnWndProc = on_message;
    class.hInstance = me;
    // The first icon of the program, when it has one.
    class.hIcon = LoadIconW(me, MAKEINTRESOURCEW(1));
    class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    class.lpszClassName = L"NapkinCanvas";
    RegisterClassExW(&class);
    DWORD style = WS_OVERLAPPEDWINDOW, more = WS_EX_APPWINDOW;
    if (!(flags & NW_RESIZABLE)) style &= ~(DWORD)(WS_THICKFRAME | WS_MAXIMIZEBOX);
    if (flags & NW_ACCESSORY) more = WS_EX_TOOLWINDOW;
    if (!(flags & NW_ACTIVATE)) more |= WS_EX_NOACTIVATE;
    if (flags & (NW_IGNORE_MOUSE | NW_TRANSPARENT)) more |= WS_EX_LAYERED;
    if (flags & NW_IGNORE_MOUSE) more |= WS_EX_TRANSPARENT;
    WCHAR* name = wide_of(title, -1, NULL);
    HWND made = CreateWindowExW(more, L"NapkinCanvas", name ? name : L"", style, CW_USEDEFAULT, CW_USEDEFAULT, 640, 480, NULL, NULL, me, NULL);
    free(name);
    if (!made) {
        if (s.ole) OleUninitialize();
        memset(&s, 0, sizeof s);
        return 1;
    }
    s.w = made;
    if (more & WS_EX_LAYERED) SetLayeredWindowAttributes(made, 0, flags & NW_TRANSPARENT ? 0 : 255, LWA_ALPHA);

    // The screen it came up on says how large a point is.
    UINT dpi = GetDpiForWindow(made);
    s.scale = scale_of(dpi);
    MONITORINFO screen = { 0 };
    screen.cbSize = sizeof screen;
    GetMonitorInfoW(MonitorFromWindow(made, MONITOR_DEFAULTTONEAREST), &screen);
    RECT outer, room = screen.rcWork;
    frame_for(w, h, dpi, style, &outer);
    LONG wide = outer.right - outer.left, tall = outer.bottom - outer.top;
    if (wide > room.right - room.left) wide = room.right - room.left;
    if (tall > room.bottom - room.top) tall = room.bottom - room.top;
    SetWindowPos(made, flags & NW_BEHIND ? HWND_BOTTOM : NULL, room.left + (room.right - room.left - wide) / 2, room.top + (room.bottom - room.top - tall) / 2,
        wide, tall, SWP_NOACTIVATE | (flags & NW_BEHIND ? 0 : SWP_NOZORDER));
    RECT inner;
    GetClientRect(made, &inner);
    s.width = (uint32_t)inner.right;
    s.height = (uint32_t)inner.bottom;
    s.rate = find_rate();
    s.cursor = LoadCursorW(NULL, IDC_ARROW);
    s.timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!s.timer) s.timer = CreateWaitableTimerExW(NULL, NULL, 0, TIMER_ALL_ACCESS);
    ImmAssociateContextEx(made, NULL, 0);
    s.drags = s.ole && SUCCEEDED(RegisterDragDrop(made, &drop_target));
    closed = 0;
    SetConsoleCtrlHandler(on_console, TRUE);
    nw_theme(s.dark);
    ShowWindow(made, flags & NW_ACTIVATE ? SW_SHOWNORMAL : SW_SHOWNOACTIVATE);
    if (flags & NW_ACTIVATE) nw_focus();

    nw_frame.last_ns = 0;
    NwEvent e = event_of(NW_RESIZED);
    e.width = s.width;
    e.height = s.height;
    push(e);
    nw_redraw();
    return 0;
}

void nw_close(void) {
    if (!s.w) return;
    HWND w = s.w;
    if (s.drags) RevokeDragDrop(w);
    drop_picture();
    s.w = NULL;
    DestroyWindow(w);
    if (s.timer) CloseHandle(s.timer);
    if (s.ole) OleUninitialize();
    SetConsoleCtrlHandler(on_console, FALSE);
    memset(&s, 0, sizeof s);
    nw_forget();
    closed = 1;
}

// -- the look of the window -------------------------------------------------------------------

NwMetrics nw_metrics(void) { NwMetrics m = { s.width, s.height, s.scale > 0 ? s.scale : 1 }; return m; }
double nw_rate(void) { return s.rate > 0 ? s.rate : 60; }
uint64_t nw_id(void) { return (uint64_t)(uintptr_t)s.w; }

void nw_title(const char* title) {
    WCHAR* wide = s.w ? wide_of(title, -1, NULL) : NULL;
    if (wide) SetWindowTextW(s.w, wide);
    free(wide);
}
void nw_theme(int32_t dark) {
    if (!s.w) return;
    BOOL on = dark != 0;
    s.dark = on;
    DwmSetWindowAttribute(s.w, DWMWA_USE_IMMERSIVE_DARK_MODE, &on, sizeof on);
    // Windows 10 draws the bar anew only when it has to.
    SetWindowPos(s.w, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}
void nw_focus(void) {
    if (!s.w) return;
    if (IsIconic(s.w)) ShowWindow(s.w, SW_RESTORE);
    SetForegroundWindow(s.w);
}
int32_t nw_is_fullscreen(void) { return s.fullscreen; }
void nw_fullscreen(int32_t on) {
    if (!s.w || (on != 0) == s.fullscreen) return;
    if (on) {
        MONITORINFO screen = { 0 };
        screen.cbSize = sizeof screen;
        s.before.length = sizeof s.before;
        if (!GetWindowPlacement(s.w, &s.before) || !GetMonitorInfoW(MonitorFromWindow(s.w, MONITOR_DEFAULTTONEAREST), &screen)) return;
        s.style_before = GetWindowLongPtrW(s.w, GWL_STYLE);
        s.fullscreen = 1;
        RECT r = screen.rcMonitor;
        SetWindowLongPtrW(s.w, GWL_STYLE, s.style_before & ~(LONG_PTR)WS_OVERLAPPEDWINDOW);
        SetWindowPos(s.w, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED);
    } else {
        s.fullscreen = 0;
        SetWindowLongPtrW(s.w, GWL_STYLE, s.style_before);
        SetWindowPlacement(s.w, &s.before);
        SetWindowPos(s.w, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
}

void nw_cursor(int32_t icon) {
    // In the order of `CursorIcon`. Windows has no open and no closed hand.
    const LPCWSTR names[11] = {
        IDC_ARROW, IDC_HAND, IDC_HAND, IDC_SIZEALL, IDC_CROSS, IDC_IBEAM, IDC_SIZEALL, IDC_SIZENWSE, IDC_SIZENESW, IDC_SIZENS, IDC_SIZEWE,
    };
    if (!s.w || icon < 0 || icon > 10) return;
    HCURSOR c = LoadCursorW(NULL, names[icon]);
    if (c == s.cursor) return;
    s.cursor = c;
    if (s.inside) SetCursor(c);
}

uint64_t nw_local_time(uint8_t* out, size_t room) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    int n = snprintf((char*)out, room, "%04d-%02d-%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return n > 0 && (size_t)n < room ? (uint64_t)n : 0;
}

// -- choosing a folder ------------------------------------------------------------------------

typedef struct { WCHAR *title, *dir; HWND owner; } Asked;
static void forget_asked(Asked* a) { if (a) { free(a->title); free(a->dir); free(a); } }
static DWORD WINAPI ask_folder(void* given) {
    Asked* a = given;
    IFileOpenDialog* dialog = NULL;
    IShellItem* item = NULL;
    WCHAR* chosen = NULL;
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (SUCCEEDED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void**)&dialog))) {
        FILEOPENDIALOGOPTIONS how = 0;
        IFileOpenDialog_GetOptions(dialog, &how);
        IFileOpenDialog_SetOptions(dialog, how | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
        IFileOpenDialog_SetTitle(dialog, a->title);
        if (a->dir[0] && SUCCEEDED(SHCreateItemFromParsingName(a->dir, NULL, &IID_IShellItem, (void**)&item))) {
            IFileOpenDialog_SetFolder(dialog, item);
            IShellItem_Release(item);
            item = NULL;
        }
        if (SUCCEEDED(IFileOpenDialog_Show(dialog, a->owner)) && SUCCEEDED(IFileOpenDialog_GetResult(dialog, &item))) {
            IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &chosen);
            IShellItem_Release(item);
        }
        IFileOpenDialog_Release(dialog);
    }
    size_t len = 0;
    char* path = chosen ? utf8_of(chosen, lstrlenW(chosen), &len) : NULL;
    if (path) slashes(path, len);
    CoTaskMemFree(chosen);
    if (SUCCEEDED(com)) CoUninitialize();
    forget_asked(a);
    AcquireSRWLockExclusive(&panel.lock);
    panel.chosen = path && len;
    panel.path = path;
    panel.done = 1;
    ReleaseSRWLockExclusive(&panel.lock);
    ring();
    return 0;
}
// 0 when one is up already.
uint64_t nw_pick_folder(const char* title, const char* dir) {
    static uint64_t tokens;
    if (!s.w) return 0;
    AcquireSRWLockExclusive(&panel.lock);
    int up = panel.up;
    if (!up) { panel.up = 1; panel.token = ++tokens; }
    uint64_t token = panel.token;
    ReleaseSRWLockExclusive(&panel.lock);
    if (up) return 0;
    Asked* a = calloc(1, sizeof *a);
    HANDLE t = NULL;
    if (a && (a->title = wide_of(title, -1, NULL)) && (a->dir = wide_of(dir, -1, NULL))) {
        // The shell takes only its own way of writing paths.
        for (WCHAR* c = a->dir; *c; c++) if (*c == '/') *c = '\\';
        a->owner = s.w;
        t = CreateThread(NULL, 0, ask_folder, a, 0, NULL);
    }
    if (t) { CloseHandle(t); return token; }
    forget_asked(a);
    AcquireSRWLockExclusive(&panel.lock);
    panel.up = 0;
    ReleaseSRWLockExclusive(&panel.lock);
    return 0;
}
