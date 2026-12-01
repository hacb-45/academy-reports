#include "gui/http/server.h"

#include <charconv>
#include <chrono>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "app/synchronized_app.h"
#include "domain/period.h"
#include "domain/teaching_calendar.h"
#include "gui/http/assets.h"
#include "services/compile_service.h"
#include "validation/import_outcome.h"

namespace academy::gui {

namespace {

// A summary line + a reason for every row that didn't cleanly accept, so the UI
// (and curl) show WHY rows were rejected/warned, not just a count.
std::string summarize(const std::vector<ImportOutcome>& outcomes) {
  const OutcomeCounts c = tally(outcomes);
  std::string body = "accepted=" + std::to_string(c.accepted) + " warned=" +
                     std::to_string(c.warned) + " rejected=" + std::to_string(c.rejected);
  for (const auto& o : outcomes) {
    if (!std::holds_alternative<Accepted>(o)) {
      body += "\n  " + describe(o);
    }
  }
  return body;
}

// Parse a ?class=N value. nullopt on anything that isn't a whole integer.
std::optional<ClassId> parseClassParam(std::string_view s) {
  int value = 0;
  const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
  if (ec != std::errc{} || ptr != s.data() + s.size()) {
    return std::nullopt;
  }
  return value;
}

// Parse a "YYYY-MM-DD" value into a date. Shape-checked; the value may still be
// an impossible date (e.g. 2026-11-31) -- TeachingCalendar::addDay rejects those.
std::optional<std::chrono::year_month_day> parseDayParam(std::string_view s) {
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

// Parse a "YYYY-MM" query/path value into a Period. nullopt (not an exception)
// on a malformed value, so a route can turn it into a 400 rather than a 500.
std::optional<Period> parsePeriodParam(std::string_view s) {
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

}  // namespace

HttpServer::HttpServer(SynchronizedApp& app) : app_{app} { registerRoutes(); }

int HttpServer::bind(int port) {
  if (port == 0) {
    const int chosen = server_.bind_to_any_port("127.0.0.1");  // localhost only
    if (chosen < 0) {
      throw std::runtime_error("bind to 127.0.0.1 failed");
    }
    return chosen;
  }
  if (!server_.bind_to_port("127.0.0.1", port)) {
    throw std::runtime_error("bind to 127.0.0.1:" + std::to_string(port) + " failed");
  }
  return port;
}

void HttpServer::listen() {
  if (!server_.listen_after_bind()) {
    throw std::runtime_error("HTTP serve failed");
  }
}

void HttpServer::stop() { server_.stop(); }

void HttpServer::waitUntilReady() { server_.wait_until_ready(); }

void HttpServer::registerRoutes() {
  // Health check (provided) -- lets tests/clients confirm the server is up.
  server_.Get("/healthz", [](const httplib::Request&, httplib::Response& res) {
    res.set_content("ok", "text/plain");
  });

  // GET /  -> the admin dashboard (single-page UI compiled into the binary).
  server_.Get("/", [](const httplib::Request&, httplib::Response& res) {
    const std::string_view page = dashboardHtml();
    res.set_content(page.data(), page.size(), "text/html");
  });

  // POST /api/calendar?class=N&period=YYYY-MM   body = comma-separated ISO days.
  server_.Post("/api/calendar", [this](const httplib::Request& req, httplib::Response& res) {
    const auto cls = parseClassParam(req.get_param_value("class"));
    const auto period = parsePeriodParam(req.get_param_value("period"));
    if (!cls || !period) {
      res.status = 400;
      res.set_content("need ?class=N&period=YYYY-MM", "text/plain");
      return;
    }

    // Validate the comma-separated days through the domain type (FR-21 rules).
    TeachingCalendar calendar{*period};
    const std::string_view body = req.body;
    std::size_t start = 0;
    while (start <= body.size()) {
      const std::size_t comma = body.find(',', start);
      const std::size_t end = (comma == std::string_view::npos) ? body.size() : comma;
      const std::string_view token = body.substr(start, end - start);
      if (!token.empty()) {
        const auto day = parseDayParam(token);
        if (!day || calendar.addDay(*day) != AddDayResult::Added) {
          res.status = 400;
          res.set_content("invalid teaching day: " + std::string{token}, "text/plain");
          return;
        }
      }
      if (comma == std::string_view::npos) {
        break;
      }
      start = comma + 1;
    }

    app_.setCalendar(*cls, *period, calendar.days());  // app_ locks internally
    res.status = 200;
    res.set_content("ok", "text/plain");
  });

  // POST /api/submission?class=N&period=YYYY-MM   body = submission CSV.
  server_.Post("/api/submission", [this](const httplib::Request& req, httplib::Response& res) {
    const auto cls = parseClassParam(req.get_param_value("class"));
    const auto period = parsePeriodParam(req.get_param_value("period"));
    if (!cls || !period) {
      res.status = 400;
      res.set_content("need ?class=N&period=YYYY-MM", "text/plain");
      return;
    }

    const auto outcomes = app_.importSubmission(*cls, *period, req.body);  // app_ locks internally
    res.status = (tally(outcomes).rejected > 0) ? 400 : 200;
    res.set_content(summarize(outcomes), "text/plain");
  });

  // POST /api/roster?class=N   body = roster CSV   -> import, return a summary.
  server_.Post("/api/roster", [this](const httplib::Request& req, httplib::Response& res) {
    const std::string classParam = req.get_param_value("class");
    int cls = 0;
    const auto [ptr, ec] =
        std::from_chars(classParam.data(), classParam.data() + classParam.size(), cls);
    if (ec != std::errc{} || ptr != classParam.data() + classParam.size()) {
      res.status = 400;
      res.set_content("missing or invalid ?class=N", "text/plain");
      return;
    }

    const auto outcomes = app_.importRoster(cls, req.body);  // app_ locks internally
    res.status = (tally(outcomes).rejected > 0) ? 400 : 200;  // validation failure -> 4xx
    res.set_content(summarize(outcomes), "text/plain");
  });

  // GET /api/report/YYYY-MM   -> compile, return the HTML (or 409 + errors).
  server_.Get(R"(/api/report/(\d{4}-\d{2}))",
              [this](const httplib::Request& req, httplib::Response& res) {
                // req.matches[1] is "YYYY-MM" (shape guaranteed by the route regex).
                const std::string label = req.matches[1];
                int year = 0;
                int month = 0;
                std::from_chars(label.data(), label.data() + 4, year);
                std::from_chars(label.data() + 5, label.data() + 7, month);
                const Period period{std::chrono::year{year},
                                    std::chrono::month{static_cast<unsigned>(month)}};

                const CompileResult result = app_.compile(period);  // app_ locks internally
                if (!result.ok()) {
                  std::string body;
                  for (const auto& e : result.errors) {
                    body += e;
                    body += '\n';
                  }
                  res.status = 409;  // can't compile (e.g. a class has no calendar)
                  res.set_content(body, "text/plain");
                  return;
                }
                res.set_content(result.html, "text/html");  // 200 by default
              });
}

}  // namespace academy::gui
