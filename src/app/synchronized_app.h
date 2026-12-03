#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <mutex>
#include <set>
#include <string_view>
#include <vector>

#include "adapters/sqlite/connection.h"
#include "adapters/sqlite/sqlite_repository.h"
#include "domain/period.h"
#include "ports/clock.h"
#include "ports/logger.h"
#include "services/compile_service.h"
#include "validation/import_outcome.h"

namespace academy {

// Thread-safe facade over the services, for the HTTP server (M7). The embedded
// server handles each request on its own thread, but a single sqlite3 connection
// is NOT safe for concurrent use -- so EVERY operation here is serialized by one
// mutex. The single-admin workload makes a single global lock perfectly fine
// (ARCHITECTURE §7.1: "SQLite access guarded by a mutex ... documented and tested").
//
// Non-copyable AND non-movable: `repo_` holds a reference to the member `conn_`,
// so moving the object would dangle that reference. A std::mutex is non-movable
// anyway -- the deletes make the intent explicit.
class SynchronizedApp {
 public:
  explicit SynchronizedApp(const std::filesystem::path& dbFile);
  ~SynchronizedApp() = default;

  SynchronizedApp(const SynchronizedApp&) = delete;
  SynchronizedApp& operator=(const SynchronizedApp&) = delete;
  SynchronizedApp(SynchronizedApp&&) = delete;
  SynchronizedApp& operator=(SynchronizedApp&&) = delete;

  // Register students from a roster CSV; each is filed under their own year.
  [[nodiscard]] std::vector<ImportOutcome> importRoster(std::string_view csv);

  // Replace the academy's holiday (closed-day) list for a period (atomic).
  // Class days are derived as the month's weekdays minus these.
  void setHolidays(Period period, const std::set<std::chrono::year_month_day>& days);

  // Import a teacher submission CSV, matched against the given year's roster.
  [[nodiscard]] std::vector<ImportOutcome> importSubmission(int year, Period period,
                                                            std::string_view csv);

  [[nodiscard]] CompileResult compile(Period period);

  // The structured report for a period (grids, tallies, coverage) -- what a
  // native GUI renders, instead of re-parsing the HTML from compile().
  [[nodiscard]] ReportModel reportView(Period period);

  [[nodiscard]] std::size_t rosterSize(int year);  // diagnostics / tests

 private:
  std::mutex mutex_;        // guards everything below -- one lock serializes all access
  db::Connection conn_;     // declared before repo_: repo_ binds a reference to it
  SystemClock clock_;
  ConsoleLogger logger_;
  SqliteRepository repo_;
};

}  // namespace academy
