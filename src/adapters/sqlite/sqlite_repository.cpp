#include "adapters/sqlite/sqlite_repository.h"

#include <charconv>
#include <format>
#include <functional>
#include <set>
#include <string>

#include "adapters/sqlite/connection.h"
#include "adapters/sqlite/statement.h"
#include "adapters/sqlite/transaction.h"

namespace academy {

namespace {

// Parse an ISO 'YYYY-MM-DD' back into a date -- the inverse of the %F we write.
// Fixed offsets are safe HERE because the input is our OWN stored format (always
// zero-padded, 10 chars), unlike the teacher-facing parseIsoDate which must be
// defensive about arbitrary input.
[[maybe_unused]] [[nodiscard]] std::chrono::year_month_day parseIsoDay(std::string_view s) {
  int y = 0;
  int m = 0;
  int d = 0;
  std::from_chars(s.data(), s.data() + 4, y);
  std::from_chars(s.data() + 5, s.data() + 7, m);
  std::from_chars(s.data() + 8, s.data() + 10, d);
  return std::chrono::year_month_day{std::chrono::year{y},
                                     std::chrono::month{static_cast<unsigned>(m)},
                                     std::chrono::day{static_cast<unsigned>(d)}};
}

}  // namespace

std::optional<StudentId> SqliteRepository::findStudent(std::string_view name, int year,
                                                       ClassId cls) {
  // SQL:
  //   SELECT id FROM students
  //    WHERE full_name = ? AND year_of_study = ? AND class_id = ?
  //    LIMIT 1;
  // TODO: prepare a db::Statement on conn_, bind (1)=name (2)=year (3)=cls
  //   (1-based!), then step() ONCE:
  //     - if it returns true  -> return columnInt(0);
  //     - if it returns false -> return std::nullopt;
  //   Exact match only -- fuzzy matching is matchName()'s job, not the store's.
  db::Statement sel{
      conn_,
      "SELECT id FROM students WHERE full_name = ? AND year_of_study = ? AND class_id = "
      "? LIMIT 1;"};
  sel.bind(1, name);
  sel.bind(2, year);
  sel.bind(3, cls);
  if (sel.step()) {
    return static_cast<StudentId>(sel.columnInt(0));
  }
  return std::nullopt;
}

StudentId SqliteRepository::addStudent(std::string_view name, int year, ClassId cls) {
  // SQL:
  //   INSERT INTO students(full_name, year_of_study, class_id) VALUES(?, ?, ?);
  // TODO: prepare + bind (1)=name (2)=year (3)=cls, then step() (an INSERT yields
  //   no rows, so step() returns false -- that's expected, not an error).
  //
  //   Then fetch the new row's id. Simplest, and it reuses the wrapper:
  //     db::Statement idq{conn_, "SELECT last_insert_rowid();"};
  //     idq.step();
  //     return static_cast<StudentId>(idq.columnInt(0));
  //   (last_insert_rowid() is a property of the CONNECTION, valid right after the
  //    INSERT on it. The C API sqlite3_last_insert_rowid(conn_.handle()) is the
  //    alternative, but the SELECT keeps this file free of <sqlite3.h>.)
  //
  //   No BEGIN/COMMIT here: when a service imports many rows it wraps the whole
  //   loop in one db::Transaction (M5d). The repository stays transaction-agnostic.
  db::Statement ins{conn_,
                    "INSERT INTO students(full_name, year_of_study, class_id) VALUES(?, ?, ?);"};
  ins.bind(1, name);
  ins.bind(2, year);
  ins.bind(3, cls);
  if (!ins.step()) {
    db::Statement idq{conn_, "SELECT last_insert_rowid();"};
    if (!idq.step()) {
      throw std::runtime_error("Unexpected last_insert_rowid() result: step() returned false");
    }
    return static_cast<StudentId>(idq.columnInt(0));
  }
  throw std::runtime_error("Unexpected INSERT result: step() returned true");
}

std::vector<RosterEntry> SqliteRepository::rosterForClass(ClassId cls) {
  db::Statement sel{conn_, "SELECT id, full_name FROM students WHERE class_id = ? ORDER BY id;"};
  sel.bind(1, cls);
  std::vector<RosterEntry> roster;
  while (sel.step()) {
    roster.push_back({static_cast<StudentId>(sel.columnInt(0)), sel.columnText(1)});
  }
  return roster;
}

void SqliteRepository::runInTransaction(const std::function<void()>& work) {
  //   If work() throws, control leaves this function via the exception, tx's
  //   destructor runs WITHOUT commit() -> ROLLBACK, and the exception keeps
  //   propagating. That single line of RAII is the whole all-or-nothing guarantee.
  db::Transaction tx{conn_};
  work();       // the service's per-row loop runs here, on conn_
  tx.commit();  // reached only if work() did NOT throw
}

EntryId SqliteRepository::insertEntry(StudentId student, ClassId cls, std::string_view periodLabel,
                                      std::string_view notes, std::string_view submittedAtIso) {
  db::Statement ins{conn_,
                    "INSERT INTO teacher_entries(student_id, class_id, period, notes, "
                    "submitted_at) VALUES(?, ?, ?, ?, ?);"};
  ins.bind(1, student);
  ins.bind(2, cls);
  ins.bind(3, periodLabel);
  ins.bind(4, notes);
  ins.bind(5, submittedAtIso);
  if (!ins.step()) {
    db::Statement idq{conn_, "SELECT last_insert_rowid();"};
    if (!idq.step()) {
      throw std::runtime_error("Unexpected last_insert_rowid() result: step() returned false");
    }
    return static_cast<EntryId>(idq.columnInt(0));
  }
  throw std::runtime_error("Unexpected INSERT result: step() returned true");
}

void SqliteRepository::addAttendanceDay(EntryId entry, std::chrono::year_month_day day) {
  db::Statement ins{conn_, "INSERT INTO attendance_days(entry_id, day) VALUES(?, ?);"};
  const std::string iso = std::format("{:%F}", std::chrono::sys_days{day});
  ins.bind(1, entry);
  ins.bind(2, iso);
  if (!ins.step()) {
    return;  // success
  }
  throw std::runtime_error("Unexpected INSERT result: step() returned true");
}

void SqliteRepository::setTeachingDays(ClassId cls, std::string_view periodLabel,
                                       const std::set<std::chrono::year_month_day>& days) {
  db::Statement del{conn_, "DELETE FROM teaching_days WHERE class_id = ? AND period = ?;"};
  del.bind(1, cls);
  del.bind(2, periodLabel);
  if (!del.step()) {
    for (const auto& d : days) {
      db::Statement ins{conn_, "INSERT INTO teaching_days(class_id, period, day) VALUES(?, ?, ?);"};
      ins.bind(1, cls);
      ins.bind(2, periodLabel);
      const std::string iso = std::format("{:%F}", std::chrono::sys_days{d});
      ins.bind(3, iso);
      if (!ins.step()) {
        continue;  // success
      }
      throw std::runtime_error("Unexpected INSERT result: step() returned true");
    }
    return;  // success
  }
  throw std::runtime_error("Unexpected DELETE result: step() returned true");
}

std::set<std::chrono::year_month_day> SqliteRepository::teachingDaysFor(
    ClassId cls, std::string_view periodLabel) {
  db::Statement sel{conn_, "SELECT day FROM teaching_days WHERE class_id = ? AND period = ?;"};
  sel.bind(1, cls);
  sel.bind(2, periodLabel);
  std::set<std::chrono::year_month_day> result;
  while (sel.step()) {
    const std::string iso = sel.columnText(0);
    result.insert(parseIsoDay(iso));
  }
  return result;
}

std::vector<IRepository::CompiledEntry> SqliteRepository::entriesForPeriod(
    std::string_view periodLabel) {
  std::vector<CompiledEntry> result;

  // (1) The JOIN: read every entry row fully into owned values first, so no
  //     Statement is mid-step when we run the attendance queries below.
  db::Statement sel{conn_,
                    "SELECT e.id, e.student_id, s.full_name, s.year_of_study, e.class_id, "
                    "e.notes FROM teacher_entries e JOIN students s ON s.id = e.student_id "
                    "WHERE e.period = ?;"};
  sel.bind(1, periodLabel);
  while (sel.step()) {
    CompiledEntry entry;
    entry.id = sel.columnInt(0);
    entry.student = sel.columnInt(1);
    entry.studentName = sel.columnText(2);  // owned std::string, not a view
    entry.year = sel.columnInt(3);
    entry.cls = sel.columnInt(4);
    entry.notes = sel.columnText(5);  // we always store a (possibly empty) string, never NULL
    result.push_back(std::move(entry));
  }

  // (2) Attendance per entry -- the outer Statement has finished stepping.
  for (CompiledEntry& entry : result) {
    db::Statement days{conn_, "SELECT day FROM attendance_days WHERE entry_id = ?;"};
    days.bind(1, entry.id);
    while (days.step()) {
      const std::string iso = days.columnText(0);  // own it (lifetime!)
      entry.attended.insert(parseIsoDay(iso));
    }
  }

  return result;
}

}  // namespace academy
