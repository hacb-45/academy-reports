#include "gui/http/assets.h"

namespace academy::gui {

std::string_view dashboardHtml() {
  // One self-contained page. Vanilla JS (no build chain, GR-07). Talks to the
  // /api/* routes that the CLI's services back, so the browser cycle is the CLI
  // cycle: roster -> calendar -> submission -> report.
  static constexpr std::string_view kHtml = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Academy Reports</title>
<style>
  :root { --bg:#f7f7f8; --card:#fff; --line:#dcdce0; --accent:#2563eb; }
  * { box-sizing:border-box; }
  body { font-family:system-ui,-apple-system,sans-serif; margin:0; background:var(--bg); color:#111; }
  header { background:#1f2937; color:#fff; padding:1rem 1.5rem; }
  header h1 { margin:0; font-size:1.2rem; }
  main { max-width:900px; margin:1.5rem auto; padding:0 1rem; }
  .bar, .card { background:var(--card); border:1px solid var(--line); border-radius:8px; padding:1rem; margin-bottom:1rem; }
  .bar { display:flex; gap:1rem; flex-wrap:wrap; align-items:end; }
  .field { display:flex; flex-direction:column; gap:.25rem; }
  label { font-size:.78rem; color:#555; }
  input { padding:.4rem .5rem; border:1px solid var(--line); border-radius:6px; font:inherit; }
  .card h2 { margin:0 0 .4rem; font-size:1rem; }
  .card p { margin:.2rem 0 .6rem; color:#555; font-size:.9rem; }
  code { background:#eef; padding:.05rem .3rem; border-radius:4px; }
  button { background:var(--accent); color:#fff; border:0; border-radius:6px; padding:.5rem .9rem; font:inherit; cursor:pointer; margin-top:.5rem; }
  #log { font-family:ui-monospace,monospace; white-space:pre-wrap; background:#0b1021; color:#d1d5db; padding:.75rem; border-radius:6px; min-height:2rem; font-size:.85rem; }
  #log .ok { color:#86efac; } #log .err { color:#fca5a5; }
  iframe { width:100%; height:70vh; border:1px solid var(--line); border-radius:6px; background:#fff; margin-top:.5rem; }
</style>
</head>
<body>
<header><h1>Academy Reports &mdash; Admin</h1></header>
<main>
  <div class="bar">
    <div class="field"><label for="year">Year (5&ndash;12)</label><input id="year" type="number" min="5" max="12" value="10" style="width:6rem"></div>
    <div class="field"><label for="period">Period (YYYY-MM)</label><input id="period" value="2026-11" style="width:9rem"></div>
  </div>

  <div class="card">
    <h2>1. Roster</h2>
    <p>CSV with header <code>name,year_of_study</code>. Each student is filed under their own year, so one combined roster covers every year (the Year field above is not used here).</p>
    <input type="file" id="rosterFile" accept=".csv,text/csv">
    <div><button onclick="importRoster()">Import roster</button></div>
  </div>

  <div class="card">
    <h2>2. Holidays (optional)</h2>
    <p>Class days are every weekday minus academy closed days. Leave empty for plain weekdays, or list closed days, e.g. <code>2026-11-25,2026-11-26</code>.</p>
    <input id="days" style="width:100%" placeholder="2026-11-25,2026-11-26">
    <div><button onclick="setHolidays()">Set holidays</button></div>
  </div>

  <div class="card">
    <h2>3. Teacher submission</h2>
    <p>Attendance grid CSV: <code>Turma,student_name,Total,1..31,notes</code> &mdash; mark attended days with <code>X</code> (Turma is ignored; names are matched against the <strong>Year</strong> selected above).</p>
    <input type="file" id="subFile" accept=".csv,text/csv">
    <div><button onclick="importSubmission()">Import submission</button></div>
  </div>

  <div class="card">
    <h2>4. Report</h2>
    <div><button onclick="compile()">Compile &amp; view report</button></div>
    <iframe id="report" title="Compiled report"></iframe>
  </div>

  <div class="card"><h2>Activity</h2><div id="log"></div></div>
</main>

<script>
  const $ = (id) => document.getElementById(id);
  const year = () => encodeURIComponent($('year').value.trim());
  const period = () => encodeURIComponent($('period').value.trim());

  function log(msg, ok) {
    const el = document.createElement('div');
    el.textContent = msg;
    if (ok !== undefined) el.className = ok ? 'ok' : 'err';
    $('log').prepend(el);
  }

  async function postText(url, body) {
    try {
      const res = await fetch(url, { method: 'POST', headers: { 'Content-Type': 'text/plain' }, body });
      log(url + ' -> ' + res.status + ' ' + (await res.text()), res.ok);
      return res.ok;
    } catch (e) { log(url + ' -> ' + e, false); return false; }
  }

  function readFile(input) {
    return new Promise((resolve, reject) => {
      const f = input.files[0];
      if (!f) { reject('choose a file first'); return; }
      const r = new FileReader();
      r.onload = () => resolve(r.result);
      r.onerror = () => reject('could not read the file');
      r.readAsText(f);
    });
  }

  async function importRoster() {
    try { await postText('/api/roster', await readFile($('rosterFile'))); }
    catch (e) { log('roster: ' + e, false); }
  }
  function setHolidays() {
    postText('/api/holidays?period=' + period(), $('days').value.trim());
  }
  async function importSubmission() {
    try { await postText('/api/submission?year=' + year() + '&period=' + period(), await readFile($('subFile'))); }
    catch (e) { log('submission: ' + e, false); }
  }
  async function compile() {
    const url = '/api/report/' + period();
    try {
      const res = await fetch(url);
      const text = await res.text();
      if (res.ok) { $('report').srcdoc = text; log(url + ' -> 200 (report shown below)', true); }
      else { log(url + ' -> ' + res.status + ' ' + text, false); }
    } catch (e) { log(url + ' -> ' + e, false); }
  }
</script>
</body>
</html>)HTML";
  return kHtml;
}

}  // namespace academy::gui
