#include "host/selftest.h"

#include <windows.h>
#include <bcrypt.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <thread>

namespace sup::host {
namespace {

[[gnu::noinline]] void throwOne()
{
    throw std::runtime_error("thrown");
}

}  // namespace

Check runCheck(const std::string &name, const std::function<std::string()> &fn)
{
    Check c;
    c.name = name;
    auto start = std::chrono::steady_clock::now();
    try {
        c.detail = fn();
        c.ok = true;
    } catch (const std::exception &e) {
        c.detail = e.what();
    } catch (...) {
        c.detail = "unknown exception";
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    c.detail += " (" + std::to_string(ms.count()) + " ms)";
    return c;
}

std::string checkException()
{
    try {
        throwOne();
    } catch (const std::runtime_error &e) {
        return std::string("caught \"") + e.what() + "\"";
    }
    throw std::logic_error("not caught");
}

std::string checkThread()
{
    std::atomic<int> value{0};
    std::thread t([&value] { value = 42; });
    t.join();
    if (value != 42)
        throw std::logic_error("the thread did not run");
    return "joined";
}

std::string checkEntropy()
{
    unsigned char buf[32] = {};
    NTSTATUS st = BCryptGenRandom(nullptr, buf, sizeof buf, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    char text[64];
    if (!BCRYPT_SUCCESS(st)) {
        std::snprintf(text, sizeof text, "BCryptGenRandom 0x%08lX", static_cast<unsigned long>(st));
        throw std::runtime_error(text);
    }
    bool same = true;
    for (unsigned char b : buf)
        same = same && b == buf[0];
    if (same)
        throw std::runtime_error("32 equal bytes");
    std::snprintf(text, sizeof text, "%02x%02x%02x%02x...", buf[0], buf[1], buf[2], buf[3]);
    return text;
}

std::string formatReport(const std::vector<Check> &checks)
{
    std::string out;
    for (const Check &c : checks)
        out += c.name + (c.ok ? " ok " : " FAIL ") + c.detail + "\n";
    return out;
}

}  // namespace sup::host
