#pragma once

namespace academy::db {

class Connection;  // forward declaration -- we only operate on a borrowed handle

// Bring the database up to the latest schema version. IDEMPOTENT: migrations
// already recorded in the schema_migrations ledger are skipped, so calling this
// on every startup is safe (FR-01). Each migration runs in its own transaction,
// so a later failure cannot undo an earlier success. Throws std::runtime_error
// on a migration error.
void applyMigrations(Connection& conn);

}  // namespace academy::db
