#pragma once

// Test doubles for the M5 ports. Header-only: included directly by the test TUs.
// These are DELIBERATELY unimplemented (TODO bodies) so the suite starts red --
// you fill them in, then the ports_test assertions turn green.

#include <chrono>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "ports/clock.h"
#include "ports/logger.h"
#include "ports/repository.h"

namespace academy::testing {

// A clock frozen at a single instant chosen by the test. now() must always
// return that instant, so timestamps in the system under test are reproducible.
class FixedClock final : public academy::IClock {
 public:
  explicit FixedClock(std::chrono::system_clock::time_point fixed) : fixed_{fixed} {}

  [[nodiscard]] std::chrono::system_clock::time_point now() const override {
    // Return the fixed instant (fixed_), unchanged, every call.
    return fixed_;
  }

 private:
  std::chrono::system_clock::time_point fixed_;
};

// One captured log line.
struct LogRecord {
  academy::LogLevel level;
  std::string message;
};

// A logger that remembers everything logged, so tests can assert on it.
class CapturingLogger final : public academy::ILogger {
 public:
  void log(academy::LogLevel level, std::string_view message) override {
    // Append LogRecord{level, std::string{message}} to `records`.
    records.push_back(LogRecord{level, std::string{message}});
  }

  std::vector<LogRecord> records;  // public: tests read it directly
};

// A map/vector-backed IRepository -- enough to exercise RosterService (M5d)
// with no real database. Not `final`: tests subclass it to inject failures
// (e.g. a FailingRepo whose addStudent throws, to check rollback).
class InMemoryRepository : public academy::IRepository {
 public:
  [[nodiscard]] std::optional<academy::StudentId> findStudent(std::string_view name, int year,
                                                              academy::ClassId cls) override {
    // TODO: return the id of a stored student matching (name, year, cls),
    //   or std::nullopt if none. (Match the name exactly for now -- the fuzzy
    //   logic lives in matchName(), not in the repository.)
    for (const auto& row : rows_) {
      if (row.name == name && row.year == year && row.cls == cls) {
        return row.id;
      }
    }
    return std::nullopt;
  }

  academy::StudentId addStudent(std::string_view name, int year, academy::ClassId cls) override {
    // Assign the next id (e.g. ++lastId_), store {id, name, year, cls},
    //   and return the id.
    lastId_++;
    rows_.push_back({lastId_, std::string{name}, year, cls});
    return lastId_;
  }

  [[nodiscard]] std::vector<academy::RosterEntry> rosterForClass(academy::ClassId cls) override {
    // Return {id, name} for every stored student whose class == cls.
    std::vector<academy::RosterEntry> roster;
    for (const auto& row : rows_) {
      if (row.cls == cls) {
        roster.push_back({row.id, row.name});
      }
    }
    return roster;
  }

  academy::EntryId insertEntry(academy::StudentId student, academy::ClassId cls,
                               std::string_view periodLabel, std::string_view notes,
                               std::string_view submittedAtIso) override {
    // TODO: assign the next entry id (++lastEntryId_), push an Entry onto
    //   `entries` with all five fields (std::string{...} the views), return the id.
    lastEntryId_++;
    entries.push_back({lastEntryId_, student, cls, std::string{periodLabel}, std::string{notes},
                       std::string{submittedAtIso}});
    return lastEntryId_;
  }

  void addAttendanceDay(academy::EntryId entry, std::chrono::year_month_day day) override {
    // TODO: push Attendance{entry, day} onto `attendance`.
    attendance.push_back({entry, day});
  }

  // Teaching-day storage (provided scaffolding; mirrors SqliteRepository).
  void setTeachingDays(academy::ClassId cls, std::string_view periodLabel,
                       const std::set<std::chrono::year_month_day>& days) override {
    std::erase_if(teaching_,
                  [&](const TeachingDay& t) { return t.cls == cls && t.period == periodLabel; });
    for (const auto& d : days) {
      teaching_.push_back({cls, std::string{periodLabel}, d});
    }
  }

  std::set<std::chrono::year_month_day> teachingDaysFor(academy::ClassId cls,
                                                        std::string_view periodLabel) override {
    std::set<std::chrono::year_month_day> result;
    for (const auto& t : teaching_) {
      if (t.cls == cls && t.period == periodLabel) {
        result.insert(t.day);
      }
    }
    return result;
  }

  // Synthesize the read model from the stored entries/attendance/students.
  std::vector<academy::IRepository::CompiledEntry> entriesForPeriod(
      std::string_view periodLabel) override {
    std::vector<academy::IRepository::CompiledEntry> out;
    for (const auto& e : entries) {
      if (e.period != periodLabel) {
        continue;
      }
      academy::IRepository::CompiledEntry ce;
      ce.id = e.id;
      ce.student = e.student;
      ce.cls = e.cls;
      ce.notes = e.notes;
      for (const auto& r : rows_) {
        if (r.id == e.student) {
          ce.studentName = r.name;
          ce.year = r.year;
        }
      }
      for (const auto& a : attendance) {
        if (a.entry == e.id) {
          ce.attended.insert(a.day);
        }
      }
      out.push_back(std::move(ce));
    }
    return out;
  }

  void runInTransaction(const std::function<void()>& work) override {
    // Snapshot ALL mutable state so a throw rolls back students AND entries/days.
    const std::vector<FakesRow> snapshotRows = rows_;
    const academy::StudentId snapshotLastId = lastId_;
    const std::vector<Entry> snapshotEntries = entries;
    const std::vector<Attendance> snapshotAttendance = attendance;
    const academy::EntryId snapshotLastEntryId = lastEntryId_;
    const std::vector<TeachingDay> snapshotTeaching = teaching_;
    try {
      work();  // the service's per-row loop runs here, on the fake
    } catch (...) {
      rows_ = snapshotRows;
      lastId_ = snapshotLastId;
      entries = snapshotEntries;
      attendance = snapshotAttendance;
      lastEntryId_ = snapshotLastEntryId;
      teaching_ = snapshotTeaching;
      throw;  // rethrow to propagate -- same as db::Transaction's rollback
    }
    // If work() returns normally, we keep the changes (do nothing).
  }

  // Inspectable persistence state, public so tests can assert on it.
  struct Entry {
    academy::EntryId id;
    academy::StudentId student;
    academy::ClassId cls;
    std::string period;
    std::string notes;
    std::string submittedAt;
  };
  struct Attendance {
    academy::EntryId entry;
    std::chrono::year_month_day day;
  };
  std::vector<Entry> entries;
  std::vector<Attendance> attendance;

 private:
  struct FakesRow {
    academy::StudentId id;
    std::string name;
    int year;
    academy::ClassId cls;
  };
  std::vector<FakesRow> rows_;
  academy::StudentId lastId_ = 0;
  academy::EntryId lastEntryId_ = 0;

  struct TeachingDay {
    academy::ClassId cls;
    std::string period;
    std::chrono::year_month_day day;
  };
  std::vector<TeachingDay> teaching_;
};

}  // namespace academy::testing
