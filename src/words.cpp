#include "words.h"

#include <strings.h>

#include <cstdlib>
#include <cstring>
#include <string>

namespace pogue {

namespace {

struct Language
{
  const char* code;
  const char* words[WORDS];
};
const Language LANGUAGES[] = {
  {"en", {"Controller", "Wii Remote", "Wii Remote on its side", "Wii Remote and Nunchuk", "Classic Controller", "GameCube Controller"}},
  {"de", {"Controller", "Wii-Fernbedienung", "Wii-Fernbedienung quer", "Wii-Fernbedienung und Nunchuk", "Classic Controller", "GameCube-Controller"}},
  {"en-x-pirate", {"Controller", "Wii Remote", "Wii Remote, keeled over", "Wii Remote an' Nunchuk", "Classic Controller", "GameCube Controller"}},
  {"es", {"Control", "Wii Remote", "Wii Remote en horizontal", "Wii Remote y Nunchuk", "Control Clásico", "Control de GameCube"}},
  {"fr", {"Manette", "Télécommande Wii", "Télécommande Wii à l'horizontale", "Télécommande Wii et Nunchuk", "Manette classique", "Manette GameCube"}},
  {"it", {"Controller", "Telecomando Wii", "Telecomando Wii in orizzontale", "Telecomando Wii e Nunchuk", "Controller tradizionale", "Controller GameCube"}},
  {"ja", {"コントローラー", "Wii リモコン", "Wii リモコン（横持ち）", "Wii リモコンとヌンチャク", "クラシックコントローラ", "ゲームキューブ コントローラ"}},
  {"ko", {"컨트롤러", "Wii 리모컨", "Wii 리모컨(가로로 잡기)", "Wii 리모컨과 눈차크", "클래식 컨트롤러", "게임큐브 컨트롤러"}},
  {"mi", {"Pūmana kēmu", "Wii Remote", "Wii Remote huapae", "Wii Remote me Nunchuk", "Classic Controller", "Pūmana kēmu GameCube"}},
  {"pl", {"Kontroler", "Wii Remote", "Wii Remote (poziomo)", "Wii Remote i Nunchuk", "Classic Controller", "Kontroler GameCube"}},
  {"pt-BR", {"Controle", "Wii Remote", "Wii Remote na horizontal", "Wii Remote e Nunchuk", "Classic Controller", "Controle de GameCube"}},
  {"ru", {"Контроллер", "Wii Remote", "Wii Remote (горизонтально)", "Wii Remote и Nunchuk", "Classic Controller", "Контроллер GameCube"}},
  {"tr", {"Kumanda", "Wii Remote", "Wii Remote (yatay)", "Wii Remote ve Nunchuk", "Classic Controller", "GameCube Kumandası"}},
  {"uk", {"Контролер", "Wii Remote", "Wii Remote (горизонтально)", "Wii Remote і Nunchuk", "Classic Controller", "Контролер GameCube"}},
  {"zh-CN", {"手柄", "Wii 遥控器", "Wii 遥控器（横握）", "Wii 遥控器和双节棍", "经典手柄", "GameCube 手柄"}},
  {"zh-TW", {"控制器", "Wii 遙控器", "橫握 Wii 遙控器", "Wii 遙控器和雙節棍控制器", "Classic Controller", "GameCube 控制器"}},
  {"hi", {"कंट्रोलर", "Wii Remote", "Wii Remote (आड़ा)", "Wii Remote और Nunchuk", "Classic Controller", "GameCube कंट्रोलर"}},
  {"id", {"Kontroler", "Wii Remote", "Wii Remote mendatar", "Wii Remote dan Nunchuk", "Classic Controller", "Kontroler GameCube"}},
  {"vi", {"Tay cầm", "Wii Remote", "Wii Remote cầm ngang", "Wii Remote và Nunchuk", "Classic Controller", "Tay cầm GameCube"}},
  {"th", {"คอนโทรลเลอร์", "Wii Remote", "Wii Remote แนวนอน", "Wii Remote และ Nunchuk", "Classic Controller", "คอนโทรลเลอร์ GameCube"}},
  {"ar", {"وحدة التحكم", "Wii Remote", "Wii Remote أفقياً", "Wii Remote وNunchuk", "Classic Controller", "وحدة تحكم GameCube"}},
};

// As pogue-overlay chooses its own
const Language* Find(std::string wanted)
{
  wanted = wanted.substr(0, wanted.find_first_of(".@"));
  for (char& c : wanted)
    if (c == '_') c = '-';
  // Hong Kong and Macau write as Taiwan does, everywhere else as China; "in" is the old code of Indonesian
  if (!strncasecmp(wanted.c_str(), "zh", 2) && (wanted.size() == 2 || wanted[2] == '-'))
  {
    const bool traditional = strcasestr(wanted.c_str(), "-Hant") || strcasestr(wanted.c_str(), "-TW") || strcasestr(wanted.c_str(), "-HK") ||
                             strcasestr(wanted.c_str(), "-MO");
    wanted = traditional && !strcasestr(wanted.c_str(), "-Hans") ? "zh-TW" : "zh-CN";
  }
  if (!strcasecmp(wanted.substr(0, wanted.find('-')).c_str(), "in")) wanted = "id";
  for (const Language& each : LANGUAGES)
    if (!strcasecmp(each.code, wanted.c_str())) return &each;
  const std::string base = wanted.substr(0, wanted.find('-'));
  for (const Language& each : LANGUAGES)
    if (std::strcmp(each.code, "en-x-pirate") && !strcasecmp(std::string(each.code).substr(0, std::strcspn(each.code, "-")).c_str(), base.c_str())) return &each;
  return nullptr;
}

const Language* Choose()
{
  // the menu's
  if (const char* wanted = std::getenv("POGUE_OVERLAY_LANGUAGE"))
    if (const Language* found = Find(wanted)) return found;
  if (const char* list = std::getenv("LANGUAGE"))
    for (const char* at = list; *at;)
    {
      const size_t length = std::strcspn(at, ":");
      if (const Language* found = length ? Find(std::string(at, length)) : nullptr) return found;
      at += length + (at[length] == ':');
    }
  for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"})
    if (const char* value = std::getenv(name); value && *value)
    {
      const Language* found = Find(value);
      return found ? found : &LANGUAGES[0];
    }
  return &LANGUAGES[0];
}

} // namespace

const char* Word(WordId id)
{
  static const Language* const language = Choose();
  return language->words[id];
}

} // namespace pogue
