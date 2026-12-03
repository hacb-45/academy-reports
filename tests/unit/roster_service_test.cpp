#include <stdexcept>
#include <string_view>
#include <variant>

#include <catch2/catch_test_macros.hpp>

#include "ports/repository.h"
#include "services/roster_service.h"
#include "support/fakes.h"
#include "validation/import_outcome.h"

using academy::ClassId;
using academy::RosterService;
using academy::testing::CapturingLogger;
using academy::testing::InMemoryRepository;

namespace {
// Students are filed under their year of study (class_id == year), so the roster
// of "year 8" is rosterForClass(8).
constexpr ClassId kYear8 = 8;
}  // namespace

TEST_CASE("importRoster adds valid rows and reports them Accepted", "[roster]") {
  InMemoryRepository repo;
  CapturingLogger log;
  RosterService svc{repo, log};

  const auto outcomes = svc.importRoster(
      "name,year_of_study\r\n"
      "Ana Ribeiro,8\r\n"
      "Miguel Costa,8\r\n");

  REQUIRE(outcomes.size() == 2);
  REQUIRE(academy::tally(outcomes).accepted == 2);
  REQUIRE(repo.rosterForClass(kYear8).size() == 2);
}

TEST_CASE("a duplicate (name, year) already registered is rejected (FR-11)", "[roster]") {
  InMemoryRepository repo;
  CapturingLogger log;
  RosterService svc{repo, log};

  (void)svc.importRoster("name,year\r\nAna Ribeiro,8\r\n");  // seed one student
  const auto outcomes = svc.importRoster("name,year\r\nAna Ribeiro,8\r\n");

  REQUIRE(academy::tally(outcomes).rejected == 1);
  REQUIRE(repo.rosterForClass(kYear8).size() == 1);  // not added a second time
}

TEST_CASE("a duplicate row within the SAME file is rejected", "[roster]") {
  InMemoryRepository repo;
  CapturingLogger log;
  RosterService svc{repo, log};

  const auto outcomes = svc.importRoster(
      "name,year\r\n"
      "Ana Ribeiro,8\r\n"
      "Ana Ribeiro,8\r\n");

  const auto counts = academy::tally(outcomes);
  REQUIRE(counts.accepted == 1);
  REQUIRE(counts.rejected == 1);
  REQUIRE(repo.rosterForClass(kYear8).size() == 1);
}

TEST_CASE("students in different years coexist (same name, different year)", "[roster]") {
  InMemoryRepository repo;
  CapturingLogger log;
  RosterService svc{repo, log};

  const auto outcomes = svc.importRoster(
      "name,year\r\n"
      "Ana Ribeiro,8\r\n"
      "Ana Ribeiro,9\r\n");  // same name, year 9 -> a different year group

  REQUIRE(academy::tally(outcomes).accepted == 2);
  REQUIRE(repo.rosterForClass(8).size() == 1);
  REQUIRE(repo.rosterForClass(9).size() == 1);
}

TEST_CASE("a malformed year is rejected with its 1-based file row number", "[roster]") {
  InMemoryRepository repo;
  CapturingLogger log;
  RosterService svc{repo, log};

  const auto outcomes = svc.importRoster(
      "name,year\r\n"
      "Ana Ribeiro,eight\r\n");

  REQUIRE(outcomes.size() == 1);
  const auto* rejected = std::get_if<academy::Rejected>(&outcomes.front());
  REQUIRE(rejected != nullptr);
  REQUIRE(rejected->row == 2);  // header is line 1, first data row is line 2
  REQUIRE(repo.rosterForClass(kYear8).empty());
}

TEST_CASE("a storage error rolls the whole batch back (all-or-nothing, FR-47)", "[roster]") {
  // A repository whose addStudent fails on a sentinel name, to induce a mid-batch
  // error. It inherits runInTransaction (the snapshot) from InMemoryRepository.
  struct FailingRepo final : InMemoryRepository {
    academy::StudentId addStudent(std::string_view name, int year, ClassId cls) override {
      if (name == "BOOM") {
        throw std::runtime_error("induced storage failure");
      }
      return InMemoryRepository::addStudent(name, year, cls);
    }
  };

  FailingRepo repo;
  CapturingLogger log;
  RosterService svc{repo, log};

  REQUIRE_THROWS(svc.importRoster(
      "name,year\r\n"
      "Ana Ribeiro,8\r\n"  // inserted...
      "BOOM,9\r\n"          // ...then this throws
      "Miguel Costa,8\r\n"));

  // Ana's insert must have been undone -- the batch is all-or-nothing.
  REQUIRE(repo.rosterForClass(kYear8).empty());
}
