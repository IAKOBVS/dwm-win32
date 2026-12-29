#!/bin/bash
# Compile and run the standalone crash reproductions under test/reproduce.
# These reproduce the old buggy code patterns; each is expected to fail/crash
# until the corresponding pattern is fixed in the shipped code.
set -u

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
DIR="$ROOT/test/reproduce"
BUILD="$DIR/build"
mkdir -p "$BUILD"

if [ -z "${ZIG:-}" ]; then
    if command -v zig >/dev/null 2>&1; then
        ZIG=zig
    elif command -v zig.exe >/dev/null 2>&1; then
        ZIG=zig.exe
    elif [ -x /mnt/c/Users/James/scoop/shims/zig.exe ]; then
        ZIG=/mnt/c/Users/James/scoop/shims/zig.exe
    else
        echo "zig not found (set ZIG=...)" >&2
        exit 2
    fi
fi

winpath() {
    if command -v wslpath >/dev/null 2>&1; then
        wslpath -w "$1"
    else
        printf '%s\n' "$1"
    fi
}

repros=(
    repro_null_process_rule
    repro_title_overflow
    repro_detach_null
    repro_gdi_leak
    repro_lua_panic_type
)

failed=0
for name in "${repros[@]}"; do
    src="$DIR/$name.c"
    exe="$BUILD/$name.exe"
    echo "=== $name ==="
    if ! "$ZIG" cc -target x86_64-windows-msvc -O0 "$(winpath "$src")" -o "$(winpath "$exe")" -luser32 -lgdi32; then
        echo "compile failed" >&2
        failed=$((failed + 1))
        continue
    fi
    out=$("$exe" 2>&1)
    rc=$?
    printf '%s\n' "$out"
    if printf '%s' "$out" | grep -q "BUG REPRODUCED"; then
        echo "-> reproduced (exit $rc)"
    elif [ "$rc" -ne 0 ]; then
        echo "-> crashed/failed as expected (exit $rc)"
    else
        echo "-> did NOT reproduce"
        failed=$((failed + 1))
    fi
done

echo "=== summary: $failed repro(s) did not reproduce ==="
exit $failed
