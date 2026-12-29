/*
 * Reproduces the DC leak in buttonpress():
 *
 *   dc.hdc = GetWindowDC(barhwnd);   // never ReleaseDC'd
 *
 * Every click/buttonpress leaks one GDI DC object. Over time GDI handles are
 * exhausted and drawing/window operations fail.
 *
 * Expected on old code: thousands of GDI objects leaked after the loop
 * (GetGuiResources reports ~2000 extra GR_GDIOBJECTS).
 */
#include <windows.h>
#include <stdio.h>

int
main(void) {
    HWND hwnd = CreateWindowExW(0, L"STATIC", L"dc-leak",
        WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    if (!hwnd) {
        printf("CreateWindowExW failed: %lu\n", (unsigned long)GetLastError());
        return 1;
    }

    DWORD before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (int i = 0; i < 2000; i++) {
        HDC hdc = GetWindowDC(hwnd);
        (void)hdc; /* exact old pattern: no ReleaseDC(barhwnd, dc.hdc) */
    }
    DWORD after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);

    printf("GDI objects before=%lu after=%lu delta=%ld\n",
        (unsigned long)before, (unsigned long)after, (long)after - (long)before);

    if (after > before + 100) {
        printf("BUG REPRODUCED: window DCs leaked\n");
        return 2;
    }
    printf("no DC leak detected\n");
    return 0;
}
