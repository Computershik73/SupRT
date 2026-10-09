// Small helpers shared by the core: a JSON writer for the app-facing output,
// JSON input access, the event queue, and path/encoding conversions.
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common.h"  // wa::Bytes, base64

namespace wacore {

// ------------------------------------------------------------ JSON output

// Streaming writer: obj()/arr() open, end() closes, key() names the next
// value. Commas are placed automatically.
class Json {
 public:
  Json& obj() { return open('{'); }
  Json& arr() { return open('['); }
  Json& end() {
    out_ += stack_.back() == '{' ? '}' : ']';
    stack_.pop_back();
    first_.pop_back();
    return *this;
  }
  Json& key(std::string_view k) {
    sep();
    quote(k);
    out_ += ':';
    afterKey_ = true;
    return *this;
  }
  Json& str(std::string_view v) {
    sep();
    quote(v);
    return *this;
  }
  Json& num(int64_t v) {
    sep();
    out_ += std::to_string(v);
    return *this;
  }
  Json& real(double v);
  Json& boolean(bool v) {
    sep();
    out_ += v ? "true" : "false";
    return *this;
  }
  Json& null() {
    sep();
    out_ += "null";
    return *this;
  }
  // Pre-rendered JSON text as a value.
  Json& raw(std::string_view json) {
    sep();
    out_ += json;
    return *this;
  }

  // key + value shortcuts
  Json& kv(std::string_view k, std::string_view v) { return key(k).str(v); }
  Json& kv(std::string_view k, const char* v) { return key(k).str(v ? v : ""); }
  Json& kv(std::string_view k, const std::string& v) { return key(k).str(v); }
  Json& kv(std::string_view k, int64_t v) { return key(k).num(v); }
  Json& kv(std::string_view k, int v) { return key(k).num(static_cast<int64_t>(v)); }
  Json& kv(std::string_view k, uint32_t v) { return key(k).num(static_cast<int64_t>(v)); }
  Json& kv(std::string_view k, uint64_t v) { return key(k).num(static_cast<int64_t>(v)); }
  Json& kvb(std::string_view k, bool v) { return key(k).boolean(v); }
  // Only when non-empty / set: keeps events small.
  Json& opt(std::string_view k, const std::string& v) { return v.empty() ? *this : kv(k, v); }
  Json& opt(std::string_view k, int64_t v) { return v == 0 ? *this : kv(k, v); }
  Json& optb(std::string_view k, bool v) { return v ? kvb(k, true) : *this; }

  const std::string& text() const { return out_; }
  std::string take() { return std::move(out_); }

 private:
  Json& open(char bracket) {
    sep();
    out_ += bracket;
    stack_.push_back(bracket);
    first_.push_back(true);
    return *this;
  }
  void sep() {
    if (afterKey_) {
      afterKey_ = false;
      return;
    }
    if (!first_.empty()) {
      if (!first_.back()) out_ += ',';
      first_.back() = false;
    }
  }
  void quote(std::string_view s);

  std::string out_;
  std::string stack_;
  std::vector<bool> first_;
  bool afterKey_ = false;
};

// ------------------------------------------------------------- JSON input

// Parsed request from the app. Missing keys read as empty / 0 / false.
class JsonIn {
 public:
  explicit JsonIn(const char* text);
  ~JsonIn();
  JsonIn(const JsonIn&) = delete;
  JsonIn& operator=(const JsonIn&) = delete;

  bool ok() const { return root_ != nullptr; }
  std::string str(const char* key) const;
  int64_t num(const char* key, int64_t fallback = 0) const;
  bool boolean(const char* key, bool fallback = false) const;
  bool has(const char* key) const;
  std::vector<std::string> strings(const char* key) const;

 private:
  void* doc_ = nullptr;   // yyjson_doc*
  void* root_ = nullptr;  // yyjson_val*
};

// ------------------------------------------------------------ event queue

class EventQueue {
 public:
  void push(std::string event) {
    {
      std::lock_guard<std::mutex> lk(m_);
      // A UI that stopped polling must not grow this without bound: the
      // oldest events are the least interesting ones.
      if (q_.size() >= kMax) q_.pop_front();
      q_.push_back(std::move(event));
    }
    cv_.notify_one();
  }
  std::optional<std::string> pop(int timeoutMs) {
    std::unique_lock<std::mutex> lk(m_);
    if (!cv_.wait_for(lk, std::chrono::milliseconds(timeoutMs), [&] { return !q_.empty() || closed_; }))
      return std::nullopt;
    if (q_.empty()) return std::nullopt;
    std::string e = std::move(q_.front());
    q_.pop_front();
    return e;
  }
  void close() {
    {
      std::lock_guard<std::mutex> lk(m_);
      closed_ = true;
    }
    cv_.notify_all();
  }

 private:
  static constexpr size_t kMax = 5000;
  std::mutex m_;
  std::condition_variable cv_;
  std::deque<std::string> q_;
  bool closed_ = false;
};

// ---------------------------------------------------------------- strings

std::filesystem::path pathFromUtf8(std::string_view s);
std::string pathToUtf8(const std::filesystem::path& p);
// A file name safe for any file system, for names made of remote data (JIDs,
// message ids): letters, digits, '-', '_', '.', everything else '_'. Never
// empty, never "." / ".." or dots alone, never ending in '.' (Windows drops
// trailing dots), never a Windows device name (CON, NUL, COM1... with any
// extension: '_' goes in front), at most kMaxFileName bytes (a longer one is
// cut and ends in a hash of the whole, so different names stay different).
inline constexpr size_t kMaxFileName = 80;
std::string safeFileName(std::string_view s);
// CON, PRN, AUX, NUL, COM0-9, LPT0-9, CONIN$, CONOUT$, any case, with or
// without an extension ("nul.txt" too).
bool isDeviceName(std::string_view name);
// `dir` / `name`, where `name` is a file name made from remote data: throws
// unless that is one plain name directly inside `dir` once lexically
// normalised - no separator, no "..", no drive or stream (':'), no control
// character or other character Windows refuses, nothing Windows would trim
// (a trailing '.' or ' ') or read as a device.
std::filesystem::path fileIn(const std::filesystem::path& dir, std::string_view name);
// True when the path has a ".." component (either separator).
bool hasParentRef(const std::filesystem::path& p);
int64_t nowSeconds();
int64_t nowMs();

}  // namespace wacore
