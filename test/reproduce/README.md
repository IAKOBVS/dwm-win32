# Crash reproductions

Standalone reproductions for the crash vectors found in `src/dwm-win32.c` and
`src/mods/`. Each `.c` file mirrors the exact old code pattern so the failure
can be observed without launching the window manager.

Run all of them from WSL:

```sh
chmod +x test/reproduce/run.sh
test/reproduce/run.sh
```

The runner compiles with Windows `zig cc -target x86_64-windows-msvc` into
`test/reproduce/build/` and runs the resulting `.exe` through WSL interop.

Expected on the unfixed source:

| Repro | Bug | Expected result |
|---|---|---|
| `repro_null_process_rule.c` | `applyrules()` calls `wcsstr(getclientprocessname(...), r->processname)`; getter returns `NULL` on stale/elevated windows | access violation (`0xC0000005`) |
| `repro_title_overflow.c` | `GetWindowTextW(hwnd, buf, sizeof buf)` passes byte size as `wchar_t` count for a 500-wchar buffer | guard canary overwritten |
| `repro_detach_null.c` | `zoom()`/`movestack()` call `detach(NULL)` when `sel == NULL` | crash on NULL dereference |
| `repro_gdi_leak.c` | `buttonpress()` calls `GetWindowDC(barhwnd)` without `ReleaseDC()`; `drawtext()`/`drawsquare()` also don't restore DC objects | GDI object count grows ~2000 |
| `repro_lua_panic_type.c` | `lua_panic_handler()` passes `char *` to `die()` which expects a wide format string | narrow message misinterpreted as wide / overread |

## Live dwm-win32 repro notes

These need a running `dwm-win32.exe` and are run manually (or opt-in):

1. **Long title overflow** — while dwm is running, open a window with a
   >500-character title, e.g. from PowerShell:
   ```powershell
   Add-Type -AssemblyName System.Windows.Forms
   $f = New-Object System.Windows.Forms.Form
   $f.Text = ('A' * 1200)
   $f.Show()
   ```
   Old build can corrupt globals/crash; fixed build manages it normally.
2. **No-selection hotkey** — hide/unmanage all windows then press `Alt+F`
   (`zoom`) or `Alt+J`/`Alt+K` (`movestack`). Old build dereferences `NULL`.
3. **Crash recovery** — with windows hidden on non-selected tags, kill
   `dwm-win32.exe` (Task Manager / `Stop-Process -Force`). Old build leaves
   hidden windows and stripped borders; fixed build marks windows with
   properties and restores them on the next start / crash filter.
4. **Graceful restart** — build/restart scripts post `WM_QUIT` to the existing
   `dwm-bar` window's thread (same mechanism as `dwm-win32.exe --quit`) and wait
   for the old instance to clean up before swapping binaries. If the running
   dwm is elevated, the script requests elevation (`RunAs`).
