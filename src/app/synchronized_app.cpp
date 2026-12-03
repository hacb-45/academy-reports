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

std::vector<ImportOutcome> SynchronizedApp::importRoster(std::string_view csv) {
  const std::scoped_lock lock{mutex_};  // RAII: unlocked at scope exit, even on throw
  RosterService svc{repo_, logger_};
  return svc.importRoster(csv);
}

void SynchronizedApp::setHolidays(Period period,
                                  const std::set<std::chrono::year_month_day>& days) {
  const std::scoped_lock lock{mutex_};
  repo_.runInTransaction([&] { repo_.setHolidays(periodLabel(period), days); });
}

std::vector<ImportOutcome> SynchronizedApp::importSubmission(int year, Period period,
                                                             std::string_view csv) {
  const std::scoped_lock lock{mutex_};
  ImportService svc{repo_, clock_, logger_};
  return svc.import(year, period, csv);
}

CompileResult SynchronizedApp::compile(Period period) {
  const std::scoped_lock lock{mutex_};
  CompileService svc{repo_};
  return svc.compile(period);
}

ReportModel SynchronizedApp::reportView(Period period) {
  const std::scoped_lock lock{mutex_};
  CompileService svc{repo_};
  return svc.model(period);
}

std::size_t SynchronizedApp::rosterSize(int year) {
  const std::scoped_lock lock{mutex_};
  return repo_.rosterForClass(year).size();
}

}  // namespace academy
