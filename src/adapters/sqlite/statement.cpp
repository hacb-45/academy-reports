#include "adapters/sqlite/statement.h"

#include <sqlite3.h>  // the real C header -- ONLY in this .cpp

#include <stdexcept>
#include <string>

#include "adapters/sqlite/connection.h"

namespace academy::db {

void Statement::Finalizer::operator()(sqlite3_stmt* s) const noexcept {
  sqlite3_finalize(s);  // safe to call on nullptr
}

Statement::Statement(Connection& conn, std::string_view sql) {
  sqlite3_stmt* raw = nullptr;
  const int rc =
      sqlite3_prepare_v2(conn.handle(), sql.data(), static_cast<int>(sql.size()), &raw, nullptr);

  if (rc != SQLITE_OK) {
    throw std::runtime_error(std::string{"sqlite prepare failed: "} +
                             sqlite3_errmsg(conn.handle()));
  }
  stmt_.reset(raw);
}

// Defined here (sqlite3_stmt complete) -- defaulting is correct: unique_ptr works.
Statement::~Statement() = default;
Statement::Statement(Statement&&) noexcept = default;
Statement& Statement::operator=(Statement&&) noexcept = default;

void Statement::bind(int index, int value) {
  const int rc = sqlite3_bind_int(stmt_.get(), index, value);
  if (rc != SQLITE_OK) {
    throw std::runtime_error("sqlite bind(int) failed");
  }
}

void Statement::bind(int index, std::string_view text) {
  const int rc = sqlite3_bind_text(stmt_.get(), index, text.data(), static_cast<int>(text.size()),
                                   SQLITE_TRANSIENT);
  if (rc != SQLITE_OK) {
    throw std::runtime_error("sqlite bind(text) failed");
  }
}

bool Statement::step() {
  const int rc = sqlite3_step(stmt_.get());
  if (rc == SQLITE_ROW) {
    return true;  // a row is ready
  }
  if (rc == SQLITE_DONE) {
    return false;  // finished, no (more) rows
  }
  throw std::runtime_error("sqlite step failed");
}

int Statement::columnInt(int col) const { return sqlite3_column_int(stmt_.get(), col); }

std::string Statement::columnText(int col) const {
  const unsigned char* text = sqlite3_column_text(stmt_.get(), col);
  const int len = sqlite3_column_bytes(stmt_.get(), col);
  if (!text) {
    throw std::runtime_error("sqlite columnText returned NULL");
  }
  // sqlite3_column_text returns const unsigned char*; std::string has no ctor
  // from it, so this cast is the idiom with no portable alternative.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  return std::string(reinterpret_cast<const char*>(text), len);
}

}  // namespace academy::db
