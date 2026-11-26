#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "adapters/sqlite/connection.h"
#include "adapters/sqlite/statement.h"

using academy::db::Connection;
using academy::db::Statement;

TEST_CASE("bind + step round-trips a row (prepare/bind/step/column)", "[db]") {
  Connection c{":memory:"};
  c.exec("CREATE TABLE students(id INTEGER, name TEXT, year INTEGER);");

  Statement ins{c, "INSERT INTO students(id, name, year) VALUES(?, ?, ?);"};
  ins.bind(1, 7);                               // 1-based parameter index
  ins.bind(2, std::string_view{"Ana Ribeiro"});
  ins.bind(3, 8);
  REQUIRE_FALSE(ins.step());                    // INSERT yields no rows -> DONE -> false

  Statement sel{c, "SELECT id, name, year FROM students;"};
  REQUIRE(sel.step());                          // one row ready
  REQUIRE(sel.columnInt(0) == 7);               // 0-based column index
  REQUIRE(sel.columnText(1) == "Ana Ribeiro");
  REQUIRE(sel.columnInt(2) == 8);
  REQUIRE_FALSE(sel.step());                    // no more rows
}

TEST_CASE("step iterates every row (the step loop)", "[db]") {
  Connection c{":memory:"};
  c.exec("CREATE TABLE t(n INTEGER);");
  c.exec("INSERT INTO t VALUES(1),(2),(3);");

  Statement sel{c, "SELECT n FROM t ORDER BY n;"};
  int sum = 0;
  int rows = 0;
  while (sel.step()) {
    sum += sel.columnInt(0);
    ++rows;
  }
  REQUIRE(rows == 3);
  REQUIRE(sum == 6);
}

TEST_CASE("bound text with an embedded quote survives (no injection)", "[db]") {
  Connection c{":memory:"};
  c.exec("CREATE TABLE t(name TEXT);");

  Statement ins{c, "INSERT INTO t(name) VALUES(?);"};
  ins.bind(1, std::string_view{"O'Brien, \"Jr\""});  // quotes that would break pasted SQL
  REQUIRE_FALSE(ins.step());

  Statement sel{c, "SELECT name FROM t;"};
  REQUIRE(sel.step());
  REQUIRE(sel.columnText(0) == "O'Brien, \"Jr\"");
}

TEST_CASE("Statement is move-only", "[db]") {
  STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<Statement>);
  STATIC_REQUIRE(std::is_move_constructible_v<Statement>);

  Connection c{":memory:"};
  c.exec("CREATE TABLE t(n INTEGER);");
  c.exec("INSERT INTO t VALUES(42);");

  Statement a{c, "SELECT n FROM t;"};
  Statement b{std::move(a)};          // move-construct: b now owns the stmt
  REQUIRE(b.step());
  REQUIRE(b.columnInt(0) == 42);
}
