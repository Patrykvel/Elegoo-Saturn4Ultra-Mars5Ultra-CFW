// ---------- Exposure times (sgexpo.c): file vs used per layer, "expo B N" (ms, "-" = the file's value) / "expo off" ----------
let exMem = null; try { exMem = localStorage.getItem("sgexmem"); } catch (e) {}              // the last "expo B N" line the user applied (survives a reload and the end of a job: the override itself ends with the job, the times are remembered)
const exMemMs = () => { const m = exMem && exMem.match(/^expo (\S+) (\S+)$/); return m ? [m[1], m[2]].map(x => /^\d+$/.test(x) ? +x / 1000 : null) : [null, null]; };
const EX = {open: false, b: null, n: null, bd: false, nd: false, busy: false, last: null, hov: null};   // last = the "expo B N" line applied in this job (for the Features toggle)
const exSec = ms => ms >= 10000 ? (ms / 1000).toFixed(1) : (ms / 1000).toFixed(2);
const exFmt = ms => ms == null || ms < 0 ? "–" : exSec(ms) + " s";
function exOpen(open) {
  if (open && !(L && L.expo)) return toast("Manual Exposure is not available (an older library)", true);
  EX.open = open; $("excard").hidden = !open;
  if (open) { EX.bd = EX.nd = false; EX.b = EX.n = null; exRender(); }
}
function exCls(E, layer) { return layer < E.bot ? 0 : layer < E.bot + E.trans ? 1 : 2; }
// what the chart knows about one layer (0-based): file time, used time (exposed layers: the run it belongs to; later layers: the pending edit), edited flag
function exAt(E, l) {
  const c = exCls(E, l), run = E.runs.find(r => l >= r[0] && l <= r[1]);
  const fb = E.fb >= 0 ? E.fb : E.hok ? E.hb : -1, fn = E.fn >= 0 ? E.fn : E.hok ? E.hn : -1;
  const file = run ? run[2] : c === 0 ? fb : c === 2 ? fn : -1;
  if (run) return {l, c, file, used: run[4], edited: run[3] >= 0, done: true};
  const plan = c === 0 && E.bon ? E.b : c === 2 && E.non ? E.n : null;
  return {l, c, file, used: plan, edited: plan != null, done: false};
}
function exTip(E) {
  const tip = $("extip"), svg = $("exchart").querySelector("svg");
  if (!E || !E.job || EX.hov == null || !svg) { tip.style.display = "none"; return; }
  const total = E.total > 0 ? E.total : Math.max(100, E.layer + 50);
  if (EX.hov < 0 || EX.hov >= total) { tip.style.display = "none"; return; }
  const a = exAt(E, EX.hov), name = ["bottom", "transition", "normal"][a.c];
  tip.innerHTML = `<b>Layer ${a.l + 1}</b> · ${name}` + (a.l === E.layer ? " · now" : "") +
    `<br>File <b>${exFmt(a.file)}</b>` +
    (a.used != null ? `<br>${a.done ? "Used" : "Will use"} <b${a.edited ? ' class="warm"' : ""}>${exFmt(a.used)}</b>${a.edited ? " · edited" : ""}` : `<br>${a.done ? "" : "not exposed yet"}`);
  tip.style.display = "block";
  const W = svg.getBoundingClientRect().width, px = (40 + 460 * (a.l + .5) / total) / 520 * W;
  tip.style.left = Math.min(Math.max(px + 10, 0), Math.max(0, W - tip.offsetWidth)) + "px";
  tip.style.top = "0px";
}
function exMove(e) {
  const E = L && L.expo, svg = $("exchart").querySelector("svg");
  if (!E || !E.job || !svg) return;
  const r = svg.getBoundingClientRect(), total = E.total > 0 ? E.total : Math.max(100, E.layer + 50);
  const l = Math.floor(((e.clientX - r.left) / r.width * 520 - 40) / 460 * total);
  EX.hov = l >= 0 && l < total ? l : null;
  $("exchart").innerHTML = exChart(E); exTip(E);
}
$("exwrap").addEventListener("pointermove", exMove);
$("exwrap").addEventListener("pointerleave", () => { EX.hov = null; const E = L && L.expo; if (E && E.job) $("exchart").innerHTML = exChart(E); exTip(null); });
function exChart(E) {
  const X0 = 40, X1 = 500, Y0 = 100, YT = 16;
  const total = E.total > 0 ? E.total : Math.max(100, E.layer + 50), tr0 = E.bot + E.trans;
  const norm = [E.fn, E.cf >= 0 && E.layer >= tr0 ? E.cf : 0, E.non ? E.n : 0, E.hok ? E.hn : 0];
  for (const r of E.runs) if (r[0] >= tr0) norm.push(r[2], r[3], r[4]);
  const vmax = Math.max(0, ...norm.filter(v => v > 0)) || 4000;
  const ymax = Math.max(1, Math.ceil(vmax * 1.4 / 1000)) * 1000;
  const x = l => X0 + (X1 - X0) * l / total, y = ms => Y0 - (Y0 - YT) * Math.min(ms, ymax) / ymax;
  const st = niceStep(ymax / 1000, 4);
  let o = "";
  for (let v = 0; v <= ymax / 1000 + 1e-9; v += st) o += `<line x1="${X0}" y1="${y(v * 1000).toFixed(1)}" x2="${X1}" y2="${y(v * 1000).toFixed(1)}" stroke="var(--line)"/><text x="${X0 - 6}" y="${(y(v * 1000) + 4).toFixed(1)}" fill="var(--muted2)" font-size="11" text-anchor="end">${+v.toFixed(2)}</text>`;
  const fb = E.fb >= 0 ? E.fb : E.hok ? E.hb : -1, fn = E.fn >= 0 ? E.fn : E.hok ? E.hn : -1;
  const dash = (l0, l1, v) => v >= 0 && l1 > l0 ? `<line x1="${x(l0).toFixed(1)}" y1="${y(v).toFixed(1)}" x2="${x(l1).toFixed(1)}" y2="${y(v).toFixed(1)}" stroke="var(--ink2)" stroke-dasharray="4 3"/>` : "";
  let clip = 0;
  for (const r of E.runs) {
    const w = Math.max(1, x(r[1] + 1) - x(r[0])), h = Y0 - y(r[4]);
    if (r[4] > ymax) clip = Math.max(clip, r[4]);
    o += `<rect x="${x(r[0]).toFixed(2)}" y="${y(r[4]).toFixed(1)}" width="${w.toFixed(2)}" height="${h.toFixed(1)}" fill="${r[3] >= 0 ? "var(--cyellow)" : "var(--cgreen)"}" opacity=".88"/>`;
  }
  o += dash(0, Math.min(E.bot, total), fb) + dash(tr0, total, fn);
  const cur = E.layer;
  if (E.non && cur + 1 < total) o += `<line x1="${x(Math.max(cur + 1, tr0)).toFixed(1)}" y1="${y(E.n).toFixed(1)}" x2="${X1}" y2="${y(E.n).toFixed(1)}" stroke="var(--cyellow)" stroke-width="2"/><text x="${X1}" y="${(y(E.n) - 5).toFixed(1)}" fill="var(--cyellow)" font-size="11" text-anchor="end">${exSec(E.n)} s</text>`;
  if (E.bon && cur + 1 < E.bot) o += `<line x1="${x(cur + 1).toFixed(1)}" y1="${y(E.b).toFixed(1)}" x2="${x(E.bot).toFixed(1)}" y2="${y(E.b).toFixed(1)}" stroke="var(--cyellow)" stroke-width="2"/>`;
  if (cur >= 0) o += `<line x1="${x(cur + .5).toFixed(1)}" y1="${YT - 4}" x2="${x(cur + .5).toFixed(1)}" y2="${Y0}" stroke="var(--ink)" stroke-width="1.5"/><text x="${(x(cur + .5) + (cur > total * .6 ? -4 : 4)).toFixed(1)}" y="${YT - 6}" fill="var(--ink)" font-size="11" text-anchor="${cur > total * .6 ? "end" : "start"}">layer ${cur + 1}</text>`;
  if (clip || fb > ymax) o += `<text x="${X0}" y="${YT - 6}" fill="var(--ink2)" font-size="11">${exSec(Math.max(clip, fb))} s ▸</text>`;
  o += `<text x="${X0}" y="116" fill="var(--muted2)" font-size="11">1</text><text x="${(X0 + X1) / 2}" y="116" fill="var(--muted2)" font-size="11" text-anchor="middle">${Math.round(total / 2)}</text><text x="${X1}" y="116" fill="var(--muted2)" font-size="11" text-anchor="end">${total}</text>`;
  if (E.bot) o += `<text x="${x(E.bot / 2).toFixed(1)}" y="128" fill="var(--muted2)" font-size="10" text-anchor="middle">bottom</text>`;
  if (E.trans) o += `<text x="${x(E.bot + E.trans / 2).toFixed(1)}" y="128" fill="var(--muted2)" font-size="10" text-anchor="middle">trans.</text>`;
  const hi = EX.hov != null && EX.hov >= 0 && EX.hov < total ? exAt(E, EX.hov) : null;     // pointer cursor (like the Force card): line + dot on the used level
  if (hi) {
    o += `<line x1="${x(EX.hov + .5).toFixed(1)}" y1="${YT - 4}" x2="${x(EX.hov + .5).toFixed(1)}" y2="${Y0}" stroke="var(--ink2)" stroke-width="1" stroke-dasharray="3 3"/>`;
    if (hi.used != null) o += `<circle cx="${x(EX.hov + .5).toFixed(1)}" cy="${y(hi.used).toFixed(1)}" r="4" fill="${hi.edited ? "var(--cyellow)" : "var(--cgreen)"}" stroke="var(--card)" stroke-width="2"/>`;
  }
  return `<svg viewBox="0 0 520 134" role="img" aria-label="Exposure time per layer, file and used">${o}</svg>`;
}
function exRender() {
  const E = L && L.expo;
  $("expill").hidden = !(E && (E.bon || E.non));
  $("exmxban").hidden = !(L && L.mx && L.mx.on);
  if (!EX.open) return;
  if (!E) { $("expill2").textContent = "N/A"; $("expill2").className = "dlpill"; $("exsub").textContent = "not available (an older library)"; return; }
  const job = !!E.job, edited = E.bon || E.non, cur = E.cs >= 0 ? E.cs : E.cf;
  const botDone = job && E.layer >= 0 && E.layer >= E.bot + E.trans;
  $("expill2").textContent = job ? "PRINTING" : "READY"; $("expill2").className = "dlpill" + (job ? " on" : "");
  $("exnow").textContent = job && cur >= 0 ? exFmt(cur) : "–";
  const cl = job && E.layer >= 0 ? ["bottom", "transition", "normal"][exCls(E, E.layer)] : "";
  $("exsub").textContent = !job ? (edited ? "no print job is running: the times set below apply from the first layer of the next job" : "no print job is running: set the exposure times now and they apply from the first layer of the next job")
    : `layer ${E.layer + 1} of ${E.total || "?"} · ${cl} layer · ${E.cs >= 0 ? "edited (file " + exFmt(E.cf) + ")" : "from the file"}`;
  const ban = [];
  if (E.bon && !botDone) ban.push(`Bottom layers ${exFmt(E.b)}` + (E.fb >= 0 ? ` (file ${exFmt(E.fb)})` : ""));
  if (E.non) ban.push(`Normal layers ${exFmt(E.n)}` + (E.fn >= 0 ? ` (file ${exFmt(E.fn)})` : ""));
  $("exban").hidden = !ban.length;
  if (ban.length) $("exban").innerHTML = `<b>EDITED</b>${ban.join(" · ")} ${job ? "from the next layer" : "for the next print job"}. Ends with ${job ? "the job" : "that job"}.`;
  $("exlegy").hidden = !(edited || E.runs.some(r => r[3] >= 0));
  document.querySelector("#excard .exhead").style.display = job ? "" : "none";
  $("exchart").innerHTML = job ? exChart(E) : ""; exTip(job ? E : null);
  const nn = E.total ? Math.max(0, E.total - E.bot - E.trans) : null;
  const tile = (lab, val, sub, hl) => `<div class="stat"><span class="label">${lab}</span><b${hl ? ' style="color: var(--warn)"' : ""}>${val}</b><div class="sub">${sub}</div></div>`;
  $("extiles").innerHTML = job ? tile("Bottom", exFmt(E.bon ? E.b : E.fb), `${E.bot} layers · ${E.bon ? "edited" : "file"}`, E.bon)
    + tile("Transition", E.trans ? "graded" : "none", `${E.trans} layers`, false)
    + tile("Normal", exFmt(E.non ? E.n : E.fn), `${nn == null ? "?" : nn} layers · ${E.non ? "edited" : "file"}`, E.non) : "";
  // fields: show the value in force (or the file's), keep what the user is typing
  const [mb, mn] = exMemMs();                               // no job: the file values are unknown, show the remembered times (not applied until Apply / the switch)
  if (!EX.bd || botDone) { EX.b = E.bon ? E.b / 1000 : E.fb >= 0 ? E.fb / 1000 : mb; if (botDone) EX.bd = false; }
  if (!EX.nd) EX.n = E.non ? E.n / 1000 : E.fn >= 0 ? E.fn / 1000 : mn;
  for (const [id, v, d, on, dis] of [["exbv", EX.b, EX.bd, E.bon && !botDone, !E.mode || botDone], ["exnv", EX.n, EX.nd, E.non, !E.mode]]) {
    const el = $(id); if (document.activeElement !== el) el.value = v == null ? "" : +v.toFixed(2);
    el.classList.toggle("ed", d || !!on); el.disabled = dis;
  }
  $("exfb").textContent = botDone ? ("bottom layers already printed" + (E.fb >= 0 ? " (file " + exFmt(E.fb) + ")" : "")) : (E.fb >= 0 ? "file " + exFmt(E.fb) : "file value: from the first bottom layer");
  $("exfn").textContent = E.fn >= 0 ? "file " + exFmt(E.fn) : E.hok ? "file " + exFmt(E.hn) : "file value: from the first normal layer";
  $("exfb").classList.toggle("ed", !!E.bon && !botDone); $("exfn").classList.toggle("ed", !!E.non);
  const can = E.mode && !EX.busy;
  for (const id of ["exbm", "exbp"]) $(id).disabled = !can || botDone;
  for (const id of ["exnm", "exnp"]) $(id).disabled = !can;
  $("exapply").disabled = !can || !((EX.bd && !botDone) || EX.nd);
  $("exrevert").disabled = !can || !edited;
  $("exwarn").hidden = E.mode;
  $("exwarn").textContent = "The app is in a different exposure mode here: the times cannot be changed.";
}
async function exApply() {
  const E = L && L.expo; if (!E || EX.busy) return;
  const botDone = E.job && E.layer >= 0 && E.layer >= E.bot + E.trans;
  const part = (v, d, on, file) => {
    if (v == null || isNaN(v)) return "-";
    const ms = Math.round(Math.max(0, Math.min(60, v)) * 1000);
    return (d || on) && !(file >= 0 && Math.abs(ms - file) <= 5) ? String(ms) : "-";
  };
  const b = botDone ? "-" : part(EX.b, EX.bd, E.bon, E.fb), n = part(EX.n, EX.nd, E.non, E.fn);
  EX.busy = true; exRender();
  try { await cmd(b === "-" && n === "-" ? "expo off" : `expo ${b} ${n}`); EX.last = b === "-" && n === "-" ? null : `expo ${b} ${n}`; if (EX.last) { exMem = EX.last; try { localStorage.setItem("sgexmem", exMem); } catch (e) {} } EX.bd = EX.nd = false; toast(E.job ? "Manual exposure set: from the next layer" : "Manual exposure set: it applies from the first layer of the next job"); }
  catch (e) { toast("Exposure: " + e.message, true); }
  EX.busy = false; exRender();
}
async function exRevert() {
  EX.busy = true; exRender();
  try { await cmd("expo off"); EX.last = null; EX.bd = EX.nd = false; toast("Manual exposure off: back to the file"); } catch (e) { toast("Exposure: " + e.message, true); }
  EX.busy = false; exRender();
}
function exStep(which, dir) {
  const k = which === "b" ? "b" : "n", dk = which === "b" ? "bd" : "nd", cur = EX[k] == null ? 0 : EX[k];
  EX[k] = Math.max(0, Math.min(60, Math.round((cur + dir * 0.1) * 100) / 100)); EX[dk] = true; exRender();
}
for (const [id, k, d] of [["exbv", "b", "bd"], ["exnv", "n", "nd"]])
  $(id).addEventListener("input", () => { const v = parseDec($(id).value); EX[k] = isNaN(v) ? null : Math.max(0, Math.min(60, v)); EX[d] = true; exRender(); });
