#include "AppStore.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>

namespace appstore {
namespace {
constexpr const char* APPS_DIR = "/apps";
constexpr const char* GRANTS_PATH = "/.crosspoint/app_grants.json";
constexpr const char* GRANTS_TMP = "/.crosspoint/app_grants.tmp";
constexpr size_t MAX_GRANTS_BYTES = 32 * 1024;
constexpr size_t MAX_APPS = 64;

void loadGrants(JsonDocument& doc) {
  std::string text;
  if (!Storage.exists(GRANTS_PATH)) return;
  if (!Storage.readFileToString("APPS", GRANTS_PATH, MAX_GRANTS_BYTES, text) || deserializeJson(doc, text)) {
    LOG_ERR("APPS", "Unreadable app approvals: asking again");
    doc.clear();
  }
}
}  // namespace

std::vector<AppManifest> scan() {
  std::vector<AppManifest> apps;
  HalFile root = Storage.open(APPS_DIR);
  if (!root.isOpen() || !root.isDirectory()) return apps;
  while (apps.size() < MAX_APPS) {
    HalFile entry = root.openNextFile();
    if (!entry.isOpen()) break;
    char folder[128];
    entry.getName(folder, sizeof(folder));
    if (!entry.isDirectory() || folder[0] == '.') continue;
    entry.close();
    AppManifest app;
    std::string error;
    if (!app.load(std::string(APPS_DIR) + "/" + folder, error)) {
      LOG_ERR("APPS", "%s: %s", folder, error.c_str());
      continue;
    }
    // One folder per id: approvals and saved data are kept by id.
    if (std::any_of(apps.begin(), apps.end(), [&app](const AppManifest& other) { return other.id == app.id; })) {
      LOG_ERR("APPS", "%s: id %s is already in use", folder, app.id.c_str());
      continue;
    }
    apps.push_back(std::move(app));
  }
  std::sort(apps.begin(), apps.end(), [](const AppManifest& a, const AppManifest& b) { return a.name < b.name; });
  return apps;
}

Grant grantFor(const AppManifest& app) {
  JsonDocument doc;
  loadGrants(doc);
  const JsonObjectConst entry = doc[app.id];
  if (entry.isNull() || app.requestKey() != (entry["asked"] | "")) return Grant::Ask;
  return (entry["allowed"] | false) ? Grant::Allowed : Grant::Denied;
}

bool setGrant(const AppManifest& app, const bool allowed) {
  JsonDocument doc;
  loadGrants(doc);
  const JsonObject entry = doc[app.id].to<JsonObject>();
  entry["asked"] = app.requestKey();
  entry["allowed"] = allowed;
  String text;
  serializeJson(doc, text);
  Storage.mkdir("/.crosspoint");
  const bool saved = Storage.writeFile(GRANTS_TMP, text) && Storage.replaceFile(GRANTS_TMP, GRANTS_PATH);
  if (!saved) LOG_ERR("APPS", "Could not save the approval for %s", app.id.c_str());
  return saved;
}

std::string dataPath(const AppManifest& app) { return "/.crosspoint/appdata/" + app.id + ".json"; }

}  // namespace appstore
