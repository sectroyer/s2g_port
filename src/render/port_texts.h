// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"

#include <string>

namespace s2 {

// The port's own texts, for what the game has no text for (network play):
// in the language of the player's edition, English or Polish (the editions
// at hand). Returned in the game's own letters, ready for its fonts.
enum class PortText {
    NetworkGame,     // the main menu's entry and the screen's title
    HostGame,
    GamesFound,
    Searching,
    JoinAddress,
    Join,
    ThisDevice,
    NetworkPlayer,   // the setup's mode for a player on another device
    HostStarts,      // a joined device's setup: who starts
    Connecting,
    PlayerJoined,    // %s
    PlayerLeft,      // %s
    WaitingFor,      // %s
    Desync,          // %d: the step
    HostLeft,
    SavedGames,      // the map choice's tab of saved games (network play)
    Count
};

// Whether the edition's texts are Polish (NAMES.ENG 172 is "Komputer").
bool polishEdition(const TextArchive* names);
std::string portText(PortText t, bool polish);
// With its one %s or %d filled in.
std::string portText(PortText t, bool polish, const std::string& arg);

}  // namespace s2
