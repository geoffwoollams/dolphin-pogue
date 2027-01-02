#include "game.h"

#include "core.h"
#include "discs.h"
#include "content.h"
#include "draw.h"
#include "gpu.h"
#include "host.h"
#include "input.h"
#include "lan.h"
#include "pads.h"
#include "saves.h"
#include "script.h"
#include "settings.h"
#include "watch.h"
#include "words.h"

#include "AudioCommon/AudioCommon.h"
#include "Common/Config/Config.h"
#include "Common/FileUtil.h"
#include "Common/WindowSystemInfo.h"
#include "Core/Boot/Boot.h"
#include "Core/Boot/DolReader.h"
#include "Core/BootManager.h"
#include "Core/Config/GraphicsSettings.h"
#include "Core/Config/MainSettings.h"
#include "Core/Core.h"
#include "Core/CoreTiming.h"
#include "Core/HW/DVD/DVDInterface.h"
#include "Core/HW/EXI/EXI_Device.h"
#include "Core/HW/SystemTimers.h"
#include "Core/State.h"
#include "Core/System.h"
#include "DiscIO/VolumeDisc.h"
#include "DiscIO/VolumeWad.h"
#include "UICommon/UICommon.h"
#include "VideoCommon/Fifo.h"
#include "VideoCommon/FrameDumper.h"
#include "VideoCommon/PerformanceMetrics.h"
#include "VideoCommon/VideoEvents.h"

#include <SDL3/SDL.h>
#include <pogue_overlay_sdl3.h>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <ucontext.h>
#include <unistd.h>
#include <sys/prctl.h>
#include <dlfcn.h>
#include <execinfo.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <thread>
#include <utility>

namespace pogue {

namespace {

constexpr uint64_t MOUSE_IDLE = 3000;     // milliseconds
constexpr int LONGEST_END = 30000;        // milliseconds that a start waits for the last game's end
constexpr int LONGEST_STOP = 6;           // seconds; Pogue ends a runner by force after 8
constexpr uint64_t LONGEST_STATE = 2500;  // milliseconds that the end waits for a state before the core stops
constexpr uint64_t LONGEST_START = 60000; // milliseconds until a game's first picture, before the log says so
constexpr uint64_t LONGEST_QUIET = 30000; // milliseconds in which linked consoles may say nothing in the middle of a match
constexpr uint64_t SHOW_LOADING = 700;    // milliseconds without a picture
constexpr uint64_t VOLUME_SETTLES = 500;  // milliseconds
constexpr uint64_t LOOK_EVERY = 8;        // milliseconds
constexpr uint64_t PADS_EVERY = 4;        // milliseconds between two looks at the controllers in a game
enum { DISC_ITEM = 1, STYLE_ITEM };

volatile std::sig_atomic_t s_told_to_end;
volatile std::sig_atomic_t s_over; // the game ended well and all is saved: only the program is left to end
std::atomic<bool> s_window_lost;   // the window it was in is gone, and ours with it: SDL would wait for it for ever
std::atomic<uint64_t> s_frames;

// A picture asked of the core, which has it a moment later
struct Wanted
{
  fs::path draft, path;
  bool for_menu; // it asked for a screenshot, and waits for the answer
  uint64_t since;
};

struct Runner
{
  Game game;
  size_t disc = 0;  // which of its discs is in
  std::string name; // for the window and screenshots
  fs::path data, states;

  SDL_Window* window = nullptr;
  PogueOverlay* overlay = nullptr;
  PogueOverlaySDL3* helper = nullptr;

  bool running = true, paused = false;
  bool menu_pauses = false; // the menu wants the game paused
  uint64_t linked_at = 0;   // when the game was last being played with other consoles
  bool went = false, shown = false; // the console was going; the first picture was there
  uint64_t starting = 0;    // since when there has been no picture
  uint64_t started = 0;     // when the first picture was there, for the script's turns
  unsigned players = 0;
  std::string error_code, error; // the game ended by one

  int saving = -1, loading = -1; // a slot
  bool for_menu = false;
  uint64_t state_since = 0;

  std::optional<int> volume;  // chosen, and not written down yet
  uint64_t volume_at = 0;