$("exbm").addEventListener("click", () => exStep("b", -1)); $("exbp").addEventListener("click", () => exStep("b", 1));
$("exnm").addEventListener("click", () => exStep("n", -1)); $("exnp").addEventListener("click", () => exStep("n", 1));
$("exapply").addEventListener("click", exApply); $("exrevert").addEventListener("click", exRevert);

// ---------- resin profiles: sglog/resins/<name>.txt, lines "um bottom_ms normal_ms [wait_bot_ms wait_norm_ms [uv_pct [bot_layers trans_layers]]]" + optional "#efc mode inset_um edge_pct dim_pct taper"; saved by sgwebd /api/resin, selected with "resin NAME|off" ----------
const RDIR = SGLOG + "resins/";
const RP = {open: false, list: [], name: "", rows: [], efc: null, dirty: false, isnew: false, busy: false};
const rpFmtW = ms => ms > 0 ? +(ms / 1000).toFixed(1) + "" : "";
const rpFmtUv = uv => uv >= 30 && uv <= 100 ? uv + "" : "";
function rpParse(t) {
  const rows = [];
  let efc = null;
  for (const raw of t.split("\n")) {
    const ln = raw.trim();
    if (!ln) continue;
    if (ln.startsWith("#efc ")) {
      const ep = ln.slice(5).trim().split(/\s+/).map(Number);
      if (ep.length === 5 && ep.every(isFinite) && ep[0] >= 0 && ep[0] <= 2 && ep[1] >= 0 && ep[1] <= 500 &&
          ep[2] >= 50 && ep[2] <= 150 && ep[3] >= 10 && ep[3] <= 90 && ep[4] >= 0 && ep[4] <= 2) {
        efc = {mode: Math.round(ep[0]), inset: Math.round(ep[1]), edge: Math.round(ep[2]), dim: Math.round(ep[3]), taper: Math.round(ep[4])};
      }
      continue;
    }
    const p = ln.split(/\s+/);
    if (!((p.length === 3 || p.length === 5 || p.length === 6 || p.length === 8) && p.slice(0, Math.min(p.length, 6)).every(x => x !== "" && isFinite(+x)))) continue;
    const a = p.slice(0, 6).map(Number);
    const bl = p.length === 8 && p[6] !== "-" && isFinite(+p[6]) && +p[6] >= 1 && +p[6] <= 20 ? Math.round(+p[6]) + "" : "";
    const tl = p.length === 8 && p[7] !== "-" && isFinite(+p[7]) && +p[7] >= 0 && +p[7] <= 30 ? Math.round(+p[7]) + "" : "";
    rows.push({t: (a[0] / 1000).toFixed(3), b: +(a[1] / 1000).toFixed(2) + "", n: +(a[2] / 1000).toFixed(2) + "", wb: p.length >= 5 ? rpFmtW(a[3]) : "", wn: p.length >= 5 ? rpFmtW(a[4]) : "", uv: p.length >= 6 ? rpFmtUv(a[5]) : "", bl, tl});
  }
  return {rows, efc};
}
const rpAct = () => { const R = L && L.expo && L.expo.rp; return R ? R.name : ""; };
async function loadResins() {
  const list = []; let items = [];
  try { items = await listDir(RDIR); } catch (e) { items = []; }              // the folder does not exist before the first save
  for (const f of items) {
    if (f.size < 0 || !/\.txt$/i.test(f.name)) continue;
    try { const r = await fetch(RDIR + encodeURIComponent(f.name) + "?m=" + f.mtime, {cache: "no-store"}); if (r.ok) { const parsed = rpParse(await r.text()); list.push({name: f.name.slice(0, -4), rows: parsed.rows, efc: parsed.efc}); } } catch (e) {}
  }
  RP.list = list.sort((a, b) => a.name.localeCompare(b.name));
  if (!RP.isnew && !RP.list.some(p => p.name === RP.name)) rpPick(rpAct() && RP.list.some(p => p.name === rpAct()) ? rpAct() : RP.list.length ? RP.list[0].name : "");
  else if (!RP.dirty && !RP.isnew) rpPick(RP.name);
  rpTable(); rpRender();
  if (typeof window.calOnResinUpdate === "function") window.calOnResinUpdate();
  if (typeof efcRender === "function") efcRender();
}
function rpSyncEfcUi() {
  const sw = $("rpefcsw"), sum = $("rpefcsum");
  if (!sw) return;
  const on = !!RP.efc;
  sw.checked = on;
  if (!sum) return;
  sum.hidden = !on;
  if (!on) return;
  const e = RP.efc, snames = ["2-Stage (Core + Edge)", "Erosion", "Edge Dimming"], tnames = ["Auto", "Linear", "Flat"];
  const extra = e.mode === 0 ? `Edge ${e.edge}%` : e.mode === 2 ? `Dim ${e.dim}% · Taper ${tnames[e.taper || 0]}` : `Taper ${tnames[e.taper || 0]}`;
  sum.textContent = `Saved EFC: ${snames[e.mode] || "2-Stage"} · ${(e.inset / 1000).toFixed(2)} mm · ${extra} — edit values in the Elephant Foot Compensation card.`;
}
function rpPick(name) {
  const p = RP.list.find(x => x.name === name);
  RP.name = p ? name : ""; RP.rows = p ? p.rows.map(r => ({...r})) : [{t: "0.050", b: "", n: "", wb: "", wn: "", uv: "", bl: "", tl: ""}]; RP.efc = p && p.efc ? {...p.efc} : null; RP.dirty = false; RP.isnew = !p;
  rpSyncEfcUi();
}
function rpOpen(open) {
  if (open && !(L && L.expo && L.expo.rp)) return toast("Resin profiles are not available (an older library)", true);
  RP.open = open; $("rpcard").hidden = !open;
  if (open) { RP.isnew = false; loadResins(); }
}
function rpCap(label, k, val, step, min, max, unit, ph, def, tip) {
  return `<div class="sg-cap"${tip ? ` title="${tip}"` : ""}><span class="sg-cap-name">${label}</span>` +
    `<div class="sg-step">` +
    `<button type="button" class="sg-step-btn" data-sgstep="-1" aria-label="Decrease ${label}">−</button>` +
    `<span class="sg-step-val"><input data-k="${k}" data-step="${step}" data-min="${min}" data-max="${max}"${def !== "" ? ` data-def="${def}"` : ""} inputmode="decimal"${ph ? ` placeholder="${ph}"` : ""} value="${esc(val)}" aria-label="${label}">${unit ? `<em>${unit}</em>` : ""}</span>` +
    `<button type="button" class="sg-step-btn" data-sgstep="1" aria-label="Increase ${label}">+</button>` +
    `</div></div>`;
}
function rpTable() {
  $("rptab").innerHTML = RP.rows.map((r, i) =>
    `<tr data-i="${i}"><td><div class="rp-row">` +
    `<div class="rp-row-head"><span class="rp-row-title">Thickness #${i + 1}</span><span class="cn" data-cn></span>` +
    `<button type="button" class="rx" data-del="${i}" aria-label="Remove this row">×</button></div>` +
    `<div class="sg-cap-grid cols-3">` +
    rpCap("Layer height", "t", r.t, "0.005", "0.005", "0.200", "mm", "0.050", "0.050", "") +
    rpCap("Bottom exposure", "b", r.b, "0.5", "0", "60", "s", "", "25", "") +
    rpCap("Normal exposure", "n", r.n, "0.05", "0", "60", "s", "", "2.0", "") +
    rpCap("Wait before bottom", "wb", r.wb || "", "1", "0.5", "900", "s", "slicer", "10", "Max wait before print on bottom layers (blank = slicer)") +
    rpCap("Wait before normal", "wn", r.wn || "", "1", "0.5", "900", "s", "slicer", "5", "Max wait before print on normal layers (blank = slicer)") +
    rpCap("UV Power", "uv", r.uv || "", "5", "30", "100", "%", "100", "100", "UV LED power % PWM (30–100, blank = 100%)") +
    rpCap("Bottom layers", "bl", r.bl || "", "1", "1", "20", "L", "slicer", "4", "Global bottom layers for prints, Exposure Calibration & EFC Calibration (1–20, blank = print file)") +
    rpCap("Transition layers", "tl", r.tl || "", "1", "0", "30", "L", "slicer", "6", "Global transition layers for prints, Exposure Calibration & EFC Calibration (0–30, blank = print file)") +
    `</div></div></td></tr>`).join("");
}
function rpCheck() {                                   // -> {err, lines}
  const name = $("rpname").value.trim(), seen = new Set(), lines = [];
  if (!/^[A-Za-z0-9_.-]([A-Za-z0-9 _.-]{0,30}[A-Za-z0-9_.-])?$/.test(name) || /^(off|standard)$/i.test(name)) return {err: "give the resin a name (letters, digits, space, . _ -)"};
  if (!RP.rows.length) return {err: "add a thickness row"};
  for (const r of RP.rows) {
    const um = Math.round(parseDec(r.t) * 1000), b = Math.round(parseDec(r.b) * 1000), n = Math.round(parseDec(r.n) * 1000);
    const wbs = (r.wb || "").trim(), wns = (r.wn || "").trim(), uvs = (r.uv || "").trim();
    const bls = (r.bl || "").trim(), tls = (r.tl || "").trim();
    const wb = wbs === "" ? 0 : Math.round(parseDec(wbs) * 1000), wn = wns === "" ? 0 : Math.round(parseDec(wns) * 1000);
    const uv = uvs === "" ? 0 : Math.round(parseDec(uvs));
    const bl = bls === "" ? null : Math.round(parseDec(bls)), tl = tls === "" ? null : Math.round(parseDec(tls));
    if (!(um >= 1 && um <= 2000)) return {err: "layer thickness 0.001 to 2 mm"};
    if (![b, n].every(v => v >= 0 && v <= 60000)) return {err: "exposure times 0 to 60 s, both columns"};
    if ((wbs !== "" && !(wb >= 100 && wb <= 900000)) || (wns !== "" && !(wn >= 100 && wn <= 900000))) return {err: "wait times 0.1 to 900 s (or blank for slicer)"};
    if (uvs !== "" && !(uv >= 30 && uv <= 100)) return {err: "UV power 30 to 100% (or blank for 100%)"};
    if (bl !== null && !(bl >= 1 && bl <= 20)) return {err: "bottom layers 1 to 20 (or blank for file)"};
    if (tl !== null && !(tl >= 0 && tl <= 30)) return {err: "transition layers 0 to 30 (or blank for file)"};
    if (seen.has(um)) return {err: `thickness ${(um / 1000).toFixed(3)} mm twice`};
    seen.add(um);
    lines.push(bl === null && tl === null ? `${um} ${b} ${n} ${wb} ${wn} ${uv}` : `${um} ${b} ${n} ${wb} ${wn} ${uv} ${bl === null ? "-" : bl} ${tl === null ? "-" : tl}`);
  }
  if (RP.efc) {
    const em = Math.max(0, Math.min(2, Math.round(RP.efc.mode || 0)));
    const ei = Math.max(0, Math.min(1000, Math.round(RP.efc.inset || 0)));
    const ee = Math.max(50, Math.min(150, Math.round(RP.efc.edge || 100)));
    const ed = Math.max(10, Math.min(90, Math.round(RP.efc.dim || 40)));
    const et = Math.max(0, Math.min(2, Math.round(RP.efc.taper || 0)));
    lines.push(`#efc ${em} ${ei} ${ee} ${ed} ${et}`);
  }
  return {err: "", lines, name};
}
function rpRender() {
  const E = L && L.expo, R = E && E.rp;
  if (!RP.open) return;
  if (!R) { $("rpstate").textContent = "N/A"; return; }
  const job = !!E.job, act = R.name, manual = !!(E.bon || E.non), mx = !!(L.mx && L.mx.on);
  $("rpstate").textContent = act || "Off"; $("rppill").textContent = act ? "ON" : "OFF"; $("rppill").className = "dlpill" + (act ? " on" : "");
  const cur = E.cs >= 0 ? E.cs : E.cf, th = R.th, uvTxt = R.uv >= 30 && R.uv < 100 ? ` · UV ${R.uv}%` : "";
  const hasNow = !!(act && job && th);
  $("rpnow").hidden = !hasNow;
  $("rpnow").textContent = hasNow ? `${(th / 1000).toFixed(3)} mm` + (R.row >= 0 ? ` → ${exFmt(cur)}${uvTxt}` : " → no row, file time") : "";
  $("rpsub").textContent = !act ? "no profile in use: the times of the print file" : job ? `layer ${E.layer + 1} of ${E.total || "?"} · ${R.err ? "profile file unreadable" : R.n + " thickness" + (R.n === 1 ? "" : "es")}` : "applies from the first layer of the next job";
  const ban = [];
  if (manual && act) ban.push("Manual Exposure times are set: they take priority over the profile.");
  if (mx) ban.push("Multi Exposure is on: switch it off first.");
  if (R.err && act) ban.push("The profile file is missing or has no valid rows.");
  $("rpban").hidden = !ban.length; $("rpban").textContent = ban.join(" ");
  const selSaved = !RP.isnew && RP.list.some(p => p.name === RP.name);
  const isActSel = !!(act && act === RP.name);
  const sw = $("rpsw"); sw.checked = isActSel; sw.disabled = !!(mx || RP.busy || (!isActSel && !selSaved));
  const sel = $("rpsel"), want = RP.isnew ? "\u0001new" : RP.name;
  const opts = RP.list.map(p => `<option value="${esc(p.name)}">${esc(p.name)}${p.name === act ? "  (in use)" : ""}</option>`).join("") + (RP.isnew ? `<option value="\u0001new">(new profile)</option>` : "");
  if (sel.dataset.h !== opts) { sel.innerHTML = opts || `<option value="">(none yet)</option>`; sel.dataset.h = opts; }
  sel.value = want;
  if (document.activeElement !== $("rpname")) $("rpname").value = RP.name;
  const chk = rpCheck(), same = act && act === RP.name && !RP.dirty;
  $("rpchk").textContent = RP.dirty && chk.err ? chk.err : "";
  $("rpsave").disabled = !!(RP.busy || chk.err || !(RP.dirty || RP.isnew));
  $("rpcancel").disabled = !RP.dirty && !RP.isnew;
  $("rpdel").disabled = !!(RP.busy || RP.isnew || !RP.name);
  for (const tr of document.querySelectorAll("#rptab tr[data-i]")) {
    const i = +tr.dataset.i, um = Math.round(parseDec(RP.rows[i] && RP.rows[i].t) * 1000);
    tr.classList.toggle("cur", !!(same && job && th && Math.abs(um - th) < 2));
    tr.querySelector("[data-cn]").textContent = same && job && R.cnt[i] != null ? R.cnt[i] + " layers" : "";
  }
  const miss = R.miss || [];
  $("rpmiss").hidden = !(act && miss.length);
  if (miss.length) $("rpmiss").innerHTML = `<b>NO ROW</b>file times used for: ` + miss.map(m => `${(m[0] / 1000).toFixed(3)} mm × ${m[1]}`).join(" · ");
}
async function rpDo(fn) { RP.busy = true; rpRender(); try { await fn(); } catch (e) { toast("Resin profile: " + e.message, true); } RP.busy = false; rpRender(); }
$("rpclose").addEventListener("click", () => rpOpen(false));
$("rpsel").addEventListener("change", () => {
  const v = $("rpsel").value;
  if (v === "\u0001new") return;
  rpDo(async () => {
    rpPick(v); rpTable();
    if (rpAct() && rpAct() !== v) {
      await cmd("resin " + v);
      localStorage.setItem("sgresin", v);
      toast("Resin profile on: " + v);
      if (typeof window.calOnResinUpdate === "function") window.calOnResinUpdate();
      if (typeof efcRender === "function") efcRender();
    }
  });
});
$("rpnew").addEventListener("click", () => { RP.name = ""; RP.rows = [{t: "0.050", b: "", n: "", wb: "", wn: "", uv: "", bl: "", tl: ""}]; RP.efc = null; RP.dirty = false; RP.isnew = true; rpSyncEfcUi(); rpTable(); rpRender(); $("rpname").focus(); });
$("rpname").addEventListener("input", () => { RP.name = $("rpname").value; RP.dirty = true; RP.isnew = RP.isnew || !RP.list.some(p => p.name === RP.name); rpRender(); });
$("rptab").addEventListener("input", e => { const tr = e.target.closest("tr[data-i]"); if (!tr || !e.target.dataset.k) return; RP.rows[+tr.dataset.i][e.target.dataset.k] = e.target.value; RP.dirty = true; rpRender(); });
$("rptab").addEventListener("click", e => { const b = e.target.closest("[data-del]"); if (!b) return; RP.rows.splice(+b.dataset.del, 1); RP.dirty = true; rpTable(); rpRender(); });
$("rpadd").addEventListener("click", () => { RP.rows.push({t: "", b: "", n: "", wb: "", wn: "", uv: "", bl: "", tl: ""}); RP.dirty = true; rpTable(); rpRender(); });
$("rpcancel").addEventListener("click", () => { RP.isnew = false; rpPick(RP.list.some(p => p.name === rpAct()) ? rpAct() : RP.list.length ? RP.list[0].name : ""); rpTable(); rpRender(); });
$("rpsave").addEventListener("click", () => rpDo(async () => {
  const c = rpCheck(); if (c.err) throw new Error(c.err);
  if (RP.list.some(p => p.name === c.name) && !RP.isnew ? false : RP.list.some(p => p.name === c.name) && !await ask({title: "Overwrite the profile?", body: `A profile named <b>${esc(c.name)}</b> exists. Replace it?`, ok: "Replace"})) return;
  const wasNew = RP.isnew;
  await helper("/api/resin", c.name + "\n" + c.lines.join("\n"));
  RP.name = c.name; RP.dirty = false; RP.isnew = false;
  if (rpAct() && (rpAct() === c.name || wasNew)) await cmd("resin " + c.name);
  localStorage.setItem("sgresin", c.name); toast("Resin profile saved: " + c.name);
  await loadResins();
}));
$("rpdel").addEventListener("click", () => rpDo(async () => {
  const n = RP.name; if (!n) return;
  if (!await ask({title: "Delete the resin profile?", body: `<b>${esc(n)}</b> will be deleted from the printer.`, ok: "Delete"})) return;
  if (rpAct() === n) await cmd("resin off");
  await helper("/api/resindel", n); toast("Resin profile deleted: " + n);
  RP.isnew = false; RP.name = ""; await loadResins();
}));
$("rpsw").addEventListener("click", e => { e.preventDefault(); rpDo(async () => {
  if (rpAct() && rpAct() === RP.name) {
    await cmd("resin off"); toast("Resin profile off: the times of the file");
  } else {
    if (RP.isnew || !RP.list.some(p => p.name === RP.name)) throw new Error("save the profile first");
    await cmd("resin " + RP.name); localStorage.setItem("sgresin", RP.name); toast("Resin profile on: " + RP.name);
  }
  if (typeof window.calOnResinUpdate === "function") window.calOnResinUpdate();
  if (typeof efcRender === "function") efcRender();
}); });
$("exclose").addEventListener("click", () => exOpen(false));
if ($("rpefcsw")) {
  $("rpefcsw").addEventListener("change", () => {
    if ($("rpefcsw").checked) {
      const EF = L && L.efc;
      RP.efc = EF ? {mode: EF.mode || 0, inset: EF.inset != null ? EF.inset : 150, edge: EF.edge_pct || 100, dim: EF.dim_pct || 40, taper: EF.taper || 0}
                  : {mode: 0, inset: 150, edge: 100, dim: 40, taper: 0};
    } else {
      RP.efc = null;
    }
    RP.dirty = true; rpSyncEfcUi(); rpRender();
  });
}

