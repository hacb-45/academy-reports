#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "adapters/sqlite/connection.h"
#include "adapters/sqlite/statement.h"
#include "cli/cli.h"

namespace fs = std::filesystem;
using academy::db::Connection;
using academy::db::Statement;

namespace {

int run(std::vector<std::string_view> args) { return academy::cli::runCli(args); }

// A clean, unique data directory per test.
fs::path freshDir(std::string_view name) {
  const fs::path dir = fs::temp_directory_path() / ("academy_cli_" + std::string{name});
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

void writeFile(const fs::path& path, std::string_view content) {
  std::ofstream out(path, std::ios::binary);
  out << content;
}

// COUNT(*) of a table in the given database file.
int countRows(const fs::path& db, const char* table) {
  Connection c{db};
  Statement s{c, std::string{"SELECT COUNT(*) FROM "} + table + ";"};
  REQUIRE(s.step());
  return s.columnInt(0);
}

}  // namespace

TEST_CASE("no command is a usage error (exit 3)", "[cli]") {
  REQUIRE(run({}) == 3);
}

TEST_CASE("--help succeeds (exit 0)", "[cli]") {
  REQUIRE(run({"--help"}) == 0);
}

TEST_CASE("an unknown command is a usage error (exit 3)", "[cli]") {
  REQUIRE(run({"wibble"}) == 3);
}

TEST_CASE("init creates and migrates the database (exit 0)", "[cli]") {
  const fs::path dir = freshDir("init");
  const std::string d = dir.string();

  REQUIRE(run({"init", "--data-dir", d}) == 0);
  REQUIRE(fs::exists(dir / "academy.db"));
  REQUIRE(countRows(dir / "academy.db", "students") == 0);  // schema applied, empty
}

TEST_CASE("import-roster registers students (exit 0) and persists them", "[cli]") {
  const fs::path dir = freshDir("roster_ok");
  const std::string d = dir.string();
  const fs::path csv = dir / "roster.csv";
  const std::string file = csv.string();
  writeFile(csv, "name,year_of_study\r\nAna Ribeiro,8\r\nMiguel Costa,8\r\n");

  REQUIRE(run({"init", "--data-dir", d}) == 0);
  REQUIRE(run({"import-roster", file, "--data-dir", d}) == 0);
  REQUIRE(countRows(dir / "academy.db", "students") == 2);
}

TEST_CASE("a rejected roster row yields a validation failure (exit 1)", "[cli]") {
  const fs::path dir = freshDir("roster_dup");
  const std::string d = dir.string();
  const fs::path csv = dir / "roster.csv";
  const std::string file = csv.string();
  writeFile(csv, "name,year_of_study\r\nAna Ribeiro,8\r\nAna Ribeiro,8\r\n");  // duplicate

  REQUIRE(run({"init", "--data-dir", d}) == 0);
  REQUIRE(run({"import-roster", file, "--data-dir", d}) == 1);
}

TEST_CASE("a missing file is a runtime error (exit 2)", "[cli]") {
  const fs::path dir = freshDir("missing");
  const std::string d = dir.string();

  REQUIRE(run({"init", "--data-dir", d}) == 0);
  REQUIRE(run({"import-roster", "/no/such/file.csv", "--data-dir", d}) == 2);
}

TEST_CASE("a missing required option is a usage error (exit 3)", "[cli]") {
  const fs::path dir = freshDir("noyear");
  const std::string d = dir.string();
  const fs::path csv = dir / "sub.csv";
  const std::string file = csv.string();
  writeFile(csv, "Turma,student_name,3,notes\r\nA,Ana Ribeiro,X,ok\r\n");

  REQUIRE(run({"init", "--data-dir", d}) == 0);
  REQUIRE(run({"import", file, "--period", "2026-11", "--data-dir", d}) == 3);  // no --year
}

TEST_CASE("import persists entries (exit 0); --dry-run does not", "[cli]") {
  const fs::path dir = freshDir("import");
  const std::string d = dir.string();
  const fs::path roster = dir / "roster.csv";
  const fs::path sub = dir / "sub.csv";
  const std::string rosterFile = roster.string();
  const std::string subFile = sub.string();
  writeFile(roster, "name,year_of_study\r\nAna Ribeiro,8\r\n");
  writeFile(sub, "Turma,student_name,3,5,notes\r\nA,Ana Ribeiro,X,X,Good\r\n");

  REQUIRE(run({"init", "--data-dir", d}) == 0);
  REQUIRE(run({"import-roster", rosterFile, "--data-dir", d}) == 0);

  // dry-run validates but writes nothing
  REQUIRE(run({"import", subFile, "--year", "8", "--period", "2026-11", "--dry-run",
               "--data-dir", d}) == 0);
  REQUIRE(countRows(dir / "academy.db", "teacher_entries") == 0);

  // real import persists the entry + its two days
  REQUIRE(run({"import", subFile, "--year", "8", "--period", "2026-11", "--data-dir", d}) == 0);
  REQUIRE(countRows(dir / "academy.db", "teacher_entries") == 1);
  REQUIRE(countRows(dir / "academy.db", "attendance_days") == 2);
}

TEST_CASE("compile without --period is a usage error (exit 3)", "[cli]") {
  const fs::path dir = freshDir("compile_usage");
  const std::string d = dir.string();
  REQUIRE(run({"init", "--data-dir", d}) == 0);
  REQUIRE(run({"compile", "--data-dir", d}) == 3);
}

TEST_CASE("compile needs no calendar: it completes with just roster + import (exit 0)", "[cli]") {
  const fs::path dir = freshDir("compile_nocal");
  const std::string d = dir.string();
  const fs::path roster = dir / "roster.csv";
  const fs::path sub = dir / "sub.csv";
  const std::string rosterFile = roster.string();
  const std::string subFile = sub.string();
  writeFile(roster, "name,year_of_study\r\nAna Ribeiro,8\r\n");
  writeFile(sub, "Turma,student_name,3,notes\r\nA,Ana Ribeiro,X,ok\r\n");

  REQUIRE(run({"init", "--data-dir", d}) == 0);
  REQUIRE(run({"import-roster", rosterFile, "--data-dir", d}) == 0);
  REQUIRE(run({"import", subFile, "--year", "8", "--period", "2026-11", "--data-dir", d}) == 0);

  // No set-holidays needed: class days are the month's weekdays -> compile works.
  REQUIRE(run({"compile", "--period", "2026-11", "--data-dir", d}) == 0);
  REQUIRE(fs::exists(dir / "reports" / "2026-11" / "report.html"));
}

TEST_CASE("set-holidays then compile completes the full cycle (exit 0)", "[cli]") {
  const fs::path dir = freshDir("full_cycle");
  const std::string d = dir.string();
  const fs::path roster = dir / "roster.csv";
  const fs::path sub = dir / "sub.csv";
  const std::string rosterFile = roster.string();
  const std::string subFile = sub.string();
  writeFile(roster, "name,year_of_study\r\nAna Ribeiro,8\r\n");
  writeFile(sub, "Turma,student_name,3,5,notes\r\nA,Ana Ribeiro,X,X,ok\r\n");

  REQUIRE(run({"init", "--data-dir", d}) == 0);
  REQUIRE(run({"import-roster", rosterFile, "--data-dir", d}) == 0);
  REQUIRE(run({"import", subFile, "--year", "8", "--period", "2026-11", "--data-dir", d}) == 0);
  REQUIRE(run({"set-holidays", "--period", "2026-11", "--days", "2026-11-11", "--data-dir", d}) == 0);
  REQUIRE(run({"compile", "--period", "2026-11", "--data-dir", d}) == 0);
  REQUIRE(fs::exists(dir / "reports" / "2026-11" / "report.html"));
}

TEST_CASE("set-holidays with no --days is accepted (all weekdays are class days)", "[cli]") {
  const fs::path dir = freshDir("emptyholidays");
  const std::string d = dir.string();
  REQUIRE(run({"init", "--data-dir", d}) == 0);
  REQUIRE(run({"set-holidays", "--period", "2026-11", "--data-dir", d}) == 0);
}

TEST_CASE("set-holidays rejects an invalid day (exit 3)", "[cli]") {
  const fs::path dir = freshDir("badcal");
  const std::string d = dir.string();
  REQUIRE(run({"init", "--data-dir", d}) == 0);
  // 2026-11-31 is not a real date -> TeachingCalendar refuses -> usage error
  REQUIRE(run({"set-holidays", "--period", "2026-11", "--days", "2026-11-31",
               "--data-dir", d}) == 3);
}
