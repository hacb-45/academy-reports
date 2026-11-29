#include "services/import_service.h"

#include <chrono>
#include <format>  // std::format, for submittedAt / periodLabel
#include <optional>
#include <set>
#include <string>

#include "adapters/csv/csv.h"
#include "ports/clock.h"  // IClock — complete type, to call clock_.now()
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

// Everything learned about ONE data row: the verdict, plus the data a persisting
// caller needs (the matched student, the parsed valid days, the notes). Shared
// by validate() (verdict only) and import() (verdict + persist), so the row rules
// live in exactly one place.
struct RowAssessment {
  ImportOutcome outcome;
  StudentId student = 0;                          // meaningful only when Accepted/Warned
  std::vector<std::chrono::year_month_day> days;  // parsed, valid, de-duplicated
  std::string notes;
};

[[nodiscard]] RowAssessment assessRow(const std::vector<std::string>& row, std::size_t fileRow,
                                      const std::vector<RosterEntry>& roster, Period period) {
  if (row.size() < 4) {
    return {
        Rejected{fileRow, "expected columns: student_name, year_of_study, attended_days, notes"},
        0,
        {},
        {}};
  }

  // (1) NAME -- fuzzy matching lives here, in the service, not the repository.
  const ImportOutcome name = matchName(row[0], fileRow, roster);
  if (std::holds_alternative<Rejected>(name)) {
    return {name, 0, {}, {}};
  }
  const StudentId id = std::holds_alternative<Accepted>(name) ? std::get<Accepted>(name).id
                                                              : std::get<Warned>(name).id;
  const bool fuzzy = std::holds_alternative<Warned>(name);

  // (2) ATTENDED DAYS -- split row[2] on ';' (CSV-03), parse + validate each.
  const std::string& attendedDaysStr = row[2];
  std::vector<std::string> tokens;
  std::size_t start = 0;
  while (start < attendedDaysStr.size()) {
    std::size_t end = attendedDaysStr.find(';', start);
    if (end == std::string::npos) {
      end = attendedDaysStr.size();
    }
    tokens.push_back(attendedDaysStr.substr(start, end - start));
    start = end + 1;
  }

  std::set<std::chrono::year_month_day> uniqueDays;
  std::string reason;
  for (const auto& token : tokens) {
    const auto ymdOpt = parseIsoDate(token);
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
  if (reason.empty() && uniqueDays.size() != tokens.size()) {
    reason = "Duplicate dates in attended days";
  }

  // (3) NOTES length -- a warning, never a blocker (FR-45).
  const std::string& notes = row[3];
  const bool longNotes = notes.size() > kNotesCap;

  const std::vector<std::chrono::year_month_day> days{uniqueDays.begin(), uniqueDays.end()};

  // (4) COMBINE by precedence: blocker -> Rejected; else warning -> Warned; else Accepted.
  if (!reason.empty()) {
    return {Rejected{fileRow, reason}, 0, {}, {}};
  }
  if (fuzzy || longNotes) {
    std::string combinedReason;
    if (fuzzy) {
      combinedReason += "Fuzzy name match; ";
    }
    if (longNotes) {
      combinedReason += "Notes too long";
    }
    return {Warned{id, combinedReason}, id, days, notes};
  }
  return {Accepted{id}, id, days, notes};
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
    outcomes.push_back(assessRow(row, fileRow, roster, period).outcome);
  }

  for (const auto& o : outcomes) {
    if (!std::holds_alternative<Accepted>(o)) logger_.warn(describe(o));
  }
  return outcomes;
}

std::vector<ImportOutcome> ImportService::import(ClassId cls, Period period,
                                                 std::string_view csvText) {
  const auto roster = repo_.rosterForClass(cls);
  const auto rows = csv::parseDocument(csvText);
  std::vector<ImportOutcome> outcomes;

  const std::string submittedAt =
      std::format("{:%Y-%m-%dT%H:%M:%SZ}", std::chrono::floor<std::chrono::seconds>(clock_.now()));
  const std::string periodLabel = std::format("{:04}-{:02}", static_cast<int>(period.year()),
                                              static_cast<unsigned>(period.month()));

  repo_.runInTransaction([&] {
    for (std::size_t i = 1; i < rows.size(); ++i) {
      const auto& row = rows[i];
      const std::size_t fileRow = i + 1;
      if (row.empty() || (row.size() == 1 && row[0].empty())) continue;
      const RowAssessment a = assessRow(row, fileRow, roster, period);
      outcomes.push_back(a.outcome);
      if (std::holds_alternative<Accepted>(a.outcome) ||
          std::holds_alternative<Warned>(a.outcome)) {
        const EntryId e = repo_.insertEntry(a.student, cls, periodLabel, a.notes, submittedAt);
        for (const auto& day : a.days) repo_.addAttendanceDay(e, day);
      }
    }
  });

  for (const auto& o : outcomes)
    if (!std::holds_alternative<Accepted>(o)) logger_.warn(describe(o));
  return outcomes;
}

}  // namespace academy
