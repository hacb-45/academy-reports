#include "gui/imgui/app_window.h"

#include <charconv>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>

#include "imgui.h"
#include "portable-file-dialogs.h"

#include "domain/period.h"
#include "domain/teaching_calendar.h"

namespace academy::gui {

namespace {

// ---------------------------------------------------------------------------
// Small helpers (parsing / file I/O / platform), kept out of the render loop.
// ---------------------------------------------------------------------------

std::optional<std::string> readFile(const std::string& path) {
  std::ifstream in{path, std::ios::binary};
  if (!in) {
    return std::nullopt;
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

std::optional<Period> parsePeriod(std::string_view s) {
  if (s.size() != 7 || s[4] != '-') {
    return std::nullopt;
  }
  int year = 0;
  int month = 0;
  const auto ry = std::from_chars(s.data(), s.data() + 4, year);
  const auto rm = std::from_chars(s.data() + 5, s.data() + 7, month);
  if (ry.ec != std::errc{} || rm.ec != std::errc{} || month < 1 || month > 12) {
    return std::nullopt;
  }
  return Period{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)}};
}

std::optional<std::chrono::year_month_day> parseDay(std::string_view s) {
  if (s.size() != 10 || s[4] != '-' || s[7] != '-') {
    return std::nullopt;
  }
  int year = 0;
  int month = 0;
  int dayNum = 0;
  const auto ry = std::from_chars(s.data(), s.data() + 4, year);
  const auto rm = std::from_chars(s.data() + 5, s.data() + 7, month);
  const auto rd = std::from_chars(s.data() + 8, s.data() + 10, dayNum);
  if (ry.ec != std::errc{} || rm.ec != std::errc{} || rd.ec != std::errc{}) {
    return std::nullopt;
  }
  return std::chrono::year_month_day{std::chrono::year{year},
                                     std::chrono::month{static_cast<unsigned>(month)},
                                     std::chrono::day{static_cast<unsigned>(dayNum)}};
}

// Parse the comma-separated holiday text with the SAME rules the HTTP route uses
// (shape + domain validity via TeachingCalendar). On success fills `out`; on
// failure returns the offending token in `error`.
bool parseHolidays(Period period, std::string_view text,
                   std::set<std::chrono::year_month_day>& out, std::string& error) {
  TeachingCalendar calendar{period};
  std::size_t start = 0;
  while (start <= text.size()) {
    const std::size_t comma = text.find(',', start);
    const std::size_t end = (comma == std::string_view::npos) ? text.size() : comma;
    std::string_view token = text.substr(start, end - start);
    // Trim surrounding spaces so "2026-11-25, 2026-11-26" parses.
    while (!token.empty() && token.front() == ' ') {
      token.remove_prefix(1);
    }
    while (!token.empty() && token.back() == ' ') {
      token.remove_suffix(1);
    }
    if (!token.empty()) {
      const auto day = parseDay(token);
      if (!day || calendar.addDay(*day) != AddDayResult::Added) {
        error = std::string{token};
        return false;
      }
    }
    if (comma == std::string_view::npos) {
      break;
    }
    start = comma + 1;
  }
  out = calendar.days();
  return true;
}

void openInBrowser(const std::string& path) {
#if defined(_WIN32)
  const std::string cmd = "start \"\" \"" + path + "\"";
#elif defined(__APPLE__)
  const std::string cmd = "open \"" + path + "\"";
#else
  const std::string cmd = "xdg-open \"" + path + "\" >/dev/null 2>&1 &";
#endif
  (void)std::system(cmd.c_str());  // best-effort: a failed launch isn't fatal
}

std::vector<std::string> csvFilter() {
  return {"CSV files (*.csv)", "*.csv", "All files", "*"};
}

// ---------------------------------------------------------------------------
// Reusable widgets.
// ---------------------------------------------------------------------------

void drawOutcomes(const char* id, const std::vector<ImportOutcome>& outs) {
  if (outs.empty()) {
    return;
  }
  const OutcomeCounts c = tally(outs);
  ImGui::Text("accepted=%zu   warned=%zu   rejected=%zu", c.accepted, c.warned, c.rejected);

  const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                ImGuiTableFlags_ScrollY;
  if (ImGui::BeginTable(id, 2, flags, ImVec2(0.0F, 160.0F))) {
    ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 90.0F);
    ImGui::TableSetupColumn("Detail");
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();
    for (const auto& o : outs) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      if (std::holds_alternative<Accepted>(o)) {
        ImGui::TextColored(ImVec4(0.30F, 0.70F, 0.35F, 1.0F), "accepted");
      } else if (std::holds_alternative<Warned>(o)) {
        ImGui::TextColored(ImVec4(0.85F, 0.65F, 0.10F, 1.0F), "warned");
      } else {
        ImGui::TextColored(ImVec4(0.88F, 0.30F, 0.30F, 1.0F), "rejected");
      }
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(describe(o).c_str());
    }
    ImGui::EndTable();
  }
}