// ---------- Multi Exposure (sgmx.c): "mx on|off", "mx set T1 T2 T3 T4 MIRX MIRY" (boxes TL TR BL BR as the card shows them) ----------
// live.json "mx": {on, t[4], mirx, miry, st 0 idle|1 planned|2 running, k, n, cap, over, err, layers: [[layer, stages, skipped, g1..g4, total], newest first]}; absent in the normal build
const MX = {open: false, T: [5, 10, 15, 20], dirty: false, mirx: 0, miry: 0, mdirty: false, tmr: null, built: false};
// the boxes are numbered as the image reaches the display board and drawn like the build plate in the slicer (the rear row on top, left and right swapped against the view from the front of the printer) (measured in the dry run: 1 front right, 2 front left, 3 rear right, 4 rear left)
const MXN = ["front right", "front left", "rear right", "rear left"];
const mxf = x => (Math.round(x * 100) / 100).toString();
const mxMan = () => { const E = L && L.expo; return !!(E && (E.bon || E.non)); };
function mxOpen(open) {
  if (open && !(L && L.mx)) return toast("Multi Exposure is not available (it needs the AA firmware build)", true);
  MX.open = open; $("mxcard").hidden = !open;
  if (open) { MX.dirty = MX.mdirty = false; mxRender(); }
}
function mxBuild() {
  const m = $("qmap"); m.innerHTML = "";
  for (const i of [2, 3, 0, 1]) {                                       // as in the slicer: top row = rear (rear right, rear left), bottom row = front (front right, front left): left and right swapped against the view from the front
    const d = document.createElement("div"); d.className = "qbox"; d.id = "mxq" + i;
    d.innerHTML = `<div class="qfill"></div><div class="qn"><span>${i + 1}</span><small>${MXN[i]}</small></div>` +
      `<div class="exctl"><button class="sb" data-i="${i}" data-d="-1" aria-label="0.1 s shorter, quadrant ${i + 1}">−</button><label><input type="number" min="0.1" step="0.1" inputmode="decimal" data-i="${i}" aria-label="Quadrant ${i + 1} exposure in seconds"><span>s</span></label><button class="sb" data-i="${i}" data-d="1" aria-label="0.1 s longer, quadrant ${i + 1}">+</button></div>`;
    m.appendChild(d);
  }
  MX.built = true;
}
function mxStages(T) {
  const o = [0, 1, 2, 3].sort((a, b) => T[a] - T[b]), s = []; let prev = 0;
  o.forEach((q, k) => { if (T[q] > prev + 1e-9) { s.push({dt: T[q] - prev, q: o.slice(k).sort()}); prev = T[q]; } });
  return s;
}
function mxSendSoon() {                                      // the times go to the printer 0.7 s after the last edit; they apply from the next layer
  clearTimeout(MX.tmr); MX.tmr = setTimeout(mxSend, 700);
}
async function mxSend() {
  const T = MX.T.map(v => Math.max(0.1, v).toFixed(3));
  try { await cmd(`mx set ${T.join(" ")} ${MX.mirx} ${MX.miry}`); MX.dirty = MX.mdirty = false; }
  catch (e) { toast("Multi Exposure: " + e.message, true); MX.dirty = MX.mdirty = false; }
  mxRender();
}
let mxFromTmr = null, mxFromDirty = false;
const mxFromVal = () => Math.max(1, Math.min(99999, Math.round(+$("mxfrom").value || 1)));
function mxFromSoon() {                                                // the start layer goes to the printer 0.7 s after the last edit
  mxFromDirty = true; clearTimeout(mxFromTmr);
  mxFromTmr = setTimeout(async () => {
    try { await cmd(`mx from ${mxFromVal()}`); } catch (e) { toast("Multi Exposure: " + e.message, true); }
    mxFromDirty = false; mxRender();
  }, 700);
}
$("mxfrom").addEventListener("input", mxFromSoon);
$("mxfrom").addEventListener("change", () => { $("mxfrom").value = mxFromVal(); mxFromSoon(); });
$("mxfromm").addEventListener("click", () => { $("mxfrom").value = Math.max(1, mxFromVal() - 1); mxFromSoon(); });
$("mxfromp").addEventListener("click", () => { $("mxfrom").value = mxFromVal() + 1; mxFromSoon(); });
function mxRender() {
  const M = L && L.mx;
  if (!MX.open) return;
  if (!MX.built) mxBuild();
  $("mxfromrow").hidden = !(M && M.from !== undefined);                // an older library has no start layer
  if (M && M.from !== undefined && !mxFromDirty && document.activeElement !== $("mxfrom")) $("mxfrom").value = M.from;
  if (!M) { $("mxstate").textContent = "N/A"; return; }
  const man = mxMan(), on = !!M.on && !man;
  if (!MX.dirty) MX.T = M.t.slice();
  if (!MX.mdirty) { MX.mirx = M.mirx; MX.miry = M.miry; }
  const T = MX.T, mx = Math.max(...T), mn = Math.min(...T), s = mxStages(T);
  $("mxexcl").hidden = !man;
  for (let i = 0; i < 4; i++) {
    const q = $("mxq" + i), inp = q.querySelector("input");
    if (document.activeElement !== inp) inp.value = +T[i].toFixed(2);
    q.querySelector(".qfill").style.opacity = (.1 + .5 * (T[i] - mn) / Math.max(mx - mn, 1e-9)).toFixed(2);
    q.style.opacity = man ? .5 : 1;
    q.classList.toggle("run", M.st === 2 && M.k >= 1 && !!s[M.k - 1] && s[M.k - 1].q.includes(i));
    inp.disabled = man; q.querySelectorAll("button").forEach(b => { b.disabled = man; });
  }
  let h = "<tr><th>Stage</th><th>Lit quadrants</th><th>UV on (s)</th></tr>";
  s.forEach((x, k) => { h += `<tr class="${M.st === 2 && M.k === k + 1 ? "cur" : ""}"><td>${k + 1}</td><td>${x.q.map(i => i + 1).join(" · ")}</td><td>${mxf(x.dt)}</td></tr>`; });
  $("mxstg").innerHTML = h;
  let l = "<tr><th>Layer</th><th>1</th><th>2</th><th>3</th><th>4</th><th>Stages</th><th>Layer total</th></tr>";
  if (M.layers.length) M.layers.forEach((r, n) => {
    const done = r[1] > 0, cells = [3, 4, 5, 6].map(j => r[j] === -1 ? '<td class="skip">empty</td>' : r[j] < 0 ? '<td class="skip">–</td>' : `<td class="ok">${mxf(r[j])}</td>`).join("");
    l += `<tr class="${n === 0 ? "cur" : ""}"><td>${r[0] + 1}</td>${cells}<td>${done ? r[1] : "–"}${r[2] > 0 ? ` <span class="dim">(${r[2]} skipped)</span>` : ""}</td><td>${mxf(r[7])} s</td></tr>`;
  });
  else l += '<tr><td colspan="7" class="dim">No layer yet</td></tr>';
  $("mxlast").innerHTML = l;
  const st = $("mxstate");
  if (man) { st.textContent = "Off"; }
  else if (M.on && M.st === 2) { st.textContent = "On"; }
  else if (M.on) { st.textContent = "On"; }
  else { st.textContent = "Off"; }
  const now = $("mxnow"), r0 = M.layers[0];
  now.hidden = !(M.on && M.err);                                   // only a problem is shown; the per-layer info line is gone
  now.classList.toggle("warn", !!M.err);
  now.textContent = M.err ? "Last layer note: " + M.err : "";
}
$("qmap").addEventListener("click", e => {
  const b = e.target.closest("button.sb"); if (!b || b.disabled) return;
  const i = +b.dataset.i; MX.T[i] = Math.max(0.1, Math.round((MX.T[i] + 0.1 * b.dataset.d) * 10) / 10); MX.dirty = true; mxRender(); mxSendSoon();
});
$("qmap").addEventListener("input", e => { const v = parseDec(e.target.value); if (v > 0 && e.target.dataset.i !== undefined) { MX.T[+e.target.dataset.i] = v; MX.dirty = true; mxRender(); mxSendSoon(); } });
$("mxclose").addEventListener("click", () => mxOpen(false));
$("mxmorebar").addEventListener("click", () => {             // hide / show everything below the quadrants (not remembered)
  const open = $("mxmore").hidden; $("mxmore").hidden = !open;
  $("mxmorebar").setAttribute("aria-expanded", String(open)); $("mxmorebar").lastChild.textContent = open ? "▴" : "▾";
});
// the switch = its row in the Features list (cxTick keeps it in step)
$("mxsw").addEventListener("click", e => { e.preventDefault(); const r = featRows().flatMap(x => x.rows).find(x => x.key === "mxe"); if (r && !r.dis) r.go(); });

