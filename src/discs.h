// The games at a path: discs, installable titles and programs, told apart by what is in them.
#pragma once

#include "common.h"

namespace DiscIO { class Volume; }

namespace pogue {

struct Image
{
  int width = 0, height = 0;
  std::vector<uint32_t> pixels; // 0xAARRGGBB, not premultiplied
  bool Empty() const { return pixels.empty(); }
};

enum class Kind { DISC, TITLE, PROGRAM };

struct Game
{
  Kind kind = Kind::DISC;
  bool wii = false;
  std::string name, id, region; // id: GXXE01; empty for a program
  int revision = 0;
  uint64_t title = 0;           // a Wii title's number
  std::vector<fs::path> discs;  // in order; or the one file
  std::vector<int> numbers;     // each one's number, from 1
  Image banner;

  // What its saves are kept under
  std::string Key() const;
};

struct Problem { std::string code, message; };

// In the player's language if it has that; may be empty
std::string NameOf(const DiscIO::Volume& volume);
// Several discs of one game are one. Empty: `problem` says why
std::vector<Game> FindGames(const std::string& path, bool banners, Problem* problem);
// The game a file is of, with its other discs beside it; `first`: which of them the file is
std::optional<Game> GameToPlay(const std::string& path, size_t* first, Problem* problem);
int PrintGames(const std::string& path, const std::string& icons);

} // namespace pogue
