// Where downloaded media goes (phase 4): ~/MyDocs/Sup/<kind>/<name>, named so
// the gallery and file manager show something sensible.
#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace sup::chat {

// "Images", "Video", "Audio", "Documents" by db::MsgType.
std::string mediaSubdir(int type);
// "<waId>.jpg" from the MIME type; documents keep their own (sanitized) name,
// prefixed with the id so two "report.pdf" do not collide.
// Every part is sanitized: the result is a single path component.
std::string mediaFileName(int type, const std::string &waId, const std::string &text, const std::string &mime);
// A single, safe path component from any string (avatar file names from JIDs).
std::string safeName(const std::string &name);
// When a media link stops working: its oe=<hex Unix seconds> parameter.
std::optional<int64_t> mediaLinkExpiry(const std::string &urlOrDirectPath);

} // namespace sup::chat
