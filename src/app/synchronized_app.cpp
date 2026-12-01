#include "app/synchronized_app.h"

#include "adapters/sqlite/migrations.h"
#include "services/roster_service.h"

namespace academy {

SynchronizedApp::SynchronizedApp(const std::filesystem::path& dbFile)
    : conn_{dbFile}, repo_{conn_} {
  db::applyMigrations(conn_);
}

std::vector<ImportOutcome> SynchronizedApp::importRoster(ClassId cls, std::string_view csv) {
  const std::scoped_lock lock{mutex_};  // RAII: unlocked at scope exit, even on throw
  RosterService svc{repo_, logger_};
  return svc.importRoster(cls, csv);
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
