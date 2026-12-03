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
// Students are filed under their year of study (class_id == year); the CSVs below
// register year-8 students, so submissions/queries use year 8.
constexpr int kYear8 = 8;

std::chrono::year_month_day ymd(int y, unsigned m, unsigned d) {
  return std::chrono::year_month_day{std::chrono::year{y}, std::chrono::month{m},
                                     std::chrono::day{d}};
}
}  // namespace

TEST_CASE("a single import is stored and counted", "[concurrency]") {
  SynchronizedApp app{":memory:"};
  const auto outcomes = app.importRoster("name,year_of_study\r\nAna Ribeiro,8\r\n");
  REQUIRE(outcomes.size() == 1);
  REQUIRE(app.rosterSize(kYear8) == 1);
}

TEST_CASE("the facade drives the full cycle: roster -> holidays -> submission -> compile",
          "[concurrency]") {
  SynchronizedApp app{":memory:"};
  const Period nov{std::chrono::year{2026}, std::chrono::November};

  (void)app.importRoster("name,year_of_study\r\nAna Ribeiro,8\r\n");
  app.setHolidays(nov, {ymd(2026, 11, 11)});  // optional; class days are weekdays minus this
  const auto outcomes =
      app.importSubmission(kYear8, nov, "Turma,student_name,3,5,notes\r\nA,Ana Ribeiro,X,X,Good\r\n");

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
      (void)app.importRoster(csv);
    });
  }
  for (auto& t : threads) {
    t.join();
  }

  // Every import committed exactly one row: the mutex serialized access to the
  // single sqlite connection. (Run under the linux-tsan preset to prove no race.)
  REQUIRE(app.rosterSize(kYear8) == static_cast<std::size_t>(kThreads));
}
