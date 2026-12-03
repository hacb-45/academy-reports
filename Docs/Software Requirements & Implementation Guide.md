# Academy Monthly Report System — Software Requirements & Implementation Guide

**Document version:** 1.3
**Date:** December 2026
**Role:** Senior Software Development Engineer
**Companion documents:** `ARCHITECTURE.md` (v1.4) · `QA_HANDBOOK.md` (v1.0)
**Scope:** Developer-facing requirements (SRS) and the concrete implementation toolchain — environments, dependencies, workflow, testing, and delivery practices.
**Changelog v1.3 (implementation note):** FR-10/FR-11/FR-40 — the **class is the year group**. Roster import takes no class argument; each student is filed under their own `year_of_study` (`class_id = year_of_study`), so a single combined CSV spanning every year imports at once (`import-roster <file>`, `POST /api/roster`). Submissions are matched within a chosen year: `import --year N`, `POST /api/submission?year=N&period=…`. Duplicate detection is `(name, year)`; the same name in a different year coexists. No schema change — `class_id` is retained (equal to the year) for a future subject × year split.
**Changelog v1.2 (implementation note):** FR-40/FR-43 — the shipped **submission** importer takes a **wide monthly attendance grid** (`Turma, student_name, Total, 1..31, notes`; `X` marks a day; `Turma`/`Total` ignored, class via `--class`), not the `attended_days` ISO-date list in FR-30. Day columns map to days of the reporting month; a mark on a non-existent day is rejected. Roster, data model, and compilation are unchanged. See `Docs/CLI_GUIDE.md` for the operator-facing format.
**Changelog v1.1:** Platform split adopted — **development on Linux, deliverable runs on Windows** (admin GUI in the browser, served by the C++ backend on localhost). Added GUI implementation requirements (FR-GUI), Windows-target build/packaging requirements, cross-platform portability requirements, revised CI matrix, CSV Windows-hardening requirements, and dual-platform DoD.

---

## Part I — Software Requirements Specification (SRS)

### 1. Product perspective

The system is a standalone application: a single C++ binary that embeds (a) the core engine (domain, services, SQLite storage), (b) a **localhost HTTP server exposing the admin GUI**, and (c) a CLI. Developed on **Linux**; operated by the administrator on a **Windows 10/11 workstation**, where launching the executable opens the GUI in the default browser. No network access beyond localhost; no external services at runtime in v1.

Requirement classes: **FR** (functional), **FR-GUI** (GUI-specific), **CSV** (Windows/Excel hardening), **NFR** (quality attributes), **OR** (operational/environment). Priorities: **M** (must ship in v1), **S** (should), **C** (could/deferred). Every requirement has acceptance criteria mapping to test cases — **a requirement without a mapped test is not done.**

### 2. Functional requirements

#### 2.1 Configuration, initialization & platform paths

