#include "discs.h"

#include "banner.h"
#include "content.h"
#include "core.h"
#include "settings.h"

#include "Core/Boot/DolReader.h"
#include "Core/IOS/ES/Formats.h"
#include "DiscIO/Blob.h"
#include "DiscIO/DiscUtils.h"
#include "DiscIO/Filesystem.h"
#include "DiscIO/VolumeDisc.h"
#include "DiscIO/VolumeWad.h"

#include <SDL3/SDL_surface.h>

#include <unistd.h>

#include <algorithm>
#include <cinttypes>
#include <cstring>
#include <fstream>
#include <map>

namespace pogue {

namespace {

constexpr int DEEPEST = 12; // folders in folders that are looked in
constexpr uint64_t MOST_BANNER = 16 << 20;

const char* RegionName(DiscIO::Region region)
{
  switch (region)
  {
    case DiscIO::Region::NTSC_J: return "NTSC-J";
    case DiscIO::Region::NTSC_U: return "NTSC-U";
    case DiscIO::Region::PAL: return "PAL";
    case DiscIO::Region::NTSC_K: return "NTSC-K";
    default: return "";
  }
}

std::string Plain(const std::string& text)
{
  std::string out;
  for (const char c : text) out += uint8_t(c) < 0x20 ? ' ' : c;
  while (out.find("  ") != out.npos) out.erase(out.find("  "), 1);
  const size_t start = out.find_first_not_of(' ');
  return start == out.npos ? "" : out.substr(start, out.find_last_not_of(' ') + 1 - start);
}

} // namespace

std::string NameOf(const DiscIO::Volume& volume)
{
  for (const auto& names : {volume.GetLongNames(), volume.GetShortNames()})
  {
    for (const DiscIO::Language language : {DiscIO::Language(Language()), DiscIO::Language::English, DiscIO::Language::Japanese})
      if (const auto it = names.find(language); it != names.end())
        if (const std::string name = Plain(it->second); !name.empty() && ValidUtf8(name)) return name;
    for (const auto& [language, text] : names)
      if (const std::string name = Plain(text); !name.empty() && ValidUtf8(name)) return name;
  }
  const std::string name = Plain(volume.GetInternalName());
  return ValidUtf8(name) ? name : "";
}

namespace {

// Where the last file of a folder ends on the disc
uint64_t EndOf(const DiscIO::FileInfo& folder)
{
  uint64_t end = 0;
  for (const DiscIO::FileInfo& file : folder)
    end = std::max(end, file.IsDirectory() ? EndOf(file) : file.GetSize() ? file.GetOffset() + file.GetSize() : 0);
  return end;
}

// Whether every file is there to its end: an image cut short has them in its directory, but not in it
bool Whole(const DiscIO::Volume& volume)
{
  const DiscIO::Partition partition = volume.GetGamePartition();
  const DiscIO::FileSystem* files = volume.GetFileSystem(partition);
  if (!files || !files->IsValid()) return false;
  const uint64_t end = EndOf(files->GetRoot());
  return !end || volume.PartitionOffsetToRawOffset(end - 1, partition) < volume.GetDataSize();
}

Image BannerOf(const DiscIO::Volume& volume, bool wii)
{
  Image image;
  if (!wii)
  {
    uint32_t width = 0, height = 0;
    std::vector<u32> pixels = volume.GetBanner(&width, &height);
    if (pixels.size() == size_t(width) * height) image.width = int(width), image.height = int(height), image.pixels.assign(pixels.begin(), pixels.end());
    return image;
  }
  if (volume.GetVolumeType() == DiscIO::Platform::WiiWAD) return ReadWiiBanner(volume.GetContent(0));
  const DiscIO::Partition partition = volume.GetGamePartition();
  const DiscIO::FileSystem* files = volume.GetFileSystem(partition);
  const auto file = files && files->IsValid() ? files->FindFileInfo("opening.bnr") : nullptr;
  if (!file || file->IsDirectory() || file->GetSize() > MOST_BANNER) return image;
  std::vector<uint8_t> data(file->GetSize());
  if (!volume.Read(file->GetOffset(), data.size(), data.data(), partition)) return image;
  return ReadWiiBanner(data);
}

std::optional<Game> ReadGame(const fs::path& path, bool banner, Problem* problem)
{
  const std::string shown = path.string();
  if (access(path.c_str(), R_OK))
  {
    *problem = {"no-permission", "the game's files can't be read: " + shown};
    return {};
  }
  Game game;
  game.discs = {path};
  game.numbers = {1};
  std::unique_ptr<DiscIO::Volume> volume;
  if (auto reader = DiscIO::CreateBlobReader(path.string())) volume = DiscIO::CreateVolume(std::move(reader));
  if (!volume)
  {
    // A program has nothing that says what it is, so its name has to as well
    const std::string ending = Lower(path.extension().string());
    std::error_code error;
    if (ending == ".dol" && fs::file_size(path, error) <= 64 << 20)
    {
      const DolReader program(path.string());
      if (program.IsValid())
      {
        game.kind = Kind::PROGRAM;
        game.wii = program.IsWii();
        game.name = path.stem().string();
        return game;
      }
    }
    for (const char* known : {".rvz", ".wia", ".gcz", ".wbfs", ".ciso", ".gcm", ".wad", ".dol"})
      if (ending == known)
      {
        *problem = {"incomplete", "the game's files are damaged or incomplete: " + shown};
        return {};
      }
    *problem = {"not-a-game", "not a GameCube or Wii game: " + shown};
    return {};
  }
  const DiscIO::Platform platform = volume->GetVolumeType();
  if (platform != DiscIO::Platform::GameCubeDisc && platform != DiscIO::Platform::WiiDisc && platform != DiscIO::Platform::WiiWAD)
  {
    *problem = {"not-a-game", "not a GameCube or Wii game: " + shown};
    return {};
  }
  game.wii = platform != DiscIO::Platform::GameCubeDisc;
  game.kind = platform == DiscIO::Platform::WiiWAD ? Kind::TITLE : Kind::DISC;
  game.id = volume->GetGameID(game.kind == Kind::DISC ? volume->GetGamePartition() : DiscIO::PARTITION_NONE);
  if (game.id.size() < 4) game.id = volume->GetGameID();
  game.region = RegionName(volume->GetRegion());
  game.revision = volume->GetRevision().value_or(0);
  game.title = volume->GetTitleID().value_or(0);
  if (game.kind == Kind::TITLE && IsContent(game.title))
  {
    *problem = {"not-a-game", "it belongs to a game, and is none itself: " + shown};
    return {};
  }
  game.numbers = {volume->GetDiscNumber().value_or(0) + 1};
  const bool good = game.kind == Kind::DISC ? Whole(*volume) : game.title && !volume->GetContent(0).empty();
  if (!good || game.id.empty())
  {
    *problem = {"incomplete", "the game's files are damaged or incomplete: " + shown};
    return {};
  }
  game.name = NameOf(*volume);
  if (game.name.empty()) game.name = path.stem().string();
  if (banner) game.banner = BannerOf(*volume, game.wii);
  return game;
}

bool LooksLikeGame(const fs::path& path)
{
  const std::string ending = Lower(path.extension().string());
  for (const char* known : {".iso", ".gcm", ".rvz", ".wbfs", ".wia", ".ciso", ".gcz", ".wad", ".dol"})
    if (ending == known) return true;
  return false;
}

// Whether the first bytes of a file already say so, before it is opened as a disc: a compressed one has tables to unpack first
bool IsAnotherGame(const fs::path& file, const std::string& id)
{
  constexpr size_t PACKED = 0x58; // where the disc's first bytes are in an .rvz or .wia
  char start[PACKED + 6] = "";
  std::ifstream stream;
  stream.rdbuf()->pubsetbuf(nullptr, 0); // (no more than that is read)
  stream.open(file, std::ios::binary);
  if (!stream.read(start, sizeof start)) return false;
  const auto has = [&](size_t at, const char* what) { return !std::memcmp(start + at, what, 4); };
  const bool packed = has(0, "RVZ\1") || has(0, "WIA\1");
  if (!packed && !has(0x18, "\x5D\x1C\x9E\xA3") && !has(0x1C, "\xC2\x33\x9F\x3D")) return false;
  const char* const theirs = start + (packed ? PACKED : 0);
  return id != std::string(theirs, strnlen(theirs, 6));
}

// The discs of a game, which have one ID and a number each, become one. A second copy of the same disc is a game of its own
void Join(std::vector<Game>* games)
{
  std::vector<Game> joined;
  for (Game& game : *games)
  {
    Game* with = nullptr;
    for (Game& other : joined)
      if (game.kind == Kind::DISC && other.kind == Kind::DISC && other.id == game.id && other.wii == game.wii && other.region == game.region &&
          std::find(other.numbers.begin(), other.numbers.end(), game.numbers[0]) == other.numbers.end())
      {
        with = &other;
        break;
      }
    if (!with)
    {
      joined.push_back(std::move(game));
      continue;
    }
    const auto at = std::upper_bound(with->numbers.begin(), with->numbers.end(), game.numbers[0]) - with->numbers.begin();
    with->numbers.insert(with->numbers.begin() + at, game.numbers[0]);
    with->discs.insert(with->discs.begin() + at, game.discs[0]);
    if (!at) with->name = game.name, with->banner = std::move(game.banner), with->revision = game.revision;
  }
  *games = std::move(joined);
}

void Search(const fs::path& folder, int depth, bool banners, std::vector<Game>* games, Problem* problem)
{
  std::vector<fs::path> files, folders;
  std::error_code error;
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
  {
    std::error_code each;
    if (it->is_directory(each) && !it->is_symlink(each)) folders.push_back(it->path());
    else if (it->is_regular_file(each) && LooksLikeGame(it->path())) files.push_back(it->path());
  }
  std::sort(files.begin(), files.end());
  std::sort(folders.begin(), folders.end());
  for (const fs::path& file : files)
  {
    Problem why;
    if (auto game = ReadGame(file, banners, &why)) games->push_back(std::move(*game));
    else if (why.code != "not-a-game" || Lower(file.extension().string()) != ".wad") *problem = why;
  }
  if (depth < DEEPEST)
    for (const fs::path& each : folders) Search(each, depth + 1, banners, games, problem);
}

} // namespace

std::string Game::Key() const
{
  std::string key = id;
  if (kind == Kind::PROGRAM) key = "program-" + discs[0].stem().string();
  for (char& c : key)
    if (uint8_t(c) <= ' ' || c == '/' || c == 0x7F) c = '_';
  return key;
}

std::vector<Game> FindGames(const std::string& given, bool banners, Problem* problem)
{
  std::error_code error;
  const fs::path path = fs::absolute(given, error).lexically_normal();
  const fs::file_status status = fs::status(path, error);
  std::vector<Game> games;
  if (!fs::exists(status))
  {
    *problem = {"no-file", "the game's files are missing"};
    return games;
  }
  *problem = {"no-game", "no GameCube or Wii game was found there"};
  if (fs::is_directory(status))
  {
    if (access(path.c_str(), R_OK | X_OK)) *problem = {"no-permission", "the folder can't be read: " + path.string()};
    else Search(path.has_filename() ? path : path.parent_path(), 0, banners, &games, problem);
    Join(&games);
  }
  else if (auto game = ReadGame(path, banners, problem)) games.push_back(std::move(*game));
  return games;
}

std::optional<Game> GameToPlay(const std::string& path, size_t* first, Problem* problem)
{
  *first = 0;
  std::vector<Game> games = FindGames(path, false, problem);
  if (games.empty()) return {};
  if (games.size() > 1)
  {
    *problem = {"several-games", "there are several games in " + path + ": info gives the path of each"};
    return {};
  }
  std::error_code error;
  Game game = std::move(games[0]);
  if (game.kind != Kind::DISC || fs::is_directory(path, error)) return game;
  // Its other discs, if they lie beside it
  std::vector<Game> all = {game};
  Problem ignored;
  std::vector<fs::path> files;
  for (fs::directory_iterator it(game.discs[0].parent_path(), error), end; !error && it != end; it.increment(error))
    if (std::error_code each; it->path() != game.discs[0] && it->is_regular_file(each) && LooksLikeGame(it->path())) files.push_back(it->path());
  std::sort(files.begin(), files.end());
  for (const fs::path& file : files)
  {
    // (only the first bytes are looked at here: a folder can have hundreds of games)
    if (IsAnotherGame(file, game.id)) continue;
    const auto reader = DiscIO::CreateBlobReader(file.string());
    char id[7] = "";
    uint8_t number = 0;
    if (!reader || !reader->Read(0, 6, reinterpret_cast<u8*>(id)) || !reader->Read(6, 1, &number) || game.id != id || number + 1 == game.numbers[0]) continue;
    if (auto other = ReadGame(file, false, &ignored)) all.push_back(std::move(*other));
  }
  Join(&all);
  const fs::path given = game.discs[0];
  game = std::move(all[0]);
  *first = size_t(std::find(game.discs.begin(), game.discs.end(), given) - game.discs.begin());
  return game;
}

int PrintGames(const std::string& path, const std::string& icons)
{
  Problem problem;
  const std::vector<Game> games = FindGames(path, !icons.empty(), &problem);
  // A folder with no games in it is no mistake
  if (games.empty() && problem.code != "no-game") return Fail(problem.code.c_str(), problem.message);
  std::error_code error;
  if (!icons.empty()) fs::create_directories(icons, error);
  Json json;
  json.Open('[');
  for (const Game& game : games)
  {
    json.Open('{').Key("path").Text(game.discs[0].string()).Key("name").Text(game.name).Key("system").Text(game.wii ? "wii" : "gamecube");
    json.Key("id").Text(game.id).Key("region");
    if (game.region.empty()) json.Null();
    else json.Text(game.region);
    json.Key("disc").Number(game.numbers[0]).Key("revision").Number(game.revision).Key("discs").Open('[');
    for (const fs::path& disc : game.discs) json.Text(disc.string());
    json.Close(']').Key("icon");
    std::string icon;
    if (!icons.empty() && !game.banner.Empty())
    {
      const fs::path file = fs::absolute(icons, error) / (game.Key() + ".png");
      SDL_Surface* picture = SDL_CreateSurfaceFrom(game.banner.width, game.banner.height, SDL_PIXELFORMAT_ARGB8888,
                                                   const_cast<uint32_t*>(game.banner.pixels.data()), game.banner.width * 4);
      SDL_Surface* plain = picture ? SDL_ConvertSurface(picture, SDL_PIXELFORMAT_RGBA32) : nullptr;
      if (plain && SDL_SavePNG(plain, file.c_str())) icon = file.string();
      SDL_DestroySurface(plain);
      SDL_DestroySurface(picture);
    }
    if (icon.empty()) json.Null();
    else json.Text(icon);
    json.Close('}');
  }
  json.Close(']').Print();
  return 0;
}

} // namespace pogue
