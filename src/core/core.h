// What Dolphin's core, as changed by patches/, asks of the program around it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

class SoundStream;

namespace pogue {

// ---- the picture

// The window's size in pixels, and how many of its rows at the top aren't the game's. Any thread
void WindowSize(int* width, int* height);
int Top();
// Whether that has changed since the last call
bool Resized();
// Vulkan has the window. Until then nothing else may read the desktop's messages.
void SurfaceMade();
// Whether the last frame is to be shown again: something over it moves, and the game may have no new one
bool WantsRedraw();
// Draws over the frame, on the thread that draws; and before that thread's graphics end
void DrawOver(int width, int height);
void EndDrawing();
// A picture of the game was asked for
void PictureWritten(const std::string& path, bool worked);

// ---- the rest

// Waits until a file's content is on the disk. While the program ends it doesn't: the memory card needs that time
bool OnDisk(int file);
void StateSaved(const std::string& path, bool worked);
void StateLoaded(bool worked);
std::unique_ptr<SoundStream> MakeSound();
// Whether the memory card's file was written, after each try
void CardWritten(bool worked);
// It is being written now
void CardWriting();
// The game went back to the console's own menu, which there is none of
void LeftForMenu();

// ---- the network adapter's cable (lan.cpp)

namespace lan {

constexpr size_t LONGEST_FRAME = 1518;
// From the first call the copy looks for others. `arrived` is called for each frame, on a thread of its own; null: no more
void Plug(void (*arrived)(const uint8_t* frame, size_t size));
void SendFrame(const uint8_t* frame, size_t size);

} // namespace lan

} // namespace pogue
