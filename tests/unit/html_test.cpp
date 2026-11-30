#include <chrono>
#include <set>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "domain/period.h"
#include "domain/teaching_calendar.h"
#include "render/html.h"
#include "render/month_grid.h"

using academy::buildMonthGrid;
using academy::escapeHtml;
using academy::MonthGrid;
using academy::Period;
using academy::renderMonthGrid;
using academy::renderNotes;
using academy::TeachingCalendar;

namespace {

using std::chrono::day;
using std::chrono::month;
using std::chrono::year;
using std::chrono::year_month_day;

year_month_day ymd(int y, unsigned m, unsigned d) {
  return year_month_day{year{y}, month{m}, day{d}};
}

int countOccurrences(std::string_view hay, std::string_view needle) {
  int n = 0;
  std::size_t pos = 0;
  while ((pos = hay.find(needle, pos)) != std::string_view::npos) {
    ++n;
    pos += needle.size();
  }
  return n;
}

}  // namespace

TEST_CASE("escapeHtml neutralizes HTML metacharacters", "[render]") {
  REQUIRE(escapeHtml("<script>") == "&lt;script&gt;");
  REQUIRE(escapeHtml("a & b") == "a &amp; b");
  REQUIRE(escapeHtml("say \"hi\"") == "say &quot;hi&quot;");
  REQUIRE(escapeHtml("plain text 123") == "plain text 123");
}

TEST_CASE("escapeHtml does not double-escape the ampersand", "[render]") {
  // '&' must be handled first; otherwise '<' -> '&lt;' then '&' -> '&amp;lt;'.
  REQUIRE(escapeHtml("<") == "&lt;");
  REQUIRE(escapeHtml("1 < 2 & 3 > 2") == "1 &lt; 2 &amp; 3 &gt; 2");
}

TEST_CASE("renderNotes escapes untrusted teacher input (no XSS, FR-53)", "[render]") {
  const std::string html = renderNotes("Ms. Vargas", "<script>alert('x')</script>");

  REQUIRE(html.find("<script>") == std::string::npos);       // the live tag is gone
  REQUIRE(html.find("&lt;script&gt;") != std::string::npos);  // rendered inert
  REQUIRE(html.find("Ms. Vargas") != std::string::npos);      // teacher name shown
}

TEST_CASE("renderMonthGrid emits a table with one row per week and the tally", "[render]") {
  const Period nov{year{2026}, std::chrono::November};
  TeachingCalendar cal{nov};
  REQUIRE(cal.addDay(ymd(2026, 11, 3)) == academy::AddDayResult::Added);

  const std::set<year_month_day> attended{ymd(2026, 11, 3)};
  const MonthGrid grid = buildMonthGrid(nov, attended, cal);

  const std::string html = renderMonthGrid(grid);

  REQUIRE(html.find("<table") != std::string::npos);
  REQUIRE(countOccurrences(html, "<tr") == static_cast<int>(grid.weeks.size()));
  REQUIRE(html.find("attended") != std::string::npos);  // the attended day's class
  REQUIRE(html.find("1/1 sessions") != std::string::npos);  // attended 1 of 1 teaching day
}
