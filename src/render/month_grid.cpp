#include "render/month_grid.h"

namespace academy {
namespace {

// The attendance 2x2 (teaching day? x attended?). No else-after-return.
[[nodiscard]] DayStatus classifyDay(std::chrono::year_month_day d,
                                    const std::set<std::chrono::year_month_day>& attended,
                                    const TeachingCalendar& teaching) {
  const bool isTeaching = teaching.contains(d);
  const bool isAttended = attended.contains(d);
  if (isAttended && isTeaching) {
    return DayStatus::Attended;
  }
  if (isAttended && !isTeaching) {
    return DayStatus::OffCalendar;
  }
  if (isTeaching) {  // !isAttended && isTeaching
    return DayStatus::Absent;
  }
  return DayStatus::NoClass;
}

}  // namespace

MonthGrid buildMonthGrid(Period period, const std::set<std::chrono::year_month_day>& attended,
                         const TeachingCalendar& teaching) {
  using namespace std::chrono;
  MonthGrid grid;

  // Day 1, and how many blanks precede it (Monday-first: Mon=0 .. Sun=6).
  const year_month_day d1{period.year(), period.month(), day{1}};
  const sys_days firstDay{d1};
  const unsigned lead = weekday{firstDay}.iso_encoding() - 1;

  // Append a cell, opening a fresh week whenever the current one is full (==7).
  const auto append = [&grid](const DayCell& cell) {
    if (grid.weeks.empty() || grid.weeks.back().size() == 7) {
      grid.weeks.emplace_back();
    }
    grid.weeks.back().push_back(cell);
  };

  // (2) Leading padding -- the tail of the previous month, inMonth = false.
  for (unsigned i = 0; i < lead; ++i) {
    const year_month_day pad{firstDay - days{lead - i}};
    append(DayCell{pad, false, DayStatus::NoClass});
  }

  // (3) The month's own days.
  const unsigned daysThisMonth = period.daysInMonth();
  for (unsigned k = 1; k <= daysThisMonth; ++k) {
    const year_month_day d{period.year(), period.month(), day{k}};
    append(DayCell{d, true, classifyDay(d, attended, teaching)});
  }

  // (4) Trailing padding -- the head of the next month, until the last week is full.
  const sys_days lastDay{year_month_day{period.year(), period.month(), day{daysThisMonth}}};
  for (unsigned extra = 1; grid.weeks.back().size() < 7; ++extra) {
    const year_month_day pad{lastDay + days{extra}};
    append(DayCell{pad, false, DayStatus::NoClass});
  }

  // (5) Tally (FR-52): all teaching days, and the attended ones that count
  // (off-calendar attendance does NOT count toward the ratio).
  grid.teachingCount = static_cast<unsigned>(teaching.count());
  unsigned attendedOnCalendar = 0;
  for (const auto& d : attended) {
    if (teaching.contains(d)) {
      ++attendedOnCalendar;
    }
  }
  grid.attendedCount = attendedOnCalendar;

  return grid;
}

}  // namespace academy
