#include <filesystem>
#include <type_traits>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "adapters/sqlite/connection.h"

using academy::db::Connection;

// Compile-time contract: move-only.
static_assert(!std::is_copy_constructible_v<Connection>, "must not be copyable");
static_assert(std::is_move_constructible_v<Connection>, "must be movable");

TEST_CASE("opens an in-memory db and runs DDL/DML", "[db]") {
  Connection c{":memory:"};
  REQUIRE_NOTHROW(c.exec("CREATE TABLE t(id INTEGER PRIMARY KEY, name TEXT);"));
  REQUIRE_NOTHROW(c.exec("INSERT INTO t(name) VALUES('ana');"));
}

TEST_CASE("invalid SQL throws", "[db]") {
  Connection c{":memory:"};
  REQUIRE_THROWS(c.exec("THIS IS NOT SQL"));
}

TEST_CASE("move transfers the handle and empties the source", "[db]") {
  Connection a{":memory:"};
  a.exec("CREATE TABLE t(x);");
  Connection b{std::move(a)};
  REQUIRE(b.handle() != nullptr);
  REQUIRE(a.handle() == nullptr);  // moved-from: emptied
  REQUIRE_NOTHROW(b.exec("INSERT INTO t VALUES(1);"));
}

TEST_CASE("opens and creates a real file on disk", "[db]") {
  const auto path = std::filesystem::temp_directory_path() / "academy_conn_test.db";
  std::filesystem::remove(path);
  {
    Connection c{path};
    c.exec("CREATE TABLE t(x);");
  }  // destructor closes the handle here
  REQUIRE(std::filesystem::exists(path));
  std::filesystem::remove(path);
}
