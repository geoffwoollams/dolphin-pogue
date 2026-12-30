// Downloadable content for Wii games: .wad files that belong to a game that is elsewhere.
#pragma once

#include "discs.h"

namespace pogue {

// A title's number says so
constexpr bool IsContent(uint64_t title) { return title >> 32 == 0x00010005; }

// list PATH [--game GAME]. Returns what the program ends with, and -1 for something it doesn't know
int Content(const std::vector<std::string>& args);

// Lets the game use what is at these paths where it is. What can't be used is named in the log
void UseContent(const std::vector<std::string>& paths, const Game& game);

} // namespace pogue