  std::vector<Wanted> wanted;
  int pictures = 0;
  uint64_t mouse_at = 0;
  bool mouse_hidden = false;
};
Runner r;

Core::System& Console() { return Core::System::GetInstance(); }

// The X11 window of another program's that ours is to be in, or null
const char* Parent()
{
  const char* parent = std::getenv("POGUE_WINDOW_PARENT");
  return parent && *parent ? parent : nullptr;
}

// Where the program was, for the log: each caller's file and place in it
void WriteCallers()
{
  void* callers[40];
  const int count = backtrace(callers, int(std::size(callers)));
  for (int i = 0; i < count; ++i)
  {
    Dl_info where{};
    char line[200];
    const bool known = dladdr(callers[i], &where) && where.dli_fname;
    const char* const name = known ? std::strrchr(where.dli_fname, '/') : nullptr;
    const int length = std::snprintf(line, sizeof line, "  %.60s+%#zx %.90s\n", name ? name + 1 : known ? where.dli_fname : "?",
                                     size_t(callers[i]) - (known ? size_t(where.dli_fbase) : 0), where.dli_sname ? where.dli_sname : "");
    [[maybe_unused]] const ssize_t wrote = write(LogFile(), line, size_t(length));
  }
}

int s_lock = -1; // the data folder's lock

// Alone it is a game that runs; shared, one that ends: another start waits for that one. For signal handlers too
void Ending()
{
  const int error = errno;
  if (s_lock >= 0) flock(s_lock, LOCK_SH | LOCK_NB);
  errno = error;
}

void Crashed(int number, siginfo_t* info, void* context)
{
  static std::atomic<bool> again;
  if (again.exchange(true)) _exit(s_over ? 0 : 139);
  char log[160];
  const mcontext_t& at = static_cast<ucontext_t*>(context)->uc_mcontext;
#ifdef __aarch64__
  const auto address = static_cast<unsigned long long>(at.pc);
#else
  const auto address = static_cast<unsigned long long>(at.gregs[REG_RIP]);
#endif
  const int length = std::snprintf(log, sizeof log, "error crashed: signal %d at %#llx, for the address %p\n", number, address, info->si_addr);
  static const char line[] = "dolphin-pogue: the game crashed\n";
  static const char json[] = "{\"error\": {\"code\": \"crashed\", \"message\": \"the game crashed\"}}\n";
  [[maybe_unused]] ssize_t wrote = write(LogFile(), log, size_t(length));
  WriteCallers();
  Ending();
  // libwayland can crash if the desktop goes away just now, as when the player logs out
  if (s_over) _exit(0);
  wrote = write(STDERR_FILENO, line, sizeof line - 1);
  wrote = write(STDOUT_FILENO, json, sizeof json - 1);
  prctl(PR_SET_DUMPABLE, 0); // (to write down all of the console's memory takes minutes on a busy computer)
  std::signal(SIGSEGV, SIG_DFL);
  raise(SIGSEGV);
}

void HandleSignals()
{
  struct sigaction end{};
  end.sa_handler = [](int) { s_told_to_end = 1, watch::End(); };
  for (const int number : {SIGTERM, SIGINT, SIGHUP}) sigaction(number, &end, nullptr);
  // Dolphin puts one of its own before that for SIGSEGV and SIGBUS, and passes on what isn't its
  struct sigaction crash{};
  crash.sa_sigaction = Crashed;
  crash.sa_flags = SA_NODEFER | SA_SIGINFO | SA_ONSTACK;
  for (const int number : {SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL}) sigaction(number, &crash, nullptr);
}

int StoredVolume()
{
  const std::string& chosen = Get("volume");
  if (chosen != "last") return std::atoi(chosen.c_str());
  const auto text = ReadFile(r.data / "volume", 8);
  return text && !text->empty() ? std::clamp(std::atoi(std::string(text->begin(), text->end()).c_str()), 0, 100) : 100;
}

void SetVolume(int percent)
{
  Config::SetBaseOrCurrent(Config::MAIN_AUDIO_VOLUME, percent);
  AudioCommon::UpdateSoundStream(Console());
  if (Get("volume") != "last") return;
  r.volume = percent, r.volume_at = SDL_GetTicks();
}

// Once it is settled: a slider that is moved goes through many, and the disk is waited for
void KeepVolume(bool now)
{
  if (!r.volume || (!now && SDL_GetTicks() - r.volume_at < VOLUME_SETTLES)) return;
  const std::string text = std::to_string(*std::exchange(r.volume, {}));
  if (!WriteFile(r.data / "volume", text.data(), text.size())) Log("error the volume can't be kept");
}

// ---- saved states

fs::path StateFile(int slot) { return r.states / ("slot" + std::to_string(slot + 1) + ".state"); }

void ShowSlot(int slot)
{
  struct stat info;
  pogue_overlay_set_slot(r.overlay, slot, stat(StateFile(slot).c_str(), &info) == 0 ? int64_t(info.st_mtime) : 0);
}

bool Going()
{
  const Core::State state = Core::GetState(Console());
  return state == Core::State::Running || state == Core::State::Paused;
}

// Both are done by the core between two of its steps, and it says so later
void DoState(int slot, bool load, bool for_menu)
{
  const char* wrong = !Going() || !r.shown ? "the game isn't going yet" : r.saving >= 0 || r.loading >= 0 ? "another one is being done" : nullptr;
  if (!wrong && r.linked_at) wrong = "not while playing with other consoles";
  if (!wrong && load && access(StateFile(slot).c_str(), R_OK)) wrong = "there is none";
  if (wrong)
  {
    Log("error state %d: %s", slot + 1, wrong);
    if (for_menu) pogue_overlay_state_result(r.overlay, false);
    return;
  }
  (load ? r.loading : r.saving) = slot;
  r.for_menu = for_menu;
  r.state_since = SDL_GetTicks();
  const watch::Away away;
  if (load) host::Loaded(), State::LoadAs(Console(), StateFile(slot).string());
  else host::Saved(), State::SaveAs(Console(), StateFile(slot).string());
}

void FollowState()
{
  if (r.saving < 0 && r.loading < 0) return;
  const bool load = r.loading >= 0;
  const int slot = load ? r.loading : r.saving;
  std::optional<bool> worked = load ? host::Loaded() : host::Saved();
  const int took = int(SDL_GetTicks() - r.state_since);
  if (!worked && took > 20000) worked = false;
  if (!worked) return;
  r.saving = r.loading = -1;
  Log("%sstate %d: %s in %d ms", *worked ? "" : "error ", slot + 1, *worked ? load ? "loaded" : "saved" : load ? "not loaded" : "not saved", took);
  ShowSlot(slot);
  if (r.for_menu) pogue_overlay_state_result(r.overlay, *worked);
}

// ---- pictures of the game

void TakePicture(const fs::path& path, bool for_menu)
{
  const fs::path draft = r.data / ("picture" + std::to_string(r.pictures++) + ".png");
  g_frame_dumper->SaveScreenshot(draft.string());
  r.wanted.push_back({draft, path, for_menu, SDL_GetTicks()});
  draw::AskForRedraw(); // (a paused game shows no new frame)
}

void FinishPictures()
{
  for (auto it = r.wanted.begin(); it != r.wanted.end();)
  {
    std::optional<bool> worked = draw::PictureDone(it->draft.string());
    if (!worked && SDL_GetTicks() - it->since > 5000) worked = false;
    if (!worked)
    {
      ++it;
      continue;
    }
    std::error_code error;
    if (*worked) fs::copy_file(it->draft, it->path, fs::copy_options::overwrite_existing, error), worked = !error;
    fs::remove(it->draft, error);
    if (!*worked) Log("error no picture written to %s", it->path.c_str());
    if (it->for_menu) pogue_overlay_screenshot_result(r.overlay, *worked);
    it = r.wanted.erase(it);
  }
}

void Screenshot()
{
  if (!g_frame_dumper || !r.shown) return pogue_overlay_screenshot_result(r.overlay, false);
  const char* folder = SDL_GetUserFolder(SDL_FOLDER_SCREENSHOTS);
  if (!folder) folder = SDL_GetUserFolder(SDL_FOLDER_PICTURES);
  const fs::path in = folder ? fs::path(folder) : r.data / "screenshots";
  std::error_code error;
  fs::create_directories(in, error);
  char time[32];
  const std::time_t now = std::time(nullptr);
  std::strftime(time, sizeof time, " %Y-%m-%d %H-%M-%S", std::localtime(&now));
  std::string name = r.name.substr(0, 200);
  while (!ValidUtf8(name)) name.pop_back();
  for (char& c : name)
    if (c == '/' || uint8_t(c) < ' ') c = '_';
  if (name.empty() || name[0] == '.') name = (r.game.wii ? "Wii" : "GameCube") + name;
  fs::path path = in / (name + time + ".png");
  for (int i = 2; fs::exists(path, error); ++i) path = in / (name + time + " " + std::to_string(i) + ".png");
  TakePicture(path, true);
}

// ---- the menu and the window

// The menu pauses the game, but not one played with other consoles: they don't wait, and would drop this one. A match may be
// quiet for a while, as between two maps, and one paused then would stay quiet, so it has to be over for longer than that
void Pause()
{
  const uint64_t now = SDL_GetTicks();
  if (lan::Playing())
  {
    if (!r.linked_at) Log("playing with other consoles");
    r.linked_at = now;
  }
  else if (r.linked_at && now - r.linked_at > LONGEST_QUIET)
  {
    Log("no longer playing with other consoles");
    r.linked_at = 0;
  }
  const bool pause = r.menu_pauses && !r.linked_at;
  if (pause == r.paused || !Going()) return;
  r.paused = pause;
  const watch::Away away; // (it waits for the console's thread)
  Core::SetState(Console(), pause ? Core::State::Paused : Core::State::Running);
}

std::string OverlayText(const char* english, int number)
{
  char text[128];
  pogue_overlay_text(r.overlay, english, number, text, sizeof text);
  return text;
}

void ShowItem(uint32_t id, const std::string& text, const std::vector<std::string>& names, size_t chosen)
{
  std::vector<const char*> choices;
  for (const std::string& each : names) choices.push_back(each.c_str());
  PogueOverlayItem item{};
  item.id = id;
  item.text = text.c_str();
  item.choices = choices.data();
  item.choice_count = int32_t(choices.size());
  item.chosen = int32_t(chosen);
  pogue_overlay_set_item(r.overlay, &item);
}

void ShowDiscs()
{
  if (r.game.discs.size() < 2) return;
  std::vector<std::string> names;
  for (const int number : r.game.numbers) names.push_back(OverlayText("Disc {number}", number));
  ShowItem(DISC_ITEM, OverlayText("Change Disc", 0), names, r.disc);
}

void ChangeDisc(size_t disc)
{
  if (disc >= r.game.discs.size() || disc == r.disc || !Going()) return ShowDiscs();
  Log("disc: %d", r.game.numbers[disc]);
  {
    const watch::Away away;
    const Core::CPUThreadGuard guard(Console());
    Console().GetDVDInterface().ChangeDisc(guard, r.game.discs[disc].string());
  }
  r.disc = disc;
  ShowDiscs();
}

// What a Wii game finds connected; the choice made in the menu is kept for this game
fs::path StyleFile() { return r.data / "controllers" / r.game.Key(); }

pads::Style ChooseStyle()
{
  const auto kept = ReadFile(StyleFile(), 32);
  const std::string choice = kept ? std::string(kept->begin(), kept->end()) : "";
  for (const std::string& wanted : {Get("wii_controller"), choice})
    for (int style = 0; style < pads::STYLES; ++style)
      if (wanted == pads::Name(pads::Style(style))) return pads::Style(style);
  return pads::Suits(r.game.id);
}

void ShowStyles()
{
  if (!r.game.wii) return;
  std::vector<std::string> names;
  for (int style = 0; style < pads::STYLES; ++style) names.push_back(Word(WordId(WORD_REMOTE + style)));
  ShowItem(STYLE_ITEM, Word(WORD_CONTROLLER), names, pads::Now());
}

void ChangeStyle(int style)
{
  if (style < 0 || style >= pads::STYLES) return;
  const std::string name = pads::Name(pads::Style(style));
  pads::Change(pads::Style(style));
  std::error_code error;
  fs::create_directories(StyleFile().parent_path(), error);
  if (!WriteFile(StyleFile(), name.data(), name.size())) Log("error the choice of controller can't be kept");
  ShowStyles();
}

void DoActions()
{
  PogueOverlayAction action;
  while (r.running && pogue_overlay_sdl3_next_action(r.helper, &action))
  {
    switch (action.type)
    {
      case POGUE_OVERLAY_MENU_OPENED: input::LetGo(); break;
      case POGUE_OVERLAY_MENU_CLOSED: input::TakeUp(); break;
      case POGUE_OVERLAY_SET_PAUSED:
        r.menu_pauses = action.a;
        Pause();
        break;
      case POGUE_OVERLAY_SAVE_STATE: DoState(action.a, false, true); break;
      case POGUE_OVERLAY_LOAD_STATE: DoState(action.a, true, true); break;
      case POGUE_OVERLAY_SET_VOLUME: SetVolume(action.a); break;
      case POGUE_OVERLAY_SCREENSHOT: Screenshot(); break;
      case POGUE_OVERLAY_HOST_ITEM:
        if (action.a == DISC_ITEM) ChangeDisc(size_t(action.b));
        else if (action.a == STYLE_ITEM) ChangeStyle(action.b);
        break;
      case POGUE_OVERLAY_QUIT: r.running = false; break;
      default: break;
    }
  }
}

void DoEvent(const SDL_Event& event)
{
  // Controllers come and go whether or not the menu is open
  const bool device = event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED;
  if (device) input::Event(event);
  if (!input::IsForUs(event)) return;
  if (event.type == SDL_EVENT_MOUSE_MOTION)
  {
    r.mouse_at = SDL_GetTicks();
    if (r.mouse_hidden) SDL_ShowCursor(), r.mouse_hidden = false;
  }
  if (event.type == SDL_EVENT_KEY_DOWN && (event.key.scancode == SDL_SCANCODE_F11 ||
                                           (event.key.scancode == SDL_SCANCODE_RETURN && event.key.mod & SDL_KMOD_ALT)))
  {
    if (!event.key.repeat && !Parent()) SDL_SetWindowFullscreen(r.window, !(SDL_GetWindowFlags(r.window) & SDL_WINDOW_FULLSCREEN));
    return;
  }
  if (pogue_overlay_sdl3_event(r.helper, &event)) return;
  if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) r.running = false;
  if (!device) input::Event(event);
}

void GivePads()
{
  const unsigned players = input::Players();
  if (players != r.players) pads::SetPlayers(r.players = players);
  const bool playing = !r.paused && !pogue_overlay_has_input(r.overlay);
  pads::Update(playing);
  for (int player = 0; player < 4; ++player)
  {
    const auto strength = uint16_t(playing ? std::clamp(pads::Shaking(player), 0.0, 1.0) * 0xFFFF : 0);
    input::Rumble(player, strength, strength);
  }
}

// ---- the end

// Off the screen at once: SDL only gets the request ready on Wayland, and what is sent goes out with the next round trip
void HideWindow()
{
  static bool hidden = false;
  if (!r.window || s_window_lost || std::exchange(hidden, true)) return;
  SDL_HideWindow(r.window);
  SDL_SyncWindow(r.window);
}

[[noreturn]] void Leave(int status)
{
  std::fflush(nullptr);
  if (s_lock >= 0) flock(s_lock, LOCK_UN);
  _exit(status);
}

// The program ends with the game: what has to be kept is finished, and nothing else is waited for
[[noreturn]] void Quit()
{
  watch::Arrived();
  Ending();
  host::End();
  Log(s_told_to_end ? "told to end" : "ending");
  static std::atomic<const char*> step{"the game"};
  std::thread([] {
    // (in short steps: time the whole program was stopped for doesn't count)
    for (int i = 0; i < LONGEST_STOP * 10; ++i) SDL_Delay(100);
    Log("error the program's end isn't waited for: %s", step.load());
    if (!r.error.empty()) Fail(r.error_code.c_str(), r.error);
    Leave(r.error.empty() ? 0 : 1);
  }).detach();
  input::LetGo();
  Core::System& console = Console();
  // (a state that is being made is finished first, unless the disk is slow: then the memory card goes before it)
  const uint64_t since = SDL_GetTicks();
  for (; r.saving >= 0 && Going() && SDL_GetTicks() - since < LONGEST_STATE; SDL_Delay(2))
    Core::HostDispatchJobs(console), FollowState(), SDL_UpdateJoysticks();
  // What is drawn into is there until the core has stopped
  if (!Core::IsUninitialized(console))
  {
    Core::Stop(console);
    for (; !Core::IsUninitialized(console); SDL_Delay(1)) Core::HostDispatchJobs(console), SDL_PumpEvents(), SDL_UpdateJoysticks();
  }
  step = "the core";
  Core::Shutdown(console);
  KeepVolume(true); // (after the memory card, which matters more if there is no time for both)
  if (host::CardFailed() && r.error.empty()) r.error_code = "card-not-saved", r.error = "the memory card could not be written";
  s_over = r.error.empty();
  Log("saved after %d s", int(SDL_GetTicks() / 1000));
  step = "the window";
  HideWindow();
  input::Close();
  lan::Stop();
  UICommon::ShutdownControllers();
  step = "the rest";
  UICommon::Shutdown();
  // (the window goes with the program: to take it down first can crash or wait for ever where the desktop, or the window it is in, is gone)
  Log("ended");
  if (!r.error.empty()) Fail(r.error_code.c_str(), r.error);
  Leave(r.error.empty() ? 0 : 1);
}

// Whether the player closes the window, by the events that wait: for watch.h, while the window's thread doesn't answer. The title
// bar's button is the program's own
bool WantsOut()
{
  constexpr float BAR = 32, BUTTON = 46; // the title bar's height and its button's width, before its scale
  static SDL_Event events[256];
  if (SDL_HasEvent(SDL_EVENT_QUIT) || SDL_HasEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED)) return true;
  const int count = SDL_PeepEvents(events, int(std::size(events)), SDL_PEEKEVENT, SDL_EVENT_MOUSE_BUTTON_UP, SDL_EVENT_MOUSE_BUTTON_UP);
  int width = 0;
  SDL_GetWindowSizeInPixels(r.window, &width, nullptr);
  const float density = SDL_GetWindowPixelDensity(r.window), bar = float(pogue_overlay_bar_height(r.overlay));
  for (int i = 0; i < count; ++i)
  {
    const SDL_MouseButtonEvent& button = events[i].button;
    const float x = button.x * density, y = button.y * density;
    if (button.button == SDL_BUTTON_LEFT && x >= float(width) - bar * BUTTON / BAR && pogue_overlay_spot(r.overlay, x, y) == POGUE_OVERLAY_SPOT_BUTTON)
      return true;
  }
  return false;
}

