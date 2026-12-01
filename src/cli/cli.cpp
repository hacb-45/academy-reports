#include "cli/cli.h"

#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "adapters/sqlite/connection.h"
#include "adapters/sqlite/migrations.h"
#include "adapters/sqlite/sqlite_repository.h"
#include "app/synchronized_app.h"
#include "domain/period.h"
#include "domain/teaching_calendar.h"
#include "gui/http/server.h"
#include "ports/clock.h"
#include "ports/logger.h"
#include "services/compile_service.h"
#include "services/import_service.h"
#include "services/roster_service.h"
#include "util/version.h"
#include "validation/import_outcome.h"

namespace academy::cli {

namespace {

namespace fs = std::filesystem;

// A bad command line is a USAGE error (exit 3) -- distinct from a runtime error
// (exit 2). Throwing a dedicated type lets runCli's two catch clauses sort them.
struct UsageError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

void printUsage(std::ostream& os) {
  os << "usage: academy <command> [options]\n"
        "  init                                       create/migrate the database\n"
        "  import-roster <file.csv> --class N         register students for a class\n"
        "  import <file.csv> --class N --period YYYY-MM [--dry-run]\n"
        "  set-calendar --class N --period YYYY-MM --days D,D,...   register teaching days\n"
        "  compile --period YYYY-MM                    build the HTML report\n"
        "  serve [--port N]                           run a localhost HTTP API (partial)\n"
        "  common options: --data-dir <path>\n";
}

// --- small argument helpers (provided) -------------------------------------

// Value of "--name <value>", or nullopt if absent.
[[maybe_unused]] std::optional<std::string_view> findOption(std::span<const std::string_view> args,
                                                            std::string_view name) {
  for (std::size_t i = 0; i + 1 < args.size(); ++i) {
    if (args[i] == name) {
      return args[i + 1];
    }
  }
  return std::nullopt;
}

[[maybe_unused]] bool hasFlag(std::span<const std::string_view> args, std::string_view name) {
  for (const auto a : args) {
    if (a == name) {
      return true;
    }
  }
  return false;
}

// Required "--name <value>"; throws UsageError if missing.
[[maybe_unused]] std::string_view requireOption(std::span<const std::string_view> args,
                                                std::string_view name) {
  const auto v = findOption(args, name);
  if (!v) {
    throw UsageError(std::string{name} + " <value> is required");
  }
  return *v;
}

// The command's positional file argument: the FIRST token, which must not look
// like an option. (Convention: file first, then --options.)
[[maybe_unused]] std::string_view requireFile(std::span<const std::string_view> args) {
  if (args.empty() || args[0].starts_with("-")) {
    throw UsageError("expected a CSV file path as the first argument");
  }
  return args[0];
}

[[maybe_unused]] ClassId requireClass(std::span<const std::string_view> args) {
  const std::string_view v = requireOption(args, "--class");
  int id = 0;
  const auto [ptr, ec] = std::from_chars(v.data(), v.data() + v.size(), id);
  if (ec != std::errc{} || ptr != v.data() + v.size()) {
    throw UsageError("--class must be an integer");
  }
  return id;
}

[[maybe_unused]] Period parsePeriod(std::string_view s) {
  const auto dash = s.find('-');
  if (dash == std::string_view::npos) {
    throw UsageError("--period must be YYYY-MM");
  }
  const auto ys = s.substr(0, dash);
  const auto ms = s.substr(dash + 1);
  int y = 0;
  int m = 0;
  const auto ry = std::from_chars(ys.data(), ys.data() + ys.size(), y);
  const auto rm = std::from_chars(ms.data(), ms.data() + ms.size(), m);
  if (ry.ec != std::errc{} || ry.ptr != ys.data() + ys.size() || rm.ec != std::errc{} ||
      rm.ptr != ms.data() + ms.size() || m < 1 || m > 12) {
    throw UsageError("--period must be YYYY-MM");
  }
  return Period{std::chrono::year{y}, std::chrono::month{static_cast<unsigned>(m)}};
}

// Parse a user-supplied 'YYYY-MM-DD'. Defensive (untrusted input): a bad FORMAT
// is a UsageError; a bad DATE value (e.g. 2026-11-31) is left for
// TeachingCalendar::addDay to reject, so we build the (possibly !ok()) date here.
[[maybe_unused]] std::chrono::year_month_day parseDay(std::string_view s) {
  if (s.size() != 10 || s[4] != '-' || s[7] != '-') {
    throw UsageError("--days entries must be YYYY-MM-DD: got '" + std::string{s} + "'");
  }
  int y = 0;
  int m = 0;
  int d = 0;
  const auto ry = std::from_chars(s.data(), s.data() + 4, y);
  const auto rm = std::from_chars(s.data() + 5, s.data() + 7, m);
  const auto rd = std::from_chars(s.data() + 8, s.data() + 10, d);
  if (ry.ec != std::errc{} || rm.ec != std::errc{} || rd.ec != std::errc{}) {
    throw UsageError("--days entries must be YYYY-MM-DD: got '" + std::string{s} + "'");
  }
  return std::chrono::year_month_day{std::chrono::year{y},
                                     std::chrono::month{static_cast<unsigned>(m)},
                                     std::chrono::day{static_cast<unsigned>(d)}};
}

[[maybe_unused]] std::string_view addDayReason(AddDayResult r) {
  switch (r) {
    case AddDayResult::Added:
      return "added";
    case AddDayResult::InvalidDate:
      return "not a real calendar date";
    case AddDayResult::OutsideMonth:
      return "outside the period's month";
    case AddDayResult::Duplicate:
      return "duplicate";
  }
  return "?";
}

[[maybe_unused]] fs::path resolveDataDir(std::span<const std::string_view> args) {
  if (const auto d = findOption(args, "--data-dir")) {
    return fs::path{*d};
  }
  const char* home = std::getenv("HOME");  // Linux dev default (SRS FR-03)
  const fs::path base = (home != nullptr) ? fs::path{home} : fs::current_path();
  return base / ".local" / "share" / "academy-reports";
}

// Read a whole file into a string. A missing/unreadable file is a RUNTIME error
// (exit 2), not a usage error -- the command was well-formed.
[[maybe_unused]] std::string readFile(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("cannot open file: " + path.string());
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

[[maybe_unused]] bool anyRejected(const std::vector<ImportOutcome>& outcomes) {
  for (const auto& o : outcomes) {
    if (isRejected(o)) {
      return true;
    }
  }
  return false;
}

[[maybe_unused]] void printSummary(const std::vector<ImportOutcome>& outcomes) {
  const OutcomeCounts c = tally(outcomes);
  std::cout << "accepted=" << c.accepted << " warned=" << c.warned << " rejected=" << c.rejected
            << "\n";
  for (const auto& o : outcomes) {
    if (isRejected(o)) {
      std::cout << "  " << describe(o) << "\n";
    }
  }
}

// --- command handlers (composition root) -- YOU IMPLEMENT THESE ------------

int cmdInit(std::span<const std::string_view> args) {
  // TODO: the simplest command -- just create + migrate the database.
  //   const fs::path dir = resolveDataDir(args);
  //   fs::create_directories(dir);
  //   db::Connection conn{dir / "academy.db"};
  //   db::applyMigrations(conn);
  //   std::cout << "initialized " << (dir / "academy.db").string() << "\n";
  //   return 0;
  const fs::path dir = resolveDataDir(args);
  fs::create_directories(dir);
  db::Connection conn{dir / "academy.db"};
  db::applyMigrations(conn);
  std::cout << "initialized " << (dir / "academy.db").string() << "\n";
  return 0;
}

int cmdImportRoster(std::span<const std::string_view> args) {
  // TODO: wire the real adapters to RosterService (this is the composition root):
  //   const std::string_view file = requireFile(args);
  //   const ClassId cls = requireClass(args);
  //   const fs::path dir = resolveDataDir(args);
  //   const std::string csv = readFile(fs::path{file});
  //
  //   db::Connection conn{dir / "academy.db"};
  //   SqliteRepository repo{conn};
  //   ConsoleLogger logger;
  //   RosterService svc{repo, logger};
  //
  //   const auto outcomes = svc.importRoster(cls, csv);
  //   printSummary(outcomes);
  //   return anyRejected(outcomes) ? 1 : 0;    // <- the 0-vs-1 exit code decision
  const std::string_view file = requireFile(args);
  const ClassId cls = requireClass(args);
  const fs::path dir = resolveDataDir(args);
  const std::string csv = readFile(fs::path{file});

  db::Connection conn{dir / "academy.db"};
  SqliteRepository repo{conn};
  ConsoleLogger logger;
  RosterService svc{repo, logger};

  const auto outcomes = svc.importRoster(cls, csv);
  printSummary(outcomes);
  return anyRejected(outcomes) ? 1 : 0;  // <- the 0-vs-1 exit code decision
}

int cmdImport(std::span<const std::string_view> args) {
  // TODO: same wiring, plus ImportService needs a clock, and --period / --dry-run:
  //   const std::string_view file = requireFile(args);
  //   const ClassId cls = requireClass(args);
  //   const Period period = parsePeriod(requireOption(args, "--period"));
  //   const bool dryRun = hasFlag(args, "--dry-run");
  //   const fs::path dir = resolveDataDir(args);
  //   const std::string csv = readFile(fs::path{file});
  //
  //   db::Connection conn{dir / "academy.db"};
  //   SqliteRepository repo{conn};
  //   SystemClock clock;
  //   ConsoleLogger logger;
  //   ImportService svc{repo, clock, logger};
  //
  //   const auto outcomes = dryRun ? svc.validate(cls, period, csv)   // --dry-run: no writes
  //                                : svc.import(cls, period, csv);
  //   printSummary(outcomes);
  //   return anyRejected(outcomes) ? 1 : 0;
  const std::string_view file = requireFile(args);
  const ClassId cls = requireClass(args);
  const Period period = parsePeriod(requireOption(args, "--period"));
  const bool dryRun = hasFlag(args, "--dry-run");
  const fs::path dir = resolveDataDir(args);
  const std::string csv = readFile(fs::path{file});

  db::Connection conn{dir / "academy.db"};
  SqliteRepository repo{conn};
  SystemClock clock;
  ConsoleLogger logger;
  ImportService svc{repo, clock, logger};

  const auto outcomes = dryRun ? svc.validate(cls, period, csv)  // --dry-run: no writes
                               : svc.import(cls, period, csv);
  printSummary(outcomes);
  return anyRejected(outcomes) ? 1 : 0;
}

int cmdSetCalendar(std::span<const std::string_view> args) {
  const ClassId cls = requireClass(args);
  const std::string_view periodArg = requireOption(args, "--period");
  const Period period = parsePeriod(periodArg);
  const std::string_view daysArg = requireOption(args, "--days");

  // Parse + validate each day through TeachingCalendar (reuses FR-21 rules:
  // invalid date / outside month / duplicate), then persist the whole set.
  TeachingCalendar calendar{period};
  std::size_t start = 0;
  while (start <= daysArg.size()) {
    const std::size_t comma = daysArg.find(',', start);
    const std::size_t end = (comma == std::string_view::npos) ? daysArg.size() : comma;
    const std::string_view token = daysArg.substr(start, end - start);
    if (!token.empty()) {
      const AddDayResult r = calendar.addDay(parseDay(token));
      if (r != AddDayResult::Added) {
        throw UsageError("bad teaching day '" + std::string{token} +
                         "': " + std::string{addDayReason(r)});
      }
    }
    if (comma == std::string_view::npos) {
      break;
    }
    start = comma + 1;
  }

  const fs::path dir = resolveDataDir(args);
  db::Connection conn{dir / "academy.db"};
  SqliteRepository repo{conn};
  // Atomic replace (FR-20): the service seam -- wrap the clear+insert in one tx.
  repo.runInTransaction([&] { repo.setTeachingDays(cls, periodArg, calendar.days()); });

  std::cout << "set " << calendar.count() << " teaching days for class " << cls << " in "
            << periodArg << "\n";
  return 0;
}

int cmdCompile(std::span<const std::string_view> args) {
  const std::string_view periodArg = requireOption(args, "--period");
  const Period period = parsePeriod(periodArg);  // throws UsageError (exit 3) on a bad format
  const fs::path dir = resolveDataDir(args);

  db::Connection conn{dir / "academy.db"};
  SqliteRepository repo{conn};
  CompileService svc{repo};
  const CompileResult result = svc.compile(period);

  if (!result.ok()) {  // FR-56 and other blocking problems
    for (const auto& e : result.errors) {
      std::cerr << "error: " << e << "\n";
    }
    return 1;  // compile failure
  }

  // Archive under <data-dir>/reports/<YYYY-MM>/report.html (FR-58).
  const fs::path outDir = dir / "reports" / std::string{periodArg};
  fs::create_directories(outDir);
  const fs::path outFile = outDir / "report.html";
  std::ofstream(outFile, std::ios::binary) << result.html;
  std::cout << "compiled " << outFile.string() << "\n";
  return 0;
}

int cmdServe(std::span<const std::string_view> args) {
  const fs::path dir = resolveDataDir(args);
  fs::create_directories(dir);  // self-sufficient on first launch (GUI-01): no prior `init` needed

  int port = 8085;  // GR-02 default
  if (const auto p = findOption(args, "--port")) {
    int parsed = 0;
    const auto [ptr, ec] = std::from_chars(p->data(), p->data() + p->size(), parsed);
    if (ec != std::errc{} || ptr != p->data() + p->size() || parsed < 0 || parsed > 65535) {
      throw UsageError("--port must be an integer 0..65535");
    }
    port = parsed;
  }

  // Composition root for the server: the app owns the DB + mutex; the server is a
  // thin adapter over it. The server's worker threads all go through app_'s lock.
  SynchronizedApp app{dir / "academy.db"};
  gui::HttpServer server{app};

  int bound = 0;
  try {
    bound = server.bind(port);
  } catch (const std::exception&) {  // GR-02: fall back to a free port if busy
    std::cerr << "port " << port << " unavailable; choosing a free port\n";
    bound = server.bind(0);
  }

  // Flush now: the banner must appear before the blocking listen(), and stdout is
  // fully-buffered when redirected to a file/pipe (a trailing '\n' wouldn't flush).
  std::cout << "serving on http://127.0.0.1:" << bound << "  (Ctrl-C to stop)" << std::endl;
  server.listen();  // blocks until the process is stopped
  return 0;
}

}  // namespace

int runCli(std::span<const std::string_view> args) {
  if (args.empty()) {
    printUsage(std::cerr);
    return 3;  // no command -> usage error
  }

  const std::string_view command = args[0];
  if (command == "--help" || command == "-h") {
    printUsage(std::cout);
    return 0;
  }
  if (command == "--version") {
    std::cout << "academy " << versionString() << "\n";
    return 0;
  }

  const auto rest = args.subspan(1);
  try {
    if (command == "init") {
      return cmdInit(rest);
    }
    if (command == "import-roster") {
      return cmdImportRoster(rest);
    }
    if (command == "import") {
      return cmdImport(rest);
    }
    if (command == "set-calendar") {
      return cmdSetCalendar(rest);
    }
    if (command == "compile") {
      return cmdCompile(rest);
    }
    if (command == "serve") {
      return cmdServe(rest);
    }
    std::cerr << "unknown command: " << command << "\n";
    printUsage(std::cerr);
    return 3;  // unknown command -> usage error
  } catch (const UsageError& e) {
    std::cerr << "usage error: " << e.what() << "\n";
    return 3;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 2;  // anything else that escaped a command -> runtime error
  }
}

}  // namespace academy::cli
