/* See LICENSE file for copyright and license details.
 *
 * This is a port of the popular X11 window manager dwm to Microsoft Windows.
 * It was originally started by Marc Andre Tanner <mat at brain-dump dot org>
 *
 * Each child of the root window is called a client. Clients are organized 
 * in a global linked client list, the focus history is remembered through 
 * a global stack list. Each client contains a bit array to indicate the 
 * tags of a client.
 *
 * Keys and tagging rules are organized as arrays and defined in config.h.
 *
 * To understand everything else, start reading WinMain().
 */

#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT            0x0600

#if _MSC_VER
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "dwmapi.lib")
#endif

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
#include <compat-5.3.h>
#ifndef LUAJIT
#include "../extern/luabitop/bit.c"
#endif

#include <windows.h>
#include <dwmapi.h>
#include <winuser.h>

#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_VISIBLE_FRAME_BORDER_THICKNESS
#define DWMWA_VISIBLE_FRAME_BORDER_THICKNESS 37
#endif
#ifndef DWMWA_COLOR_DEFAULT
#define DWMWA_COLOR_DEFAULT 0xFFFFFFFF
#endif
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <shellapi.h>
#include <stdbool.h>
#include <time.h>

#include "mods/dwm.h"
#include "mods/eventemitter.h"
#include "mods/display.h"
#include "mods/client.h"
#include "mods/hotkey.h"

#define NAME                    L"dwm-win32"     /* Used for window name/class */

#define ISVISIBLE(x)            ((x)->tags & tagset[seltags])
#define ISFOCUSABLE(x)            (!(x)->isminimized && ISVISIBLE(x) && IsWindowVisible((x)->hwnd))
#define LENGTH(x)               (sizeof x / sizeof x[0])
#define MAX(a, b)               ((a) > (b) ? (a) : (b))
#define MIN(a, b)               ((a) < (b) ? (a) : (b))
#define MAXTAGLEN               16
#define WIDTH(x)                ((x)->w + 2 * (x)->bw)
#define HEIGHT(x)               ((x)->h + 2 * (x)->bw)
#define TAGMASK                 ((int)((1LL << LENGTH(tags)) - 1))
#define TEXTW(x)                (textnw(x, wcslen(x)))

#ifdef NDEBUG
#define debug(...) do { } while (false)
#else
#define debug(...) eprint(false, __VA_ARGS__)
#endif

#define die(...) do { DWORD last_error = GetLastError(); eprint(true, __VA_ARGS__); if (last_error) eprint(true, L"Win32 Last Error: %lu", (unsigned long)last_error); cleanup(NULL); exit(EXIT_FAILURE); } while (0)

#define MANAGED_PROP L"dwm-win32-managed"
#define STYLE_PROP   L"dwm-win32-orig-style"
#define EXSTYLE_PROP L"dwm-win32-orig-exstyle"
#define HIDDEN_PROP  L"dwm-win32-hidden"

#define EVENT_OBJECT_CLOAKED 0x8017
#define EVENT_OBJECT_UNCLOAKED 0x8018

enum { CurNormal, CurResize, CurMove, CurLast };        /* cursor */
enum { ColBorder, ColFG, ColBG, ColLast };            /* color */
enum { ClkTagBar, ClkLtSymbol, ClkStatusText, ClkWinTitle };    /* clicks */

typedef struct {
    int x, y, w, h;
    unsigned long norm[ColLast];
    unsigned long sel[ColLast];
    HDC hdc;
} DC; /* draw context */

DC dc;

typedef union {
    int i;
    unsigned int ui;
    float f;
    void *v;
} Arg;

typedef struct {
    unsigned int click;
    unsigned int button;
    unsigned int key;
    void (*func)(const Arg *arg);
    const Arg arg;
} Button;

typedef struct Client Client;
struct Client {
    HWND hwnd;
    HWND framehwnd;
    HWND parent;
    HWND root;
    int x, y, w, h;
    int bw;
    int frame_x, frame_y, frame_w, frame_h;
    COLORREF framecolor;
    bool frameshown;
    unsigned int tags;
    bool isminimized;
    bool isfloating;
    bool isfullscreen;
    bool isalive;
    bool ignore;
    bool ignoreborder;
    bool border;
    bool wasvisible;
    bool isfixed, isurgent; // XXX: useless?
    bool iscloaked; // WinStore apps
    Client *next;
    Client *snext;
};

typedef struct {
    unsigned int mod;
    unsigned int key;
    void (*func)(const Arg *);
    const Arg arg;
} Key;

typedef struct {
    const wchar_t *symbol;
    void (*arrange)(void);
} Layout;

typedef struct {
    const wchar_t *class;
    const wchar_t *title;
    const wchar_t *processname;
    unsigned int tags;
    bool isfloating;
    bool ignoreborder;
    bool ignore;
    bool force;
} Rule;

typedef enum {
    ManageSkip = 0,
    ManageFloating,
    ManageTiled
} ManageKind;