void LookAtWindow()
{
  int width = 0, height = 0, x, y, picture_width, picture_height;
  SDL_GetWindowSizeInPixels(r.window, &width, &height);
  pogue_overlay_picture_rect(r.overlay, &x, &y, &picture_width, &picture_height);
  if (width > 0 && height > 0) draw::SetWindow(width, height, y);
}

// The game ended by itself, or something is wrong with it
void FollowGame()
{
  const Core::State state = Core::GetState(Console());
  if (state == Core::State::Running) r.went = true;
  if (!r.shown && s_frames)
  {
    r.shown = true;
    r.started = SDL_GetTicks();
    Log("first picture after %d ms", int(r.started - r.starting));
    r.starting = 0;
  }
  if (static bool told = false; !r.shown && !told && SDL_GetTicks() - r.starting > LONGEST_START)
    told = true, Log("error there has been no picture for %d s", int(LONGEST_START / 1000));
  Pause();
  if (static bool failed = false; host::CardFailed() != failed)
    failed = !failed, Log(failed ? "error the memory card can't be written; it is tried again" : "the memory card is written again");
  if (state != Core::State::Uninitialized && !host::GameStopped()) return;
  if (r.went) Log("the console was turned off");
  else r.error_code = "no-graphics", r.error = "the graphics card or the sound could not be used";
  r.running = false;
}

