/* Build settings for the bundled Lua (client/vendor/lua, unchanged sources).
 * Included before every Lua source file. */
#ifndef LUA_NGM_H
#define LUA_NGM_H
/* Numbers in scripts always use '.', whatever locale the platform has
 * (and the console's libc needs no locale support). */
#define lua_getlocaledecpoint() ('.')
#endif
