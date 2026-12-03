# Academy Monthly Report System — QA & Testing Handbook

**Document version:** 1.1
**Date:** November 2026
**Role:** Senior Test Engineer
**Companion documents:** `ARCHITECTURE.md` (v1.3 — platform split, admin GUI) · `SRS_DEVELOPMENT.md` (v1.1)
**Changelog v1.1:** Platform split adopted — **development/testing on Linux, administrative runtime on Windows**. Added: GUI/backend route-testing commands (headless, Linux), cross-platform CSV matrix commands, Windows release QA procedure (clean-VM checklist), Windows-specific debugging notes, and updated preset names throughout.
**Scope:** Practical, copy-pasteable command reference for building, testing, debugging, and verifying the system — developers locally (Linux), the automated QA gate, and the **manual Windows release gate**.

**Conventions:** commands run from the repository root; POSIX shell syntax (bash/zsh); Windows-specific commands are marked and run in a VS 2022 developer shell or the QA VM as indicated. `academy` denotes the built binary (`build/linux-debug/bin/academy`); `academy_tests` the Catch2 binary in the same directory. Preset names are binding — renaming a preset requires updating this document.

---

## 1. Setup & environment verification (run once — Linux dev machine)

### 1.1 Toolchain prerequisites

```bash
cmake --version                 # >= 3.22
gcc --version || clang --version   # GCC 12+ or Clang 15+
ctest --version                 # ships with CMake
clang-format --version          # >= 15
clang-tidy --version            # >= 15
ccache --version                # optional but recommended
sqlite3 --version               # >= 3.37 — ad-hoc DB inspection only
curl --version                  # used for route testing (§3.6)
```

### 1.2 Project bootstrap

```bash
git clone <repo-url> academy-reports && cd academy-reports
cmake --preset linux-debug      # configure + FetchContent deps (first run downloads)
cmake --build --preset linux-debug -j
```

Success checks:

```bash
./build/linux-debug/bin/academy --help     # exits 0, lists commands incl. `serve`
./build/linux-debug/bin/academy --version  # vX.Y.Z + commit hash
```

### 1.3 Windows toolchain (for the deliverable build — maintained via CI; local when debugging Windows-only issues)

Windows build/verification happens in the CI `windows-msvc2022` job and, for manual QA, on a clean Windows 10/11 VM:

```powershell
# On the Windows QA VM (Developer PowerShell for VS 2022):
cmake --preset windows-release
cmake --build --preset windows-release -j
.\build\windows-release\bin\academy.exe --help    # exits 0
```

Rule: **WSL2 builds do not count as Windows-runtime verification.** WSL2 is fine for development comfort, but the "tested on Windows" claim is only earned on the clean-VM checklist (§5.5).

---

## 2. Build commands (preset matrix reference)

```bash
cmake --preset linux-debug    && cmake --build --preset linux-debug -j    # daily driver; assertions ON
cmake --preset linux-release  && cmake --build --preset linux-release -j  # optimized; benchmark runs
cmake --preset linux-sanitize && cmake --build --preset linux-sanitize -j # ASan + UBSan; test runs
cmake --preset linux-coverage && cmake --build --preset linux-coverage -j # coverage-instrumented
cmake --list-presets                                                      # includes windows-release
```

Diagnostics variants:

```bash
cmake --build --preset linux-debug --target academy_tests -j   # tests only (fast inner loop)
cmake --build --preset linux-debug --verbose                   # echo compiler command lines
cmake --build --preset linux-debug --clean-first -j            # nuke-and-rebuild
rm -rf build/linux-debug && cmake --preset linux-debug         # full reconfigure (bad cache suspicion)
```

Windows build (QA VM / CI only):

```powershell
cmake --preset windows-release ; cmake --build --preset windows-release -j
# If MSVC errors look stale: delete build\windows-release entirely — do NOT reuse Linux build trees in any way.
```

ccache (local + Linux CI jobs; never combined with sanitizer builds when debugging odd behavior):

```bash
cmake -B build/linux-debug -G Ninja -DCMAKE_CXX_COMPILER_LAUNCHER=ccache --preset linux-debug
ccache --show-stats
```

---

## 3. Test execution commands

### 3.1 Full suite (CTest)

```bash
ctest --preset linux-debug                      # all unit + integration + route + e2e tests
ctest --preset linux-sanitize                   # same suite under ASan+UBSan — MUST pass before merge
ctest --preset linux-release                    # smoke + benchmark suite
```

