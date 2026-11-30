#include <chrono>
#include <optional>
#include <set>

#include <catch2/catch_test_macros.hpp>

#include "domain/period.h"
#include "domain/teaching_calendar.h"
#include "render/month_grid.h"

using academy::DayStatus;
using academy::MonthGrid;
using academy::Period;
using academy::TeachingCalendar;
using academy::buildMonthGrid;

namespace {

using std::chrono::day;
using std::chrono::month;
using std::chrono::year;
using std::chrono::year_month_day;

year_month_day ymd(int y, unsigned m, unsigned d) {
  return year_month_day{year{y}, month{m}, day{d}};
}

// Find an in-month cell for a given date and return its status.
std::optional<DayStatus> statusOf(const MonthGrid& grid, year_month_day date) {
  for (const auto& week : grid.weeks) {
    for (const auto& cell : week) {
      if (cell.inMonth && cell.date == date) {
        return cell.status;
      }
    }
  }
  return std::nullopt;
}

// Count the in-month cells across the whole grid.
int inMonthCount(const MonthGrid& grid) {
  int n = 0;
  for (const auto& week : grid.weeks) {
    for (const auto& cell : week) {
      if (cell.inMonth) {
        ++n;
      }
    }
  }
  return n;
}

}  // namespace

TEST_CASE("every week has exactly 7 cells and the month's days are all present", "[calendar]") {
  const Period nov{year{2026}, std::chrono::November};  // 30 days
  TeachingCalendar cal{nov};

  const MonthGrid grid = buildMonthGrid(nov, {}, cal);

  REQUIRE_FALSE(grid.weeks.empty());
  for (const auto& week : grid.weeks) {
    REQUIRE(week.size() == 7);
  }
  REQUIRE(inMonthCount(grid) == 30);
}

TEST_CASE("leap February has 29 in-month days", "[calendar]") {
  const Period feb{year{2028}, std::chrono::February};  // leap -> 29 days
  TeachingCalendar cal{feb};

  const MonthGrid grid = buildMonthGrid(feb, {}, cal);
  REQUIRE(inMonthCount(grid) == 29);
}

TEST_CASE("day 1 sits in the correct Monday-first column", "[calendar]") {
  const Period nov{year{2026}, std::chrono::November};
  TeachingCalendar cal{nov};
  const MonthGrid grid = buildMonthGrid(nov, {}, cal);

  // Expected column of day 1 = its weekday, Monday-first (Mon=0 .. Sun=6).
  const std::chrono::weekday wd{std::chrono::sys_days{ymd(2026, 11, 1)}};
  const unsigned expectedCol = wd.iso_encoding() - 1;

  REQUIRE_FALSE(grid.weeks.empty());  // guard before front() (placeholder is empty)
  const auto& firstWeek = grid.weeks.front();
  REQUIRE(firstWeek.size() == 7);
  for (unsigned c = 0; c < expectedCol; ++c) {
    REQUIRE_FALSE(firstWeek[c].inMonth);  // leading padding
  }
  REQUIRE(firstWeek[expectedCol].inMonth);
  REQUIRE(firstWeek[expectedCol].date == ymd(2026, 11, 1));
}

TEST_CASE("each day gets the right status (attendance semantics)", "[calendar]") {
  const Period nov{year{2026}, std::chrono::November};
  TeachingCalendar cal{nov};
  REQUIRE(cal.addDay(ymd(2026, 11, 3)) == academy::AddDayResult::Added);
  REQUIRE(cal.addDay(ymd(2026, 11, 5)) == academy::AddDayResult::Added);

  const std::set<year_month_day> attended{ymd(2026, 11, 3), ymd(2026, 11, 10)};
  const MonthGrid grid = buildMonthGrid(nov, attended, cal);

  REQUIRE(statusOf(grid, ymd(2026, 11, 3)) == DayStatus::Attended);     // teaching + attended
  REQUIRE(statusOf(grid, ymd(2026, 11, 5)) == DayStatus::Absent);       // teaching, missed
  REQUIRE(statusOf(grid, ymd(2026, 11, 10)) == DayStatus::OffCalendar); // attended, not scheduled
  REQUIRE(statusOf(grid, ymd(2026, 11, 4)) == DayStatus::NoClass);      // neither
}

TEST_CASE("attended/expected tally ignores off-calendar days (FR-52)", "[calendar]") {
  const Period nov{year{2026}, std::chrono::November};
  TeachingCalendar cal{nov};
  cal.addDay(ymd(2026, 11, 3));
  cal.addDay(ymd(2026, 11, 5));
  cal.addDay(ymd(2026, 11, 12));

  const std::set<year_month_day> attended{
      ymd(2026, 11, 3), ymd(2026, 11, 12), ymd(2026, 11, 10)};  // 11-10 is off-calendar

  const MonthGrid grid = buildMonthGrid(nov, attended, cal);
  REQUIRE(grid.teachingCount == 3);
  REQUIRE(grid.attendedCount == 2);  // 11-03 and 11-12; the off-calendar 11-10 does NOT count
}
