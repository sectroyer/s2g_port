// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/vfs.h"
#include "doctest/doctest.h"

#include <fstream>

namespace fs = std::filesystem;

TEST_CASE("vfs: case-insensitive lookup") {
    fs::path root = fs::temp_directory_path() / "s2_vfs_test";
    fs::remove_all(root);
    fs::create_directories(root / "Data" / "Io");
    std::ofstream(root / "Data" / "Io" / "Io.dat") << "xyz";

    s2::Vfs vfs(root);
    CHECK(vfs.exists("DATA/IO/IO.DAT"));
    CHECK(vfs.exists("data\\io\\io.dat"));
    CHECK_FALSE(vfs.exists("DATA/IO/MISSING.DAT"));
    auto d = vfs.read("data/IO/io.DAT");
    CHECK(d.size() == 3);
    CHECK(vfs.list("DATA") == std::vector<std::string>{"Io"});
    CHECK_THROWS(vfs.read("nope"));
    fs::remove_all(root);
}
