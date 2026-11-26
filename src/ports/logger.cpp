#include "ports/logger.h"

#include <iostream>
#include <string_view>

namespace academy {

namespace {

// Map a level to a short prefix for the console line.
[[nodiscard]] std::string_view prefix(LogLevel level) {
  switch (level) {
    case LogLevel::Info:
      return "INFO";
    case LogLevel::Warn:
      return "WARN";
    case LogLevel::Error:
      return "ERROR";
  }
  return "?";  // unreachable with a valid enum; keeps the compiler happy
}

}  // namespace

void ConsoleLogger::log(LogLevel level, std::string_view message) {
  //   Write one line to std::cerr, e.g.  "[WARN] off-calendar date\n"
  //   Use prefix(level) above. Diagnostics go to cerr, not cout, so they don't
  //   contaminate machine-readable stdout.
  std::cerr << "[" << prefix(level) << "] " << message << "\n";
}

}  // namespace academy
