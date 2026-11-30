#include <chrono>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "domain/period.h"
#include "ports/repository.h"
#include "services/compile_service.h"
#include "support/fakes.h"

using academy::ClassId;
using academy::CompileService;
using academy::Period;
using academy::testing::InMemoryRepository;

namespace {

using std::chrono::day;
using std::chrono::month;
using std::chrono::year;
using std::chrono::year_month_day;

constexpr ClassId kMaths8 = 1;

year_month_day ymd(int y, unsigned m, unsigned d) {
  return year_month_day{year{y}, month{m}, day{d}};
}

Period nov2026() { return Period{year{2026}, std::chrono::November}; }

}  // namespace

TEST_CASE("compile refuses a class with entries but no calendar (FR-56)", "[compile]") {
  InMemoryRepository repo;
  const auto s = repo.addStudent("Ana Ribeiro", 8, kMaths8);
  const auto e = repo.insertEntry(s, kMaths8, "2026-11", "ok", "2026-11-28T09:00:00Z");
  repo.addAttendanceDay(e, ymd(2026, 11, 3));
  // deliberately NO setTeachingDays

  CompileService svc{repo};
  const auto result = svc.compile(nov2026());

  REQUIRE_FALSE(result.ok());
  REQUIRE_FALSE(result.errors.empty());
  REQUIRE(result.html.empty());
}

TEST_CASE("compile renders a student section with grid and ESCAPED notes", "[compile]") {
  InMemoryRepository repo;
  repo.setTeachingDays(kMaths8, "2026-11", {ymd(2026, 11, 3), ymd(2026, 11, 5)});
  const auto s = repo.addStudent("Ana Ribeiro", 8, kMaths8);
  const auto e = repo.insertEntry(s, kMaths8, "2026-11", "Great <script>", "2026-11-28T09:00:00Z");
  repo.addAttendanceDay(e, ymd(2026, 11, 3));

  CompileService svc{repo};
  const auto result = svc.compile(nov2026());

  REQUIRE(result.ok());
  REQUIRE(result.html.find("Ana Ribeiro") != std::string::npos);
  REQUIRE(result.html.find("<table") != std::string::npos);        // the month grid
  REQUIRE(result.html.find("sessions") != std::string::npos);      // the tally line
  REQUIRE(result.html.find("&lt;script&gt;") != std::string::npos);  // notes escaped (FR-53)
  REQUIRE(result.html.find("Great <script>") == std::string::npos);  // raw tag absent
}

TEST_CASE("sections are ordered by class, year, then student name", "[compile]") {
  InMemoryRepository repo;
  repo.setTeachingDays(kMaths8, "2026-11", {ymd(2026, 11, 3)});
  const auto z = repo.addStudent("Zoe Santos", 8, kMaths8);
  const auto a = repo.addStudent("Ana Ribeiro", 8, kMaths8);
  repo.insertEntry(z, kMaths8, "2026-11", "", "2026-11-28T09:00:00Z");
  repo.insertEntry(a, kMaths8, "2026-11", "", "2026-11-28T09:00:00Z");

  CompileService svc{repo};
  const auto result = svc.compile(nov2026());

  REQUIRE(result.ok());
  REQUIRE(result.html.find("Ana Ribeiro") < result.html.find("Zoe Santos"));
}
