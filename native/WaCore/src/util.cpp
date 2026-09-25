#include "util.h"

#include <yyjson.h>

#include <cmath>
#include <cstdio>

namespace wacore {

void Json::quote(std::string_view s) {
  out_ += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': out_ += "\\\""; break;
      case '\\': out_ += "\\\\"; break;
      case '\n': out_ += "\\n"; break;
      case '\r': out_ += "\\r"; break;
      case '\t': out_ += "\\t"; break;
      case '\b': out_ += "\\b"; break;
      case '\f': out_ += "\\f"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out_ += buf;
        } else {
          out_ += static_cast<char>(c);
        }
    }
  }
  out_ += '"';
}

Json& Json::real(double v) {
  sep();
  if (!std::isfinite(v)) {
    out_ += "null";
    return *this;
  }
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.10g", v);
  out_ += buf;
  return *this;
}

// ----------------------------------------------------------------- JsonIn

JsonIn::JsonIn(const char* text) {
  if (!text) return;
  yyjson_doc* doc = yyjson_read(text, std::char_traits<char>::length(text), 0);
  if (!doc) return;
  yyjson_val* root = yyjson_doc_get_root(doc);
  if (!yyjson_is_obj(root)) {
    yyjson_doc_free(doc);
    return;
  }
  doc_ = doc;
  root_ = root;
}

JsonIn::~JsonIn() {
  if (doc_) yyjson_doc_free(static_cast<yyjson_doc*>(doc_));
}

static yyjson_val* member(void* root, const char* key) {
  return root ? yyjson_obj_get(static_cast<yyjson_val*>(root), key) : nullptr;
}

bool JsonIn::has(const char* key) const {
  yyjson_val* v = member(root_, key);
  return v && !yyjson_is_null(v);
}

std::string JsonIn::str(const char* key) const {
  yyjson_val* v = member(root_, key);
  if (yyjson_is_str(v)) return std::string(yyjson_get_str(v), yyjson_get_len(v));
  if (yyjson_is_int(v)) return std::to_string(yyjson_get_sint(v));
  return {};
}

int64_t JsonIn::num(const char* key, int64_t fallback) const {
  yyjson_val* v = member(root_, key);
  if (yyjson_is_int(v)) return yyjson_get_sint(v);
  if (yyjson_is_real(v)) return static_cast<int64_t>(yyjson_get_real(v));
  if (yyjson_is_str(v)) {
    try {
      return std::stoll(std::string(yyjson_get_str(v), yyjson_get_len(v)));
    } catch (...) {
    }
  }
  return fallback;
}

bool JsonIn::boolean(const char* key, bool fallback) const {
  yyjson_val* v = member(root_, key);
  if (yyjson_is_bool(v)) return yyjson_get_bool(v);
  if (yyjson_is_int(v)) return yyjson_get_sint(v) != 0;
  return fallback;
}

std::vector<std::string> JsonIn::strings(const char* key) const {
  std::vector<std::string> out;
  yyjson_val* v = member(root_, key);
  if (!yyjson_is_arr(v)) return out;
  size_t idx, max;
  yyjson_val* e;
  yyjson_arr_foreach(v, idx, max, e) {
    if (yyjson_is_str(e)) out.emplace_back(yyjson_get_str(e), yyjson_get_len(e));
  }
  return out;
}

// ----------------------------------------------------------------- paths

std::filesystem::path pathFromUtf8(std::string_view s) {
  return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

std::string pathToUtf8(const std::filesystem::path& p) {
  const std::u8string u = p.u8string();
  return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}

std::string safeFileName(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (char c : s) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                    c == '_' || c == '.';
    out += ok ? c : '_';
  }
  if (out.empty()) out = "_";
  return out;
}

int64_t nowSeconds() {
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

int64_t nowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

}  // namespace wacore