void legendSwatch(const char* label, ImU32 color) {
  const ImVec4 c = ImGui::ColorConvertU32ToFloat4(color);
  ImGui::ColorButton(label, c, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop,
                     ImVec2(14.0F, 14.0F));
  ImGui::SameLine();
  ImGui::TextUnformatted(label);
}

void drawGrid(const MonthGrid& grid) {
  static const char* kDow[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};

  const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit;
  if (ImGui::BeginTable("grid", 7, flags)) {
    for (const char* d : kDow) {
      ImGui::TableSetupColumn(d);
    }
    ImGui::TableHeadersRow();
    for (const auto& week : grid.weeks) {
      ImGui::TableNextRow();
      for (const auto& cell : week) {
        ImGui::TableNextColumn();
        ImU32 bg = IM_COL32(245, 245, 245, 255);  // padding (not in month)
        if (cell.inMonth) {
          switch (cell.status) {
            case DayStatus::Attended:
              bg = IM_COL32(200, 230, 201, 255);
              break;
            case DayStatus::Absent:
              bg = IM_COL32(255, 205, 210, 255);
              break;
            case DayStatus::OffCalendar:
              bg = IM_COL32(255, 249, 196, 255);
              break;
            case DayStatus::NoClass:
              bg = IM_COL32(255, 255, 255, 255);
              break;
          }
        }
        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, bg);
        if (cell.inMonth) {
          ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(25, 25, 25, 255));  // dark on pastel
          ImGui::Text("%2u", static_cast<unsigned>(cell.date.day()));
          ImGui::PopStyleColor();
        } else {
          ImGui::TextUnformatted(" ");
        }
      }
    }
    ImGui::EndTable();
  }

  ImGui::Spacing();
  legendSwatch("attended", IM_COL32(200, 230, 201, 255));
  ImGui::SameLine();
  legendSwatch("absent", IM_COL32(255, 205, 210, 255));
  ImGui::SameLine();
  legendSwatch("off-calendar", IM_COL32(255, 249, 196, 255));
  ImGui::SameLine();
  legendSwatch("no class", IM_COL32(255, 255, 255, 255));
}

// ---------------------------------------------------------------------------
// Panels. Each needs an opened app; callers guard on state.app.
// ---------------------------------------------------------------------------

void pushLog(UiState& s, const std::string& line) { s.log.push_back(line); }

std::string periodLabel(const UiState& s) { return std::string{s.period}; }

void setupPanel(UiState& s) {
  ImGui::TextWrapped(
      "Choose a data directory. It holds academy.db and the compiled reports. "
      "Opening it creates/migrates the database automatically.");
  ImGui::Spacing();

  if (ImGui::Button("Open data directory...")) {
    const std::string chosen = pfd::select_folder("Choose a data directory").result();
    if (!chosen.empty()) {
      try {
        const std::filesystem::path db = std::filesystem::path{chosen} / "academy.db";
        s.app = std::make_unique<SynchronizedApp>(db);
        s.dataDir = chosen;
        s.report.reset();
        s.rosterOutcomes.clear();
        s.submissionOutcomes.clear();
        s.setupStatus = "Opened " + chosen;
        pushLog(s, "opened data dir: " + chosen);
      } catch (const std::exception& ex) {
        s.setupStatus = std::string{"Failed to open: "} + ex.what();
        pushLog(s, s.setupStatus);
      }
    }
  }

  ImGui::SameLine();
  if (s.app) {
    ImGui::TextColored(ImVec4(0.30F, 0.70F, 0.35F, 1.0F), "data dir: %s", s.dataDir.c_str());
  } else {
    ImGui::TextColored(ImVec4(0.88F, 0.55F, 0.20F, 1.0F), "no data directory opened yet");
  }
  if (!s.setupStatus.empty()) {
    ImGui::TextUnformatted(s.setupStatus.c_str());
  }
}

