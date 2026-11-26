#pragma once

#include <memory>
#include <string>
#include <string_view>

// Forward declaration: keep the C header <sqlite3.h> OUT of our public API, just
// like Connection does. Only statement.cpp sees the real, complete type.
struct sqlite3_stmt;

namespace academy::db {

class Connection;  // we prepare against a Connection, but don't own it

// RAII owner of a prepared statement (a compiled SQL query). Move-only: exactly
// one Statement owns a given sqlite3_stmt, finalized in the destructor.
//
// Typical read:
//     Statement sel{conn, "SELECT id, name FROM students WHERE year = ?;"};
//     sel.bind(1, 8);                 // 1-BASED parameter index
//     while (sel.step()) {            // step() == true -> a row is ready
//       int id = sel.columnInt(0);    // 0-BASED column index
//       std::string nm = sel.columnText(1);
//     }
class Statement {
 public:
  // Compile `sql` against `conn`. Throws std::runtime_error on a prepare error.
  Statement(Connection& conn, std::string_view sql);

  // Rule of 5 by incomplete type: declared here, DEFINED in the .cpp where
  // sqlite3_stmt is complete (unique_ptr's deleter needs the full type).
  ~Statement();
  Statement(Statement&&) noexcept;
  Statement& operator=(Statement&&) noexcept;
  Statement(const Statement&) = delete;             // a compiled stmt has one owner
  Statement& operator=(const Statement&) = delete;

  // Bind a value into a `?` placeholder. index is 1-BASED (SQLite convention).
  // Overloaded on the value type -- the compiler picks int vs text for you.
  void bind(int index, int value);
  void bind(int index, std::string_view text);

  // Execute / advance one step. Returns true when a result row is ready (read it
  // with the column accessors), false when the statement is finished. Throws on
  // an actual error. [[nodiscard]] -- ignoring the result means ignoring whether
  // you got a row.
  [[nodiscard]] bool step();

  // Read a column of the CURRENT row (only valid after step() returned true).
  // col is 0-BASED (SQLite convention).
  [[nodiscard]] int columnInt(int col) const;
  [[nodiscard]] std::string columnText(int col) const;

 private:
  // Custom deleter: unique_ptr calls this to finalize the statement.
  struct Finalizer {
    void operator()(sqlite3_stmt* s) const noexcept;  // defined in the .cpp
  };
  std::unique_ptr<sqlite3_stmt, Finalizer> stmt_;
};

}  // namespace academy::db
