#include "saves.h"

#include "names.h"
#include "settings.h"

#include "Common/Config/Config.h"
#include "Core/Config/MainSettings.h"
#include "Core/HW/EXI/EXI_Device.h"
#include "Core/IOS/IOS.h"
#include "Core/SysConf.h"

#include <cstdio>

namespace pogue {

namespace {

fs::path CardFolder(const Game& game) { return fs::path("cards") / (Get("memory_card") == "shared" ? "shared" : game.Key()); }

// The console's nickname, which games show and greet by: ten letters and how many there are
void SetNickname(const fs::path& data)
{
  const std::string folder = data.string();
  NamesSetup setup{};
  setup.given = Get("player_name").c_str(), setup.folder = folder.c_str(), setup.id = 1, setup.players = 1;
  setup.log = [](const char* line) { Log("%s", line); };
  names_start(&setup);
  char name[NAMES_LONGEST + 1] = "";
  names_player(1, name);
  const std::string_view text = std::string_view(name).substr(0, 10);
  if (text.empty()) return;
  std::vector<u8> entry(22);
  for (size_t i = 0; i < text.size(); ++i) entry[i * 2 + 1] = u8(text[i]);
  entry[21] = u8(text.size());
  IOS::HLE::Kernel console;
  SysConf settings(console.GetFS());
  settings.GetOrAddEntry("IPL.NIK", SysConf::Entry::Type::SmallArray)->bytes = std::move(entry);
  if (!settings.Save()) Log("error the console's nickname can't be kept");
}

} // namespace

void UseSaves(const Game& game, const fs::path& data)
{
  if (game.wii) SetNickname(data);
  const fs::path folder = data / CardFolder(game);
  std::error_code error;
  fs::create_directories(folder, error);
  using ExpansionInterface::EXIDeviceType;
  Config::SetBase(Config::MAIN_SLOT_A, EXIDeviceType::MemoryCard);
  Config::SetBase(Config::MAIN_SLOT_B, EXIDeviceType::None);
  Config::SetBase(Config::MAIN_MEMCARD_A_PATH, (folder / "card.raw").string());
  // 251 blocks, which every game knows; 1019 for all of them together
  Config::SetBase(Config::MAIN_MEMORY_CARD_SIZE, Get("memory_card") == "shared" ? 4 : 2);
}

int PrintSaves(const std::string& path)
{
  Problem problem;
  size_t first;
  const std::optional<Game> game = GameToPlay(path, &first, &problem);
  if (!game) return Fail(problem.code.c_str(), problem.message);
  Json json;
  json.Open('{').Key("saves").Open('[');
  if (game->wii && game->title)
  {
    char folder[64];
    std::snprintf(folder, sizeof folder, "nand/title/%08x/%08x/data", unsigned(game->title >> 32), unsigned(game->title));
    json.Text(folder);
  }
  if (!game->wii) json.Text(CardFolder(*game).string());
  json.Close(']').Key("shared").Bool(!game->wii && Get("memory_card") == "shared").Close('}').Print();
  return 0;
}

} // namespace pogue
