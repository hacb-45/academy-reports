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
2. import-roster   register the students of each class
3. set-calendar    record the days each class actually met
4. import          load the teachers' filled-in CSVs
5. compile         produce the HTML report
```

Steps 2–5 repeat each month (step 1 only on a fresh data directory).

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

Each class's students come from a CSV with a header row and one student per line:

```csv
name,year_of_study
Ana Ribeiro,8
Miguel Costa,8
```

Import it, naming the class with `--class` (a number that identifies the class,
e.g. `1` for Maths-8):

```bash
academy import-roster roster.csv --class 1 --data-dir ./academy-data
```

Output is a summary line, e.g. `accepted=2 warned=0 rejected=0`.

- A **duplicate** `name + year` in the same class is **rejected** (and the
  command exits `1`) — rename to disambiguate, e.g. `Miguel Costa (2)`.
- A **bad year** (not a whole number 1–12) is rejected with its row number.

Repeat for each class, changing the file and `--class`.

---

## 3. `set-calendar` — record teaching days

For each class, tell the system which days it actually met that month. These are
what absences are measured against. Dates are ISO (`YYYY-MM-DD`),
**comma-separated**:

```bash
academy set-calendar --class 1 --period 2026-11 \
  --days 2026-11-03,2026-11-05,2026-11-12 --data-dir ./academy-data
```

Output: `set 3 teaching days for class 1 in 2026-11`.

- Setting the calendar again for the same class and period **replaces** the
  whole set (it does not add to it).
- An impossible date (`2026-11-31`), a date outside the month, or a duplicate is
  a usage error (exit `3`) naming the offending day.

> **Important:** a class that has submissions but **no** calendar cannot be
> compiled — step 5 will refuse. Always set the calendar before compiling.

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
- **`Turma` is ignored** — the class comes from `--class`, so all rows in the
  file are imported into that one class (its roster must contain these students).
- `notes` is free text; quote it if it contains commas.
- A ready sample: `samples/submission-grid.csv` (and `samples/sabius-reports.csv`
  is a real, empty template).

Import it for the period:

```bash
academy import submission-grid.csv --class 1 --period 2026-11 --data-dir ./academy-data
```

What happens to each row (shown in the summary + logged reasons):

- **accepted** — name matched a roster student; marked days are valid → stored.
- **warning** — stored, but flagged: a fuzzy (not exact) name match, or notes
  over the length limit. The whole file still succeeds (exit `0`).
- **rejected** — a blocker: unknown name, or an `X` on a day that doesn't exist
  that month (e.g. the `31` column in a 30-day month). The command exits `1` and
  the file is **not** stored (all or nothing). Fix the CSV and re-run.

> Note: import checks days against the *month*, not the teaching calendar. An
> "off-calendar" day (one the class wasn't scheduled) is **not** flagged here —
> it appears, marked distinctly, only in the compiled report (step 5).

### Preview without saving: `--dry-run`

To validate a file and see the verdicts **without writing anything**:

```bash
academy import submission-grid.csv --class 1 --period 2026-11 --dry-run --data-dir ./academy-data
```

Use this to check a teacher's file before committing it.

---

## 5. `compile` — build the report

Once rosters, calendars, and submissions are in, build the HTML report:

```bash
academy compile --period 2026-11 --data-dir ./academy-data
```

- On success it writes `./academy-data/reports/2026-11/report.html` and prints
  the path (exit `0`). Open that file in a browser to view or print it.
- If a class has submissions but no teaching calendar, compile **refuses**
  (exit `1`) and names the class — go back to step 3 (`set-calendar`) and retry.

The report contains, per student per class: a month-grid attendance calendar
(attended / absent / no-class / off-calendar), an attended-vs-expected count,
the teacher's notes, and a coverage summary per class.

---

## 6. `serve` — a localhost HTTP API (optional, partial)

`serve` starts a small HTTP server on localhost. It is **not** a point-and-click
web app and does **not** cover the whole cycle — it exposes a few operations as
an API. Today only roster import and report viewing are available over HTTP;
`set-calendar` and submission `import` remain CLI-only.

```bash
academy serve --port 8085 --data-dir ./academy-data
# -> serving on http://127.0.0.1:8085  (Ctrl-C to stop)
```

- It binds **localhost only** (`127.0.0.1`) — never reachable from other
  machines. `--port` is optional (default `8085`; if busy, a free port is
  chosen and printed). Stop it with Ctrl-C.
- Endpoints:
  - `GET  /healthz` — returns `ok` (liveness check).
  - `POST /api/roster?class=N` — body is a roster CSV; same result as
    `import-roster` (`200`, or `400` if any row is rejected).
  - `GET  /api/report/YYYY-MM` — the compiled HTML report (`200`), or `409`
    with the reason if it can't compile (e.g. a class has no calendar).

Example with `curl`:

```bash
curl -s -X POST --data-binary @roster.csv "http://127.0.0.1:8085/api/roster?class=1"
curl -s http://127.0.0.1:8085/api/report/2026-11 > report.html
```

---

## A complete worked example

```bash
D=./academy-data

academy init --data-dir $D

# roster.csv:  name,year_of_study / Ana Ribeiro,8 / Miguel Costa,8
academy import-roster roster.csv --class 1 --data-dir $D

academy set-calendar --class 1 --period 2026-11 \
  --days 2026-11-03,2026-11-05,2026-11-12 --data-dir $D

# submission-grid.csv:  the teacher's filled-in attendance grid (X = attended)
academy import submission-grid.csv --class 1 --period 2026-11 --data-dir $D

academy compile --period 2026-11 --data-dir $D
# -> compiled ./academy-data/reports/2026-11/report.html
```

---

## Troubleshooting

| Symptom | Cause / fix |
|---------|-------------|
| `compile` exits `1`, "class N has entries but no teaching calendar" | Run `set-calendar` for that class and period, then compile again. |
| `import` exits `1` with "rejected" rows | A blocker (unknown name / bad date / duplicate). Read the listed reasons, fix the CSV, re-run. Nothing was stored. |
| "cannot open file" (exit `2`) | The CSV path is wrong. Check the path you passed. |
| "usage error" (exit `3`) | A missing or malformed option (e.g. `--period` not `YYYY-MM`, a bad day in `--days`, or `--class` not a number). |
| A day shows as **off-calendar** in the report | The teacher marked a day that isn't in the class's calendar. Either add it with `set-calendar` (then re-import is not needed; just re-`compile`) or confirm it was a mistake. |
| Accented names look wrong | Ensure the CSV is saved as UTF-8. |

---

## Command reference

| Command | Required options | Purpose |
|---------|------------------|---------|
| `init` | — | create / migrate the database |
| `import-roster <file.csv>` | `--class N` | register students for a class |
| `set-calendar` | `--class N --period YYYY-MM --days D,D,…` | record teaching days (replaces) |
| `import <file.csv>` | `--class N --period YYYY-MM` `[--dry-run]` | load a teacher submission |
| `compile` | `--period YYYY-MM` | build the HTML report |
| `serve` | `[--port N]` | run a localhost HTTP API (partial; default port 8085) |

Every command also accepts `--data-dir <path>`. `academy --help` lists them;
`academy --version` prints the version.
