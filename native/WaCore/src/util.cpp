#include "util.h"

#include <yyjson.h>

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace wacore {

namespace {

bool validUtf8(std::string_view s) {
  size_t i = 0;
  while (i < s.size()) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    const int extra = c < 0x80 ? 0 : (c >> 5) == 0x6 ? 1 : (c >> 4) == 0xE ? 2 : (c >> 3) == 0x1E ? 3 : -1;
    if (extra < 0) return false;                  // not a lead byte
    if (i + extra >= s.size() && extra > 0) return false;  // cut short
    for (int k = 1; k <= extra; k++)
      if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
    i += extra + 1;
  }
  return true;
}

// System error texts (Winsock, strerror) come in the ANSI code page, which
// on a Russian Windows is CP1251: re-encode them rather than emit bytes the
// app cannot decode.
std::string fromAnsi(std::string_view s) {
  const int wlen = MultiByteToWideChar(CP_ACP, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  if (wlen <= 0) return std::string(s);
  std::wstring w(static_cast<size_t>(wlen), L'\0');
  MultiByteToWideChar(CP_ACP, 0, s.data(), static_cast<int>(s.size()), w.data(), wlen);
  const int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), wlen, nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(len), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), wlen, out.data(), len, nullptr, nullptr);
  return out;
}

}  // namespace

void Json::quote(std::string_view raw) {
  std::string converted;
  std::string_view s = raw;
  if (!validUtf8(raw)) {
    converted = fromAnsi(raw);
    s = converted;
  }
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

bool isDeviceName(std::string_view name) {
  // Windows reads these as devices whatever follows the first dot.
  const std::string_view base = name.substr(0, name.find('.'));
  auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
  auto is = [&](std::string_view word) {
    if (base.size() != word.size()) return false;
    for (size_t i = 0; i < word.size(); i++)
      if (lower(base[i]) != word[i]) return false;
    return true;
  };
  if (is("con") || is("prn") || is("aux") || is("nul") || is("conin$") || is("conout$")) return true;
  if (base.size() == 4 && base[3] >= '0' && base[3] <= '9') {
    const std::string_view head = base.substr(0, 3);
    std::string h;
    for (char c : head) h += lower(c);
    return h == "com" || h == "lpt";
  }
  return false;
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
  if (out.size() > kMaxFileName) {
    // FNV-1a over the whole input: two long ids that share their start still
    // get two names.
    uint64_t h = 14695981039346656037ull;
    for (char c : s) {
      h ^= static_cast<unsigned char>(c);
      h *= 1099511628211ull;
    }
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(h));
    out.resize(kMaxFileName - 17);
    out += '_';
    out += hex;
  }
  // Trailing dots go (Windows drops them: "x." is "x", ".." the parent), and
  // a name of dots alone with them.
  for (size_t i = out.size(); i > 0 && out[i - 1] == '.'; i--) out[i - 1] = '_';
  if (isDeviceName(out)) out.insert(out.begin(), '_');
  return out;
}

namespace {
// The folder a lexically normalised path names, without a trailing separator.
std::filesystem::path normalDir(const std::filesystem::path& dir) {
  std::filesystem::path d = dir.lexically_normal();
  if (!d.has_filename() && d.has_relative_path()) d = d.parent_path();
  return d;
}
}  // namespace

std::filesystem::path fileIn(const std::filesystem::path& dir, std::string_view name) {
  const auto refuse = [&]() -> std::filesystem::path {
    throw std::runtime_error("refusing a file name that leaves its folder: " + std::string(name));
  };
  if (name.empty() || name == "." || name == "..") return refuse();
  if (name.find_first_of("/\\:<>\"|?*") != std::string_view::npos) return refuse();
  for (char c : name)  // a NUL would end the name early for Win32
    if (static_cast<unsigned char>(c) < 0x20) return refuse();
  if (name.back() == '.' || name.back() == ' ' || isDeviceName(name)) return refuse();
  const std::filesystem::path leaf = pathFromUtf8(name);
  const std::filesystem::path file = dir / leaf;
  const std::filesystem::path normal = file.lexically_normal();
  if (normal.parent_path() != normalDir(dir) || normal.filename() != leaf) return refuse();
  return file;
}

bool hasParentRef(const std::filesystem::path& p) {
  for (const auto& part : p)
    if (part == "..") return true;
  return false;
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
