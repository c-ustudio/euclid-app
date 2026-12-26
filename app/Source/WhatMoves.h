// What moves each ring, read from the engine: its DUCK and its routes, those that are on and reach something in the sound or the
// generator it has now. The strongest first. (App keeps them in View: RingView::moves)
#pragma once
#include "euclid/core.h"
#include "euclid/sound.h"
#include "Moves.h"
#include <cstdint>
#include <vector>

namespace moves {
std::vector<eui::Move> of(const euclid::Engine& E, const euclid::Sound& S, int ring);
uint64_t stamp(const euclid::Engine& E, const euclid::Sound& S, int ring);   // another number when that list could be another
bool reaches(const euclid::Engine& E, const euclid::Sound& S, int ring, const euclid::ModRoute& r);
}
