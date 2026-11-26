#pragma once

#include <string_view>

namespace academy {

// Severity of a log line. `enum class` (scoped) so callers write LogLevel::Warn,
// not a bare `Warn` that pollutes the namespace or implicitly converts to int.
enum class LogLevel { Info, Warn, Error };

// PORT: where diagnostic messages go, abstracted so services don't hard-wire
// std::cerr. Tests inject a CapturingLogger and ASSERT on what was logged
// (e.g. that an off-calendar date produced exactly one Warn); production injects
// a ConsoleLogger.
class ILogger {
 public:
  ILogger() = default;
  virtual ~ILogger() = default;

  ILogger(const ILogger&) = delete;
  ILogger& operator=(const ILogger&) = delete;
  ILogger(ILogger&&) = delete;
  ILogger& operator=(ILogger&&) = delete;

  // The single primitive each adapter must implement.
  virtual void log(LogLevel level, std::string_view message) = 0;

  // Non-virtual conveniences layered on the primitive (the "non-virtual
  // interface" idea): callers get a nice API, adapters implement only log().
  // These forward -- they are ergonomics, not behaviour, so they live here.
  void info(std::string_view message) { log(LogLevel::Info, message); }
  void warn(std::string_view message) { log(LogLevel::Warn, message); }
  void error(std::string_view message) { log(LogLevel::Error, message); }
};

// Production adapter: write each line to std::cerr with a level prefix.
class ConsoleLogger final : public ILogger {
 public:
  void log(LogLevel level, std::string_view message) override;
};

}  // namespace academy
