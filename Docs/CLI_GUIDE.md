# Academy Reports — CLI Operator Guide

A step-by-step manual for running the monthly reporting cycle from the command
line. No programming needed — just a terminal.

---

## 0. One-time setup

### Get the `academy` program

On a developer machine the binary is built with:

```bash
cmake --preset linux-debug
cmake --build --preset linux-debug -j
```

The program is then at `build/linux-debug/bin/academy`. For convenience, either
add that folder to your `PATH` or copy the binary somewhere handy. In the
examples below `academy` means that program.

Check it runs:

```bash
academy --help        # prints the command list, exits 0
academy --version     # prints the version
```

### The data directory

All state (the database and the compiled reports) lives in **one data
directory**. Pick a location and pass it to every command with `--data-dir`:

```bash
--data-dir /path/to/academy-data
```

If you omit `--data-dir`, the default is `~/.local/share/academy-reports/`.
In the examples below we use `./academy-data` to keep everything in one place.

> **Tip:** use the *same* `--data-dir` for every command in a cycle — that's
> the folder that holds `academy.db`.

### Exit codes (useful in scripts)

| Code | Meaning |
|------|---------|
| `0`  | success |
| `1`  | validation failure (some rows rejected, or compile refused) |
| `2`  | runtime error (e.g. a file could not be opened) |
| `3`  | usage error (bad command or missing/invalid option) |

Check the last command's code with `echo $?`.

---

## The monthly cycle at a glance

```
1. init            create the database (once per data dir)
2. import-roster   register students (each filed under their own year)
3. set-holidays    (optional) mark the days the academy was closed
4. import          load the teachers' filled-in CSVs (per year)
5. compile         produce the HTML report
```

Steps 4 and 5 repeat each month; step 2 whenever the roster changes (step 1 only
on a fresh data directory; step 3 only when there are closed days to record).

---

## 1. `init` — create the database

Run once for a new data directory. Safe to re-run (it does nothing if already
initialized).

```bash
academy init --data-dir ./academy-data
```

Creates `./academy-data/academy.db`.

---

## 2. `import-roster` — register students

Students come from a CSV with a header row and one student per line. The
`year_of_study` column is what files each student into their **year group** (the
"class"): there is no separate class number to pass.

```csv
name,year_of_study
Ana Ribeiro,8
Miguel Costa,8
```

```bash
academy import-roster roster.csv --data-dir ./academy-data
```

Output is a summary line, e.g. `accepted=2 warned=0 rejected=0`.

- Because each row carries its own year, **one combined CSV can hold every year**
  (5–12) and be imported in a single command — each student lands in their year.
- A **duplicate** `name + year` (same name, same year) is **rejected** (and the
  command exits `1`) — rename to disambiguate, e.g. `Miguel Costa (2)`. The same
  name in a *different* year is fine (a different year group).
- A **bad year** (not a whole number 1–12) is rejected with its row number.

---

## 3. `set-holidays` — mark the days the academy was closed (optional)

Class days are worked out automatically: **every weekday (Mon–Fri) of the month
is a class day**. You only record the exceptions — the days the academy was
**closed** (public holidays, breaks). Those days become "No class" in the report
instead of counting as absences. This is **academy-wide** (one list per period,
for every class), and entirely optional: with nothing set, all weekdays count.

Dates are ISO (`YYYY-MM-DD`), **comma-separated**:

```bash
academy set-holidays --period 2026-11 \
  --days 2026-11-25,2026-11-26 --data-dir ./academy-data
```

Output: `set 2 holiday(s) for 2026-11 (class days = weekdays minus these)`.

- `--days` is optional. Omitting it (or re-running with a new list) **replaces**
  the whole holiday set for that period; an empty list means pure weekdays.
- An impossible date (`2026-11-31`), a date outside the month, or a duplicate is
  a usage error (exit `3`) naming the offending day.
- Weekends are never class days, so there is no need to list them here.

---

## 4. `import` — load teacher submissions

Teachers return a monthly attendance **grid** (one column per day of the month).
Columns: `Turma`, `student_name`, `Total`, then one column per day `1`…`31`, then
`notes`. An **`X`** in a day column marks that the student attended that day;
blank means not attended.

```csv
Turma,student_name,Total,1,2,3,4,5,...,31,notes
A,Ana Ribeiro,3,,,X,,X,...,,"Strong month"
A,Miguel Costa,1,,,X,,,...,,"Missed one session"
```

- Mark attendance with **`X`** (upper- or lower-case). `Total` is informational
  and ignored (the system recomputes it).
- **`Turma` is ignored** — names are matched against the `--year` you pass, so
  every row is matched within that one year group (its roster must contain these
  students).
- `notes` is free text; quote it if it contains commas.
- A ready sample: `samples/submission-grid.csv` (and `samples/sabius-reports.csv`
  is a real, empty template).

Import it for the year and period (`--year` is the year group, 5–12):

```bash
academy import submission-grid.csv --year 8 --period 2026-11 --data-dir ./academy-data
```

What happens to each row (shown in the summary + logged reasons):

- **accepted** — name matched a roster student; marked days are valid → stored.
- **warning** — stored, but flagged: a fuzzy (not exact) name match, or notes
  over the length limit. The whole file still succeeds (exit `0`).
