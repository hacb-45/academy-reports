#include "domain/teaching_calendar.h"

namespace academy {

TeachingCalendar::TeachingCalendar(Period p) : period_{p} {}

AddDayResult TeachingCalendar::addDay(std::chrono::year_month_day d) {
  if (!d.ok()) {
    return AddDayResult::InvalidDate;
  }
  if (!period_.contains(d)) {
    return AddDayResult::OutsideMonth;
  }
  auto [it, inserted] = days_.insert(d);
  if (!inserted) {
    return AddDayResult::Duplicate;
  }
  return AddDayResult::Added;
}

bool TeachingCalendar::contains(std::chrono::year_month_day d) const {
  return days_.contains(d);
}

std::size_t TeachingCalendar::count() const noexcept { return days_.size(); }

const std::set<std::chrono::year_month_day>& TeachingCalendar::days()
    const noexcept {
  return days_;
}

std::set<std::chrono::year_month_day> academyClassDays(
    Period period, const std::set<std::chrono::year_month_day>& holidays) {
  using namespace std::chrono;
  std::set<year_month_day> days;
  const unsigned lastDay = period.daysInMonth();
  for (unsigned d = 1; d <= lastDay; ++d) {
    const year_month_day date{period.year(), period.month(), day{d}};
    // iso_encoding(): Mon=1 .. Sun=7 -> a class day is a weekday (<= 5) not on a holiday.
    const unsigned dow = weekday{sys_days{date}}.iso_encoding();
    if (dow <= 5 && !holidays.contains(date)) {
      days.insert(date);
    }
  }
  return days;
}

}  // namespace academy