/* function declarations */
static void applyrules(Client *c);
static bool rulematch(Rule *r, HWND hwnd);
static ManageKind classifywindow(HWND hwnd);
static void arrange(void);
static void attach(Client *c);
static void attachstack(Client *c);
static void cleanup(lua_State *L);
static void clearurgent(Client *c);
static void detach(Client *c);
static void detachstack(Client *c);
static void drawbar(void);
static void drawsquare(bool filled, bool empty, bool invert, unsigned long col[ColLast]);
static void drawtext(const wchar_t *text, unsigned long col[ColLast], bool invert);
void drawborder(Client *c, COLORREF color);
void eprint(bool premortem, const wchar_t *errstr, ...);
static void fullscreen(const Arg *arg);
static void focus(Client *c);
static void focusstack(const Arg *arg);
static void movestack(const Arg *arg);
static void arrangefullscreen(void);
static void forcearrange(const Arg *arg);
static Client *getclient(HWND hwnd);
LPWSTR getclientclassname(HWND hwnd);
LPWSTR getclienttitle(HWND hwnd);
LPWSTR getclientprocessname(HWND hwnd);
HWND getroot(HWND hwnd);
static void grabkeys(HWND hwnd);
static void killclient(const Arg *arg);
static Client *manage(HWND hwnd);
static void monocle(void);
static Client *nextchild(Client *p, Client *c);
static Client *nexttiled(Client *c);
static void quit(const Arg *arg);
static void resize(Client *c, int x, int y, int w, int h);
static void restack(void);
static BOOL CALLBACK scan(HWND hwnd, LPARAM lParam);
static void setborder(Client *c, bool border);
static void setvisibility(HWND hwnd, bool visibility);
static void restorewindow(HWND hwnd);
static void recoverwindows(void);
static BOOL CALLBACK recoverproc(HWND hwnd, LPARAM lParam);
static LONG WINAPI crashexceptionfilter(EXCEPTION_POINTERS *ep);
static void setlayout(const Arg *arg);
static void setmfact(const Arg *arg);
static void setup(lua_State *L, HINSTANCE hInstance);
static void setupbar(HINSTANCE hInstance);
static void showclientinfo(const Arg *arg); 
static void showhide(Client *c);
static void spawn(const Arg *arg);
static void tag(const Arg *arg);
static int textnw(const wchar_t *text, unsigned int len);
static void tile(void);
static void togglebar(const Arg *arg);
static void toggleborder(const Arg *arg);
static void toggleexplorer(const Arg *arg);
static void togglefloating(const Arg *arg);
static void toggletag(const Arg *arg);
static void toggleview(const Arg *arg);
static void writelog(const Arg *arg);
static void unmanage(Client *c);
static void updatebar(void);
static void updategeom(void);
static void view(const Arg *arg);
static void zoom(const Arg *arg);
static bool iscloaked(HWND hwnd);
static void updateframe(Client *c);
static void syncframes(void);
static void checkgeom(void);
static LRESULT CALLBACK framehandler(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
static int gap_px(void);
static void resizeg(Client *c, int x, int y, int w, int h);

typedef BOOL (*RegisterShellHookWindowProc) (HWND);

static HWND dwmhwnd, barhwnd;
static HWINEVENTHOOK wineventhook;
static HFONT font;
static wchar_t stext[256];
static int sx, sy, sw, sh; /* X display screen geometry x, y, width, height */ 
static int bx, by, bh, blw;    /* bar geometry x, y, height and layout symbol width */
static int wx, wy, ww, wh; /* window area geometry x, y, width, height, bar excluded */
static unsigned int seltags, sellt;

static Client *clients = NULL;
static Client *sel = NULL;
static Client *stack = NULL;
static Layout *lt[] = { NULL, NULL };
static UINT shellhookid;    /* Window Message id */
static bool cleaned_up = false;
static bool quitting = false;
static bool colors_saved = false;

/* configuration, allows nested code to access above variables */
#include "config.h"

#ifndef GAPPX
#define GAPPX 4
#endif

static int
gap_px(void) {
    return (int)GAPPX;
}

static void
resizeg(Client *c, int x, int y, int w, int h) {
    int g = gap_px();
    int iw = w - 2 * g - 2 * c->bw;
    int ih = h - 2 * g - 2 * c->bw;

    if (iw < 0)
        iw = 0;
    if (ih < 0)
        ih = 0;
    resize(c, x + g, y + g, iw, ih);
}

/* compile-time check if all tags fit into an unsigned int bit array. */
struct NumTags { wchar_t limitexceeded[sizeof(unsigned int) * 8 < LENGTH(tags) ? -1 : 1]; };

/* elements of the window whose color should be set to the values in the array below */
static int colorwinelements[] = { COLOR_ACTIVEBORDER, COLOR_INACTIVEBORDER };
static COLORREF colors[2][LENGTH(colorwinelements)] = { 
    { 0, 0 }, /* used to save the values before dwm started */
    { selbordercolor, normbordercolor },
};


static bool
rulematch(Rule *r, HWND hwnd) {
    if (r->title) {
        const wchar_t *title = getclienttitle(hwnd);
        if (!title || !wcsstr(title, r->title))
            return false;
    }
    if (r->class) {
        const wchar_t *classname = getclientclassname(hwnd);
        if (!classname || !wcsstr(classname, r->class))
            return false;
    }
    if (r->processname) {
        const wchar_t *processname = getclientprocessname(hwnd);
        if (!processname || !wcsstr(processname, r->processname))
            return false;
    }
    return true;
}

void
applyrules(Client *c) {
    unsigned int i;
    Rule *r;

    /* rule matching */
    for (i = 0; i < LENGTH(rules); i++) {
        r = &rules[i];
        if (r->ignore || !rulematch(r, c->hwnd))
            continue;
        c->isfloating = r->isfloating;
        c->ignoreborder = r->ignoreborder;
        c->tags |= r->tags & TAGMASK ? r->tags & TAGMASK : tagset[seltags];
    }
    if (!c->tags)
        c->tags = tagset[seltags];
}

static void
arrangefullscreen(void) {
    Client *c;

    for (c = clients; c; c = c->next) {
        RECT wr, er;
        int ml = 0, mt = 0, mr = 0, mb = 0;

        if (!c->isfullscreen || !ISVISIBLE(c) || !IsWindow(c->hwnd) ||
            !IsWindowVisible(c->hwnd))
            continue;
        if (GetWindowRect(c->hwnd, &wr)) {
            if (DwmGetWindowAttribute(c->hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &er, sizeof er) != S_OK)
                er = wr;
            ml = er.left - wr.left;
            mt = er.top - wr.top;
            mr = wr.right - er.right;
            mb = wr.bottom - er.bottom;
        }
        SetWindowPos(c->hwnd, HWND_TOP,
            wx - ml, wy - mt,
            ww + ml + mr, wh + mt + mb,
            SWP_NOACTIVATE);
        if (c->framehwnd && c->frameshown) {
            ShowWindow(c->framehwnd, SW_HIDE);
            c->frameshown = false;
        }
    }
}

void
arrange(void) {
    if (quitting)
        return;
    showhide(stack);
    focus(NULL);
    if (lt[sellt] && lt[sellt]->arrange)
        lt[sellt]->arrange();
    arrangefullscreen();
    restack();
}

void
fullscreen(const Arg *arg) {
    if (!sel)
        return;
    sel->isfullscreen = !sel->isfullscreen;
    if (!sel->isfullscreen && sel->isfloating)
        resize(sel, sel->x, sel->y, sel->w, sel->h);
    arrange();
    focus(sel);
}

void
attach(Client *c) {
    c->next = clients;
    clients = c;
}

void
attachstack(Client *c) {
    c->snext = stack;
    stack = c;
}

void
buttonpress(unsigned int button, POINTS *point) {
    unsigned int i, x, click;
    Arg arg = {0};

    if (!barhwnd)
        return;
    /* XXX: hack */
    dc.hdc = GetWindowDC(barhwnd);
    if (!dc.hdc)
        return;

    i = x = 0;

    do { x += TEXTW(tags[i]); } while (point->x >= x && ++i < LENGTH(tags));
    if (i < LENGTH(tags)) {
        click = ClkTagBar;
        arg.ui = 1 << i;
    }
    else if (point->x < x + blw)
        click = ClkLtSymbol;
    else if (point->x > wx + ww - TEXTW(stext))
        click = ClkStatusText;
    else
        click = ClkWinTitle;

    if (GetKeyState(VK_SHIFT) < 0) {
        ReleaseDC(barhwnd, dc.hdc);
        dc.hdc = NULL;
        return;
    }

    for (i = 0; i < LENGTH(buttons); i++) {
        if (click == buttons[i].click && buttons[i].func && buttons[i].button == button
            && (!buttons[i].key || GetKeyState(buttons[i].key) < 0)) {
            buttons[i].func(click == ClkTagBar && buttons[i].arg.i == 0 ? &arg : &buttons[i].arg);
            break;
        }
    }

    ReleaseDC(barhwnd, dc.hdc);
    dc.hdc = NULL;
}

void
cleanup(lua_State *L) {
    int i;
    HWND hwnd;

    if (cleaned_up)
        return;
    cleaned_up = true;
    quitting = true;

    if (barhwnd) {
        KillTimer(barhwnd, 1);
        KillTimer(barhwnd, 2);
        KillTimer(barhwnd, 3);
    }

    if (dwmhwnd) {
        for (i = 0; i < (int)LENGTH(keys); i++)
            UnregisterHotKey(dwmhwnd, i);
        if (IsWindow(dwmhwnd))
            DeregisterShellHookWindow(dwmhwnd);
    }

    if (wineventhook != NULL) {
        UnhookWinEvent(wineventhook);
        wineventhook = NULL;
    }

    while (stack)
        unmanage(stack);

    if (colors_saved) {
        SetSysColors(LENGTH(colorwinelements), colorwinelements, colors[0]);
        colors_saved = false;
    }

    if (dwmhwnd) {
        if (IsWindow(dwmhwnd))
            DestroyWindow(dwmhwnd);
        dwmhwnd = NULL;
    }

    if (barhwnd) {
        if (IsWindow(barhwnd))
            DestroyWindow(barhwnd);
        barhwnd = NULL;
    }

    hwnd = FindWindowW(L"Shell_TrayWnd", NULL);
    if (hwnd)
        setvisibility(hwnd, showexploreronstart ? TRUE : FALSE);

    if (font) {
        DeleteObject(font);
        font = NULL;
    }

    if (L) {
        lua_close(L);
        L = NULL;
    }
}

void
clearurgent(Client *c) {
    c->isurgent = false;
}

void
detach(Client *c) {
    Client **tc;

    for (tc = &clients; *tc && *tc != c; tc = &(*tc)->next);
    *tc = c->next;
}

void
detachstack(Client *c) {
    Client **tc;

    for (tc = &stack; *tc && *tc != c; tc = &(*tc)->snext);
    *tc = c->snext;
}

void
drawbar(void) {
    if (!barhwnd)
        return;
    dc.hdc = GetWindowDC(barhwnd);
    if (!dc.hdc)
        return;

    dc.h = bh;

    int x;
    unsigned int i, occ = 0, urg = 0;
    unsigned long *col;
    Client *c;
    time_t timer;
    struct tm date;
    wchar_t timestr[256];
    wchar_t localtimestr[256];
    wchar_t utctimestr[256];

    for (c = clients; c; c = c->next) {
        occ |= c->tags;
        if (c->isurgent)
            urg |= c->tags;
    }

    dc.x = 0;
    for (i = 0; i < LENGTH(tags); i++) {
        dc.w = TEXTW(tags[i]);
        col = tagset[seltags] & 1 << i ? dc.sel : dc.norm;
        drawtext(tags[i], col, urg & 1 << i);
        drawsquare(sel && sel->tags & 1 << i, occ & 1 << i, urg & 1 << i, col);
        dc.x += dc.w;
    }
    if (blw > 0) {
        dc.w = blw;
        drawtext(lt[sellt]->symbol, dc.norm, false);
        x = dc.x + dc.w;
    }
    else
        x = dc.x;
    dc.w = TEXTW(stext);
    dc.x = ww - dc.w;
    if (dc.x < x) {
        dc.x = x;
        dc.w = ww - x;
    }
    drawtext(stext, dc.norm, false);

    if (showclock) {
        /* Draw Date Time */
        timer = time(NULL);
        localtime_s(&date, &timer);
        wcsftime(localtimestr, LENGTH(localtimestr) - 1, clockfmt, &date);

        if (showutcclock) {
            timer = time(NULL);
            gmtime_s(&date, &timer);
            wcsftime(utctimestr, LENGTH(utctimestr) - 1, clockfmt, &date);

            swprintf(timestr, LENGTH(timestr), L"%ls | UTC: %ls", localtimestr, utctimestr);
        } else {
            swprintf(timestr, LENGTH(timestr), L"%ls", localtimestr);
        }

        dc.w = TEXTW(timestr);
        dc.x = ww - dc.w;
        drawtext(timestr, dc.norm, false);
    }

    if ((dc.w = dc.x - x) > bh) {
        dc.x = x;
        if (sel) {
            drawtext(getclienttitle(sel->hwnd), dc.sel, false);
            drawsquare(sel->isfixed, sel->isfloating, false, dc.sel);
        }
        else
            drawtext(L"", dc.norm, false);
    }

    ReleaseDC(barhwnd, dc.hdc);
    dc.hdc = NULL;
}

void
drawsquare(bool filled, bool empty, bool invert, unsigned long col[ColLast]) {
    static int size = 5;
    RECT r = { .left = dc.x + 1, .top = dc.y + 1, .right = dc.x + size, .bottom = dc.y + size };

    if (!dc.hdc)
        return;
    HBRUSH brush = CreateSolidBrush(col[invert ? ColBG : ColFG]);
    if (!brush)
        return;
    HGDIOBJ oldbrush = SelectObject(dc.hdc, brush);

    if (filled || empty)
        FillRect(dc.hdc, &r, brush);

    if (oldbrush && oldbrush != HGDI_ERROR)
        SelectObject(dc.hdc, oldbrush);
    DeleteObject(brush);
}

void
drawtext(const wchar_t *text, unsigned long col[ColLast], bool invert) {
    RECT r = { .left = dc.x, .top = dc.y, .right = dc.x + dc.w, .bottom = dc.y + dc.h };

    if (!dc.hdc)
        return;
    if (!text)
        text = L"";

    HPEN pen = CreatePen(PS_SOLID, borderpx, selbordercolor);
    HBRUSH brush = CreateSolidBrush(col[invert ? ColFG : ColBG]);
    HGDIOBJ oldpen = pen ? SelectObject(dc.hdc, pen) : NULL;
    HGDIOBJ oldbrush = brush ? SelectObject(dc.hdc, brush) : NULL;
    if (brush)
        FillRect(dc.hdc, &r, brush);

    if (oldbrush && oldbrush != HGDI_ERROR)
        SelectObject(dc.hdc, oldbrush);
    if (oldpen && oldpen != HGDI_ERROR)
        SelectObject(dc.hdc, oldpen);
    if (brush)
        DeleteObject(brush);
    if (pen)
        DeleteObject(pen);

    SetBkMode(dc.hdc, TRANSPARENT);
    SetTextColor(dc.hdc, col[invert ? ColBG : ColFG]);

    if (!font) {
        font = CreateFontW(fontsize, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, fontname);
        if (!font)
            font = (HFONT)GetStockObject(SYSTEM_FONT);
    }
    HGDIOBJ oldfont = SelectObject(dc.hdc, font);

    DrawTextW(dc.hdc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    if (oldfont && oldfont != HGDI_ERROR)
        SelectObject(dc.hdc, oldfont);
}

void
eprint(bool premortem, const wchar_t *errstr, ...) {
    va_list ap, ap2;
    int num_of_chars;
    wchar_t* buffer = NULL;
    size_t buffer_num_of_chars;
    wchar_t program_name[] = L"dwm-win32: ";

    if (!errstr)
        return;

    va_start(ap, errstr);
    va_copy(ap2, ap);
    num_of_chars = _vscwprintf(errstr, ap2);
    va_end(ap2);
    if (num_of_chars < 0) {
        OutputDebugStringW(L"_vscwprintf failed in eprint");
        goto cleanup;
    }

    buffer_num_of_chars = wcslen(program_name) + (size_t)num_of_chars + 1;
    buffer = (wchar_t*)calloc(buffer_num_of_chars, sizeof(wchar_t));
    if (buffer == NULL) {
        OutputDebugStringW(L"calloc failed in eprint");
        goto cleanup;
    }

    if (wcscpy_s(buffer, buffer_num_of_chars, program_name) != 0) {
        OutputDebugStringW(L"wcscpy_s failed in eprint");
        goto cleanup;
    }

    if (vswprintf(buffer + wcslen(program_name), (size_t)num_of_chars + 1, errstr, ap) < 0) {
        OutputDebugStringW(L"vswprintf failed in eprint");
        buffer[0] = L'\0';
        goto cleanup;
    }

    OutputDebugStringW(buffer);

    if (premortem)
        MessageBoxW(NULL, buffer, L"dwm-win32 has encountered an error", MB_ICONERROR | MB_SETFOREGROUND | MB_OK);

cleanup:
    if (buffer != NULL)
        free(buffer);

    va_end(ap);
}

void
setselected(Client *c) {
    if (!c || !ISVISIBLE(c))
        for (c = stack; c && !ISVISIBLE(c); c = c->snext);
    if (sel && sel != c)
        drawborder(sel, normbordercolor);
    if (c) {
        if (c->isurgent)
            clearurgent(c);
        detachstack(c);
        attachstack(c);
        drawborder(c, selbordercolor);
    }
    sel = c;
    syncframes();
    drawbar();
}

void
focus(Client *c) {
    setselected(c);
    if (sel)
        SetForegroundWindow(sel->hwnd);
}

void
focusstack(const Arg *arg) {
    Client *c = NULL, *i;

    if (!sel)
        return;
    if (arg->i > 0) {
        for (c = sel->next; c && !ISFOCUSABLE(c); c = c->next);
        if (!c)
            for (c = clients; c && !ISFOCUSABLE(c); c = c->next);
    }
    else {
        for (i = clients; i != sel; i = i->next)
            if (ISFOCUSABLE(i))
                c = i;
        if (!c)
            for (; i; i = i->next)
                if (ISFOCUSABLE(i))
                    c = i;
    }
    if (c) {
        focus(c);
        restack();
    }
}

Client *
managechildwindows(Client *p) {
    Client *c, *t;

    if (!p)
        return NULL;
    EnumChildWindows(p->hwnd, scan, 0);
    /* remove all child windows which were not part
     * of the enumeration above.
     */
    for (c = clients; c; ) {
        if (c->parent == p->hwnd) {
            /* XXX: ismanageable isn't that reliable or some
             *      windows change over time which means they
             *      were once reported as manageable but not
             *      this time so we also check if they are
             *      currently visible and if that's the case
             *      we keep them in our client list.
             */
            if (!c->isalive && !IsWindowVisible(c->hwnd)) {
                t = c->next;
                unmanage(c);
                c = t;
                continue;
            }

            /* reset flag for next check */
            c->isalive = false;
        }
        c = c->next;
    }

    return nextchild(p, clients);
}

Client *
getclient(HWND hwnd) {
    Client *c;

    for (c = clients; c; c = c->next)
        if (c->hwnd == hwnd)
            return c;
    return NULL;
}

LPWSTR
getclientclassname(HWND hwnd) {
    static wchar_t buf[500];
    buf[0] = L'\0';
    if (!hwnd)
        return buf;
    GetClassNameW(hwnd, buf, (int)LENGTH(buf));
    return buf;
}

LPWSTR
getclienttitle(HWND hwnd) {
    static wchar_t buf[500];
    buf[0] = L'\0';
    if (!hwnd)
        return buf;
    GetWindowTextW(hwnd, buf, (int)LENGTH(buf));
    return buf;
}

LPWSTR
getclientprocessname(HWND hwnd) {
    DWORD processid = 0;
    DWORD buf_size = MAX_PATH;
    static wchar_t buf[MAX_PATH];
    buf[0] = L'\0';
    if (!hwnd)
        return NULL;
    GetWindowThreadProcessId(hwnd, &processid);
    if (!processid)
        return NULL;
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processid);
    if (hProc) {
        if (QueryFullProcessImageNameW(hProc, 0, buf, &buf_size)) {
            CloseHandle(hProc);
            return buf;
        } else {
            CloseHandle(hProc);
        }
    }
    return NULL;
}


HWND
getroot(HWND hwnd) {
    HWND parent, deskwnd = GetDesktopWindow();

    while ((parent = GetWindow(hwnd, GW_OWNER)) != NULL && deskwnd != parent)
        hwnd = parent;

    return hwnd;
}

void
grabkeys(HWND hwnd) {
    int i;
    for (i = 0; i < LENGTH(keys); i++) {
        RegisterHotKey(hwnd, i, keys[i].mod, keys[i].key);
    }
}

bool
iscloaked(HWND hwnd) {
    int cloaked_val;
    HRESULT h_res = DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked_val, sizeof(cloaked_val));

    if (h_res != S_OK)
        cloaked_val = 0;

    return cloaked_val ? true : false;
}

