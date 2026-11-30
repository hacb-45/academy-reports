#include "render/html.h"

#include <string>

namespace academy {

namespace {

// Map a day status to its CSS class (provided plumbing).
[[maybe_unused]] [[nodiscard]] std::string_view statusClass(DayStatus s) {
  switch (s) {
    case DayStatus::Attended:
      return "attended";
    case DayStatus::Absent:
      return "absent";
    case DayStatus::OffCalendar:
      return "off-calendar";
    case DayStatus::NoClass:
      return "no-class";
  }
  return "no-class";
}

}  // namespace

std::string escapeHtml(std::string_view text) {
  std::string result;
  result.reserve(text.size());  // Reserve space to avoid reallocations

  for (char c : text) {
    switch (c) {
      case '&':
        result += "&amp;";
        break;
      case '<':
        result += "&lt;";
        break;
      case '>':
        result += "&gt;";
        break;
      case '"':
        result += "&quot;";
        break;
      case '\'':
        result += "&#39;";
        break;
      default:
        result += c;
    }
  }
  return result;
}

std::string renderMonthGrid(const MonthGrid& grid) {
  std::string out;
  out += "<table class=\"month-grid\">";
  for (const auto& week : grid.weeks) {
    out += "<tr>";
    for (const auto& cell : week) {
      if (cell.inMonth) {
        out += "<td class=\"";
        out += statusClass(cell.status);
        out += "\">";
        out += std::to_string(static_cast<unsigned>(cell.date.day()));
        out += "</td>";
      } else {
        out += "<td class=\"pad\"></td>";
      }
    }
    out += "</tr>";
  }
  out += "</table>";
  out += "<p class=\"tally\">";
  out += std::to_string(grid.attendedCount);
  out += '/';
  out += std::to_string(grid.teachingCount);
  out += " sessions</p>";
  return out;
}

std::string renderNotes(std::string_view teacherName, std::string_view notes) {
  std::string out;
  out += "<div class=\"notes\">";
  out += "<p class=\"teacher\">";
  out += escapeHtml(teacherName);  // untrusted -> escape
  out += "</p><p>";
  out += escapeHtml(notes);  // untrusted -> escape
  out += "</p></div>";
  return out;
}

}  // namespace academy
