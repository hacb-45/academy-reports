#include "services/import_service.h"

#include <algorithm>
#include <chrono>
#include <format>  // std::format, for submittedAt / periodLabel
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "adapters/csv/csv.h"
#include "ports/clock.h"  // IClock — complete type, to call clock_.now()
#include "ports/logger.h"
#include "validation/import_outcome.h"
#include "validation/name_matcher.h"  // matchName, RosterEntry

namespace academy {

namespace {

// Notes longer than this are a WARNING, never truncated or rejected (FR-45).
constexpr std::size_t kNotesCap = 1000;

// The teacher grid's column layout, discovered from the header row.
//   Turma,student_name,Total,1,2,...,31,notes
struct GridLayout {
  std::size_t nameCol = 0;
  std::size_t notesCol = 0;
  std::vector<std::pair<std::size_t, unsigned>> dayCols;  // (column index, day-of-month)
};

// Trim ASCII whitespace from both ends.
[[nodiscard]] std::string_view trimmed(std::string_view s) {
  const auto begin = s.find_first_not_of(" \t\r\n");
  if (begin == std::string_view::npos) {
    return {};
  }
  const auto end = s.find_last_not_of(" \t\r\n");
  return s.substr(begin, end - begin + 1);
}

// A day cell marks attendance iff it is a single 'X'/'x' (trimmed).
[[maybe_unused]] [[nodiscard]] bool isAttendanceMark(std::string_view cell) {
  const auto t = trimmed(cell);
  return t.size() == 1 && (t[0] == 'X' || t[0] == 'x');
}

// Discover the column layout from the header row. nullopt if student_name,
// notes, or any day column is missing (so the caller can 400/reject cleanly).
[[nodiscard]] std::optional<GridLayout> parseHeader(const std::vector<std::string>& header) {
  GridLayout layout;
  bool haveName = false;
  bool haveNotes = false;
  for (std::size_t i = 0; i < header.size(); ++i) {
    const std::string_view h = trimmed(header[i]);
    if (h == "student_name") {
      layout.nameCol = i;
      haveName = true;
      continue;
    }
    if (h == "notes") {
      layout.notesCol = i;
      haveNotes = true;
      continue;
    }
    // A day column is a header that is a whole positive integer; Turma/Total/
    // anything else matches nothing and is ignored.
    int day = 0;
    const auto [ptr, ec] = std::from_chars(h.data(), h.data() + h.size(), day);
    if (ec == std::errc{} && ptr == h.data() + h.size() && day >= 1) {
      layout.dayCols.emplace_back(i, static_cast<unsigned>(day));
    }
  }
  if (!haveName || !haveNotes || layout.dayCols.empty()) {
    return std::nullopt;
  }
  return layout;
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
                                      const std::vector<RosterEntry>& roster, Period period,
                                      const GridLayout& layout) {
  const std::size_t highestCol = std::max(layout.nameCol, layout.notesCol);
  if (row.size() <= highestCol) {
    return {Rejected{fileRow, "row has fewer columns than the header"}, 0, {}, {}};
  }

  // (1) NAME -- fuzzy matching lives here, in the service, not the repository.
  const ImportOutcome name = matchName(row[layout.nameCol], fileRow, roster);
  if (std::holds_alternative<Rejected>(name)) {
    return {name, 0, {}, {}};
  }
  const StudentId id = std::holds_alternative<Accepted>(name) ? std::get<Accepted>(name).id
                                                              : std::get<Warned>(name).id;
  const bool fuzzy = std::holds_alternative<Warned>(name);

  // (2) ATTENDED DAYS -- the marked day columns (an 'X' in the column for day k).
  std::vector<std::chrono::year_month_day> days;
  std::string reason;
  for (const auto& [col, dayNumber] : layout.dayCols) {
    if (col >= row.size() || !isAttendanceMark(row[col])) {
      continue;
    }
    const std::chrono::year_month_day ymd{period.year(), period.month(),
                                          std::chrono::day{dayNumber}};
    if (!ymd.ok()) {  // e.g. day 31 marked in a 30-day month
      reason = "no such day " + std::to_string(dayNumber) + " in this month";
      break;
    }
    days.push_back(ymd);
  }

  // (3) NOTES length -- a warning, never a blocker (FR-45).
  const std::string& notes = row[layout.notesCol];
  const bool longNotes = notes.size() > kNotesCap;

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

  const std::optional<GridLayout> layout = rows.empty() ? std::nullopt : parseHeader(rows[0]);
  if (!layout) {
    outcomes.push_back(Rejected{1, "unrecognized header: need student_name, notes and day columns"});
  } else {
    for (std::size_t i = 1; i < rows.size(); ++i) {  // i = 0 is the header
      const auto& row = rows[i];
      const std::size_t fileRow = i + 1;                                 // 1-based line
      if (row.empty() || (row.size() == 1 && row[0].empty())) continue;  // blank
      outcomes.push_back(assessRow(row, fileRow, roster, period, *layout).outcome);
    }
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

  const std::optional<GridLayout> layout = rows.empty() ? std::nullopt : parseHeader(rows[0]);
  if (!layout) {
    outcomes.push_back(Rejected{1, "unrecognized header: need student_name, notes and day columns"});
    logger_.warn(describe(outcomes.front()));
    return outcomes;  // nothing valid to persist
  }

  const std::string submittedAt =
      std::format("{:%Y-%m-%dT%H:%M:%SZ}", std::chrono::floor<std::chrono::seconds>(clock_.now()));
  const std::string periodLabel = std::format("{:04}-{:02}", static_cast<int>(period.year()),
                                              static_cast<unsigned>(period.month()));

  repo_.runInTransaction([&] {
    for (std::size_t i = 1; i < rows.size(); ++i) {
      const auto& row = rows[i];
      const std::size_t fileRow = i + 1;
      if (row.empty() || (row.size() == 1 && row[0].empty())) continue;
      const RowAssessment a = assessRow(row, fileRow, roster, period, *layout);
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
