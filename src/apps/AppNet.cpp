#include "AppNet.h"

#include <Arduino.h>
#include <Logging.h>
#include <Memory.h>
#include <SecureHttpClient.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>

#include "Gunzip.h"
#include "WifiCredentialStore.h"

namespace {
constexpr size_t MAX_WAITING = 16;
constexpr size_t MAX_BODY_BYTES = 96 * 1024;
// Of a response read in parts, which is never in memory as a whole.
constexpr size_t MAX_STREAM_BYTES = 8 * 1024 * 1024;
constexpr size_t PART_BYTES = 8 * 1024;
constexpr size_t MAX_PARTS_WAITING = 4;
constexpr unsigned long JOIN_TIMEOUT_MS = 10000;
constexpr uint32_t REQUEST_TIMEOUT_MS = 10000;
constexpr uint32_t TASK_STACK_BYTES = 24 * 1024;  // as the loop task, where TLS runs elsewhere

std::mutex wifiMutex;
int wifiUsers = 0;
bool wifiOurs = false;  // Wi-Fi was off before an app asked for it

// Call with wifiMutex held.
void switchOff() {
  if (!wifiOurs) {
    // The user turned Wi-Fi on: leave it on, saving power again.
    if (WiFi.status() == WL_CONNECTED) WiFi.setSleep(true);
    return;
  }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  wifiOurs = false;
  LOG_INF("APPNET", "Wi-Fi off");
}

// For a running app: one that is still closing may be on the wire.
void switchOffIfAlone() {
  std::lock_guard<std::mutex> lock(wifiMutex);
  if (wifiUsers == 1) switchOff();
}

// "http://host:port" of a URL.
std::string siteOf(const std::string& url) {
  const size_t host = url.find("//");
  return host == std::string::npos ? url : url.substr(0, url.find_first_of("/?", host + 2));
}
}  // namespace

AppNet::State::State() {
  std::lock_guard<std::mutex> lock(wifiMutex);
  ++wifiUsers;
}

AppNet::State::~State() {
  std::lock_guard<std::mutex> lock(wifiMutex);
  if (--wifiUsers == 0) switchOff();
}

void AppNet::keepWifi() {
  std::lock_guard<std::mutex> lock(wifiMutex);
  wifiOurs = false;
}

int AppNet::get(std::string url, Headers headers, const bool inParts) {
  return add({nextId++, std::move(url), std::move(headers), inParts});
}

int AppNet::connect() {
  if (state) state->releasing = false;
  return add({-nextId++, {}, {}, false});
}

void AppNet::release() {
  if (!state) return;
  state->releasing = true;
  // Called from the handler of the last answer, whose task is only just finishing. Waiting for it lets
  // the screen drawn next show Wi-Fi off.
  for (int i = 0; i < 10 && state->active.load(); ++i) delay(5);
  std::lock_guard<std::mutex> lock(state->mutex);
  if (!state->active.load() && state->releasing.exchange(false)) switchOffIfAlone();
}

int AppNet::add(Job job) {
  if (!state) state = std::shared_ptr<State>(makeUniqueNoThrow<State>());
  if (!state) return 0;
  std::lock_guard<std::mutex> lock(state->mutex);
  if (state->jobs.size() >= MAX_WAITING) return 0;
  const int id = job.id;
  state->jobs.push_back(std::move(job));
  if (state->active.load()) return id;
  auto owner = makeUniqueNoThrow<std::shared_ptr<State>>(state);
  state->active = true;
  if (!owner || xTaskCreate(&AppNet::taskEntry, "AppNet", TASK_STACK_BYTES, owner.get(), 1, nullptr) != pdTRUE) {
    LOG_ERR("APPNET", "Could not start the network task");
    state->active = false;
    state->jobs.pop_back();
    return 0;
  }
  owner.release();  // the task deletes it
  return id;
}

bool AppNet::poll(Result& out) {
  if (!state) return false;
  std::lock_guard<std::mutex> lock(state->mutex);
  if (state->results.empty()) return false;
  out = std::move(state->results.front());
  state->results.pop_front();
  return true;
}

void AppNet::stop() {
  if (!state) return;
  state->cancelled = true;
  state.reset();
}

void AppNet::taskEntry(void* parameter) {
  {
    const std::unique_ptr<std::shared_ptr<State>> owner(static_cast<std::shared_ptr<State>*>(parameter));
    (*owner)->run();
  }
  vTaskDelete(nullptr);
}