// ---------- Flex Plate (sgmach.c "flex on|off"): factory Z values (OFF) or factory + 3.0 mm (ON) ----------
// live.json "flex": {st: 0 factory | 1 +3.0 | 2 custom, v: [zero, lev_a, lev_b, det_a, det_b, line_max, line_min, heat_e, heat_z, reserved], axz, axs}
const FX = {open: false, busy: false};
const FXROWS = [["Z limit and leveling"],
  ["Z-axis zero position", "I0 A0 Y", 0, 0, 3, "mm"], ["Auto-leveling start", "I205 A", 1, 3, 6, "mm"], ["Auto-leveling end", "I205 B", 2, -3, 0, "mm"],
  ["Resin detection"],
  ["Detection start", "I204 A", 3, 45, 48, "mm"], ["Detection end", "I204 B", 4, 3, 6, "mm"],
  ["Lowest resin line", "I4 Y · no factory value found: the printer's value is taken as factory", 6, 8, 11, "mm"],
  ["Highest resin line", "I4 X · no factory value found: the printer's value is taken as factory", 5, 32, 35, "mm"],
  ["Vat heating (stirring with the plate)"],
  ["Lower position", "I215 Z", 8, 5, 8, "mm"], ["Upper position", "I215 E", 7, 18, 21, "mm"],
  ["Resin volume estimate"],
  ["Volume compensation (subtracted from the estimate)", "I204 R · +3.0 mm × 143 × 244 ÷ 1000 = +104.7 ml", 9, 100, 204.7, "ml"],
  ["Dashboard (this mod, not a printer parameter)"],
  ["Pre-heat / mixing Z low", "Plate into the resin", -1, 3, 6, "mm"]];