Useful invocations:

```bash
ctest --preset linux-debug --output-on-failure
ctest --preset linux-debug -j 4
ctest --preset linux-debug -R name_match                     # regex filter
ctest --preset linux-debug -L route                          # label: unit | integration | route | e2e | golden | benchmark
ctest --preset linux-debug -E Benchmark                      # quick pass without benchmarks
ctest --preset linux-debug --rerun-failed
ctest --preset linux-debug --schedule-random                 # flush inter-test deps (run occasionally)
ctest --preset linux-debug --repeat until-fail:20            # flakiness check
```

### 3.2 Direct Catch2 invocation

```bash
T=./build/linux-debug/bin/academy_tests
$T --list-tests
$T "[validation]"
$T "normalize collapses whitespace"
$T "[csv]*,[route]*" --durations yes
$T --order rand --rng-seed time
$T --break                                   # debugger break at first failure
```

Tag convention: `[validation] [calendar] [csv] [import] [compile] [render] [db] [route] [e2e] [golden] [benchmark] [platform]`.

### 3.3 Golden-file tests

```bash
ctest --preset linux-debug -R Golden
# Regenerate after a DELIBERATE format change, then review the diff like code:
./build/linux-debug/bin/academy compile --period 2026-11 --update-golden --golden-dir tests/golden
git diff --stat tests/golden/
```

Rule: an unexplainable golden diff is a bug or a leak — investigate before merging.

### 3.4 Property & fuzz checks

```bash
$T "[property]" --rng-seed 12345      # CI-reproducible
$T "[property]" --rng-seed time       # local fresh data
./build/linux-sanitize/bin/academy import --period 2026-11 --fuzz-corpus samples/fuzz/csv_corpus/ --max-seconds 60
```

Corpus policy unchanged: entries added for every parser bug; corpus never shrinks.

### 3.5 Benchmarks (NFR-01/02 gates)

```bash
ctest --preset linux-release -R Benchmark --output-on-failure   # blocks at >2× regression
# On failure — profile:
perf record -g ./build/linux-release/bin/academy compile --period 9999-12 --synthetic-load 2000
perf report
# GUI responsiveness (NFR-02): route micro-benchmark
./build/linux-release/bin/academy_tests "[route][benchmark]" --durations yes
```

### 3.6 GUI backend / route testing (headless — Linux; the GUI's logic is fully testable without Windows)

The admin GUI is a localhost HTTP server; its contracts are tested as routes. Start the backend on an ephemeral port and drive it:

```bash
# Start backend for manual route exploration:
./build/linux-debug/bin/academy serve --port 0 --verbose &   # --port 0 = auto-pick; prints chosen port + bind address
BIND_OK=$(ss -tlpn | grep 127.0.0.1)                          # MUST show 127.0.0.1 binding only — security gate

# Drive endpoints with curl (contract per docs/api.md):
P=<printed-port>
curl -s http://127.0.0.1:$P/api/periods | jq .
curl -s -X POST http://127.0.0.1:$P/api/roster/import -H 'Content-Type: text/csv' --data-binary @samples/roster_full.csv | jq .
curl -s -F "file=@samples/filled/maths-8.csv" http://127.0.0.1:$P/api/submissions/2026-11 | jq .   # upload → validation verdict JSON
curl -s -o /tmp/tpl.csv http://127.0.0.1:$P/api/templates/maths-8/2026-11                        # template download
head -c 3 /tmp/tpl.csv | xxd            # CSV-01 gate: BOM (EF BB BF) must be present in the first 3 bytes
file /tmp/tpl.csv                        # 'with CRLF line terminators' expected for Windows-facing templates (CSV-02)

# Negative route checks:
curl -s -o /dev/null -w "%{http_code}\n" http://127.0.0.1:$P/api/nope              # 404
curl -s -X POST -H 'Content-Type: text/csv' --data-binary @samples/fuzz/garbage.bin \
     http://127.0.0.1:$P/api/submissions/2026-11                                   # structured error payload, 4xx

# Security negative: remote-interface bind attempt must fail/refuse:
curl -s -o /dev/null -w "%{http_code}\n" http://$(hostname -I | awk '{print $1}'):$P/api/periods \
  || echo "OK: not reachable off-loopback"
kill %1
```

