# Academy Monthly Report System — Architecture & Product Specification

**Document version:** 1.6
**Date:** December 2026
**Role:** Senior System Architect
**Status:** Design approved; implementation in progress
**Changelog v1.6 (implementation note):** The **class** is now the **year group** — there is no separate class id to enter. Roster import takes no `--class`; each student is filed under their own `year_of_study` (`class_id = year_of_study`), so one combined CSV covering every year imports in a single pass (CLI `import-roster <file>`, HTTP `POST /api/roster`). Submissions and the admin GUI are scoped by **year**: CLI `import --year N`, HTTP `POST /api/submission?year=N&period=…`. The report shows a single `(year N)` per student and coverage per year. No schema change — the `class_id` column is retained (still equal to the year) so a future subject × year class split can reuse it.
**Changelog v1.5 (implementation note):** The per-class **teaching calendar** (an explicitly entered list of the days a class met, §4/FR-20, registered via `set-calendar`) was replaced by a **weekday rule**: class days are every **weekday (Mon–Fri)** of the reporting month, minus an **academy-wide list of holiday/closed dates** set once per period (`set-holidays --period YYYY-MM [--days …]`, HTTP `POST /api/holidays?period=…`). Weekends and holidays are "No class"; a missed weekday is "Absent"; a mark on a weekend/holiday is "off-calendar" — attendance semantics (§5.2) and the compiled report are otherwise unchanged. Consequence: **FR-56 is retired** — compile no longer refuses for a missing calendar, since weekday class days always exist. The old `teaching_days` table is superseded by `holidays(period, day)` (migration v4; v3 kept but unused, migrations being append-only).
**Changelog v1.4 (implementation note):** The teacher **submission** format shipped differently from §4.3/FR-30. Instead of a per-row `attended_days` list of ISO dates, submissions are a **wide monthly attendance grid**: columns `Turma, student_name, Total, 1..31, notes`, with an **`X`** in a day column marking attendance (`Turma`/`Total` ignored; the class is supplied out-of-band via `--class`). The import maps marked day columns to days of the reporting month (rejecting marks on non-existent days). Roster registration, the data model, attendance semantics (§5.2) and the compiled report are unchanged. The `attended_days` description in §4.3/FR-30 reflects the original design, not the current importer — see `Docs/CLI_GUIDE.md` for the shipped format.
**Changelog v1.3:** **Platform split adopted — development on Linux, administrative operation on Windows.** The admin interface is now a **local GUI (browser-based admin application served by the C++ backend on localhost)** used on the Windows workstation, coexisting with the CLI. Added §6.4 (GUI architecture decision), FR-GUI requirements, Windows runtime/deployment requirements, Excel/UTF-8 BOM handling for CSV templates, updated stack, roadmap, risks, and DoD.
**Changelog v1.2:** Language baseline raised to **Modern C++ (C++20)**; §7.1 engineering standards added.
**Changelog v1.1:** Report contents redefined — attendance calendar per student/subject and additional notes replace the numeric-grade model; teaching-calendar concept introduced.

---

## 1. Executive Summary

The academy needs a centralized, standardized system through which teachers submit structured evaluations for each of their students. The system consolidates these submissions into an automatic **monthly report**, organized **per student**, and grouped **by subject and year of study** (e.g. "Maths — 8th grade", "Maths — 9th grade").

Each student's monthly report per subject contains two things:

1. **An attendance calendar** — the days of the month on which the student attended that subject's classroom, rendered as a month grid (attended / absent / no class).
2. **Additional notes** — free-form observations written by the teacher.

The product is built in **Modern C++ (C++20)** and backed by an embedded **SQLite** database. It has **two presentation surfaces over one core**:

- **Admin GUI** — a browser-based application served locally by the C++ backend (localhost HTTP), **used by the administrator from the Windows workstation**. All monthly operations (rosters, calendars, template download, submission upload, compilation, report viewing) happen here, point-and-click.
- **CLI** — retained for power users, automation, and support/diagnostics. Same services, same database.

Teachers continue submitting through **CSV templates** (filled in Excel or LibreOffice on Windows); an optional teacher web portal remains a Phase 3 possibility.

**Platform statement (binding):**
- **Development platform:** Linux (primary build, test, and CI environment).
- **Administrative runtime platform:** Windows 10/11 workstation — the admin GUI runs there as a single executable, UI accessed via the default browser.
- The core (domain, services, storage) is platform-neutral; only packaging and a thin OS layer differ.

**Core principle:** teachers only ever handle a student's *name* and *year of study*. The system internally maintains hidden, unambiguous identifiers to guarantee correctness.

---

## 2. Problem Statement & Goals

### 2.1 Problem

Today, each teacher reports on students in their own format and channel. Compiling the final monthly report is manual: collecting submissions, merging them per student, reconciling inconsistencies, and formatting the document. This is slow, error-prone, and does not scale.

### 2.2 Product goals

