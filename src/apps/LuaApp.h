#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "AppArena.h"
#include "AppManifest.h"
#include "AppNet.h"

class GfxRenderer;
struct lua_State;
struct lua_Debug;

// Something that happened to the running app, handed from the input task to the
// render task, the only one that runs Lua.
struct AppEvent {
  enum class Type : uint8_t { Tap, Hold, Swipe, Key, Back, Net, Answer };
  Type type = Type::Tap;
  int x = 0;           // Tap/Hold: position. Net: request id. Answer: callback id
  int y = 0;           // Tap/Hold: position. Net: HTTP status. Answer: chosen option (1..), 0 = none
  std::string text{};  // Swipe/Key: name. Net: body. Answer: typed text
  bool typed = false;  // Answer: text holds an answer
  bool part = false;   // Net: a piece of the body, more follows
};

// Something the app asks its screen to do once Lua has returned.
struct AppRequest {
  enum class Type : uint8_t { None, Prompt, Menu, Exit };
  Type type = Type::None;
  int callback = 0;
  std::string title{};
  std::string text{};
  std::vector<std::string> options{};
};

// One running Lua app: its memory, its sandbox and the `ink` functions it draws
// and reads with. The script never sees the file system, other apps or any
// site the user has not approved. MAKING_APPS.md is the reference for app authors.
class LuaApp {
 public:
  LuaApp(const AppManifest& manifest, GfxRenderer& renderer) : manifest(manifest), renderer(renderer) {}
  ~LuaApp();
  LuaApp(const LuaApp&) = delete;
  LuaApp& operator=(const LuaApp&) = delete;

  // Each returns false when the app failed; fault() then says why.
  bool start();
  bool handle(const AppEvent& event);
  bool runTimers();
  bool draw();

  bool redrawWanted() const { return redraw; }
  bool takeFullRefresh();
  AppRequest takeRequest();
  const std::string& fault() const { return faultText; }

  // Safe from the input task.
  bool timerDue() const;
  bool pollNet(AppEvent& out);
  bool wantsAwake() const { return awake.load() || net.busy(); }
  bool wantsHold() const { return holds.load(); }
  int takeBlinks() { return blinks.exchange(0); }

 private:
  struct Timer {
    int id;
    int callback;
    uint32_t due;
    uint32_t period;  // 0 = once
  };
  struct Region {
    int x, y, w, h;
    int callback;  // registry reference, 0 for a page arrow
    int argument;  // passed to the callback; page step for an arrow
  };
  struct Pager {
    bool shown = false;
    std::string list;  // list whose page the arrows turn; empty when the app turns pages itself
    int page = 1;
    int pages = 1;
    int callback = 0;
  };

  static constexpr size_t MEMORY_BYTES = 2 * 1024 * 1024;
  static constexpr uint32_t CALL_LIMIT_MS = 3000;
  static constexpr size_t MAX_REGIONS = 64;
  static constexpr size_t MAX_TIMERS = 16;
  static constexpr size_t MAX_DATA_BYTES = 256 * 1024;

  const AppManifest& manifest;
  GfxRenderer& renderer;
  AppArena arena;
  AppNet net;
  lua_State* L = nullptr;
  std::string faultText;
  uint32_t callStarted = 0;
  bool redraw = true;
  bool fullRefresh = false;
  bool drawing = false;
  AppRequest request;
  std::vector<Timer> timers;
  std::atomic<uint32_t> nextTimer{0};  // 0 = none
  std::atomic<bool> awake{false};
  std::atomic<bool> holds{false};  // the script has ink.hold
  std::atomic<int> blinks{0};
  int nextTimerId = 1;
  std::vector<Region> regions;
  std::vector<int> drawCallbacks;  // registry references that live until the next draw
  Pager pager;
  std::map<std::string, int> listPages;
  std::map<int, int> netCallbacks;
  std::map<int, int> partCallbacks;  // of requests read in parts

  static LuaApp& self(lua_State* state);
  static void watchdog(lua_State* state, lua_Debug* info);
  static int traceback(lua_State* state);

  // Runs body(), which returns bool, so that running out of memory in it stops the app: outside a
  // protected call Lua would abort the firmware. body must not own anything with a destructor.
  template <typename Body>
  bool protect(Body body);
  bool dispatch(const AppEvent& event);
  // Calls the function below nargs arguments. A handler that returns false keeps the screen as it is.
  bool call(int nargs, bool* handled = nullptr);
  bool callHandler(const char* name, int nargs, bool* handled = nullptr);
  bool pushHandler(const char* name);
  bool turnPage(int delta);
  void drawPager();
  void scheduleTimers();
  int addTimer(lua_State* state, bool repeat);
  bool addRegion(const Region& region);
  int keepCallback(lua_State* state, int index);  // reference dropped at the next draw
  bool loadScript(const std::string& file);

  // ink.*
  static int lText(lua_State* state);
  static int lTextWidth(lua_State* state);
  static int lParagraph(lua_State* state);
  static int lLine(lua_State* state);
  static int lRect(lua_State* state);
  static int lCircle(lua_State* state);
  static int lImage(lua_State* state);
  static int lHeader(lua_State* state);
  static int lButton(lua_State* state);
  static int lList(lua_State* state);
  static int lPager(lua_State* state);
  static int lRedraw(lua_State* state);
  static int lRefresh(lua_State* state);
  static int lGet(lua_State* state);
  static int lWifi(lua_State* state);
  static int lJson(lua_State* state);
  static int lToJson(lua_State* state);
  static int lLoad(lua_State* state);
  static int lSave(lua_State* state);
  static int lAsset(lua_State* state);
  static int lRequire(lua_State* state);
  static int lPrompt(lua_State* state);
  static int lMenu(lua_State* state);
  static int lAfter(lua_State* state);
  static int lEvery(lua_State* state);
  static int lCancel(lua_State* state);
  static int lDate(lua_State* state);
  static int lMillis(lua_State* state);
  static int lAwake(lua_State* state);
  static int lBlink(lua_State* state);
  static int lExit(lua_State* state);
  static int lLog(lua_State* state);
};
