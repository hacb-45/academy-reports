#pragma once

#include <string_view>
#include <vector>

#include "ports/repository.h"  // IRepository, ClassId, ImportOutcome, StudentId

namespace academy {

class ILogger;  // forward declaration -- we only hold a reference

// Registers students into the roster from a CSV.
//
// Depends only on PORTS (IRepository, ILogger), injected at construction -- no
// knowledge of SQLite. Production passes a SqliteRepository + ConsoleLogger;
// tests pass the in-memory fakes. This is the "fat core, thin adapters" seam:
// all the policy lives here, testable with no database.
class RosterService {
 public:
  RosterService(IRepository& repo, ILogger& logger) : repo_{repo}, logger_{logger} {}

  // Import a roster CSV. The first row is a header and is skipped. Each student
  // is filed under their OWN year of study (the class = the year group: there is
  // no separate class id to pass). Returns ONE ImportOutcome per data row, in
  // file order:
  //   - too few columns / unparsable or out-of-range year -> Rejected
  //   - (name, year) already registered for that year      -> Rejected (FR-11)
  //   - otherwise                                          -> Accepted{new id}
  //
  // Expected validation failures are DATA (Rejected), not exceptions. Only an
  // actual storage error throws -- and then the whole batch rolls back (FR-47),
  // because the per-row loop runs inside repo.runInTransaction.
  [[nodiscard]] std::vector<ImportOutcome> importRoster(std::string_view csvText);

 private:
  IRepository& repo_;
  ILogger& logger_;
};

}  // namespace academy
