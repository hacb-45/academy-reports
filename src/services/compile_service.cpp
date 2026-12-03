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

namespace {
std::string periodLabelOf(Period period) {
  return std::format("{:04}-{:02}", static_cast<int>(period.year()),
                     static_cast<unsigned>(period.month()));
}
}  // namespace

ReportModel CompileService::model(Period period) {
  const std::string periodLabel = periodLabelOf(period);

  auto entries = repo_.entriesForPeriod(periodLabel);

  // Distinct year groups that have entries (for the coverage summary). The class
  // id IS the year group, so a "class" here is a year.
  std::set<ClassId> years;
  for (const auto& e : entries) {
    years.insert(e.cls);
  }

  // (1) Class days by the academy rule: weekdays of the month minus holidays.
  // Academy-wide (one calendar for all classes), so there's always a calendar.
  const auto holidays = repo_.holidaysFor(periodLabel);
  TeachingCalendar calendar{period};
  for (const auto& d : academyClassDays(period, holidays)) {
    calendar.addDay(d);
  }

  // (2) Order: subject -> year -> student (no subjects table yet, so class id).
  std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
    return std::tie(a.cls, a.year, a.studentName) < std::tie(b.cls, b.year, b.studentName);
  });

  ReportModel m{period, {}, {}};

  // (3) One structured section per entry.
  for (const auto& e : entries) {
    m.students.push_back(StudentReport{e.studentName, e.year, e.notes,
                                       buildMonthGrid(period, e.attended, calendar)});
  }

  // (4) Coverage: per year, entries vs enrolled (FR-55). Flag, don't block.
  for (const ClassId year : years) {
    const std::size_t enrolled = repo_.rosterForClass(year).size();
    const std::size_t withEntries = static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(), [year](const auto& e) { return e.cls == year; }));
    m.coverage.push_back(Coverage{year, withEntries, enrolled});
  }

  return m;
}

CompileResult CompileService::compile(Period period) {
  const ReportModel m = model(period);
  const std::string periodLabel = periodLabelOf(period);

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

  for (const auto& s : m.students) {
    out += "<section><h2>" + escapeHtml(s.name) + " (year " + std::to_string(s.year) + ")</h2>";
    out += renderMonthGrid(s.grid);
    out += renderNotes(/*teacher*/ "", s.notes);  // no teacher persisted yet
    out += "</section>";
  }

  // Coverage summary (FR-55): per year, entries vs enrolled.
  out += "<section class=\"coverage\"><h2>Coverage</h2><ul>";
  for (const auto& c : m.coverage) {
    out += "<li>year " + std::to_string(c.year) + ": " + std::to_string(c.withEntries) + "/" +
           std::to_string(c.enrolled) + "</li>";
  }
  out += "</ul></section></body></html>";

  CompileResult result;
  result.html = std::move(out);
  return result;
}

}  // namespace academy
