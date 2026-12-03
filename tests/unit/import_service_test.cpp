#include <chrono>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

#include <catch2/catch_test_macros.hpp>

#include "adapters/sqlite/connection.h"
#include "adapters/sqlite/migrations.h"
#include "adapters/sqlite/sqlite_repository.h"
#include "adapters/sqlite/statement.h"
#include "domain/period.h"
#include "ports/repository.h"
#include "services/import_service.h"
#include "support/fakes.h"
#include "validation/import_outcome.h"

using academy::ClassId;
using academy::ImportService;
using academy::Period;
using academy::SqliteRepository;
using academy::db::Connection;
using academy::db::Statement;
using academy::testing::CapturingLogger;
using academy::testing::FixedClock;
using academy::testing::InMemoryRepository;

namespace {

// The class id IS the year group; the seed registers year-8 students, so the
// scope passed to validate()/import() is year 8.
constexpr ClassId kYear8 = 8;

// Grid header: Turma + student_name + a SPARSE set of day columns + notes.
// Column indices: 0 Turma, 1 student_name, 2=day1, 3=day3, 4=day5, 5=day12,
// 6=day31, 7 notes. (Sparse + Turma present proves parsing is header-driven,
// not position-driven; day 31 lets us test an impossible day in a 30-day month.)
constexpr std::string_view kHdr = "Turma,student_name,1,3,5,12,31,notes\r\n";

Period nov2026() { return Period{std::chrono::year{2026}, std::chrono::November}; }

std::chrono::system_clock::time_point fixedInstant() {
  const std::chrono::year_month_day ymd{std::chrono::year{2026}, std::chrono::November,
                                        std::chrono::day{28}};
  return std::chrono::sys_days{ymd} + std::chrono::hours{9};
}

void seed(InMemoryRepository& repo, std::initializer_list<std::string_view> names) {
  for (const auto name : names) {
    repo.addStudent(name, 8, kYear8);
  }
}

std::string rejectReason(const academy::ImportOutcome& o) {
  const auto* r = std::get_if<academy::Rejected>(&o);
  return (r != nullptr) ? r->reason : std::string{};
}

}  // namespace

TEST_CASE("a name marked present on valid days is Accepted", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  // X in the day-3 and day-5 columns.
  const std::string csv = std::string{kHdr} + "A,Ana Ribeiro,,X,X,,,ok\r\n";
  const auto outcomes = svc.validate(kYear8, nov2026(), csv);

  REQUIRE(outcomes.size() == 1);
  REQUIRE(academy::tally(outcomes).accepted == 1);
}

TEST_CASE("a single fuzzy name match is a Warning", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Maria Ribeiro"});  // roster has the middle name
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  const std::string csv = std::string{kHdr} + "A,Ana Ribeiro,,X,,,,ok\r\n";
  const auto outcomes = svc.validate(kYear8, nov2026(), csv);

  REQUIRE(academy::tally(outcomes).warned == 1);
}

TEST_CASE("an unknown name is Rejected", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  const std::string csv = std::string{kHdr} + "A,Zxcv Qwer,,X,,,,ok\r\n";
  const auto outcomes = svc.validate(kYear8, nov2026(), csv);

  REQUIRE(academy::tally(outcomes).rejected == 1);
  REQUIRE(rejectReason(outcomes.front()).find("unknown") != std::string::npos);
}

TEST_CASE("a mark on an impossible day is Rejected", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  // X in the day-31 column, but November has 30 days.
  const std::string csv = std::string{kHdr} + "A,Ana Ribeiro,,,,,X,ok\r\n";
  const auto outcomes = svc.validate(kYear8, nov2026(), csv);

  REQUIRE(academy::tally(outcomes).rejected == 1);
  REQUIRE(rejectReason(outcomes.front()).find("no such day") != std::string::npos);
}

TEST_CASE("over-length notes are a Warning, never truncated (FR-45)", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  const std::string longNotes(1001, 'x');  // over the 1000-char cap
  const std::string csv = std::string{kHdr} + "A,Ana Ribeiro,,X,,,," + longNotes + "\r\n";

  const auto outcomes = svc.validate(kYear8, nov2026(), csv);
  REQUIRE(academy::tally(outcomes).warned == 1);
}

TEST_CASE("an unrecognized header is Rejected", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  const auto outcomes = svc.validate(kYear8, nov2026(), "foo,bar\r\nA,Ana Ribeiro\r\n");

  REQUIRE(academy::tally(outcomes).rejected == 1);
  REQUIRE(rejectReason(outcomes.front()).find("header") != std::string::npos);
}

