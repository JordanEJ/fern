#include "LuaApp.h"

#include <Arduino.h>
#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cstring>
#include <ctime>

#include "AppStore.h"
#include "LuaJson.h"
#include "components/UITheme.h"
#include "fern/Pager.h"
#include "fern/StatusBar.h"
#include "fontIds.h"
#include "util/TaskWatchdog.h"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

// Lua reports errors with longjmp, which skips C++ destructors. The functions below
// therefore check every argument before they create strings or vectors.

namespace {
constexpr const char* DATA_KEY = "ink.data";
constexpr const char* LOADED_KEY = "ink.loaded";
constexpr int SCREEN_W = 552;
constexpr int LEFT = 48;
constexpr int RIGHT = 504;
constexpr int LIST_TOP = 136;
constexpr int LIST_BOTTOM = 736;        // a list that fits on one page
constexpr int LIST_BOTTOM_PAGED = 682;  // leaves room for the page arrows
constexpr int HOOK_INSTRUCTIONS = 10000;

int fontFor(const char* size) {
  if (strcmp(size, "small") == 0) return SMALL_FONT_ID;
  if (strcmp(size, "label") == 0) return UI_12_FONT_ID;
  if (strcmp(size, "title") == 0) return NOTOSANS_14_FONT_ID;
  if (strcmp(size, "big") == 0) return NOTOSANS_18_FONT_ID;
  return UI_10_FONT_ID;  // "body"
}

// Fields of an optional options table. Raw access: a metatable must not run code here.
void rawField(lua_State* L, const int table, const char* key) {
  lua_pushstring(L, key);
  lua_rawget(L, table);
}

const char* optString(lua_State* L, const int table, const char* key, const char* fallback) {
  if (!lua_istable(L, table)) return fallback;
  rawField(L, table, key);
  // Still referenced by the table, so the pointer outlives the pop.
  const char* value = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : fallback;
  lua_pop(L, 1);
  return value;
}

int optInt(lua_State* L, const int table, const char* key, const int fallback) {
  if (!lua_istable(L, table)) return fallback;
  rawField(L, table, key);
  const int value = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : fallback;
  lua_pop(L, 1);
  return value;
}

bool optBool(lua_State* L, const int table, const char* key) {
  if (!lua_istable(L, table)) return false;
  rawField(L, table, key);
  const bool value = lua_toboolean(L, -1) != 0;
  lua_pop(L, 1);
  return value;
}

int checkInt(lua_State* L, const int index) { return static_cast<int>(luaL_checknumber(L, index)); }

EpdFontFamily::Style styleFor(const bool bold) { return bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR; }

// Text with its capitals centred on centerY, shortened to maxWidth.
int drawLabel(const GfxRenderer& renderer, const int font, int x, const int centerY, const char* text, const int maxWidth,
              const char* align, const bool bold, const bool white) {
  const auto style = styleFor(bold);
  int width = renderer.getTextWidth(font, text, style);
  std::string shortened;
  if (maxWidth > 0 && width > maxWidth) {
    shortened = renderer.truncatedText(font, text, maxWidth, style);
    text = shortened.c_str();
    width = renderer.getTextWidth(font, text, style);
  }
  if (align[0] == 'c') x -= width / 2;
  if (align[0] == 'r') x -= width;
  fern::drawTextOnLine(renderer, font, x, centerY, text, false, bold, !white);
  return width;
}

Color colorFor(const char* name) {
  if (strcmp(name, "white") == 0) return Color::White;
  if (strcmp(name, "gray") == 0) return Color::LightGray;
  if (strcmp(name, "dark") == 0) return Color::DarkGray;
  return Color::Black;
}

int64_t daysFromCivil(int64_t year, const unsigned month, const unsigned day) {
  year -= month <= 2;
  const int64_t era = (year >= 0 ? year : year - 399) / 400;
  const auto yearOfEra = static_cast<unsigned>(year - era * 400);
  const unsigned dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return era * 146097 + static_cast<int64_t>(dayOfEra) - 719468;
}
}  // namespace

LuaApp::~LuaApp() {
  net.stop();
  if (L) lua_close(L);
}

LuaApp& LuaApp::self(lua_State* state) { return **static_cast<LuaApp**>(lua_getextraspace(state)); }

void LuaApp::watchdog(lua_State* state, lua_Debug*) {
  resetTaskWatchdogIfSubscribed();
  if (millis() - self(state).callStarted <= CALL_LIMIT_MS) return;
  // From here on every instruction fails, so a script cannot swallow this with pcall.
  lua_sethook(state, &LuaApp::watchdog, LUA_MASKCOUNT, 1);
  luaL_error(state, "took longer than %d seconds", static_cast<int>(CALL_LIMIT_MS / 1000));
}

int LuaApp::traceback(lua_State* state) {
  const char* message = luaL_tolstring(state, 1, nullptr);
  luaL_traceback(state, state, nullptr, 1);
  LOG_ERR("APP", "%s\n%s", message, lua_tostring(state, -1));
  lua_pop(state, 1);
  return 1;
}

