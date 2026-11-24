#include "adapters/sqlite/transaction.h"

#include "adapters/sqlite/connection.h"

namespace academy::db {

Transaction::Transaction(Connection& conn) : conn_{conn} {
  // TODO: begin the transaction: conn_.exec("BEGIN;");
  conn_.exec("BEGIN;");
}

Transaction::~Transaction() {
  // TODO: if commit() was NOT called, roll back.
  //  A destructor MUST NOT let an exception escape (it may run during stack
  //  unwinding, and a second exception then -> std::terminate). exec() CAN throw,
  //  so you MUST swallow it here:
  //
  //   if (!committed_) {
  //     try {
  //       conn_.exec("ROLLBACK;");
  //     } catch (...) {
  //       // nothing safe to do in a destructor; swallow it
  //     }
  //   }
  if (!committed_) {
    try {
      conn_.exec("ROLLBACK;");
    } catch (...) {  // NOLINT(bugprone-empty-catch) -- a destructor must never throw
      // nothing safe to do in a destructor; swallow it
    }
  }
}

void Transaction::commit() {
  // TODO: conn_.exec("COMMIT;");
  //       committed_ = true;
  conn_.exec("COMMIT;");
  committed_ = true;
}

}  // namespace academy::db
