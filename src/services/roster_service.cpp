#include "services/roster_service.h"

#include <charconv>
#include <string>

#include "adapters/csv/csv.h"
#include "ports/logger.h"

namespace academy {

std::vector<ImportOutcome> RosterService::importRoster(std::string_view csvText) {
  const auto rows = csv::parseDocument(csvText);  // vector<vector<string>>
  std::vector<ImportOutcome> outcomes;

  repo_.runInTransaction([&] {                       // ONE atomic batch (FR-47)
    for (std::size_t i = 1; i < rows.size(); ++i) {  // i = 0 is the header
      const auto& row = rows[i];
      const std::size_t fileRow = i + 1;  // 1-based line (header = line 1)

      // skip genuinely blank lines (parseDocument yields a single "" field)
      if (row.empty() || (row.size() == 1 && row[0].empty())) continue;

      if (row.size() < 2) {
        outcomes.push_back(Rejected{fileRow, "expected columns: name, year_of_study"});
        continue;
      }

      const std::string& name = row[0];
      const std::string& yearField = row[1];

      // parse the year with std::from_chars (no exceptions, no locale):
      int year = 0;
      const char* begin = yearField.data();
      const char* end = begin + yearField.size();
      const auto [ptr, ec] = std::from_chars(begin, end, year);
      const bool parsedWhole = (ec == std::errc{} && ptr == end);
      if (!parsedWhole || year < 1 || year > 12) {
        outcomes.push_back(Rejected{fileRow, "year_of_study must be an integer 1..12"});
        continue;
      }

      // The class IS the year group: file each student under their own year
      // (class_id = year). duplicate check runs INSIDE the transaction, so a
      // repeat row in the SAME file is caught too (the earlier insert is visible):
      if (repo_.findStudent(name, year, /*class_id=*/year).has_value()) {
        outcomes.push_back(Rejected{fileRow, "duplicate (name, year) for this year"});
        continue;
      }

      const StudentId id = repo_.addStudent(name, year, /*class_id=*/year);  // the mutation
      outcomes.push_back(Accepted{id});
    }
  });

  // Report rejections to the admin via the injected logger (errors-as-data
  // AND a human-readable trail). e.g. for each Rejected, logger_.warn(describe(o)).
  for (const auto& outcome : outcomes) {
    if (std::holds_alternative<Rejected>(outcome)) {
      const auto& rejected = std::get<Rejected>(outcome);
      logger_.warn(describe(rejected));  // e.g. "row 5: duplicate (name, year) in this class"
    }
  }

  return outcomes;
}

}  // namespace academy
