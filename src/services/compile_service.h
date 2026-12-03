#pragma once

#include <string>
#include <vector>

#include "domain/period.h"

namespace academy {

class IRepository;  // forward declaration -- we only hold a reference

// Result of compiling a period's report. Errors-as-data: a non-empty `errors`
// means compilation REFUSED and `html` is empty; ok() == true means `html` holds
// the report. (The old FR-56 "no teaching calendar" refusal is retired -- class
// days are the month's weekdays, so a calendar can never be missing.)
struct CompileResult {
  std::string html;
  std::vector<std::string> errors;

  [[nodiscard]] bool ok() const { return errors.empty(); }
};

// Reads the persisted entries + calendars for a period and assembles the HTML
// report. Depends only on the IRepository port -- testable against the fake.
class CompileService {
 public:
  explicit CompileService(IRepository& repo) : repo_{repo} {}

  [[nodiscard]] CompileResult compile(Period period);

 private:
  IRepository& repo_;
};

}  // namespace academy
