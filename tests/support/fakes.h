#pragma once

// Test doubles for the M5 ports. Header-only: included directly by the test TUs.
// These are DELIBERATELY unimplemented (TODO bodies) so the suite starts red --
// you fill them in, then the ports_test assertions turn green.

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ports/clock.h"
#include "ports/logger.h"
#include "ports/repository.h"

namespace academy::testing {

// A clock frozen at a single instant chosen by the test. now() must always
// return that instant, so timestamps in the system under test are reproducible.
class FixedClock final : public academy::IClock {
 public:
  explicit FixedClock(std::chrono::system_clock::time_point fixed) : fixed_{fixed} {}

  [[nodiscard]] std::chrono::system_clock::time_point now() const override {
    // Return the fixed instant (fixed_), unchanged, every call.
    return fixed_;
  }

 private:
  std::chrono::system_clock::time_point fixed_;
};

// One captured log line.
struct LogRecord {
  academy::LogLevel level;
  std::string message;
};

// A logger that remembers everything logged, so tests can assert on it.
class CapturingLogger final : public academy::ILogger {
 public:
  void log(academy::LogLevel level, std::string_view message) override {
    // Append LogRecord{level, std::string{message}} to `records`.
    records.push_back(LogRecord{level, std::string{message}});
  }

  std::vector<LogRecord> records;  // public: tests read it directly
};

// A map/vector-backed IRepository -- enough to exercise RosterService (M5d)
// with no real database. Not `final`: tests subclass it to inject failures
// (e.g. a FailingRepo whose addStudent throws, to check rollback).
class InMemoryRepository : public academy::IRepository {
 public:
  [[nodiscard]] std::optional<academy::StudentId> findStudent(std::string_view name, int year,
                                                              academy::ClassId cls) override {
    // TODO: return the id of a stored student matching (name, year, cls),
    //   or std::nullopt if none. (Match the name exactly for now -- the fuzzy
    //   logic lives in matchName(), not in the repository.)
    for (const auto& row : rows_) {
      if (row.name == name && row.year == year && row.cls == cls) {
        return row.id;
      }
    }
    return std::nullopt;
  }

  academy::StudentId addStudent(std::string_view name, int year, academy::ClassId cls) override {
    // Assign the next id (e.g. ++lastId_), store {id, name, year, cls},
    //   and return the id.
    lastId_++;
    rows_.push_back({lastId_, std::string{name}, year, cls});
    return lastId_;
  }

  [[nodiscard]] std::vector<academy::RosterEntry> rosterForClass(academy::ClassId cls) override {
    // Return {id, name} for every stored student whose class == cls.
    std::vector<academy::RosterEntry> roster;
    for (const auto& row : rows_) {
      if (row.cls == cls) {
        roster.push_back({row.id, row.name});
      }
    }
    return roster;
  }

  void runInTransaction(const std::function<void()>& work) override {
    std::vector<FakesRow> snapshotRows = rows_;
    academy::StudentId snapshotLastId = lastId_;
    try {
      work();  // the service's per-row loop runs here, on the fake
    } catch (...) {
      // restore the snapshot
      rows_ = snapshotRows;
      lastId_ = snapshotLastId;
      throw;  // rethrow the exception to propagate it
    }
    // If work() returns normally, we keep the changes (do nothing).
  }

 private:
  // TODO: choose your storage. A small struct + a std::vector is plenty, e.g.
  //   struct Row { academy::StudentId id; std::string name; int year; academy::ClassId cls; };
  //   std::vector<Row> rows_;
  //   academy::StudentId lastId_ = 0;
  struct FakesRow {
    academy::StudentId id;
    std::string name;
    int year;
    academy::ClassId cls;
  };
  std::vector<FakesRow> rows_;
  academy::StudentId lastId_ = 0;
};

}  // namespace academy::testing
