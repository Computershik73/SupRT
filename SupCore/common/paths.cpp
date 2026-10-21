#include "paths.h"

#include <system_error>

namespace sup { namespace paths {

namespace {
// Written once by init() before any other thread runs; read-only after.
std::string g_dataDir;

std::string made(const std::string &dir)
{
    std::error_code ec;
    std::filesystem::create_directories(fsPath(dir), ec);
    return dir;
}
} // namespace

void init(const std::filesystem::path &dataDir)
{
    g_dataDir = utf8(dataDir);
}

std::string dataDir() { return made(g_dataDir); }
std::string dbPath() { return dataDir() + "/sup.db"; }
std::string authDbPath() { return dataDir() + "/auth.db"; }
std::string avatarDir() { return made(dataDir() + "/avatars"); }
std::string mediaDir() { return made(dataDir() + "/media"); }
std::string logDir() { return dataDir() + "/logs"; }

std::filesystem::path fsPath(const std::string &utf8)
{
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(utf8.data()), utf8.size()));
}

std::string utf8(const std::filesystem::path &path)
{
    const std::u8string s = path.u8string();
    return std::string(reinterpret_cast<const char *>(s.data()), s.size());
}

}} // namespace sup::paths
