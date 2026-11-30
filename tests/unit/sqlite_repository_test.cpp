#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "adapters/sqlite/connection.h"
#include "adapters/sqlite/migrations.h"
#include "adapters/sqlite/sqlite_repository.h"
#include "adapters/sqlite/statement.h"
#include "adapters/sqlite/transaction.h"
#include "ports/repository.h"

using academy::ClassId;
using academy::IRepository;
using academy::SqliteRepository;
using academy::db::Connection;
using academy::db::Statement;
using academy::db::Transaction;

TEST_CASE("applyMigrations creates the schema and is idempotent (FR-01)", "[db]") {
  Connection c{":memory:"};

  applyMigrations(c);
  applyMigrations(c);  // second run must be a NO-OP, not "table already exists"

  // The ledger records each migration exactly once (v1, v2, v3).
  Statement count{c, "SELECT COUNT(*) FROM schema_migrations;"};
  REQUIRE(count.step());
  REQUIRE(count.columnInt(0) == 3);

  // The students table exists and accepts an insert (schema actually applied).
  c.exec("INSERT INTO students(full_name, year_of_study, class_id) VALUES('x', 8, 1);");
}

TEST_CASE("SqliteRepository round-trips a student through the port", "[db]") {
  Connection c{":memory:"};
  applyMigrations(c);
  SqliteRepository repo{c};
  IRepository& port = repo;  // used polymorphically, like a service would

  const ClassId maths8 = 1;
  const auto id = port.addStudent("Ana Ribeiro", 8, maths8);

  REQUIRE(id > 0);  // a real auto-assigned rowid
  REQUIRE(port.findStudent("Ana Ribeiro", 8, maths8) == id);
  REQUIRE_FALSE(port.findStudent("Nobody Here", 8, maths8).has_value());
}

TEST_CASE("duplicate detection is per class (FR-11/FR-12) at the SQL layer", "[db]") {
  Connection c{":memory:"};
  applyMigrations(c);
  SqliteRepository repo{c};

  const ClassId maths8 = 1;
  const ClassId maths9 = 2;
  const auto a = repo.addStudent("Ana Ribeiro", 8, maths8);
  const auto b = repo.addStudent("Ana Ribeiro", 9, maths9);

  REQUIRE(a != b);                                            // distinct students
  REQUIRE(repo.findStudent("Ana Ribeiro", 8, maths8).has_value());
  REQUIRE_FALSE(repo.findStudent("Ana Ribeiro", 8, maths9).has_value());  // wrong class
}

TEST_CASE("rosterForClass returns only that class", "[db]") {
  Connection c{":memory:"};
  applyMigrations(c);
  SqliteRepository repo{c};

  const ClassId maths8 = 1;
  repo.addStudent("Ana Ribeiro", 8, maths8);
  repo.addStudent("Miguel Costa", 8, maths8);
  repo.addStudent("Someone Else", 9, 2);  // different class

  const auto roster = repo.rosterForClass(maths8);
  REQUIRE(roster.size() == 2);
}

TEST_CASE("teaching days round-trip and replace atomically (FR-20)", "[db]") {
  Connection c{":memory:"};
  applyMigrations(c);
  SqliteRepository repo{c};
  academy::IRepository& port = repo;
  const academy::ClassId maths8 = 1;

  const auto ymd = [](int y, unsigned m, unsigned d) {
    return std::chrono::year_month_day{std::chrono::year{y}, std::chrono::month{m},
                                       std::chrono::day{d}};
  };

  port.setTeachingDays(maths8, "2026-11", {ymd(2026, 11, 3), ymd(2026, 11, 5)});
  REQUIRE(port.teachingDaysFor(maths8, "2026-11") ==
          std::set<std::chrono::year_month_day>{ymd(2026, 11, 3), ymd(2026, 11, 5)});

  // Replace (not append): the old set is gone.
  port.setTeachingDays(maths8, "2026-11", {ymd(2026, 11, 10)});
  REQUIRE(port.teachingDaysFor(maths8, "2026-11") ==
          std::set<std::chrono::year_month_day>{ymd(2026, 11, 10)});

  // Isolation: a different period / class is untouched and empty.
  REQUIRE(port.teachingDaysFor(maths8, "2026-12").empty());
  REQUIRE(port.teachingDaysFor(2, "2026-11").empty());
}

TEST_CASE("entriesForPeriod joins entry + student + attendance (read model)", "[db]") {
  Connection c{":memory:"};
  applyMigrations(c);
  SqliteRepository repo{c};
  const academy::ClassId maths8 = 1;

  const auto ymd = [](int y, unsigned m, unsigned d) {
    return std::chrono::year_month_day{std::chrono::year{y}, std::chrono::month{m},
                                       std::chrono::day{d}};
  };

  const auto s = repo.addStudent("Ana Ribeiro", 8, maths8);
  const auto e = repo.insertEntry(s, maths8, "2026-11", "Great progress", "2026-11-28T09:00:00Z");
  repo.addAttendanceDay(e, ymd(2026, 11, 3));
  repo.addAttendanceDay(e, ymd(2026, 11, 5));

  const auto rows = repo.entriesForPeriod("2026-11");
  REQUIRE(rows.size() == 1);
  REQUIRE(rows[0].student == s);
  REQUIRE(rows[0].studentName == "Ana Ribeiro");
  REQUIRE(rows[0].year == 8);
  REQUIRE(rows[0].cls == maths8);
  REQUIRE(rows[0].notes == "Great progress");
  REQUIRE(rows[0].attended ==
          std::set<std::chrono::year_month_day>{ymd(2026, 11, 3), ymd(2026, 11, 5)});

  REQUIRE(repo.entriesForPeriod("2026-12").empty());
}

TEST_CASE("repository writes obey the caller's transaction (the seam)", "[db]") {
  Connection c{":memory:"};
  applyMigrations(c);
  SqliteRepository repo{c};
  const ClassId maths8 = 1;

  {
    Transaction tx{c};
    repo.addStudent("Rolled Back", 8, maths8);
    // no tx.commit() -> the destructor rolls back
  }

  // The insert was undone because the service's transaction wrapped it.
  REQUIRE_FALSE(repo.findStudent("Rolled Back", 8, maths8).has_value());
}