static ManageKind
classifywindow(HWND hwnd) {
    unsigned int i;
    Rule *r;
    HWND parent;
    DWORD pid = 0;
    LONG style, exstyle;
    bool matched = false;
    bool force = false;
    ManageKind rulekind = ManageFloating;
    const wchar_t *classname;
    const wchar_t *title;
    RECT rc;
    Client *c;

    if (hwnd == 0 || !IsWindow(hwnd))
        return ManageSkip;
    c = getclient(hwnd);
    if (c)
        return c->isfloating ? ManageFloating : ManageTiled;

    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId())
        return ManageSkip;

    for (i = 0; i < LENGTH(rules); i++) {
        r = &rules[i];
        if (!rulematch(r, hwnd))
            continue;
        if (r->ignore)
            return ManageSkip;
        matched = true;
        if (r->force)
            force = true;
        rulekind = r->isfloating ? ManageFloating : ManageTiled;
    }
    if (matched && force)
        return rulekind;

    if (!IsWindowVisible(hwnd))
        return ManageSkip;

    style = GetWindowLong(hwnd, GWL_STYLE);
    exstyle = GetWindowLong(hwnd, GWL_EXSTYLE);
    parent = GetParent(hwnd);

    if (style & WS_CHILD)
        return ManageSkip;
    if (style & WS_DISABLED)
        return ManageSkip;
    if (exstyle & WS_EX_NOACTIVATE)
        return ManageSkip;
    if (exstyle & WS_EX_TOOLWINDOW)
        return ManageSkip;
    if (GetWindowTextLength(hwnd) == 0)
        return ManageSkip;
    if (iscloaked(hwnd))
        return ManageSkip;
    if (!GetWindowRect(hwnd, &rc) || rc.right <= rc.left || rc.bottom <= rc.top)
        return ManageSkip;

    classname = getclientclassname(hwnd);
    title = getclienttitle(hwnd);

    if (wcsstr(classname, L"Windows.UI.Core.CoreWindow") && (
        wcsstr(title, L"Windows Shell Experience Host") ||
        wcsstr(title, L"Microsoft Text Input Application") ||
        wcsstr(title, L"Action center") ||
        wcsstr(title, L"New Notification") ||
        wcsstr(title, L"Date and Time Information") ||
        wcsstr(title, L"Volume Control") ||
        wcsstr(title, L"Network Connections") ||
        wcsstr(title, L"Cortana") ||
        wcsstr(title, L"Start") ||
        wcsstr(title, L"Windows Default Lock Screen") ||
        wcsstr(title, L"Search"))) {
        return ManageSkip;
    }

    if (wcsstr(classname, L"ForegroundStaging") ||
        wcsstr(classname, L"ApplicationManager_DesktopShellWindow") ||
        wcsstr(classname, L"Static") ||
        wcsstr(classname, L"Scrollbar") ||
        wcsstr(classname, L"Progman")) {
        return ManageSkip;
    }

    if (matched)
        return rulekind;

    if (wcscmp(classname, L"#32770") == 0 || (style & WS_POPUP))
        return ManageFloating;
    if (parent != 0 && !(exstyle & WS_EX_APPWINDOW))
        return ManageFloating;
    if (!(style & WS_THICKFRAME) ||
        !(style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)))
        return ManageFloating;

    return ManageTiled;
}

