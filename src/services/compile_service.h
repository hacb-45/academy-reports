#pragma once

#include <string>
#include <vector>

#include "domain/period.h"
#include "render/month_grid.h"

namespace academy {

class IRepository;  // forward declaration -- we only hold a reference

// One student's section of a report, as structured data (no HTML). Both the
// HTML renderer and the native GUI consume this, so the month-grid layout and
// the attended/expected tally are computed exactly once, in one place.
struct StudentReport {
  std::string name;
  int year = 0;
  std::string notes;
  MonthGrid grid;
};

// Per-year coverage: how many enrolled students have an entry this period (FR-55).
struct Coverage {
  int year = 0;
  std::size_t withEntries = 0;
  std::size_t enrolled = 0;
};

// The whole report as data: the period, every student section (already sorted),
// and the coverage summary. Rendering (HTML or ImGui) is a pure function of this.
struct ReportModel {
  Period period;
  std::vector<StudentReport> students;
  std::vector<Coverage> coverage;
};

// Result of compiling a period's report. Errors-as-data: a non-empty `errors`
// means compilation REFUSED and `html` is empty; ok() == true means `html` holds
// the report. (The old FR-56 "no teaching calendar" refusal is retired -- class
// days are the month's weekdays, so a calendar can never be missing.)
struct CompileResult {
  std::string html;
  std::vector<std::string> errors;

  [[nodiscard]] bool ok() const { return errors.empty(); }
};

// Reads the persisted entries + calendars for a period and assembles the report.
// Depends only on the IRepository port -- testable against the fake.
class CompileService {
 public:
  explicit CompileService(IRepository& repo) : repo_{repo} {}

  // Build the structured report (grids, tallies, coverage) for a period. This is
  // the shared core; compile() renders HTML from it, the GUI renders it natively.
  [[nodiscard]] ReportModel model(Period period);

  // Render the period's report as a self-contained HTML document.
  [[nodiscard]] CompileResult compile(Period period);

 private:
  IRepository& repo_;
};

}  // namespace academy
