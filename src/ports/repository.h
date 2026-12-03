#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "validation/import_outcome.h"  // StudentId
#include "validation/name_matcher.h"    // RosterEntry

namespace academy {

// A class = subject x year of study (e.g. Maths-8). A simple id for now.
// TODO (later): promote to a strong type, like StudentId should also become.
using ClassId = int;

// A persisted teacher submission (one student's entry for a class in a period).
using EntryId = int;

// PORT: the storage the services talk to. The services depend on THIS, never on
// SQLite directly -- so RosterService/ImportService can be exercised against an
// InMemoryRepository fake with no database, and SqliteRepository (M5c) slots in
// for production. This is the "dependency inversion" seam: policy (services)
// owns the interface; the detail (SQLite) conforms to it.
//
// Per the spec, duplicate detection is PER CLASS: the same name+year may exist
// in different classes (FR-12) but not twice in one class (FR-11) -- so a
// ClassId threads through the roster operations.
class IRepository {
 public:
  IRepository() = default;
  virtual ~IRepository() = default;

  IRepository(const IRepository&) = delete;
  IRepository& operator=(const IRepository&) = delete;
  IRepository(IRepository&&) = delete;
  IRepository& operator=(IRepository&&) = delete;

  // Look up an already-registered student in a class by (name, year).
  // Returns the id if present, std::nullopt otherwise. Used by RosterService to
  // reject duplicates (FR-11) and by ImportService when attaching entries.
  [[nodiscard]] virtual std::optional<StudentId> findStudent(std::string_view name, int year,
                                                             ClassId cls) = 0;

  // Register a new student in a class and return the assigned id. Precondition:
  // no duplicate exists (the caller checks with findStudent first).
  virtual StudentId addStudent(std::string_view name, int year, ClassId cls) = 0;

  // The enrolled students of a class, as RosterEntry{id, name} -- the exact
  // shape matchName() consumes at import time.
  [[nodiscard]] virtual std::vector<RosterEntry> rosterForClass(ClassId cls) = 0;

  // Unit of Work: run `work` as ONE atomic transaction. Every repository
  // mutation made inside `work` commits together; if `work` throws, none of them
  // persist (FR-47, all-or-nothing). This is how a SERVICE controls the
  // transaction boundary WITHOUT depending on db::Connection -- the SQLite
  // adapter wraps it in a db::Transaction, the in-memory fake snapshots itself.
  virtual void runInTransaction(const std::function<void()>& work) = 0;

  // --- Import persistence (M5d-2b) -------------------------------------------
  // Persist one teacher submission header and return its new id. `periodLabel`
  // is the reporting month as text ("YYYY-MM"); `submittedAtIso` is the import
  // instant as ISO text -- both formatted by the SERVICE at the boundary, so the
  // port stays free of chrono/format details. Call inside runInTransaction.
  virtual EntryId insertEntry(StudentId student, ClassId cls, std::string_view periodLabel,
                              std::string_view notes, std::string_view submittedAtIso) = 0;

  // Attach one attended day to an entry. The date is a domain type; the adapter
  // converts it to text at the storage boundary.
  virtual void addAttendanceDay(EntryId entry, std::chrono::year_month_day day) = 0;

  // TODO (later): bool entryExists(StudentId, ClassId, periodLabel) for the
  //   cross-file duplicate rule (FR-46) when we get there.

  // --- Holidays (academy-closed days) per period -----------------------------
  // Class days are derived (weekdays minus holidays, see academyClassDays), so we
  // persist only the exceptions: the academy-wide closed dates for a period.
  // REPLACE semantics (atomic): the old set is cleared and `days` becomes it.
  // Call inside runInTransaction.
  virtual void setHolidays(std::string_view periodLabel,
                           const std::set<std::chrono::year_month_day>& days) = 0;

  // The holidays registered for a period; empty if none (then all weekdays count).
  [[nodiscard]] virtual std::set<std::chrono::year_month_day> holidaysFor(
      std::string_view periodLabel) = 0;

  // A persisted entry joined with its student and attendance -- the read model
  // the report is built from.
  struct CompiledEntry {
    EntryId id = 0;
    StudentId student = 0;
    std::string studentName;
    int year = 0;
    ClassId cls = 0;
    std::string notes;
    std::set<std::chrono::year_month_day> attended;
  };

  // Every entry submitted for a period, each with the student's name/year and
  // the set of attended days (joins teacher_entries + students + attendance_days).
  [[nodiscard]] virtual std::vector<CompiledEntry> entriesForPeriod(
      std::string_view periodLabel) = 0;
};

}  // namespace academy
