#include "pads.h"

#include "draw.h"
#include "input.h"

#include "Common/Config/Config.h"
#include "Common/FileUtil.h"
#include "Core/Config/MainSettings.h"
#include "Core/Config/WiimoteSettings.h"
#include "Core/HW/SI/SI_Device.h"
#include "Core/HW/Wiimote.h"
#include "InputCommon/ControllerInterface/ControllerInterface.h"
#include "InputCommon/InputConfig.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>

namespace pogue::pads {

namespace {

constexpr int PLAYERS = 4;

// What a player's gamepad, mouse and movements give the core: numbers from 0 to 1, those of movement in SI units
enum Value
{
  SOUTH, EAST, WEST, NORTH, BACK, START, LEFT_CLICK, RIGHT_CLICK, LEFT_SHOULDER, RIGHT_SHOULDER, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT,
  LEFT_TRIGGER, RIGHT_TRIGGER,
  LEFT_X_MINUS, LEFT_X_PLUS, LEFT_Y_MINUS, LEFT_Y_PLUS, RIGHT_X_MINUS, RIGHT_X_PLUS, RIGHT_Y_MINUS, RIGHT_Y_PLUS, // Y goes down
  MOUSE_LEFT, MOUSE_MIDDLE, MOUSE_RIGHT,
  POINT_LEFT, POINT_RIGHT, POINT_UP, POINT_DOWN,
  ACCEL_UP, ACCEL_DOWN, ACCEL_LEFT, ACCEL_RIGHT, ACCEL_FORWARD, ACCEL_BACKWARD,
  GYRO_UP, GYRO_DOWN, GYRO_ROLL_LEFT, GYRO_ROLL_RIGHT, GYRO_LEFT, GYRO_RIGHT,
  VALUES
};
const char* const NAMES[VALUES] = {
  "S", "E", "W", "N", "Back", "Start", "L3", "R3", "LB", "RB", "DU", "DD", "DL", "DR",
  "LT", "RT",
  "LL", "LR", "LU", "LD", "RL", "RR", "RU", "RD",
  "ML", "MM", "MR",
  "PL", "PR", "PU", "PD",
  "AU", "AD", "AL", "AR", "AF", "AB",
  "GU", "GD", "GRL", "GRR", "GL", "GR",
};

std::atomic<float> s_values[PLAYERS][VALUES];
std::atomic<float> s_motors[PLAYERS];
Setup s_setup;
Style s_style = NUNCHUK;
unsigned s_players = 1;
struct { double x = 0, y = 0; } s_point[PLAYERS];
uint64_t s_updated_at;
bool s_pointing;

class Player : public ciface::Core::Device
{
public:
  explicit Player(int number)
  {
    for (int value = 0; value < VALUES; ++value) AddInput(new Reading(number, value));
    AddOutput(new Motor(number));
  }
  std::string GetName() const override { return "Pad"; }
  std::string GetSource() const override { return "Pogue"; }
  bool IsVirtualDevice() const override { return true; }

private:
  class Reading : public Input
  {
  public:
    Reading(int player, int value) : player_(player), value_(value) {}
    std::string GetName() const override { return NAMES[value_]; }
    ControlState GetState() const override { return s_values[player_][value_].load(std::memory_order_relaxed); }

  private:
    int player_, value_;
  };
  class Motor : public Output
  {
  public:
    explicit Motor(int player) : player_(player) {}
    std::string GetName() const override { return "Motor"; }
    void SetState(ControlState state) override { s_motors[player_] = float(state); }