bool
ismanageable(HWND hwnd) {
    return classifywindow(hwnd) != ManageSkip;
}

void
killclient(const Arg *arg) {
    if (!sel)
        return;
    PostMessage(sel->hwnd, WM_CLOSE, 0, 0);
}

Client*
manage(HWND hwnd) {    
    Client *c = getclient(hwnd);
    ManageKind kind;

    if (c)
        return c;

    kind = classifywindow(hwnd);
    if (kind == ManageSkip)
        return NULL;

    debug(L" manage %s\n", getclienttitle(hwnd));

    WINDOWINFO wi = {
        .cbSize = sizeof(WINDOWINFO),
    };

    if (!GetWindowInfo(hwnd, &wi))
        return NULL;

    if (!(c = calloc(1, sizeof(Client))))
        die(L"fatal: could not calloc() %u bytes for new client\n", sizeof(Client));

    c->hwnd = hwnd;
    c->parent = GetParent(hwnd);
    c->root = getroot(hwnd);
    c->isalive = true;
    c->iscloaked = iscloaked(hwnd);
    c->isminimized = IsIconic(hwnd);

    if (IsWindowVisible(hwnd) && !c->isminimized) {
        WINDOWPLACEMENT wp;
        wp.length = sizeof(wp);
        if (GetWindowPlacement(hwnd, &wp)) {
            wp.showCmd = SW_RESTORE;
            SetWindowPlacement(hwnd, &wp);
        }
    }

    c->isfloating = (kind == ManageFloating);

    c->ignoreborder = iscloaked(hwnd);

    {
        LONG orig_style = GetWindowLongW(hwnd, GWL_STYLE);
        LONG orig_exstyle = GetWindowLongW(hwnd, GWL_EXSTYLE);
        SetPropW(hwnd, MANAGED_PROP, (HANDLE)1);
        SetPropW(hwnd, STYLE_PROP, (HANDLE)(INT_PTR)orig_style);
        SetPropW(hwnd, EXSTYLE_PROP, (HANDLE)(INT_PTR)orig_exstyle);
        RemovePropW(hwnd, HIDDEN_PROP);
    }
    drawborder(c, normbordercolor);

    c->bw = (int)(borderpx / 2);
    c->framecolor = (COLORREF)-1;
    c->framehwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        L"dwm-frame", NULL,
        WS_POPUP,
        0, 0, 0, 0,
        NULL, NULL, GetModuleHandleW(NULL), NULL);

    debug(L" window style: %d\n", wi.dwStyle);
    debug(L"     minimize: %d\n", wi.dwStyle & WS_MINIMIZEBOX);
    debug(L"     maximize: %d\n", wi.dwStyle & WS_MAXIMIZEBOX);
    debug(L"        popup: %d\n", wi.dwStyle & WS_POPUP);
    debug(L"   isfloating: %d\n", c->isfloating);

    applyrules(c);

    if (!c->isfloating)
        setborder(c, false);
        

    if (c->isfloating && IsWindowVisible(hwnd) && !c->isminimized) {
        RECT er;
        if (DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &er, sizeof er) != S_OK)
            er = wi.rcWindow;
        debug(L" new floating window: x: %d y: %d w: %d h: %d\n", er.left, er.top, er.right - er.left, er.bottom - er.top);
        resize(c, er.left - c->bw, er.top - c->bw, er.right - er.left, er.bottom - er.top);
    }

    attach(c);
    attachstack(c);
    updateframe(c);
    return c;
}

void
monocle(void) {
    Client *c;

    for (c = nexttiled(clients); c; c = nexttiled(c->next)) {
        resizeg(c, wx, wy, ww, wh);
    }
}

Client *
nextchild(Client *p, Client *c) {
    for (; c && c->parent != p->hwnd; c = c->next);
    return c;
}

