#include "LuaJson.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
}

namespace luajson {
namespace {
constexpr int MAX_DEPTH = 16;

struct Parser {
  lua_State* L;
  const char* at;
  const char* end;

  void space() {
    while (at < end && (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t')) ++at;
  }
  bool word(const char* text) {
    const size_t length = strlen(text);
    if (static_cast<size_t>(end - at) < length || memcmp(at, text, length) != 0) return false;
    at += length;
    return true;
  }
  bool hex4(uint32_t& out) {
    if (end - at < 4) return false;
    out = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = *at++;
      const int digit = c >= '0' && c <= '9'   ? c - '0'
                        : c >= 'a' && c <= 'f' ? c - 'a' + 10
                        : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                               : -1;
      if (digit < 0) return false;
      out = out * 16 + static_cast<uint32_t>(digit);
    }
    return true;
  }
  // Leaves the string on the Lua stack. Its buffer must not end up in value(), which recurses.
  [[gnu::noinline]] bool string() {
    ++at;  // opening quote
    const char* scan = at;
    while (scan < end && *scan != '"' && *scan != '\\') ++scan;
    if (scan >= end) return false;
    if (*scan == '"') {
      lua_pushlstring(L, at, static_cast<size_t>(scan - at));
      at = scan + 1;
      return true;
    }
    luaL_Buffer buffer;
    luaL_buffinit(L, &buffer);
    while (at < end && *at != '"') {
      if (*at != '\\') {
        luaL_addchar(&buffer, *at++);
        continue;
      }
      if (++at >= end) break;
      const char c = *at++;
      switch (c) {
        case 'n': luaL_addchar(&buffer, '\n'); break;
        case 't': luaL_addchar(&buffer, '\t'); break;
        case 'r': luaL_addchar(&buffer, '\r'); break;
        case 'b': luaL_addchar(&buffer, '\b'); break;
        case 'f': luaL_addchar(&buffer, '\f'); break;
        case 'u': {
          uint32_t code = 0;
          uint32_t low = 0;
          if (!hex4(code)) code = 0xFFFD;
          if (code >= 0xD800 && code < 0xDC00) {
            const char* mark = at;
            if (word("\\u") && hex4(low) && low >= 0xDC00 && low < 0xE000) {
              code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
            } else {
              at = mark;
              code = 0xFFFD;
            }
          }
          char utf8[4];
          size_t n = 0;
          if (code < 0x80) {
            utf8[n++] = static_cast<char>(code);
          } else if (code < 0x800) {
            utf8[n++] = static_cast<char>(0xC0 | (code >> 6));
            utf8[n++] = static_cast<char>(0x80 | (code & 0x3F));
          } else if (code < 0x10000) {
            utf8[n++] = static_cast<char>(0xE0 | (code >> 12));
            utf8[n++] = static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            utf8[n++] = static_cast<char>(0x80 | (code & 0x3F));
          } else {
            utf8[n++] = static_cast<char>(0xF0 | (code >> 18));
            utf8[n++] = static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            utf8[n++] = static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            utf8[n++] = static_cast<char>(0x80 | (code & 0x3F));
          }
          luaL_addlstring(&buffer, utf8, n);
          break;
        }
        default: luaL_addchar(&buffer, c); break;
      }
    }
    luaL_pushresult(&buffer);
    if (at >= end) return false;
    ++at;
    return true;
  }
  [[gnu::noinline]] bool number() {
    char text[40];
    size_t n = 0;
    bool whole = true;
    while (at < end && n < sizeof(text) - 1 && (strchr("+-.eE", *at) || (*at >= '0' && *at <= '9'))) {
      if (*at == '.' || *at == 'e' || *at == 'E') whole = false;
      text[n++] = *at++;
    }
    text[n] = '\0';
    char* stop = nullptr;
    if (whole && n < 19) {
      lua_pushinteger(L, strtoll(text, &stop, 10));
    } else {
      lua_pushnumber(L, strtod(text, &stop));
    }
    return n > 0 && stop == text + n;
  }
  bool value(const int depth) {
    space();
    if (at >= end || depth > MAX_DEPTH) return false;
    luaL_checkstack(L, 6, "JSON nested too deeply");
    if (*at == '"') return string();
    if (*at == '{' || *at == '[') {
      const bool object = *at++ == '{';
      const char closing = object ? '}' : ']';
      lua_newtable(L);
      lua_Integer index = 0;
      space();
      if (at < end && *at == closing) {
        ++at;
        return true;
      }
      while (true) {
        if (object) {
          space();
          if (at >= end || *at != '"' || !string()) return false;
          space();
          if (at >= end || *at++ != ':') return false;
        }
        if (!value(depth + 1)) return false;
        if (object) {
          lua_rawset(L, -3);
        } else {
          lua_rawseti(L, -2, ++index);
        }
        space();
        if (at >= end) return false;
        if (*at == ',') {
          ++at;
          continue;
        }
        return *at++ == closing;
      }
    }
    if (word("true")) return lua_pushboolean(L, 1), true;
    if (word("false")) return lua_pushboolean(L, 0), true;
    if (word("null")) return lua_pushnil(L), true;
    return number();
  }
};

[[gnu::noinline]] void appendString(const char* text, const size_t length, std::string& out) {
  out += '"';
  for (size_t i = 0; i < length; ++i) {
    const auto c = static_cast<unsigned char>(text[i]);
    if (c == '"' || c == '\\') {
      out += '\\';
      out += static_cast<char>(c);
    } else if (c < 0x20) {
      char escaped[8];
      snprintf(escaped, sizeof(escaped), "\\u%04x", c);
      out += escaped;
    } else {
      out += static_cast<char>(c);
    }
  }
  out += '"';
}
}  // namespace

bool push(lua_State* L, const char* text, const size_t length) {
  const int top = lua_gettop(L);
  Parser parser{L, text, text + length};
  bool ok = parser.value(0);
  parser.space();
  if (parser.at != parser.end) ok = false;
  if (!ok) lua_settop(L, top);
  return ok;
}

bool append(lua_State* L, int index, std::string& out, const int depth) {
  if (depth > MAX_DEPTH) return false;
  index = lua_absindex(L, index);
  luaL_checkstack(L, 6, "value nested too deeply");
  switch (lua_type(L, index)) {
    case LUA_TNIL: out += "null"; return true;
    case LUA_TBOOLEAN: out += lua_toboolean(L, index) ? "true" : "false"; return true;
    case LUA_TNUMBER: {
      char text[40];
      if (lua_isinteger(L, index)) {
        snprintf(text, sizeof(text), "%lld", static_cast<long long>(lua_tointeger(L, index)));
      } else {
        const double number = lua_tonumber(L, index);
        if (!std::isfinite(number)) return false;
        snprintf(text, sizeof(text), "%.14g", number);
      }
      out += text;
      return true;
    }
    case LUA_TSTRING: {
      size_t length = 0;
      const char* text = lua_tolstring(L, index, &length);
      appendString(text, length, out);
      return true;
    }
    case LUA_TTABLE: break;
    default: return false;
  }
  const auto count = static_cast<lua_Integer>(lua_rawlen(L, index));
  if (count > 0) {
    out += '[';
    for (lua_Integer i = 1; i <= count; ++i) {
      if (i > 1) out += ',';
      lua_rawgeti(L, index, i);
      const bool ok = append(L, -1, out, depth + 1);
      lua_pop(L, 1);
      if (!ok) return false;
    }
    out += ']';
    return true;
  }
  out += '{';
  bool first = true;
  lua_pushnil(L);
  while (lua_next(L, index) != 0) {
    if (lua_type(L, -2) != LUA_TSTRING) {
      lua_pop(L, 2);
      return false;
    }
    if (!first) out += ',';
    first = false;
    size_t length = 0;
    const char* key = lua_tolstring(L, -2, &length);
    appendString(key, length, out);
    out += ':';
    const bool ok = append(L, -1, out, depth + 1);
    lua_pop(L, 1);
    if (!ok) {
      lua_pop(L, 1);
      return false;
    }
  }
  out += '}';
  return true;
}

}  // namespace luajson
