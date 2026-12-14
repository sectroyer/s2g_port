// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/port_texts.h"

#include "core/text_encoding.h"

#include <array>

namespace s2 {

namespace {

struct Pair {
    const char* en;
    const char* pl;  // UTF-8
};

constexpr std::array<Pair, static_cast<std::size_t>(PortText::Count)> kTexts = {{
    {"Network game", "Gra w sieci"},
    {"Host a game", "Załóż grę"},
    {"Games on the network:", "Gry w sieci:"},
    {"searching ...", "szukam ..."},
    {"Join by address:", "Dołącz pod adresem:"},
    {"Join", "Dołącz"},
    {"This device:", "To urządzenie:"},
    {"Network", "Sieć"},
    {"The host starts the game", "Grę rozpoczyna gospodarz"},
    {"Connecting ...", "Łączenie ..."},
    {"%s joined the game", "%s dołącza do gry"},
    {"%s left the game, the computer plays on", "%s opuszcza grę, dalej gra komputer"},
    {"Waiting for: %s", "Czekam na: %s"},
    {"The games on the devices differ (step %d): the game stops", "Gry na urządzeniach się różnią (krok %d): gra stoi"},
    {"The host left the game", "Gospodarz opuścił grę"},
    {"Saved", "Zapisane"},
}};

}  // namespace

bool polishEdition(const TextArchive* names) {
    return names && names->strings.size() > 172 && names->strings[172] && *names->strings[172] == "Komputer";
}

std::string portText(PortText t, bool polish) {
    const Pair& p = kTexts[static_cast<std::size_t>(t)];
    return utf8ToGameText(polish ? p.pl : p.en);
}

std::string portText(PortText t, bool polish, const std::string& arg) {
    std::string s = portText(t, polish);
    for (const char* f : {"%s", "%d"})
        if (auto at = s.find(f); at != std::string::npos) return s.replace(at, 2, arg);
    return s;
}

}  // namespace s2
