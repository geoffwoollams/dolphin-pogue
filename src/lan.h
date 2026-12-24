// GameCube games with a LAN mode, played between copies: here, on the networks this computer is on, and at given addresses.
#pragma once

#include "common.h"

namespace pogue::lan {

struct Setup
{
  std::string game;            // only copies with the same game meet: its ID without the region's letter
  std::string peers;           // the setting lan_peers
  fs::path folder;             // where this copy's address is kept
  bool only_group = false;     // only with copies of the same process group
};
// Before the game starts. Nothing is opened until the game uses its network adapter
void Start(const Setup& setup);
void Stop();
// Whether the game is being played with others: it sent something, and was sent something, in the last 3 seconds
bool Playing();

} // namespace pogue::lan