void AppNet::State::run() {
  while (true) {
    Job job;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (jobs.empty() && !cancelled.load() && releasing.exchange(false)) switchOffIfAlone();
      if (jobs.empty() || cancelled.load()) {
        active = false;  // under the lock: get() either sees this or the job it adds is seen here
        return;
      }
      job = std::move(jobs.front());
      jobs.pop_front();
    }
    Result result;
    result.id = job.id;
    const bool online = joinWifi();
    if (online && job.url.empty()) {
      result.status = 1;
    } else if (online) {
      fetch(job, result);
    } else {
      result.body = "wifi";
    }
    std::lock_guard<std::mutex> lock(mutex);
    const bool unreachable = online && result.status == 0 && result.body == "failed";
    if (!online || unreachable) {
      const std::string site = siteOf(job.url);
      for (auto waiting = jobs.begin(); waiting != jobs.end();) {
        if (online && siteOf(waiting->url) != site) {
          ++waiting;
          continue;
        }
        results.push_back({waiting->id, 0, result.body});
        waiting = jobs.erase(waiting);
      }
    }
    results.push_back(std::move(result));
  }
}

bool AppNet::State::joinWifi() {
  if (WiFi.status() == WL_CONNECTED) {
    WiFi.setSleep(false);
    return true;
  }
  WIFI_STORE.loadFromFile();
  std::vector<WifiCredential> networks;
  const std::string last = WIFI_STORE.getLastConnectedSsid();
  for (size_t i = 0; i < WIFI_STORE.getCredentialCount(); ++i) {
    auto network = WIFI_STORE.getCredentialAt(i);
    if (network) networks.insert(network->ssid == last ? networks.begin() : networks.end(), std::move(*network));
  }
  if (networks.empty()) return false;
  {
    std::lock_guard<std::mutex> lock(wifiMutex);
    if (WiFi.getMode() == WIFI_MODE_NULL) wifiOurs = true;
  }
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  for (const auto& network : networks) {
    WiFi.begin(network.ssid.c_str(), network.password.c_str());
    const unsigned long started = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - started < JOIN_TIMEOUT_MS) {
      if (cancelled.load()) return false;
      delay(50);
    }
    if (WiFi.status() == WL_CONNECTED) {
      WiFi.setSleep(false);
      LOG_INF("APPNET", "Wi-Fi joined in %lu ms", millis() - started);
      return true;
    }
    WiFi.disconnect();
  }
  // No network near: do not leave the radio looking for one.
  if (!cancelled.load()) switchOffIfAlone();
  return false;
}

bool AppNet::State::pass(const Job& job, std::string piece) {
  while (!cancelled.load()) {
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (results.size() < MAX_PARTS_WAITING) {
        results.push_back({job.id, 0, std::move(piece), true});
        return true;
      }
    }
    delay(10);
  }
  return false;
}

void AppNet::State::fetch(const Job& job, Result& result) {
  freeink::SecureHttpClient http;
  http.setInsecure();  // as everywhere in this firmware: no certificate store on the device
  http.setTimeout(REQUEST_TIMEOUT_MS);
#ifndef SIMULATOR
  http.setFollowRedirects(0);
#endif
  http.setUserAgent("Mozilla/5.0 (compatible; EReaderApp/1)");
  if (!http.begin(job.url)) {
    result.body = "failed";
    return;
  }
  for (const auto& [name, value] : job.headers) http.addHeader(name, value);
  bool tooLarge = false;
  size_t total = 0;
  const auto take = [&](const uint8_t* data, const size_t length) {
    total += length;
    if (total > (job.inParts ? MAX_STREAM_BYTES : MAX_BODY_BYTES)) {
      tooLarge = true;
      return false;
    }
    if (!job.inParts) {
      result.body.append(reinterpret_cast<const char*>(data), length);
      return true;
    }
    for (size_t at = 0; at < length;) {
      const size_t count = std::min(length - at, PART_BYTES - result.body.size());
      result.body.append(reinterpret_cast<const char*>(data) + at, count);
      at += count;
      if (result.body.size() == PART_BYTES && !pass(job, std::exchange(result.body, std::string()))) return false;
    }
    return true;
  };
  std::unique_ptr<Gunzip> gunzip;
  bool damaged = false;
  const int status = http.sendRequest(
      "GET", nullptr, 0,
      [&](const uint8_t* data, const size_t length) {
        if (!gunzip && total == 0 && http.getHeader("content-encoding") == "gzip") {
          gunzip = makeUniqueNoThrow<Gunzip>();
          damaged = !gunzip;
        }
        if (damaged) return false;
        if (!gunzip) return take(data, length);
        damaged = !gunzip->write(data, length, take);
        return !damaged;
      },
      [this] { return cancelled.load(); });
  const bool complete = http.responseComplete() && (!gunzip || gunzip->finished());
  http.end();
  // Half an answer in parts would pass for a whole one.
  if (tooLarge || damaged || status <= 0 || (job.inParts && !complete)) {
    result.body = tooLarge ? "too_large" : "failed";
    return;
  }
  if (job.inParts && !result.body.empty() && !pass(job, std::exchange(result.body, std::string()))) return;
  result.status = status;
}
