// SupCore/common: what Sup tested of it (tst_alerts::visibleText), and what the
// port to Windows can break - UTF-8 paths reaching the file system as UTF-8,
// not the ANSI code page.

#include <filesystem>
#include <string>

#include <gtest/gtest.h>

#include "db/db.h"
#include "db/display.h"
#include "log/log.h"
#include "paths.h"
#include "testutil.h"

using namespace sup;

TEST(Display, visibleText)
{
    EXPECT_EQ(display::visibleText(" \xe2\x80\x8b\xe3\x85\xa4\n"), std::string());
    EXPECT_EQ(display::visibleText("\xe2\xa0\x80"), std::string());
    EXPECT_EQ(display::visibleText(" Busy \xe2\x80\x8b"), std::string("Busy"));
    EXPECT_EQ(display::visibleText("a \xe2\x80\x8b b"), std::string("a \xe2\x80\x8b b"));
}

TEST(Log, debugSpecEnables)
{
    EXPECT_TRUE(debugSpecEnables("1", "db"));
    EXPECT_TRUE(debugSpecEnables("all", "db"));
    EXPECT_TRUE(debugSpecEnables("db,ipc", "db"));
    EXPECT_TRUE(debugSpecEnables("db ipc", "ipc"));
    EXPECT_FALSE(debugSpecEnables("db,ipc", "wa"));
    EXPECT_FALSE(debugSpecEnables("", "db"));
}

TEST(Paths, Utf8DataDir)
{
    TempDir tmp;
    paths::init(paths::fsPath(tmp.path() + "/данные"));
    EXPECT_TRUE(std::filesystem::exists(paths::fsPath(paths::mediaDir())));
    bool found = false;
    for (const auto &e : std::filesystem::directory_iterator(paths::fsPath(tmp.path())))
        found = found || paths::utf8(e.path().filename()) == "данные";
    EXPECT_TRUE(found);
}

TEST(Db, Utf8Path)
{
    TempDir tmp;
    {
        db::Db d(tmp.path() + "/база.db", db::Mode::Writer);
        d.exec("CREATE TABLE t(x)");
    }
    EXPECT_TRUE(std::filesystem::exists(paths::fsPath(tmp.path() + "/база.db")));
}
