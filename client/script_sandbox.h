// The libraries a client script's Lua state gets (see script_sandbox.cpp). Free of the game, so that
// script_guard_test.cpp can test it with only the Lua library.
#pragma once

struct lua_State;

namespace script_sandbox {

// Opens the allowed libraries in a fresh state and takes away the rest:
//   base (no dofile, loadfile; `load` reads text only), coroutine, table, string (no dump), math, utf8,
//   os with only clock, date, time and difftime, debug with only traceback.
// No io, no package or require, no ffi.
void open(lua_State* L);

}  // namespace script_sandbox
