// Ends the program when it is asked to end and the window's thread doesn't get there: it waits for the console's thread, a
// driver or a disk that doesn't answer.
#pragma once

#include <cstdint>

namespace pogue::watch {

// The window's thread calls it, before there is a window
void Start();

// The program should end. For signal handlers too
void End();
// The window's thread is at it, and Quit's own limit counts from here on
void Arrived();

// While one of these lives, the window's thread uses neither SDL's window and events nor the overlay. When that takes longer
// than a second, the events are looked at in its place
struct Away
{
  Away();
  ~Away();
  Away(const Away&) = delete;
  Away& operator=(const Away&) = delete;
};

// Whether the player wants out, by what waits to be dealt with
void Look(bool (*wants_out)());

} // namespace pogue::watch
