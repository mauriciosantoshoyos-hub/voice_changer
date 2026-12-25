// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"
#include "doctest.h"
#include "temp_dir.h"

using namespace vc;

TEST_CASE("files: timestamps are ISO 8601 without colons") {
    const auto when = std::chrono::system_clock::from_time_t(1798207992);  // 2026-12-25 14:13:12 UTC
    CHECK(fileTimestamp(when, false) == "2026-12-25T141312");
    CHECK(fileTimestamp(when, true).size() == 17);
}

TEST_CASE("files: names are made safe") {
    CHECK(safeFileName("Deep Bass") == "Deep Bass");
    CHECK(safeFileName("a/b\\c:d") == "a_b_c_d");
    CHECK(safeFileName("..hidden") == "hidden");
    CHECK(safeFileName("") == "Untitled");
}

TEST_CASE("files: writing replaces the whole file, and reading gives it back") {
    test::TempDir dir;
    const auto path = dir.path / "deeper" / "x.txt";
    REQUIRE(writeTextFile(path, "one"));
    REQUIRE(writeTextFile(path, "two"));
    CHECK(readTextFile(path) == "two");
    CHECK_FALSE(readTextFile(dir.path / "missing"));
    CHECK_FALSE(std::filesystem::exists(path.string() + ".tmp"));
}
