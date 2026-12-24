// The menu, the title bar and what else lies over the game. The window's thread gives the pictures, and the core's own thread
// draws them with the frame (core.h).
#pragma once

#include "common.h"

#include <pogue_overlay.h>

namespace pogue::draw {

// The window's size in pixels and how many of its rows at the top aren't the game's
void SetWindow(int width, int height, int top);
// What lies over the game from now on. `loading`: a ring of dots turns where the picture will be.
// Returns whether anything looks different
bool Show(PogueOverlay* overlay, bool loading);
// The last frame is to be shown again; the core has to be woken for it
void AskForRedraw();
// Vulkan has the window
bool HasSurface();

// Milliseconds since something was shown in the window
int64_t Idle();
// Where the game's own picture is in the window
struct Rect { int left, top, right, bottom; };
Rect Picture();

// Pictures of the game: whether the one asked for was written; nothing while it isn't done
std::optional<bool> PictureDone(const std::string& path);

} // namespace pogue::draw