| ID | Requirement | Priority | Acceptance criteria |
|----|-------------|----------|---------------------|
| FR-01 | `init` (CLI) / first-launch wizard (GUI) creates the database file and applies all schema migrations in order | M | Fresh data dir → `academy.db` with all tables; idempotent re-run; migrations tracked in `schema_migrations` |
| FR-02 | Configuration file (JSON/TOML) defines subjects, classes, teachers, note-length cap, data-directory override, GUI port override | M | Missing config → exit 3 / GUI first-run wizard; invalid values rejected at load |
| FR-03 | Data directory defaults: `%LOCALAPPDATA%\AcademyReports\` (Windows), `~/.local/share/academy-reports/` (Linux dev); configurable in both places | M | Path resolution uses `std::filesystem::path` exclusively; verified by platform-path unit tests |
| FR-04 | CLI commands: `init`, `import-roster`, `set-holidays`, `template`, `import`, `compile`, `export`, `list-periods`, `coverage-report`, `attendance-summary`, `serve`, `import-log`, `backup` | M | `--help` on every command; unknown command → exit 3 + usage |

#### 2.2 Admin GUI (maps 1:1 to ARCHITECTURE.md §4.0; implementation view)

| ID | Requirement | Priority | Acceptance criteria |
|----|-------------|----------|---------------------|
| GR-01 | `serve` (or double-click launch shell) starts the HTTP backend bound to `127.0.0.1` only and opens the OS default browser at `http://127.0.0.1:<port>` | M | Automated test asserts bind address; refused bind → clear error (port busy, blocked) |
| GR-02 | Default port 8085 with automatic fallback to next free port if occupied; port shown at launch | M | Occupied-port test; fallback banner |
| GR-03 | REST/JSON endpoints per screen: periods, roster, classes, calendars, templates (download), submissions (upload), compile, reports (view/download), backup, import-logs. Endpoint contract documented (`docs/api.md`) and versioned | M | Route-level contract tests (headless, Linux CI) for every endpoint: happy path + validation-failure payload shape |
| GR-04 | Upload endpoint enforces size limit (default 5 MB) and content-type sanity; oversized → clear 4xx message | M | Boundary tests |
| GR-05 | All report/notes HTML escaping enforced server-side (XSS from teacher notes impossible in GUI preview or downloads) | M | Hostile-input fixture rendered inert (mirrors FR-53) |
| GR-06 | Static UI assets (HTML/CSS/JS) compiled into the binary; no external file dependencies at runtime | M | Binary runs from a clean directory containing only config + data dir |
| GR-07 | Frontend: vanilla JS or lightweight lib (Alpine.js/htmx), no build chain (no node/npm) | M | Assets are plain files in `src/gui/assets/`; reviewed as code |
| GR-08 | Long operations (compile of a big period) show progress/indicative UI and never block the browser thread > 5 s without feedback | S | UI code review + manual check at 2,000 entries |
| GR-09 | Windows launch shell: starting the exe starts the backend and opens the browser automatically; single instance enforced (second launch focuses/aborts cleanly) | M | Windows manual QA checklist; single-instance lock test |
| GR-10 | GUI-CLI parity: every GUI action calls the same service method as its CLI counterpart — enforced structurally (routes are thin) and by review checklist | M | Route handlers contain zero business logic (grep/review gate) |

#### 2.3 Roster & enrollment

| ID | Requirement | Priority | Acceptance criteria |
|----|-------------|----------|---------------------|
| FR-10 | Roster import takes CSV rows `name, year_of_study [, class_subject]`; assigns internal IDs | M | Malformed year → rejected with row number; valid rows committed transactionally |
| FR-11 | Duplicate name+year within the same class rejected with disambiguation instruction | M | Second "Miguel Costa, 8" in Maths-8 → rejection naming both existing entries |
| FR-12 | Same name in *different* years/classes accepted (legitimate) | M | "Ana Ribeiro, 8" and "Ana Ribeiro, 9" coexist with distinct IDs |
| FR-13 | Deactivating a student preserves history | S | Excluded from new templates; retained in past reports |

#### 2.4 Teaching calendar

| ID | Requirement | Priority | Acceptance criteria |
|----|-------------|----------|---------------------|
| FR-20 | Class days derived as weekdays minus academy holidays; holidays stored as a set per period, replacement atomic (v1.5, supersedes per-class teaching days) | M | GUI holidays field and `set-holidays` produce identical state |
| FR-21 | Rejects invalid dates, dates outside the period's month, duplicates | M | "2026-11-31" and "2026-12-01" in 2026-11 rejected |
| FR-22 | Leap-year February handled correctly | M | 2028-02-29 accepted |
| FR-23 | Templates embed teaching days as reference header | M | Generated CSV contains all registered days |

#### 2.5 Template generation (Windows/Excel-hardened — binding)

| ID | Requirement | Priority | Acceptance criteria |
|----|-------------|----------|---------------------|
| FR-30 | One CSV per class per period: metadata header + one row per enrolled student with empty `attended_days` and `notes` | M | Names match roster exactly; RFC 4180 quoting |
| CSV-01 | Template encoding **UTF-8 with BOM** | M | BOM present in emitted bytes; accented names display correctly in Excel (manual Windows QA) |
| CSV-02 | CRLF line endings on the Windows-facing template path; **parser accepts BOM/CRLF/LF on import (both directions tolerant)** | M | Round-trip tests for: BOM+CRLF (Windows out→in), LF (Linux), Excel re-save |
| CSV-03 | Semicolon-separated attendance lists (Excel-safe in most locales) | M | Parser splits on `;` only within the attended column |
| CSV-04 | Defensive quoting of notes (commas, quotes, newlines) | M | Fixture notes with all three survive round-trip |
| CSV-05 | **Excel round-trip mandate:** template opened & re-saved in Excel must import correctly | M | Automated: synthetic BOM/CRLF variants; Manual QA gate: real Excel on the Windows workstation, executed per release |
| FR-31 | Classes with no enrollment or no calendar are skipped with explanation (GUI dashboard state, CLI message) — never silent | M | Coverage report lists them |

