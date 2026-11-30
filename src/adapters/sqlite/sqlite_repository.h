#pragma once

#include <functional>
#include <optional>
#include <string_view>
#include <vector>

#include "ports/repository.h"

namespace academy::db {
class Connection;  // borrowed, not owned
}

namespace academy {

// Production adapter: IRepository backed by SQLite. The twin of the test's
// InMemoryRepository -- same contract, different storage. Assumes the schema has
// already been created (call db::applyMigrations on the Connection first).
//
// TRANSACTION SEAM: this repository BORROWS a Connection& and never issues
// BEGIN/COMMIT. The caller (a service) owns the transaction boundary -- it wraps
// a sequence of calls in one db::Transaction so an import is all-or-nothing
// (FR-47). Holding a reference makes SqliteRepository non-copyable/non-movable,
// which is correct: a repository is used through a reference, not passed by value.
class SqliteRepository final : public IRepository {
 public:
  explicit SqliteRepository(db::Connection& conn) : conn_{conn} {}

  [[nodiscard]] std::optional<StudentId> findStudent(std::string_view name, int year,
                                                     ClassId cls) override;
  StudentId addStudent(std::string_view name, int year, ClassId cls) override;
  [[nodiscard]] std::vector<RosterEntry> rosterForClass(ClassId cls) override;
  void runInTransaction(const std::function<void()>& work) override;

  EntryId insertEntry(StudentId student, ClassId cls, std::string_view periodLabel,
                      std::string_view notes, std::string_view submittedAtIso) override;
  void addAttendanceDay(EntryId entry, std::chrono::year_month_day day) override;

  void setTeachingDays(ClassId cls, std::string_view periodLabel,
                       const std::set<std::chrono::year_month_day>& days) override;
  [[nodiscard]] std::set<std::chrono::year_month_day> teachingDaysFor(
      ClassId cls, std::string_view periodLabel) override;

  [[nodiscard]] std::vector<CompiledEntry> entriesForPeriod(std::string_view periodLabel) override;

 private:
  db::Connection& conn_;  // borrowed; the caller owns it and the transaction boundary
};

}  // namespace academy
