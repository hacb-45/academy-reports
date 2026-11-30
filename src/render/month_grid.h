#pragma once

#include <chrono>
#include <set>
#include <vector>

#include "domain/period.h"
#include "domain/teaching_calendar.h"

namespace academy {

// How one day of the month reads on a report (binding semantics, ARCHITECTURE
// §5.2). Only `inMonth` cells carry a meaningful status.
enum class DayStatus {
  NoClass,      // not a teaching day (and not attended)
  Attended,     // a teaching day the student attended
  Absent,       // a teaching day the student missed
  OffCalendar,  // attended, but NOT a registered teaching day (kept + flagged, FR-54)
};

// One cell of the month grid. Padding cells (to fill the first/last week) have
// inMonth == false; their status is not meaningful.
struct DayCell {
  std::chrono::year_month_day date;
  bool inMonth = false;
  DayStatus status = DayStatus::NoClass;
};

// A month laid out as weeks (rows) of 7 day-cells, Monday-first. Carries the
// attended/expected tally for the "8/10 sessions" line (FR-52):
//   attendedCount = |attended ∩ teaching days|   (off-calendar days do NOT count)
//   teachingCount = |teaching days|
struct MonthGrid {
  std::vector<std::vector<DayCell>> weeks;
  unsigned attendedCount = 0;
  unsigned teachingCount = 0;
};

// Build the grid for one student in one class. Pure: no I/O. `attended` is the
// student's attended days; `teaching` is the class calendar for the period.
[[nodiscard]] MonthGrid buildMonthGrid(Period period,
                                       const std::set<std::chrono::year_month_day>& attended,
                                       const TeachingCalendar& teaching);

}  // namespace academy