#### 2.6 Import & validation

| ID | Requirement | Priority | Acceptance criteria |
|----|-------------|----------|---------------------|
| FR-40 | RFC 4180 parsing (quoted fields, embedded commas/semicolons/newlines, UTF-8) + BOM/CRLF tolerance (CSV-02) | M | Round-trip property; malformed quote → error with line/column |
| FR-41 | Name matching: normalize → exact; then fuzzy candidates (accents, initials, name order) | M | "  ana   ribeiro " matches "Ana Ribeiro"; "Ana Ribero" proposes candidate + warning |
| FR-42 | Fuzzy accepts only with logged warning; ambiguous (2+) rejects | M | Log records original string, matched ID, rule |
| FR-43 | Date validation: ISO parse, within period month, per-student uniqueness; dup day → blocker | M | Test matrix: bad format, wrong month, dup, empty list (allowed + warning) |
| FR-44 | Off-calendar attendance → kept + flagged; never auto-deleted | M | Stored, flagged, rendered distinctly |
| FR-45 | Over-length notes → warning; stored verbatim; never truncated implicitly | M | Boundary test at cap |
| FR-46 | Cross-file duplicate (class, student, period) → warning + skip; replace only via GUI decision dialog / `--replace-existing` | M | Both paths tested |
| FR-47 | Transactional per file (all-or-nothing; accept-with-warnings only via explicit confirmation) | M | Mid-file failure leaves DB byte-identical |
| FR-48 | Every import writes an `import_batches` row with counts + full log, visible in GUI and via `import-log` | M | Retrieval test |

#### 2.7 Compilation & rendering

| ID | Requirement | Priority | Acceptance criteria |
|----|-------------|----------|---------------------|
| FR-50 | Compile gathers entries per student, ordered subject → year → student name | M | Golden-file test on sample dataset |
| FR-51 | Month-grid calendar per student/class: attended / absent / no-class, weeks as rows, month title | M | Grids correct for 28/29/30/31-day months, all weekday alignments |
| FR-52 | Attended/expected count ("8/10 sessions") = \|attended ∩ teaching_days\| / \|teaching_days\| | M | Cross-checked arithmetic tests |
| FR-53 | Notes block: teacher name + verbatim text, HTML-escaped (security — mirrors GR-05) | M | `<script>` fixture renders inert |
| FR-54 | Off-calendar days rendered distinctly with footnote | M | Matches FR-44 flags |
| FR-55 | Coverage summary: entries/enrolled per class + missing students + unresolved warnings | M | "Maths 8th: 13/15" verified |
| FR-56 | ~~Compile fails clearly when a class has entries but no calendar~~ **Retired (v1.5):** class days are the month's weekdays, so compile never lacks a calendar | — | n/a — no calendar to be missing |
| FR-57 | Print-optimized HTML, embedded CSS, A4 breaks; renders in Chrome + Edge | M | Visual QA checklist per release |
| FR-58 | Archives under `<data-dir>/reports/YYYY-MM/`, timestamped deterministic names, immutable | M | Re-compile yields new archive; old untouched |

#### 2.8 Query, export & backup

| ID | Requirement | Priority | Acceptance criteria |
|----|-------------|----------|---------------------|
| FR-60 | `list-periods` with opening dates | M | |
| FR-61 | `coverage-report --period P`: per-class coverage + missing calendars | M | |
| FR-62 | `attendance-summary --period P [--class X]`: per-student attended/absent/off-calendar counts | S | Totals match grid counts |
| FR-63 | `backup` / GUI "Back up now": copies DB + reports to a user-chosen destination; pre-upgrade automatic `academy.db.bak-vX.Y.Z` | M | Copy verified (byte count/hash); GUI reminder state after compile without backup |

### 3. Quality attributes (NFR)