const fxNum = (v, u) => (Math.round(v * 10) / 10).toFixed(1) + (u === "ml" ? " ml" : "");
const fxRowSet = (F, r) => [F && F.s && F.s[r[2]] != null ? F.s[r[2]] : r[3], F && F.f && F.f[r[2]] != null ? F.f[r[2]] : r[4]];
const fxHasRow = (F, r) => r.length === 1 || r[2] < 0 || (F && F.v && F.v[r[2]] != null);
// the state of the Flex Plate sets, judged WITHOUT the Z zero (row index 0): the printer rewrites it after every levelling (the measured floor
// contact, e.g. 3.3 mm for the +3.0 set), so it must not decide "matches neither". The library does the same since its next power cycle.
function fxClass(F) {
  if (!F || !F.v || F.st !== 2) return;
  try {
    let std = true, flex = true;
    for (const r of FXROWS) if (r.length > 1 && r[2] > 0 && F.v[r[2]] != null) {
      const v = F.v[r[2]], [sv, fv] = fxRowSet(F, r), t = r[2] === 9 ? 0.1 : 0.02;
      if (Math.abs(v - sv) > t) std = false;
      if (Math.abs(v - fv) > t) flex = false;
    }
    F.st = std ? 0 : flex ? 1 : 2;
  } catch (e) {}
}
function fxIdle() { const H = heat(); return !(L && L.job && L.job.active) && !(H && H.printing); }
function fxOpen(open) {
  if (open && !(L && L.flex)) return toast("Flex Plate is not available (an older library)", true);
  FX.open = open; $("fxcard").hidden = !open; $("fxopen").setAttribute("aria-expanded", open);
  if (open) fxRender();
}
const FXPILL = [["OFF · standard plate", ""], ["ON · flex plate", " on"], ["CUSTOM · matches neither", " red"]];
const FANU = {open: false, dirty: false, busy: false};
function fanOpen(open) {
  FANU.open = open;
  $("fancard").hidden = !open;
  if (open) { FANU.dirty = false; fanRender(); }
}
$("fanclose").addEventListener("click", () => fanOpen(false));
function fanRender() {
  const F = L && L.fan;
  const tf = $("tuvfan");
  if (tf) tf.textContent = F && F.ok && F.pct > 0 ? `· fan ${F.pct}%` : "";
  if (!F || !F.ok) return;
  const stMap = {off: "Off", idle: "Idle", manual: "Manual", kick: "Starting", test: "Testing"};
  $("fanstate").textContent = (stMap[F.state] || F.state) + (F.pct > 0 ? ` · ${F.pct}%` : "");
  $("fansub").textContent = F.en
    ? `Manual ${F.speed}% while printing` + (F.test > 0 ? ` · test ${F.pct}% (${F.test} s)` : "")
    : `Stock 100% fan control` + (F.test > 0 ? ` · test ${F.pct}% (${F.test} s)` : "");
  if (!FANU.dirty && !FANU.busy) {
    $("fanen").checked = !!F.en;
    $("fanspeed").value = F.speed;
    $("fanspeedrange").value = F.speed;
  }
  const printing = !!(L && L.job && L.job.active);
  for (const b of document.querySelectorAll("#fantestrow button[data-fantest]"))
    b.disabled = FANU.busy || printing;
  $("fantestmsg").textContent = printing ? "Idle test disabled while printing." : (F.test > 0 ? `Testing at ${F.pct}% (${F.test} s left)…` : "");
  $("fansave").disabled = FANU.busy;
}
$("fanen").addEventListener("change", () => { FANU.dirty = true; });
$("fanspeedrange").addEventListener("input", () => {
  $("fanspeed").value = $("fanspeedrange").value;
  FANU.dirty = true;
});
$("fanspeed").addEventListener("input", () => {
  const v = Math.max(20, Math.min(100, Math.round(+$("fanspeed").value || 60)));
  $("fanspeedrange").value = v;
  FANU.dirty = true;
});
$("fansave").addEventListener("click", async () => {
  const en = $("fanen").checked ? 1 : 0;
  const spd = Math.max(20, Math.min(100, Math.round(+$("fanspeed").value || 60)));
  $("fanspeed").value = spd; $("fanspeedrange").value = spd;
  FANU.busy = true; $("fanres").textContent = "Saving…"; fanRender();
  try {
    await cmd(`fan set ${en} ${spd}`);
    FANU.dirty = false;
    $("fanres").textContent = en ? `Manual: ${spd}% while printing` : "Off (stock fan mode restored)";
    toast(en ? `Cooling Fan: ${spd}%` : "Cooling Fan off (stock)");
  } catch (e) {
    $("fanres").textContent = "Error: " + e.message;
    toast("Cooling Fan: " + e.message, true);
  } finally {
    FANU.busy = false; fanRender();
  }
});
for (const b of document.querySelectorAll("#fantestrow button[data-fantest]")) {
  b.addEventListener("click", async () => {
    const pct = +b.dataset.fantest;
    FANU.busy = true; fanRender();
    try {
      await cmd(`fan test ${pct}`);
      toast(pct > 0 ? `Fan test ${pct}% (10 s)` : "Fan test stopped");
    } catch (e) {
      toast("Fan test: " + e.message, true);
    } finally {
      FANU.busy = false; fanRender();
    }
  });
}

const TTAB = {cur: "spd"};
function tiltTab(tab, scroll) {
  TTAB.cur = tab;
  $("tspdpanel").hidden = tab !== "spd";
  $("dlcard").hidden = tab !== "dl";
  $("spcard").hidden = tab !== "sp";
  for (const b of document.querySelectorAll("#ttabs button[data-ttab]")) {
    const on = b.dataset.ttab === tab;
    b.classList.toggle("on", on);
    b.setAttribute("aria-selected", on ? "true" : "false");
  }
  if (tab === "spd") tFit();
  if (tab === "dl") { DLS.open = true; if (!DLS.dirty) DLS.d = null; DLS.html = ""; dlRender(); }
  if (tab === "sp") { SPU.open = true; spRender(); }
  if (scroll) $("tiltcard").scrollIntoView({behavior: "smooth", block: "nearest"});
}
for (const b of document.querySelectorAll("#ttabs button[data-ttab]"))
  b.addEventListener("click", () => tiltTab(b.dataset.ttab));
function tiltTabsSync() {
  const T = L && L.tilt, D = L && L.dl, P = L && L.peel;
  $("tdot-spd").classList.toggle("live", !!(T && T.cust));
  $("tdot-dl").classList.toggle("live", !!(D && D.on));
  $("tdot-sp").classList.toggle("live", !!(P && P.on));
  const parts = [`N = ${liveSharedN()}`];
  parts.push(T && T.cust ? "Speed: Custom" : "Speed: Stock");
  const lastD = D && D.h && D.h.length ? D.h[D.h.length - 1] : null;
  parts.push(D && D.on ? (lastD ? `Lift: ON (${lastD[2].toFixed(0)} °/s)` : "Lift: ON") : "Lift: Off");
  const lastP = P && P.h && P.h.length ? P.h[P.h.length - 1] : null;
  parts.push(P && P.on ? (lastP ? `Tilt: ON (${lastP[5].toFixed(0)}°)` : "Tilt: ON") : "Tilt: Off");
  $("tpillsum").textContent = parts.join(" · ");
  const hasLift = !!(D && D.on), hasTilt = !!(P && P.on), authed = typeof isLoggedIn === "function" ? isLoggedIn() : true;
  if ($("spvis") && P) {
    const en = hasLift || hasTilt;
    $("spvis").checked = !!P.vis;
    $("spvis").disabled = !en || SPU.busy || !authed;
    $("spviswrap").classList.toggle("dis", !en);
  }
  if ($("dlas") && D) {
    $("dlas").checked = D.as !== 0;
    $("dlas").disabled = !hasLift || DLS.busy || TL.busy || !authed;
    $("dlaswrap").classList.toggle("dis", !hasLift);
  }
  if ($("spsnap") && P) {
    $("spsnap").checked = !!P.snap;
    $("spsnap").disabled = !hasTilt || SPU.busy || !authed;
    $("spsnapwrap").classList.toggle("dis", !hasTilt);
  }
}

$("tnm").addEventListener("click", () => setSharedN(sharedN() - 5));
$("tnp").addEventListener("click", () => setSharedN(sharedN() + 5));
$("tN").addEventListener("change", () => setSharedN(parseDec($("tN").value)));
$("tnapply").addEventListener("click", async () => {
  const n = sharedN(), P = L && L.peel;
  if (P && P.ok) {
    const d = SPU.d || {min: P.min, win: P.win, grad: P.grad, vis: P.vis ? 1 : 0};
    if (await spSend(spLine(P.on, {...d, bl: n}), `Layer switch N = ${n} saved (Tilt Speed & Dynamic Tilt)`)) {
      TL.nDirty = false; TL.nVal = null; $("tnapply").hidden = true;
    }
  } else if (TL.d) {
    TL.d[0] = n;
    TL.d = tNorm(TL.d);
    await tSend("tilt " + TL.d.join(" "), `Layer switch N = ${n} saved`);
  }
});

