#pragma once

#include <string>
#include <vector>

// An app is a folder /apps/<folder>/ on the SD card holding app.json, a Lua
// script and an optional icon. MAKING_APPS.md describes the format.
struct AppManifest {
  static constexpr int API_VERSION = 1;

  std::string dir;  // "/apps/<folder>"
  std::string id;
  std::string name;
  std::string version = "1.0";
  std::string author;
  std::string entry = "main.lua";
  std::string icon;  // empty when the app has none
  // Sites the app may read from, as "http(s)://host[:port]" or "https://*.host". GET requests only.
  std::vector<std::string> sites;
  bool storage = false;
  bool keepAwake = false;

  // Reads <dir>/app.json. On failure error says what is wrong with it.
  bool load(const std::string& appDir, std::string& error);
  // Everything the app asks for, as one comparable string: an approval holds for exactly this.
  std::string requestKey() const;
  // True for an address on the home network.
  static bool isLocalHost(const std::string& host);
  // True when url is on one of the listed sites.
  bool allowsUrl(const std::string& url) const;
  // Path of a file in the app's own folder; empty when rel tries to leave it.
  std::string filePath(const std::string& rel) const;
};
