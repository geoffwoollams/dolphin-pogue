// The graphics cards, before anything is drawn: which one, and what for.
#pragma once

#include "common.h"

namespace pogue {

struct Card
{
  bool vulkan = false; // there is one for Vulkan
  int number = 0;      // in Vulkan's list
  bool software = false; // the processor draws
  int memory = 0;      // its own, in MiB; 0 for a processor's graphics
  std::string name;
};
Card FindCard();

} // namespace pogue
