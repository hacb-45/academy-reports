#include <chrono>
#include <cstddef>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "app/synchronized_app.h"
#include "domain/period.h"
#include "ports/repository.h"
#include "validation/import_outcome.h"

using academy::Period;
using academy::SynchronizedApp;

namespace {
constexpr academy::ClassId kMaths8 = 1;

std::chrono::year_month_day ymd(int y, unsigned m, unsigned d) {
  return std::chrono::year_month_day{std::chrono::year{y}, std::chrono::month{m},
                                     std::chrono::day{d}};
}
}  // namespace

TEST_CASE("a single import is stored and counted", "[concurrency]") {
  SynchronizedApp app{":memory:"};
  const auto outcomes = app.importRoster(kMaths8, "name,year_of_study\r\nAna Ribeiro,8\r\n");
  REQUIRE(outcomes.size() == 1);
  REQUIRE(app.rosterSize(kMaths8) == 1);
}

TEST_CASE("the facade drives the full cycle: roster -> calendar -> submission -> compile",
          "[concurrency]") {
  SynchronizedApp app{":memory:"};
  const Period nov{std::chrono::year{2026}, std::chrono::November};

  (void)app.importRoster(kMaths8, "name,year_of_study\r\nAna Ribeiro,8\r\n");
  app.setCalendar(kMaths8, nov, {ymd(2026, 11, 3), ymd(2026, 11, 5)});
  const auto outcomes =
      app.importSubmission(kMaths8, nov,
                           "student_name,year_of_study,attended_days,notes\r\n"
                           "Ana Ribeiro,8,2026-11-03;2026-11-05,Good\r\n");

  REQUIRE(academy::tally(outcomes).accepted == 1);

  const auto report = app.compile(nov);
  REQUIRE(report.ok());
  REQUIRE(report.html.find("Ana Ribeiro") != std::string::npos);
}

TEST_CASE("concurrent roster imports are serialized, with no lost rows", "[concurrency]") {
  SynchronizedApp app{":memory:"};  // ONE shared connection, hit from many threads

  constexpr int kThreads = 20;
  std::vector<std::thread> threads;
  threads.reserve(kThreads);
  for (int i = 0; i < kThreads; ++i) {
    threads.emplace_back([&app, i] {
      // each thread registers a DISTINCT student (no duplicate rejections)
      const std::string csv = "name,year_of_study\r\nStudent " + std::to_string(i) + ",8\r\n";
      (void)app.importRoster(kMaths8, csv);
    });
  }
  for (auto& t : threads) {
    t.join();
  }

  // Every import committed exactly one row: the mutex serialized access to the
  // single sqlite connection. (Run under the linux-tsan preset to prove no race.)
  REQUIRE(app.rosterSize(kMaths8) == static_cast<std::size_t>(kThreads));
}