- **rejected** — a blocker: unknown name (not on that **year's** roster — check
  you passed the right `--year`), or an `X` on a day that doesn't exist that month
  (e.g. the `31` column in a 30-day month). The command exits `1` and the file is
  **not** stored (all or nothing). Fix the CSV and re-run.

> Note: import checks marked days against the *month* only, not the class-day
> rule. An "off-calendar" mark (a weekend or holiday) is **not** flagged here —
> it appears, marked distinctly, only in the compiled report (step 5).

### Preview without saving: `--dry-run`

To validate a file and see the verdicts **without writing anything**:

```bash
academy import submission-grid.csv --year 8 --period 2026-11 --dry-run --data-dir ./academy-data
```

Use this to check a teacher's file before committing it.

---

## 5. `compile` — build the report

Once rosters and submissions are in, build the HTML report (holidays are
optional):

```bash
academy compile --period 2026-11 --data-dir ./academy-data
```

- On success it writes `./academy-data/reports/2026-11/report.html` and prints
  the path (exit `0`). Open that file in a browser to view or print it.
- Compile never needs a calendar: class days are the month's weekdays, so a
  class with submissions always compiles.

The report contains, per student per class: a month-grid attendance calendar
(attended / absent / no-class / off-calendar), an attended-vs-expected count,
the teacher's notes, and a coverage summary per class.

---

## 6. `serve` — a localhost HTTP API (optional, partial)

`serve` starts a small HTTP server on localhost. It is **not** a point-and-click
web app and does **not** cover the whole cycle — it exposes a few operations as
an API. Over HTTP it covers roster import, setting holidays, submission import
and report viewing (the dashboard page at `GET /` drives all four).

```bash
academy serve --port 8085 --data-dir ./academy-data
# -> serving on http://127.0.0.1:8085  (Ctrl-C to stop)
```

- It binds **localhost only** (`127.0.0.1`) — never reachable from other
  machines. `--port` is optional (default `8085`; if busy, a free port is
  chosen and printed). Stop it with Ctrl-C.
- Endpoints:
  - `GET  /` — the admin dashboard (single-page UI driving the API below).
  - `GET  /healthz` — returns `ok` (liveness check).
  - `POST /api/roster` — body is a roster CSV; same result as `import-roster`
    (each student filed under their own year; `200`, or `400` if any row is
    rejected).
  - `POST /api/holidays?period=YYYY-MM` — body is comma-separated ISO closed
    days (may be empty); same result as `set-holidays`.
  - `POST /api/submission?year=N&period=YYYY-MM` — body is a submission grid
    CSV, matched against year `N`'s roster; same result as `import`.
  - `GET  /api/report/YYYY-MM` — the compiled HTML report (`200`), or `409`
    with the reason if it can't compile.

Example with `curl`:

```bash
curl -s -X POST --data-binary @roster.csv "http://127.0.0.1:8085/api/roster"
curl -s http://127.0.0.1:8085/api/report/2026-11 > report.html
```

---

## A complete worked example

```bash
D=./academy-data

academy init --data-dir $D

# roster.csv:  name,year_of_study / Ana Ribeiro,8 / Miguel Costa,8
# (one combined file may hold every year — each student is filed by their own year)
academy import-roster roster.csv --data-dir $D

# optional: mark academy closed days (weekends are already excluded)
academy set-holidays --period 2026-11 --days 2026-11-25 --data-dir $D

# submission-grid.csv:  the teacher's filled-in attendance grid (X = attended)
academy import submission-grid.csv --year 8 --period 2026-11 --data-dir $D

academy compile --period 2026-11 --data-dir $D
# -> compiled ./academy-data/reports/2026-11/report.html
```

---

## Troubleshooting

| Symptom | Cause / fix |
|---------|-------------|
| A weekday wrongly counts as **absent** (academy was closed) | Mark it with `set-holidays --period … --days …`, then re-`compile` (no re-import needed). |
| `import` exits `1` with "rejected" rows | A blocker (unknown name / bad date / duplicate). Read the listed reasons, fix the CSV, re-run. Nothing was stored. |
| "cannot open file" (exit `2`) | The CSV path is wrong. Check the path you passed. |
| `import` rejects every name as "unknown" | You passed the wrong `--year` — names are matched against that year's roster. Pass the year those students are in. |
| "usage error" (exit `3`) | A missing or malformed option (e.g. `--period` not `YYYY-MM`, a bad day in `--days`, or `--year` not 1–12). |
| A day shows as **off-calendar** in the report | The teacher marked a weekend or a holiday. If it really was a class day, remove it from the holiday list (`set-holidays`) and re-`compile`; otherwise confirm it was a mistake. |
| Accented names look wrong | Ensure the CSV is saved as UTF-8. |

---

## Command reference

| Command | Required options | Purpose |
|---------|------------------|---------|
| `init` | — | create / migrate the database |
| `import-roster <file.csv>` | — | register students (each filed under their own year) |
| `set-holidays` | `--period YYYY-MM` `[--days D,D,…]` | mark academy closed days (replaces; optional) |
| `import <file.csv>` | `--year N --period YYYY-MM` `[--dry-run]` | load a teacher submission (matched to year N) |
| `compile` | `--period YYYY-MM` | build the HTML report |
| `serve` | `[--port N]` | run a localhost HTTP API (partial; default port 8085) |

Every command also accepts `--data-dir <path>`. `academy --help` lists them;
`academy --version` prints the version.