| ID | Requirement | Verification method |
|----|-------------|---------------------|
| NFR-01 | Compile < 2,000 entries in < 5 s (dev hardware) | Benchmark test, blocking at > 2× regression |
| NFR-02 | Any single GUI action responds < 300 ms (localhost round-trip) excluding compile | Route benchmark in CI (Linux) |
| NFR-03 | Zero leaks/UB: all tests clean under ASan + UBSan | Sanitizer CI job, blocking |
| NFR-04 | Determinism: identical input ⇒ identical report content (clock injected) | Golden files |
| NFR-05 | **Portability: Linux GCC 12+/Clang 15+ (dev/CI) and MSVC 2022 `/std:c++20 /permissive-` (deliverable) both build warning-free** | Three compiler CI jobs; Windows job green is a release precondition |
| NFR-06 | UTF-8 end-to-end (names/notes with accents, CJK, emoji) across CSV→DB→HTML incl. Windows paths | Characterization tests + Windows manual QA |
| NFR-07 | Crash safety: kill mid-import/compile leaves consistent DB; backend restart recovers (journal/WAL cleanup) | Fault-injection tests; Windows relaunch test |
| NFR-08 | No non-localhost network access, no telemetry, no auto-updates without consent | Code-review gate + CI grep for socket/symbols outside the HTTP adapter |
| NFR-09 | CLI exit-code contract 0/1/2/3; GUI mirrors every error as actionable message (what/why/how) | Contract tests; GUI message audit checklist |
| NFR-10 | Windows deliverable is portable (unzip-and-run: single exe + templates; no registry writes; no admin rights needed) | Clean-VM manual QA; installer optional |
| NFR-11 | First launch on Windows: firewall prompt behavior documented; if prompted, app still functions after allow | Windows manual QA checklist |

### 4. Operational requirements (OR)

| ID | Requirement |
|----|-------------|
| OR-01 | **Dev environments:** Linux (Ubuntu 22.04 LTS+ or equivalent) — all developer machines and CI. **Runtime environment (primary):** Windows 10/11 workstation for the administrator |
| OR-02 | Deliverable on Windows: portable package (exe + templates + README quickstart); config + data dir under `%LOCALAPPDATA%` or user-chosen |
| OR-03 | Linux binaries remain available (headless ops, CI tooling) — same feature set via CLI |
| OR-04 | Database remains openable with any standard SQLite client (emergency access) on both platforms |
| OR-05 | All state in one data directory per platform; uninstall = delete directory |
| OR-06 | Browser support: current Chrome and Edge on Windows (GUI-12/GR; older browsers unsupported) |

### 5. Traceability

FR/CSV/GR/NFR IDs map 1:1 to test names (e.g. FR-40 → `CsvRoundTripProperty`, CSV-02 → `CrlfBomToleranceTests`, GR-03 → `RouteContractTests`, NFR-05 → enforced by CI matrix). The test plan enumeration lives in `docs/testing.md`, assembled as tests land.

---

## Part II — Implementation Toolchain

### 6. Development environment (Linux-first)

| Component | Recommendation | Notes |
|-----------|----------------|-------|
| Primary dev OS | Ubuntu 22.04 LTS+ (or equivalent); WSL2 acceptable with caveats below | CI mirrors this environment |
| IDE / editor | CLion or VS Code + C/C++ Extension Pack + CMake Tools | Both consume `CMakePresets.json` — the single source of build truth |
| Compiler (dev/CI, Linux) | GCC 12+ or Clang 15+; Clang preferred locally (diagnostics + tidy consistency) | CI runs both |
| Compiler (Windows target) | MSVC v19.30+ (VS 2022), `/std:c++20 /permissive-` | Maintained via the CI Windows job; locally via a Windows machine or VM when needed |
| **WSL2 note (if used)** | WSL2 can build and test everything, but do **not** treat it as Windows-runtime proof — the deliverable must be validated on real Windows (clean VM or physical) per release | Explicitly out of the "tested on Windows" claim |
| Debugger | GDB/LLDB (Linux); VS debugger (Windows QA) | Hardened `assert()` in debug builds |
| VCS | Git; GitHub/GitLab with protected `main` | Workflow §8 |

### 7. Build system, dependencies & cross-platform strategy