| # | Goal | Success criterion |
|---|------|-------------------|
| G1 | Single standardized input format for all teachers | One CSV template accepted system-wide (Excel-compatible) |
| G2 | Automatic monthly report compilation | Report generated with a single action (GUI button or CLI command), zero manual merging |
| G3 | Traceability | Every attendance mark and note traceable to a teacher submission |
| G4 | Error prevention | No entry can attach to the wrong student; mismatches surface as warnings before compilation |
| G5 | Reporting by subject and year of study | Reports groupable/filterable by subject and grade |
| G6 | Low teacher friction | Teacher fills only: student name, year, attended days, notes — in Excel |
| G7 | Reliable attendance record | Attendance validated against the class teaching calendar; absences computable |
| G8 | Non-technical administrator experience | Admin completes the full monthly cycle in the GUI on Windows, without a terminal |

### 2.3 Non-goals (explicitly out of scope for v1)

- Online/hosted teacher portal (deferred to Phase 3; GUI serves admin only)
- Automated PDF typesetting (HTML → print-to-PDF via browser is acceptable for v1)
- Numeric grading scales, weighted averages, or academic performance analytics (possible Phase 2 addition)
- Multi-academy tenancy
- Parent-facing portals or notifications
- Justification/excuse workflow for absences (absences are computed, not annotated)
- Remote/web deployment of the admin GUI (localhost-only in v1; a hosted server is a separate architectural exercise)

---

## 3. Actors & User Journeys

### 3.1 Actors

- **Administrator (Academy staff)** — owns the system. Works on a **Windows workstation** and operates the system **through the admin GUI** (browser-based, served locally). Registers students, defines classes and teaching calendars, downloads templates, uploads teacher submissions, resolves validation warnings, compiles, reviews, and publishes reports.
- **Teacher** — receives a pre-filled CSV template per class (opened in Excel on Windows), marks each student's attended days and writes notes, returns the file (email/shared drive).
- **Student** — passive data subject; appears in reports by name and year of study.

### 3.2 Administrator journey (monthly cycle — all steps in the GUI on Windows)

1. **Launch** — double-click the application; it starts the local backend and opens the admin UI in the default browser.
2. **Open the period** — create the reporting period (e.g. November 2026).
3. **Define teaching calendars** — per class, pick the days the class met (date-picker/grid; or import from CSV).
4. **Download templates** — one Excel-compatible CSV per class/teacher, pre-filled with roster and teaching days.
5. **Collect submissions** — receive completed CSVs back from teachers (email, shared drive).
6. **Upload & validate** — drag-and-drop the file into the GUI; resolve flagged issues (unknown names, off-calendar dates, duplicates) inline in the validation screen.
7. **Compile** — one click.
8. **Review & publish** — inspect the report preview in the GUI, check coverage flags, download the HTML report / print to PDF, distribute.

### 3.3 Teacher journey (unchanged in v1.3)

1. Receives a template file listing exactly their students (copy-paste names, not typing) plus the class's teaching days for reference.
2. For each student: marks the attended days and writes the additional notes.
3. Returns the file to the administrator.

**Design decisions:**
- The teacher never interacts with the system directly. The CSV file *is* the teacher interface — Excel-compatible, robust on Windows (UTF-8 with BOM, CRLF-tolerant parsing — see §4.3).
- The admin never needs a terminal. The CLI exists for setup automation, bulk operations, and support diagnostics; every CLI capability is reachable from the GUI.

---

## 4. Functional Requirements

### 4.0 FR-GUI — Admin GUI (new in v1.3)

The GUI is the admin's primary interface on Windows. Screens map 1:1 to the CLI commands; both call the same services.

| ID | Requirement | Priority |
|----|-------------|----------|
| GUI-01 | Launching the application starts the local backend and opens the admin UI in the default browser at `http://localhost:<port>` | M |
| GUI-02 | Dashboard screen: current period, per-class submission status (received/pending), coverage summary, pending warnings | M |
| GUI-03 | Roster screen: import roster CSV, view/edit students (name, year of study), deactivate students | M |
| GUI-04 | Calendar screen: per class per period, pick teaching days (month-grid picker) or import via CSV; replaces atomically | M |
| GUI-05 | Templates screen: download pre-filled CSV per class per period | M |
| GUI-06 | Submissions screen: drag-and-drop CSV upload; runs validation; displays row-by-row results (accepted / warning / rejected with reason and row number); off-calendar dates highlighted for reconciliation | M |
| GUI-07 | Compilation screen: run compile for the period; show progress; on success open/download the report; display coverage flags | M |
| GUI-08 | Report preview: view the generated HTML report inside the GUI; "Print to PDF" via the browser | M |
| GUI-09 | History screens: past periods, import logs per batch, attendance summaries | S |
| GUI-10 | The GUI binds to localhost only; no remote access; no credentials in v1 (single-admin workstation assumption — revisit in Phase 2 if hosted) | M |
| GUI-11 | Every GUI action has a CLI equivalent (parity requirement, enables testing/automation) | M |
| GUI-12 | GUI works on Windows with Chrome and Edge (current versions), window-managed by the browser; native shell only launches it | M |

### 4.1 FR-1 — Student registration

