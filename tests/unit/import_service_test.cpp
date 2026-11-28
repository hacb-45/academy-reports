#include <chrono>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "domain/period.h"
#include "ports/repository.h"
#include "services/import_service.h"
#include "support/fakes.h"
#include "validation/import_outcome.h"

using academy::ClassId;
using academy::ImportService;
using academy::Period;
using academy::testing::CapturingLogger;
using academy::testing::InMemoryRepository;

namespace {

constexpr ClassId kMaths8 = 1;

Period nov2026() { return Period{std::chrono::year{2026}, std::chrono::November}; }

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
  ImportService svc{repo, log};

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
  ImportService svc{repo, log};

  const auto outcomes = svc.validate(kMaths8, nov2026(),
                                     "student_name,year_of_study,attended_days,notes\r\n"
                                     "Ana Ribeiro,8,2026-11-03,ok\r\n");  // submission drops it

  REQUIRE(academy::tally(outcomes).warned == 1);
}

TEST_CASE("an unknown name is Rejected", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  ImportService svc{repo, log};

  const auto outcomes = svc.validate(kMaths8, nov2026(),
                                     "student_name,year_of_study,attended_days,notes\r\n"
                                     "Zxcv Qwer,8,2026-11-03,ok\r\n");

  REQUIRE(academy::tally(outcomes).rejected == 1);
}

TEST_CASE("an impossible date is Rejected even when the name matches", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  ImportService svc{repo, log};

  const auto outcomes = svc.validate(kMaths8, nov2026(),
                                     "student_name,year_of_study,attended_days,notes\r\n"
                                     "Ana Ribeiro,8,2026-11-31,ok\r\n");  // Nov has 30 days

  REQUIRE(academy::tally(outcomes).rejected == 1);
}

TEST_CASE("a date outside the period's month is Rejected (FR-43)", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  ImportService svc{repo, log};

  const auto outcomes = svc.validate(kMaths8, nov2026(),
                                     "student_name,year_of_study,attended_days,notes\r\n"
                                     "Ana Ribeiro,8,2026-12-01,ok\r\n");  // December, not November

  REQUIRE(academy::tally(outcomes).rejected == 1);
}

TEST_CASE("a duplicate day within one student's list is Rejected (FR-43)", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  ImportService svc{repo, log};

  const auto outcomes = svc.validate(kMaths8, nov2026(),
                                     "student_name,year_of_study,attended_days,notes\r\n"
                                     "Ana Ribeiro,8,2026-11-03;2026-11-03,ok\r\n");

  REQUIRE(academy::tally(outcomes).rejected == 1);
}

TEST_CASE("over-length notes are a Warning, never truncated (FR-45)", "[import]") {
  InMemoryRepository repo;
  seed(repo, {"Ana Ribeiro"});
  CapturingLogger log;
  ImportService svc{repo, log};

  const std::string longNotes(1001, 'x');  // over the 1000-char cap
  const std::string csv = "student_name,year_of_study,attended_days,notes\r\n"
                          "Ana Ribeiro,8,2026-11-03," +
                          longNotes + "\r\n";

  const auto outcomes = svc.validate(kMaths8, nov2026(), csv);
  REQUIRE(academy::tally(outcomes).warned == 1);
}
