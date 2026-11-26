#include "ports/clock.h"

namespace academy {

std::chrono::system_clock::time_point SystemClock::now() const {
  return std::chrono::system_clock::now();
}

}  // namespace academy
