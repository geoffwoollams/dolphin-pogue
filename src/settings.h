// The settings --set takes. A few have names of their own, for players; core.SYSTEM.SECTION.KEY is any of Dolphin's.
#pragma once

#include "common.h"

namespace pogue {

// Takes NAME=VALUE; returns what is wrong with it, or nothing
std::string Set(const std::string& text);
const std::string& Get(const std::string& name);
bool On(const std::string& name);
int PrintSettings();

// The Wii's number for the player's language
int Language();
// Tells Dolphin all of them, before a game starts. `lines` of the display; `memory` of the graphics card in MiB, 0 for a processor's
struct Computer { int adapter = 0, lines = 1080, memory = 0; bool vulkan = true, software = false; };
void Configure(const Computer& computer);

} // namespace pogue
