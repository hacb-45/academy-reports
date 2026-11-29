#include <chrono>
#include <stdexcept>
#include <string>
#include <string_view>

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

constexpr ClassId kMaths8 = 1;

Period nov2026() { return Period{std::chrono::year{2026}, std::chrono::November}; }

// A fixed import instant: 2026-11-28 09:00:00 UTC -> "2026-11-28T09:00:00Z".
std::chrono::system_clock::time_point fixedInstant() {
  const std::chrono::year_month_day ymd{std::chrono::year{2026}, std::chrono::November,
                                        std::chrono::day{28}};
  return std::chrono::sys_days{ymd} + std::chrono::hours{9};
}

// Seed a roster for the class under test. (We seed in place because the port
// deletes copy/move -- an IRepository is used through a reference, not returned
// by value.)
void seed(InMemoryRepository& repo, std::initializer_list<std::string_view> names) {
  for (const auto name : names) {
    repo.addStudent(name, 8, kMaths8);
  }
}

}  // namespace

TEST_CASE("exact name with valid in-period dates is Accepted", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  const auto outcomes = svc.validate(kMaths8, nov2026(),
                                     "student_name,year_of_study,attended_days,notes\r\n"
                                     "Ana Ribeiro,8,2026-11-03;2026-11-05,Good progress\r\n");

  REQUIRE(outcomes.size() == 1);
  REQUIRE(academy::tally(outcomes).accepted == 1);
}

TEST_CASE("a single fuzzy name match is a Warning", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Maria Ribeiro"});  // roster has the middle name
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  const auto outcomes = svc.validate(kMaths8, nov2026(),
                                     "student_name,year_of_study,attended_days,notes\r\n"
                                     "Ana Ribeiro,8,2026-11-03,ok\r\n");  // submission drops it

  REQUIRE(academy::tally(outcomes).warned == 1);
}

TEST_CASE("an unknown name is Rejected", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  const auto outcomes = svc.validate(kMaths8, nov2026(),
                                     "student_name,year_of_study,attended_days,notes\r\n"
                                     "Zxcv Qwer,8,2026-11-03,ok\r\n");

  REQUIRE(academy::tally(outcomes).rejected == 1);
}

TEST_CASE("an impossible date is Rejected even when the name matches", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  const auto outcomes = svc.validate(kMaths8, nov2026(),
                                     "student_name,year_of_study,attended_days,notes\r\n"
                                     "Ana Ribeiro,8,2026-11-31,ok\r\n");  // Nov has 30 days

  REQUIRE(academy::tally(outcomes).rejected == 1);
}

TEST_CASE("a date outside the period's month is Rejected (FR-43)", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  const auto outcomes = svc.validate(kMaths8, nov2026(),
                                     "student_name,year_of_study,attended_days,notes\r\n"
                                     "Ana Ribeiro,8,2026-12-01,ok\r\n");  // December, not November

  REQUIRE(academy::tally(outcomes).rejected == 1);
}

TEST_CASE("a duplicate day within one student's list is Rejected (FR-43)", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  const auto outcomes = svc.validate(kMaths8, nov2026(),
                                     "student_name,year_of_study,attended_days,notes\r\n"
                                     "Ana Ribeiro,8,2026-11-03;2026-11-03,ok\r\n");

  REQUIRE(academy::tally(outcomes).rejected == 1);
}

TEST_CASE("over-length notes are a Warning, never truncated (FR-45)", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  FixedClock clock{fixedInstant()};
  ImportService svc{repo, clock, log};

  const std::string longNotes(1001, 'x');  // over the 1000-char cap
  const std::string csv = "student_name,year_of_study,attended_days,notes\r\n"
                          "Ana Ribeiro,8,2026-11-03," +
                          longNotes + "\r\n";

  const auto outcomes = svc.validate(kMaths8, nov2026(), csv);
  REQUIRE(academy::tally(outcomes).warned == 1);
}

// --- import() persistence (M5d-2b) -----------------------------------------

TEST_CASE("import persists an accepted row with clock-stamped submitted_at", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  FixedClock clock{fixedInstant()};
  CapturingLogger log;
  ImportService svc{repo, clock, log};

  const auto outcomes = svc.import(kMaths8, nov2026(),
                                   "student_name,year_of_study,attended_days,notes\r\n"
                                   "Ana Ribeiro,8,2026-11-03;2026-11-05,Good progress\r\n");

  REQUIRE(academy::tally(outcomes).accepted == 1);
  REQUIRE(repo.entries.size() == 1);
  REQUIRE(repo.entries.front().period == "2026-11");
  REQUIRE(repo.entries.front().submittedAt == "2026-11-28T09:00:00Z");  // from the FixedClock
  REQUIRE(repo.entries.front().notes == "Good progress");
  REQUIRE(repo.attendance.size() == 2);  // two attended days
}

TEST_CASE("import does not persist a rejected row", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  FixedClock clock{fixedInstant()};
  CapturingLogger log;
  ImportService svc{repo, clock, log};

  const auto outcomes = svc.import(kMaths8, nov2026(),
                                   "student_name,year_of_study,attended_days,notes\r\n"
                                   "Ana Ribeiro,8,2026-11-31,ok\r\n");  // impossible date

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

  const auto outcomes = svc.import(kMaths8, nov2026(),
                                   "student_name,year_of_study,attended_days,notes\r\n"
                                   "Ana Ribeiro,8,2026-11-03,ok\r\n");

  REQUIRE(academy::tally(outcomes).warned == 1);
  REQUIRE(repo.entries.size() == 1);  // kept
}

TEST_CASE("import is all-or-nothing when a write fails midway (FR-47)", "[import]") {
  // insertEntry throws on a sentinel note; runInTransaction (inherited) rolls back.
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

  REQUIRE_THROWS(svc.import(kMaths8, nov2026(),
                            "student_name,year_of_study,attended_days,notes\r\n"
                            "Ana Ribeiro,8,2026-11-03,ok\r\n"    // persists...
                            "Beto Silva,8,2026-11-05,BOOM\r\n"));  // ...then this throws

  REQUIRE(repo.entries.empty());      // Ana's entry was rolled back
  REQUIRE(repo.attendance.empty());
}

TEST_CASE("import persists end to end through SqliteRepository", "[import]") {
  Connection c{":memory:"};
  applyMigrations(c);
  SqliteRepository repo{c};
  FixedClock clock{fixedInstant()};
  CapturingLogger log;
  ImportService svc{repo, clock, log};
  repo.addStudent("Ana Ribeiro", 8, kMaths8);  // seed the roster

  const auto outcomes = svc.import(kMaths8, nov2026(),
                                   "student_name,year_of_study,attended_days,notes\r\n"
                                   "Ana Ribeiro,8,2026-11-03;2026-11-05,Good\r\n");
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
