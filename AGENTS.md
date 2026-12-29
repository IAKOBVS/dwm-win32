# dwm-win32

Windows port of the X11 dwm window manager. Pure C, compiles with `zig cc`.

## Build

```cmd
build.cmd
```

Produces `d32.exe`. Requires:
- **Zig 0.10.1** (`scoop install zig`)
- **Visual Studio C/C++ Build Tools + Windows SDK** (headless, no IDE needed)

The `build` shell script (Linux/WSL) wraps `build.cmd` via PowerShell: stops any running `d32`, builds, and runs.

Debug build: remove `-DNDEBUG` and `-O2 -s` from `build.cmd`.

## Architecture

| Path | Purpose |
|------|---------|
| `src/dwm-win32.c` | Main entry (`WinMain`), ~1675 lines, core window management |
| `src/mods/` | Lua-exposed modules: `client`, `display`, `dwm`, `eventemitter`, `hotkey` |
| `src/bstack.c`, `fibonacci.c`, `grid.c`, `gaplessgrid.c` | Layout algorithms, `#include`d directly into `config.h` |
| `src/config.h` | User config (gitignored). Copied from `config.h.in` on first build |
| `extern/lua*` | Embedded Lua 5.3 + compat layer |
| `extern/sdl2` | SDL2 (vendored) |

## Key quirks

- **config.h is gitignored.** `config.h.in` is the template. The build copies it to `src/config.h` if missing. Your local `config.h` is personal — don't commit it.
- Layout `.c` files are `#include`d into `config.h`, not compiled separately. Edit them through `config.h` includes.
- C99, `x86_64-windows-msvc` target. Uses `-std=c99 -pedantic -Wall`.
- Embeds Lua for scripting. See `docs/api.md` for the Lua API surface.
- No test suite. No lint or typecheck commands. Verification is manual: build and run.

## CI

GitHub Actions (`.github/workflows/ci.yml`): builds on `windows-latest` with Zig 0.10.1. Tag pushes create draft GitHub releases with `d32.exe`.