// --- import() persistence --------------------------------------------------

TEST_CASE("import persists an accepted row with clock-stamped submitted_at", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  FixedClock clock{fixedInstant()};
  CapturingLogger log;
  ImportService svc{repo, clock, log};

  const std::string csv = std::string{kHdr} + "A,Ana Ribeiro,,X,X,,,Good progress\r\n";
  const auto outcomes = svc.import(kYear8, nov2026(), csv);

  REQUIRE(academy::tally(outcomes).accepted == 1);
  REQUIRE(repo.entries.size() == 1);
  REQUIRE(repo.entries.front().period == "2026-11");
  REQUIRE(repo.entries.front().submittedAt == "2026-11-28T09:00:00Z");
  REQUIRE(repo.entries.front().notes == "Good progress");
  REQUIRE(repo.attendance.size() == 2);  // day 3 and day 5
}

TEST_CASE("import does not persist a rejected row", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  FixedClock clock{fixedInstant()};
  CapturingLogger log;
  ImportService svc{repo, clock, log};

  const std::string csv = std::string{kHdr} + "A,Ana Ribeiro,,,,,X,ok\r\n";  // day 31 impossible
  const auto outcomes = svc.import(kYear8, nov2026(), csv);

  REQUIRE(academy::tally(outcomes).rejected == 1);
  REQUIRE(repo.entries.empty());
  REQUIRE(repo.attendance.empty());
}

TEST_CASE("import keeps a warned row (fuzzy match is persisted, not dropped)", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Maria Ribeiro"});
  FixedClock clock{fixedInstant()};
  CapturingLogger log;
  ImportService svc{repo, clock, log};

  const std::string csv = std::string{kHdr} + "A,Ana Ribeiro,,X,,,,ok\r\n";
  const auto outcomes = svc.import(kYear8, nov2026(), csv);

  REQUIRE(academy::tally(outcomes).warned == 1);
  REQUIRE(repo.entries.size() == 1);  // kept
}

TEST_CASE("import is all-or-nothing when a write fails midway (FR-47)", "[import]") {
  struct FailingEntryRepo final : InMemoryRepository {
    academy::EntryId insertEntry(academy::StudentId student, academy::ClassId cls,
                                 std::string_view periodLabel, std::string_view notes,
                                 std::string_view submittedAtIso) override {
      if (notes == "BOOM") {
        throw std::runtime_error("induced write failure");
      }
      return InMemoryRepository::insertEntry(student, cls, periodLabel, notes, submittedAtIso);
    }
  };

  FailingEntryRepo repo;
  seed(repo, {"Ana Ribeiro", "Beto Silva"});
  FixedClock clock{fixedInstant()};
  CapturingLogger log;
  ImportService svc{repo, clock, log};

  const std::string csv = std::string{kHdr} + "A,Ana Ribeiro,,X,,,,ok\r\n" +
                          "A,Beto Silva,,,X,,,BOOM\r\n";
  REQUIRE_THROWS(svc.import(kYear8, nov2026(), csv));

  REQUIRE(repo.entries.empty());  // Ana's entry was rolled back
  REQUIRE(repo.attendance.empty());
}

TEST_CASE("import persists end to end through SqliteRepository", "[import]") {
  Connection c{":memory:"};
  applyMigrations(c);
  SqliteRepository repo{c};
  FixedClock clock{fixedInstant()};
  CapturingLogger log;
  ImportService svc{repo, clock, log};
  repo.addStudent("Ana Ribeiro", 8, kYear8);  // seed the roster

  const std::string csv = std::string{kHdr} + "A,Ana Ribeiro,,X,X,,,Good\r\n";
  const auto outcomes = svc.import(kYear8, nov2026(), csv);
  REQUIRE(academy::tally(outcomes).accepted == 1);

  Statement entry{c, "SELECT period, notes, submitted_at FROM teacher_entries;"};
  REQUIRE(entry.step());
  REQUIRE(entry.columnText(0) == "2026-11");
  REQUIRE(entry.columnText(1) == "Good");
  REQUIRE(entry.columnText(2) == "2026-11-28T09:00:00Z");

  Statement days{c, "SELECT COUNT(*) FROM attendance_days;"};
  REQUIRE(days.step());
  REQUIRE(days.columnInt(0) == 2);
}
