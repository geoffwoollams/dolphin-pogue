// dolphin-pogue: Dolphin's GameCube and Wii in a window of its own, for Pogue to run games with.
#include "common.h"
#include "discs.h"
#include "content.h"
#include "game.h"
#include "input.h"
#include "saves.h"
#include "settings.h"

#include "pogue_update.h"

#include <csignal>
#include <cstdlib>
#include <cstdio>

namespace pogue {

static constexpr char USAGE[] =
  "dolphin-pogue runs GameCube and Wii games.\n"
  "\n"
  "  dolphin-pogue info PATH [--icons FOLDER]   the games at PATH, as JSON\n"
  "  dolphin-pogue saves PATH                   where the saves of the game at PATH are, as JSON\n"
  "  dolphin-pogue settings                     what --set takes, as JSON\n"
  "  dolphin-pogue controllers                  the controllers plugged in, as JSON\n"
  "  dolphin-pogue content list PATH [--game GAME]\n"
  "                                             the downloadable content at PATH, as JSON\n"
  "  dolphin-pogue launch PATH [OPTION...]      runs a game until it is closed\n"
  "      --title NAME         the window's title\n"
  "      --player DEVICE=N    gives a controller's id, or keyboard, to player N; the rest are player 1's\n"
  "      --only-players       the rest are nobody's: this copy ignores them, the keyboard and mouse included\n"
  "      --state N            goes on from the saved state N\n"
  "      --content PATH       downloadable content, used from where it is; more than one can be given\n"
  "      --windowed           starts in a window rather than full screen\n"
  "      --set NAME=VALUE     a setting\n"
  "  dolphin-pogue version\n"
  "  dolphin-pogue update                   gets the newest release and puts it in this one's place\n";

static int Usage()
{
  std::fputs(USAGE, stderr);
  return 2;
}

static int Main(int argc, char** argv)
{
  if (argc < 2) return Usage();
  const std::string command = argv[1];
  if (command == "content")
  {
    const int status = Content(std::vector<std::string>(argv + 2, argv + argc));
    return status < 0 ? Usage() : status;
  }
  Launch launch;
  std::vector<std::string> rest;
  std::string icons;
  for (int i = 2; i < argc; ++i)
  {
    const std::string arg = argv[i];
    if (arg == "--windowed")
    {
      launch.windowed = true;
      continue;
    }
    if (command == "launch" && arg == "--only-players")
    {
      OnlyPlayers();
      continue;
    }
    if (arg.compare(0, 2, "--") != 0)
    {
      rest.push_back(arg);
      continue;
    }
    if (++i == argc) return Usage();
    const std::string value = argv[i];
    if (command == "info" && arg == "--icons") icons = value;
    else if (command == "saves" && arg == "--set")
    {
      if (const std::string wrong = Set(value); !wrong.empty()) return Fail("bad-setting", wrong);
    }
    else if (command != "launch") return Usage();
    else if (arg == "--title") launch.title = value;
    else if (arg == "--content") launch.content.push_back(value);
    else if (arg == "--player")
    {
      if (!AddPlayer(value)) return Fail("bad-player", "--player takes DEVICE=N, with N from 1 to 4, not " + value);
    }
    else if (arg == "--state")
    {
      if (value.size() > 2 || value.find_first_not_of("0123456789") != value.npos || (launch.state = std::atoi(value.c_str())) < 1 ||
          launch.state > STATE_SLOTS)
        return Fail("bad-state", "--state takes a number from 1 to " + std::to_string(STATE_SLOTS) + ", not " + value);
    }
    else if (arg == "--set")
    {
      if (const std::string wrong = Set(value); !wrong.empty()) return Fail("bad-setting", wrong);
    }
    else return Usage();
  }
  if (command == "version" && rest.empty())
  {
    std::puts(DOLPHIN_POGUE_VERSION);
    return 0;
  }
  if (command == "update" && argc == 2)
  {
    PogueUpdate update{};
    update.name = "dolphin-pogue";
    update.version = DOLPHIN_POGUE_VERSION;
    return pogue_update(&update);
  }
  if (command == "info" && rest.size() == 1) return PrintGames(rest[0], icons);
  if (command == "saves" && rest.size() == 1) return PrintSaves(rest[0]);
  if (command == "settings" && rest.empty()) return PrintSettings();
  if (command == "controllers" && rest.empty()) return PrintControllers();
  if (command == "launch" && rest.size() == 1)
  {
    launch.path = rest[0];
    return Play(launch);
  }
  return Usage();
}

} // namespace pogue

int main(int argc, char** argv)
{
  std::signal(SIGPIPE, SIG_IGN);
  return pogue::Main(argc, argv);
}
