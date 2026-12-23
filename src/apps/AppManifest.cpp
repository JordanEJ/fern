#include "AppManifest.h"

#include <ArduinoJson.h>
#include <HalStorage.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace {
constexpr size_t MAX_MANIFEST_BYTES = 4096;
constexpr size_t MAX_SITES = 4;
constexpr size_t MAX_SITE_LENGTH = 80;
constexpr size_t MAX_NAME_LENGTH = 24;

bool validId(const std::string& id) {
  return !id.empty() && id.size() <= 32 && id.front() != '.' && std::all_of(id.begin(), id.end(), [](const char c) {
    return std::islower(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c)) || c == '-' ||
           c == '_' || c == '.';
  });
}

bool safeRelativePath(const std::string& rel) {
  if (rel.empty() || rel.size() > 96 || rel.front() == '/' || rel.find("..") != std::string::npos) return false;
  return std::all_of(rel.begin(), rel.end(), [](const char c) {
    return static_cast<unsigned char>(c) >= 0x20 && c != '\\' && c != ':' && c != 0x7F;
  });
}

bool isHostName(const std::string& host) {
  return !host.empty() && std::all_of(host.begin(), host.end(), [](const char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-';
  });
}

constexpr const char* ANY_HOST = "https://*.";
constexpr size_t ANY_HOST_LENGTH = 10;

// "https://*.example.com" covers every host under example.com, on the standard port.
bool isAnyHostOf(const std::string& site) { return site.rfind(ANY_HOST, 0) == 0; }

// "http(s)://host[:port]" or "https://*.example.com" and nothing more: no user name or path. Plain http only at home.
bool normalizeSite(std::string& site) {
  std::transform(site.begin(), site.end(), site.begin(),
                 [](const char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
  const size_t start = site.rfind("https://", 0) == 0 ? 8 : site.rfind("http://", 0) == 0 ? 7 : 0;
  if (start == 0 || site.size() <= start || site.size() > MAX_SITE_LENGTH) return false;
  if (isAnyHostOf(site)) {
    const std::string domain = site.substr(ANY_HOST_LENGTH);
    const size_t dot = domain.find('.');
    // Not a whole ending such as "*.com".
    return isHostName(domain) && dot != std::string::npos && dot > 0 && dot + 1 < domain.size();
  }
  if (start == 7 && !AppManifest::isLocalHost(site.substr(start))) return false;
  return std::all_of(site.begin() + static_cast<ptrdiff_t>(start), site.end(), [](const char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == ':';
  });
}
}  // namespace

bool AppManifest::isLocalHost(const std::string& host) {
  const bool numeric = host.find_first_not_of("0123456789.:") == std::string::npos;
  if (numeric && (host.rfind("192.168.", 0) == 0 || host.rfind("10.", 0) == 0 || host.rfind("127.", 0) == 0)) return true;
  if (numeric && host.rfind("172.", 0) == 0) {
    const int second = std::atoi(host.c_str() + 4);
    return second >= 16 && second <= 31;
  }
  const std::string name = host.substr(0, host.find(':'));
  return name.size() > 6 && name.compare(name.size() - 6, 6, ".local") == 0;
}

bool AppManifest::load(const std::string& appDir, std::string& error) {
  *this = AppManifest{};
  dir = appDir;
  std::string text;
  if (!Storage.readFileToString("APPS", dir + "/app.json", MAX_MANIFEST_BYTES, text)) {
    error = "app.json is missing or too large";
    return false;
  }
  JsonDocument doc;
  if (deserializeJson(doc, text)) {
    error = "app.json is not valid JSON";
    return false;
  }
  id = doc["id"] | "";
  name = doc["name"] | "";
  version = doc["version"] | "1.0";
  author = doc["author"] | "";
  entry = doc["entry"] | "main.lua";
  icon = doc["icon"] | "";
  if (!validId(id)) {
    error = "app.json: id must be lower-case letters, digits, - _ or .";
    return false;
  }
  if (name.empty() || name.size() > MAX_NAME_LENGTH || version.size() > 16) {
    error = "app.json: name or version is missing or too long";
    return false;
  }
  if ((doc["api"] | 1) > API_VERSION) {
    error = "This app needs a newer system";
    return false;
  }
  if (!safeRelativePath(entry) || (!icon.empty() && !safeRelativePath(icon))) {
    error = "app.json: entry and icon must be files in the app's folder";
    return false;
  }
  const JsonObjectConst wanted = doc["permissions"];
  for (const JsonVariantConst item : wanted["network"].as<JsonArrayConst>()) {
    std::string site = item | "";
    if (sites.size() >= MAX_SITES || !normalizeSite(site)) {
      error = "app.json: network lists up to 4 sites like https://example.com";
      return false;
    }
    sites.push_back(std::move(site));
  }
  std::sort(sites.begin(), sites.end());
  storage = wanted["storage"] | false;
  keepAwake = wanted["keepAwake"] | false;
  return true;
}

std::string AppManifest::requestKey() const {
  std::string key;
  for (const auto& site : sites) key += site + ' ';
  if (storage) key += "storage ";
  if (keepAwake) key += "awake ";
  return key;
}

bool AppManifest::allowsUrl(const std::string& url) const {
  // Control characters could split the request line.
  if (std::any_of(url.begin(), url.end(), [](const char c) { return static_cast<unsigned char>(c) <= 0x20 || c == 0x7F; }))
    return false;
  // The site must be followed by the path, so "http://a.com" does not cover "http://a.com.evil" or "http://a.com@evil".
  return std::any_of(sites.begin(), sites.end(), [&url](const std::string& site) {
    if (isAnyHostOf(site)) {
      if (url.rfind("https://", 0) != 0) return false;
      const std::string host = url.substr(8, url.find_first_of("/?", 8) - 8);
      const std::string ending = site.substr(ANY_HOST_LENGTH - 1);  // with its dot
      return isHostName(host) && host.size() > ending.size() &&
             host.compare(host.size() - ending.size(), ending.size(), ending) == 0;
    }
    return url.rfind(site, 0) == 0 && (url.size() == site.size() || url[site.size()] == '/' || url[site.size()] == '?');
  });
}

std::string AppManifest::filePath(const std::string& rel) const {
  return safeRelativePath(rel) ? dir + "/" + rel : std::string();
}
