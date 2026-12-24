// Where a game's saves are, and the console's own memory: memory cards, Wii titles' folders, the nickname.
#pragma once

#include "discs.h"

namespace pogue {

// Tells the core, before the game starts
void UseSaves(const Game& game, const fs::path& data);
int PrintSaves(const std::string& path);

} // namespace pogue
