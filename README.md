# Academy Monthly Report System

[![CI](https://github.com/hacb-45/academy-reports/actions/workflows/ci.yml/badge.svg)](https://github.com/hacb-45/academy-reports/actions/workflows/ci.yml)

A desktop application that turns teachers' monthly attendance submissions into
clean, printable **per-student attendance reports** for a tutoring academy.
The administrator imports the student roster, loads each teacher's attendance
grid, and compiles a self-contained HTML report per reporting period.

- **Version:** 0.1.0
- **Platforms:** developed on Linux; the shipped deliverable runs on Windows
  (built in CI with MSVC).
- **Interfaces:** a desktop GUI (Dear ImGui), a command-line tool, and a local
  browser-based admin UI — all backed by the same application core.

---

## Table of contents

- [Overview](#overview)
- [Key features](#key-features)
- [Architecture](#architecture)
- [Technology stack](#technology-stack)
- [Repository layout](#repository-layout)
- [Getting started](#getting-started)
- [Usage](#usage)
- [Configuration](#configuration)
- [Testing & quality](#testing--quality)
- [Deployment](#deployment)
- [Documentation](#documentation)
- [License](#license)

---

## Overview

Each month, teachers return an **attendance grid** (one column per day of the
month, `X` marking a day attended). The system matches each row against the
registered roster, stores the attendance, and compiles an HTML report showing,
per student, a month-grid calendar with every day classified:

| Status | Meaning |
|--------|---------|
| **Attended** | A class day the student attended. |
| **Absent** | A class day the student missed. |
| **No class** | Not a class day (weekend or academy holiday). |
| **Off-calendar** | A mark on a day that was not a class day. |

**Class days are derived automatically**: every weekday (Mon–Fri) of the month,
minus an academy-wide list of holiday/closed dates the administrator may set per
period. A student's **"class" is their year group** (5th–12th), taken from the
roster — there is no separate class identifier to manage.

---

## Key features

- **Roster import** — register students from a CSV (`name,year_of_study`); each
  is filed under their own year, so one combined file can cover every year.
- **Attendance import** — accept the teacher's monthly grid (`X` = attended),
  matched by name against the chosen year's roster, with a `--dry-run` preview.
- **Fuzzy name reconciliation** — exact matches accepted, near-matches flagged as
  warnings, unknown/ambiguous names rejected with row numbers.
- **Report compilation** — a print-optimized, self-contained HTML report per
  period, with a per-year coverage summary. Output is deterministic (golden-file
  tested).
- **Holidays** — mark academy-closed days per period so missed closed days are
  "No class" rather than absences.
- **Three front-ends** — a point-and-click desktop GUI (Dear ImGui), a
  scriptable CLI, and a local web UI served on `127.0.0.1`, all over one
  application core. The desktop GUI previews the report natively, drawing each
  student's month grid with colored attended/absent/no-class cells.

---

## Architecture

The codebase follows a **hexagonal (ports & adapters)** design: a pure domain and
service core, with I/O pushed to the edges behind interfaces. This keeps the core
testable with no database or network.

```text
   Desktop GUI  ┐                          ┌ SqliteRepository (SQLite)
            CLI ┤── SynchronizedApp ──▶ Services ──▶ Ports ◀── IClock / ILogger
   HTTP server  ┘   (thread-safe facade)   │   (interfaces)
                                           └── Domain (Period, calendars,
                                                attendance, month grid, CSV)
```

- **Domain** — periods, the weekday/holiday class-day rule, the month grid,
  name normalization, and RFC 4180 CSV parsing/writing.
- **Ports** — `IRepository`, `IClock`, `ILogger` interfaces.
- **Adapters** — a SQLite-backed repository (prepared statements, migrations,
  RAII connection/transaction wrappers).
- **Services** — roster import, attendance import, and report compilation
  (unit-of-work transactions via an injected repository).
- **App / interfaces** — a mutex-guarded facade and three thin front-ends over
  it: the CLI composition root, the HTTP server, and the Dear ImGui desktop app
  (each merely gathers inputs and renders results; all logic stays in the core).

---

## Technology stack

| Area | Choice |
|------|--------|
| Language | C++20 |
| Build | CMake ≥ 3.22 + Ninja, driven by CMake presets |
| Database | SQLite (vendored amalgamation, downloaded at setup) |
| HTTP | cpp-httplib (localhost only), fetched via CMake |
| Desktop GUI | Dear ImGui + GLFW + OpenGL 3, fetched via CMake (optional target) |
| Tests | Catch2 v3 (fetched via CMake) |
| Quality | AddressSanitizer / UBSan, ThreadSanitizer, clang-format, clang-tidy |
| CI/CD | GitHub Actions (Linux + Windows), CPack packaging on release tags |

---

## Repository layout

```text
src/
  domain/      pure core: periods, calendars, month grid, name matching
  ports/       IRepository / IClock / ILogger interfaces
  adapters/    SQLite repository, migrations, connection/statement/transaction
  services/    roster import, attendance import, report compilation
  app/         SynchronizedApp — thread-safe facade over the services
  cli/         command-line composition root
  gui/http/    localhost HTTP server + embedded admin UI
  gui/imgui/   Dear ImGui desktop app (optional target academy-gui)
  render/      HTML rendering (month grid, notes, escaping)
  validation/  import outcomes, fuzzy name matcher
  util/        version, small helpers
tests/         Catch2 unit/integration tests + a golden report fixture
Docs/          specification, requirements, CLI guide, QA handbook
packaging/     CPack / Windows packaging assets
samples/        example roster and attendance-grid CSVs (not tracked)
```

---

## Getting started

### Prerequisites

```bash
sudo apt install cmake ninja-build g++ git    # CMake ≥ 3.22, a C++20 compiler

# Only if you also want the desktop GUI (academy-gui): OpenGL + X11 dev headers
sudo apt install libgl1-mesa-dev xorg-dev
```

### Vendored SQLite (one-time)

SQLite is compiled from its amalgamation, which is downloaded rather than
committed:

```bash
mkdir -p third_party/sqlite && cd third_party/sqlite
curl -LO https://www.sqlite.org/2024/sqlite-amalgamation-3460000.zip
unzip sqlite-amalgamation-*.zip
mv sqlite-amalgamation-*/sqlite3.{c,h} . && rm -rf sqlite-amalgamation-*.zip sqlite-amalgamation-*/
cd ../..
```

If the amalgamation is absent, the build falls back to the system `libsqlite3`.

### Build & test

```bash
# Debug build (first run fetches Catch2 and cpp-httplib)
cmake --preset linux-debug
cmake --build --preset linux-debug -j
ctest --preset linux-debug                     # expect: 100% tests passed

./build/linux-debug/bin/academy --version      # academy 0.1.0
```

### Build the desktop GUI (optional)

The Dear ImGui desktop app is behind a CMake option (off in the `linux-*` test
presets so the dev loop needs no GL/X11; on in `windows-release`). Enable it
explicitly, after installing the dev headers above:

```bash
cmake --preset linux-debug -DACADEMY_BUILD_GUI=ON   # fetches GLFW + Dear ImGui
cmake --build --preset linux-debug --target academy-gui -j
./build/linux-debug/bin/academy-gui                 # launches the window
```

---

## Usage

### Desktop GUI

The friendliest way to drive the whole cycle. Launch `academy-gui` and work
through the tabs top to bottom:

1. **Setup** — pick a data directory (the database is created/migrated on open).
   The shared **Year** (5–12) and **Period** (`YYYY-MM`) fields at the top feed
   the action tabs.
2. **Roster** — open a roster CSV; accepted/warned/rejected rows show in a
   colored table.
3. **Holidays** — enter comma-separated ISO closed days and apply them.
4. **Submission** — open a teacher's grid CSV for the chosen year/period.
5. **Report** — *Load preview* draws each student's month grid natively
   (green = attended, red = absent, yellow = off-calendar, white = no class),
   with the attended/expected tally and a coverage summary; *Export HTML* writes
   `reports/<period>/report.html` and opens it in your browser.

An activity log at the bottom records every action. All operations go through
the same thread-safe core as the CLI and web UI.

### Command line

The monthly cycle, end to end:

```bash
A=./build/linux-debug/bin/academy
D=./academy-data                               # a data directory of your choice

$A init --data-dir $D                          # create / migrate the database
$A import-roster roster.csv --data-dir $D      # students, filed by their year
$A set-holidays --period 2026-11 --days 2026-11-25 --data-dir $D   # optional
$A import grid.csv --year 8 --period 2026-11 --data-dir $D         # attendance
$A compile --period 2026-11 --data-dir $D      # -> reports/2026-11/report.html
```

| Command | Purpose |
|---------|---------|
| `init` | Create or migrate the database. |
| `import-roster <file.csv>` | Register students (`name,year_of_study`); filed by year. |
| `set-holidays --period YYYY-MM [--days D,D,…]` | Mark academy closed days (optional). |
| `import <file.csv> --year N --period YYYY-MM [--dry-run]` | Load a teacher's attendance grid for year `N`. |
| `compile --period YYYY-MM` | Build the HTML report for the period. |
| `serve [--port N]` | Run the local web UI / API. |

All commands accept `--data-dir <path>`. Exit codes: `0` success, `1` validation
failure, `2` runtime error, `3` usage error. See
[`Docs/CLI_GUIDE.md`](Docs/CLI_GUIDE.md) for the full operator guide and CSV
formats.

### Web UI

```bash
$A serve --data-dir $D          # -> serving on http://127.0.0.1:8085
```

The server binds to `127.0.0.1` only. Open the printed URL for the admin
dashboard (roster, holidays, submission, report). HTTP API:

| Endpoint | Description |
|----------|-------------|
| `GET  /` | Admin dashboard (single-page UI). |
| `GET  /healthz` | Liveness check. |
| `POST /api/roster` | Body: roster CSV. |
| `POST /api/holidays?period=YYYY-MM` | Body: comma-separated ISO closed days. |
| `POST /api/submission?year=N&period=YYYY-MM` | Body: attendance grid CSV. |
| `GET  /api/report/YYYY-MM` | Compiled HTML report. |

---

## Configuration

State lives under a per-user data directory, overridable with `--data-dir`:

- **Linux:** `~/.local/share/academy-reports/`
- **Windows:** `%LOCALAPPDATA%\AcademyReports\`

It holds `academy.db` (SQLite) and `reports/<YYYY-MM>/report.html` archives.

---

## Testing & quality

```bash
ctest --preset linux-debug                                   # unit/integration

cmake --preset linux-sanitize && cmake --build --preset linux-sanitize -j
ctest --preset linux-sanitize                                # ASan + UBSan

cmake --preset linux-tsan && cmake --build --preset linux-tsan -j
ctest --preset linux-tsan                                    # ThreadSanitizer
```

- Report output is covered by a **golden-file** test for determinism.
- CI builds and tests on Linux and Windows; `clang-format` and `clang-tidy`
  gates treat warnings as errors.

---

## Deployment

The Windows deliverable is produced by CI (it cannot be built on the Linux dev
box). Pushing a `v*` tag runs the Windows job, which configures the
`windows-release` preset with MSVC, runs the tests, and packages a portable,
self-contained ZIP via CPack, attaching it to a GitHub Release. The package is
unzip-and-run (a single executable; localhost only; no admin rights required).

---

## Documentation

| Document | Contents |
|----------|----------|
| [Academy Report System Specification](Docs/Academy%20Report%20System%20Specification.md) | Product & architecture specification. |
| [Software Requirements & Implementation Guide](Docs/Software%20Requirements%20&%20Implementation%20Guide.md) | Developer-facing requirements and toolchain. |
| [CLI Guide](Docs/CLI_GUIDE.md) | Operator guide: commands, CSV formats, troubleshooting. |
| [QA & Testing Handbook](Docs/QA%20&%20Testing%20Handbook.md) | Test strategy and manual QA checklists. |

---

## License

Proprietary — internal project. All rights reserved. Not licensed for external
distribution or use without written permission from the owner.
