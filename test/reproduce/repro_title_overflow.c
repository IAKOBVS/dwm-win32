/*
 * Reproduces the static buffer overflow in getclienttitle():
 *
 *   static wchar_t buf[500];
 *   GetWindowTextW(hwnd, buf, sizeof buf);   // BUG: sizeof is bytes (1000),
 *                                            // nMaxCount is wchar_t count (1000)
 *
 * A window title longer than 499 characters writes up to 1000 wchar_t
 * (2000 bytes) into a 500 wchar_t (1000 byte) buffer, smashing adjacent
 * static data (globals such as clients/sel/stack in dwm-win32.c).
 *
 * Expected on old code: guard canary is overwritten.
 */
#include <windows.h>
#include <wchar.h>
#include <stdio.h>

typedef struct {
    wchar_t buf[500];
    wchar_t guard[16];
    wchar_t pad[1024];
} Victim;

static Victim victim;

int
main(void) {
    WNDCLASSW wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"repro-title-overflow";
    RegisterClassW(&wc);

    wchar_t title[1500];
    for (int i = 0; i < 1499; i++)
        title[i] = L'A';
    title[1499] = L'\0';

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, title,
        WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, wc.hInstance, NULL);
    if (!hwnd) {
        printf("CreateWindowExW failed: %lu\n", (unsigned long)GetLastError());
        return 1;
    }

    {
        const wchar_t *guard = L"GUARD";
        for (int i = 0; i <= 5; i++)
            victim.guard[i] = guard[i];
    }

    /* Exact buggy call. */
    GetWindowTextW(hwnd, victim.buf, sizeof victim.buf);

    if (wcsncmp(victim.guard, L"GUARD", 5) != 0) {
        printf("BUG REPRODUCED: guard overwritten (buffer overflow)\n");
        return 2;
    }
    printf("no overflow detected\n");
    return 0;
}
