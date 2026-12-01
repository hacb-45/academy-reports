#include "app/synchronized_app.h"

#include <format>
#include <string>

#include "adapters/sqlite/migrations.h"
#include "services/import_service.h"
#include "services/roster_service.h"

namespace academy {

namespace {
[[maybe_unused]] std::string periodLabel(Period period) {
  return std::format("{:04}-{:02}", static_cast<int>(period.year()),
                     static_cast<unsigned>(period.month()));
}
}  // namespace

SynchronizedApp::SynchronizedApp(const std::filesystem::path& dbFile)
    : conn_{dbFile}, repo_{conn_} {
  db::applyMigrations(conn_);
}

std::vector<ImportOutcome> SynchronizedApp::importRoster(ClassId cls, std::string_view csv) {
  const std::scoped_lock lock{mutex_};  // RAII: unlocked at scope exit, even on throw
  RosterService svc{repo_, logger_};
  return svc.importRoster(cls, csv);
}

void SynchronizedApp::setCalendar(ClassId cls, Period period,
                                  const std::set<std::chrono::year_month_day>& days) {
  const std::scoped_lock lock{mutex_};
  repo_.runInTransaction([&] { repo_.setTeachingDays(cls, periodLabel(period), days); });
}

std::vector<ImportOutcome> SynchronizedApp::importSubmission(ClassId cls, Period period,
                                                             std::string_view csv) {
  const std::scoped_lock lock{mutex_};
  ImportService svc{repo_, clock_, logger_};
  return svc.import(cls, period, csv);
}

CompileResult SynchronizedApp::compile(Period period) {
  const std::scoped_lock lock{mutex_};
  CompileService svc{repo_};
  return svc.compile(period);
}

std::size_t SynchronizedApp::rosterSize(ClassId cls) {
  const std::scoped_lock lock{mutex_};
  return repo_.rosterForClass(cls).size();
}

}  // namespace academy
