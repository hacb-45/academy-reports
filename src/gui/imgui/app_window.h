#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/synchronized_app.h"
#include "services/compile_service.h"
#include "validation/import_outcome.h"

namespace academy::gui {

// All mutable UI state for the ImGui desktop app, held across frames. Owns the
// SynchronizedApp (constructed lazily once a data directory is chosen -- the
// facade is non-movable, so it lives behind a unique_ptr). The render function
// below is a pure function of this state plus user input each frame.
struct UiState {
  // --- Setup ---------------------------------------------------------------
  std::string dataDir;                    // chosen data directory (empty = none yet)
  std::unique_ptr<SynchronizedApp> app;   // null until a data dir is opened
  std::string setupStatus;                // last line shown in the Setup panel

  // --- Shared inputs (used by the action panels) ---------------------------
  int year = 10;                          // the year group, 5..12
  char period[8] = "2026-11";             // "YYYY-MM" (7 chars + NUL)

  // --- Roster --------------------------------------------------------------
  std::vector<ImportOutcome> rosterOutcomes;

  // --- Holidays ------------------------------------------------------------
  char holidays[512] = "";                // comma-separated ISO closed days

  // --- Submission ----------------------------------------------------------
  std::vector<ImportOutcome> submissionOutcomes;

  // --- Report preview ------------------------------------------------------
  std::optional<ReportModel> report;

  // --- Activity log (newest last) ------------------------------------------
  std::vector<std::string> log;
};

// Draw the whole UI for one frame. Called from the main loop between
// ImGui::NewFrame() and ImGui::Render().
void render(UiState& state);

}  // namespace academy::gui
