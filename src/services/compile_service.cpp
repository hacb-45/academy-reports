#include "services/compile_service.h"

#include <algorithm>
#include <format>
#include <map>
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

  // Distinct classes that have entries.
  std::set<ClassId> classes;
  for (const auto& e : entries) {
    classes.insert(e.cls);
  }

  // (1) FR-56 gate + cache each class's calendar in one pass.
  std::map<ClassId, std::set<std::chrono::year_month_day>> calendars;
  for (const ClassId cls : classes) {
    auto days = repo_.teachingDaysFor(cls, periodLabel);
    if (days.empty()) {
      result.errors.push_back("class " + std::to_string(cls) +
                              " has entries but no teaching calendar (run set-calendar)");
    }
    calendars.emplace(cls, std::move(days));
  }
  if (!result.ok()) {
    return result;  // refuse: errors-as-data, html stays empty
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
    TeachingCalendar cal{period};
    for (const auto& d : calendars.at(e.cls)) {
      cal.addDay(d);
    }
    const MonthGrid grid = buildMonthGrid(period, e.attended, cal);

    out += "<section><h2>" + escapeHtml(e.studentName) + " (class " + std::to_string(e.cls) +
           ", year " + std::to_string(e.year) + ")</h2>";
    out += renderMonthGrid(grid);
    out += renderNotes(/*teacher*/ "", e.notes);  // no teacher persisted yet
    out += "</section>";
  }

  // (4) Coverage summary (FR-55): per class, entries vs enrolled. Flag, don't block.
  out += "<section class=\"coverage\"><h2>Coverage</h2><ul>";
  for (const ClassId cls : classes) {
    const std::size_t enrolled = repo_.rosterForClass(cls).size();
    const std::size_t withEntries = static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(), [cls](const auto& e) { return e.cls == cls; }));
    out += "<li>class " + std::to_string(cls) + ": " + std::to_string(withEntries) + "/" +
           std::to_string(enrolled) + "</li>";
  }
  out += "</ul></section></body></html>";

  result.html = std::move(out);
  return result;
}

}  // namespace academy
