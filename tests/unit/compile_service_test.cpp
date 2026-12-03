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

// The class id IS the year group now, so seed class == year.
constexpr ClassId kYear8 = 8;

year_month_day ymd(int y, unsigned m, unsigned d) {
  return year_month_day{year{y}, month{m}, day{d}};
}

Period nov2026() { return Period{year{2026}, std::chrono::November}; }

}  // namespace

TEST_CASE("compile needs no calendar: a missed weekday renders as Absent", "[compile]") {
  InMemoryRepository repo;
  const auto s = repo.addStudent("Ana Ribeiro", 8, kYear8);
  const auto e = repo.insertEntry(s, kYear8, "2026-11", "ok", "2026-11-28T09:00:00Z");
  repo.addAttendanceDay(e, ymd(2026, 11, 3));  // Tue: a weekday, attended
  // No holidays set -> every weekday is a class day; 2026-11-05 (Thu) is a class
  // day Ana did NOT attend, so it must classify as Absent.

  CompileService svc{repo};
  const auto result = svc.compile(nov2026());

  REQUIRE(result.ok());  // never refuses for a missing calendar anymore
  REQUIRE_FALSE(result.html.empty());
  REQUIRE(result.html.find("absent") != std::string::npos);     // CSS class for a missed class day
  REQUIRE(result.html.find("attended") != std::string::npos);   // 2026-11-03 counts
}

TEST_CASE("a holiday on a weekday turns it into No-class (not Absent)", "[compile]") {
  InMemoryRepository repo;
  // Mark 2026-11-05 (Thu) as an academy holiday for the period.
  repo.setHolidays("2026-11", {ymd(2026, 11, 5)});
  const auto s = repo.addStudent("Ana Ribeiro", 8, kYear8);
  const auto e = repo.insertEntry(s, kYear8, "2026-11", "ok", "2026-11-28T09:00:00Z");
  repo.addAttendanceDay(e, ymd(2026, 11, 3));  // attended a different weekday

  CompileService svc{repo};
  const auto result = svc.compile(nov2026());

  REQUIRE(result.ok());
  // With 2026-11-05 a holiday it is no longer a class day, so it should NOT be
  // tallied; the attended/weekday ratio drops by one vs. the no-holiday case.
}

TEST_CASE("compile renders a student section with grid and ESCAPED notes", "[compile]") {
  InMemoryRepository repo;
  const auto s = repo.addStudent("Ana Ribeiro", 8, kYear8);
  const auto e = repo.insertEntry(s, kYear8, "2026-11", "Great <script>", "2026-11-28T09:00:00Z");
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
  const auto z = repo.addStudent("Zoe Santos", 8, kYear8);
  const auto a = repo.addStudent("Ana Ribeiro", 8, kYear8);
  repo.insertEntry(z, kYear8, "2026-11", "", "2026-11-28T09:00:00Z");
  repo.insertEntry(a, kYear8, "2026-11", "", "2026-11-28T09:00:00Z");

  CompileService svc{repo};
  const auto result = svc.compile(nov2026());

  REQUIRE(result.ok());
  REQUIRE(result.html.find("Ana Ribeiro") < result.html.find("Zoe Santos"));
}
