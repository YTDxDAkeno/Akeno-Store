/* Akeno Gaming Hub - link check for the PS5 LuaJIT (native/tools/love.sh ps5-luajit): embeds the
 * interpreter the way LÖVE does (luaL_newstate, luaL_openlibs, a chunk). Only linked and
 * module-checked on the build host, never run there.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <lauxlib.h>
#include <lua.h>
#include <luajit.h>
#include <lualib.h>

int main(void)
{
    lua_State *L = luaL_newstate();
    if (!L)
        return 1;
    luaL_openlibs(L);
    const int rc = luaL_dostring(L, "local s = 0 for i = 1, 10 do s = s + i end assert(s == 55)"
                                    " return jit and jit.status() == false");
    const int ok = rc == 0 && lua_toboolean(L, -1);
    lua_close(L);
    return ok ? 0 : 2;
}
