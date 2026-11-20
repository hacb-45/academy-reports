#pragma once

#include <filesystem>
#include <memory>
#include <string_view>

// Forward declaration: we keep the C header <sqlite3.h> OUT of our public API,
// so code that includes us doesn't pull in all of SQLite. Only connection.cpp
// includes the real header.
struct sqlite3;

namespace academy::db {

// RAII owner of a SQLite database handle. Move-only: exactly one Connection
// owns a given handle, and the handle is closed in the destructor.
class Connection {
 public:
  // Open (or create) the database at `file`. Throws std::runtime_error on error.
  explicit Connection(const std::filesystem::path& file);

  // These are DECLARED here but DEFINED in the .cpp, where sqlite3 is a COMPLETE
  // type. Required because unique_ptr's destructor needs the full type, and
  // declaring the destructor means we must also declare the moves (Rule of 5).
  ~Connection();
  Connection(Connection&&) noexcept;
  Connection& operator=(Connection&&) noexcept;
  Connection(const Connection&) = delete;             // no copying a handle
  Connection& operator=(const Connection&) = delete;

  // Run SQL that returns no rows (CREATE/INSERT/UPDATE...). Throws on error.
  void exec(std::string_view sql);

  // The raw handle (for statements later). Null after a move.
  [[nodiscard]] sqlite3* handle() const noexcept;

 private:
  // Custom deleter: unique_ptr calls this to close the handle.
  struct Closer {
    void operator()(sqlite3* db) const noexcept;  // defined in the .cpp
  };
  std::unique_ptr<sqlite3, Closer> db_;
};

}  // namespace academy::db
