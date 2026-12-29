/*
 * Reproduces the Lua panic handler type confusion:
 *
 *   lua_panic_handler() gets `const char *msg = lua_tostring(L, -1)` and calls
 *   die(msg). die()/eprint() expect a wide format string (const wchar_t *) and
 *   pass it to _vscwprintf(). The narrow UTF-8 bytes are reinterpreted as
 *   UTF-16 pairs, producing garbage and reading past the narrow string.
 *
 * Expected on old code: wide-formatted output does not match the message;
 * depending on the message it can read out of bounds.
 */
#include <windows.h>
#include <stdarg.h>
#include <wchar.h>
#include <stdio.h>

static int
wide_format(wchar_t *buffer, size_t bufsz, const wchar_t *errstr, ...) {
    va_list ap;
    int num_of_chars;

    va_start(ap, errstr);
    num_of_chars = _vscwprintf(errstr, ap);
    va_end(ap);
    if (num_of_chars < 0)
        return -1;
    va_start(ap, errstr);
    if (vswprintf(buffer, bufsz, errstr, ap) < 0) {
        va_end(ap);
        return -1;
    }
    va_end(ap);
    return 0;
}

int
main(void) {
    const char *lua_msg = "lua: test error";
    wchar_t buffer[256];

    /* Exact old pattern: narrow char* passed as wchar_t* format. */
    if (wide_format(buffer, sizeof buffer / sizeof buffer[0],
            (const wchar_t *)lua_msg) != 0) {
        printf("wide_format failed\n");
        return 1;
    }
    wprintf(L"formatted: '%ls'\n", buffer);

    if (wcscmp(buffer, L"lua: test error") != 0) {
        printf("BUG REPRODUCED: narrow message misinterpreted as wide\n");
        return 2;
    }
    printf("no type confusion detected\n");
    return 0;
}
