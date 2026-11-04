// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/rtx.h"

#include <cctype>
#include <cstdlib>

namespace s2 {

std::vector<RtxCommand> parseRtx(ByteSpan data) {
    std::vector<RtxCommand> out;
    std::string section;
    std::size_t p = 0;
    while (p < data.size()) {
        std::size_t end = p;
        while (end < data.size() && data[end] != '\n') ++end;
        std::string line(data.begin() + static_cast<std::ptrdiff_t>(p), data.begin() + static_cast<std::ptrdiff_t>(end));
        p = end + 1;
        std::size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i >= line.size()) continue;
        if (line[i] == '[') {
            std::size_t close = line.find(']', i);
            section = line.substr(i + 1, close == std::string::npos ? std::string::npos : close - i - 1);
            continue;
        }
        if (line[i] != '!') continue;
        RtxCommand c;
        c.section = section;
        ++i;
        while (i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_')) c.name += line[i++];
        // Integer arguments, separated by blanks and commas.
        while (i < line.size()) {
            char ch = line[i];
            if (ch == '-' || std::isdigit(static_cast<unsigned char>(ch))) {
                char* stop = nullptr;
                long v = std::strtol(line.c_str() + i, &stop, 10);
                c.args.push_back(static_cast<int>(v));
                i = static_cast<std::size_t>(stop - line.c_str());
                if (i == 0) break;
            } else {
                ++i;
            }
        }
        out.push_back(std::move(c));
    }
    return out;
}

}  // namespace s2
