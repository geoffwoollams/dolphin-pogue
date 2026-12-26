// What Dolphin's core needs of a program besides pictures: its messages, its log, and the sound device.
#pragma once

#include "common.h"

namespace pogue::host {

// The core's messages go to log.txt. After its log has been started
void TakeMessages();
// The game stopped by itself, or the console was turned off
bool GameStopped();
// How often the sound device asked for more, and how often there was none
void Sound(uint32_t* asked, uint32_t* gaps);
// Whether the window is in front
void SetFocus(bool focus);
// Whether the memory card's last changes couldn't be written
bool CardFailed();
// The program ends: a state's file isn't waited for on the disk any more
void End();
// How the last state asked for went; nothing until it is done
std::optional<bool> Saved();
std::optional<bool> Loaded();

} // namespace pogue::host
