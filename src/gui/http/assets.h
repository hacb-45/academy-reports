#pragma once

#include <string_view>

namespace academy::gui {

// The admin dashboard: a single self-contained HTML page (CSS + vanilla JS)
// compiled into the binary (GR-06 -- no external asset files at runtime). It
// drives the whole monthly cycle against the /api/* endpoints via fetch().
[[nodiscard]] std::string_view dashboardHtml();

}  // namespace academy::gui
