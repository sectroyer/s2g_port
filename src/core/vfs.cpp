// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/vfs.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace s2 {

std::string toLowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

Vfs::Vfs(fs::path root) : root_(std::move(root)) {}

const std::map<std::string, std::string>& Vfs::dirIndex(const fs::path& dir) const {
    auto it = cache_.find(dir);
    if (it != cache_.end()) return it->second;
    std::map<std::string, std::string> index;
    std::error_code ec;
    for (fs::directory_iterator di(dir, ec), end; !ec && di != end; di.increment(ec)) {
        std::string name = di->path().filename().string();
        index.emplace(toLowerAscii(name), name);
    }
    return cache_.emplace(dir, std::move(index)).first->second;
}

std::optional<fs::path> Vfs::resolve(std::string_view relPath) const {
    fs::path cur = root_;
    std::size_t start = 0;
    while (start <= relPath.size()) {
        std::size_t end = relPath.find_first_of("/\\", start);
        if (end == std::string_view::npos) end = relPath.size();
        std::string_view part = relPath.substr(start, end - start);
        if (!part.empty() && part != ".") {
            const auto& index = dirIndex(cur);
            auto it = index.find(toLowerAscii(part));
            if (it == index.end()) return std::nullopt;
            cur /= it->second;
        }
        start = end + 1;
    }
    return cur;
}

std::optional<Bytes> Vfs::tryRead(std::string_view relPath) const {
    auto path = resolve(relPath);
    if (!path) return std::nullopt;
    std::ifstream in(*path, std::ios::binary);
    if (!in) return std::nullopt;
    in.seekg(0, std::ios::end);
    auto size = in.tellg();
    if (size < 0) return std::nullopt;
    in.seekg(0, std::ios::beg);
    Bytes data(static_cast<std::size_t>(size));
    if (!data.empty() && !in.read(reinterpret_cast<char*>(data.data()), size)) return std::nullopt;
    return data;
}

Bytes Vfs::read(std::string_view relPath) const {
    auto data = tryRead(relPath);
    if (!data) throw std::runtime_error("cannot read game file: " + std::string(relPath));
    return std::move(*data);
}

std::vector<std::string> Vfs::list(std::string_view relDir) const {
    std::vector<std::string> out;
    auto dir = resolve(relDir);
    if (!dir) return out;
    for (const auto& [lower, real] : dirIndex(*dir)) out.push_back(real);
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) {
        return toLowerAscii(a) < toLowerAscii(b);
    });
    return out;
}

}  // namespace s2