void rosterPanel(UiState& s) {
  ImGui::TextWrapped(
      "Import a roster CSV (name,year_of_study). Each student is filed under "
      "their own year, so one combined file can cover every year.");
  ImGui::Spacing();

  if (ImGui::Button("Open roster CSV...")) {
    const auto files = pfd::open_file("Choose a roster CSV", "", csvFilter()).result();
    if (!files.empty()) {
      if (const auto csv = readFile(files.front())) {
        s.rosterOutcomes = s.app->importRoster(*csv);
        const OutcomeCounts c = tally(s.rosterOutcomes);
        pushLog(s, "import-roster: accepted=" + std::to_string(c.accepted) + " warned=" +
                       std::to_string(c.warned) + " rejected=" + std::to_string(c.rejected));
      } else {
        pushLog(s, "could not read file: " + files.front());
      }
    }
  }
  ImGui::Spacing();
  drawOutcomes("roster_outcomes", s.rosterOutcomes);
}

void holidaysPanel(UiState& s) {
  ImGui::TextWrapped(
      "Mark academy-closed days for the period above as comma-separated ISO dates "
      "(e.g. 2026-11-25, 2026-11-26). Weekends are already excluded. Applying "
      "REPLACES the whole set for that period.");
  ImGui::Spacing();

  ImGui::InputText("closed days", s.holidays, sizeof(s.holidays));
  if (ImGui::Button("Apply holidays")) {
    const auto period = parsePeriod(s.period);
    if (!period) {
      pushLog(s, "holidays: period must be YYYY-MM");
    } else {
      std::set<std::chrono::year_month_day> days;
      std::string error;
      if (!parseHolidays(*period, s.holidays, days, error)) {
        pushLog(s, "holidays: invalid date '" + error + "'");
      } else {
        s.app->setHolidays(*period, days);
        pushLog(s, "set " + std::to_string(days.size()) + " holiday(s) for " + periodLabel(s));
      }
    }
  }
}

void submissionPanel(UiState& s) {
  ImGui::TextWrapped(
      "Import a teacher's attendance grid (X = attended). Rows are matched against "
      "the roster of the Year set above, for the Period set above.");
  ImGui::Spacing();

  if (ImGui::Button("Open submission CSV...")) {
    const auto period = parsePeriod(s.period);
    if (!period) {
      pushLog(s, "submission: period must be YYYY-MM");
    } else {
      const auto files =
          pfd::open_file("Choose a submission CSV", "", csvFilter()).result();
      if (!files.empty()) {
        if (const auto csv = readFile(files.front())) {
          s.submissionOutcomes = s.app->importSubmission(s.year, *period, *csv);
          const OutcomeCounts c = tally(s.submissionOutcomes);
          pushLog(s, "import year " + std::to_string(s.year) + " " + periodLabel(s) +
                         ": accepted=" + std::to_string(c.accepted) + " warned=" +
                         std::to_string(c.warned) + " rejected=" + std::to_string(c.rejected));
        } else {
          pushLog(s, "could not read file: " + files.front());
        }
      }
    }
  }
  ImGui::Spacing();
  drawOutcomes("submission_outcomes", s.submissionOutcomes);
}