void DoScript(const std::vector<std::string>& words)
{
  const std::string &what = words[0], &value = words.size() > 1 ? words[1] : what;
  const int number = std::atoi(value.c_str());
  if (what == "quit") r.running = false;
  else if (what == "shot") TakePicture(value, false);
  else if (what == "size" && words.size() > 2) SDL_SetWindowSize(r.window, number, std::atoi(words[2].c_str()));
  else if (what == "fullscreen") SDL_SetWindowFullscreen(r.window, value == "on");
  else if (what == "close")
  {
    SDL_Event event{};
    event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    event.window.windowID = SDL_GetWindowID(r.window);
    SDL_PushEvent(&event);
  }
  else if (what == "save") DoState(number - 1, false, false);
  else if (what == "load") DoState(number - 1, true, false);
  else if (what == "volume") SetVolume(number);
  else if (what == "menu") pogue_overlay_open(r.overlay);
  else if (what == "crash") std::abort();
  else if (what == "term") raise(SIGTERM);
  else if (what == "hang") // the game's thread, or this one
  {
    static std::atomic<bool> stuck{true};
    const auto hang = [] { while (stuck) SDL_Delay(1); };
    Log("hanging: %s", value.c_str());
    if (value == "game") Core::RunOnCPUThread(Console(), hang);
    else hang();
  }
  else if (what == "disc") ChangeDisc(size_t(number - 1));
  else if (what == "style")
  {
    for (int style = 0; style < pads::STYLES; ++style)
      if (value == pads::Name(pads::Style(style))) ChangeStyle(style);
  }
  else if (what == "held")
  {
    for (int player = 0; player < 4; ++player)
    {
      const input::Pad pad = input::State(player);
      unsigned axes = 0;
      for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i) axes |= unsigned(std::abs(pad.axes[i]) > 8000) << i;
      if (pad.buttons | axes) Log("held %s: player %d, %#x %#x", value.c_str(), player + 1, pad.buttons, axes);
    }
    Log("held %s: menu %s", value.c_str(), pogue_overlay_has_input(r.overlay) ? "open" : "closed");
  }
  else if (what == "shake") input::Rumble(number - 1, 0x8000, 0x4000);
  else if (what == "report")
  {
    long pages = 0, resident = 0;
    if (FILE* file = std::fopen("/proc/self/statm", "r"))
    {
      if (std::fscanf(file, "%ld %ld", &pages, &resident) != 2) resident = 0;
      std::fclose(file);
    }
    static uint64_t frames, at;
    const uint64_t now = SDL_GetTicks(), shown = s_frames;
    uint32_t asked, gaps;
    host::Sound(&asked, &gaps);
    Log("report: %.1f frames a second now, %.1f since the last report, speed %.0f %%; sound: %u gaps in %u; %ld MiB", Console().GetPerfMetrics().GetFPS(),
        at && now > at ? double(shown - frames) * 1000 / double(now - at) : 0, Console().GetPerfMetrics().GetSpeed() * 100, gaps, asked, resident * (sysconf(_SC_PAGESIZE) / 1024) / 1024);
    frames = shown, at = now;
  }
  else Log("error script: %s?", what.c_str());
}