**CMake ≥ 3.22**, `CMakePresets.json` defines: `linux-debug`, `linux-release`, `linux-sanitize`, `linux-coverage`, `windows-release` (VS 2022 generator). Preset names are referenced verbatim by QA_HANDBOOK — renaming a preset requires updating that document.

```cmake
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  add_compile_options(/W4 /permissive- /WX)     # conformance mode is non-negotiable
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endif()
```

**Cross-platform rules (binding, checked in review):**

1. All file/path handling via `std::filesystem::path`; no string-concatenated separators; no hardcoded `/` in paths destined for Windows.
2. All text I/O UTF-8 in memory; BOM stripped on read, emitted per CSV-01 on Windows-facing templates; no locale-dependent `std::isspace`-style calls in parsing (use explicit ASCII/Unicode rules).
3. Line endings: writers choose deliberately per artifact (CRLF for Windows templates; LF elsewhere); readers accept both. `.gitattributes` enforces `*.cpp,*.h text eol=lf` and treats fixtures as binary-safe where relevant.
4. No platform-conditional business logic; `#ifdef _WIN32` confined to `util/platform/` (data-dir resolution, browser launch, single-instance lock). Any new ifdef is a review event.
5. Vendor SQLite amalgamation; embed GUI assets; pin exact dependency versions (no floating tags) — hermetic, reproducible builds on both platforms.

**Dependencies (pinned):**

| Dependency | Policy | Purpose |
|------------|--------|---------|
| SQLite3 | Vendored amalgamation (pinned) | Storage |
| cpp-httplib or Crow | Pinned tag, FetchContent | Localhost GUI server (header-heavy; no build chain) |
| Catch2 | v3.x pinned | Tests |
| {fmt} | Pinned; only if toolchain `std::format` incomplete | Formatting fallback |
| ccache | System tool; local + CI (except sanitizer jobs) | Speed |

### 8. Source control workflow

Unchanged from v1.0 (trunk-based, Conventional Commits, branch = requirement ID), with platform additions to the **PR checklist (blocking)**:

- Tests added mapping to FR/CSV/GR IDs
- clang-format + clang-tidy clean (Linux)
- Sanitizer job green
- **Windows build job green (compile-only at PR time; full Windows test/QA per release)**
- Golden files updated deliberately (diff reviewed)
- Any `#ifdef _WIN32` or new platform code: called out explicitly in the PR description

### 9. Static analysis & code hygiene

Same gates as v1.0 (clang-tidy curated set, clang-format `ColumnLimit: 100`, named `// NOLINT` suppressions only) plus:

- `include-what-you-use` advisory locally
- CI grep gate: forbidden platform APIs outside `util/platform/` (e.g. raw `winsock`/`WinMain` references outside the launch shell/HTTP adapter)
- Warnings-as-errors enforced on **both** toolchains — MSVC warnings count as much as GCC's

### 10. Testing strategy

Layered as v1.0 (unit ~60% / integration ~25% / e2e ~10% + goldens + property tests), with these platform-specific extensions:

1. **GUI route tests (new layer, Linux, headless):** the HTTP adapter is tested as a contract — real server instance on an ephemeral port, requests via a tiny test client, JSON payload assertions. No browser needed; this is why Linux CI can fully cover the GUI backend.
2. **Cross-platform CSV matrix:** fixtures covering {BOM, no-BOM} × {CRLF, LF} × {Excel-resaved, LibreOffice-resaved, plain} on import; emission verified byte-wise for CSV-01/02. On Linux CI this runs synthetically; the *real Excel* round-trip (CSV-05) is a **manual Windows release gate**.
3. **Path-handling tests:** data-dir resolution per platform (`%LOCALAPPDATA%` vs `$HOME`), injected as a platform adapter — tested with virtualized environment variables on Linux.
4. **Windows release QA (manual, per release):** clean Windows 10 VM checklist — clean-install, launch→browser opens, full monthly cycle with real Excel round-trip, firewall prompt, backup to USB path, relaunch after `taskkill` (crash recovery), Edge and Chrome.

**Mandatory edge-case suite:** as v1.0, plus BOM/CRLF matrix above and Windows path fixtures (spaces in data-dir path, non-ASCII username under `%LOCALAPPDATA%`).