void reportPanel(UiState& s) {
  ImGui::TextWrapped(
      "Preview the report for the Period above as native month grids, or export "
      "it as an HTML file and open it in your browser.");
  ImGui::Spacing();

  if (ImGui::Button("Load preview")) {
    const auto period = parsePeriod(s.period);
    if (!period) {
      pushLog(s, "report: period must be YYYY-MM");
    } else {
      s.report = s.app->reportView(*period);
      pushLog(s, "loaded report preview for " + periodLabel(s) + " (" +
                     std::to_string(s.report->students.size()) + " student section(s))");
    }
  }
  ImGui::SameLine();
  if (ImGui::Button("Export HTML")) {
    const auto period = parsePeriod(s.period);
    if (!period) {
      pushLog(s, "report: period must be YYYY-MM");
    } else {
      const CompileResult result = s.app->compile(*period);
      if (!result.ok()) {
        pushLog(s, "compile refused for " + periodLabel(s));
      } else {
        try {
          const std::filesystem::path dir =
              std::filesystem::path{s.dataDir} / "reports" / periodLabel(s);
          std::filesystem::create_directories(dir);
          const std::filesystem::path file = dir / "report.html";
          std::ofstream out{file, std::ios::binary};
          out << result.html;
          out.close();
          pushLog(s, "exported " + file.string());
          openInBrowser(file.string());
        } catch (const std::exception& ex) {
          pushLog(s, std::string{"export failed: "} + ex.what());
        }
      }
    }
  }

  ImGui::Separator();
  if (!s.report) {
    ImGui::TextDisabled("No preview loaded. Click \"Load preview\".");
    return;
  }

  const ReportModel& m = *s.report;
  if (m.students.empty()) {
    ImGui::TextDisabled("No submissions for this period yet.");
  }
  for (std::size_t i = 0; i < m.students.size(); ++i) {
    const StudentReport& sr = m.students[i];
    ImGui::PushID(static_cast<int>(i));
    const std::string header = sr.name + "  (year " + std::to_string(sr.year) + ")";
    if (ImGui::CollapsingHeader(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
      ImGui::Text("Attended %u of %u class days", sr.grid.attendedCount, sr.grid.teachingCount);
      drawGrid(sr.grid);
      if (!sr.notes.empty()) {
        ImGui::TextWrapped("Notes: %s", sr.notes.c_str());
      }
    }
    ImGui::PopID();
  }

  if (!m.coverage.empty()) {
    ImGui::SeparatorText("Coverage");
    for (const auto& c : m.coverage) {
      ImGui::Text("year %d: %zu / %zu with entries", c.year, c.withEntries, c.enrolled);
    }
  }
}

}  // namespace

void render(UiState& state) {
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->WorkPos);
  ImGui::SetNextWindowSize(vp->WorkSize);
  const ImGuiWindowFlags winFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                    ImGuiWindowFlags_NoBringToFrontOnFocus;
  ImGui::Begin("Academy Reports", nullptr, winFlags);

  ImGui::TextUnformatted("Academy Monthly Report System");
  ImGui::Separator();

  // Shared inputs used by the action panels.
  ImGui::SetNextItemWidth(120.0F);
  if (ImGui::InputInt("Year (5-12)", &state.year)) {
    if (state.year < 5) {
      state.year = 5;
    }
    if (state.year > 12) {
      state.year = 12;
    }
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(120.0F);
  ImGui::InputText("Period (YYYY-MM)", state.period, sizeof(state.period));
  ImGui::Separator();

  const bool opened = static_cast<bool>(state.app);

  if (ImGui::BeginTabBar("tabs")) {
    if (ImGui::BeginTabItem("Setup")) {
      setupPanel(state);
      ImGui::EndTabItem();
    }
    // The action tabs need an opened data dir; they show a hint until then.
    if (ImGui::BeginTabItem("Roster")) {
      if (opened) {
        rosterPanel(state);
      } else {
        ImGui::TextDisabled("Open a data directory first (Setup tab).");
      }
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Holidays")) {
      if (opened) {
        holidaysPanel(state);
      } else {
        ImGui::TextDisabled("Open a data directory first (Setup tab).");
      }
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Submission")) {
      if (opened) {
        submissionPanel(state);
      } else {
        ImGui::TextDisabled("Open a data directory first (Setup tab).");
      }
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Report")) {
      if (opened) {
        reportPanel(state);
      } else {
        ImGui::TextDisabled("Open a data directory first (Setup tab).");
      }
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }

  // Activity log, always visible at the bottom.
  ImGui::SeparatorText("Activity log");
  if (ImGui::BeginChild("log", ImVec2(0.0F, 120.0F), ImGuiChildFlags_Borders)) {
    for (const auto& line : state.log) {
      ImGui::TextUnformatted(line.c_str());
    }
    if (!state.log.empty()) {
      ImGui::SetScrollHereY(1.0F);  // keep the newest line in view
    }
  }
  ImGui::EndChild();

  ImGui::End();
}

}  // namespace academy::gui