// The script's time is the game's, so that a slow computer changes nothing: what is held long enough for the game to see it
// stays so. It is the clock's while the game is paused, and stands still while a state or a picture is being made
long ScriptTurn()
{
  static double turns = 0;
  static uint64_t clock = SDL_GetTicksNS(), ticks = 0;
  const uint64_t clock_now = SDL_GetTicksNS(), ticks_now = Console().GetCoreTiming().GetTicks();
  // (a state that is loaded takes the game's time back)
  const double passed = r.paused ? double(clock_now - clock) / 1e9 : ticks_now > ticks ? double(ticks_now - ticks) / Console().GetSystemTimers().GetTicksPerSecond() : 0;
  clock = clock_now, ticks = ticks_now;
  if (r.saving < 0 && r.loading < 0 && r.wanted.empty()) turns += std::min(passed * 60, 6.0);
  return long(turns);
}

// Waits for what the player does, which ends it at once, or until it is time to look at the rest again
bool Wait(uint64_t looked, SDL_Event* event)
{
  // (by itself SDL would look at the controllers a thousand times a second: input::Prepare)
  SDL_UpdateJoysticks();
  const uint64_t past = std::min(SDL_GetTicks() - looked, LOOK_EVERY - 1);
  const uint64_t most = r.paused ? LOOK_EVERY : pads::Pointing() ? 2 : input::HasController() ? PADS_EVERY : LOOK_EVERY;
  return SDL_WaitEventTimeout(event, int(std::min(LOOK_EVERY - past, most)));
}

