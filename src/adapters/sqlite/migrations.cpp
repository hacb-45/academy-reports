#include "adapters/sqlite/migrations.h"

#include <string_view>
#include <vector>

#include "adapters/sqlite/connection.h"
#include "adapters/sqlite/statement.h"
#include "adapters/sqlite/transaction.h"

namespace academy::db {

namespace {

// One numbered schema change.
struct Migration {
  int version;
  std::string_view sql;
};

// The ordered schema history. To evolve the schema, APPEND a new entry -- never
// edit or renumber an existing one (already-deployed databases recorded it).
//
// NOTE (M5c): deliberately MINIMAL -- a single denormalized `students` table that
// carries class_id directly, matching the current IRepository surface. The spec's
// normalized model (classes / enrollments / subjects with foreign keys,
// teaching_days, teacher_entries, attendance_days) will arrive as LATER
// migrations {2}, {3}, ... as those features land.
const std::vector<Migration>& migrations() {
  static const std::vector<Migration> kMigrations = {
      {1,
       "CREATE TABLE students ("
       "  id            INTEGER PRIMARY KEY,"
       "  full_name     TEXT    NOT NULL,"
       "  year_of_study INTEGER NOT NULL,"
       "  class_id      INTEGER NOT NULL"
       ");"},
      {2,
       // A teacher submission header + its attended days (M5d-2b). Still
       // denormalized (period as text, no teacher/periods tables yet).
       "CREATE TABLE teacher_entries ("
       "  id           INTEGER PRIMARY KEY,"
       "  student_id   INTEGER NOT NULL,"
       "  class_id     INTEGER NOT NULL,"
       "  period       TEXT    NOT NULL,"  // 'YYYY-MM'
       "  notes        TEXT,"
       "  submitted_at TEXT    NOT NULL"   // ISO instant from the injected clock
       ");"
       "CREATE TABLE attendance_days ("
       "  entry_id INTEGER NOT NULL REFERENCES teacher_entries(id) ON DELETE CASCADE,"
       "  day      TEXT    NOT NULL,"  // 'YYYY-MM-DD'
       "  PRIMARY KEY (entry_id, day)"
       ");"},
      {3,
       // The teaching calendar: days a class met, per period (M6c). SUPERSEDED by
       // migration 4 (holidays + weekday rule); kept because migrations are
       // append-only, but no longer written or read.
       "CREATE TABLE teaching_days ("
       "  class_id INTEGER NOT NULL,"
       "  period   TEXT    NOT NULL,"  // 'YYYY-MM'
       "  day      TEXT    NOT NULL,"  // 'YYYY-MM-DD'
       "  PRIMARY KEY (class_id, period, day)"
       ");"},
      {4,
       // Academy-closed days per period. Class days are derived (weekdays minus
       // these), so we store only the exceptions.
       "CREATE TABLE holidays ("
       "  period TEXT NOT NULL,"  // 'YYYY-MM'
       "  day    TEXT NOT NULL,"  // 'YYYY-MM-DD'
       "  PRIMARY KEY (period, day)"
       ");"},
  };
  return kMigrations;
}

}  // namespace

void applyMigrations(Connection& conn) {
  // TODO: implement the migration runner. Sketch:
  //
  //  1. Ensure the ledger exists (safe to run every call -- IF NOT EXISTS):
  //       conn.exec("CREATE TABLE IF NOT EXISTS schema_migrations("
  //                 "  version INTEGER PRIMARY KEY,"
  //                 "  applied_at TEXT NOT NULL DEFAULT (datetime('now')));");
  //
  //  2. Read the highest version already applied (0 when the ledger is empty):
  //       Statement q{conn, "SELECT COALESCE(MAX(version), 0) FROM schema_migrations;"};
  //       q.step();
  //       const int current = q.columnInt(0);
  //
  //  3. For each m in migrations() with m.version > current, IN ORDER:
  //       Transaction tx{conn};              // one transaction per migration
  //       conn.exec(m.sql);                  // the schema change (may be multi-statement)
  //       Statement rec{conn, "INSERT INTO schema_migrations(version) VALUES(?);"};
  //       rec.bind(1, m.version);
  //       rec.step();                        // INSERT -> DONE
  //       tx.commit();                       // make it durable; otherwise it rolls back
  //
  //  Idempotent: on a second call, current == the latest version, so step 3 does
  //  nothing.
  conn.exec(
      "CREATE TABLE IF NOT EXISTS schema_migrations("
      "  version INTEGER PRIMARY KEY,"
      "  applied_at TEXT NOT NULL DEFAULT (datetime('now')));");

  Statement q{conn, "SELECT COALESCE(MAX(version), 0) FROM schema_migrations;"};
  if (!q.step()) {
    throw std::runtime_error("Failed to read current schema version");
  }

  const int current = q.columnInt(0);

  for (const auto& m : migrations()) {
    if (m.version > current) {
      Transaction tx{conn};
      conn.exec(m.sql);
      Statement rec{conn, "INSERT INTO schema_migrations(version) VALUES(?);"};
      rec.bind(1, m.version);
      (void)rec.step();
      tx.commit();
    }
  }
}

}  // namespace academy::db
