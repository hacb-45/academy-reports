#include <string>
#include <thread>

#include <httplib.h>

#include <catch2/catch_test_macros.hpp>

#include "app/synchronized_app.h"
#include "gui/http/server.h"

using academy::SynchronizedApp;
using academy::gui::HttpServer;

namespace {

// Start a server on an ephemeral localhost port, on a background thread, and
// return once it is ready to accept connections. The caller stops + joins.
struct RunningServer {
  SynchronizedApp app;
  HttpServer server;
  int port;
  std::thread thread;

  RunningServer() : app{":memory:"}, server{app}, port{server.bind(0)} {
    thread = std::thread{[this] { server.listen(); }};
    server.waitUntilReady();
  }
  ~RunningServer() {
    server.stop();
    if (thread.joinable()) {
      thread.join();
    }
  }
  RunningServer(const RunningServer&) = delete;
  RunningServer& operator=(const RunningServer&) = delete;
};

}  // namespace

TEST_CASE("server binds a localhost port and serves the health check", "[http]") {
  RunningServer s;
  REQUIRE(s.port > 0);

  httplib::Client client{"127.0.0.1", s.port};
  const auto res = client.Get("/healthz");

  REQUIRE(res);  // connected (localhost)
  REQUIRE(res->status == 200);
  REQUIRE(res->body == "ok");
}

TEST_CASE("POST /api/roster imports and returns a summary", "[http]") {
  RunningServer s;
  httplib::Client client{"127.0.0.1", s.port};

  const auto res = client.Post("/api/roster?class=1", "name,year_of_study\r\nAna Ribeiro,8\r\n",
                               "text/csv");

  REQUIRE(res);
  REQUIRE(res->status == 200);
  REQUIRE(res->body.find("accepted=1") != std::string::npos);
}

TEST_CASE("GET /api/report/YYYY-MM returns the HTML report", "[http]") {
  RunningServer s;
  httplib::Client client{"127.0.0.1", s.port};

  const auto res = client.Get("/api/report/2026-11");  // empty DB -> empty-but-valid report

  REQUIRE(res);
  REQUIRE(res->status == 200);
  REQUIRE(res->body.find("<!DOCTYPE html>") != std::string::npos);
}

TEST_CASE("GET / serves the admin dashboard UI", "[http]") {
  RunningServer s;
  httplib::Client client{"127.0.0.1", s.port};

  const auto res = client.Get("/");
  REQUIRE(res);
  REQUIRE(res->status == 200);
  REQUIRE(res->get_header_value("Content-Type").find("text/html") != std::string::npos);
  REQUIRE(res->body.find("Academy Reports") != std::string::npos);
  REQUIRE(res->body.find("id=\"rosterFile\"") != std::string::npos);  // the real form, not a stub
  REQUIRE(res->body.find("/api/report/") != std::string::npos);       // wired to the API
}

TEST_CASE("the full monthly cycle runs over HTTP", "[http]") {
  RunningServer s;
  httplib::Client client{"127.0.0.1", s.port};

  REQUIRE(client.Post("/api/roster?class=1", "name,year_of_study\r\nAna Ribeiro,8\r\n", "text/csv")
              ->status == 200);
  REQUIRE(client.Post("/api/calendar?class=1&period=2026-11", "2026-11-03,2026-11-05", "text/plain")
              ->status == 200);

  const auto sub = client.Post(
      "/api/submission?class=1&period=2026-11",
      "student_name,year_of_study,attended_days,notes\r\nAna Ribeiro,8,2026-11-03;2026-11-05,Good\r\n",
      "text/csv");
  REQUIRE(sub);
  REQUIRE(sub->status == 200);

  const auto report = client.Get("/api/report/2026-11");
  REQUIRE(report);
  REQUIRE(report->status == 200);
  REQUIRE(report->body.find("Ana Ribeiro") != std::string::npos);  // the student is in the report
}