Automated route tests (`ctest -L route`) do all of the above in-process — these curl sequences are for human exploration and bug reproduction.

### 3.7 Cross-platform CSV matrix (BOM/CRLF/Excel — automated part, runs on Linux CI)

```bash
T=./build/linux-debug/bin/academy_tests
$T "[csv]"            # includes: CrlfBomTolerance, ExcelResavedFixtures, QuoteRoundTrip
$T "[platform]"       # data-dir resolution, path handling (virtualized env vars)
# Byte-level emission check for the Windows-facing template:
./build/linux-debug/bin/academy template --class maths-8 --period 2026-11 --out /tmp/
xxd /tmp/maths-8_2026-11.csv | head -2        # BOM + CRLF visible
```

The **real-Excel round-trip (CSV-05)** cannot be automated on Linux — it is a mandatory step of the Windows release gate (§5.5).

---

## 4. Sanitizer, coverage & static-analysis commands

### 4.1 Sanitizers — blocking gate

```bash
cmake --build --preset linux-sanitize -j
ctest --preset linux-sanitize --output-on-failure
ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
  ./build/linux-sanitize/bin/academy_tests "[route]"
./build/linux-sanitize/bin/academy serve --port 0 --dry-run      # leak check incl. the HTTP adapter
valgrind --leak-check=full --track-origins=yes ./build/linux-debug/bin/academy_tests "[db]"  # fallback
```

If a sanitizer job misbehaves: rebuild that target `--clean-first` with the ccache launcher disabled.

### 4.2 Coverage

```bash
cmake --build --preset linux-coverage -j && ctest --preset linux-coverage
gcovr -r . --filter 'src/(validation|rendering/calendar|services|gui/routes)' --html-details cov.html
xdg-open cov.html   # targets: ≥85% validation/calendar/services; ≥80% gui/routes; main.cpp & platform shims excluded
```

### 4.3 clang-tidy & clang-format

```bash
clang-format --dry-run --Werror $(git ls-files '*.cpp' '*.h')
clang-format -i src/validation/name_matcher.cpp
clang-tidy -p build/linux-debug src/gui/routes/submissions_route.cpp   # routes matter too
run-clang-tidy -p build/linux-debug src/                    # whole-tree scan (nightly/pre-release)
# Platform-hygiene gate (NFR: no platform APIs leaking outside util/platform/ and the launch shell):
grep -rn "_WIN32\|winsock\|windows.h" src/ --include='*.cpp' --include='*.h' \
  | grep -v 'src/util/platform/' | grep -v 'src/main.cpp'   # must print nothing
```

Suppression policy: named `// NOLINT(check)` with justification only; blanket disables rejected.

---

## 5. Manual QA procedures

### 5.1 Happy-path monthly cycle (Linux, CLI + serve — ~10 min)

```bash
D=/tmp/qa-academy
./academy init --data-dir $D
./academy import-roster samples/roster_full.csv --data-dir $D
./academy set-holidays --period 2026-11 --days 2026-11-11 --data-dir $D   # optional; class days are weekdays minus holidays
./academy template --class maths-8 --period 2026-11 --out /tmp/qa/ --data-dir $D
# fill /tmp/qa/maths-8.csv as TEACHER_GUIDE.md describes
./academy import --period 2026-11 /tmp/qa/maths-8.csv --data-dir $D
./academy compile --period 2026-11 --data-dir $D
```

Then repeat the same cycle **through the GUI routes** (§3.6) against the same fixtures and confirm identical DB state (`sqlite3 $D/academy.db` before/after each path). This is the executable form of the GUI-CLI parity requirement (GR-10).

### 5.2 Validation & rejection matrix (each must exit 1 with row + reason; off-calendar/long-notes exit 0 with warnings)

```bash
./academy import --period 2026-11 samples/broken/unknown_student.csv
./academy import --period 2026-11 samples/broken/wrong_year.csv
./academy import --period 2026-11 samples/broken/bad_date.csv          # 2026-11-31
./academy import --period 2026-11 samples/broken/out_of_month.csv      # 2026-12-01 in Nov
./academy import --period 2026-11 samples/broken/duplicate_day.csv
./academy import --period 2026-11 samples/broken/truncated.csv
./academy import --period 2026-11 samples/broken/off_calendar.csv      # exit 0 + warning, kept & flagged
./academy import --period 2026-11 samples/broken/long_notes.csv        # exit 0 + warning
./academy import --period 2026-11 samples/broken/duplicate_file.csv
./academy import --period 2026-11 samples/broken/duplicate_file.csv --replace-existing
./academy import --period 2026-11 samples/broken/bom_crlf_variants/*.csv   # ALL must import fine (tolerance, not rejection)
```