Client *
nexttiled(Client *c) {
    for (; c && (c->isfloating || c->isminimized || c->isfullscreen || !ISVISIBLE(c)); c = c->next);
    return c;
}

void
quit(const Arg *arg) {
    PostMessage(dwmhwnd, WM_CLOSE, 0, 0);
}

void
resize(Client *c, int x, int y, int w, int h) {
    int ml, mt, mr, mb;
    RECT wr, er;

    if (w <= 0 && h <= 0) {
        setvisibility(c->hwnd, false);
        updateframe(c);
        return;
    }
    if (x > sx + sw)
        x = sw - WIDTH(c);
    if (y > sy + sh)
        y = sh - HEIGHT(c);
    if (x + w + 2 * c->bw < sx)
        x = sx;
    if (y + h + 2 * c->bw < sy)
        y = sy;
    if (h < bh)
        h = bh;
    if (w < bh)
        w = bh;
    if (c->x != x || c->y != y || c->w != w || c->h != h) {
        ml = mt = mr = mb = 0;
        if (GetWindowRect(c->hwnd, &wr)) {
            if (DwmGetWindowAttribute(c->hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &er, sizeof er) != S_OK)
                er = wr;
            ml = er.left - wr.left;
            mt = er.top - wr.top;
            mr = wr.right - er.right;
            mb = wr.bottom - er.bottom;
        }
        c->x = x;
        c->y = y;
        c->w = w;
        c->h = h;
        debug(L" resize %d: %s: x: %d y: %d w: %d h: %d\n", c->hwnd, getclienttitle(c->hwnd), x, y, w, h);
        SetWindowPos(c->hwnd, HWND_TOP,
            c->x + c->bw - ml,
            c->y + c->bw - mt,
            c->w + ml + mr,
            c->h + mt + mb,
            SWP_NOACTIVATE);
    }
    updateframe(c);
}

void
restack(void) {

}

LRESULT CALLBACK barhandler(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
        case WM_CREATE:
            updatebar();
            break;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            drawbar();
            EndPaint(hwnd, &ps);
            break;
        }
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
            buttonpress(msg, &MAKEPOINTS(lParam));
            break;
        case WM_TIMER:
            if (wParam == 1)
                drawbar();
            else if (wParam == 2)
                syncframes();
            else if (wParam == 3)
                checkgeom();
            break;
        default:
            return DefWindowProc(hwnd, msg, wParam, lParam); 
    }

    return 0;
}


static LRESULT CALLBACK
framehandler(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            RECT r;
            HBRUSH brush;
            HDC hdc = BeginPaint(hwnd, &ps);
            GetClientRect(hwnd, &r);
            brush = CreateSolidBrush((COLORREF)(INT_PTR)GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (brush) {
                FillRect(hdc, &r, brush);
                DeleteObject(brush);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}


int i = 0;

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
        case WM_CREATE:
            break;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            break;
        case WM_HOTKEY:
            if (wParam > 0 && wParam < LENGTH(keys)) {
                keys[wParam].func(&(keys[wParam ].arg));
            }
            break;
        case WM_DISPLAYCHANGE:
            updategeom();
            updatebar();
            arrange();
            break;
        case WM_SETTINGCHANGE:
            checkgeom();
            break;
        default:
            if (msg == shellhookid) { /* Handle the shell hook message */
                Client *c = getclient((HWND)lParam);
                switch (wParam & 0x7fff) {
                    /* The first two events are also trigger if windows
                     * are being hidden or shown because of a tag
                     * switch, therefore we ignore them in this case.
                     */
                    case HSHELL_WINDOWCREATED:
                        debug(L"window created: %s\n", getclienttitle((HWND)lParam));
                        if (!c && ismanageable((HWND)lParam)) {
                            c = manage((HWND)lParam);
                            if (c)
                                managechildwindows(c);
                            arrange();
                        }
                        break;
                    case HSHELL_WINDOWDESTROYED:
                        if (c) {
                            debug(L" window %s: %s\n", c->ignore ? L"hidden" : L"destroyed", getclienttitle(c->hwnd));
                            if (!c->ignore)
                                unmanage(c);
                            else
                                c->ignore = false;
                        } else {
                            debug(L" unmanaged window destroyed\n");
                        }
                        break;
                    case HSHELL_WINDOWACTIVATED:
                        debug(L" window activated: %s || %d\n", c ? getclienttitle(c->hwnd) : L"unknown", (HWND)lParam);
                        if (c) {
                            Client *t = sel;
                            HWND t_hwnd = t ? t->hwnd : NULL;
                            managechildwindows(c);
                            c = getclient((HWND)lParam);
                            if (!c)
                                break;
                            setselected(c);
                            /* check if the previously selected 
                             * window got minimized
                             */
                            if (t && getclient(t_hwnd) == t && (t->isminimized = IsIconic(t->hwnd))) {
                                debug(L" active window got minimized: %s\n", getclienttitle(t->hwnd));
                                arrange();
                            }
                            /* the newly focused window was minimized */
                            if (sel && sel->isminimized) {
                                debug(L" newly active window was minimized: %s\n", getclienttitle(sel->hwnd));
                                sel->isminimized = false;                                
                                zoom(NULL);
                            }
                        } else  {
                            /* Some window don't seem to generate 
                             * HSHELL_WINDOWCREATED messages therefore 
                              * we check here whether we should manage
                              * the window or not.
                              */
                            if (ismanageable((HWND)lParam)) {
                                c = manage((HWND)lParam);
                                if (c)
                                    managechildwindows(c);
                                setselected(c);
                                arrange();
                            }
                        }
                        break;
                }
            } else
                return DefWindowProc(hwnd, msg, wParam, lParam); 
    }

    return 0;
}

void CALLBACK
wineventproc(HWINEVENTHOOK heventhook, DWORD event, HWND hwnd, LONG object, LONG child, DWORD eventthread, DWORD eventtime_ms) {
    if (object != OBJID_WINDOW || child != CHILDID_SELF || hwnd == NULL)
        return;

    Client *c = getclient(hwnd);

    switch (event)
    {
    case EVENT_OBJECT_UNCLOAKED:
        if (!c && ismanageable(hwnd)) {
            c = manage(hwnd);
            if (c)
                managechildwindows(c);
            setselected(c);
            arrange();
        }

        break;

    case EVENT_OBJECT_CLOAKED:
        if (c)
            unmanage(c);

        break;
    }
}

BOOL CALLBACK 
scan(HWND hwnd, LPARAM lParam) {
    Client *c = getclient(hwnd);
    if (c)
        c->isalive = true;
    else if (ismanageable(hwnd))
        manage(hwnd);

    return TRUE;
}

static void
setwindowbordercolor(HWND hwnd, COLORREF color) {
    if (!hwnd || !IsWindow(hwnd))
        return;
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &color, sizeof(color));
}

void
drawborder(Client *c, COLORREF color) {
    if (!c || !c->hwnd)
        return;
    setwindowbordercolor(c->hwnd, color);
}

void
setborder(Client *c, bool border) {
    if (!c || !c->hwnd || !IsWindow(c->hwnd))
        return;
    if (!c->ignoreborder) {
        if (border) {
            SetWindowLong(c->hwnd, GWL_STYLE, (GetWindowLong(c->hwnd, GWL_STYLE) | (WS_CAPTION | WS_SIZEBOX)));
        } else {
            /* XXX: ideally i would like to use the standard window border facilities and just modify the 
             *      color with SetSysColor but this only seems to work if we leave WS_SIZEBOX enabled which
             *      is not optimal.
             */
            SetWindowLong(c->hwnd, GWL_STYLE, (GetWindowLong(c->hwnd, GWL_STYLE) & ~(WS_CAPTION | WS_SIZEBOX)) | WS_BORDER | WS_THICKFRAME);
            SetWindowLong(c->hwnd, GWL_EXSTYLE, (GetWindowLong(c->hwnd, GWL_EXSTYLE) & ~(WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE)));
        }
        SetWindowPos(c->hwnd, 0, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER );
        c->border = border;
    }
}

