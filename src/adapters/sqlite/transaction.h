#pragma once

namespace academy::db {

class Connection;  // forward declaration -- we only hold a reference

// Scoped transaction guard. BEGIN on construction; on destruction it ROLLS BACK
// unless commit() was called. Non-copyable AND non-movable, like std::lock_guard:
// its whole purpose is tied to exactly one scope.
class Transaction {
 public:
  explicit Transaction(Connection& conn);
  ~Transaction();

  void commit();  // COMMIT now; after this the destructor does nothing

  Transaction(const Transaction&) = delete;
  Transaction& operator=(const Transaction&) = delete;
  Transaction(Transaction&&) = delete;
  Transaction& operator=(Transaction&&) = delete;

 private:
  Connection& conn_;          // not owned -- the caller owns the connection
  bool committed_ = false;
};

}  // namespace academy::db