**Coverage:** ≥ 85% on `validation/`, `rendering/calendar/`, `services/`; route handlers ≥ 80%; `main.cpp` and platform shims excluded.

### 11. Debugging, profiling & diagnostics

As v1.0 (`--verbose`, `--dry-run`, injected clock, `perf` on Linux) with additions:

- `serve --verbose` logs every route hit + payload size + duration — primary GUI troubleshooting tool; a screenshot of this log accompanies GUI bug reports
- GUI issues reproduce headlessly: convert the failing GUI action to its route + payload (api.md) and replay via route tests — no Windows needed to debug 90% of GUI defects
- Windows-specific faults (launch shell, browser open, firewall): debug on the Windows QA VM only; `DebugView` for early-launch tracing if needed; document findings in the runbook
- SQLite `EXPLAIN QUERY PLAN` before any index work (measured hot paths only)

### 12. CI/CD pipeline (stages)

1. **build matrix** — {ubuntu-gcc12, ubuntu-clang15, **windows-msvc2022**} × {debug where applicable, release}; Windows job = configure + build + compile-only smoke
2. **quality** — clang-format check, clang-tidy, zero-warning assertion (Linux)
3. **test** — unit + integration + **GUI route tests** on Linux jobs; **sanitizer job (ASan+UBSan) on Linux, blocking**
4. **e2e + goldens** — CLI + serve-mode route e2e on fixtures; golden comparison
5. **benchmark** — NFR-01/NFR-02 timing gates on release build (Linux), PR-commented, blocking at 2×
6. **package** — on tag: **Windows portable zip (exe + templates + README)** via the windows-msvc job + Linux tar.gz; checksums; GitHub Release. Package contents verified by a packaging test (unzipped artifact launches under a clean environment)

Duration target: ≤ 12 min full pipeline (ccache cached; Windows job uncached until proven necessary).

### 13. Delivery & deployment

- **Windows deliverable (primary):** portable zip — `academy.exe` (assets embedded) + `templates/` + quickstart README. No installer in v1 (installer + auto-update = Phase 2). Config/data under `%LOCALAPPDATA%\AcademyReports\`.
- **Linux artifact (secondary):** tar.gz with CLI-first binary (GUI available via `academy serve`).
- **Upgrades:** migrations run idempotently on first command/launch of a new version; automatic pre-upgrade DB copy (`academy.db.bak-vX.Y.Z`) enforced in code on both platforms.
- **Rollback:** unsupported across schema versions; restore from `.bak` (documented in the Windows runbook).
- **Support story:** the admin's GUI "About / diagnostics" screen exports a support bundle (versions, recent import logs, settings — no student data) to attach to help requests.

### 14. Documentation deliverables (engineering-owned)

| Document | Audience | Platform focus |
|----------|----------|----------------|
| `README.md` — build-from-source ≤ 5 commands, presets table | Developers | Linux |
| `docs/api.md` — GUI route contract (endpoint, payload, error shapes) | Developers/testers | Platform-neutral |
| `TEACHER_GUIDE.md` — Excel CSV filling, 1 page, screenshots | Teachers | **Windows/Excel** |
| `ADMIN_RUNBOOK.md` — launch, firewall prompt, monthly ops, warning resolution, backup/restore, diagnostics export | Administrators | **Windows** |
| `docs/testing.md` — suite layout, goldens regeneration, Windows release QA checklist | Developers/QA | Both |
| `docs/adr/0001-admin-gui.md` (+ subsequent ADRs) | Maintainers | — |

### 15. Engineering Definition of Done (per feature)

- [ ] Requirement IDs implemented traceable in the PR; mapped tests exist and pass (incl. route tests if GUI-visible)
- [ ] Sanitizer-clean, tidy-clean, format-clean (Linux); **Windows build job green**
- [ ] CLI contract (`--help`, exit codes, `--dry-run`, `--verbose`) wired for touched commands; GUI parity holds (GR-10)
- [ ] If CSV behavior touched: BOM/CRLF matrix tests updated; if Windows-facing output changed: Excel round-trip noted for the release gate
- [ ] Golden files updated deliberately if report format changed (diff reviewed)
- [ ] `docs/api.md` updated for any route change; ADR written for non-obvious decisions
- [ ] Runbook/teacher guide updated if operator- or teacher-facing behavior changed
