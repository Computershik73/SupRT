// Where the core keeps its state (Sup's paths, spec §6). SupRT: not ~/.sup or
// $SUP_HOME but the folder the app hands over (sup_core_config.data_dir,
// ...\LocalState\sup), set once by paths::init before any thread runs; no
// socket and no lock file - one core per process, sup_core_open refuses a
// second.
//
// Paths are UTF-8 std::string, as Sup's were. Into the file system only through
// fsPath(): libc++ on Windows reads a narrow std::string in the ANSI code
// page, so a Cyrillic file name would be mangled.
#pragma once
#include <filesystem>
#include <string>

namespace sup { namespace paths {

void init(const std::filesystem::path &dataDir);

std::string dataDir();     // created on first use
std::string dbPath();      // sup.db
std::string authDbPath();  // auth.db
std::string avatarDir();   // <data>\avatars (created)
std::string mediaDir();    // <data>\media (created): downloads, sent files
std::string logDir();      // <data>\logs

std::filesystem::path fsPath(const std::string &utf8);
std::string utf8(const std::filesystem::path &path);

}} // namespace sup::paths
