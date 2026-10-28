// What supd puts into a toast (дизайн фона §4), apart from the WinRT calls
// (toaster.h): plain functions, host-tested.
//
// - The AUMID comes from the data folder supd was started with: the app's
//   LocalState\sup sits under ...\Packages\<PackageFamilyName>\, and the app's
//   one Application is "App" - no config file, no second place to keep in step.
// - One toast per chat: its tag is Shared/toasttag.h's, which the app uses to
//   remove it (supd cannot: the history refuses it).
// - Titles and texts come from the network: escaped into the XML, never markup.
#pragma once

#include <string>

namespace sup {
namespace supd {

// "<PFN>!App", or "" when the folder is not in a package (no toasts then).
std::wstring aumidFromDataDir(const std::wstring &dataDir);
// ToastText02: title, body; launch = what the app's OnLaunched gets. UTF-8 in.
std::wstring toastXml(const std::string &title, const std::string &body, const std::string &launch);

} // namespace supd
} // namespace sup