After each failure case: fresh `--data-dir` rerun or DB inspection to prove no partial rows landed.

### 5.3 Transactionality & crash safety

```bash
./academy import --period 2026-11 samples/roster_full.csv & PID=$!; sleep 0.2; kill -9 $PID   # vary the sleep
./academy list-periods --data-dir /tmp/qa-academy                        # must not error
sqlite3 /tmp/qa-academy/academy.db "PRAGMA integrity_check;"             # 'ok'
# Backend crash recovery (GUI path):
./academy serve --port 0 & PID=$!; kill -9 $PID                          # simulate crash while serving
./academy serve --port 0 --verbose                                        # restarts clean, journal/WAL cleaned up
```

### 5.4 Edge-case characterization (calendar & locale)

```bash
./academy set-holidays --period 2028-02 --days 2028-02-29  # leap day as a holiday -> No-class, exercises the leap path
./academy compile --period 2028-02                        # leap Feb: 29-day grid, correct week alignment
./academy import --period 2026-11 samples/unicode_names.csv
./academy compile --period 2026-11                        # João, Äne, 星 — no mojibake in report HTML
./academy import --period 2026-11 samples/excel_resaved_template.csv   # synthetic Excel-round-trip fixture: exit 0
# XSS escape check:
./academy import --period 2026-11 samples/broken/xss_notes.csv && ./academy compile --period 2026-11
grep -c "<script>" data/reports/2026-11/*.html            # must be 0; '&lt;script&gt;' present
# Same hostile fixture via the route:
curl -s -F "file=@samples/broken/xss_notes.csv" http://127.0.0.1:$P/api/submissions/2026-11 && \
curl -s http://127.0.0.1:$P/api/reports/2026-11 | grep -c "&lt;script&gt;"
```

### 5.5 Windows release gate (manual, per release — clean Windows 10/11 VM; blocking)

Executed on the QA VM against the packaged artifact (from CI or a local `windows-release` build). Checklist — every step records a screenshot or note:

