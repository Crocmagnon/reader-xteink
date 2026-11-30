#include "Position.h"

#include <cmath>

namespace readerhub {

double fractionFromOffset(const uint32_t visibleTextOffset, const uint32_t totalVisible) {
  if (totalVisible == 0) return 0.0;
  const double f = static_cast<double>(visibleTextOffset) / totalVisible;
  return f < 0.0 ? 0.0 : (f > 1.0 ? 1.0 : f);
}

uint32_t offsetFromFraction(double fraction, const uint32_t totalVisible) {
  if (totalVisible == 0 || !(fraction > 0.0)) return 0;  // also NaN
  if (fraction > 1.0) fraction = 1.0;
  // The epsilon absorbs the rounding of offset/total * total, so an offset round-trips to itself.
  const double offset = std::floor(fraction * totalVisible + 1e-6);
  return offset >= totalVisible ? totalVisible - 1 : static_cast<uint32_t>(offset);
}

}  // namespace readerhub
