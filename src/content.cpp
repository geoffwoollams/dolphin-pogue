#include "content.h"

#include "Core/IOS/ES/Formats.h"
#include "Core/IOS/FS/HostBackend/LooseTitles.h"
#include "DiscIO/Blob.h"
#include "DiscIO/VolumeWad.h"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace pogue {

namespace {

constexpr int DEEPEST = 12; // folders in folders that are looked in

struct Item
{
  fs::path path;
  bool whole = false;
  std::string id, name; // id: gXXE
  int version = 0;
};

// The games it is for, by the four letters an ID begins with: its own, with a capital one first. Rock Band 2 and 3 have
// more content than one title holds, and share it
std::vector<std::string> GamesOf(const std::string& id)
{
  std::vector<std::string> games = {id};
  games[0][0] = char(std::toupper(static_cast<unsigned char>(id[0])));
  if (id.compare(0, 2, "sZ") == 0)
    for (const char* each : {"SZA", "SZB"})
      if (const std::string game = each + id.substr(3); game != games[0]) games.push_back(game);
  return games;
}

bool Fits(const Item& item, const Game& game)
{
  const std::vector<std::string> games = GamesOf(item.id);
  return game.wii && game.id.size() >= 4 && std::find(games.begin(), games.end(), game.id.substr(0, 4)) != games.end();
}

std::optional<Item> ReadItem(const fs::path& path)
{
  // Most of the files looked at are games, which can be on a slow disk: only the first bytes are read of those
  unsigned char start[8] = "";
  std::ifstream file(path, std::ios::binary);
  if (!file.read(reinterpret_cast<char*>(start), sizeof start) || std::memcmp(start, "\0\0\0\x20", 4) || (std::memcmp(start + 4, "Is", 2) && std::memcmp(start + 4, "ib", 2))) return {};
  file.close();
  const auto volume = DiscIO::CreateWAD(path.string());
  if (!volume || !volume->GetTMD().IsValid() || !IsContent(volume->GetTMD().GetTitleId())) return {};
  Item item;
  item.path = path;
  for (int shift = 24; shift >= 0; shift -= 8)
  {
    const char c = char(volume->GetTMD().GetTitleId() >> shift);
    if (!std::isalnum(static_cast<unsigned char>(c))) return {};
    item.id += c;
  }
  item.version = volume->GetTMD().GetTitleVersion();
  item.name = NameOf(*volume);
  if (item.name.empty()) item.name = path.stem().string();
  const auto blob = DiscIO::CreateBlobReader(path.string());
  if (!blob) return {};
  const auto size = [&](u64 at) { return (uint64_t(blob->ReadSwapped<u32>(at).value_or(0)) + 0x3F) & ~uint64_t(0x3F); };
  // (the last file needn't be filled up)
  const uint64_t end = size(0) + size(8) + size(0x10) + size(0x14) + size(0x18);
  item.whole = volume->GetTicket().IsValid() && !volume->GetTMD().GetContents().empty() && size(0x18) && end <= volume->GetRawSize() + 0x3F;
  return item;
}

void Search(const fs::path& folder, int depth, std::vector<Item>* found)
{
  std::vector<fs::path> files, folders;
  std::error_code error;
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
  {
    std::error_code each;
    if (!ValidUtf8(it->path().string())) continue;
    if (it->is_directory(each) && !it->is_symlink(each)) folders.push_back(it->path());
    else if (it->is_regular_file(each) && Lower(it->path().extension().string()) == ".wad") files.push_back(it->path());
  }
  std::sort(files.begin(), files.end());
  std::sort(folders.begin(), folders.end());
  for (const fs::path& file : files)
    if (auto item = ReadItem(file)) found->push_back(std::move(*item));
  if (depth < DEEPEST)
    for (const fs::path& each : folders) Search(each, depth + 1, found);
}

std::vector<Item> At(const std::string& given)
{
  std::error_code error;
  fs::path path = fs::absolute(given, error).lexically_normal();
  if (!path.has_filename()) path = path.parent_path();
  std::vector<Item> found;
  if (fs::is_directory(path, error)) Search(path, 0, &found);
  else if (fs::is_regular_file(path, error))
    if (auto item = ReadItem(path)) found.push_back(std::move(*item));
  return found;
}

} // namespace

int Content(const std::vector<std::string>& args)
{
  std::vector<std::string> rest;
  std::string game;
  for (size_t i = 0; i < args.size(); ++i)
  {
    if (args[i] == "--game" && i + 1 < args.size()) game = args[++i];
    else if (args[i].compare(0, 2, "--") == 0) return -1;
    else rest.push_back(args[i]);
  }
  if (rest.size() != 2 || rest[0] != "list") return -1;
  std::vector<Game> games;
  if (!game.empty())
  {
    Problem problem;
    games = FindGames(game, false, &problem);
    if (games.empty()) return Fail(problem.code.c_str(), problem.message);
  }
  Json json;
  json.Open('[');
  for (const Item& item : At(rest[1]))
  {
    const bool fits = std::any_of(games.begin(), games.end(), [&](const Game& each) { return Fits(item, each); });
    std::error_code error;
    json.Open('{').Key("kind").Text("dlc").Key("title_id").Text(item.id).Key("games").Open('[');
    for (const std::string& each : GamesOf(item.id)) json.Text(each);
    json.Close(']').Key("name").Text(item.name).Key("game").Text("").Key("path").Text(item.path.string());
    json.Key("file").Text(item.path.filename().string()).Key("size").Number((long long)fs::file_size(item.path, error)).Key("whole").Bool(item.whole);
    json.Key("fits").Text(game.empty() ? "unknown" : fits ? "yes" : "no").Key("why").Text(game.empty() || fits ? "" : "another-game").Close('}');
  }
  json.Close(']').Print();
  return 0;
}

void UseContent(const std::vector<std::string>& paths, const Game& game)
{
  std::vector<Item> all;
  for (const std::string& path : paths)
  {
    const std::vector<Item> found = At(path);
    if (found.empty()) Log("content: nothing at %s", path.c_str());
    all.insert(all.end(), found.begin(), found.end());
  }
  // Of two editions of the same the newer one
  std::stable_sort(all.begin(), all.end(), [](const Item& a, const Item& b) { return a.version > b.version; });
  std::vector<std::string> used;
  for (const Item& item : all)
  {
    const char* wrong = nullptr;
    if (!item.whole) wrong = "it is damaged or incomplete";
    else if (!Fits(item, game)) wrong = "it belongs to another game";
    else if (std::find(used.begin(), used.end(), item.id) != used.end()) wrong = "there is a newer edition, or the same twice";
    else if (!IOS::HLE::FS::AddLooseTitle(item.path.string())) wrong = "it can't be read";
    if (wrong) Log("content: left out, as %s: %s", wrong, item.path.c_str());
    else used.push_back(item.id), Log("content: %s is used where it is: %s", item.id.c_str(), item.path.c_str());
  }
}

} // namespace pogue