- Students are registered by: **full name** + **year of study** (1–12, or the academy's numbering).
- The system assigns an internal auto-incremented ID at registration.
- Registration happens via admin roster import (CSV: `name, year_of_study, class_subject` or one file per class) — through the GUI roster screen or `import-roster`.
- **Duplicate policy:** if a name+year pair already exists in the same class, the import rejects the row with a warning and an explicit instruction to disambiguate (e.g. suffix "Miguel Costa (2)").

### 4.2 FR-2 — Class definition & teaching calendar

- A **class** = subject × year of study (e.g. Maths × 8th grade) with one or more assigned teachers.
- Classes are defined by the administrator before each school term/year.
- Class days are derived automatically (v1.5): every **weekday (Mon–Fri)** of the reporting month, minus an academy-wide list of **holiday/closed dates** the administrator may register per period (`set-holidays --period 2026-11 [--days 2026-11-25,...]`). No per-class calendar is entered.
- Those derived class days are the reference against which attendance is validated and absences are computed.

### 4.3 FR-3 — Template generation (Windows/Excel-hardened)

- Trigger: GUI templates screen (`template --class <id> --period YYYY-MM` on the CLI).
- Output: one CSV per class, pre-filled with:
  - Header metadata: subject, year, teacher name, period, and the class's teaching days.
  - One row per enrolled student: `student_name, year_of_study, attended_days, notes` — with `attended_days` and `notes` empty.

**CSV row format (teacher-facing):**

```csv
student_name,year_of_study,attended_days,notes
Ana Ribeiro,8,2026-11-03;2026-11-05;2026-11-10,"Participates actively; struggled with fractions homework."
Miguel Costa,8,2026-11-05,"Missed first session. Good progress overall."
```

**Windows/Excel compatibility requirements (binding):**

| ID | Requirement |
|----|-------------|
| CSV-01 | Templates are encoded **UTF-8 with BOM** — accented names display correctly when opened in Excel on Windows |
| CSV-02 | Files use CRLF line endings on the Windows template path (parser accepts CRLF, LF, and BOM-prefixed files on import — both directions) |
| CSV-03 | Semicolon-separated attendance lists chosen deliberately: Excel does not treat `;` as a CSV delimiter in most locales, so the list survives opening/saving |
| CSV-04 | Notes are quoted per RFC 4180; the writer quotes defensively (embedded commas, quotes, newlines) |
| CSV-05 | Round-trip mandate: a template opened and re-saved by Excel must still import correctly (automated test + manual QA gate) |

### 4.4 FR-4 — Import & validation of teacher submissions

Trigger: GUI drag-and-drop upload (`import --period YYYY-MM <file.csv>` on the CLI).

Validation rules, applied at import time (fail loudly, never silently repair):

| Rule | Severity |
|------|----------|
| File matches expected template (columns, header metadata) | Blocker |
| Student name matches roster for the declared class (case-insensitive, trimmed) | Blocker if no match; Warning if fuzzy/partial match suggested |
| Year of study matches roster | Blocker |
| Attended-day dates parse as valid ISO dates | Blocker |
| Attended dates fall within the reporting period's month | Blocker |
| Attended dates belong to the class teaching calendar (a day the class actually met) | **Warning** — teacher may know of an extra session the admin forgot to register; flagged for reconciliation, not auto-rejected |
| Duplicate dates within one student's attended list | Blocker |
| Notes length ≤ configured maximum (e.g. 1000 chars) | Warning |
| Duplicate submission for same (student, class, period) from the same file | Blocker; duplicates across files → Warning with keep/replace decision (GUI prompt / `--replace-existing`) |
| Missing students (roster student absent from file) | Warning at compile time |

Every import produces an **import log** (visible in the GUI submissions screen and via `import-log`): rows accepted, rejected (with reason + row number), and warnings. Nothing partially accepted silently: a file is imported transactionally — either all valid rows are committed or the admin explicitly accepts with warnings.

### 4.5 FR-5 — Compilation

Trigger: GUI compilation screen (`compile --period YYYY-MM [--subject X] [--year N]`).

- For each student: gather attendance + notes across all their classes for the period.
- Per-student, per-class section:
  - **Month-grid calendar** for the reporting period: each day marked *attended*, *absent* (teaching day without attendance), or *no class* (non-teaching day). Rendered as a compact calendar table (weeks as rows), with an attended/expected count (e.g. "8/10 sessions").
  - **Additional notes** block with the teacher's name and the notes text.
- Report sections ordered by **subject, then year of study**, then student name (alphabetical).
- **Completeness flagging:** coverage summary — per class, students with entries vs. total enrolled (e.g. "Maths 8th grade: 13/15"), plus unresolved attendance warnings. Incomplete classes do not abort compilation; they are flagged.
- Output: one HTML document per period (optionally per subject×year grouping) with embedded CSS, print-optimized (A4, page breaks between students/sections). Viewed in the GUI preview and/or opened in the browser on Windows.

### 4.6 FR-6 — Export, archiving & backup

- Compiled reports stored under `<data-dir>/reports/YYYY-MM/` with deterministic filenames.
- Per-class sub-reports supported (`export --class "maths-8"`).
- Historical periods queryable in the GUI history screens and via `list-periods`, `coverage-report --period YYYY-MM`, `attendance-summary --period YYYY-MM --class X`.
- **Backup (GUI-guided):** one-click "Back up data folder" copies `academy.db` + reports to a chosen location (USB/network drive); the GUI reminds after each compile if no backup exists for the period. (Windows-hostile-to-scripting admins are a real user group; backup must not require PowerShell.)

---

## 5. Data Model (SQLite)

Embedded, single-file database (`academy.db` in the data directory). Unchanged from v1.2 except notes below.

```sql
PRAGMA foreign_keys = ON;

CREATE TABLE periods (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    year        INTEGER NOT NULL,
    month       INTEGER NOT NULL CHECK (month BETWEEN 1 AND 12),
    opened_at   TEXT    NOT NULL DEFAULT (datetime('now')),
    UNIQUE (year, month)
);

CREATE TABLE students (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    full_name       TEXT    NOT NULL,
    year_of_study   INTEGER NOT NULL CHECK (year_of_study BETWEEN 1 AND 12),
    active          INTEGER NOT NULL DEFAULT 1,
    created_at      TEXT    NOT NULL DEFAULT (datetime('now'))
);

CREATE TABLE subjects (
    id   INTEGER PRIMARY KEY AUTOINCREMENT,
    name TEXT NOT NULL UNIQUE          -- e.g. 'Maths'
);

CREATE TABLE teachers (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    full_name  TEXT NOT NULL,
    active     INTEGER NOT NULL DEFAULT 1
);

CREATE TABLE classes (
    id             INTEGER PRIMARY KEY AUTOINCREMENT,
    subject_id     INTEGER NOT NULL REFERENCES subjects(id),
    year_of_study  INTEGER NOT NULL,
    UNIQUE (subject_id, year_of_study)
);

CREATE TABLE class_teachers (
    class_id    INTEGER NOT NULL REFERENCES classes(id),
    teacher_id  INTEGER NOT NULL REFERENCES teachers(id),
    PRIMARY KEY (class_id, teacher_id)
);

-- Teaching calendar: days a class was scheduled to meet, per period
CREATE TABLE teaching_days (
    class_id    INTEGER NOT NULL REFERENCES classes(id),
    period_id   INTEGER NOT NULL REFERENCES periods(id),
    day         TEXT    NOT NULL,        -- ISO date 'YYYY-MM-DD'
    PRIMARY KEY (class_id, period_id, day)
);

CREATE TABLE enrollments (
    student_id  INTEGER NOT NULL REFERENCES students(id),
    class_id    INTEGER NOT NULL REFERENCES classes(id),
    PRIMARY KEY (student_id, class_id)
);

CREATE TABLE import_batches (
    id            INTEGER PRIMARY KEY AUTOINCREMENT,
    period_id     INTEGER NOT NULL REFERENCES periods(id),
    file_name     TEXT NOT NULL,
    imported_at   TEXT NOT NULL DEFAULT (datetime('now')),
    rows_ok       INTEGER NOT NULL,
    rows_rejected INTEGER NOT NULL,
    log           TEXT                     -- full validation log
);

CREATE TABLE teacher_entries (
    id            INTEGER PRIMARY KEY AUTOINCREMENT,
    class_id      INTEGER NOT NULL REFERENCES classes(id),
    student_id    INTEGER NOT NULL REFERENCES students(id),
    period_id     INTEGER NOT NULL REFERENCES periods(id),
    teacher_id    INTEGER NOT NULL REFERENCES teachers(id),
    notes         TEXT,                    -- 'space for additional notes'
    submitted_at  TEXT    NOT NULL DEFAULT (datetime('now')),
    import_batch  INTEGER REFERENCES import_batches(id),
    UNIQUE (class_id, student_id, period_id, teacher_id)
);

-- Attendance: the days the student attended the subject classroom
CREATE TABLE attendance_days (
    entry_id   INTEGER NOT NULL REFERENCES teacher_entries(id) ON DELETE CASCADE,
    day        TEXT    NOT NULL,          -- ISO date 'YYYY-MM-DD'
    PRIMARY KEY (entry_id, day)
);
-- Optionally: attendance_flags(entry_id, day, flag) where flag ∈ {'on_calendar','off_calendar'}
```

**Key integrity decisions**

- `UNIQUE (class_id, student_id, period_id, teacher_id)` — structural guarantee against duplicate evaluations; re-importing an updated file requires an explicit replace decision, never an implicit overwrite.
- Attendance days live in their own table keyed to the entry — a set, not a string, so "which students attended on Nov 5" is a one-line query.
- Dates stored as ISO text (lexicographic = chronological in SQLite); in C++ they are `std::chrono::year_month_day`, converted at the storage boundary only.
- All joins use surrogate IDs; names are display data only.
- Foreign keys enforced at DB level; deleting an entry cascades its attendance rows.
- **Path/data-dir note (Windows):** the data directory location is configurable; default `%LOCALAPPDATA%\AcademyReports\` on Windows, `~/.local/share/academy-reports/` on Linux dev machines. All paths handled via `std::filesystem::path` — no string concatenation of separators.

### 5.1 Name matching algorithm (import time)

1. Normalize: trim, collapse internal whitespace, casefold (Unicode-aware).
2. Exact normalized match against roster of the declared class → accept.
3. Otherwise, try: ignore middle names/initials; accent-insensitive comparison (NFD fold); transposed first/last name.
4. Single confident candidate → accept with **Warning** (logged decision).
5. Ambiguous or none → **reject row**, list nearest candidates in the validation results (GUI) / import log (CLI) for the admin to fix manually.

Rationale: accepting unverified fuzzy matches silently is how a note ends up on the wrong child's report. Warnings are cheap; wrong attribution is not.

### 5.2 Attendance semantics (binding definitions)

- **Attended** — date present in the student's `attendance_days` for that entry.
- **Absent** — date in the class's `teaching_days` for the period but *not* in the student's attended set.
- **No class** — any other day of the month.
- **Off-calendar attendance** — attended date not in `teaching_days`: kept in the DB, flagged in validation results, rendered distinctly in the report until the admin reconciles (adds the day to the calendar or confirms removal). The system never deletes teacher data on its own.

---

## 6. System Architecture

### 6.1 Layered view

```
┌────────────────────────────────────────────────────────────┐
│  PRESENTATION (two adapters, one core)                     │
│                                                            │
│  Admin GUI adapter            CLI adapter                  │
│  (embedded HTTP server +      (main.cpp: arg parsing,      │
│   browser UI assets;          commands, exit codes)        │
│   runs on Windows workstation │ (any platform; support &    │
│   via default browser)        automation)                  │
└──────────────┬─────────────────────────┬───────────────────┘
               │                         │
┌──────────────▼─────────────────────────▼───────────────────┐
│  Application services                                      │
│  RosterService · CalendarService · TemplateService ·       │
│  ImportService · CompileService · ExportService ·          │
│  BackupService                                             │
└───────┬───────────────────────────┬────────────────────────┘
        │                           │
┌───────▼────────┐   ┌──────────────▼───────────────────────┐
│  Domain model  │   │  Ports (concepts/interfaces)         │
│  Student,Class,│   │  IRepository, ITemplateRenderer,     │
│  TeacherEntry, │   │  ICalendarRenderer, ILogger, IClock  │
│  TeachingCal,  │   └──────────────┬───────────────────────┘
│  Period, ...   │                  │
│  (pure, no IO) │   ┌──────────────▼───────────────────────┐
└───────┬────────┘   │  Adapters                            │
        │            │  SqliteRepo (storage)                │
┌───────▼────────┐   │  CsvIO (parse/emit, UTF-8 BOM/CRLF)  │
│  Validation    │   │  HtmlRenderer (templating +          │
│  (pure logic:  │   │    month-grid calendar)              │
│  names, dates, │   │  HttpServer (thin, localhost-only)   │
│  entry rules)  │   └──────────────────────────────────────┘
└────────────────┘
```

**Dependency rule (unchanged and reinforced):** `domain`, `validation`, and month-grid rendering are pure. Services depend on domain + ports. The GUI adapter and CLI adapter are peers — neither contains business logic; **GUI-11 parity is enforced by having both call identical service methods**.

### 6.2 GUI architecture decision (ADR summary — full ADR in `docs/adr/0001-admin-gui.md`)

**Decision:** the admin GUI is a **browser-based application served from the C++ backend over localhost**, using a small embedded HTTP server (e.g. Crow or cpp-httplib) + static UI assets (HTML/CSS/JS, framework-light or vanilla), launched automatically in the default browser.

**Why not a native GUI toolkit (Qt)?**

| Criterion | Browser UI (chosen) | Qt Widgets |
|-----------|--------------------|------------|
| Dev on Linux, run on Windows | Identical code and tests both sides; Chromium/Edge absorb OS differences | Cross-platform but per-OS behavior quirks; larger Windows packaging |
| Dependency weight on the C++ build | Small (one header-heavy HTTP lib + static assets) | Large toolkit; licensing considerations (LGPL dynamics) |
| Report preview | The report *is* HTML — previews natively; print-to-PDF is the browser's native flow | Requires embedding a web view anyway |
| Phase 3 teacher portal synergy | Same serving technology extends to teachers later | Divergent stacks |
| Offline requirement | Fully offline: server binds localhost, assets embedded in the binary | Fully offline |

**Security posture (v1):** bind to `127.0.0.1` only; no authentication (single-admin workstation assumption — stated as a risk); no data leaves the machine; CSRF surface minimal on localhost but requests are same-origin anyway; upload size limits enforced.

**Why not a separate Python/Electron frontend?** One codebase, one language, one deployment artifact — the whole point of the C++ core. The UI assets are embedded into the executable (compiled-in string/table resources), keeping "single binary + data dir" delivery.

### 6.3 Project structure (repository layout)

```
academy-reports/
├── CMakeLists.txt
├── CMakePresets.json            # linux-debug / linux-release / linux-sanitize / windows-release …
├── .clang-format / .clang-tidy
├── docs/
│   ├── ARCHITECTURE.md          (this document)
│   ├── SRS_DEVELOPMENT.md       (requirements & toolchain)
│   ├── QA_HANDBOOK.md           (testing & debugging commands)
│   ├── TEACHER_GUIDE.md         (Excel CSV filling — 1 page)
│   ├── ADMIN_RUNBOOK.md         (Windows-oriented ops manual)
│   └── adr/                     (decision records, e.g. 0001-admin-gui)
├── src/
│   ├── main.cpp                 # CLI dispatch (also hosts `serve` command that starts GUI backend)
│   ├── cli/                     # argument parsing, help texts
│   ├── gui/                     # Admin GUI adapter (presentation #2)
│   │   ├── http/                # thin embedded server wrapper (localhost only)
│   │   ├── routes/              # handlers → service calls (no business logic)
│   │   └── assets/              # HTML/CSS/JS, compiled into the binary
│   ├── domain/                  # Student, Class, Enrollment, TeacherEntry,
│   │                            # AttendanceRecord, TeachingCalendar, Period
│   ├── services/                # RosterService, CalendarService, TemplateService,
│   │                            # ImportService, CompileService, ExportService, BackupService
│   ├── validation/              # name matching, date/period rules, template checks
│   ├── rendering/
│   │   ├── html/                # template loader + substitution renderer
│   │   └── calendar/            # month-grid builder (pure: dates → grid cells)
│   ├── adapters/
│   │   ├── sqlite/              # connection (RAII), repos, migrations
│   │   └── csv/                 # RFC 4180 reader/writer (UTF-8 BOM, CRLF aware)
│   └── util/                    # logging, string normalization, chrono helpers,
│                                # platform/paths (data-dir resolution per OS)
├── include/academy/             # public headers (ports)
├── templates/
│   ├── teacher_template.csv     # master template
│   └── report.html              # report layout with {{placeholders}}
├── tests/
│   ├── unit/                    # validation, domain, calendar grid, CSV edge cases
│   ├── integration/             # repos, import transactionality, migrations
│   ├── gui/                     # HTTP route tests (headless, on Linux): request → response contracts
│   └── integration/e2e/         # full chain incl. compiled binary
├── data/                        # dev database + reports (gitignored)
└── samples/                     # rosters, calendars, filled & broken submissions, excel-resaved fixtures
```

### 6.4 Data flow (monthly cycle, Windows admin edition)

```
Admin (Windows, browser GUI)
  roster upload      ──► RosterService ──► students/classes/enrollments
  calendar picking   ──► CalendarService ─► teaching_days (per class per period)
  template download  ◄── TemplateService ── (UTF-8 BOM CSV) ──► emailed to teachers
                                                            │
                              teacher fills in Excel + returns
                                                            │
  submission upload  ──► ImportService ──validate──► teacher_entries + attendance_days
  reconcile warnings                          (+ import_batches log, flags)
  compile (button)   ──► CompileService ──► HTML report + coverage flags
  preview / print / back up ──► ExportService / BackupService
```

---

## 7. Technology Stack & Rationale

| Concern | Choice | Rationale |
|---------|--------|-----------|
| Language | **C++20** | User requirement; `<chrono>` calendars, `std::format`, `ranges`, `concepts`, `span` (standards in §7.1) |
| Build | CMake ≥ 3.22 + presets | Linux dev presets (debug/release/sanitize/coverage) **plus Windows release presets for the deliverable artifact**; FetchContent/CPM for deps |
| Storage | SQLite 3 | Embedded, single file, ACID; RAII C++ wrapper; vendored amalgamation for hermetic builds |
| Dates | `<chrono>` calendar types (C++20) | Native month/weekday arithmetic for teaching calendars and month grids |
| Formatting | `std::format` ({fmt} fallback) | Compile-time-checked formatting |
| CSV | Hand-rolled RFC 4180 parser | Must also handle **UTF-8 BOM, CRLF, Excel re-save quirks** (CSV-01…05) |
| **Admin GUI server** | **cpp-httplib or Crow (embedded HTTP, localhost-only)** | Tiny dependency; serves API + UI assets from the same binary; testable headless on Linux CI |
| **Admin GUI frontend** | **Vanilla JS / lightweight (e.g. Alpine.js or htmx) + plain CSS** compiled into the binary | No node/npm build chain in a C++ project; minimal attack surface; sufficient for form/grid UI |
| CLI | argparse-style small library or hand-rolled | Support/automation surface; GUI-11 parity |
| Testing | Catch2 v3 (+ route-level HTTP tests for GUI adapter) | Logic, DB, and HTTP contracts all covered in CI on Linux |
| PDF (later) | wkhtmltopdf or headless Chrome | Shell-out; v1 uses browser print |
| Code quality gates | clang-tidy · clang-format · ASan/UBSan · warnings-as-errors | "Modern C++" enforced mechanically (§7.1) |

**Compiler/platform matrix (binding):**

| Role | Platform | Toolchain | Purpose |
|------|----------|-----------|---------|
| Development & CI (primary) | Linux | GCC 12+ / Clang 15+ | All tests, sanitizers, tidy, headless GUI route tests |
| Deliverable build | Windows 10/11 | MSVC 19.30+ (`/std:c++20 /permissive-`) | The admin-workstation binary; produced by CI Windows job |
| (Optional) Ops machine | Linux | GCC 12+ | Headless use by tech-savvy staff; same binary family |

Configure with `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` (MSVC: `/W4 /permissive- /WX`).

### 7.1 Modern C++ engineering standards (binding — unchanged from v1.2, additions noted)

Use: RAII everywhere (SQLite handle, files, HTTP server lifetime); `unique_ptr`/no raw owning pointers; `string_view`/`span` for CSV scanning; `std::chrono::year_month_day` for all dates; `std::format`; ranges for normalization pipelines; concepts for ports; `optional`/`variant` (import outcome sum type); `enum class` + `[[nodiscard]]`; `std::filesystem::path` for **all** path handling — never string-built paths (Windows `C:\…` vs POSIX separators).

Avoid: raw `new`/`delete`, C-style casts, `printf`, magic sentinels, logic macros, non-const globals, implicit narrowing. Exceptions only for exceptional conditions; expected validation failures are returned as data.

Concurrency: still **none** in business logic. The HTTP server runs on its own thread(s) serving requests that serialize through the service layer (SQLite access guarded by a mutex or serialized server — single-admin load makes this trivial; documented and tested). No user-facing parallelism beyond that in v1.

Tooling workflow: `cmake --preset linux-debug && cmake --build --preset linux-debug`, sanitizer preset for test runs, clang-format/tidy gates in CI — see QA_HANDBOOK for every command.

---

## 8. Non-Functional Requirements

| Category | Requirement |
|----------|-------------|
| Performance | Compile a full period (< 2,000 entries) in < 5 s; GUI actions respond < 300 ms (localhost round-trip) |
| Portability | Linux dev builds (GCC/Clang); **Windows deliverable (MSVC)**; reports render identically in Chrome/Edge; grids print correctly on A4 |
| GUI usability | Non-technical admin completes the monthly cycle without documentation; every screen reachable in ≤ 2 clicks; drag-and-drop uploads |
| Reliability | All mutations transactional; crash mid-import leaves DB consistent; RAII resource handling; backend crash recovers cleanly on relaunch (WAL/journal cleanup) |
| Code quality | Zero clang-tidy warnings; sanitizer-clean tests; enforced clang-format |
| Security | GUI binds **localhost only**; no network exposure; no telemetry; uploads size-limited; report HTML is escaped (no XSS from teacher notes) |
| Data protection | Student data is personal data: stays on academy-controlled machines; full-disk encryption (BitLocker on the Windows workstation) recommended; **GUI-guided backups** after each compile |
| Auditability | Import logs retained; reports archived with coverage snapshots; every entry traceable to an import batch |

---

## 9. Error Handling Philosophy

Unchanged from v1.2, with one GUI addition:

1. **Reject at the gate** — import is the single choke point (GUI shows the same verdicts the CLI logs).
2. **Never silently guess identity** — ambiguous names reject with suggestions.
3. **Never silently drop or "fix" teacher data** — off-calendar attendance is kept, flagged, reconciled by a human.
4. **Flag, don't block, incompleteness** — coverage summaries expose gaps.
5. **Transactionality everywhere** — RAII guarantees rollback.
6. **Errors as data, not surprises** — `variant`/`optional` outcomes; exceptions exceptional only.
7. **Machine-readable logs + human-readable messages** — exit codes for CLI (0/1/2/3); **GUI mirrors every CLI error as an actionable on-screen message** ("what happened / why / what to do").

---

## 10. Roadmap

### Phase 1 — MVP (target: 6–7 weeks solo development)

1. Week 1: Skeleton (CMake presets incl. a working Windows build target early, clang-format/tidy, Catch2) + SQLite RAII wrapper + migrations + roster import (CLI + first GUI route).
2. Week 2: Teaching calendars + template generation with **Windows/Excel hardening (BOM, CRLF, round-trip tests)**; GUI calendar screen.
3. Week 3: Import validation engine (names, dates, duplicates, off-calendar flags); GUI upload/validation screen.
4. Week 4: Compilation engine + month-grid rendering + coverage flags; GUI compile/report-preview screens.
5. Week 5: GUI polish (dashboard, history, backup button), Windows packaging (portable zip; installer if time), launch-in-browser shell.
6. Week 6: End-to-end tests, golden files, admin runbook (Windows-oriented), teacher guide.
7. Week 7 (buffer): pilot with one department; fix the inevitable Excel/Windows surprises.

**Sequencing rationale:** the Windows build target is exercised from Week 1, not bolted on at the end — platform surprises surface early, while they're cheap.

### Phase 2 — Hardening (post-pilot)

- Optional numeric grade/assessment column; absence justification workflow; cumulative attendance statistics.
- Windows installer with auto-update or version check; optional authentication if the GUI is ever exposed beyond localhost.
- Automated PDF export; per-student report cards.
- Backup automation/reminders tuning; archival policies.
- Browser-based e2e GUI testing (Playwright) if GUI surface grows.

### Phase 3 — Optional teacher portal

- Extend the same HTTP serving to a hosted or LAN teacher portal (clickable attendance calendars map naturally onto the data model). **Introduces authentication, TLS, and a different threat model — treated as a new project phase with its own ADR, not a GUI checkbox.**
- CSV remains permanently supported as fallback.

---

## 11. Risks & Mitigations

| Risk | Impact | Mitigation |
|------|--------|------------|
| Excel mangles CSVs on Windows (encodings, BOM, delimiter guesses, auto-dates) | Broken imports, teacher frustration | Binding CSV-01…05 requirements; BOM + CRLF templates; semicolon attendance lists; round-trip tests with real Excel; TEACHER_GUIDE with screenshots; import validator pinpoints offending cells |
| Windows-only defects discovered late (paths, permissions, antivirus, firewall prompt on first listen) | Blocked admin on day one | Windows build preset in CI from Week 1; manual Windows QA gate before release; firewall prompt documented in runbook |
| Browser default-quirks (Edge vs Chrome dialogs, file download locations) | Admin confusion | GUI-12 browser support statement; download flows tested on both |
| Localhost GUI assumed safe → later exposed to network | Privacy/security incident | v1 hard-binds 127.0.0.1; ADR documents that any network exposure is a Phase 3 redesign with auth/TLS |
| Uneven C++20 `<chrono>` support on MSVC builds | Build issues on the deliverable | Compiler matrix pinned; Windows CI job green is a release precondition |
| ~~Admin forgets to register the teaching calendar~~ (retired v1.5) | n/a | Class days derive from the weekday rule, so there is no calendar to forget; the admin registers only holidays, which are optional |
| Name collisions (same name + year) | Wrong attribution | Rejection + disambiguation at roster time; IDs internally |
| Late teacher submissions | Incomplete reports | Coverage flags; compile doesn't block; dashboard pending list |
| Database corruption / accidental deletion | Data loss | Daily copy habit via one-click GUI backup + post-compile reminders; reports archived immutable |
| Scope creep | Delayed delivery | Non-goals (§2.3) binding; new ideas go to Phase 2/3 review |
| C++ learning curve / maintenance cost | Slow iteration | Thin adapters, fat pure core; tooling gates; no concurrency in business logic; HTTP layer kept minimal |

---

## 12. Definition of Done (v1.0)

- [ ] Linux development environment fully productive: presets, tests, sanitizers, tidy — all green (QA_HANDBOOK gate).
- [ ] `init` creates the database and loads configuration (subjects, classes, teachers).
- [ ] Roster import registers students from name + year of study only, with duplicate detection (GUI + CLI).
- [ ] Class days derived from the weekday rule; academy holidays registrable per period (`set-holidays` + GUI field); month-boundary validation enforced.
- [ ] Templates downloadable per class per period, **UTF-8 with BOM, Excel round-trip verified**, teaching days included as reference.
- [ ] Submissions importable (GUI drag-and-drop + CLI) with the full validation matrix; off-calendar dates kept and flagged; transactional; actionable per-row messages.
- [ ] Compilation produces a print-ready HTML report grouped by subject → year → student, with month-grid attendance calendars (attended/absent/no-class, attended/expected counts), teacher-attributed notes blocks, coverage summary, and reconciliation flags; viewable in the GUI preview.
- [x] ~~Compile fails clearly when a class has entries but no registered teaching calendar.~~ Retired (v1.5): class days are the month's weekdays, so compile always has them.
- [ ] **Admin GUI runs on Windows 10/11: single-executable launch → browser opens dashboard → full monthly cycle completable without a terminal; localhost-only binding; Chrome and Edge verified.**
- [ ] CLI–GUI parity holds (GUI-11): every GUI action has a CLI equivalent hitting the same service code.
- [ ] GUI-guided backup works (copies DB + reports to a chosen location); post-compile backup reminder active.
- [ ] Reports archived with coverage snapshot; historical periods and attendance summaries queryable (GUI + CLI).
- [ ] Codebase conforms to §7.1: C++20, no raw owning pointers, RAII-wrapped SQLite handle, `std::filesystem` paths, zero clang-tidy warnings, sanitizer-clean tests, clang-format applied.
- [ ] Unit + integration + GUI-route test suite green on Linux CI, **and the Windows release build job is green** (including calendar-grid edge cases: leap Februaries, months starting mid-week).
- [ ] TEACHER_GUIDE.md (Excel-focused) and ADMIN_RUNBOOK.md (Windows-focused: launch, firewall prompt, backup, restore) delivered and piloted with one real department on an actual Windows workstation.

---

*Appendices (config sketch, sample CSV round-trip, calendar-grid mockup, GUI screen inventory) to be attached during Phase 1 implementation. ADR-0001 records the full GUI rationale.*
