#include <chrono>

#include <catch2/catch_test_macros.hpp>

#include "domain/teaching_calendar.h"

using namespace std::chrono;
using academy::Period;
using academy::TeachingCalendar;
using academy::AddDayResult;

TEST_CASE("a valid in-month day is added", "[domain][calendar]") {
    TeachingCalendar cal{Period{year{2026}, November}};
    REQUIRE(cal.addDay(year{2026}/November/3) == AddDayResult::Added);
    REQUIRE(cal.count() == 1);
    REQUIRE(cal.contains(year{2026}/November/3));
}

TEST_CASE("an impossible calendar date is rejected (FR-21)", "[domain][calendar]") {
    TeachingCalendar cal{Period{year{2026}, November}};
    REQUIRE(cal.addDay(year{2026}/November/31) == AddDayResult::InvalidDate);  // Nov has 30 days
    REQUIRE(cal.count() == 0);
}

TEST_CASE("a day outside the period's month is rejected (FR-21)", "[domain][calendar]") {
    TeachingCalendar cal{Period{year{2026}, November}};
    REQUIRE(cal.addDay(year{2026}/December/1) == AddDayResult::OutsideMonth);
    REQUIRE(cal.count() == 0);
}

TEST_CASE("a duplicate day is rejected (FR-21)", "[domain][calendar]") {
    TeachingCalendar cal{Period{year{2026}, November}};
    REQUIRE(cal.addDay(year{2026}/November/5) == AddDayResult::Added);
    REQUIRE(cal.addDay(year{2026}/November/5) == AddDayResult::Duplicate);  // second time
    REQUIRE(cal.count() == 1);
}

TEST_CASE("leap-day Feb 29 is accepted in a leap year (FR-22)", "[domain][calendar]") {
    TeachingCalendar cal{Period{year{2028}, February}};
    REQUIRE(cal.addDay(year{2028}/February/29) == AddDayResult::Added);
}

TEST_CASE("days() comes back sorted chronologically", "[domain][calendar]") {
    TeachingCalendar cal{Period{year{2026}, November}};
    cal.addDay(year{2026}/November/10);
    cal.addDay(year{2026}/November/3);
    cal.addDay(year{2026}/November/7);
    auto it = cal.days().begin();          // std::set iterates in sorted order
    REQUIRE(*it == year{2026}/November/3);  // earliest first
}

// --- academyClassDays: class days by the weekday rule ----------------------

using academy::academyClassDays;

TEST_CASE("academyClassDays is every weekday of the month with no holidays",
          "[domain][calendar]") {
    // November 2026: Nov 1 is a Sunday, so the weekdays (Mon-Fri) number 21.
    const auto days = academyClassDays(Period{year{2026}, November}, {});
    REQUIRE(days.size() == 21);
    REQUIRE(days.contains(year{2026}/November/2));   // Monday
    REQUIRE(days.contains(year{2026}/November/6));    // Friday
    REQUIRE_FALSE(days.contains(year{2026}/November/1));   // Sunday
    REQUIRE_FALSE(days.contains(year{2026}/November/7));   // Saturday
    REQUIRE_FALSE(days.contains(year{2026}/November/8));   // Sunday
}

TEST_CASE("academyClassDays excludes holidays that fall on a weekday",
          "[domain][calendar]") {
    // Nov 11 2026 is a Wednesday (a weekday); as a holiday it drops out.
    const auto days =
        academyClassDays(Period{year{2026}, November}, {year{2026}/November/11});
    REQUIRE(days.size() == 20);
    REQUIRE_FALSE(days.contains(year{2026}/November/11));
}

TEST_CASE("a holiday on a weekend changes nothing (it was never a class day)",
          "[domain][calendar]") {
    // Nov 7 2026 is a Saturday: already excluded, so listing it is a no-op.
    const auto base = academyClassDays(Period{year{2026}, November}, {});
    const auto withWeekendHoliday =
        academyClassDays(Period{year{2026}, November}, {year{2026}/November/7});
    REQUIRE(withWeekendHoliday == base);
}

TEST_CASE("academyClassDays counts a leap February's weekdays", "[domain][calendar]") {
    // Feb 2028 is a leap month (29 days); Feb 1 2028 is a Tuesday.
    const auto days = academyClassDays(Period{year{2028}, February}, {});
    REQUIRE(days.contains(year{2028}/February/29));  // the leap day is a Tuesday
    REQUIRE(days.size() == 21);
}
