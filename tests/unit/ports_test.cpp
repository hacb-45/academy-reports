#include <chrono>

#include <catch2/catch_test_macros.hpp>

#include "ports/clock.h"
#include "ports/logger.h"
#include "ports/repository.h"
#include "support/fakes.h"

using academy::ClassId;
using academy::LogLevel;
using academy::testing::CapturingLogger;
using academy::testing::FixedClock;
using academy::testing::InMemoryRepository;

namespace {

// A fixed instant to pin the clock to: 2026-11-26 09:00:00 UTC.
std::chrono::system_clock::time_point sampleInstant() {
  const std::chrono::year_month_day ymd{std::chrono::year{2026}, std::chrono::November,
                                        std::chrono::day{26}};
  return std::chrono::sys_days{ymd} + std::chrono::hours{9};
}

}  // namespace

TEST_CASE("FixedClock returns its fixed instant, every call", "[ports]") {
  const auto instant = sampleInstant();
  FixedClock clock{instant};

  // Use it THROUGH the interface -- this is the runtime polymorphism the port
  // exists for: the service will only ever see an IClock&.
  academy::IClock& port = clock;

  REQUIRE(port.now() == instant);
  REQUIRE(port.now() == port.now());  // deterministic: same answer twice
}

TEST_CASE("CapturingLogger records level and message", "[ports]") {
  CapturingLogger logger;
  academy::ILogger& port = logger;

  port.warn("off-calendar date");  // the non-virtual convenience -> log(Warn, ...)

  REQUIRE(logger.records.size() == 1);
  REQUIRE(logger.records.front().level == LogLevel::Warn);
  REQUIRE(logger.records.front().message == "off-calendar date");
}

TEST_CASE("InMemoryRepository round-trips a student", "[ports]") {
  InMemoryRepository repo;
  academy::IRepository& port = repo;
  const ClassId maths8 = 1;

  const auto id = port.addStudent("Ana Ribeiro", 8, maths8);
  REQUIRE(port.findStudent("Ana Ribeiro", 8, maths8) == id);
  REQUIRE_FALSE(port.findStudent("Nobody Here", 8, maths8).has_value());
}

TEST_CASE("duplicate name+year in the same class is detectable (FR-11)", "[ports]") {
  InMemoryRepository repo;
  const ClassId maths8 = 1;

  repo.addStudent("Miguel Costa", 8, maths8);
  REQUIRE(repo.findStudent("Miguel Costa", 8, maths8).has_value());
}

TEST_CASE("same name in a different class coexists (FR-12)", "[ports]") {
  InMemoryRepository repo;
  const ClassId maths8 = 1;
  const ClassId maths9 = 2;

  const auto a = repo.addStudent("Ana Ribeiro", 8, maths8);
  const auto b = repo.addStudent("Ana Ribeiro", 9, maths9);

  REQUIRE(a != b);                                            // distinct ids
  REQUIRE_FALSE(repo.findStudent("Ana Ribeiro", 8, maths9).has_value());  // not in maths9
}

TEST_CASE("rosterForClass returns the enrolled students (feeds matchName)", "[ports]") {
  InMemoryRepository repo;
  const ClassId maths8 = 1;

  repo.addStudent("Ana Ribeiro", 8, maths8);
  repo.addStudent("Miguel Costa", 8, maths8);

  const auto roster = repo.rosterForClass(maths8);
  REQUIRE(roster.size() == 2);
}