void Loop()
{
  uint64_t looked = 0;
  while (r.running && !s_told_to_end)
  {
    if (script::Active() && r.started) script::Run(ScriptTurn(), DoScript);
    SDL_Event event;
    if (Wait(looked, &event)) DoEvent(event);
    while (SDL_PollEvent(&event)) DoEvent(event);
    Core::HostDispatchJobs(Console());
    GivePads();
    if (const uint64_t now = SDL_GetTicks(); now - looked < LOOK_EVERY) continue;
    else looked = now;
    pogue_overlay_sdl3_update(r.helper);
    FollowState();
    FinishPictures();
    if (r.running) DoActions();
    if (r.running) FollowGame();
    KeepVolume(false);
    if (!r.running) break;
    if (!r.mouse_hidden && !pogue_overlay_has_input(r.overlay) && SDL_GetTicks() - r.mouse_at > MOUSE_IDLE)
      SDL_HideCursor(), r.mouse_hidden = true;
    LookAtWindow();
    // A game that shows frames of its own takes the menu along with them
    static bool different = false;
    different |= draw::Show(r.overlay, r.starting && SDL_GetTicks() - r.starting > SHOW_LOADING);
    if (!Going() || (!different && r.wanted.empty()) || (!r.paused && draw::Idle() < 20)) continue;
    different = false;
    draw::AskForRedraw();
    Console().GetFifo().Redraw();
  }
}

void MakeOverlay(const Launch& launch)
{
  PogueOverlaySettings settings;
  pogue_overlay_settings_init(&settings);
  if (!launch.title.empty() || !settings.title) settings.title = r.name.c_str();
  else r.name = settings.title;
  if (Parent()) settings.bar = false;
  settings.log = [](void*, const char* line) { Log("menu: %s", line); };
  r.overlay = pogue_overlay_new(&settings);
}

// What the desktop knows the window by: POGUE_OVERLAY_APP_ID, the name of the game's own desktop entry, else "pogue-game".
// Not Pogue's own, as its entry's picture would then stand for every game
const char* AppId()
{
  const char* given = std::getenv("POGUE_OVERLAY_APP_ID");
  const size_t length = given ? std::strlen(given) : 0;
  const auto fine = [](unsigned char c) { return std::isalnum(c) || c == '.' || c == '-' || c == '_'; };
  const bool fits = length && length <= 200 && std::all_of(given, given + length, fine);
  return fits ? given : "pogue-game";
}

// The icon the launcher gives, else the game's own picture
void SetIcon()
{
  const char* path = std::getenv("POGUE_OVERLAY_ICON");
  SDL_Surface* icon = path && *path ? SDL_LoadPNG(path) : nullptr;
  if (icon) SDL_SetWindowIcon(r.window, icon);
  SDL_DestroySurface(icon);
}

// The game's shape, as large as fits on the display with room to spare
void FirstSize(int* width, int* height)
{
  const bool wide = r.game.wii ? On("widescreen") : On("stretch_3d");
  const int across = wide ? 16 : 4, down = wide ? 9 : 3;
  *height = wide ? 900 : 960, *width = *height * across / down;
  SDL_Rect area;
  if (!SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area)) return;
  const int most = std::min(area.h * 85 / 100, area.w * 85 / 100 * down / across);
  if (most < *height) *height = std::max(most, 240), *width = *height * across / down;
}

// What Xlib says of an error; by itself it would end the program at the first
struct WindowError
{
  int type;
  void* display;
  unsigned long id, serial;
  unsigned char code, request, minor;
};
std::atomic<unsigned long> s_inside_as; // our window's number, in another program's
std::atomic<bool> s_not_put_in;

void Lost()
{
  s_window_lost = true;
  s_told_to_end = 1;
}

int WindowFailed(void*, WindowError* error)
{
  constexpr int BAD_WINDOW = 3, BAD_DRAWABLE = 9;
  const unsigned long ours = s_inside_as;
  if (!ours) s_not_put_in = true;
  // The other program is gone, and our window with it: the game ends as if it was told to
  else if (error->id == ours && (error->code == BAD_WINDOW || error->code == BAD_DRAWABLE)) Lost();
  return 0;
}

struct WindowGone // Xlib's XDestroyWindowEvent
{
  int type;
  unsigned long serial;
  int sent;
  void* display;
  unsigned long told, window;
};

// Drawing into a window that is gone needn't fail
bool WindowEvent(void*, XEvent* event)
{
  constexpr int DESTROY_NOTIFY = 17;
  const auto* gone = reinterpret_cast<const WindowGone*>(event);
  if (gone->type == DESTROY_NOTIFY && gone->window == s_inside_as) Lost();
  return true;
}

