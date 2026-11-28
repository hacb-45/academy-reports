#include "services/import_service.h"

#include <chrono>
#include <optional>
#include <set>
#include <string>

#include "adapters/csv/csv.h"
#include "ports/logger.h"
#include "validation/import_outcome.h"
#include "validation/name_matcher.h"  // matchName, RosterEntry

namespace academy {

namespace {

// Notes longer than this are a WARNING, never truncated or rejected (FR-45).
constexpr std::size_t kNotesCap = 1000;

[[nodiscard]] std::optional<std::chrono::year_month_day> parseIsoDate(std::string_view s) {
  std::optional<std::chrono::year_month_day> ymd;
  // expect "YYYY-MM-DD" (split on '-'), std::from_chars each part
  const auto firstDash = s.find('-');
  if (firstDash == std::string_view::npos) return ymd;
  const auto secondDash = s.find('-', firstDash + 1);
  if (secondDash == std::string_view::npos) return ymd;
  const auto yearStr = s.substr(0, firstDash);
  const auto monthStr = s.substr(firstDash + 1, secondDash - firstDash - 1);
  const auto dayStr = s.substr(secondDash + 1);
  int year = 0, month = 0, day = 0;

  const auto [ptrY, ecY] = std::from_chars(yearStr.data(), yearStr.data() + yearStr.size(), year);
  const auto [ptrM, ecM] =
      std::from_chars(monthStr.data(), monthStr.data() + monthStr.size(), month);
  const auto [ptrD, ecD] = std::from_chars(dayStr.data(), dayStr.data() + dayStr.size(), day);
  const bool parsedWhole = (ecY == std::errc{} && ptrY == yearStr.data() + yearStr.size()) &&
                           (ecM == std::errc{} && ptrM == monthStr.data() + monthStr.size()) &&
                           (ecD == std::errc{} && ptrD == dayStr.data() + dayStr.size());
  if (!parsedWhole) return ymd;

  std::chrono::year_month_day ymdCandidate{std::chrono::year{year},
                                           std::chrono::month{static_cast<unsigned>(month)},
                                           std::chrono::day{static_cast<unsigned>(day)}};
  if (ymdCandidate.ok()) {
    ymd = ymdCandidate;
  }
  return ymd;
}

}  // namespace

std::vector<ImportOutcome> ImportService::validate(ClassId cls, Period period,
                                                   std::string_view csvText) {
  const std::vector<RosterEntry> roster = repo_.rosterForClass(cls);
  const auto rows = csv::parseDocument(csvText);
  std::vector<ImportOutcome> outcomes;
  for (std::size_t i = 1; i < rows.size(); ++i) {  // i = 0 is the header
    const auto& row = rows[i];
    const std::size_t fileRow = i + 1;                                 // 1-based line
    if (row.empty() || (row.size() == 1 && row[0].empty())) continue;  // blank
    if (row.size() < 4) {
      outcomes.push_back(
          Rejected{fileRow, "expected columns: student_name, year_of_study, attended_days, notes"});
      continue;
    }

    // Verify the name against the roster using fuzzy matching logic in matchName().
    const ImportOutcome name = matchName(row[0], fileRow, roster);
    if (std::holds_alternative<Rejected>(name)) {
      outcomes.push_back(name);
      continue;
    }
    const StudentId id = std::holds_alternative<Accepted>(name) ? std::get<Accepted>(name).id
                                                                : std::get<Warned>(name).id;
    const bool fuzzy = std::holds_alternative<Warned>(name);

    // Verify the attended days
    const std::string& attendedDaysStr = row[2];
    std::vector<std::string> attendedDaysTokens;
    std::size_t start = 0;
    while (start < attendedDaysStr.size()) {
      std::size_t end = attendedDaysStr.find(';', start);
      if (end == std::string::npos) {
        end = attendedDaysStr.size();
      }
      attendedDaysTokens.push_back(attendedDaysStr.substr(start, end - start));
      start = end + 1;
    }

    std::set<std::chrono::year_month_day> uniqueDays;
    std::string reason;
    for (const auto& token : attendedDaysTokens) {
      auto ymdOpt = parseIsoDate(token);
      if (!ymdOpt) {
        reason = "Invalid date format: " + token;
        break;
      }
      uniqueDays.insert(*ymdOpt);
    }

    if (reason.empty()) {
      for (const auto& day : uniqueDays) {
        if (!period.contains(day)) {
          reason = "Date out of period: " + std::to_string(static_cast<int>(day.year())) + "-" +
                   std::to_string(static_cast<unsigned>(day.month())) + "-" +
                   std::to_string(static_cast<unsigned>(day.day()));
          break;
        }
      }
    }

    if (reason.empty() && uniqueDays.size() != attendedDaysTokens.size()) {
      reason = "Duplicate dates in attended days";
    }

    // Check notes length
    const std::string& notes = row[3];
    bool longNotes = notes.size() > kNotesCap;

    // Combine by precedence
    if (!reason.empty()) {
      outcomes.push_back(Rejected{fileRow, reason});
    } else if (fuzzy || longNotes) {
      std::string combinedReason;
      if (fuzzy) {
        combinedReason += "Fuzzy name match; ";
      }
      if (longNotes) {
        combinedReason += "Notes too long";
      }
      outcomes.push_back(Warned{id, combinedReason});
    } else {
      outcomes.push_back(Accepted{id});
    }
  }

  for (const auto& o : outcomes) {
    if (!std::holds_alternative<Accepted>(o)) logger_.warn(describe(o));
  }

  return outcomes;
}

}  // namespace academy
