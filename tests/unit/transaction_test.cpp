#include <cstdlib>
#include <stdexcept>
#include <string>

#include <sqlite3.h>

#include <catch2/catch_test_macros.hpp>

#include "adapters/sqlite/connection.h"
#include "adapters/sqlite/transaction.h"

using academy::db::Connection;
using academy::db::Transaction;

namespace {
// Count rows in a table using the raw handle. The callback is a CAPTURE-LESS
// lambda, which converts to a plain C function pointer -- exactly what the C API
// wants. (A capturing lambda would NOT convert, a nice thing to know.)
int countRows(Connection& c, const char* table) {
  int n = -1;
  const std::string sql = std::string("SELECT COUNT(*) FROM ") + table + ";";
  sqlite3_exec(
      c.handle(), sql.c_str(),
      [](void* out, int, char** vals, char**) -> int {
        *static_cast<int*>(out) = std::atoi(vals[0]);
        return 0;
      },
      &n, nullptr);
  return n;
}
}  // namespace

TEST_CASE("commit persists the changes", "[db]") {
  Connection c{":memory:"};
  c.exec("CREATE TABLE t(x);");
  {
    Transaction tx{c};
    c.exec("INSERT INTO t VALUES(1);");
    tx.commit();
  }
  REQUIRE(countRows(c, "t") == 1);
}

TEST_CASE("no commit -> rollback at scope exit", "[db]") {
  Connection c{":memory:"};
  c.exec("CREATE TABLE t(x);");
  {
    Transaction tx{c};
    c.exec("INSERT INTO t VALUES(1);");
    // no commit() -> the destructor rolls back
  }
  REQUIRE(countRows(c, "t") == 0);
}

TEST_CASE("exception unwinds the scope -> rollback (FR-47 all-or-nothing)", "[db]") {
  Connection c{":memory:"};
  c.exec("CREATE TABLE t(x);");
  try {
    Transaction tx{c};
    c.exec("INSERT INTO t VALUES(1);");
    throw std::runtime_error("boom");  // stack unwinds -> tx destructor runs -> rollback
  } catch (const std::exception&) {
    // swallowed in the test
  }
  REQUIRE(countRows(c, "t") == 0);  // the insert was undone
}