const SPU = {open: true, dirty: false, busy: false, d: null};
const SPB = {min: [40, 130, 5], win: [0, 40, 1], grad: [10, 80, 5]};
const spClamp = (k, v) => {
  const [lo, hi] = SPB[k];
  const n = k === "win" || k === "grad" ? Math.round(v * 10) / 10 : Math.round(v);
  return Math.max(lo, Math.min(hi, n));
};
const spLine = (on, d) => `peel set ${on ? 1 : 0} ${d.min} ${d.bl !== undefined ? d.bl : sharedN()} ${d.win} ${d.grad} ${d.vis ? 1 : 0} ${d.snap ? 1 : 0}`;
function spOpen(open) {
  SPU.open = true;
  if (open) tiltTab("sp", true);
}
$("spclose").addEventListener("click", () => spOpen(false));
function spStep(k, dir) {
  if (!SPU.d) return;
  SPU.d[k] = spClamp(k, SPU.d[k] + dir * SPB[k][2]);
  SPU.dirty = true;
  spRender();
}
function spRender() {
  const P = L && L.peel, box = $("spcard");
  if (!P || !P.ok) return;
  const vis = P.vis ? 1 : 0, snap = P.snap ? 1 : 0;
  const visTxt = vis ? "on" : "off", snapTxt = snap ? " · snap on" : "";
  const last = P.h && P.h.length ? P.h[P.h.length - 1] : null;
  $("spstate").textContent = P.on
    ? (last ? `On · last ${last[5].toFixed(0)}° (saved ${(140 - last[5]).toFixed(0)}°)` : "On · waiting for print")
    : (last ? `Off (observe) · would stop ~${last[5].toFixed(0)}°` : "Off (observe only)");
  const pmin = P.pmin || (L && L.cal && L.cal.pmin) || 0;
  const pminTxt = pmin > 0 ? ` · floor ${Math.round(pmin)}g` : "";
  const blTxt = P.bl > 0 ? ` · base 140° (L1–${P.bl})` : "";
  $("spsub").textContent = P.on
    ? `min ${P.min}°${blTxt} · gate ${visTxt}${snapTxt} · follow +${P.win}° · reb ${P.grad}%${pminTxt}` + (P.sn > 0 ? ` · avg saved ${P.sav.toFixed(1)}° (${P.sn} layers)` : "")
    : `Stock 140° · gate ${visTxt}${snapTxt} · follow +${P.win}° · reb ${P.grad}%${pminTxt}`;
  if (!SPU.dirty || !SPU.d) {
    SPU.d = {min: P.min, win: P.win, grad: P.grad, vis, snap};
  }
  const d = SPU.d;
  $("spon").checked = !!P.on;
  $("spon").disabled = SPU.busy;
  for (const k of ["min", "win", "grad"]) {
    const el = $("sp" + k);
    if (document.activeElement !== el) el.value = d[k];
  }
  box.querySelectorAll("button[data-sp]").forEach(b => b.disabled = SPU.busy);
  const canSave = SPU.dirty || TL.nDirty;
  $("spsave").disabled = SPU.busy || !canSave;
  if (canSave && !SPU.busy) $("spres").textContent = "Changed, not applied";
  else if (!SPU.busy && $("spres").textContent === "Changed, not applied") $("spres").textContent = "";
  if (P.h && P.h.length) {
    const lines = ["Layer    Area  HingeY Z   Peak  Sep°  Geom  Gate  Stop"];
    for (let i = P.h.length - 1; i >= 0; i--) {
      const r = P.h[i]; // [layer, active, shortened, geom, gate, stop, cm2, ymax, zones, peak_g, sep_deg]
      const tag = r[2] ? "*" : (r[1] ? " " : "~");
      const pk = (r.length > 9 && r[9] > 0) ? `${r[9].toFixed(0)}g` : "0g";
      const sp = (r.length > 10 && r[10] > 0) ? `${r[10].toFixed(0)}°` : "—";
      lines.push(`L${String(r[0]).padEnd(5)} ${r[6].toFixed(1).padStart(5)}c ${(r[7]*100).toFixed(0).padStart(5)}% ${r[8]} ${pk.padStart(6)} ${sp.padStart(5)} ${r[3].toFixed(0).padStart(4)}° ${r[4].toFixed(0).padStart(4)}° ${r[5].toFixed(0).padStart(4)}°${tag}`);
    }
    $("sphist").textContent = lines.join("\n") + "\n(* shortened, ~ observe-only, Sep° = unified Lift & Tilt peel angle)";
  } else {
    $("sphist").textContent = "Recent layers will appear here during printing.";
  }
}
$("spcard").addEventListener("click", e => {
  const b = e.target.closest("button[data-sp]");
  if (!b || b.disabled) return;
  spStep(b.dataset.sp, +b.dataset.d);
});
$("spvis").addEventListener("change", async () => {
  const P = L && L.peel; if (!P) return;
  const want = $("spvis").checked ? 1 : 0;
  const cur = {min: P.min, bl: P.bl, win: P.win, grad: P.grad, vis: want, snap: P.snap ? 1 : 0};
  if (await spSend(spLine(P.on, cur), want ? "Geometry gate enabled" : "Geometry gate disabled")) {
    if (SPU.d) SPU.d.vis = want;
  } else $("spvis").checked = !want;
});
$("spsnap").addEventListener("change", async () => {
  const P = L && L.peel; if (!P) return;
  const want = $("spsnap").checked ? 1 : 0;
  const cur = {min: P.min, bl: P.bl, win: P.win, grad: P.grad, vis: P.vis ? 1 : 0, snap: want};
  if (await spSend(spLine(P.on, cur), want ? "Snap-off finish enabled" : "Snap-off finish disabled")) {
    if (SPU.d) SPU.d.snap = want;
  } else $("spsnap").checked = !want;
});
for (const k of ["min", "win", "grad"]) {
  $("sp" + k).addEventListener("change", () => {
    if (!SPU.d) return;
    const raw = parseDec($("sp" + k).value);
    SPU.d[k] = spClamp(k, Number.isFinite(raw) ? raw : SPU.d[k]);
    $("sp" + k).value = SPU.d[k];
    SPU.dirty = true;
    spRender();
  });
}
async function spSend(line, done) {
  SPU.busy = true; spRender();
  try {
    await cmd(line);
    toast(done);
    return true;
  } catch (e) {
    $("spres").textContent = "Error: " + e.message;
    toast("Dynamic Tilt: " + e.message, true);
    return false;
  } finally {
    SPU.busy = false; spRender();
  }
}
$("spon").addEventListener("change", async () => {
  const P = L && L.peel; if (!P) return;
  const want = $("spon").checked;
  const cur = {min: P.min, bl: P.bl, win: P.win, grad: P.grad, vis: P.vis ? 1 : 0, snap: P.snap ? 1 : 0};
  if (!await spSend(spLine(want, cur), want ? "Dynamic Tilt enabled" : "Dynamic Tilt off (observe-only)")) $("spon").checked = !want;
});
$("spsave").addEventListener("click", async () => {
  const P = L && L.peel, d = SPU.d; if (!P || !d) return;
  const n = sharedN();
  $("spres").textContent = "Saving…";
  if (await spSend(spLine(P.on, {...d, bl: n}), "Dynamic Tilt settings saved on the printer")) {
    SPU.dirty = false;
    TL.nDirty = false;
    TL.nVal = null;
    $("tnapply").hidden = true;
    $("spres").textContent = P.on
      ? `Active: min ${d.min}°, base 140° (L1–${n}), gate ${d.vis ? "on" : "off"}, follow +${d.win}°, reb ${d.grad}%`
      : `Saved (observe-only, N ${n}, gate ${d.vis ? "on" : "off"}, follow +${d.win}°, reb ${d.grad}%)`;
  }
});

function fxRender() {
  const F = L && L.flex;
  $("ffx").hidden = !F;
  $("fxpill").hidden = !F;
  if (F) { $("fxpill").textContent = "FLEX PLATE " + ["OFF", "ON", "CUSTOM"][F.st]; $("fxpill").className = "dlpill" + FXPILL[F.st][1]; }
  if (!FX.open) return;
  if (!F) { $("fxpill2").textContent = "N/A"; $("fxpill2").className = "dlpill"; $("fxsw").disabled = true; return; }
  $("fxpill2").textContent = FXPILL[F.st][0]; $("fxpill2").className = "dlpill" + FXPILL[F.st][1]; $("fxpill2").hidden = F.st !== 2;   // only CUSTOM is shown next to ON / OFF
  const ok = fxIdle() && !FX.busy;
  $("fxsw").checked = F.st === 1; $("fxsw").disabled = !ok;
  $("fxsw").title = ok ? "" : "Only while the printer is idle";
  $("fxbusy").hidden = fxIdle();
  $("fxcustom").hidden = F.st !== 2; $("fxoff").disabled = !ok; $("fxon").disabled = !ok;
  const stale = F.axz >= 0 && Math.abs(F.axz - F.v[0]) > 0.01;
  $("fxaxis").hidden = !stale;
  if (stale) $("fxaxis").textContent = `The Z axis still holds its lower limit ${F.axz.toFixed(2)} mm (the setting is ${F.v[0].toFixed(2)} mm): it is refreshed at the next start of the printer, or when the switch is used.`;
  const preNow = F.st === 0 ? 3 : 6;
  const vis = FXROWS.filter((r, i) => {
    if (r.length > 1) return fxHasRow(F, r);
    // hide a group header if all rows under it are absent (e.g. Vat heating on 12K)
    for (let j = i + 1; j < FXROWS.length && FXROWS[j].length > 1; j++) if (fxHasRow(F, FXROWS[j])) return true;
    return false;
  });
  const html = `<thead><tr><th>Parameter</th><th>OFF · factory</th><th>ON · +3.0 mm</th><th>Printer now</th></tr></thead><tbody>` + vis.map(r => {
    if (r.length === 1) return `<tr class="grp"><td colspan="4">${esc(r[0])}</td></tr>`;
    const now = r[2] >= 0 ? F.v[r[2]] : preNow, [sv, fv] = r[2] >= 0 ? fxRowSet(F, r) : [r[3], r[4]];
    return `<tr><td>${esc(r[0])}<small>${esc(r[1])}</small></td><td class="${F.st === 0 ? "act" : ""}">${fxNum(sv, r[5])}</td><td class="${F.st === 1 ? "act" : ""}">${fxNum(fv, r[5])}</td><td class="dim">${fxNum(now, r[5])}</td></tr>`;
  }).join("") + `</tbody>`;
  if ($("fxtab").innerHTML !== html) $("fxtab").innerHTML = html;
}
async function fxApply(on) {
  const F = L && L.flex; if (!F || FX.busy) return;
  const ok = await ask(on ? {title: "Turn on Flex Plate compensation?", ok: "Turn on",
      body: `This writes the factory values plus 3.0 mm: the Z zero position goes to <b>3.0</b> and the volume compensation to <b>204.7 ml</b> (table below). No speed changes. The values of this printer (zero ${F.v[0].toFixed(1)} mm …) are replaced.`,
      checks: ["The flex plate is mounted", "The printer is idle"]}
    : {title: "Turn off Flex Plate compensation?", ok: "Turn off", danger: true,
      body: `This writes the factory values of the table: the Z zero position goes to <b>0.0</b> and the volume compensation to <b>100.0 ml</b>. No speed changes.` +
        `<p class="sub" style="color: var(--warn)">With the flex plate still mounted the printer would think the floor is 3 mm lower than it is: the plate can be pressed into the screen.</p>`,
      checks: ["The flex plate has been taken off (standard plate mounted)", "The printer is idle"]});
  if (!ok) { fxRender(); return; }
  // second, final confirmation: what exactly is written (the values now -> the new ones)
  const rows = FXROWS.filter(r => r.length > 1 && r[2] >= 0 && F.v[r[2]] != null).map(r => {
    const [sv, fv] = fxRowSet(F, r);
    return [r[0], F.v[r[2]], on ? fv : sv, r[5]];
  });
  const ok2 = await ask({title: "Final confirmation", ok: on ? "Yes, write the flex plate values" : "Yes, write the factory values", danger: !on,
    body: `The values are written <b>now</b> and take effect at once. Z positions can move the plate: be sure the plate in the printer is the ${on ? "flex plate" : "standard plate"}.` +
      `<div class="chg">` + rows.map(r => `<span>${esc(r[0])}</span><b>${fxNum(r[1], r[3])} <i>→</i> ${fxNum(r[2], r[3])}</b>`).join("") + `</div>` +
      `<p class="sub">A backup of the machine settings file is made first (Machine settings → Backups).</p>`});
  if (!ok2) { toast("Flex Plate: nothing written"); fxRender(); return; }
  FX.busy = true; fxRender();
  try { const r = await helper("/api/flex", on ? "on" : "off"); await waitCmd(r.id); toast(on ? "Flex Plate on: factory values + 3.0 mm written" : "Flex Plate off: factory values written"); }
  catch (e) { toast("Flex Plate: " + e.message, true); }
  FX.busy = false; fxRender();
}
$("fxsw").addEventListener("click", e => { e.preventDefault(); if (!$("fxsw").disabled) fxApply(!(L && L.flex && L.flex.st === 1)); });
$("fxoff").addEventListener("click", () => fxApply(false));
$("fxon").addEventListener("click", () => fxApply(true));
$("fxopen").addEventListener("click", () => fxOpen(!FX.open));
$("fxclose").addEventListener("click", () => fxOpen(false));

