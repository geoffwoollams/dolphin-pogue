// The controllers, the keyboard and the mouse, by player. pads.h makes the console's controllers of them.
#pragma once

#include "common.h"

#include <pogue_overlay_sdl3.h>

#include <SDL3/SDL.h>

namespace pogue {

// --player's DEVICE=N. Returns whether it makes sense
bool AddPlayer(const std::string& value);
// --only-players: other devices than --player's are ignored, and those are heard though the window isn't in front
void OnlyPlayers();
int PrintControllers();

namespace input {

// A player's devices together, as one gamepad of SDL's
struct Pad
{
  unsigned buttons = 0; // a bit for each of SDL_GAMEPAD_BUTTON_SOUTH...
  int axes[SDL_GAMEPAD_AXIS_COUNT] = {};
  bool moves = false;   // gyro and accel are a controller's own: SDL's directions, in radians a second and metres a second squared
  float gyro[3] = {}, accel[3] = {0, SDL_STANDARD_GRAVITY, 0};
};

struct Mouse
{
  float x = 0, y = 0; // in the window
  bool moved = false;
  unsigned buttons = 0; // 1 << SDL_BUTTON_LEFT...
};

// Before SDL looks for controllers. From then on it looks at them only in SDL_UpdateJoysticks
void Prepare();
// After that, and before SDL looks for controllers. The helper has SDL keep to those that are this copy's now
void Share(PogueOverlaySDL3* helper);
void Open(bool rumble, bool motion);
void Close();

// Whether it isn't from a device this copy ignores. For a controller that was just plugged in, ask after Event()
bool IsForUs(const SDL_Event& event);

void Event(const SDL_Event& event);
// The menu has the input: nothing is held, and nothing shakes
void LetGo();
// The game has it again: the sticks are where they are
void TakeUp();

// The players with a controller, a bit each. Player 1 always has one
unsigned Players();
bool HasController();
Pad State(int player);
// The mouse is one player's, the one with the keyboard. `moved`: since this was last called
Mouse TakeMouse();
int MousePlayer();
void Rumble(int player, uint16_t strong, uint16_t weak);

} // namespace input
} // namespace pogue
