#include "settings.h"

#include "names.h"

#include "Common/Config/Config.h"
#include "Core/Config/GraphicsSettings.h"
#include "Core/Config/MainSettings.h"
#include "Core/Config/SYSCONFSettings.h"
#include "DiscIO/Enums.h"
#include "VideoCommon/VideoConfig.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>

namespace pogue {

namespace {

enum Shape { ONE_OF, NUMBER, ADDRESSES, NAME };
struct Setting
{
  const char* name;
  const char* fallback;
  Shape shape;
  std::vector<const char*> values; // for ONE_OF
  int least, most;                 // for NUMBER
  const char* about;
};

const std::vector<const char*> SWITCH = {"on", "off"};

const Setting SETTINGS[] = {
  {"resolution", "auto", ONE_OF, {"auto", "1", "2", "3", "4", "5", "6", "7", "8"}, 0, 0,
   "Times the console's resolution games are drawn at; auto goes by the graphics card and the display"},
  {"graphics", "auto", ONE_OF, {"auto", "vulkan", "opengl"}, 0, 0, "What draws; auto takes Vulkan where there is a graphics card for it"},
  {"widescreen", "on", ONE_OF, SWITCH, 0, 0, "Wii: the console says the television is 16:9; games that know it fill the picture"},
  {"stretch_3d", "off", ONE_OF, SWITCH, 0, 0, "GameCube: 3D is drawn 16:9 though the game doesn't know it; some things at the edges go missing"},
  {"language", "auto", ONE_OF, {"auto", "en", "de", "fr", "es", "it", "nl", "ja", "ko", "zh"}, 0, 0,
   "The console's language; auto: the desktop's. Games without it choose another"},
  {"sixty_hz", "on", ONE_OF, SWITCH, 0, 0, "European games that can run at 60 Hz do"},
  {"picture", "smooth", ONE_OF, {"smooth", "sharp"}, 0, 0, "How the picture is made larger"},
  {"smooth_edges", "off", ONE_OF, SWITCH, 0, 0, "Softens the edges of 3D"},
  {"surround", "off", ONE_OF, SWITCH, 0, 0, "5.1 sound, for games with Dolby Pro Logic II"},
  {"rumble", "on", ONE_OF, SWITCH, 0, 0, "The controller shakes"},
  {"wii_controller", "auto", ONE_OF, {"auto", "remote", "sideways", "nunchuk", "classic", "gamecube"}, 0, 0,
   "What Wii games find connected; auto goes by the game"},
  {"motion", "on", ONE_OF, SWITCH, 0, 0, "A controller that feels how it is moved points and swings the Wii Remote"},
  {"wii_remotes", "off", ONE_OF, SWITCH, 0, 0, "Real Wii Remotes are looked for over Bluetooth: press 1 and 2 on them"},
  {"memory_card", "game", ONE_OF, {"game", "shared"}, 0, 0, "GameCube: a memory card for each game, or one for all"},
  {"lan", "on", ONE_OF, SWITCH, 0, 0, "GameCube games with a LAN mode find others on the networks this computer is on, VPNs too"},
  {"lan_peers", "", ADDRESSES, {}, 0, 0, "Where else to look for them: addresses or names, separated by commas, each with :PORT if it isn't 47700"},
  {"player_name", "", NAME, {}, 0, 0,
   "Wii: the console's nickname, up to 10 letters without accents, digits and single spaces, a letter first. Without it a word is drawn from a list and kept"},
  {"show_fps", "off", ONE_OF, SWITCH, 0, 0, "Frames a second in a corner of the picture"},
  {"volume", "last", NUMBER, {}, 0, 100, "0 to 100; without it, as it was last time"},
};

std::map<std::string, std::string> s_set;

const Setting* Find(const std::string& name)
{
  for (const Setting& setting : SETTINGS)
    if (name == setting.name) return &setting;
  return nullptr;
}

// core.SYSTEM.SECTION.KEY, as in core.Dolphin.Core.CPUThread
bool CoreSetting(const std::string& name, Config::Location* location)
{
  const size_t section = name.find('.', 5), key = section == name.npos ? section : name.find('.', section + 1);
  if (key == name.npos || key + 1 >= name.size()) return false;
  static const std::map<std::string, Config::System> SYSTEMS = {
    {"Dolphin", Config::System::Main}, {"SYSCONF", Config::System::SYSCONF}, {"Graphics", Config::System::GFX}, {"Logger", Config::System::Logger}};
  const auto it = SYSTEMS.find(name.substr(5, section - 5));
  if (it == SYSTEMS.end()) return false;
  *location = {it->second, name.substr(section + 1, key - section - 1), name.substr(key + 1)};
  return true;
}

int Scale(const Computer& computer)
{
  const std::string& chosen = Get("resolution");
  if (chosen != "auto") return std::atoi(chosen.c_str());
  if (computer.memory < 1800) return computer.memory ? 2 : 1;
  // The console's picture has 528 lines at most. More than the display has can't be seen, only paid for
  return std::clamp((computer.lines + 400) / 480, 2, computer.memory < 3500 ? 3 : 5);
}

} // namespace

std::string Set(const std::string& text)
{
  const size_t equals = text.find('=');
  if (equals == text.npos) return "--set takes NAME=VALUE, not " + text;
  const std::string name = text.substr(0, equals), value = text.substr(equals + 1);
  bool good = true;
  if (name.compare(0, 5, "core.") == 0)
  {
    Config::Location location;
    if (!CoreSetting(name, &location)) return "there is no setting " + name;
  }
  else
  {
    const Setting* setting = Find(name);
    if (!setting) return "there is no setting " + name;
    switch (setting->shape)
    {
      case ONE_OF: good = std::any_of(setting->values.begin(), setting->values.end(), [&](const char* v) { return value == v; }); break;
      case NAME: good = value.empty() || (value.size() <= 10 && names_valid(value.c_str())); break;
      case ADDRESSES:
        good = value.size() <= 1000 && std::all_of(value.begin(), value.end(), [](unsigned char c) { return std::isalnum(c) || (c && std::strchr(".-_:, []", c)); });
        break;
      case NUMBER:
        good = !value.empty() && value.size() <= 3 && value.find_first_not_of("0123456789") == value.npos && std::atoi(value.c_str()) >= setting->least &&
               std::atoi(value.c_str()) <= setting->most;
        break;
    }
  }
  if (!good) return name + " can't be " + value;
  s_set[name] = value;
  return {};
}

const std::string& Get(const std::string& name)
{
  const auto it = s_set.find(name);
  if (it == s_set.end()) return s_set[name] = Find(name)->fallback;
  return it->second;
}

bool On(const std::string& name) { return Get(name) == "on"; }

int PrintSettings()
{
  Json json;
  json.Open('[');
  for (const Setting& setting : SETTINGS)
  {
    json.Open('{').Key("name").Text(setting.name).Key("default").Text(setting.fallback);
    switch (setting.shape)
    {
      case NAME: json.Key("list").Text("NAME"); break;
      case ADDRESSES: json.Key("list").Text("HOST[:PORT],..."); break;
      case NUMBER: json.Key("least").Number(setting.least).Key("most").Number(setting.most); break;
      case ONE_OF:
        json.Key("values").Open('[');
        for (const char* value : setting.values) json.Text(value);
        json.Close(']');
        break;
    }
    json.Key("about").Text(setting.about).Close('}');
  }
  // Not for --set: a program that lists it takes this option of launch
  json.Open('{').Key("name").Text("--only-players").Key("default").Text("off").Key("option").Bool(true);
  json.Key("about").Text("Devices that --player doesn't name are ignored, the keyboard and mouse included").Close('}');
  json.Close(']').Print();
  return 0;
}

int Language()
{
  static const std::map<std::string, int> NUMBERS = {{"ja", 0}, {"en", 1}, {"de", 2}, {"fr", 3}, {"es", 4}, {"it", 5}, {"nl", 6}, {"zh", 7}, {"ko", 9}};
  std::string language = Get("language");
  if (language == "auto")
  {
    language = "en";
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"})
      if (const char* value = std::getenv(name); value && *value)
      {
        language = std::string(value).substr(0, 2);
        // the console has Traditional Chinese too, of which there is nothing to choose
        if (const std::string_view locale = value; language == "zh")
          for (const char* place : {"TW", "HK", "MO", "Hant"})
            if (locale.find(place) == 3) return 8;
        break;
      }
  }
  const auto it = NUMBERS.find(language);
  return it == NUMBERS.end() ? 1 : it->second;
}

void Configure(const Computer& computer)
{
  using namespace Config;
  // The program shows its own menu and messages, and asks nothing of the internet
  SetBase(MAIN_OSD_MESSAGES, false);
  SetBase(MAIN_USE_PANIC_HANDLERS, true);
  SetBase(MAIN_CONFIRM_ON_STOP, false);
  SetBase(MAIN_INPUT_BACKGROUND_INPUT, true);
  SetBase(MAIN_ENABLE_SAVESTATES, true);
  SetBase(MAIN_AUTO_DISC_CHANGE, true);
  SetBase(MAIN_DISABLE_SCREENSAVER, false);
  SetBase(MAIN_ENABLE_CHEATS, false);
  SetBase(MAIN_SKIP_NKIT_WARNING, true);
  SetBase(MAIN_TIME_TRACKING, false);
  SetBase(GFX_SHOW_NETPLAY_MESSAGES, false);
  SetBase(GFX_VSYNC, false);

  SetBase(MAIN_GFX_BACKEND, std::string(computer.vulkan ? "Vulkan" : "OGL"));
  SetBase(GFX_ADAPTER, computer.adapter);
  SetBase(GFX_EFB_SCALE, Scale(computer));
  SetBase(GFX_MSAA, On("smooth_edges") ? 4u : 1u);
  SetBase(GFX_ENHANCE_OUTPUT_RESAMPLING, Get("picture") == "sharp" ? OutputResamplingMode::SharpBilinear : OutputResamplingMode::Default);
  SetBase(GFX_WIDESCREEN_HACK, On("stretch_3d"));
  SetBase(GFX_ASPECT_RATIO, AspectMode::Auto);
  SetBase(GFX_SHOW_FPS, On("show_fps"));
  // While a shader is made, a graphics card, also one inside the processor, draws with one that can do everything. The processor itself can't
  const bool card = computer.memory >= 1800 || (computer.vulkan && !computer.software);
  SetBase(GFX_SHADER_COMPILATION_MODE, card ? ShaderCompilationMode::AsynchronousUberShaders : ShaderCompilationMode::Synchronous);

  SetBase(MAIN_DPL2_DECODER, On("surround"));
  const auto language = DiscIO::Language(Language());
  SetBase(SYSCONF_LANGUAGE, uint32_t(language));
  const bool on_gamecube = language >= DiscIO::Language::English && language <= DiscIO::Language::Dutch;
  SetBase(MAIN_GC_LANGUAGE, on_gamecube ? DiscIO::ToGameCubeLanguage(language) : 0);
  SetBase(SYSCONF_WIDESCREEN, On("widescreen"));
  SetBase(SYSCONF_PROGRESSIVE_SCAN, true);
  SetBase(SYSCONF_PAL60, On("sixty_hz"));
  SetBase(SYSCONF_SOUND_MODE, On("surround") ? 2u : 1u);
  SetBase(SYSCONF_WIIMOTE_MOTOR, On("rumble"));

  for (const auto& [name, value] : s_set)
    if (Location location; name.compare(0, 5, "core.") == 0 && CoreSetting(name, &location)) GetLayer(LayerType::Base)->Set(location, value);
  OnConfigChanged();
}

} // namespace pogue