void
setvisibility(HWND hwnd, bool visibility) {
    if (!hwnd || !IsWindow(hwnd))
        return;
    SetWindowPos(hwnd, 0, 0, 0, 0, 0, (visibility ? SWP_SHOWWINDOW : SWP_HIDEWINDOW) | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
}

static void
updateframe(Client *c) {
    RECT rc, er;
    int fx, fy, fw, fh, innerw, innerh;
    COLORREF color;
    bool geometry_changed;

    if (!c || !c->framehwnd || !IsWindow(c->framehwnd))
        return;

    if (!c->hwnd || !IsWindow(c->hwnd) || !ISVISIBLE(c) || c->isfullscreen ||
        !IsWindowVisible(c->hwnd) || IsIconic(c->hwnd)) {
        if (c->frameshown) {
            ShowWindow(c->framehwnd, SW_HIDE);
            c->frameshown = false;
        }
        return;
    }

    if (DwmGetWindowAttribute(c->hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &er, sizeof er) != S_OK) {
        if (!GetWindowRect(c->hwnd, &er))
            return;
    }
    rc = er;
    innerw = rc.right - rc.left;
    innerh = rc.bottom - rc.top;
    if (innerw <= 0 || innerh <= 0) {
        if (c->frameshown) {
            ShowWindow(c->framehwnd, SW_HIDE);
            c->frameshown = false;
        }
        return;
    }

    fx = rc.left - c->bw;
    fy = rc.top - c->bw;
    fw = innerw + 2 * c->bw;
    fh = innerh + 2 * c->bw;
    c->x = fx;
    c->y = fy;
    c->w = innerw;
    c->h = innerh;

    color = (c == sel && ISVISIBLE(c)) ? selbordercolor : normbordercolor;
    if (color != c->framecolor) {
        c->framecolor = color;
        SetWindowLongPtrW(c->framehwnd, GWLP_USERDATA, (LONG_PTR)color);
        InvalidateRect(c->framehwnd, NULL, FALSE);
    }

    geometry_changed = !c->frameshown ||
        fx != c->frame_x || fy != c->frame_y ||
        fw != c->frame_w || fh != c->frame_h;
    if (geometry_changed) {
        HWND above;
        UINT borderinset = 0;
        HRGN outer, inner;

        if (DwmGetWindowAttribute(c->hwnd, DWMWA_VISIBLE_FRAME_BORDER_THICKNESS,
                &borderinset, sizeof borderinset) != S_OK)
            borderinset = 0;
        if (borderinset > (UINT)(c->bw + 16) ||
            (int)borderinset * 2 >= innerw ||
            (int)borderinset * 2 >= innerh)
            borderinset = 0;

        outer = CreateRectRgn(0, 0, fw, fh);
        inner = CreateRectRgn(c->bw + (int)borderinset,
            c->bw + (int)borderinset,
            c->bw + innerw - (int)borderinset,
            c->bw + innerh - (int)borderinset);
        if (outer && inner) {
            CombineRgn(outer, outer, inner, RGN_DIFF);
            if (!SetWindowRgn(c->framehwnd, outer, TRUE))
                DeleteObject(outer);
        } else if (outer) {
            DeleteObject(outer);
        }
        if (inner)
            DeleteObject(inner);
        c->frame_x = fx;
        c->frame_y = fy;
        c->frame_w = fw;
        c->frame_h = fh;
        c->frameshown = true;
        above = GetWindow(c->hwnd, GW_HWNDPREV);
        if (above == c->framehwnd) {
            SetWindowPos(c->framehwnd, NULL, fx, fy, fw, fh,
                SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
        } else {
            SetWindowPos(c->framehwnd, above ? above : HWND_TOP, fx, fy, fw, fh,
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    } else {
        HWND above = GetWindow(c->hwnd, GW_HWNDPREV);
        if (above != c->framehwnd) {
            SetWindowPos(c->framehwnd, above ? above : HWND_TOP, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
}

static void
syncframes(void) {
    Client *c;
    for (c = clients; c; c = c->next)
        updateframe(c);
}

static void
getworkarea(int *x, int *y, int *w, int *h) {
    RECT wa;
    HWND tray = FindWindowW(L"Shell_TrayWnd", NULL);

    if (tray && IsWindowVisible(tray) && SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
        RECT tr;
        if (GetWindowRect(tray, &tr)) {
            if (tr.left <= wa.left && tr.right >= wa.right) {
                if (tr.top >= wa.top && tr.top < wa.bottom)
                    wa.bottom = tr.top;
                else if (tr.bottom > wa.top && tr.bottom <= wa.bottom)
                    wa.top = tr.bottom;
            } else if (tr.top <= wa.top && tr.bottom >= wa.bottom) {
                if (tr.left >= wa.left && tr.left < wa.right)
                    wa.right = tr.left;
                else if (tr.right > wa.left && tr.right <= wa.right)
                    wa.left = tr.right;
            }
        }
        *x = wa.left;
        *y = wa.top;
        *w = wa.right - wa.left;
        *h = wa.bottom - wa.top;
    } else {
        *x = GetSystemMetrics(SM_XVIRTUALSCREEN);
        *y = GetSystemMetrics(SM_YVIRTUALSCREEN);
        *w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        *h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    }
}

void
restorewindow(HWND hwnd) {
    HANDLE styleProp, exstyleProp;
    bool changed = false;

    if (!hwnd || !IsWindow(hwnd))
        return;
    styleProp = GetPropW(hwnd, STYLE_PROP);
    exstyleProp = GetPropW(hwnd, EXSTYLE_PROP);
    if (styleProp) {
        SetWindowLongW(hwnd, GWL_STYLE, (LONG)(INT_PTR)styleProp);
        changed = true;
    }
    if (exstyleProp) {
        SetWindowLongW(hwnd, GWL_EXSTYLE, (LONG)(INT_PTR)exstyleProp);
        changed = true;
    }
    if (changed)
        SetWindowPos(hwnd, 0, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER);
    setwindowbordercolor(hwnd, (COLORREF)DWMWA_COLOR_DEFAULT);
    RemovePropW(hwnd, STYLE_PROP);
    RemovePropW(hwnd, EXSTYLE_PROP);
    RemovePropW(hwnd, MANAGED_PROP);
    RemovePropW(hwnd, HIDDEN_PROP);
}

BOOL CALLBACK
recoverproc(HWND hwnd, LPARAM lParam) {
    (void)lParam;
    if (GetPropW(hwnd, MANAGED_PROP)) {
        BOOL hidden = GetPropW(hwnd, HIDDEN_PROP) != NULL;
        restorewindow(hwnd);
        if (hidden)
            setvisibility(hwnd, true);
    }
    if (GetParent(hwnd) == NULL)
        EnumChildWindows(hwnd, recoverproc, 0);
    return TRUE;
}

void
recoverwindows(void) {
    EnumWindows(recoverproc, 0);
}

LONG WINAPI
crashexceptionfilter(EXCEPTION_POINTERS *ep) {
    HWND tray;
    (void)ep;
    if (colors_saved) {
        recoverwindows();
        SetSysColors(LENGTH(colorwinelements), colorwinelements, colors[0]);
        tray = FindWindowW(L"Shell_TrayWnd", NULL);
        if (tray)
            setvisibility(tray, showexploreronstart ? TRUE : FALSE);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void
setlayout(const Arg *arg) {
    if (!arg || !arg->v || arg->v != lt[sellt])
        sellt ^= 1;
    if (arg && arg->v)
        lt[sellt] = (Layout *)arg->v;
    if (sel)
        arrange();
    else
        drawbar();
}

/* arg > 1.0 will set mfact absolutly */
void
setmfact(const Arg *arg) {
    float f;

    if (!arg || !lt[sellt] || !lt[sellt]->arrange)
        return;
    f = arg->f < 1.0 ? arg->f + mfact : arg->f - 1.0;
    if (f < 0.1 || f > 0.9)
        return;
    mfact = f;
    arrange();
}

int
luaopen_dwmlibs(lua_State *L, DwmState* state) {
	luaL_openlibs(L);

#ifndef LUAJIT
	luaopen_bit(L);
#endif

	luaL_requiref(L, "dwm", luaopen_dwm, 0);
	dwm_setstate(L, state);
	luaL_requiref(L, "dwm.eventemitter", luaopen_dwm_eventemitter, 0);
	luaL_requiref(L, "dwm.display", luaopen_dwm_display, 0);
	luaL_requiref(L, "dwm.client", luaopen_dwm_client, 0);
	luaL_requiref(L, "dwm.hotkey", luaopen_dwm_hotkey, 0);

	return 1;
}

void load_user_script(lua_State *L) {
	(void) luaL_dostring(L,
		"local dwm = require 'dwm'\n"
		"local dwm_config_dir = (os.getenv('XDG_CONFIG_HOME') or os.getenv('HOME') or os.getenv('USERPROFILE')) .. '/.config/dwm'\n"
		"local init_script = dwm_config_dir .. '/init.lua'\n"
		"local f = io.open(init_script, 'r')\n"
		"if f then\n"
		"  f:close()\n"
		"  dofile(init_script)\n"
		"end\n"
		"\n");
}

static int lua_panic_handler(lua_State *L) {
    const char *msg = NULL;

    if (lua_type(L, -1) == LUA_TSTRING)
        msg = lua_tostring(L, -1);
    if (msg) {
        OutputDebugStringA(msg);
        OutputDebugStringA("\n");
        MessageBoxA(NULL, msg, "dwm-win32 lua error",
            MB_ICONERROR | MB_SETFOREGROUND | MB_OK);
    }
    cleanup(NULL);
    exit(EXIT_FAILURE);
    return 0;
}

void
setup(lua_State *L, HINSTANCE hInstance) {
    unsigned int i;
    DwmState *state;
    HWND hwnd;
    WNDCLASSEXW winClass;

    lt[0] = &layouts[0];
    lt[1] = &layouts[1 % LENGTH(layouts)];

	lua_atpanic(L, &lua_panic_handler);
	state = (DwmState*)malloc(sizeof(DwmState));
    if (!state)
        die(L"Could not allocate DwmState");
	state->hInstance = hInstance;
	luaopen_dwmlibs(L, state);
	load_user_script(L);

    /* init appearance */

    dc.norm[ColBorder] = normbordercolor;
    dc.norm[ColBG] = normbgcolor;
    dc.norm[ColFG] = normfgcolor;
    dc.sel[ColBorder] = selbordercolor;
    dc.sel[ColBG] = selbgcolor;
    dc.sel[ColFG] = selfgcolor;

    /* save colors so we can restore them in cleanup */
    for (i = 0; i < LENGTH(colorwinelements); i++)
        colors[0][i] = GetSysColor(colorwinelements[i]);
    colors_saved = true;
    SetUnhandledExceptionFilter(crashexceptionfilter);

    SetSysColors(LENGTH(colorwinelements), colorwinelements, colors[1]); 
    
    hwnd = FindWindowW(L"Shell_TrayWnd", NULL);
    if (hwnd)
        setvisibility(hwnd, showexploreronstart);

    winClass.cbSize = sizeof(WNDCLASSEXW);
    winClass.style = 0;
    winClass.lpfnWndProc = WndProc;
    winClass.cbClsExtra = 0;
    winClass.cbWndExtra = 0;
    winClass.hInstance = hInstance;
    winClass.hIcon = NULL;
    winClass.hIconSm = NULL;
    winClass.hCursor = NULL;
    winClass.hbrBackground = NULL;
    winClass.lpszMenuName = NULL;
    winClass.lpszClassName = NAME;

    if (!RegisterClassExW(&winClass))
        die(L"Error registering window class");

    {
        WNDCLASSW frameClass;
        memset(&frameClass, 0, sizeof frameClass);
        frameClass.lpfnWndProc = framehandler;
        frameClass.hInstance = hInstance;
        frameClass.lpszClassName = L"dwm-frame";
        if (!RegisterClassW(&frameClass))
            die(L"Error registering frame window class");
    }

    dwmhwnd = CreateWindowExW(0, NAME, NAME, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, hInstance, NULL);

    if (!dwmhwnd)
        die(L"Error creating window");

    updategeom();

    recoverwindows();
    EnumWindows(scan, 0);

    setupbar(hInstance);

    grabkeys(dwmhwnd);

    arrange();
    
    if (!RegisterShellHookWindow(dwmhwnd))
        die(L"Could not RegisterShellHookWindow");

    /* Grab a dynamic id for the SHELLHOOK message to be used later */
    shellhookid = RegisterWindowMessageW(L"SHELLHOOK");

    wineventhook = SetWinEventHook(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED, NULL, wineventproc, 0, 0, WINEVENT_OUTOFCONTEXT);

    if (!wineventhook)
        die(L"Could not SetWinEventHook");

    updatebar();

    focus(NULL);
}

void
setupbar(HINSTANCE hInstance) {

    unsigned int i, w = 0;

    WNDCLASSW winClass;
    memset(&winClass, 0, sizeof winClass);

    winClass.style = 0;
    winClass.lpfnWndProc = barhandler;
    winClass.cbClsExtra = 0;
    winClass.cbWndExtra = 0;
    winClass.hInstance = hInstance;
    winClass.hIcon = NULL;
    winClass.hCursor = LoadCursor(NULL, IDC_ARROW);
    winClass.hbrBackground = NULL;
    winClass.lpszMenuName = NULL;
    winClass.lpszClassName = L"dwm-bar";

    if (!RegisterClassW(&winClass))
        die(L"Error registering window class");

    barhwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        L"dwm-bar",
        NULL, /* window title */
        WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 
        0, 0, 0, 0, 
        NULL, /* parent window */
        NULL, /* menu */
        hInstance,
        NULL
    );

    if (!barhwnd)
        die(L"Error creating bar window");

    /* calculate width of the largest layout symbol */
    dc.hdc = GetWindowDC(barhwnd);
    if (dc.hdc) {
        HFONT stockfont = (HFONT)GetStockObject(SYSTEM_FONT);
        HGDIOBJ oldfont = SelectObject(dc.hdc, stockfont);

        for (blw = i = 0; LENGTH(layouts) > 1 && i < LENGTH(layouts); i++) {
             w = TEXTW(layouts[i].symbol);
            blw = MAX(blw, w);
        }

        if (oldfont && oldfont != HGDI_ERROR)
            SelectObject(dc.hdc, oldfont);
        ReleaseDC(barhwnd, dc.hdc);
        dc.hdc = NULL;
    }

    PostMessage(barhwnd, WM_PAINT, 0, 0);

    SetTimer(barhwnd, 1, clock_interval, NULL);
    SetTimer(barhwnd, 2, 100, NULL);
    SetTimer(barhwnd, 3, 500, NULL);

    updatebar();
}

void
showclientinfo(const Arg *arg) {
    HWND hwnd = GetForegroundWindow();
    wchar_t buffer[5000];
    const wchar_t *classname = getclientclassname(hwnd);
    const wchar_t *title = getclienttitle(hwnd);
    const wchar_t *processname = getclientprocessname(hwnd);
    swprintf(buffer, LENGTH(buffer), L"ClassName:  %ls\nTitle:  %ls\nProcessName: %ls",
        classname, title, processname ? processname : L"(unavailable)");
    MessageBoxW(NULL, buffer, L"dwm-win32 debug", MB_OK);
}

void
showhide(Client *c) {
    for (; c; c = c->snext) {
        if (!c->hwnd || !IsWindow(c->hwnd))
            continue;
        /* XXX: is the order of showing / hidding important? */
        if (!ISVISIBLE(c)) {
            if (IsWindowVisible(c->hwnd)) {
                c->ignore = true;
                c->wasvisible = true;
                setvisibility(c->hwnd, false);
                SetPropW(c->hwnd, HIDDEN_PROP, (HANDLE)1);
            }
        } else {
            if (c->wasvisible) {
                setvisibility(c->hwnd, true);
                RemovePropW(c->hwnd, HIDDEN_PROP);
            }
        }
        updateframe(c);
    }
}

void
spawn(const Arg *arg) {
    ShellExecuteW(NULL, NULL, ((wchar_t **)arg->v)[0], ((wchar_t **)arg->v)[1], NULL, SW_SHOWDEFAULT);
}

void
tag(const Arg *arg) {
    Client *c;

    if (sel && arg->ui & TAGMASK) {
        sel->tags = arg->ui & TAGMASK;
        debug(L"window tagged: %d %s\n", sel->hwnd, getclienttitle(sel->hwnd));
        for (c = managechildwindows(sel); c; c = nextchild(sel, c->next)) {
            debug(L" child window which is %s tagged: %s\n", c->isfloating ? L"floating" : L"normal", getclienttitle(c->hwnd));
            if (c->isfloating)
                c->tags = arg->ui & TAGMASK;
        }
        debug(L"window tagged finished\n");
        arrange();
    }
}

int
textnw(const wchar_t *text, unsigned int len) {
    SIZE size;

    if (!dc.hdc || !text)
        return 0;
    if (!GetTextExtentPoint32W(dc.hdc, text, len, &size))
        return 0;
    if (size.cx > 0)
        size.cx += textmargin;
    return size.cx;
}


void
tile(void) {
    int x, y, h, w, mw;
    unsigned int i, n;
    Client *c;

    for (n = 0, c = nexttiled(clients); c; c = nexttiled(c->next), n++);
    if (n == 0)
        return;

    /* master */
    c = nexttiled(clients);
    mw = mfact * ww;
    resizeg(c, wx, wy, n == 1 ? ww : (int)mw, wh);

    if (--n == 0)
        return;

    /* tile stack */
    x = wx + (int)mw;
    y = wy;
    w = ww - (int)mw;
    h = wh / (int)n;
    if (h < bh)
        h = wh;

    for (i = 0, c = nexttiled(c->next); c; c = nexttiled(c->next), i++) {
        int ch = (i + 1 == n) ? wy + wh - y : h;
        resizeg(c, x, y, w, ch);
        y += h;
    }
}

void
togglebar(const Arg *arg) {
    showbar = !showbar;
    updategeom();
    updatebar();
    arrange();
}

void
toggleborder(const Arg *arg) {
    if (!sel)
        return;
    setborder(sel, !sel->border);
}

void
toggleexplorer(const Arg *arg) {
    HWND hwnd = FindWindowW(L"Progman", L"Program Manager");
    if (hwnd)
        setvisibility(hwnd, !IsWindowVisible(hwnd));

    hwnd = FindWindowW(L"Shell_TrayWnd", NULL);
    if (hwnd)
        setvisibility(hwnd, !IsWindowVisible(hwnd));

    updategeom();
    updatebar();
    arrange();        
}


void
togglefloating(const Arg *arg) {
    if (!sel)
        return;
    sel->isfloating = !sel->isfloating || sel->isfixed;
    setborder(sel, sel->isfloating);
    if (sel->isfloating)
        resize(sel, sel->x, sel->y, sel->w, sel->h);
    arrange();
}

void
toggletag(const Arg *arg) {
    unsigned int mask;

    if (!sel)
        return;
    
    mask = sel->tags ^ (arg->ui & TAGMASK);
    if (mask) {
        sel->tags = mask;
        arrange();
    }
}

void
toggleview(const Arg *arg) {
    unsigned int mask = tagset[seltags] ^ (arg->ui & TAGMASK);

    if (mask) {
        tagset[seltags] = mask;
        arrange();
    }
}

void
writelog(const Arg *arg) {
    Client *c;
    FILE *fout;
    fout = fopen("dwm-win32.log", "w");
    if (fout == NULL) return;

    fwprintf(fout, L"hwnd, parent, tag, visible, classname, title\n");

    for (c = clients; c; c = c->next) {
        fwprintf(fout, L"%llu,%llu,%u,%d,%ls,%ls\n",
            (unsigned long long)(INT_PTR)c->hwnd,
            (unsigned long long)(INT_PTR)c->parent,
            c->tags,
            IsWindowVisible(c->hwnd) ? 1 : 0,
            getclientclassname(c->hwnd),
            getclienttitle(c->hwnd));
    }

    fclose(fout);
}

void
unmanage(Client *c) {
    if (!c)
        return;
    debug(L" unmanage %s\n", getclienttitle(c->hwnd));
    if (c->hwnd && IsWindow(c->hwnd)) {
        restorewindow(c->hwnd);
        if (c->wasvisible) {
            setvisibility(c->hwnd, true);
            RemovePropW(c->hwnd, HIDDEN_PROP);
        }
    }
    if (c->framehwnd) {
        if (IsWindow(c->framehwnd))
            DestroyWindow(c->framehwnd);
        c->framehwnd = NULL;
    }
    detach(c);
    detachstack(c);
    if (sel == c) {
        sel = NULL;
        if (!quitting)
            focus(NULL);
    }
    free(c);
    if (!quitting)
        arrange();
}

void
updatebar(void) {
    SetWindowPos(barhwnd, showbar ? HWND_TOPMOST : HWND_NOTOPMOST, bx, by, ww, bh, (showbar ? SWP_SHOWWINDOW : SWP_HIDEWINDOW) | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
}

void
updategeom(void) {
    getworkarea(&sx, &sy, &sw, &sh);

    bx = sx;
    bh = 20; /* XXX: fixed value */

    /* window area geometry */
    wx = sx;
    wy = showbar && topbar ? sy + bh : sy;
    ww = sw;
    wh = showbar ? sh - bh : sh;
    /* bar position */
    by = showbar ? (topbar ? wy - bh : wy + wh) : -bh;
    debug(L"updategeom: %d x %d\n", ww, wh);
}

static void
checkgeom(void) {
    int x, y, w, h;

    getworkarea(&x, &y, &w, &h);
    if (x != sx || y != sy || w != sw || h != sh) {
        updategeom();
        if (barhwnd)
            updatebar();
        arrange();
    }
}

void
view(const Arg *arg) {
    if ((arg->ui & TAGMASK) == tagset[seltags])
        return;
    seltags ^= 1; /* toggle sel tagset */
    if (arg->ui & TAGMASK)
        tagset[seltags] = arg->ui & TAGMASK;
    arrange();
}

void
zoom(const Arg *arg) {
    Client *c = sel;

    if (!c || !lt[sellt] || !lt[sellt]->arrange || lt[sellt]->arrange == monocle || c->isfloating)
        return;
    if (c == nexttiled(clients)) {
        c = nexttiled(c->next);
        if (!c)
            return;
    }
    detach(c);
    attach(c);
    focus(c);
    arrange();
}

void
movestack(const Arg *arg) {
    Client *c = NULL, *i;
    Client **pa, **pb;

    if (!sel)
        return;
    if (arg->i > 0) {
        for (c = sel->next; c && (!ISVISIBLE(c) || c->isfloating); c = c->next);
        if (!c)
            for (c = clients; c && (!ISVISIBLE(c) || c->isfloating); c = c->next);
    } else {
        for (i = clients; i && i != sel; i = i->next)
            if (ISVISIBLE(i) && !i->isfloating)
                c = i;
        if (!c)
            for (; i; i = i->next)
                if (ISVISIBLE(i) && !i->isfloating)
                    c = i;
    }
    if (!c || c == sel)
        return;

    pa = &clients;
    while (*pa && *pa != sel)
        pa = &(*pa)->next;
    pb = &clients;
    while (*pb && *pb != c)
        pb = &(*pb)->next;
    if (!*pa || !*pb)
        return;

    if (*pa == c) {
        /* should not happen because c != sel, kept for safety */
        return;
    }
    if (sel->next == c) {
        sel->next = c->next;
        c->next = sel;
        *pa = c;
    } else if (c->next == sel) {
        c->next = sel->next;
        sel->next = c;
        *pb = sel;
    } else {
        Client *sel_next = sel->next;
        Client *c_next = c->next;
        *pa = c;
        *pb = sel;
        sel->next = c_next;
        c->next = sel_next;
    }
    arrange();
}

void
forcearrange(const Arg *arg) {
    Client *c;
    for (c = clients; c; c = c->next) {
        c->x = 0;
        c->y = 0;
        c->h = 0;
        c->w = 0;
    }
    arrange();
}


int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nShowCmd) {
    MSG msg;
    HANDLE mutex;
    lua_State *L;

    (void)hPrevInstance;
    (void)nShowCmd;

    if (lpCmdLine && wcsstr(lpCmdLine, L"--quit")) {
        HWND bar = FindWindowW(L"dwm-bar", NULL);
        if (bar) {
            DWORD pid = 0;
            DWORD tid = GetWindowThreadProcessId(bar, &pid);
            if (tid)
                PostThreadMessageW(tid, WM_QUIT, 0, 0);
        }
        return 0;
    }

	SetProcessDPIAware();

    mutex = CreateMutexW(NULL, TRUE, NAME);
    if (mutex == NULL)
        die(L"Failed to create dwm-win32 mutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        eprint(false, L"dwm-win32 already running\n");
        return EXIT_FAILURE;
    }

	L = luaL_newstate();
    if (!L)
        die(L"Could not create Lua state");
    setup(L, hInstance);

    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    cleanup(L);
    CloseHandle(mutex);

    return msg.wParam;
}