  private:
    int player_;
  };
};

// "NAME = `value`" for each control of a group
using Lines = std::vector<std::pair<std::string, std::string>>;

std::string Text(const std::string& section, int player, const Lines& lines)
{
  std::string text = "[" + section + std::to_string(player + 1) + "]\nDevice = Pogue/" + std::to_string(player) + "/Pad\n";
  for (const auto& [name, what] : lines) text += name + " = " + what + "\n";
  return text;
}

std::string Calibration()
{
  // The sticks reach 100 at their edge, all the way round
  std::string all;
  for (int i = 0; i < 32; ++i) all += i ? " 100.00" : "100.00";
  return all;
}

void AddStick(Lines* lines, const std::string& group, char side)
{
  const std::string s(1, side);
  for (const auto& [name, way] : {std::pair{"Up", "U"}, {"Down", "D"}, {"Left", "L"}, {"Right", "R"}}) lines->push_back({group + "/" + name, "`" + s + way + "`"});
  lines->push_back({group + "/Calibration", Calibration()});
  lines->push_back({group + "/Dead Zone", "9."});
}

Lines GameCubePad()
{
  Lines lines = {
    {"Buttons/A", "`S`"}, {"Buttons/B", "`W`"}, {"Buttons/X", "`E`"}, {"Buttons/Y", "`N`"}, {"Buttons/Z", "`RB`"}, {"Buttons/Start", "`Start`"},
    {"Triggers/L", "`LT` | `LB`"}, {"Triggers/R", "`RT`"}, {"Triggers/L-Analog", "`LT`"}, {"Triggers/R-Analog", "`RT`"},
    {"D-Pad/Up", "`DU`"}, {"D-Pad/Down", "`DD`"}, {"D-Pad/Left", "`DL`"}, {"D-Pad/Right", "`DR`"},
    {"Rumble/Motor", "`Motor`"}, {"Options/Always Connected", "True"}};
  AddStick(&lines, "Main Stick", 'L');
  AddStick(&lines, "C-Stick", 'R');
  return lines;
}

Lines WiiRemote(Style style)
{
  Lines lines = {{"Rumble/Motor", "`Motor`"}, {"IR/Up", "`PU`"}, {"IR/Down", "`PD`"}, {"IR/Left", "`PL`"}, {"IR/Right", "`PR`"}, {"IMUIR/Enabled", "False"}};
  const auto add = [&](const Lines& more) { lines.insert(lines.end(), more.begin(), more.end()); };
  if (s_setup.motion && style != CLASSIC)
    add({{"IMUAccelerometer/Up", "`AU`"}, {"IMUAccelerometer/Down", "`AD`"}, {"IMUAccelerometer/Left", "`AL`"}, {"IMUAccelerometer/Right", "`AR`"},
         {"IMUAccelerometer/Forward", "`AF`"}, {"IMUAccelerometer/Backward", "`AB`"}, {"IMUGyroscope/Pitch Up", "`GU`"}, {"IMUGyroscope/Pitch Down", "`GD`"},
         {"IMUGyroscope/Roll Left", "`GRL`"}, {"IMUGyroscope/Roll Right", "`GRR`"}, {"IMUGyroscope/Yaw Left", "`GL`"}, {"IMUGyroscope/Yaw Right", "`GR`"}});
  switch (style)
  {
    case SIDEWAYS: // held like a small gamepad: the right thumb is on 1 and 2
      add({{"Options/Sideways Wiimote", "True"}, {"Buttons/1", "`W`"}, {"Buttons/2", "`S` | `ML`"}, {"Buttons/A", "`N`"}, {"Buttons/B", "`E` | `RT` | `MR`"},
           {"Buttons/-", "`Back`"}, {"Buttons/+", "`Start`"}, {"Buttons/Home", "`L3`"},
           {"D-Pad/Up", "`DU` | `LU`"}, {"D-Pad/Down", "`DD` | `LD`"}, {"D-Pad/Left", "`DL` | `LL`"}, {"D-Pad/Right", "`DR` | `LR`"},
           {"Shake/X", "`RB` | `LB` | `MM`"}, {"Shake/Y", "`RB` | `LB` | `MM`"}, {"Shake/Z", "`RB` | `LB` | `MM`"},
           {"Tilt/Forward", "`RU`"}, {"Tilt/Backward", "`RD`"}, {"Tilt/Left", "`RL`"}, {"Tilt/Right", "`RR`"}, {"Tilt/Dead Zone", "15."}});
      break;
    case CLASSIC: // (the Wii Remote it hangs on still has its buttons, for games that begin with it)
      add({{"Extension", "Classic"}, {"Buttons/A", "`ML`"}, {"Buttons/B", "`MR`"},
           {"Classic/Buttons/A", "`E`"}, {"Classic/Buttons/B", "`S`"}, {"Classic/Buttons/X", "`N`"}, {"Classic/Buttons/Y", "`W`"},
           {"Classic/Buttons/ZL", "`LB`"}, {"Classic/Buttons/ZR", "`RB`"}, {"Classic/Buttons/-", "`Back`"}, {"Classic/Buttons/+", "`Start`"},
           {"Classic/Buttons/Home", "`L3`"}, {"Classic/Triggers/L", "`LT`"}, {"Classic/Triggers/R", "`RT`"}, {"Classic/Triggers/L-Analog", "`LT`"},
           {"Classic/Triggers/R-Analog", "`RT`"}, {"Classic/D-Pad/Up", "`DU`"}, {"Classic/D-Pad/Down", "`DD`"}, {"Classic/D-Pad/Left", "`DL`"},
           {"Classic/D-Pad/Right", "`DR`"}});
      AddStick(&lines, "Classic/Left Stick", 'L');
      AddStick(&lines, "Classic/Right Stick", 'R');
      break;
    case REMOTE: // pointed with the right stick and swung with the left one; with the left trigger that tilts
    case NUNCHUK:
      add({{"Buttons/A", "`S` | `ML`"}, {"Buttons/B", "`E` | `RT` | `MR`"}, {"Buttons/1", "`W`"}, {"Buttons/2", "`N`"}, {"Buttons/-", "`Back`"},
           {"Buttons/+", "`Start`"}, {"Buttons/Home", "`L3`"}, {"D-Pad/Up", "`DU`"}, {"D-Pad/Down", "`DD`"}, {"D-Pad/Left", "`DL`"}, {"D-Pad/Right", "`DR`"},
           {"Shake/X", "`RB` | `MM`"}, {"Shake/Y", "`RB` | `MM`"}, {"Shake/Z", "`RB` | `MM`"}});
      if (style == REMOTE)
      {
        for (const auto& [name, way] : {std::pair{"Up", "LU"}, {"Down", "LD"}, {"Left", "LL"}, {"Right", "LR"}})
          lines.push_back({std::string("Swing/") + name, std::string("!`LT` & `") + way + "`"});
        for (const auto& [name, way] : {std::pair{"Forward", "LU"}, {"Backward", "LD"}, {"Left", "LL"}, {"Right", "LR"}})
          lines.push_back({std::string("Tilt/") + name, std::string("`LT` & `") + way + "`"});
        add({{"Swing/Dead Zone", "15."}, {"Tilt/Dead Zone", "15."}});
        break;
      }
      add({{"Extension", "Nunchuk"}, {"Nunchuk/Buttons/C", "`LB`"}, {"Nunchuk/Buttons/Z", "`LT`"}, {"Nunchuk/Shake/X", "`RB` | `MM`"},
           {"Nunchuk/Shake/Y", "`RB` | `MM`"}, {"Nunchuk/Shake/Z", "`RB` | `MM`"}});
      AddStick(&lines, "Nunchuk/Stick", 'L');
      break;
    default: break;
  }
  return lines;
}

void WriteStyle()
{
  const std::string folder = File::GetUserPath(D_CONFIG_IDX);
  std::string pads, remotes;
  for (int player = 0; player < PLAYERS; ++player)
  {
    pads += Text("GCPad", player, GameCubePad());
    remotes += Text("Wiimote", player, WiiRemote(s_style));
  }
  for (const auto& [name, text] : {std::pair{"GCPadNew.ini", &pads}, {"WiimoteNew.ini", &remotes}})
    if (!WriteFile(folder + name, text->data(), text->size(), false)) Log("error %s can't be written", name);
}

// Which ports have a controller, and which Wii Remotes are there
void Connect()
{
  const bool gamecube = !s_setup.wii || s_setup.program || s_style == GAMECUBE;
  const bool remotes = s_setup.wii && (s_setup.program || s_style != GAMECUBE);
  // Real Wii Remotes take the places of nobody's controllers; the keyboard alone is nobody's
  for (int player = 0; player < PLAYERS; ++player)
  {
    const bool here = s_players >> player & 1;
    Config::SetCurrent(Config::GetInfoForSIDevice(player), here && gamecube ? SerialInterface::SIDEVICE_GC_CONTROLLER : SerialInterface::SIDEVICE_NONE);
    Config::SetCurrent(Config::GetInfoForWiimoteSource(player), here && remotes ? WiimoteSource::Emulated
                       : s_setup.wii && s_setup.real_remotes ? WiimoteSource::Real : WiimoteSource::None);
  }
}

} // namespace

const char* Name(Style style)
{
  static const char* const names[STYLES] = {"remote", "sideways", "nunchuk", "classic", "gamecube"};
  return names[style];
}

Style Suits(const std::string& id)
{
  // By the first letters of a game's ID, which it has in every region
  static const std::map<std::string, Style> KNOWN = {
    {"RMC", GAMECUBE}, {"RSB", GAMECUBE}, {"RFE", GAMECUBE}, {"RDS", GAMECUBE}, {"RDB", GAMECUBE},
    {"SX4", CLASSIC}, {"RMH", CLASSIC},
    {"SMN", SIDEWAYS}, {"RK5", SIDEWAYS}, {"R8P", SIDEWAYS}, {"SF8", SIDEWAYS}, {"RWL", SIDEWAYS}, {"SUK", SIDEWAYS}, {"R3O", SIDEWAYS}, {"REX", SIDEWAYS},
    {"RSP", REMOTE}, {"RZT", REMOTE}, {"RHA", REMOTE}, {"RM8", REMOTE}, {"SSQ", REMOTE}, {"ROD", REMOTE}, {"RYW", REMOTE},
  };
  if (const auto it = KNOWN.find(id.substr(0, 3)); it != KNOWN.end()) return it->second;
  // Games of older consoles, by the letter of theirs
  if (id.size() >= 4 && std::string("CEFJLMNPQ").find(id[0]) != std::string::npos) return CLASSIC;
  return NUNCHUK;
}

void Write(const Setup& setup)
{
  s_setup = setup;
  s_style = setup.style;
  WriteStyle();
  Config::SetBase(Config::MAIN_WIIMOTE_CONTINUOUS_SCANNING, setup.wii && setup.real_remotes);
}

void Start()
{
  for (int player = 0; player < PLAYERS; ++player) g_controller_interface.AddDevice(std::make_shared<Player>(player));
  Connect();
}

void Change(Style style)
{
  if (style == s_style) return;
  s_style = style;
  WriteStyle();
  ::Wiimote::GetConfig()->LoadConfig();
  Connect();
  Log("Wii controller: %s", Name(style));
}

Style Now() { return s_style; }

void SetPlayers(unsigned mask)
{
  if (mask == s_players) return;
  s_players = mask;
  Connect();
}

void Update(bool game_has_input)
{
  const uint64_t now = SDL_GetTicksNS();
  const double time = std::min(double(now - s_updated_at) / 1e9, 0.1);
  s_updated_at = now;
  const input::Mouse mouse = input::TakeMouse();
  s_pointing = false;
  for (int player = 0; player < PLAYERS; ++player)
  {
    const input::Pad pad = game_has_input ? input::State(player) : input::Pad{};
    float next[VALUES] = {};
    static const int BUTTONS[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
                                  SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK,
                                  SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_DPAD_UP,
                                  SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT};
    for (int i = 0; i <= PAD_RIGHT; ++i) next[i] = float(pad.buttons >> BUTTONS[i] & 1);
    const auto pair = [&](int less, float value) { next[less] = std::max(0.0f, -value), next[less + 1] = std::max(0.0f, value); };
    const auto axis = [&](int which) { return std::clamp(float(pad.axes[which]) / 32767, -1.0f, 1.0f); };
    next[LEFT_TRIGGER] = std::max(0.0f, axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
    next[RIGHT_TRIGGER] = std::max(0.0f, axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    pair(LEFT_X_MINUS, axis(SDL_GAMEPAD_AXIS_LEFTX)), pair(LEFT_Y_MINUS, axis(SDL_GAMEPAD_AXIS_LEFTY));
    pair(RIGHT_X_MINUS, axis(SDL_GAMEPAD_AXIS_RIGHTX)), pair(RIGHT_Y_MINUS, axis(SDL_GAMEPAD_AXIS_RIGHTY));

    auto& point = s_point[player];
    // The stick moves the pointer, more slowly near its middle: across the picture in about a second
    const double x = axis(SDL_GAMEPAD_AXIS_RIGHTX), y = axis(SDL_GAMEPAD_AXIS_RIGHTY), far = std::hypot(x, y);
    if (far > 0.12)
    {
      const double speed = std::min(1.0, (far - 0.12) / 0.8) * std::min(1.0, 0.25 + far * 0.75) * 2.2 * time / far;
      point.x += x * speed, point.y += y * speed;
      s_pointing = s_setup.wii;
    }
    if (pad.moves)
    {
      // Half the picture is 12.5 degrees across and 10 down, as for the Wii Remote itself
      const auto turned = [&](float rate) { return std::abs(rate) < 0.03f ? 0.0 : double(rate) * time * 180 / 3.14159265; };
      s_pointing = s_setup.wii;
      point.x -= turned(pad.gyro[1]) / 12.5, point.y -= turned(pad.gyro[0]) / 10;
      const auto part = [&](int more, float value) { next[more] = std::max(0.0f, value), next[more + 1] = std::max(0.0f, -value); };
      part(ACCEL_UP, pad.accel[1]), pair(ACCEL_LEFT, pad.accel[0]), pair(ACCEL_FORWARD, pad.accel[2]);
      part(GYRO_UP, pad.gyro[0]), part(GYRO_ROLL_LEFT, pad.gyro[2]), part(GYRO_LEFT, pad.gyro[1]);
    }
    else next[ACCEL_UP] = SDL_STANDARD_GRAVITY;
    if (game_has_input && player == input::MousePlayer())
    {
      next[MOUSE_LEFT] = float(mouse.buttons >> SDL_BUTTON_LEFT & 1);
      next[MOUSE_MIDDLE] = float(mouse.buttons >> SDL_BUTTON_MIDDLE & 1);
      next[MOUSE_RIGHT] = float(mouse.buttons >> SDL_BUTTON_RIGHT & 1);
      const draw::Rect picture = draw::Picture();
      if (mouse.moved && picture.right > picture.left && picture.bottom > picture.top)
      {
        point.x = (double(mouse.x) - picture.left) / (picture.right - picture.left) * 2 - 1;
        point.y = (double(mouse.y) - picture.top) / (picture.bottom - picture.top) * 2 - 1;
      }
    }
    if (next[RIGHT_CLICK] > 0) point = {};
    point.x = std::clamp(point.x, -1.0, 1.0), point.y = std::clamp(point.y, -1.0, 1.0);
    pair(POINT_LEFT, float(point.x)), pair(POINT_UP, float(point.y));
    for (int i = 0; i < VALUES; ++i) s_values[player][i].store(next[i], std::memory_order_relaxed);
  }
}

bool Pointing() { return s_pointing; }

double Shaking(int player) { return s_motors[player]; }

} // namespace pogue::pads
