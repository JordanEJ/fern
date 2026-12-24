#pragma once

#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

// Web requests of the running app, on their own task so the screen and buttons
// stay live. Wi-Fi joins a saved network for the first request and goes off when
// the app says so or closes, unless the user had turned it on. When a site cannot be reached, what is waiting for it fails too, so
// a page of requests takes one timeout and not ten. GET only; redirects are not followed, so a request never
// leaves the site the user approved (the caller checks the URL).
class AppNet {
 public:
  using Headers = std::vector<std::pair<std::string, std::string>>;
  struct Result {
    int id = 0;
    int status = 0;     // HTTP status, 0 when the request failed
    std::string body;   // response, or "wifi", "failed" or "too_large"
    bool part = false;  // a piece of a response asked for in parts; its end comes as a Result of its own
  };

  ~AppNet() { stop(); }
  // Returns the request's id, or 0 when too many are waiting.
  int get(std::string url, Headers headers, bool inParts);
  // Joins Wi-Fi without asking for anything. The Result has a negative id, and status 1 when it worked.
  int connect();
  // Wi-Fi goes off once nothing is waiting any more. The next request turns it on again.
  void release();
  // The user turned Wi-Fi on themselves: from now on no app turns it off.
  static void keepWifi();
  bool poll(Result& out);
  bool busy() const { return state && state->active.load(); }
  // Drops everything at once. A request on the wire ends by itself in the background.
  void stop();

 private:
  struct Job {
    int id;
    std::string url;  // empty: only join
    Headers headers;
    bool inParts = false;
  };
  // Shared with the task, which may outlive the app by one request timeout. Wi-Fi goes off
  // with the last State that needed it.
  struct State {
    State();
    ~State();
    std::mutex mutex;
    std::deque<Job> jobs;
    std::deque<Result> results;
    std::atomic<bool> active{false};
    std::atomic<bool> cancelled{false};
    std::atomic<bool> releasing{false};

    void run();
    bool joinWifi();
    void fetch(const Job& job, Result& result);
    // Hands a piece to the app, waiting while it is behind. False when the app has gone.
    bool pass(const Job& job, std::string piece);
  };
  static void taskEntry(void* parameter);
  int add(Job job);

  std::shared_ptr<State> state;
  int nextId = 1;
};
