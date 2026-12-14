# Bundled third-party code

| Folder | What | Version | License |
|---|---|---|---|
| `lua/` | [Lua](https://www.lua.org/) – runs client scripts of modded servers | 5.4.7, unchanged (core and the base, coroutine, table, string, math and utf8 libraries only; no io/os/package/debug) | MIT, see `lua/LICENSE` |

`lua_ngm.h` holds the build settings (included before every Lua source file).