// Puts our window into it before it is ever seen. That program decides from then on where it is and how large
bool EnterParent()
{
  using Id = unsigned long;
  char* end = nullptr;
  const Id parent = std::strtoul(Parent(), &end, 10);
  if (!parent || *end) return SDL_SetError("POGUE_WINDOW_PARENT isn't a window's number: %s", Parent());
  const SDL_PropertiesID all = SDL_GetWindowProperties(r.window);
  void* display = SDL_GetPointerProperty(all, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
  const Id window = Id(SDL_GetNumberProperty(all, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
  if (!display) return SDL_SetError("POGUE_WINDOW_PARENT is for X11 only");
  SDL_SharedObject* library = SDL_LoadObject("libX11.so.6"); // (SDL has it open too)
  const auto find = [&](const char* name) { return library ? SDL_LoadFunction(library, name) : nullptr; };
  using Handler = int (*)(void*, WindowError*);
  const auto handle = reinterpret_cast<Handler (*)(Handler)>(find("XSetErrorHandler"));
  const auto measure = reinterpret_cast<int (*)(void*, Id, Id*, int*, int*, unsigned*, unsigned*, unsigned*, unsigned*)>(find("XGetGeometry"));
  const auto move = reinterpret_cast<int (*)(void*, Id, Id, int, int)>(find("XReparentWindow"));
  const auto sync = reinterpret_cast<int (*)(void*, int)>(find("XSync"));
  if (!handle || !measure || !move || !sync) return SDL_SetError("libX11.so.6 can't be used");
  sync(display, 0);
  handle(WindowFailed);
  Id root;
  int x, y;
  unsigned width, height, border, depth;
  if (!measure(display, parent, &root, &x, &y, &width, &height, &border, &depth)) s_not_put_in = true;
  else move(display, window, parent, 0, 0);
  sync(display, 0);
  if (s_not_put_in) return SDL_SetError("there is no window %lu to be in", parent);
  s_inside_as = window;
  SDL_SetX11EventHook(WindowEvent, nullptr);
  // Its size, which the resolution goes by, is only known once it is there
  SDL_ShowWindow(r.window);
  SDL_SyncWindow(r.window);
  SDL_GetWindowSizeInPixels(r.window, &x, &y);
  Log("window: in %lu, %dx%d", parent, x, y);
  return true;
}

bool MakeWindow(bool windowed, bool vulkan)
{
  const bool inside = Parent();
  int width, height;
  FirstSize(&width, &height);
  SDL_WindowFlags flags = (vulkan ? SDL_WINDOW_VULKAN : 0) | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN |
                          pogue_overlay_sdl3_window_flags(r.overlay);
  if (inside) flags |= SDL_WINDOW_BORDERLESS;
  else if (!windowed) flags |= SDL_WINDOW_FULLSCREEN;
  r.window = SDL_CreateWindow(r.name.c_str(), width, height, flags);
  if (!r.window) return false;
  if (inside && !EnterParent()) return false;
  if (!inside) SDL_SetWindowMinimumSize(r.window, 320, 240);
  r.helper = pogue_overlay_sdl3_attach(r.overlay, r.window);
  input::Share(r.helper);
  if (windowed && !inside) pogue_overlay_sdl3_set_picture_size(r.helper, width, height);
  SetIcon();
  return true;
}

// False if another program has it. One that ends may still write what was saved last, and is waited for
bool Lock(const fs::path& path)
{
  s_lock = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
  if (s_lock < 0) return false;
  for (int waited = 0; flock(s_lock, LOCK_EX | LOCK_NB); waited += 20)
  {
    if (errno != EWOULDBLOCK || waited >= LONGEST_END || flock(s_lock, LOCK_SH | LOCK_NB)) return false;
    if (!waited) Log("the last game is still ending: waiting for it");
    flock(s_lock, LOCK_UN);
    SDL_Delay(20);
  }
  return true;
}

// What the core draws in
bool Surface(WindowSystemInfo* to)
{
  const SDL_PropertiesID all = SDL_GetWindowProperties(r.window);
  const char* driver = SDL_GetCurrentVideoDriver();
  if (driver && !std::strcmp(driver, "wayland"))
  {
    to->type = WindowSystemType::Wayland;
    to->display_connection = SDL_GetPointerProperty(all, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
    to->render_window = SDL_GetPointerProperty(all, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
  }
  else
  {
    to->type = WindowSystemType::X11;
    to->display_connection = SDL_GetPointerProperty(all, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
    to->render_window = reinterpret_cast<void*>(SDL_GetNumberProperty(all, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
  }
  to->render_surface = to->render_window;
  return to->display_connection && to->render_window;
}

std::unique_ptr<BootParameters> MakeStart(const std::string& state)
{
  BootSessionData session = state.empty() ? BootSessionData() : BootSessionData(state, DeleteSavestateAfterBoot::No);
  const std::string path = r.game.discs[r.disc].string();
  switch (r.game.kind)
  {
    case Kind::DISC:
    {
      auto volume = DiscIO::CreateDiscForCore(path);
      if (!volume) return nullptr;
      BootParameters::Disc disc{path, std::move(volume), {}};
      // The core goes through these by itself, from the one that is in
      if (r.game.discs.size() > 1)
        for (size_t i = 0; i < r.game.discs.size(); ++i) disc.auto_disc_change_paths.push_back(r.game.discs[(r.disc + i) % r.game.discs.size()].string());
      return std::make_unique<BootParameters>(std::move(disc), std::move(session));
    }
    case Kind::TITLE:
    {
      auto title = DiscIO::CreateWAD(path);
      if (!title) return nullptr;
      return std::make_unique<BootParameters>(std::move(*title), std::move(session));
    }
    default:
      return std::make_unique<BootParameters>(BootParameters::Executable{path, std::make_unique<DolReader>(path)}, std::move(session));
  }
}

// Dolphin's folder. Its settings are made anew each time, so that one that was given once doesn't stay
bool PrepareCore()
{
  const fs::path core = r.data / "core", nand = r.data / "nand";
  std::error_code error;
  fs::remove_all(core / "Config", error);
  // Shaders made by another version may not be right for this one. The lists of those that each game uses have a number of
  // their own that says so: with them, they are begun at the start and not when the game first needs each
  const std::string now = DOLPHIN_POGUE_VERSION;
  const fs::path cache = core / "Cache", stamp = cache / "version";
  const auto then = ReadFile(stamp, 256);
  const bool same = then && std::string(then->begin(), then->end()) == now;
  if (!same)
  {
    std::vector<fs::path> old;
    for (fs::directory_iterator it(cache, error), end; !error && it != end; it.increment(error))
      if (it->path().extension() != ".uidcache") old.push_back(it->path());
    for (const fs::path& each : old) fs::remove_all(each, error);
  }
  fs::create_directories(cache, error), fs::create_directories(nand, error);
  if (!same && !WriteFile(stamp, now.data(), now.size())) return false;
  if (access(cache.c_str(), W_OK) || access(nand.c_str(), W_OK)) return false;
  UICommon::SetUserDirectory(core.string() + "/");
  UICommon::CreateDirectories();
  UICommon::Init();
  host::TakeMessages();
  Config::SetBase(Config::MAIN_FS_PATH, nand.string() + "/");
  Config::OnConfigChanged();
  return true;
}

} // namespace

int Play(const Launch& launch)
{
  Problem problem;
  const std::optional<Game> game = GameToPlay(launch.path, &r.disc, &problem);
  if (!game) return Fail(problem.code.c_str(), problem.message);
  if (!script::Read()) return Fail("bad-script", "DOLPHIN_POGUE_SCRIPT can't be read");
  r.game = *game;
  r.data = DataFolder();
  r.states = r.data / "states" / r.game.Key();
  std::error_code error;
  bool good = true;
  for (const fs::path& folder : {r.data, r.states}) fs::create_directories(folder, error), good = good && !access(folder.c_str(), W_OK);
  if (!good) return Fail("data-folder", "can't write to " + r.data.string());
  const uint64_t asked = SDL_GetTicks();
  if (!Lock(r.data / "lock")) return Fail("already-running", "a GameCube or Wii game is running already");
  const int waited = int(SDL_GetTicks() - asked);
  // States that were never finished
  std::vector<fs::path> unfinished;
  for (fs::directory_iterator it(r.states, error), end; !error && it != end; it.increment(error))
    if (it->path().extension() == ".tmp") unfinished.push_back(it->path());
  for (const fs::path& each : unfinished) fs::remove(each, error);
  StartLog();
  Log("dolphin-pogue %s: %s, %s", DOLPHIN_POGUE_VERSION, r.game.Key().c_str(), r.game.name.c_str());
  if (waited > 10) Log("the last game was still ending: waited %d ms for it", waited);
  r.name = !launch.title.empty() ? launch.title : r.game.name;

  watch::Start();
  HandleSignals();
  // The last line on stderr is for whoever started the program
  SDL_SetLogOutputFunction([](void*, int, SDL_LogPriority, const char* text) { Log("sdl: %s", text); }, nullptr);
  const Card card = FindCard();
  const std::string& graphics = Get("graphics");
  const bool vulkan = graphics == "vulkan" || (graphics == "auto" && card.vulkan);
  if (graphics == "vulkan" && !card.vulkan) return Fail("no-graphics", "the graphics card or the sound could not be used");
  input::Prepare();
  SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
  // It only draws borders, and the window has its own bar. If the desktop goes away it can loop for ever
  SDL_SetHint(SDL_HINT_VIDEO_WAYLAND_ALLOW_LIBDECOR, "0");
  if (!vulkan || Parent()) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
  SDL_SetAppMetadata(r.name.c_str(), nullptr, AppId());
  if (!SDL_Init(SDL_INIT_VIDEO)) return Fail("no-window", std::string("no window could be opened: ") + SDL_GetError());
  MakeOverlay(launch);
  if (!MakeWindow(launch.windowed, vulkan)) return Fail("no-window", std::string("no window could be opened: ") + SDL_GetError());

  if (!PrepareCore()) return Fail("data-folder", "can't write to " + r.data.string());
  Computer computer;
  computer.vulkan = vulkan, computer.software = card.software, computer.adapter = card.number, computer.memory = card.memory;
  Configure(computer);
  UseSaves(r.game, r.data);
  UseContent(launch.content, r.game);
  Log("graphics: %s, %s, %d MiB of its own, %d times the resolution", vulkan ? "Vulkan" : "OpenGL", card.name.c_str(), card.memory,
      Config::Get(Config::GFX_EFB_SCALE));
  Config::SetBase(Config::MAIN_AUDIO_VOLUME, StoredVolume());
  // The network adapter is there for a game to find. It opens nothing before the game uses it
  const bool lan = !r.game.wii && On("lan");
  Config::SetBase(Config::MAIN_SERIAL_PORT_1, lan ? ExpansionInterface::EXIDeviceType::EthernetPogue : ExpansionInterface::EXIDeviceType::None);
  if (lan) lan::Start({r.game.id.size() >= 6 ? r.game.id.substr(0, 3) : r.game.Key(), Get("lan_peers"), r.data, Parent() != nullptr});

  pogue_overlay_set_state_slots(r.overlay, STATE_SLOTS);
  for (int slot = 0; slot < STATE_SLOTS; ++slot) ShowSlot(slot);
  pogue_overlay_set_volume(r.overlay, StoredVolume());
  pogue_overlay_set_screenshot(r.overlay, true);
  // (after the menu, which opens every controller that is there when it starts)
  if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) Log("error the controllers can't be read: %s", SDL_GetError());
  script::Start(r.window);
  input::Open(On("rumble"), r.game.wii && On("motion"));
  if (!Parent()) SDL_ShowWindow(r.window);
  r.mouse_at = SDL_GetTicks();
  LookAtWindow();

  WindowSystemInfo surface;
  if (!Surface(&surface)) return Fail("no-window", "no window could be opened: it has no surface");
  pads::Setup setup;
  setup.wii = r.game.wii, setup.program = r.game.kind == Kind::PROGRAM;
  setup.real_remotes = On("wii_remotes"), setup.motion = On("motion");
  setup.style = ChooseStyle();
  pads::Write(setup);
  UICommon::InitControllers(surface);
  pads::Start();
  pads::SetPlayers(r.players = input::Players());
  if (r.game.wii) Log("Wii controller: %s", pads::Name(pads::Now()));
  ShowDiscs();
  ShowStyles();

  const Common::EventHook hook = GetVideoEvents().after_present_event.Register([](PresentInfo& info) { s_frames = info.frame_count + 1; });
  const std::string state = launch.state ? StateFile(launch.state - 1).string() : "";
  host::StartSound();
  r.starting = SDL_GetTicks();
  std::unique_ptr<BootParameters> start;
  if (!state.empty() && access(state.c_str(), R_OK)) r.error_code = "bad-state", r.error = "the saved state could not be loaded";
  else if (!(start = MakeStart(state)) || !BootManager::BootCore(Console(), std::move(start), surface))
    r.error_code = "cant-start", r.error = "the game could not be started";
  else
  {
    // gamescope's part of Vulkan waits for ever for a message that this thread has read before it. A busy computer takes seconds
    while (vulkan && !draw::HasSurface() && !Core::IsUninitialized(Console()) && !s_told_to_end && SDL_GetTicks() - r.starting < LONGEST_START) SDL_Delay(5);
    watch::Look(WantsOut);
    Loop();
  }
  Quit();
}

} // namespace pogue
