// For tests: plays a game by itself, from the file DOLPHIN_POGUE_SCRIPT names.
// Its controllers are SDL's virtual ones, which no other program sees.
#pragma once

#include "common.h"

#include <SDL3/SDL_video.h>

namespace pogue::script {

// Before SDL starts. False if there is a script and it can't be read
bool Read();
bool Active();
void Start(SDL_Window* window);
// The commands due by `turn`, a sixtieth of a second of the game's time: those for the controllers are done here, and
// `other` is called with the rest
void Run(long turn, void (*other)(const std::vector<std::string>& words));

} // namespace pogue::script
