#pragma once

#include "common.h"

namespace pogue {

constexpr int STATE_SLOTS = 10;

struct Launch
{
  std::string path, title;
  int state = 0; // a slot from 1, or 0
  bool windowed = false;
};
// Runs a game until it is closed. Returns the exit status
int Play(const Launch& launch);

} // namespace pogue
