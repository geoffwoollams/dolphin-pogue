#include "script.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

namespace pogue::script {

namespace {

std::multimap<long, std::vector<std::string>> s_commands; // by turn
bool s_active;
long s_turn, s_read_turn; // the one it is, and the one of the last line read
std::ifstream s_file;
SDL_Window* s_window;
SDL_Joystick* s_pads[4];
int s_count = 1;

const std::map<std::string, int> BUTTONS = {
  {"a", SDL_GAMEPAD_BUTTON_SOUTH}, {"b", SDL_GAMEPAD_BUTTON_EAST}, {"x", SDL_GAMEPAD_BUTTON_WEST},
  {"y", SDL_GAMEPAD_BUTTON_NORTH}, {"back", SDL_GAMEPAD_BUTTON_BACK}, {"guide", SDL_GAMEPAD_BUTTON_GUIDE},
  {"start", SDL_GAMEPAD_BUTTON_START}, {"ls", SDL_GAMEPAD_BUTTON_LEFT_STICK}, {"rs", SDL_GAMEPAD_BUTTON_RIGHT_STICK},
  {"lb", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER}, {"rb", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}, {"up", SDL_GAMEPAD_BUTTON_DPAD_UP},
  {"down", SDL_GAMEPAD_BUTTON_DPAD_DOWN}, {"left", SDL_GAMEPAD_BUTTON_DPAD_LEFT}, {"right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT}};
const std::map<std::string, int> AXES = {
  {"lx", SDL_GAMEPAD_AXIS_LEFTX}, {"ly", SDL_GAMEPAD_AXIS_LEFTY}, {"rx", SDL_GAMEPAD_AXIS_RIGHTX},
  {"ry", SDL_GAMEPAD_AXIS_RIGHTY}, {"lt", SDL_GAMEPAD_AXIS_LEFT_TRIGGER}, {"rt", SDL_GAMEPAD_AXIS_RIGHT_TRIGGER}};

SDL_Joystick* AddPad(int number)
{
  static const std::string names[] = {"Script 1", "Script 2", "Script 3", "Script 4"};
  SDL_VirtualJoystickDesc pad;
  SDL_INIT_INTERFACE(&pad);
  pad.type = SDL_JOYSTICK_TYPE_GAMEPAD;
  pad.vendor_id = 0xFFFF, pad.product_id = 0xFFFF;
  pad.naxes = SDL_GAMEPAD_AXIS_COUNT;
  pad.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
  pad.name = names[number].c_str();
  pad.Rumble = [](void*, Uint16 strong, Uint16 weak) {
    Log("script: rumble %u %u at turn %ld", strong, weak, s_turn);
    return true;
  };
  return SDL_OpenJoystick(SDL_AttachVirtualJoystick(&pad));
}

void Key(const std::string& name, bool down)
{
  std::string spaced = name; // Left_Shift
  std::replace(spaced.begin(), spaced.end(), '_', ' ');
  SDL_Event event{};
  event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
  event.key.windowID = SDL_GetWindowID(s_window);
  event.key.scancode = SDL_GetScancodeFromName(spaced.c_str());
  event.key.down = down;
  SDL_PushEvent(&event);
}

// A button as [PAD:]NAME
void Set(std::string name, float value)
{
  SDL_Joystick* pad = s_pads[0];
  if (name.size() > 2 && name[1] == ':') pad = s_pads[std::clamp(name[0] - '1', 0, 3)], name.erase(0, 2);
  if (const auto it = BUTTONS.find(name); it != BUTTONS.end()) SDL_SetJoystickVirtualButton(pad, it->second, value != 0);
  else if (const auto at = AXES.find(name); at != AXES.end())
  {
    // A trigger at rest is at the least end of its axis
    if (at->second >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER) value = value * 2 - 1;
    SDL_SetJoystickVirtualAxis(pad, at->second, Sint16(std::clamp(value, -1.0f, 1.0f) * 32767));
  }
  else Log("error script: no button %s", name.c_str());
}

void ReadLine(const std::string& line)
{
  std::istringstream text(line);
  std::vector<std::string> words;
  for (std::string word; text >> word;) words.push_back(word);
  if (words.empty() || words[0][0] == '#') return;
  // A number is a turn, +NUMBER that long after the line before; without either it is at the same time
  if (words[0][0] == '+' || (words[0][0] >= '0' && words[0][0] <= '9'))
  {
    const long number = std::atol(words[0].c_str() + (words[0][0] == '+'));
    s_read_turn = words[0][0] == '+' ? s_read_turn + number : number;
    words.erase(words.begin());
  }
  if (words.empty()) return;
  if (words[0] == "pads" && words.size() > 1) s_count = std::clamp(std::atoi(words[1].c_str()), 0, 4);
  else if ((words[0] == "press" || words[0] == "key") && words.size() > 1)
  {
    const long time = words.size() > 2 ? std::atol(words[2].c_str()) : 6;
    const bool key = words[0] == "key";
    s_commands.emplace(s_read_turn, std::vector<std::string>{key ? "keydown" : "hold", words[1]});
    s_commands.emplace(s_read_turn + time, std::vector<std::string>{key ? "keyup" : "release", words[1]});
  }
  // repeat BUTTON EVERY TIMES
  else if (words[0] == "repeat" && words.size() > 3)
    for (int i = 0; i < std::atoi(words[3].c_str()); ++i)
    {
      s_commands.emplace(s_read_turn + i * std::atol(words[2].c_str()), std::vector<std::string>{"hold", words[1]});
      s_commands.emplace(s_read_turn + i * std::atol(words[2].c_str()) + 6, std::vector<std::string>{"release", words[1]});
    }
  else s_commands.emplace(s_read_turn, words);
}

} // namespace

bool Active() { return s_active; }

bool Read()
{
  const char* path = std::getenv("DOLPHIN_POGUE_SCRIPT");
  if (!path || !*path) return true;
  s_file.open(path);
  if (!s_file) return false;
  s_active = true;
  for (std::string line; std::getline(s_file, line);) ReadLine(line);
  if (s_count) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  return true;
}

void Start(SDL_Window* window)
{
  s_window = window;
  if (!s_active) return;
  for (int i = 0; i < s_count; ++i) s_pads[i] = AddPad(i);
  for (int i = 0; i < s_count; ++i)
    for (const char* trigger : {"lt", "rt"}) Set(std::to_string(i + 1) + ":" + trigger, 0);
  SDL_UpdateJoysticks();
}

void Run(long turn, void (*other)(const std::vector<std::string>& words))
{
  if (!s_active) return;
  // Lines may be added while the game runs; their turns are counted from when they are read
  if (turn / 6 != s_turn / 6)
  {
    s_file.clear();
    for (std::string line; std::getline(s_file, line);)
    {
      s_read_turn = std::max(s_read_turn, turn);
      ReadLine(line);
    }
  }
  if (turn - s_turn > 6) Log("script: turn %ld comes %ld after the last", turn, turn - s_turn);
  s_turn = turn;
  // After a slow turn (a picture was written, say) a button's press and release can both be due. SDL looks at the buttons
  // once a turn and would see neither, so what comes after either of them waits for the next one
  long changed = turn;
  while (!s_commands.empty() && s_commands.begin()->first <= changed)
  {
    const long due = s_commands.begin()->first;
    const std::vector<std::string> words = std::move(s_commands.begin()->second);
    s_commands.erase(s_commands.begin());
    if (words[0] == "hold" || words[0] == "release") changed = due;
    if (words[0] == "hold" && words.size() > 1) Set(words[1], words.size() > 2 ? std::strtof(words[2].c_str(), nullptr) : 1);
    else if (words[0] == "release" && words.size() > 1) Set(words[1], 0);
    else if (words[0] == "keydown" && words.size() > 1) Key(words[1], true);
    else if (words[0] == "keyup" && words.size() > 1) Key(words[1], false);
    else if (words[0] == "unplug") SDL_DetachVirtualJoystick(SDL_GetJoystickID(s_pads[0]));
    else other(words);
  }
}

} // namespace pogue::script
