// The players' controllers as the console's: GameCube controllers, and Wii Remotes with what a game wants in them.
#pragma once

#include "common.h"

namespace pogue::pads {

enum Style { REMOTE, SIDEWAYS, NUNCHUK, CLASSIC, GAMECUBE, STYLES };
const char* Name(Style style);
// What suits this game
Style Suits(const std::string& game_id);

struct Setup
{
  bool wii = false;
  bool program = false; // homebrew takes whatever is there
  bool real_remotes = false;
  bool motion = false;
  Style style = NUNCHUK;
};
// Before the core's controllers start: writes what each button does into its settings
void Write(const Setup& setup);
// After that
void Start();
// Another style while a game runs
void Change(Style style);
Style Now();

// The players there are, a bit each
void SetPlayers(unsigned mask);
// Gives the core what the players do, and the controllers what the game does with them; often
void Update(bool game_has_input);
// Whether a stick or a movement moves a pointer, which goes evenly only if Update comes more often than the game looks
bool Pointing();
// How the game shakes a player's controller, 0 to 1
double Shaking(int player);

} // namespace pogue::pads
