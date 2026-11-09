// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The filesystem library: the standard one, or (where the system's C++
// library lacks it, as iOS before 13) ghc::filesystem, which has the same
// interface.
#if defined(S2_GHC_FILESYSTEM)
#include "ghc/filesystem.hpp"
namespace s2 {
namespace fs = ghc::filesystem;
}
#else
#include <filesystem>
namespace s2 {
namespace fs = std::filesystem;
}
#endif
