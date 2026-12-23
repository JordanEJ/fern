#pragma once

#include <cstddef>
#include <string>

struct lua_State;

// JSON straight to and from Lua values, without a second copy of the document.
namespace luajson {

// Pushes the value and returns true, or pushes nothing and returns false. null becomes nil.
bool push(lua_State* L, const char* text, size_t length);
// Appends the value at index. Returns false for functions, cycles and other things JSON cannot hold.
bool append(lua_State* L, int index, std::string& out, int depth = 0);

}  // namespace luajson
