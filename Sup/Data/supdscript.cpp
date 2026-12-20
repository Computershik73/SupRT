#include "Data/supdscript.h"

namespace sup { namespace data {

const char kSupdDir[] = "C:\\Data\\Users\\Public\\Documents\\SupRT";

namespace {

Command step(const std::string &line, bool check, int tries)
{
    Command c;
    c.line = line;
    c.check = check;
    c.tries = tries;
    return c;
}

bool ascii(const std::string &s)
{
    for (size_t i = 0; i < s.size(); ++i)
        if (static_cast<unsigned char>(s[i]) >= 0x80) return false;
    return true;
}

std::string supd() { return std::string("\"") + kSupdDir + "\\supd.exe\""; }

} // namespace

std::vector<Command> installScript(const std::string &packageDir, const std::string &dataDir)
{
    std::vector<Command> s;
    if (!ascii(packageDir) || !ascii(dataDir)) return s;
    const std::string dir = kSupdDir;
    s.push_back(step("md \"" + dir + "\"", false, 1));
    s.push_back(step("md \"" + dataDir + "\"", false, 1));
    s.push_back(step(supd() + " stop", false, 1));
    // supd.exe and the app's own core beside it at the package's root; && so any
    // copy failing fails the step (and its retry copies all four again).
    static const char *const files[] = { "supd.exe", "SupCore.dll", "sqlite3.dll", "cacert.pem" };
    std::string copy;
    for (size_t i = 0; i < sizeof files / sizeof files[0]; ++i)
        copy += (i ? " && " : "") + std::string("copy /y \"") + packageDir + "\\" + files[i] + "\" \"" + dir + "\\\"";
    s.push_back(step(copy, true, 10));
    // Where the app is installed, for supd to see it uninstalled (SupDaemon/supd.cpp
    // appGone). No space before '>': echo would write it into the path.
    s.push_back(step("echo " + packageDir + "> \"" + dir + "\\app.dir\"", true, 1));
    s.push_back(step(supd() + " install \"" + dataDir + "\"", true, 1));
    s.push_back(step(supd() + " start", true, 1));
    s.push_back(step(supd() + " status", true, 1));
    return s;
}

std::vector<Command> removeScript()
{
    const std::string dir = kSupdDir;
    std::vector<Command> s;
    s.push_back(step(supd() + " stop", false, 1));
    s.push_back(step(supd() + " remove", false, 1));
    s.push_back(step("rd /s /q \"" + dir + "\" & if exist \"" + dir + "\\\" (cmd /c exit 1) else (cmd /c exit 0)",
                     true, 10));
    return s;
}

}} // namespace sup::data