// ---- Elephant Foot Compensation (Files & Exposure card #efccard) ----
const EFC_GUIDES = [
  "<b>2-Stage (Core + Edge) — Recommended:</b> Works <b>inside-out</b>: Stage 1 cures only the inner core (outer <b>Inset</b> border blanked during Wait Before Print) for the bulk bottom/transition time (e.g. 22.5 s) so the part anchors solidly while any moving resin can escape freely outward; then Stage 2 restores the <b>full original image</b> for your normal layer time (e.g. 2.5 s, same UV power) — so the core reaches the full 25 s while the outer border gets only 2.5 s. <b>When &amp; why:</b> Best default for almost all resins. The contour never gets over-exposed, resin isn't trapped behind a thin outer wall, bed adhesion stays strong, thin supports on Layer 1 survive, and transition layers auto-scale naturally (~0.6 s swap per layer). Leave Edge time at <b>100%</b> and Layers on <b>Auto</b> — you only need to tune <b>Inset width</b> to block light bleed from the core.",
  "<b>Erosion (1-Stage Shrink):</b> Physically removes the outer <b>Inset</b> border from the layer image before UV turns on, tapering smoothly to 0 across transition layers. <b>When &amp; why:</b> Use when elephant foot is caused mainly by mechanical Z-compression / resin squish rather than UV over-exposure, or when you want zero mid-exposure swap delay and a crisp dimensional undercut. <i>Note:</i> very thin walls or supports (&lt; 2× Inset) touching the plate can be thinned or removed.",
  "<b>Edge Dimming (1-Stage Grayscale):</b> Keeps the outer <b>Inset</b> border lit at reduced LCD brightness in a single exposure (like Lychee Pixel Compensation). <b>When &amp; why:</b> Use when you want single-stage exposure (no 0.6 s swap) while preserving full bed contact area and thin details. <i>Note:</i> mono LCD UV transmission is non-linear (below ~25–30% UV drops sharply), so test values in the 30–60% range."
];
const EFC = { open: false, dirty: false, busy: false, mode: 0, taper: 0, laymode: 0 };

function efcSetVal(el, val) {
  if (el && document.activeElement !== el && el.value !== val) el.value = val;
}

function efcSyncModeUi() {
  $("efcguide").innerHTML = EFC_GUIDES[EFC.mode] || EFC_GUIDES[0];
  $("efcedgerow").hidden = EFC.mode !== 0;
  $("efcdimrow").hidden = EFC.mode !== 2;
  $("efctaperrow").hidden = EFC.mode === 0;
  $("efclayrow").hidden = EFC.laymode === 0;
  $("efcmode").querySelectorAll("button").forEach(b => b.classList.toggle("on", +b.dataset.m === EFC.mode));
  $("efctaper").querySelectorAll("button").forEach(b => b.classList.toggle("on", +b.dataset.t === EFC.taper));
  $("efclaymode").querySelectorAll("button").forEach(b => b.classList.toggle("on", +b.dataset.l === EFC.laymode));
}

function efcOpen(open) {
  const card = $("efccard");
  if (!card) return;
  EFC.open = !!open;
  card.hidden = !EFC.open;
  if (EFC.open) {
    EFC.dirty = false;
    EFC.calLayDirty = false;
    efcRender();
  }
  if (typeof tabApply === "function") tabApply();
}

function efcRender() {
  const EF = L && L.efc;
  const card = $("efccard");
  if (!EF || !card) { if (card) card.hidden = true; return; }
  const mnames = ["2-STAGE", "EROSION", "EDGE DIM"];
  const snames = ["2-Stage (Core + Edge)", "Erosion", "Edge Dimming"];
  const tnames = ["Auto", "Linear", "Flat"];
  const rpOvr = !!(EF.rp_ovr && !EF.cal);
  const effMode = rpOvr ? (EF.rp_mode || 0) : (EF.mode || 0);
  const effInset = rpOvr ? (EF.rp_inset != null ? EF.rp_inset : 0) : (EF.inset || 0);
  const stEl = $("efcstate");
  if (stEl) stEl.textContent = !EF.on ? "Off" : EF.cal ? "Calibration (6-zone)" : `${snames[effMode] || "2-Stage"} · ${(effInset / 1000).toFixed(2)} mm${rpOvr ? " (Resin Profile)" : ""}`;
  const pill = $("efcpill");
  if (pill) {
    pill.textContent = !EF.on ? "OFF" : EF.cal ? "CAL 6-ZONE" : `${mnames[effMode] || "2-STAGE"} ${(effInset / 1000).toFixed(2)}mm`;
    pill.className = "dlpill" + (EF.on ? (EF.cal ? " red" : " on") : "");
  }
  const rpBan = $("efcrpban");
  if (rpBan) {
    rpBan.hidden = !rpOvr;
    if (rpOvr) {
      const extra = effMode === 0 ? `Edge ${EF.rp_edge || 100}%` : effMode === 2 ? `Dim ${EF.rp_dim || 40}% · Taper ${tnames[EF.rp_taper || 0]}` : `Taper ${tnames[EF.rp_taper || 0]}`;
      rpBan.textContent = `Linked to Resin Profile "${rpAct()}": ${snames[effMode] || "2-Stage"} · ${(effInset / 1000).toFixed(2)} mm · ${extra} — Apply saves to this profile.`;
    }
  }
  const saveRpBtn = $("efcsaverp");
  if (saveRpBtn) {
    const act = rpAct(), hasProf = !!(act && RP.list.some(p => p.name === act));
    saveRpBtn.hidden = !hasProf || rpOvr;
    if (hasProf) saveRpBtn.textContent = `Save to "${act}"`;
  }
  if (!EFC.dirty) {
    $("efcsw").checked = !!EF.on;
    EFC.mode = effMode;
    EFC.taper = rpOvr ? (EF.rp_taper || 0) : (EF.taper || 0);
    EFC.laymode = EF.layers > 0 ? 1 : 0;
    efcSetVal($("efcinset"), (effInset / 1000).toFixed(2));
    efcSetVal($("efcedge"), String(rpOvr ? (EF.rp_edge || 100) : EF.edge_pct));
    efcSetVal($("efcdim"), String(rpOvr ? (EF.rp_dim || 40) : EF.dim_pct));
    efcSetVal($("efclay"), String(EF.layers > 0 ? EF.layers : 8));
    $("efccalsw").checked = !!EF.cal;
    const cz = EF.cal && Array.isArray(EF.cz) ? EF.cz : [0, 120, 240, 360, 480, 600];
    document.querySelectorAll(".efccz").forEach(inp => {
      const z = +inp.dataset.z;
      if (cz[z] != null) efcSetVal(inp, (cz[z] / 1000).toFixed(2));
    });
    efcSyncModeUi();
  }
  const st = $("efcstat");
  if (st) {
    if (EF.layer > 0) {
      const tstr = EF.mode === 0 && EF.t2 > 0 ? ` · ${EF.t1.toFixed(1)}s + ${EF.t2.toFixed(1)}s` : "";
      st.textContent = `Last compensated: L${EF.layer}/${EF.nlay || "?"}${tstr} · compute ${EF.ms} ms`;
    } else {
      st.textContent = EF.on ? "Armed: will compensate layers 1..N on the next print." : "Off: layer images pass through unmodified.";
    }
  }
  const err = $("efcerr");
  if (err) { err.hidden = !EF.err; err.textContent = EF.err || ""; }
  const rpEl = $("efccalrp");
  if (rpEl && typeof window.efcResolveCalParams === "function") {
    const baseP = window.efcResolveCalParams();
    if (EFC.calRpSig !== `${baseP.rpName}:${baseP.botN}:${baseP.transN}`) {
      EFC.calRpSig = `${baseP.rpName}:${baseP.botN}:${baseP.transN}`;
      EFC.calLayDirty = false;
    }
    if (!EFC.calLayDirty) {
      efcSetVal($("efccalbot"), String(baseP.botN));
      efcSetVal($("efccaltrans"), String(baseP.transN));
    }
    const p = window.efcResolveCalParams({
      botN: parseDec($("efccalbot") && $("efccalbot").value),
      transN: parseDec($("efccaltrans") && $("efccaltrans").value)
    });
    const wStr = p.botWaitS !== p.waitS ? `${p.botWaitS.toFixed(1)}/${p.waitS.toFixed(1)}s` : `${p.waitS.toFixed(1)}s`;
    if (p.fromProfile) {
      rpEl.className = "mxban";
      rpEl.textContent = `Resin Profile "${p.rpName}": ${p.lhUm} µm · Bottom ${p.botExpo.toFixed(1)}s (${p.botN}L) · Trans ${p.transN}L · Normal ${p.normExpo.toFixed(2)}s · Wait ${wStr} · UV ${p.uvPct}%`;
    } else {
      rpEl.className = "mxban warn";
      rpEl.textContent = `No active Resin Profile — fallback defaults will be used (${p.lhUm} µm · Bottom ${p.botExpo.toFixed(1)}s (${p.botN}L) · Trans ${p.transN}L · Normal ${p.normExpo.toFixed(2)}s · Wait ${wStr} · UV ${p.uvPct}%). Activate a Resin Profile first to avoid over-exposure.`;
    }
  }
}

