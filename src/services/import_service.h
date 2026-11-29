#pragma once

#include <string_view>
#include <vector>

#include "domain/period.h"     // Period (M1)
#include "ports/repository.h"  // IRepository, ClassId, ImportOutcome

namespace academy {

class ILogger;  // forward declarations -- we only hold references
class IClock;

// Validates teacher submission CSVs against the roster and the reporting period.
// This is the DRY-RUN / validation pass: it reads the roster and writes nothing.
// Persisting the accepted entries (teacher_entries / attendance_days, with an
// injected clock for submitted_at) is the next bite (M5d-2b).
//
// Teacher-facing CSV columns (FR-30):
//   student_name, year_of_study, attended_days, notes
// where attended_days is a ';'-separated list of ISO dates (CSV-03), e.g.
//   Ana Ribeiro,8,2026-11-03;2026-11-05,"Great progress"
class ImportService {
 public:
  ImportService(IRepository& repo, IClock& clock, ILogger& logger)
      : repo_{repo}, clock_{clock}, logger_{logger} {}

  // One ImportOutcome per data row (header skipped), combining name matching and
  // date validation by precedence: a blocker -> Rejected; else a warning (fuzzy
  // name match, or notes over the length cap) -> Warned; else Accepted.
  // Reads only -- the dry-run / validation pass.
  [[nodiscard]] std::vector<ImportOutcome> validate(ClassId cls, Period period,
                                                    std::string_view csvText);

  // Same validation, but PERSISTS every Accepted/Warned row (entry header +
  // attended days) inside one transaction (FR-47). submitted_at comes from the
  // injected clock. Returns the same per-row report as validate().
  [[nodiscard]] std::vector<ImportOutcome> import(ClassId cls, Period period,
                                                  std::string_view csvText);

 private:
  IRepository& repo_;
  IClock& clock_;
  ILogger& logger_;
};

}  // namespace academy