template <typename Body>
bool LuaApp::protect(Body body) {
  struct Frame {
    Body& body;
    bool ok;
  } frame{body, false};
  const int top = lua_gettop(L);
  // Neither push allocates.
  lua_pushcfunction(L, +[](lua_State* state) -> int {
    auto* inner = static_cast<Frame*>(lua_touserdata(state, 1));
    lua_settop(state, 0);
    inner->ok = inner->body();
    return 0;
  });
  lua_pushlightuserdata(L, &frame);
  if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
    const char* message = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : nullptr;
    faultText = message ? message : "Unknown error";
    frame.ok = false;
  }
  lua_settop(L, top);
  return frame.ok;
}

bool LuaApp::start() {
  if (!arena.init(MEMORY_BYTES)) {
    faultText = "Not enough memory";
    return false;
  }
  L = lua_newstate(&AppArena::luaAlloc, &arena);
  if (!L) {
    faultText = "Not enough memory";
    return false;
  }
  *static_cast<LuaApp**>(lua_getextraspace(L)) = this;

  // Everything that can run out of memory happens inside a protected call.
  const lua_CFunction setUp = [](lua_State* state) -> int {
    luaL_requiref(state, "_G", luaopen_base, 1);
    luaL_requiref(state, LUA_TABLIBNAME, luaopen_table, 1);
    luaL_requiref(state, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(state, LUA_MATHLIBNAME, luaopen_math, 1);
    luaL_requiref(state, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    luaL_requiref(state, LUA_COLIBNAME, luaopen_coroutine, 1);
    lua_settop(state, 0);
    // No file access, and no compiled chunks: crafted bytecode can break out of the VM.
    for (const char* name : {"dofile", "loadfile", "load"}) {
      lua_pushnil(state);
      lua_setglobal(state, name);
    }
    lua_getglobal(state, LUA_STRLIBNAME);
    lua_pushnil(state);
    lua_setfield(state, -2, "dump");
    lua_register(state, "require", &LuaApp::lRequire);
    lua_register(state, "print", &LuaApp::lLog);

    static constexpr luaL_Reg FUNCTIONS[] = {
        {"text", &LuaApp::lText},     {"textWidth", &LuaApp::lTextWidth},
        {"paragraph", &LuaApp::lParagraph},
        {"line", &LuaApp::lLine},     {"rect", &LuaApp::lRect},
        {"circle", &LuaApp::lCircle}, {"image", &LuaApp::lImage},
        {"header", &LuaApp::lHeader}, {"button", &LuaApp::lButton},
        {"list", &LuaApp::lList},     {"pager", &LuaApp::lPager},
        {"redraw", &LuaApp::lRedraw}, {"refresh", &LuaApp::lRefresh},
        {"get", &LuaApp::lGet},       {"json", &LuaApp::lJson},
        {"toJson", &LuaApp::lToJson}, {"load", &LuaApp::lLoad},
        {"save", &LuaApp::lSave},     {"asset", &LuaApp::lAsset},
        {"prompt", &LuaApp::lPrompt}, {"menu", &LuaApp::lMenu},
        {"after", &LuaApp::lAfter},   {"every", &LuaApp::lEvery},
        {"cancel", &LuaApp::lCancel}, {"date", &LuaApp::lDate},
        {"millis", &LuaApp::lMillis}, {"awake", &LuaApp::lAwake},
        {"blink", &LuaApp::lBlink},   {"exit", &LuaApp::lExit},     {"log", &LuaApp::lLog},
        {"wifi", &LuaApp::lWifi},
        {nullptr, nullptr},
    };
    luaL_newlib(state, FUNCTIONS);
    for (const auto& [name, value] :
         {std::pair{"width", SCREEN_W}, {"height", 768}, {"left", LEFT}, {"right", RIGHT}}) {
      lua_pushinteger(state, value);
      lua_setfield(state, -2, name);
    }
    lua_setglobal(state, "ink");
    lua_newtable(state);
    lua_setfield(state, LUA_REGISTRYINDEX, LOADED_KEY);
    lua_newtable(state);
    lua_setfield(state, LUA_REGISTRYINDEX, DATA_KEY);
    lua_sethook(state, &LuaApp::watchdog, LUA_MASKCOUNT, HOOK_INSTRUCTIONS);
    return 0;
  };
  lua_pushcfunction(L, setUp);
  if (!call(0)) return false;

  if (manifest.storage) {
    std::string text;
    const std::string path = appstore::dataPath(manifest);
    if (Storage.exists(path.c_str()) && Storage.readFileToString("APPS", path, MAX_DATA_BYTES, text)) {
      const bool loaded = protect([&] {
        if (!luajson::push(L, text.data(), text.size()) || !lua_istable(L, -1)) return false;
        lua_setfield(L, LUA_REGISTRYINDEX, DATA_KEY);
        return true;
      });
      if (!loaded) LOG_ERR("APPS", "%s: saved data is unreadable", manifest.id.c_str());
      faultText.clear();
    }
  }
  // luaL_loadbufferx, which needs the memory, protects itself.
  if (!loadScript(manifest.entry)) {
    faultText = lua_tostring(L, -1) ? lua_tostring(L, -1) : "Could not load the app";
    return false;
  }
  if (!call(0)) return false;
  return protect([this] {
    if (pushHandler("hold")) {
      lua_pop(L, 1);
      holds = true;
    }
    return callHandler("init", 0);
  });
}

// Leaves the compiled script on the stack, or an error message.
bool LuaApp::loadScript(const std::string& file) {
  const std::string path = manifest.filePath(file);
  std::string source;
  if (path.empty() || !Storage.readFileToString("APPS", path, 256 * 1024, source)) {
    lua_pushfstring(L, "cannot read %s", file.c_str());
    return false;
  }
  const std::string chunk = "@" + file;
  return luaL_loadbufferx(L, source.data(), source.size(), chunk.c_str(), "t") == LUA_OK;
}

bool LuaApp::call(const int nargs, bool* handled) {
  const int base = lua_gettop(L) - nargs;
  lua_pushcfunction(L, &LuaApp::traceback);
  lua_insert(L, base);
  callStarted = millis();
  if (lua_pcall(L, nargs, 1, base) != LUA_OK) {
    const char* message = lua_tostring(L, -1);
    faultText = message ? message : "Unknown error";
    lua_settop(L, base - 1);
    return false;
  }
  if (handled) *handled = lua_toboolean(L, -1) != 0;
  if (!drawing && !(lua_isboolean(L, -1) && !lua_toboolean(L, -1))) redraw = true;
  lua_settop(L, base - 1);
  return true;
}

bool LuaApp::pushHandler(const char* name) {
  if (lua_getglobal(L, "ink") != LUA_TTABLE) {
    lua_pop(L, 1);
    return false;
  }
  lua_pushstring(L, name);
  lua_rawget(L, -2);
  lua_remove(L, -2);
  if (lua_isfunction(L, -1)) return true;
  lua_pop(L, 1);
  return false;
}

bool LuaApp::callHandler(const char* name, const int nargs, bool* handled) {
  if (!pushHandler(name)) {
    lua_pop(L, nargs);
    return true;
  }
  lua_insert(L, -(nargs + 1));
  return call(nargs, handled);
}

bool LuaApp::handle(const AppEvent& event) {
  return protect([&] { return dispatch(event); });
}

bool LuaApp::dispatch(const AppEvent& event) {
  switch (event.type) {
    case AppEvent::Type::Tap:
    case AppEvent::Type::Hold: {
      for (auto region = regions.rbegin(); region != regions.rend(); ++region) {
        if (event.x < region->x || event.x >= region->x + region->w || event.y < region->y ||
            event.y >= region->y + region->h) {
          continue;
        }
        if (region->callback == 0) return turnPage(region->argument);
        lua_rawgeti(L, LUA_REGISTRYINDEX, region->callback);
        lua_pushinteger(L, region->argument);
        return call(1);
      }
      lua_pushinteger(L, event.x);
      lua_pushinteger(L, event.y);
      return callHandler(event.type == AppEvent::Type::Hold ? "hold" : "tap", 2);
    }
    case AppEvent::Type::Swipe:
    case AppEvent::Type::Key: {
      if (pager.shown && event.text != "confirm") {
        return turnPage(event.text == "up" || event.text == "left" || event.text == "next" ? 1 : -1);
      }
      lua_pushlstring(L, event.text.data(), event.text.size());
      return callHandler(event.type == AppEvent::Type::Swipe ? "swipe" : "key", 1);
    }
    case AppEvent::Type::Back: {
      bool handled = false;
      if (!callHandler("back", 0, &handled)) return false;
      if (!handled) request.type = AppRequest::Type::Exit;
      return true;
    }
    case AppEvent::Type::Net: {
      if (const auto piece = partCallbacks.find(event.x); piece != partCallbacks.end()) {
        if (event.part) {
          lua_rawgeti(L, LUA_REGISTRYINDEX, piece->second);
          lua_pushlstring(L, event.text.data(), event.text.size());
          return call(1);
        }
        luaL_unref(L, LUA_REGISTRYINDEX, piece->second);
        partCallbacks.erase(piece);
      }
      const auto found = netCallbacks.find(event.x);
      if (found == netCallbacks.end()) return true;
      lua_rawgeti(L, LUA_REGISTRYINDEX, found->second);
      luaL_unref(L, LUA_REGISTRYINDEX, found->second);
      netCallbacks.erase(found);
      if (event.x < 0) {  // ink.wifi(true, ...)
        lua_pushboolean(L, event.y > 0);
        return call(1);
      }
      if (event.y > 0) {
        lua_pushinteger(L, event.y);
      } else {
        lua_pushnil(L);
      }
      lua_pushlstring(L, event.text.data(), event.text.size());
      return call(2);
    }
    case AppEvent::Type::Answer: {
      lua_rawgeti(L, LUA_REGISTRYINDEX, event.x);
      luaL_unref(L, LUA_REGISTRYINDEX, event.x);
      if (event.typed) {
        lua_pushlstring(L, event.text.data(), event.text.size());
      } else if (event.y > 0) {
        lua_pushinteger(L, event.y);
      } else {
        lua_pushnil(L);
      }
      return call(1);
    }
  }
  return true;
}

bool LuaApp::turnPage(const int delta) {
  const int page = pager.page + delta;
  if (!pager.shown || page < 1 || page > pager.pages) return true;
  if (!pager.list.empty()) listPages[pager.list] = page;
  if (pager.callback == 0) {
    redraw = true;
    return true;
  }
  lua_rawgeti(L, LUA_REGISTRYINDEX, pager.callback);
  lua_pushinteger(L, page);
  return call(1);
}

bool LuaApp::draw() {
  redraw = false;
  regions.clear();
  pager = Pager{};
  for (const int reference : drawCallbacks) luaL_unref(L, LUA_REGISTRYINDEX, reference);
  drawCallbacks.clear();
  drawing = true;
  const bool ok = protect([this] { return callHandler("draw", 0); });
  drawing = false;
  if (ok && pager.shown) drawPager();
  return ok;
}

void LuaApp::drawPager() {
  fern::drawPager(renderer, pager.page, pager.pages);
  for (const int step : {-1, 1}) {
    const Rect area = fern::pagerArrow(step);
    if (fern::pagerStep(pager.page, pager.pages, area.x + area.width / 2, area.y + area.height / 2) != 0)
      regions.push_back({area.x, area.y, area.width, area.height, 0, step});
  }
}

bool LuaApp::takeFullRefresh() { return std::exchange(fullRefresh, false); }

AppRequest LuaApp::takeRequest() { return std::exchange(request, AppRequest{}); }

bool LuaApp::pollNet(AppEvent& out) {
  AppNet::Result result;
  if (!net.poll(result)) return false;
  out = AppEvent{};
  out.type = AppEvent::Type::Net;
  out.x = result.id;
  out.y = result.status;
  out.part = result.part;
  out.text = std::move(result.body);
  return true;
}

// --- timers ------------------------------------------------------------------

bool LuaApp::timerDue() const {
  const uint32_t due = nextTimer.load();
  return due != 0 && static_cast<int32_t>(millis() - due) >= 0;
}

void LuaApp::scheduleTimers() {
  uint32_t next = 0;
  for (const auto& timer : timers) {
    if (next == 0 || static_cast<int32_t>(timer.due - next) < 0) next = timer.due == 0 ? 1 : timer.due;
  }
  nextTimer = next;
}

bool LuaApp::runTimers() {
  const uint32_t now = millis();
  // Handlers may add and cancel timers, so look each due one up by id.
  std::vector<int> due;
  for (const auto& timer : timers) {
    if (static_cast<int32_t>(now - timer.due) >= 0) due.push_back(timer.id);
  }
  for (const int id : due) {
    const auto timer = std::find_if(timers.begin(), timers.end(), [id](const Timer& t) { return t.id == id; });
    if (timer == timers.end()) continue;
    lua_rawgeti(L, LUA_REGISTRYINDEX, timer->callback);
    if (timer->period > 0) {
      timer->due = now + timer->period;
    } else {
      luaL_unref(L, LUA_REGISTRYINDEX, timer->callback);
      timers.erase(timer);
    }
    if (!call(0)) return false;
  }
  scheduleTimers();
  return true;
}

int LuaApp::addTimer(lua_State* state, const bool repeat) {
  const auto delayMs = static_cast<uint32_t>(std::clamp<lua_Integer>(luaL_checkinteger(state, 1), 200, 86400000));
  luaL_checktype(state, 2, LUA_TFUNCTION);
  if (timers.size() >= MAX_TIMERS) return luaL_error(state, "too many timers");
  lua_pushvalue(state, 2);
  const int callback = luaL_ref(state, LUA_REGISTRYINDEX);
  const int id = nextTimerId++;
  timers.push_back({id, callback, millis() + delayMs, repeat ? delayMs : 0});
  scheduleTimers();
  lua_pushinteger(state, id);
  return 1;
}

int LuaApp::lAfter(lua_State* state) { return self(state).addTimer(state, false); }
int LuaApp::lEvery(lua_State* state) { return self(state).addTimer(state, true); }

int LuaApp::lCancel(lua_State* state) {
  LuaApp& app = self(state);
  const auto id = static_cast<int>(luaL_optinteger(state, 1, 0));
  const auto timer = std::find_if(app.timers.begin(), app.timers.end(), [id](const Timer& t) { return t.id == id; });
  if (timer != app.timers.end()) {
    luaL_unref(state, LUA_REGISTRYINDEX, timer->callback);
    app.timers.erase(timer);
    app.scheduleTimers();
  }
  return 0;
}

// --- drawing -----------------------------------------------------------------

bool LuaApp::addRegion(const Region& region) {
  if (regions.size() >= MAX_REGIONS) return false;
  regions.push_back(region);
  return true;
}

int LuaApp::keepCallback(lua_State* state, const int index) {
  lua_pushvalue(state, index);
  const int reference = luaL_ref(state, LUA_REGISTRYINDEX);
  drawCallbacks.push_back(reference);
  return reference;
}

int LuaApp::lText(lua_State* state) {
  const int x = checkInt(state, 1);
  const int y = checkInt(state, 2);
  const char* text = luaL_checkstring(state, 3);
  const int width = drawLabel(self(state).renderer, fontFor(optString(state, 4, "size", "body")), x, y, text,
                              optInt(state, 4, "width", 0), optString(state, 4, "align", "left"),
                              optBool(state, 4, "bold"), optBool(state, 4, "white"));
  lua_pushinteger(state, width);
  return 1;
}

int LuaApp::lTextWidth(lua_State* state) {
  const char* text = luaL_checkstring(state, 1);
  lua_pushinteger(state, self(state).renderer.getTextWidth(fontFor(optString(state, 2, "size", "body")), text,
                                                           styleFor(optBool(state, 2, "bold"))));
  return 1;
}

int LuaApp::lParagraph(lua_State* state) {
  const int x = checkInt(state, 1);
  int y = checkInt(state, 2);
  const int width = checkInt(state, 3);
  const char* text = luaL_checkstring(state, 4);
  const int font = fontFor(optString(state, 5, "size", "body"));
  const int lines = std::clamp(optInt(state, 5, "lines", 20), 1, 40);
  const auto style = styleFor(optBool(state, 5, "bold"));
  LuaApp& app = self(state);
  const int lineHeight = app.renderer.getLineHeight(font);
  for (const auto& line : app.renderer.wrappedText(font, text, width, lines, style)) {
    app.renderer.drawText(font, x, y, line.c_str(), true, style);
    y += lineHeight;
  }
  lua_pushinteger(state, y);
  return 1;
}

int LuaApp::lLine(lua_State* state) {
  const int x1 = checkInt(state, 1);
  const int y1 = checkInt(state, 2);
  const int x2 = checkInt(state, 3);
  const int y2 = checkInt(state, 4);
  self(state).renderer.drawLine(x1, y1, x2, y2, std::clamp(static_cast<int>(luaL_optinteger(state, 5, 1)), 1, 20), true);
  return 0;
}

int LuaApp::lRect(lua_State* state) {
  const int x = checkInt(state, 1);
  const int y = checkInt(state, 2);
  const int w = checkInt(state, 3);
  const int h = checkInt(state, 4);
  if (w <= 0 || h <= 0) return 0;
  const char* fill = optString(state, 5, "fill", nullptr);
  const int radius = std::clamp(optInt(state, 5, "radius", 0), 0, std::min(w, h) / 2);
  const int line = std::clamp(optInt(state, 5, "line", fill ? 0 : 2), 0, 20);
  const GfxRenderer& renderer = self(state).renderer;
  const bool topOnly = std::strcmp(optString(state, 5, "corners", "all"), "top") == 0;
  if (fill && radius > 0) {
    renderer.fillRoundedRect(x, y, w, h, radius, true, true, !topOnly, !topOnly, colorFor(fill));
  } else if (fill) {
    renderer.fillRectDither(x, y, w, h, colorFor(fill));
  }
  if (line > 0 && radius > 0) renderer.drawRoundedRect(x, y, w, h, line, radius, true);
  if (line > 0 && radius == 0) renderer.drawRect(x, y, w, h, line, true);
  return 0;
}

int LuaApp::lCircle(lua_State* state) {
  const int cx = checkInt(state, 1);
  const int cy = checkInt(state, 2);
  const int r = checkInt(state, 3);
  if (r <= 0) return 0;
  const char* fill = optString(state, 4, "fill", nullptr);
  const int line = std::clamp(optInt(state, 4, "line", fill ? 0 : 2), 0, 20);
  const GfxRenderer& renderer = self(state).renderer;
  if (fill) renderer.fillRoundedRect(cx - r, cy - r, 2 * r, 2 * r, r, colorFor(fill));
  if (line > 0) renderer.drawRoundedRect(cx - r, cy - r, 2 * r, 2 * r, line, r, true);
  return 0;
}

int LuaApp::lImage(lua_State* state) {
  const char* file = luaL_checkstring(state, 1);
  const int x = checkInt(state, 2);
  const int y = checkInt(state, 3);
  const auto maxWidth = static_cast<int>(luaL_optinteger(state, 4, SCREEN_W));
  const auto maxHeight = static_cast<int>(luaL_optinteger(state, 5, 768));
  LuaApp& app = self(state);
  bool ok = false;
  {
    const std::string path = app.manifest.filePath(file);
    HalFile handle;
    if (!path.empty() && Storage.openFileForRead("APPS", path, handle)) {
      Bitmap bitmap(handle);
      ok = bitmap.parseHeaders() == BmpReaderError::Ok &&
           (bitmap.is1Bit() ? app.renderer.drawBitmap1Bit(bitmap, x, y, maxWidth, maxHeight)
                            : app.renderer.drawBitmap(bitmap, x, y, maxWidth, maxHeight));
    }
  }
  lua_pushboolean(state, ok);
  return 1;
}

int LuaApp::lHeader(lua_State* state) {
  const char* title = luaL_checkstring(state, 1);
  const char* note = luaL_optstring(state, 2, nullptr);
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(self(state).renderer, Rect{0, metrics.topPadding, SCREEN_W, metrics.headerHeight}, title, note);
  return 0;
}

int LuaApp::lButton(lua_State* state) {
  luaL_checktype(state, 1, LUA_TTABLE);
  const int x = optInt(state, 1, "x", 40);
  const int y = optInt(state, 1, "y", 0);
  const int w = optInt(state, 1, "w", 472);
  const int h = optInt(state, 1, "h", 54);
  const bool dark = optBool(state, 1, "dark");
  LuaApp& app = self(state);
  if (dark) {
    app.renderer.fillRoundedRect(x, y, w, h, 13, Color::Black);
  } else {
    app.renderer.drawRoundedRect(x, y, w, h, 2, 13, true);
  }
  drawLabel(app.renderer, fontFor(optString(state, 1, "size", "label")), x + w / 2, y + h / 2,
            optString(state, 1, "label", ""), w - 20, "center", dark, dark);
  lua_getfield(state, 1, "onTap");
  if (lua_isfunction(state, -1)) {
    app.addRegion({x, y, w, h, app.keepCallback(state, lua_gettop(state)), optInt(state, 1, "value", 0)});
  }
  return 0;
}

int LuaApp::lList(lua_State* state) {
  luaL_checktype(state, 1, LUA_TTABLE);
  LuaApp& app = self(state);
  const int top = optInt(state, 1, "y", LIST_TOP);
  const int rowHeight = std::clamp(optInt(state, 1, "row", 72), 40, 200);
  lua_settop(state, 1);
  lua_getfield(state, 1, "items");  // 2
  lua_getfield(state, 1, "item");   // 3: function(index), for lists read a page at a time
  lua_getfield(state, 1, "onTap");  // 4
  const bool fromTable = lua_istable(state, 2);
  if (!fromTable && !lua_isfunction(state, 3)) return luaL_error(state, "list needs items, or count and item");
  const int count = fromTable ? static_cast<int>(lua_rawlen(state, 2)) : std::max(0, optInt(state, 1, "count", 0));

  int perPage = std::max(1, (optInt(state, 1, "bottom", LIST_BOTTOM) - top) / rowHeight);
  if (count > perPage) {
    perPage = std::max(1, (std::min(optInt(state, 1, "bottom", LIST_BOTTOM), LIST_BOTTOM_PAGED) - top) / rowHeight);
  }
  const int pages = std::max(1, (count + perPage - 1) / perPage);
  const char* id = optString(state, 1, "id", "list");
  int page = 1;
  {
    int& remembered = app.listPages[id];
    remembered = std::clamp(remembered, 1, pages);
    page = remembered;
    if (pages > 1) {
      app.pager.shown = true;
      app.pager.list = id;
      app.pager.page = page;
      app.pager.pages = pages;
      app.pager.callback = 0;
    }
  }
  const int first = (page - 1) * perPage + 1;
  const int last = std::min(count, first + perPage - 1);
  const int callback = lua_isfunction(state, 4) ? app.keepCallback(state, 4) : 0;

  for (int index = first; index <= last; ++index) {
    lua_settop(state, 4);
    if (fromTable) {
      lua_rawgeti(state, 2, index);
    } else {
      lua_pushvalue(state, 3);
      lua_pushinteger(state, index);
      lua_call(state, 1, 1);
    }
    const int y = top + (index - first) * rowHeight;
    const int cy = y + rowHeight / 2;
    const int item = 5;
    const bool isTable = lua_istable(state, item);
    const char* label = isTable ? optString(state, item, "label", "") : luaL_optstring(state, item, "");
    const char* sub = optString(state, item, "sub", nullptr);
    const char* value = optString(state, item, "value", nullptr);
    int x = LEFT;
    int right = RIGHT;
    if (isTable && lua_getfield(state, item, "check") == LUA_TBOOLEAN) {
      const bool checked = lua_toboolean(state, -1) != 0;
      if (checked) {
        app.renderer.fillRoundedRect(x, cy - 14, 28, 28, 7, Color::Black);
        for (int i = -1; i <= 1; ++i) {
          app.renderer.drawLine(x + 7, cy + i, x + 12, cy + 5 + i, false);
          app.renderer.drawLine(x + 12, cy + 5 + i, x + 21, cy - 5 + i, false);
        }
      } else {
        app.renderer.drawRoundedRect(x, cy - 14, 28, 28, 2, 7, true);
      }
      x += 44;
    }
    if (optBool(state, item, "arrow")) {
      fern::drawChevron(app.renderer, right - 8, cy, 1);
      right -= 34;
    }
    if (value) right -= drawLabel(app.renderer, UI_10_FONT_ID, right, cy, value, 200, "right", false, false) + 16;
    if (sub) {
      drawLabel(app.renderer, UI_12_FONT_ID, x, cy - 14, label, right - x, "left", true, false);
      drawLabel(app.renderer, UI_10_FONT_ID, x, cy + 16, sub, right - x, "left", false, false);
    } else {
      drawLabel(app.renderer, UI_12_FONT_ID, x, cy, label, right - x, "left", false, false);
    }
    if (index < last) app.renderer.drawLine(LEFT, y + rowHeight - 1, RIGHT, y + rowHeight - 1, true);
    if (callback) app.addRegion({0, y, SCREEN_W, rowHeight, callback, index});
  }
  lua_pushinteger(state, first);
  lua_pushinteger(state, last);
  return 2;
}

int LuaApp::lPager(lua_State* state) {
  const int page = checkInt(state, 1);
  const int pages = checkInt(state, 2);
  luaL_checktype(state, 3, LUA_TFUNCTION);
  if (pages <= 1) return 0;
  LuaApp& app = self(state);
  app.pager.shown = true;
  app.pager.list.clear();
  app.pager.pages = pages;
  app.pager.page = std::clamp(page, 1, pages);
  app.pager.callback = app.keepCallback(state, 3);
  return 0;
}

int LuaApp::lRedraw(lua_State* state) {
  self(state).redraw = true;
  return 0;
}

int LuaApp::lRefresh(lua_State* state) {
  self(state).redraw = true;
  self(state).fullRefresh = true;
  return 0;
}

// --- web and data ------------------------------------------------------------

// ink.get(url, [headers,] function(status, body) end [, function(piece) end])
int LuaApp::lGet(lua_State* state) {
  const char* url = luaL_checkstring(state, 1);
  const int callback = lua_isfunction(state, 2) ? 2 : 3;
  luaL_checktype(state, callback, LUA_TFUNCTION);
  const bool inParts = lua_isfunction(state, callback + 1);
  LuaApp& app = self(state);
  if (!app.manifest.allowsUrl(url)) return luaL_error(state, "%s is not a site listed in app.json", url);
  int id = 0;
  bool badHeader = false;
  {
    AppNet::Headers headers;
    if (callback == 3 && lua_istable(state, 2)) {
      lua_pushnil(state);
      while (lua_next(state, 2) != 0) {
        if (lua_type(state, -2) == LUA_TSTRING && lua_type(state, -1) == LUA_TSTRING) {
          std::string name = lua_tostring(state, -2);
          std::string value = lua_tostring(state, -1);
          // A line break would let the script add its own request lines.
          for (const std::string* part : {&name, &value}) {
            if (std::any_of(part->begin(), part->end(), [](const char c) { return static_cast<unsigned char>(c) < 0x20; }))
              badHeader = true;
          }
          headers.emplace_back(std::move(name), std::move(value));
        }
        lua_pop(state, 1);
      }
    }
    if (!badHeader) id = app.net.get(url, std::move(headers), inParts);
  }
  if (badHeader) return luaL_error(state, "headers cannot hold line breaks");
  if (id != 0) {
    lua_pushvalue(state, callback);
    app.netCallbacks[id] = luaL_ref(state, LUA_REGISTRYINDEX);
    if (inParts) {
      lua_pushvalue(state, callback + 1);
      app.partCallbacks[id] = luaL_ref(state, LUA_REGISTRYINDEX);
    }
  }
  lua_pushboolean(state, id != 0);
  return 1;
}

int LuaApp::lWifi(lua_State* state) {
  luaL_checktype(state, 1, LUA_TBOOLEAN);
  const bool hasCallback = !lua_isnoneornil(state, 2);
  if (hasCallback) luaL_checktype(state, 2, LUA_TFUNCTION);
  LuaApp& app = self(state);
  if (app.manifest.sites.empty()) return luaL_error(state, "app.json does not ask for network");
  if (!lua_toboolean(state, 1)) {
    app.net.release();
    return 0;
  }
  const int id = app.net.connect();
  if (id != 0 && hasCallback) {
    lua_pushvalue(state, 2);
    app.netCallbacks[id] = luaL_ref(state, LUA_REGISTRYINDEX);
  }
  lua_pushboolean(state, id != 0);
  return 1;
}

int LuaApp::lJson(lua_State* state) {
  size_t length = 0;
  const char* text = luaL_checklstring(state, 1, &length);
  if (luajson::push(state, text, length)) return 1;
  lua_pushnil(state);
  lua_pushliteral(state, "not valid JSON");
  return 2;
}

int LuaApp::lToJson(lua_State* state) {
  luaL_checkany(state, 1);
  bool ok = false;
  {
    std::string out;
    ok = luajson::append(state, 1, out);
    if (ok) lua_pushlstring(state, out.data(), out.size());
  }
  return ok ? 1 : luaL_error(state, "value cannot be written as JSON");
}

int LuaApp::lLoad(lua_State* state) {
  luaL_checkstring(state, 1);
  lua_getfield(state, LUA_REGISTRYINDEX, DATA_KEY);
  lua_pushvalue(state, 1);
  lua_rawget(state, -2);
  return 1;
}

int LuaApp::lSave(lua_State* state) {
  luaL_checkstring(state, 1);
  lua_settop(state, 2);
  LuaApp& app = self(state);
  if (!app.manifest.storage) return luaL_error(state, "app.json does not ask for storage");
  lua_getfield(state, LUA_REGISTRYINDEX, DATA_KEY);
  lua_pushvalue(state, 1);
  lua_pushvalue(state, 2);
  lua_rawset(state, 3);
  bool ok = false;
  {
    std::string out;
    if (luajson::append(state, 3, out) && out.size() <= MAX_DATA_BYTES) {
      const std::string path = appstore::dataPath(app.manifest);
      const std::string temporary = path + ".tmp";
      Storage.mkdir("/.crosspoint/appdata");
      ok = Storage.writeFile(temporary.c_str(), String(out.c_str())) &&
           Storage.replaceFile(temporary.c_str(), path.c_str());
      if (!ok) LOG_ERR("APPS", "%s: could not save its data", app.manifest.id.c_str());
    }
  }
  lua_pushboolean(state, ok);
  return 1;
}

int LuaApp::lAsset(lua_State* state) {
  const char* file = luaL_checkstring(state, 1);
  bool ok = false;
  {
    const std::string path = self(state).manifest.filePath(file);
    std::string content;
    ok = !path.empty() && Storage.exists(path.c_str()) &&
         Storage.readFileToString("APPS", path, MAX_DATA_BYTES, content);
    if (ok) lua_pushlstring(state, content.data(), content.size());
  }
  if (!ok) lua_pushnil(state);
  return 1;
}

int LuaApp::lRequire(lua_State* state) {
  const char* name = luaL_checkstring(state, 1);
  lua_settop(state, 1);
  lua_getfield(state, LUA_REGISTRYINDEX, LOADED_KEY);
  if (lua_getfield(state, 2, name) != LUA_TNIL) return 1;
  lua_pop(state, 1);
  bool ok = false;
  {
    std::string file = name;
    std::replace(file.begin(), file.end(), '.', '/');
    // loadScript() works on the main state; hand the result over when called from a coroutine.
    LuaApp& app = self(state);
    ok = app.loadScript(file + ".lua");
    if (app.L != state) lua_xmove(app.L, state, 1);
  }
  if (!ok) return lua_error(state);
  lua_call(state, 0, 1);
  if (lua_isnil(state, -1)) {
    lua_pop(state, 1);
    lua_pushboolean(state, 1);
  }
  lua_pushvalue(state, -1);
  lua_setfield(state, 2, name);
  return 1;
}

// --- asking the user, time, the rest -----------------------------------------

// ink.prompt(title, text, function(text) end): the keyboard. nil when cancelled.
int LuaApp::lPrompt(lua_State* state) {
  const char* title = luaL_checkstring(state, 1);
  const char* text = luaL_optstring(state, 2, "");
  luaL_checktype(state, 3, LUA_TFUNCTION);
  lua_settop(state, 3);
  LuaApp& app = self(state);
  app.request.callback = luaL_ref(state, LUA_REGISTRYINDEX);
  app.request.type = AppRequest::Type::Prompt;
  app.request.title = title;
  app.request.text = text;
  return 0;
}

// ink.menu(title, {"one", "two"}, function(index) end). Not called when dismissed.
int LuaApp::lMenu(lua_State* state) {
  const char* title = luaL_checkstring(state, 1);
  luaL_checktype(state, 2, LUA_TTABLE);
  luaL_checktype(state, 3, LUA_TFUNCTION);
  lua_settop(state, 3);
  LuaApp& app = self(state);
  app.request.callback = luaL_ref(state, LUA_REGISTRYINDEX);
  app.request.type = AppRequest::Type::Menu;
  app.request.title = title;
  app.request.options.clear();
  const auto count = std::min<size_t>(lua_rawlen(state, 2), 64);
  for (size_t i = 1; i <= count; ++i) {
    lua_rawgeti(state, 2, static_cast<lua_Integer>(i));
    const char* option = lua_tostring(state, -1);
    app.request.options.emplace_back(option ? option : "");
    lua_pop(state, 1);
  }
  return 0;
}

// ink.date([t]): the local date and time, or that of t, in seconds since 1970 in local time.
// ink.date{year=, month=, day=} works too; out-of-range days roll over.
int LuaApp::lDate(lua_State* state) {
  const auto secondsOf = [](const struct tm& parts) {
    return daysFromCivil(parts.tm_year + 1900, static_cast<unsigned>(parts.tm_mon + 1),
                         static_cast<unsigned>(parts.tm_mday)) *
               86400 +
           parts.tm_hour * 3600 + parts.tm_min * 60 + parts.tm_sec;
  };
  int64_t seconds = 0;
  if (lua_istable(state, 1)) {
    lua_getfield(state, 1, "utc");
    if (lua_isnumber(state, -1)) {
      const auto moment = static_cast<time_t>(lua_tonumber(state, -1));
      struct tm local = {};
      localtime_r(&moment, &local);
      seconds = secondsOf(local);
    } else {
      seconds = daysFromCivil(optInt(state, 1, "year", 1970),
                              static_cast<unsigned>(std::clamp(optInt(state, 1, "month", 1), 1, 12)), 1) *
                86400;
      seconds += (static_cast<int64_t>(optInt(state, 1, "day", 1)) - 1) * 86400;
      seconds += optInt(state, 1, "hour", 0) * 3600 + optInt(state, 1, "min", 0) * 60 + optInt(state, 1, "sec", 0);
    }
  } else if (!lua_isnoneornil(state, 1)) {
    seconds = static_cast<int64_t>(luaL_checknumber(state, 1));
  } else {
    struct tm local = {};
    if (!halClock.localTime(local)) {
      const time_t now = time(nullptr);
      localtime_r(&now, &local);
    }
    seconds = secondsOf(local);
  }
  const auto moment = static_cast<time_t>(seconds);
  struct tm parts = {};
  gmtime_r(&moment, &parts);
  lua_createtable(state, 0, 8);
  for (const auto& [name, value] : {std::pair<const char*, int64_t>{"year", parts.tm_year + 1900},
                                    {"month", parts.tm_mon + 1},
                                    {"day", parts.tm_mday},
                                    {"hour", parts.tm_hour},
                                    {"min", parts.tm_min},
                                    {"sec", parts.tm_sec},
                                    {"weekday", parts.tm_wday == 0 ? 7 : parts.tm_wday},  // 1 = Monday
                                    {"t", seconds}}) {
    lua_pushinteger(state, static_cast<lua_Integer>(value));
    lua_setfield(state, -2, name);
  }
  return 1;
}

int LuaApp::lMillis(lua_State* state) {
  lua_pushinteger(state, static_cast<lua_Integer>(millis()));
  return 1;
}

int LuaApp::lAwake(lua_State* state) {
  LuaApp& app = self(state);
  if (!app.manifest.keepAwake) return luaL_error(state, "app.json does not ask for keepAwake");
  app.awake = lua_toboolean(state, 1) != 0;
  return 0;
}

// ink.blink([times]): flashes the front light, the only signal a reader without sound has.
int LuaApp::lBlink(lua_State* state) {
  self(state).blinks = static_cast<int>(std::clamp<lua_Integer>(luaL_optinteger(state, 1, 3), 1, 10));
  return 0;
}

int LuaApp::lExit(lua_State* state) {
  self(state).request.type = AppRequest::Type::Exit;
  return 0;
}

int LuaApp::lLog(lua_State* state) {
  const char* text = luaL_tolstring(state, 1, nullptr);
  LOG_INF("APP", "%s: %s", self(state).manifest.id.c_str(), text);
  return 0;
}
