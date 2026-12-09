#pragma once

// What Sup's tests/testutil.h gave its QtTest suites, for googletest: a
// temporary directory and a polling expectation. SupRT: no Qt event loop, so
// SUP_TRY_EXPECT sleeps instead of spinning one; the core's threads deliver on
// their own.

#include <chrono>
#include <filesystem>
#include <random>
#include <string>
#include <system_error>
#include <thread>

#include <gtest/gtest.h>

#include "paths.h"

// Polls `expr` every 5 ms until it holds or `ms` pass, then expects it.
#define SUP_TRY_EXPECT(expr, ms)                                                                    \
    do {                                                                                            \
        const auto deadline_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);    \
        while (!(expr) && std::chrono::steady_clock::now() < deadline_)                             \
            std::this_thread::sleep_for(std::chrono::milliseconds(5));                              \
        EXPECT_TRUE(expr);                                                                          \
    } while (0)

// A fresh directory under the temp folder, removed with everything in it.
class TempDir {
public:
    TempDir()
    {
        std::random_device rd;
        const auto base = std::filesystem::temp_directory_path();
        for (;;) {
            dir_ = base / ("sup-test-" + std::to_string(rd()));
            std::error_code ec;
            if (std::filesystem::create_directory(dir_, ec))
                break;
        }
    }
    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
    }
    TempDir(const TempDir &) = delete;
    TempDir &operator=(const TempDir &) = delete;

    // UTF-8, as the core keeps paths.
    std::string path() const { return sup::paths::utf8(dir_); }
    std::string file(const char *name) const { return path() + "/" + name; }

private:
    std::filesystem::path dir_;
};
