#include "adapters/sqlite/connection.h"

#include <sqlite3.h>  // the real C header -- ONLY in this .cpp

#include <stdexcept>
#include <string>

namespace academy::db {

void Connection::Closer::operator()(sqlite3* db) const noexcept {
  sqlite3_close(db);  // safe to call on nullptr
}

Connection::Connection(const std::filesystem::path& file) {
  sqlite3* raw = nullptr;
  const std::string path = file.string();  // UTF-8; portable enough for now
  const int rc =
      sqlite3_open_v2(path.c_str(), &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
  if (rc != SQLITE_OK) {
    const std::string msg = sqlite3_errmsg(raw);  // grab the message BEFORE closing
    sqlite3_close(raw);                           // sqlite may allocate a handle even on failure
    throw std::runtime_error("sqlite open failed: " + msg);
  }
  db_.reset(raw);  // take ownership
}

// Defined here (sqlite3 complete) -- defaulting is correct: unique_ptr does the work.
Connection::~Connection() = default;
Connection::Connection(Connection&&) noexcept = default;
Connection& Connection::operator=(Connection&&) noexcept = default;

void Connection::exec(std::string_view sql) {
  char* errmsg = nullptr;
  const int rc = sqlite3_exec(handle(), std::string{sql}.c_str(), nullptr, nullptr, &errmsg);
  if (rc != SQLITE_OK) {
    const std::string msg = (errmsg != nullptr) ? errmsg : "unknown error";
    sqlite3_free(errmsg);  // sqlite allocated it; we must free it
    throw std::runtime_error("sqlite exec failed: " + msg);
  }
}

sqlite3* Connection::handle() const noexcept { return db_.get(); }

}  // namespace academy::db