async function efcSaveToProfile(act, mode, insetUm, edgePct, dimPct, taper) {
  const prof = act && RP.list.find(p => p.name === act);
  if (!prof) return false;
  const lines = prof.rows.map(r => {
    const um = Math.round(parseDec(r.t) * 1000), b = Math.round(parseDec(r.b) * 1000), n = Math.round(parseDec(r.n) * 1000);
    const wb = (r.wb || "").trim() === "" ? 0 : Math.round(parseDec(r.wb) * 1000);
    const wn = (r.wn || "").trim() === "" ? 0 : Math.round(parseDec(r.wn) * 1000);
    const uv = (r.uv || "").trim() === "" ? 0 : Math.round(parseDec(r.uv));
    const bl = (r.bl || "").trim() === "" ? null : Math.round(parseDec(r.bl));
    const tl = (r.tl || "").trim() === "" ? null : Math.round(parseDec(r.tl));
    return bl === null && tl === null ? `${um} ${b} ${n} ${wb} ${wn} ${uv}` : `${um} ${b} ${n} ${wb} ${wn} ${uv} ${bl === null ? "-" : bl} ${tl === null ? "-" : tl}`;
  });
  lines.push(`#efc ${mode} ${insetUm} ${edgePct} ${dimPct} ${taper}`);
  await helper("/api/resin", act + "\n" + lines.join("\n"));
  await cmd("resin " + act);
  await loadResins();
  return true;
}

async function efcApply() {
  if (EFC.busy) return;
  const on = $("efcsw").checked;
  const insetUm = Math.max(0, Math.min(1000, Math.round((parseDec($("efcinset").value) || 0) * 1000)));
  const edgePct = Math.max(50, Math.min(150, Math.round(parseDec($("efcedge").value) || 100)));
  const dimPct = Math.max(10, Math.min(90, Math.round(parseDec($("efcdim").value) || 40)));
  const layers = EFC.laymode === 1 ? Math.max(1, Math.min(30, Math.round(parseDec($("efclay").value) || 8))) : 0;
  const calOn = $("efccalsw").checked;
  const cz = [];
  document.querySelectorAll(".efccz").forEach(inp => {
    cz[+inp.dataset.z] = Math.max(0, Math.min(1000, Math.round((parseDec(inp.value) || 0) * 1000)));
  });
  EFC.busy = true;
  try {
    await cmd(`efc set ${EFC.mode} ${insetUm} ${edgePct} ${dimPct} ${EFC.taper} ${layers}`);
    let savedRp = "";
    const act = rpAct();
    if (!calOn && act && L && L.efc && L.efc.rp_ovr) {
      if (await efcSaveToProfile(act, EFC.mode, insetUm, edgePct, dimPct, EFC.taper)) savedRp = act;
    }
    if (calOn) {
      await cmd(`efc cal 1 ${cz[0] || 0} ${cz[1] || 0} ${cz[2] || 0} ${cz[3] || 0} ${cz[4] || 0} ${cz[5] || 0}`);
    } else {
      await cmd("efc cal 0");
      await cmd(on ? "efc on" : "efc off");
    }
    EFC.dirty = false;
    toast(calOn ? "Elephant Foot 6-Zone Calibration armed" : savedRp ? `Elephant Foot saved to "${savedRp}" (${(insetUm / 1000).toFixed(2)} mm)` : (on ? `Elephant Foot on (${(insetUm / 1000).toFixed(2)} mm)` : "Elephant Foot off"));
  } catch (e) {
    toast("Elephant Foot: " + e.message, true);
  }
  EFC.busy = false;
  efcRender();
}

function efcStep(id, delta, min, max, dec) {
  const inp = $(id); if (!inp) return;
  const v = Math.max(min, Math.min(max, Math.round(((parseDec(inp.value) || 0) + delta) * 1000) / 1000));
  inp.value = dec ? v.toFixed(dec) : String(Math.round(v));
  EFC.dirty = true;
}

if ($("efccard")) {
  $("efcclose").addEventListener("click", () => efcOpen(false));
  $("efcmode").addEventListener("click", e => {
    const b = e.target.closest("button[data-m]"); if (!b) return;
    EFC.mode = +b.dataset.m; EFC.dirty = true; efcSyncModeUi();
  });
  $("efctaper").addEventListener("click", e => {
    const b = e.target.closest("button[data-t]"); if (!b) return;
    EFC.taper = +b.dataset.t; EFC.dirty = true; efcSyncModeUi();
  });
  $("efclaymode").addEventListener("click", e => {
    const b = e.target.closest("button[data-l]"); if (!b) return;
    EFC.laymode = +b.dataset.l; EFC.dirty = true; efcSyncModeUi();
  });
  $("efcinsetm").addEventListener("click", () => efcStep("efcinset", -0.02, 0, 1.0, 2));
  $("efcinsetp").addEventListener("click", () => efcStep("efcinset", 0.02, 0, 1.0, 2));
  $("efcedgem").addEventListener("click", () => efcStep("efcedge", -5, 50, 150, 0));
  $("efcedgep").addEventListener("click", () => efcStep("efcedge", 5, 50, 150, 0));
  $("efcdimm").addEventListener("click", () => efcStep("efcdim", -5, 10, 90, 0));
  $("efcdimp").addEventListener("click", () => efcStep("efcdim", 5, 10, 90, 0));
  $("efclaym").addEventListener("click", () => efcStep("efclay", -1, 1, 30, 0));
  $("efclayp").addEventListener("click", () => efcStep("efclay", 1, 1, 30, 0));
  $("efccalbotm").addEventListener("click", () => { EFC.calLayDirty = true; efcStep("efccalbot", -1, 1, 20, 0); efcRender(); });
  $("efccalbotp").addEventListener("click", () => { EFC.calLayDirty = true; efcStep("efccalbot", 1, 1, 20, 0); efcRender(); });
  $("efccaltransm").addEventListener("click", () => { EFC.calLayDirty = true; efcStep("efccaltrans", -1, 0, 30, 0); efcRender(); });
  $("efccaltransp").addEventListener("click", () => { EFC.calLayDirty = true; efcStep("efccaltrans", 1, 0, 30, 0); efcRender(); });
  $("efccalbot").addEventListener("input", () => { EFC.calLayDirty = true; efcRender(); });
  $("efccaltrans").addEventListener("input", () => { EFC.calLayDirty = true; efcRender(); });
  $("efccard").addEventListener("input", () => { EFC.dirty = true; });
  $("efccard").addEventListener("change", () => { EFC.dirty = true; });
  $("efcsw").addEventListener("change", () => { efcApply(); });
  $("efccalbar").addEventListener("click", () => {
    const box = $("efccalbox"), open = box.hidden;
    box.hidden = !open;
    $("efccalbar").setAttribute("aria-expanded", String(open));
    $("efccalbar").querySelector("i").textContent = open ? "▴" : "▾";
  });
  $("efcapply").addEventListener("click", efcApply);
  if ($("efcsaverp")) $("efcsaverp").addEventListener("click", async () => {
    const act = rpAct();
    if (!act || EFC.busy) return;
    const insetUm = Math.max(0, Math.min(1000, Math.round((parseDec($("efcinset").value) || 0) * 1000)));
    const edgePct = Math.max(50, Math.min(150, Math.round(parseDec($("efcedge").value) || 100)));
    const dimPct = Math.max(10, Math.min(90, Math.round(parseDec($("efcdim").value) || 40)));
    EFC.busy = true;
    try {
      await efcSaveToProfile(act, EFC.mode, insetUm, edgePct, dimPct, EFC.taper);
      EFC.dirty = false;
      toast(`EFC saved to Resin Profile: ${act}`);
    } catch (e) {
      toast("Save EFC to profile: " + e.message, true);
    }
    EFC.busy = false;
    efcRender();
  });
  const efcRunGen = async (doUpload) => {
    if (EFC.busy || typeof window.efcGenCalibrationGOO !== "function") return;
    const botRaw = parseDec($("efccalbot") && $("efccalbot").value);
    const transRaw = parseDec($("efccaltrans") && $("efccaltrans").value);
    const opts = {
      botN: isFinite(botRaw) ? Math.max(1, Math.min(20, Math.round(botRaw))) : null,
      transN: isFinite(transRaw) ? Math.max(0, Math.min(30, Math.round(transRaw))) : null
    };
    if (typeof window.efcResolveCalParams === "function") {
      const p = window.efcResolveCalParams(opts);
      if (!p.fromProfile) {
        const ok = await ask({
          title: "No active Resin Profile",
          body: `No Resin Profile is currently active. The calibration file will use fallback defaults (<b>${p.lhUm} µm · Bottom ${p.botExpo.toFixed(1)} s (${p.botN}L) · Trans ${p.transN}L · Normal ${p.normExpo.toFixed(2)} s · UV ${p.uvPct}%</b>), which may over-expose many resins.<br><br>Activate a Resin Profile first, or continue with fallback defaults?`,
          ok: "Continue anyway"
        });
        if (!ok) return;
      }
    }
    const cz = [];
    document.querySelectorAll(".efccz").forEach(inp => {
      cz[+inp.dataset.z] = Math.max(0, Math.min(1000, Math.round((parseDec(inp.value) || 0) * 1000)));
    });
    const prog = $("efccalprog");
    EFC.busy = true;
    $("efcgencal").disabled = true;
    $("efcdlcal").disabled = true;
    try {
      if (doUpload) {
        const insetUm = Math.max(0, Math.min(1000, Math.round((parseDec($("efcinset").value) || 0) * 1000)));
        const edgePct = Math.max(50, Math.min(150, Math.round(parseDec($("efcedge").value) || 100)));
        const dimPct = Math.max(10, Math.min(90, Math.round(parseDec($("efcdim").value) || 40)));
        const layers = EFC.laymode === 1 ? Math.max(1, Math.min(30, Math.round(parseDec($("efclay").value) || 8))) : 0;
        if (prog) prog.textContent = "Arming 6-zone EFC calibration…";
        await cmd(`efc set ${EFC.mode} ${insetUm} ${edgePct} ${dimPct} ${EFC.taper} ${layers}`);
        await cmd(`efc cal 1 ${cz[0] || 0} ${cz[1] || 0} ${cz[2] || 0} ${cz[3] || 0} ${cz[4] || 0} ${cz[5] || 0}`);
        $("efccalsw").checked = true;
        $("efcsw").checked = true;
        EFC.dirty = false;
      }
      const fname = await window.efcGenCalibrationGOO(cz, doUpload, (_p, msg) => { if (prog) prog.textContent = msg; }, opts);
      toast(doUpload ? `Uploaded ${fname} & armed 6-zone EFC` : `Downloaded ${fname}`);
    } catch (e) {
      if (prog) prog.textContent = e.message;
      toast("EFC Calibration: " + e.message, true);
    }
    EFC.busy = false;
    $("efcgencal").disabled = false;
    $("efcdlcal").disabled = false;
    efcRender();
  };
  $("efcgencal").addEventListener("click", () => efcRunGen(true));
  $("efcdlcal").addEventListener("click", () => efcRunGen(false));
}


