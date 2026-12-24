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
  {"en-x-pirate", {"Helm", "Wii Remote", "Wii Remote, keeled over", "Wii Remote an' Nunchuk", "Classic Controller", "GameCube Controller"}},
  {"es", {"Mando", "Mando de Wii", "Mando de Wii en horizontal", "Mando de Wii y Nunchuk", "Mando clásico", "Mando de GameCube"}},
  {"fr", {"Manette", "Télécommande Wii", "Télécommande Wii à l'horizontale", "Télécommande Wii et Nunchuk", "Manette classique", "Manette GameCube"}},
  {"it", {"Controller", "Telecomando Wii", "Telecomando Wii in orizzontale", "Telecomando Wii e Nunchuk", "Controller tradizionale", "Controller GameCube"}},
  {"ja", {"コントローラー", "Wiiリモコン", "Wiiリモコン（横持ち）", "Wiiリモコンとヌンチャク", "クラシックコントローラ", "ゲームキューブコントローラ"}},
  {"ko", {"컨트롤러", "Wii 리모컨", "Wii 리모컨(가로)", "Wii 리모컨과 눈차크", "클래식 컨트롤러", "게임큐브 컨트롤러"}},
  {"mi", {"Pūmana kēmu", "Wii Remote", "Wii Remote huapae", "Wii Remote me te Nunchuk", "Classic Controller", "Pūmana kēmu GameCube"}},
  {"pl", {"Kontroler", "Pilot Wii", "Pilot Wii (poziomo)", "Pilot Wii i Nunchuk", "Kontroler Classic", "Kontroler GameCube"}},
  {"pt-BR", {"Controle", "Wii Remote", "Wii Remote na horizontal", "Wii Remote e Nunchuk", "Classic Controller", "Controle de GameCube"}},
  {"ru", {"Контроллер", "Пульт Wii", "Пульт Wii (горизонтально)", "Пульт Wii и нунчак", "Классический контроллер", "Контроллер GameCube"}},
  {"tr", {"Oyun kumandası", "Wii Kumandası", "Wii Kumandası (yatay)", "Wii Kumandası ve Nunchuk", "Klasik Kumanda", "GameCube Kumandası"}},
  {"uk", {"Контролер", "Пульт Wii", "Пульт Wii (горизонтально)", "Пульт Wii та нунчак", "Класичний контролер", "Контролер GameCube"}},
  {"zh-CN", {"手柄", "Wii 遥控器", "Wii 遥控器（横握）", "Wii 遥控器和双节棍", "经典手柄", "GameCube 手柄"}},
};

// As pogue-overlay chooses its own
const Language* Find(std::string wanted)
{
  wanted = wanted.substr(0, wanted.find_first_of(".@"));
  for (char& c : wanted)
    if (c == '_') c = '-';
  for (const Language& each : LANGUAGES)
    if (!strcasecmp(each.code, wanted.c_str())) return &each;
  const std::string base = wanted.substr(0, wanted.find('-'));
  for (const Language& each : LANGUAGES)
    if (std::strcmp(each.code, "en-x-pirate") && !strcasecmp(std::string(each.code).substr(0, std::strcspn(each.code, "-")).c_str(), base.c_str())) return &each;
  return nullptr;
}

const Language* Choose()
{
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
