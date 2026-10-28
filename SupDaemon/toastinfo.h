// What supd puts into a toast (дизайн фона §4), apart from the WinRT calls
// (toaster.h): plain functions, host-tested.
//
// - The AUMID comes from the data folder supd was started with: the app's
//   LocalState\sup sits under ...\Packages\<PackageFamilyName>\, and the app's
//   one Application is "App" - no config file, no second place to keep in step.
// - One toast per chat: a tag from the JID. WP8.1 refuses a tag over 16
//   characters, and a JID is longer, so the tag is a 64-bit FNV-1a in hex.
// - Titles and texts come from the network: escaped into the XML, never markup.
#pragma once

#include <string>

namespace sup {
namespace supd {

// "<PFN>!App", or "" when the folder is not in a package (no toasts then).
std::wstring aumidFromDataDir(const std::wstring &dataDir);
// 16 hex digits.
std::wstring toastTag(const std::string &jid);
// ToastText02: title, body; launch = what the app's OnLaunched gets. UTF-8 in.
std::wstring toastXml(const std::string &title, const std::string &body, const std::string &launch);

} // namespace supd
} // namespace sup
