// What the menu says of its own besides pogue-overlay's texts, in the player's language.
#pragma once

namespace pogue {

// (from WORD_REMOTE on in the order of pads.h's styles)
enum WordId { WORD_CONTROLLER, WORD_REMOTE, WORD_SIDEWAYS, WORD_NUNCHUK, WORD_CLASSIC, WORD_GAMECUBE, WORDS };
const char* Word(WordId id);

} // namespace pogue
