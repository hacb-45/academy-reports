#include "services/compile_service.h"

#include <algorithm>
#include <format>
#include <set>
#include <string>
#include <tuple>

#include "domain/teaching_calendar.h"
#include "ports/repository.h"
#include "render/html.h"
#include "render/month_grid.h"

namespace academy {

CompileResult CompileService::compile(Period period) {
  const std::string periodLabel = std::format("{:04}-{:02}", static_cast<int>(period.year()),
                                              static_cast<unsigned>(period.month()));

  auto entries = repo_.entriesForPeriod(periodLabel);
  CompileResult result;

  // Distinct year groups that have entries (for the coverage summary). The class
  // id IS the year group, so a "class" here is a year.
  std::set<ClassId> years;
  for (const auto& e : entries) {
    years.insert(e.cls);
  }

  // (1) Class days by the academy rule: weekdays of the month minus holidays.
  // Academy-wide (one calendar for all classes), so there's always a calendar --
  // compile never refuses for a missing one.
  const auto holidays = repo_.holidaysFor(periodLabel);
  TeachingCalendar calendar{period};
  for (const auto& d : academyClassDays(period, holidays)) {
    calendar.addDay(d);
  }

  // (2) Order: subject -> year -> student (no subjects table yet, so class id).
  std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
    return std::tie(a.cls, a.year, a.studentName) < std::tie(b.cls, b.year, b.studentName);
  });

  // (3) Assemble the document.
  std::string out;
  out +=
      "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Report</title><style>"
      "body{font-family:sans-serif}"
      "table.month-grid{border-collapse:collapse;margin:.5em 0}"
      ".month-grid td{width:2.2em;height:2.2em;text-align:center;border:1px solid #ccc}"
      ".attended{background:#c8e6c9}.absent{background:#ffcdd2}"
      ".off-calendar{background:#fff9c4}.no-class{background:#fff}.pad{background:#f5f5f5}"
      "section{page-break-inside:avoid;margin-bottom:1.5em}"
      "</style></head><body>";
  out += "<h1>Monthly Report " + periodLabel + "</h1>";

  for (const auto& e : entries) {
    const MonthGrid grid = buildMonthGrid(period, e.attended, calendar);

    out += "<section><h2>" + escapeHtml(e.studentName) + " (year " + std::to_string(e.year) +
           ")</h2>";
    out += renderMonthGrid(grid);
    out += renderNotes(/*teacher*/ "", e.notes);  // no teacher persisted yet
    out += "</section>";
  }

  // (4) Coverage summary (FR-55): per year, entries vs enrolled. Flag, don't block.
  out += "<section class=\"coverage\"><h2>Coverage</h2><ul>";
  for (const ClassId year : years) {
    const std::size_t enrolled = repo_.rosterForClass(year).size();
    const std::size_t withEntries = static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(), [year](const auto& e) { return e.cls == year; }));
    out += "<li>year " + std::to_string(year) + ": " + std::to_string(withEntries) + "/" +
           std::to_string(enrolled) + "</li>";
  }
  out += "</ul></section></body></html>";

  result.html = std::move(out);
  return result;
}

}  // namespace academy
