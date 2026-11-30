#pragma once

#include <string>
#include <string_view>

#include "render/month_grid.h"

namespace academy {

// Escape text for safe inclusion in HTML (FR-53/GR-05). Turns &, <, >, ", '
// into their entities so untrusted teacher input renders as inert TEXT, never
// as markup. Every untrusted field passes through here before it reaches HTML.
[[nodiscard]] std::string escapeHtml(std::string_view text);

// Render a month grid as an HTML <table> (weeks as rows), followed by the
// attended/expected tally line. Pure string-building; no escaping needed (the
// only data is day numbers and fixed class names).
[[nodiscard]] std::string renderMonthGrid(const MonthGrid& grid);

// Render a teacher's notes block. BOTH the teacher name and the notes text are
// escaped -- they are untrusted.
[[nodiscard]] std::string renderNotes(std::string_view teacherName, std::string_view notes);

}  // namespace academy
