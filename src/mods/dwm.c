#include "dwm.h"

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
#include <compat-5.3.h>

#include <windows.h>
#include <stdlib.h>

#include "../win32_utf8.h"

static int f_log(lua_State *L);

static void get_exe_filename(char *buf, int size);

int
luaopen_dwm(lua_State *L) {
	const luaL_Reg lib[] = {
		{ "log", f_log },
		{ NULL, NULL }
	};

	luaL_newlib(L, lib);

	lua_pushstring(L, "VERSION");
	lua_pushstring(L, "0.2.0"); // TODO: use PROJECT_VER
	lua_settable (L, -3);

	lua_pushstring(L, "PLATFORM");
	lua_pushstring(L, "Windows");
	lua_settable (L, -3);

	char exename[2048];
	get_exe_filename(exename, (int)sizeof(exename));
	lua_pushstring(L, "EXEFILE");
	lua_pushstring(L, exename);
	lua_settable (L, -3);

	return 1;
}

int
f_log(lua_State *L) {
	const char *msg = luaL_checkstring(L, 1);
	wchar_t *wmsg = (wchar_t *)utf8_to_utf16(msg);
	MessageBoxW(NULL, wmsg ? wmsg : L"", L"dwm-win32 log", MB_OK);
	free(wmsg);
	return 0;
}

void
get_exe_filename(char *buf, int size) {
	if (size <= 0) {
		if (buf) buf[0] = '\0';
		return;
	}
	int len = GetModuleFileName(NULL, buf, size - 1);
	if (len <= 0 || len >= size)
		buf[0] = '\0';
	else
		buf[len] = '\0';
}

static void
push_dwm_module(lua_State *L) {
	lua_getfield(L, LUA_REGISTRYINDEX, "_LOADED");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return;
	}
	lua_getfield(L, -1, "dwm");
	lua_remove(L, -2);
}

void
dwm_setstate(lua_State *L, DwmState *state) {
	push_dwm_module(L);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	lua_pushstring(L, "_state");
	lua_pushlightuserdata(L, state);
	lua_settable(L, -3);
	lua_pop(L, 1);
}

DwmState*
dwm_getstate(lua_State *L) {
	push_dwm_module(L);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return NULL;
	}
	lua_getfield(L, -1, "_state");
	DwmState *state = (DwmState*)lua_touserdata(L, -1);
	lua_pop(L, 2);
	return state;
}
