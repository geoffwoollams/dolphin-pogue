// A Wii title's picture, from the opening.bnr of a disc or the first content of an installable title.
#pragma once

#include "discs.h"

namespace pogue {
Image ReadWiiBanner(const std::vector<uint8_t>& file);
}
