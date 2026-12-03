#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "domain/period.h"
#include "ports/repository.h"
#include "services/compile_service.h"
#include "support/fakes.h"

using academy::ClassId;
using academy::CompileService;
using academy::Period;
using academy::testing::InMemoryRepository;

namespace fs = std::filesystem;

namespace {

using std::chrono::day;
using std::chrono::year;
using std::chrono::year_month_day;

// The class id IS the year group now, so seed class == year.
constexpr ClassId kYear8 = 8;

// A day in November 2026.
year_month_day nov(unsigned d) {
  return year_month_day{year{2026}, std::chrono::November, day{d}};
}

// A fixed, deterministic dataset exercising every day status and HTML escaping.
// Class days now come from the weekday rule: every Mon-Fri of November 2026
// (Nov 1 2026 is a Sunday) minus the academy holidays below.
void seedGoldenDataset(InMemoryRepository& repo) {
  // Nov 11 (Wed) is a weekday, so without this it would be a class day; marking
  // it a holiday turns it into No-class and exercises the holiday path.
  repo.setHolidays("2026-11", {nov(11)});

  const auto ana = repo.addStudent("Ana Ribeiro", 8, kYear8);
  const auto miguel = repo.addStudent("Miguel Costa", 8, kYear8);

  // Ana: attended 3 (Tue) & 5 (Thu), both class days -> Attended. Every other
  // weekday she did not attend is Absent; weekends and Nov 11 are No-class.
  const auto e1 =
      repo.insertEntry(ana, kYear8, "2026-11", "Great progress; <b>bold</b> & on-track", "t");
  repo.addAttendanceDay(e1, nov(3));
  repo.addAttendanceDay(e1, nov(5));

  // Miguel: attended 3 (Tue, a class day) and 7 (Sat, NOT a class day) -> the
  // Saturday mark is Off-calendar; his other weekdays are Absent.
  const auto e2 = repo.insertEntry(miguel, kYear8, "2026-11", "Missed a session", "t");
  repo.addAttendanceDay(e2, nov(3));
  repo.addAttendanceDay(e2, nov(7));
}

std::string readFile(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

}  // namespace

TEST_CASE("compiled report matches the golden file", "[compile][golden]") {
  InMemoryRepository repo;
  seedGoldenDataset(repo);

  CompileService svc{repo};
  const auto result = svc.compile(Period{year{2026}, std::chrono::November});
  REQUIRE(result.ok());

  const fs::path golden = fs::path{ACADEMY_SOURCE_DIR} / "tests" / "golden" / "report_2026-11.html";

  // Regenerate the golden with: ACADEMY_UPDATE_GOLDEN=1 ctest -R Golden
  // Review the diff like code; an unexplained change is a bug.
  if (std::getenv("ACADEMY_UPDATE_GOLDEN") != nullptr) {
    fs::create_directories(golden.parent_path());
    std::ofstream(golden, std::ios::binary) << result.html;
    SUCCEED("golden updated");
    return;
  }

  REQUIRE(fs::exists(golden));  // run once with ACADEMY_UPDATE_GOLDEN=1 to create it
  REQUIRE(result.html == readFile(golden));
}
