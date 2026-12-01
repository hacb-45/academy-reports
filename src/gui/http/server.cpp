#include "gui/http/server.h"

#include <charconv>
#include <chrono>
#include <stdexcept>
#include <string>

#include "app/synchronized_app.h"
#include "domain/period.h"
#include "services/compile_service.h"
#include "validation/import_outcome.h"

namespace academy::gui {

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
    const OutcomeCounts c = tally(outcomes);
    res.status = (c.rejected > 0) ? 400 : 200;  // validation failure -> 4xx
    res.set_content("accepted=" + std::to_string(c.accepted) + " warned=" +
                        std::to_string(c.warned) + " rejected=" + std::to_string(c.rejected),
                    "text/plain");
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
