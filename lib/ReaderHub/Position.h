#pragma once
#include <cstdint>

namespace readerhub {

// Protocol position <-> CrossPoint's visibleTextOffset (see CrossPointPosition.h).
// fraction = visibleTextOffset / totalVisible, clamped to [0,1].
double fractionFromOffset(uint32_t visibleTextOffset, uint32_t totalVisible);

// Inverse: the offset whose position contains the fraction, in [0, totalVisible - 1] (0 when empty).
uint32_t offsetFromFraction(double fraction, uint32_t totalVisible);

}  // namespace readerhub
