/*
 * Reproduces the NULL dereference in applyrules():
 *
 *   applyrules() calls wcsstr(getclientprocessname(c->hwnd), r->processname)
 *   for every rule that has a processname (config.h has EXCEL.EXE/Spyglass.exe).
 *
 *   getclientprocessname() returns NULL when GetWindowThreadProcessId()/OpenProcess()
 *   fails (e.g. a stale HWND or an elevated/protected process). wcsstr(NULL, ...)
 *   then raises an access violation.
 *
 * Expected on old code: process crashes with 0xC0000005.
 */
#include <windows.h>
#include <wchar.h>
#include <stdio.h>

static const wchar_t *
getclientprocessname(HWND hwnd) {
    DWORD processid = 0;
    DWORD buf_size = MAX_PATH;
    static wchar_t buf[MAX_PATH];
    GetWindowThreadProcessId(hwnd, &processid);
    HANDLE hProc = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, processid);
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

int
main(void) {
    /* A stale/destroyed HWND, as can happen in the shell-hook/WinEvent races. */
    HWND stale = (HWND)(INT_PTR)0xdeadbeef;
    const wchar_t *processname = getclientprocessname(stale);
    printf("getclientprocessname(stale) = %p\n", (void *)processname);
    fflush(stdout);

    /* Exact pattern from applyrules(): no NULL check before wcsstr. */
    const wchar_t *match = wcsstr(processname, L"EXCEL.EXE");
    printf("wcsstr -> %p\n", (const void *)match);
    return 0;
}