1. **Clean install:** copy the portable zip to the VM, unzip, run `academy.exe`. No installer, no admin rights, no registry writes (verify with Process Monitor spot-check or `regshot`).
2. **Launch → browser:** default browser opens the dashboard automatically on `http://127.0.0.1:<port>`; port banner correct; second-launch instance refuses/focuses cleanly (GR-09).
3. **Firewall:** if Windows Firewall prompts on first listen, document the prompt; after "Allow", all functions work; app still functions if declined (localhost-only should not require the firewall at all — **record the actual behavior either way**, NFR-11).
4. **Full monthly cycle via GUI on real Windows:** roster upload → calendar picking → template download → **open template in real Excel, fill a class, save, re-upload** (CSV-05: accented names display correctly in Excel; import succeeds) → fix a deliberate off-calendar date via the reconciliation UI → compile → preview report → print to PDF from Edge *and* Chrome.
5. **Encoding spot-checks:** accented student names correct in the GUI tables, in Excel, and in the printed report; notes with accents/quotes survive the round-trip.
6. **Paths:** move the data dir to a path with **spaces and a non-ASCII character** (e.g. `C:\Users\José\Academy Data\`); full cycle still works (NFR-06).
7. **Backup:** GUI "Back up now" to a USB/second-drive path; verify copied DB opens in `sqlite3` and contains the expected rows.
8. **Crash recovery:** `taskkill /F /IM academy.exe` mid-serve; relaunch; DB consistent (`PRAGMA integrity_check` via bundled sqlite or the diagnostics export); no orphan lock messages.
9. **Browsers:** repeat steps 2 and 4 with Chrome and Edge (GUI-12).
10. **Diagnostics export:** generate the support bundle from the About screen; verify it contains versions/logs and **no student data**.

Any failure → bug ticket with the step number, screenshot, and the exact artifact version; Windows-specific failures never block on the developer's Linux machine alone — reproduce on the VM first.

---

## 6. Debugging commands & techniques

### 6.1 Application self-diagnostics

```bash
./academy <cmd> --verbose     # structured trace: parsed rows, matching decisions, DB timings
./academy <cmd> --dry-run     # full validation WITHOUT writing — the single most useful flag
./academy serve --port 0 --verbose   # GUI backend: logs every route hit, payload size, duration
./academy import-log --batch 3
echo $?                       # exit-code contract 0/1/2/3
```

Workflow for "teacher's file got rejected": `--dry-run --verbose` against a fresh data dir → read per-row decisions → fix the CSV, never the DB. For GUI trouble: reproduce via the route + payload from `docs/api.md` (works entirely on Linux — see §6.2).

### 6.2 Interactive debugging (Linux)

```bash
gdb --args ./build/linux-debug/bin/academy_tests "[import] special chars"
(gdb) run ; bt ; up 3 ; print entry
./build/linux-debug/bin/academy_tests "[import] special chars" --break
ASAN_OPTIONS=abort_on_error=1 gdb --args ./build/linux-sanitize/bin/academy_tests "[route]"
cmake --preset linux-relwithdebinfo && cmake --build --preset linux-relwithdebinfo -j
gdb --args ./build/linux-relwithdebinfo/bin/academy compile --period 2026-11    # readable stacks at -O2
```

**GUI/backend debugging (Linux, headless):** 90% of GUI defects are route-level — turn the failing GUI action into a request (`docs/api.md`) and replay it:

```bash
./build/linux-debug/bin/academy serve --port 0 --verbose 2>serve.log &
curl -s -F "file=@failing.csv" http://127.0.0.1:$P/api/submissions/2026-11 | jq .
tail -f serve.log          # route hit, size, duration per request
```

Frontend-only issues (rendering, clicks): reproduce in a local browser pointed at the same port — the UI assets are static and platform-neutral.

### 6.3 Windows-specific debugging (QA VM only)

```powershell
# Launch-shell / browser-open failures:
.\academy.exe serve --verbose              # bypass the launch shell; isolates shell vs. backend
# Early-launch tracing if the process dies before logging:
DebugView (Sysinternals) — capture kernel + app output
# Crash dumps: enable WER LocalDumps for academy.exe, or attach:
windbg academy.exe compile --period 2026-11
# Port/busy diagnostics:
netstat -ano | findstr 8085
tasklist | findstr academy
# Antivirus/permission suspicion: run the same artifact from a different directory (exclusions are a runbook topic, not code)
```

Rule: Windows-only faults are debugged on the Windows VM; findings are written into the runbook so the next release QA inherits them.

### 6.4 Database inspection & surgery (both platforms; identical commands)

```bash
D=data/academy.db   # Windows: use the bundled sqlite3.exe, same syntax
cp $D /tmp/backup-before-triage.db       # MANDATORY before any triage session

sqlite3 $D
.schema teacher_entries
.mode box
SELECT class_id, student_id, period_id, teacher_id FROM teacher_entries;
SELECT entry_id, day FROM attendance_days ORDER BY entry_id, day;
SELECT id, file_name, rows_ok, rows_rejected FROM import_batches ORDER BY id DESC LIMIT 5;
PRAGMA foreign_key_check;
PRAGMA integrity_check;
```

Triage recipes (symptom → command path) unchanged from v1.0: missing student → roster/enrollment query chain; attendance day missing → import-log + `attendance_flags` reconciliation; suspected duplicates → `GROUP BY … HAVING COUNT(*)>1` (impossible by constraint — if seen, preserve the DB file and file P1); locked DB → check for running process / stale journal.

### 6.5 Report (HTML) debugging

```bash
./academy compile --period 2026-11 --freeze-timestamp 2026-11-30T00:00:00Z
diff tests/golden/2026-11_report.html data/reports/2026-11/<new>.html | less
wkhtmltopdf data/reports/2026-11/report.html /tmp/qa_report.pdf && xdg-open /tmp/qa_report.pdf
# Windows print fidelity is verified in the §5.5 gate (Edge + Chrome print preview) — wkhtmltopdf is a dev-side approximation only.
```

### 6.6 Verbosity mechanisms

| Need | Mechanism |
|------|-----------|
| Per-row import decisions | `--verbose` on `import` |
| Preview without effects | `--dry-run` (+ `--verbose`) |
| Route-level traffic | `serve --verbose` (log accompanies every GUI bug report) |
| Past runs | `import-log --batch N` |
| Deep renderer internals | `ACADEMY_LOG_LEVEL=debug` env override |
| Scripting-friendly | `--quiet` |

---

## 7. Release QA gate (ordered; all blocking before tagging)

```bash
git checkout main && git pull && git status            # clean tree
cmake --preset linux-debug    && cmake --build --preset linux-debug    -j
cmake --preset linux-sanitize && cmake --build --preset linux-sanitize -j
cmake --preset linux-release  && cmake --build --preset linux-release  -j

ctest --preset linux-debug    --output-on-failure      # 1. full suite
ctest --preset linux-sanitize --output-on-failure      # 2. ASan+UBSan — zero reports tolerated
ctest --preset linux-release -R Benchmark              # 3. perf within 2× baseline

clang-format --dry-run --Werror $(git ls-files '*.cpp' '*.h')       # 4. format
run-clang-tidy -p build/linux-debug src/ | tee tidy.log; ! grep -q "warning:" tidy.log   # 5. tidy

ctest --preset linux-debug -R Golden                   # 6. goldens unchanged (or diff deliberately reviewed)
grep -rn "_WIN32\|winsock\|windows.h" src/ --include='*.cpp' --include='*.h' | grep -v 'src/util/platform/' | grep -v 'src/main.cpp'   # 7. platform-hygiene gate: must be empty

# 8. Linux happy-path smoke per §5.1 on the release binary.
# 9. WINDOWS RELEASE GATE (§5.5) on the clean VM against the CI-packaged artifact — BLOCKING.
# 10. Packaging verification: unzip the Windows artifact on a clean dir on the VM and run steps 2–4 of §5.5.
```

Steps 2, 3, 6, and **9** block release outright; manual-QA defects are filed with the reproduction command sequence attached.

---

## 8. Quick reference card (copy to your terminal notes)

| Goal | Command |
|------|---------|
| Build (daily, Linux) | `cmake --build --preset linux-debug -j` |
| Build Windows artifact | QA VM: `cmake --preset windows-release && cmake --build --preset windows-release -j` |
| Run one test | `./build/linux-debug/bin/academy_tests "test name"` |
| Tests by area | `ctest --preset linux-debug -L unit` / `-R Regex` / `-L route` |
| Sanitizer pass | `cmake --build --preset linux-sanitize -j && ctest --preset linux-sanitize` |
| Start GUI backend (headless) | `./academy serve --port 0 --verbose &` |
| Verify localhost-only bind | `ss -tlpn \| grep 127.0.0.1` |
| Hit a route manually | `curl -s http://127.0.0.1:<port>/api/… \| jq .` |
| Check template BOM/CRLF | `xxd <tpl.csv> \| head -2` ; `file <tpl.csv>` |
| Format my file | `clang-format -i <file>` |
| Tidy check | `clang-tidy -p build/linux-debug <file>` |
| Platform-hygiene grep | `grep -rn "_WIN32" src/ \| grep -v platform/` |
| Coverage report | `ctest --preset linux-coverage && gcovr -r . --html-details cov.html` |
| Preview import safely | `./academy import … --dry-run --verbose` |
| Replay import log | `./academy import-log --batch N` |
| Inspect DB | `sqlite3 data/academy.db` (`.schema`, `.mode box`) |
| DB health | `sqlite3 data/academy.db "PRAGMA integrity_check; PRAGMA foreign_key_check;"` |
| Debug crash (readable) | `gdb --args ./build/linux-relwithdebinfo/bin/academy <cmd>` |
| Debug GUI issue on Linux | replay route via curl per `docs/api.md` |
| Debug Windows-only issue | clean VM: `.\academy.exe serve --verbose` / DebugView / windbg |
| Deterministic report diff | `compile --freeze-timestamp … && diff golden/… data/reports/…` |
| Perf hotspot | `perf record -g ./build/linux-release/bin/academy <cmd> && perf report` |
| Windows release gate | §5.5 checklist on clean VM — blocking per release |

---

*Maintenance: this handbook updates whenever a command contract changes (CLI flags, presets, route endpoints, test tags). Preset and endpoint names are referenced verbatim by the SRS — rename neither without updating both documents. The Windows release gate (§5.5) is the only place where "works on Windows" is certified; no amount of Linux-green CI substitutes for it.*
