// ---------- Exposure times (sgexpo.c): "expo B N" (ms, "-" = the file's value) / "expo off" ----------
let exMem = null; try { exMem = localStorage.getItem("sgexmem"); } catch (e) {}              // the last "expo B N" line the user applied (survives a reload and the end of a job: the override itself ends with the job, the times are remembered)
const exMemMs = () => { const m = exMem && exMem.match(/^expo (\S+) (\S+)$/); return m ? [m[1], m[2]].map(x => /^\d+$/.test(x) ? +x / 1000 : null) : [null, null]; };
const EX = {open: false, b: null, n: null, bd: false, nd: false, busy: false, last: null};   // last = the "expo B N" line applied in this job (for the Features toggle)
const exSec = ms => ms >= 10000 ? (ms / 1000).toFixed(1) : (ms / 1000).toFixed(2);
const exFmt = ms => ms == null || ms < 0 ? "–" : exSec(ms) + " s";
function exOpen(open) {
  if (open && !(L && L.expo)) return toast("Manual Exposure is not available (an older library)", true);
  EX.open = open; $("excard").hidden = !open;
  if (open) { EX.bd = EX.nd = false; EX.b = EX.n = null; exRender(); }
}
function exCls(E, layer) { return layer < E.bot ? 0 : layer < E.bot + E.trans ? 1 : 2; }
function exRender() {
  const E = L && L.expo;
  $("expill").hidden = !(E && (E.bon || E.non));
  $("exmxban").hidden = !(L && L.mx && L.mx.on);
  if (!EX.open) return;
  if (!E) { $("expill2").textContent = "N/A"; $("expill2").className = "dlpill"; $("exsub").textContent = "not available (an older library)"; return; }
  const job = !!E.job, edited = E.bon || E.non, cur = E.cs >= 0 ? E.cs : E.cf;
  const botDone = job && E.layer >= 0 && E.layer >= E.bot + E.trans;
  $("expill2").textContent = job ? "PRINTING" : "READY"; $("expill2").className = "dlpill" + (job ? " on" : "");
  const hasExNow = !!(job && cur >= 0);
  $("exnow").hidden = !hasExNow;
  $("exnow").textContent = hasExNow ? exFmt(cur) : "";
  const cl = job && E.layer >= 0 ? ["bottom", "transition", "normal"][exCls(E, E.layer)] : "";
  const curDiff = E.cs >= 0 && (E.cf < 0 || Math.abs(E.cs - E.cf) > 5);
  const srcTxt = curDiff ? (edited ? `edited (file ${exFmt(E.cf)})` : E.rp && E.rp.name ? `profile (file ${exFmt(E.cf)})` : `edited (file ${exFmt(E.cf)})`) : "file";
  $("exsub").textContent = !job ? (edited ? "Idle · queued for the next job" : "Idle · set times below for the next job")
    : `Layer ${E.layer + 1} / ${E.total || "?"} · ${cl} · ${srcTxt}`;
  const ban = [];
  if (E.bon && !botDone) ban.push(`Bottom ${exFmt(E.b)}` + (E.fb >= 0 ? ` (file ${exFmt(E.fb)})` : ""));
  if (E.non) ban.push(`Normal ${exFmt(E.n)}` + (E.fn >= 0 ? ` (file ${exFmt(E.fn)})` : ""));
  $("exban").hidden = !ban.length;
  if (ban.length) $("exban").innerHTML = `<b>EDITED</b>${ban.join(" · ")} · ${job ? "from next layer" : "for next job"}`;
  const nn = E.total ? Math.max(0, E.total - E.bot - E.trans) : null;
  $("extrans").textContent = job && E.trans ? `${E.trans} transition layers graded automatically` : "";
  // fields: show the value in force (or the file's), keep what the user is typing
  const [mb, mn] = exMemMs();                               // no job: the file values are unknown, show the remembered times (not applied until Apply / the switch)
  if (!EX.bd || botDone) { EX.b = E.bon ? E.b / 1000 : E.fb >= 0 ? E.fb / 1000 : mb; if (botDone) EX.bd = false; }
  if (!EX.nd) EX.n = E.non ? E.n / 1000 : E.fn >= 0 ? E.fn / 1000 : mn;
  for (const [id, v, d, on, dis] of [["exbv", EX.b, EX.bd, E.bon && !botDone, !E.mode || botDone], ["exnv", EX.n, EX.nd, E.non, !E.mode]]) {
    const el = $(id); if (document.activeElement !== el) el.value = v == null ? "" : +v.toFixed(2);
    el.classList.toggle("ed", d || !!on); el.disabled = dis;
  }
  const bCnt = job && E.bot ? `${E.bot} layers · ` : "";
  const nCnt = job && nn != null ? `${nn} layers · ` : "";
  $("exfb").textContent = bCnt + (botDone ? ("done" + (E.fb >= 0 ? " · file " + exFmt(E.fb) : "")) : (E.fb >= 0 ? "file " + exFmt(E.fb) : "file value after layer 1"));
  $("exfn").textContent = nCnt + (E.fn >= 0 ? "file " + exFmt(E.fn) : E.hok ? "file " + exFmt(E.hn) : "file value on normal layer");
  $("exfb").classList.toggle("ed", !!E.bon && !botDone); $("exfn").classList.toggle("ed", !!E.non);
  const can = E.mode && !EX.busy;
  for (const id of ["exbm", "exbp"]) $(id).disabled = !can || botDone;
  for (const id of ["exnm", "exnp"]) $(id).disabled = !can;
  $("exbstep").classList.toggle("dis", !can || botDone);
  $("exnstep").classList.toggle("dis", !can);
  $("exapply").disabled = !can || !((EX.bd && !botDone) || EX.nd);
  $("exrevert").disabled = !can || !edited;
  $("exwarn").hidden = E.mode;
  $("exwarn").textContent = "The app is in a different exposure mode here: the times cannot be changed.";
  if (typeof exStudioSyncDots === "function") exStudioSyncDots();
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

// ---------- resin profiles: sglog/resins/<name>.txt, lines "um bottom_ms normal_ms [wait_bot_ms wait_norm_ms [normal_uv [bot_layers trans_layers [bottom_uv]]]]" + optional "#efc ..." + optional "#xy sx_x100 sy_x100 aa" + optional "#heat on temp"; saved by sgwebd /api/resin, selected with "resin NAME|off" ----------
const RDIR = SGLOG + "resins/";
const RP = {open: false, list: [], name: "", rows: [], col: new Set(), autoJobKey: "", efc: null, xy: null, heat: null, tauto: null, man: null, dirty: false, isnew: false, busy: false};
const rpFmtW = ms => ms > 0 ? +(ms / 1000).toFixed(1) + "" : "";
const rpFmtUv = uv => uv >= 30 && uv <= 100 ? uv + "" : "";
function rpParse(t) {
  const rows = [];
  let efc = null, xy = null, heat = null, tauto = null, man = null;
  for (const raw of t.split("\n")) {
    const ln = raw.trim();
    if (!ln) continue;
    if (ln.startsWith("#tauto ")) {
      const tp = ln.slice(7).trim().split(/\s+/).map(Number);
      if (tp.length >= 2 && tp.every(isFinite))
        tauto = {on: tp[0] ? 1 : 0, pre: Math.max(0, Math.min(2, Math.round(tp[1]))), st: tp[2] ? Math.round(tp[2]) : 0};
      continue;
    }
    if (ln.startsWith("#wait ") || ln.startsWith("#wearly ") || ln.startsWith("#tilt ") || ln.startsWith("#dl ") || ln.startsWith("#peel ") || ln.startsWith("#man ")) {
      if (!man) man = {};
      const sp = ln.indexOf(" ");
      man[ln.slice(1, sp)] = ln.slice(sp + 1).trim();
      continue;
    }
    if (ln.startsWith("#efc ")) {
      const ep = ln.slice(5).trim().split(/\s+/).map(Number);
      if (ep.length === 5 && ep.every(isFinite) && ep[0] >= 0 && ep[0] <= 2 && ep[1] >= 0 && ep[1] <= 1000 &&
          ep[2] >= 50 && ep[2] <= 150 && ep[3] >= 10 && ep[3] <= 90 && ep[4] >= 0 && ep[4] <= 2) {
        efc = {mode: Math.round(ep[0]), inset: Math.round(ep[1]), edge: Math.round(ep[2]), dim: Math.round(ep[3]), taper: Math.round(ep[4])};
      }
      continue;
    }
    if (ln.startsWith("#xy ")) {
      const xp = ln.slice(4).trim().split(/\s+/).map(Number);
      if (xp.length === 3 && xp.every(isFinite) && xp[0] >= 9500 && xp[0] <= 10500 &&
          xp[1] >= 9500 && xp[1] <= 10500 && (xp[2] === 0 || xp[2] === 1)) {
        xy = {sx: Math.round(xp[0]), sy: Math.round(xp[1]), aa: Math.round(xp[2])};
      }
      continue;
    }
    if (ln.startsWith("#heat ")) {
      const hp = ln.slice(6).trim().split(/\s+/).map(Number);
      if (hp.length === 2 && hp.every(isFinite) && (hp[0] === 0 || hp[0] === 1) && hp[1] >= 20 && hp[1] <= 45) {
        heat = {on: Math.round(hp[0]), temp: Math.round(hp[1])};
      }
      continue;
    }
    const p = ln.split(/\s+/);
    if (!((p.length === 3 || p.length === 5 || p.length === 6 || p.length === 8 || p.length === 9) && p.slice(0, Math.min(p.length, 6)).every(x => x !== "" && isFinite(+x)))) continue;
    if (p.length === 9 && !/^(0|[3-9][0-9]|100)$/.test(p[8])) continue;
    const a = p.slice(0, 6).map(Number);
    const bl = p.length >= 8 && p[6] !== "-" && isFinite(+p[6]) && +p[6] >= 1 && +p[6] <= 20 ? Math.round(+p[6]) + "" : "";
    const tl = p.length >= 8 && p[7] !== "-" && isFinite(+p[7]) && +p[7] >= 0 && +p[7] <= 30 ? Math.round(+p[7]) + "" : "";
    rows.push({um: String(Math.round(a[0])), b: +(a[1] / 1000).toFixed(2) + "", n: +(a[2] / 1000).toFixed(2) + "", wb: p.length >= 5 ? rpFmtW(a[3]) : "", wn: p.length >= 5 ? rpFmtW(a[4]) : "", uv: rpFmtUv(a[5]), buv: rpFmtUv(p.length === 9 ? +p[8] : a[5]), bl, tl});
  }
  return {rows, efc, xy, heat, tauto, man};
}
const rpAct = () => { const R = L && L.expo && L.expo.rp; return R ? R.name : ""; };
async function loadResins() {
  const list = []; let items = [];
  try { items = await listDir(RDIR); } catch (e) { items = []; }              // the folder does not exist before the first save
  for (const f of items) {
    if (f.size < 0 || !/\.txt$/i.test(f.name)) continue;
    try { const r = await fetch(RDIR + encodeURIComponent(f.name) + "?m=" + f.mtime, {cache: "no-store"}); if (r.ok) { const parsed = rpParse(await r.text()); list.push({name: f.name.slice(0, -4), rows: parsed.rows, efc: parsed.efc, xy: parsed.xy, heat: parsed.heat, tauto: parsed.tauto, man: parsed.man}); } } catch (e) {}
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
  sum.textContent = `Saved EFC: ${snames[e.mode] || "2-Stage"} · ${(e.inset / 1000).toFixed(2)} mm · ${extra} — edit values in Calibration → Elephant Foot.`;
}
function rpSyncXyUi() {
  const sw = $("rpxysw"), box = $("rpxybox");
  if (!sw || !box) return;
  const on = !!RP.xy;
  sw.checked = on;
  box.hidden = !on;
  if (!on) return;
  const sx = ((RP.xy.sx || 10000) / 100).toFixed(2);
  const sy = ((RP.xy.sy || 10000) / 100).toFixed(2);
  if (document.activeElement !== $("rpxyx")) $("rpxyx").value = sx;
  if (document.activeElement !== $("rpxyy")) $("rpxyy").value = sy;
  const aa = RP.xy.aa ? 1 : 0;
  document.querySelectorAll("#rpxyaa button[data-aa]").forEach(b => b.classList.toggle("on", +b.dataset.aa === aa));
}
function rpSyncHeatUi() {
  const grp = $("rpheatgrp"), sw = $("rpheatsw"), box = $("rpheatbox");
  if (!grp || !sw || !box) return;
  const hasH = typeof hasHeater === "function" && hasHeater(typeof heat === "function" ? heat() : null);
  grp.hidden = !hasH;
  const on = !!RP.heat;
  sw.checked = on;
  box.hidden = !on;
  if (!on) return;
  const t = Math.max(20, Math.min(45, Math.round(RP.heat.temp || 30)));
  if (document.activeElement !== $("rpheattemp")) $("rpheattemp").value = String(t);
  const hon = RP.heat.on ? 1 : 0;
  document.querySelectorAll("#rpheaton button[data-hon]").forEach(b => b.classList.toggle("on", +b.dataset.hon === hon));
}
function rpSyncTiltUi() {
  const sw = $("rptiltsw"), box = $("rptiltbox");
  if (!sw || !box) return;
  const on = !!RP.tauto;
  sw.checked = on;
  box.hidden = !on;
  if (!on) return;
  const isAuto = !!RP.tauto.on;
  $("rptiltmode").querySelectorAll("button[data-rpm]").forEach(b => b.classList.toggle("on", +b.dataset.rpm === (isAuto ? 1 : 0)));
  $("rptiltauto").hidden = !isAuto;
  $("rptiltman").hidden = isAuto;
  $("rptiltpre").querySelectorAll("button[data-rpp]").forEach(b => b.classList.toggle("on", +b.dataset.rpp === (RP.tauto.pre || 0)));
  if (document.activeElement !== $("rptiltst")) $("rptiltst").value = String(RP.tauto.st || 0);
  if ($("rpmansum")) {
    const keys = RP.man ? Object.keys(RP.man) : [];
    $("rpmansum").textContent = keys.length
      ? `Captured: ${keys.join(", ")} (applied when this resin is selected)`
      : "No Manual snapshot captured yet — click Capture below.";
  }
}
function rpPick(name) {
  const p = RP.list.find(x => x.name === name);
  RP.name = p ? name : ""; RP.rows = p ? p.rows.map(r => ({...r})) : [{um: "50", b: "", n: "", wb: "", wn: "", uv: "", buv: "", bl: "", tl: ""}];
  RP.efc = p && p.efc ? {...p.efc} : null; RP.xy = p && p.xy ? {...p.xy} : null; RP.heat = p && p.heat ? {...p.heat} : null;
  RP.tauto = p && p.tauto ? {...p.tauto} : null; RP.man = p && p.man ? {...p.man} : null;
  RP.dirty = false; RP.isnew = !p;
  RP.col = new Set();
  RP.autoJobKey = "";
  if (p) RP.rows.forEach((_, i) => RP.col.add(i));
  rpSyncEfcUi(); rpSyncXyUi(); rpSyncHeatUi(); rpSyncTiltUi();
}
function rpOpen(open) {
  if (open && !(L && L.expo && L.expo.rp)) return toast("Resin profiles are not available (an older library)", true);
  RP.open = open; $("rpcard").hidden = !open;
  if (open) { RP.isnew = false; loadResins(); }
}
function rpCap(label, k, val, step, min, max, unit, ph, def, tip) {
  return `<div class="sg-cap"${tip ? ` data-tip-t="${esc(label)}" data-tip-d="${esc(tip)}"` : ""}><span class="sg-cap-name">${label}</span>` +
    `<div class="sg-step">` +
    `<button type="button" class="sg-step-btn" data-sgstep="-1" aria-label="Decrease ${label}">−</button>` +
    `<span class="sg-step-val"><input data-k="${k}" data-step="${step}" data-min="${min}" data-max="${max}"${def !== "" ? ` data-def="${def}"` : ""} inputmode="decimal"${ph ? ` placeholder="${ph}"` : ""} value="${esc(val)}" aria-label="${label}">${unit ? `<em>${unit}</em>` : ""}</span>` +
    `<button type="button" class="sg-step-btn" data-sgstep="1" aria-label="Increase ${label}">+</button>` +
    `</div></div>`;
}
const rpSecToMs = s => Math.round(parseDec(s) * 1000);
const rpUmKey = r => { const v = parseDec(r && r.um); return isFinite(v) && v > 0 ? v : Infinity; };
function rpRowTitle(r) {
  const um = (r && r.um || "").trim();
  return um ? `${um} µm` : "New thickness";
}
function rpRowSummary(r) {
  const b = (r.b || "").trim(), n = (r.n || "").trim();
  const parts = [`${b || "–"} / ${n || "–"} s`];
  const buv = (r.buv || "").trim(), uv = (r.uv || "").trim();
  if ((buv && buv !== "100") || (uv && uv !== "100")) parts.push(`UV ${buv || "100"}/${uv || "100"}%`);
  const wb = (r.wb || "").trim(), wn = (r.wn || "").trim();
  if (wb || wn) parts.push(`W ${wb || "–"}/${wn || "–"} s`);
  const bl = (r.bl || "").trim(), tl = (r.tl || "").trim();
  if (bl || tl) parts.push(`${bl || "–"}/${tl || "–"} L`);
  return parts.join(" · ");
}
function rpApplyColDom() {
  for (const tr of document.querySelectorAll("#rptab tr[data-i]")) {
    const i = +tr.dataset.i, col = RP.col.has(i);
    const row = tr.querySelector(".rp-row"), tog = tr.querySelector("[data-tog]");
    if (row) row.classList.toggle("col", col);
    if (tog) tog.setAttribute("aria-expanded", String(!col));
  }
}
function rpTable() {
  const canDel = RP.rows.length > 1;
  const order = RP.rows.map((_, i) => i).sort((a, b) => rpUmKey(RP.rows[a]) - rpUmKey(RP.rows[b]) || a - b);
  $("rptab").innerHTML = order.map(i => {
    const r = RP.rows[i], col = RP.col.has(i);
    return `<tr data-i="${i}"><td><div class="rp-row${col ? " col" : ""}">` +
    `<div class="rp-row-head">` +
    `<button type="button" class="rp-row-tog" data-tog="${i}" aria-expanded="${!col}">` +
    `<svg class="rp-row-chev" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M4 6l4 4 4-4"/></svg>` +
    `<span class="rp-row-title" data-title>${esc(rpRowTitle(r))}</span>` +
    `<span class="rp-row-sum" data-sum>${esc(rpRowSummary(r))}</span>` +
    `</button>` +
    `<span class="cn" data-cn></span>` +
    (canDel ? `<button type="button" class="rx" data-del="${i}" aria-label="Remove this thickness row">×</button>` : "") + `</div>` +
    `<div class="rp-row-body"><div class="sg-cap-grid cols-2">` +
    rpCap("Layer height", "um", r.um, "5", "5", "200", "µm", "50", "50", "Layer thickness in µm matched to your print file (e.g. 35 µm = 0.035 mm)") +
    `</div><div class="sg-cap-grid cols-2">` +
    rpCap("Bottom UV", "buv", r.buv || "", "5", "30", "100", "%", "100", "100", "UV power cap for bottom layers. Blank or 100% keeps file power. Transition layers blend both caps.") +
    rpCap("Normal UV", "uv", r.uv || "", "5", "30", "100", "%", "100", "100", "UV power cap after transition layers. Blank or 100% keeps file power. Neither cap increases lamp power.") +
    rpCap("Bottom exposure", "b", r.b, "0.5", "0", "60", "s", "", "25", "Cure time for the first bottom layers") +
    rpCap("Normal exposure", "n", r.n, "0.05", "0", "60", "s", "", "2.0", "Cure time for normal model layers") +
    rpCap("Wait before bottom", "wb", r.wb || "", "1", "0.5", "900", "s", "slicer", "10", "Wait before UV on bottom layers (blank = slicer)") +
    rpCap("Wait before normal", "wn", r.wn || "", "1", "0.5", "900", "s", "slicer", "5", "Wait before UV on normal layers (blank = slicer)") +
    rpCap("Bottom layers", "bl", r.bl || "", "1", "1", "20", "L", "slicer", "4", "How many bottom burn-in layers to cure (blank = file)") +
    rpCap("Transition layers", "tl", r.tl || "", "1", "0", "30", "L", "slicer", "6", "How many layers blend from bottom to normal time (blank = file)") +
    `</div></div></div></td></tr>`;
  }).join("");
}
function rpCheck(profile = RP, name = $("rpname").value.trim()) {                                   // -> {err, lines}
  const seen = new Set(), rowLines = [], lines = [];
  if (!/^[A-Za-z0-9_.-]([A-Za-z0-9 _.-]{0,30}[A-Za-z0-9_.-])?$/.test(name) || /^(off|standard)$/i.test(name)) return {err: "give the resin a name (letters, digits, space, . _ -)"};
  if (!profile.rows.length) return {err: "add a thickness row"};
  for (const r of profile.rows) {
    const um = Math.round(parseDec(r.um)), b = rpSecToMs(r.b), n = rpSecToMs(r.n);
    const wbs = (r.wb || "").trim(), wns = (r.wn || "").trim(), uvs = (r.uv || "").trim(), buvs = (r.buv || "").trim();
    const bls = (r.bl || "").trim(), tls = (r.tl || "").trim();
    const wb = wbs === "" ? 0 : rpSecToMs(wbs), wn = wns === "" ? 0 : rpSecToMs(wns);
    const uv = uvs === "" ? 0 : Math.round(parseDec(uvs));
    const buv = buvs === "" ? 0 : Math.round(parseDec(buvs));
    const bl = bls === "" ? null : Math.round(parseDec(bls)), tl = tls === "" ? null : Math.round(parseDec(tls));
    if (!(um >= 1 && um <= 2000)) return {err: "layer thickness 1 to 2000 µm"};
    if (![b, n].every(v => v >= 0 && v <= 60000)) return {err: "exposure times 0 to 60 s, both columns"};
    if ((wbs !== "" && !(wb >= 100 && wb <= 900000)) || (wns !== "" && !(wn >= 100 && wn <= 900000))) return {err: "wait times 0.1 to 900 s (or blank for slicer)"};
    if ((uvs && !(uv >= 30 && uv <= 100)) || (buvs && !(buv >= 30 && buv <= 100))) return {err: "UV power 30 to 100% (or blank for 100%)"};
    if (bl !== null && !(bl >= 1 && bl <= 20)) return {err: "bottom layers 1 to 20 (or blank for file)"};
    if (tl !== null && !(tl >= 0 && tl <= 30)) return {err: "transition layers 0 to 30 (or blank for file)"};
    if (seen.has(um)) return {err: `thickness ${um} µm twice`};
    seen.add(um);
    let line = `${um} ${b} ${n} ${wb} ${wn} ${uv}`;
    if (bl !== null || tl !== null || buv !== uv) line += ` ${bl ?? "-"} ${tl ?? "-"}`;
    if (buv !== uv) line += ` ${buv}`;
    rowLines.push({um, line});
  }
  rowLines.sort((a, b) => a.um - b.um);
  for (const x of rowLines) lines.push(x.line);
  if (profile.efc) {
    const em = Math.max(0, Math.min(2, Math.round(profile.efc.mode || 0)));
    const ei = Math.max(0, Math.min(1000, Math.round(profile.efc.inset || 0)));
    const ee = Math.max(50, Math.min(150, Math.round(profile.efc.edge || 100)));
    const ed = Math.max(10, Math.min(90, Math.round(profile.efc.dim || 40)));
    const et = Math.max(0, Math.min(2, Math.round(profile.efc.taper || 0)));
    lines.push(`#efc ${em} ${ei} ${ee} ${ed} ${et}`);
  }
  if (profile.xy) {
    const sx = Math.round(profile.xy.sx || 10000), sy = Math.round(profile.xy.sy || 10000), aa = profile.xy.aa ? 1 : 0;
    if (!(sx >= 9500 && sx <= 10500 && sy >= 9500 && sy <= 10500)) return {err: "XY scale must be 95.00% to 105.00%"};
    lines.push(`#xy ${sx} ${sy} ${aa}`);
  }
  if (profile.heat) {
    const hon = profile.heat.on ? 1 : 0, ht = Math.round(profile.heat.temp || 0);
    if (!(ht >= 20 && ht <= 45)) return {err: "vat heating target must be 20 to 45 °C"};
    lines.push(`#heat ${hon} ${ht}`);
  }
  if (profile.tauto) {
    const taon = profile.tauto.on ? 1 : 0, tapre = Math.max(0, Math.min(2, Math.round(profile.tauto.pre || 0))), tast = Math.round(profile.tauto.st || 0);
    if (tast !== 0 && !(tast >= 80 && tast <= 700)) return {err: "stress override must be 0 or 80 to 700 g/cm²"};
    lines.push(`#tauto ${taon} ${tapre} ${tast}`);
    if (!taon && profile.man) {
      for (const k of ["wait", "wearly", "tilt", "dl", "peel", "man"]) {
        if (profile.man[k]) lines.push(`#${k} ${profile.man[k]}`);
      }
    }
  }
  return {err: "", lines, name};
}
function rpJobThUm(job, th) {
  if (job && th) return th;
  if (typeof printingName === "function" && typeof files !== "undefined") {
    const now = printingName();
    if (now) {
      const base = now.slice(now.lastIndexOf("/") + 1);
      const f = files.find(x => {
        const isL = typeof isLumenFile === "function" && isLumenFile(x);
        const dn = isL && typeof lumenRealName === "function" ? lumenRealName(x.name) : x.name;
        return base === x.name || (isL && (base === dn || base === dn + ".goo"));
      });
      if (f && f.lh_um > 0) return f.lh_um;
    }
  }
  return 0;
}
function rpRender() {
  const E = L && L.expo, R = E && E.rp;
  if (!RP.open) return;
  if (!R) { $("rpstate").textContent = "N/A"; return; }
  const job = !!E.job, act = R.name, manual = !!(E.bon || E.non), mx = !!(L.mx && L.mx.on);
  $("rpstate").textContent = act ? `On · ${act}` : "Off";
  $("rppill").textContent = act ? "ON" : "OFF"; $("rppill").className = "dlpill" + (act ? " on" : "");
  const cur = E.cs >= 0 ? E.cs : E.cf, th = R.th, uvTxt = R.uv >= 30 && R.uv < 100 ? ` · UV ${R.uv}%` : "";
  const xyR = R.xy && (R.xy[0] !== 10000 || R.xy[1] !== 10000) ? ` · XY ${(R.xy[0] / 100).toFixed(2)}/${(R.xy[1] / 100).toFixed(2)}%` : "";
  const hasH = typeof hasHeater === "function" && hasHeater(typeof heat === "function" ? heat() : null);
  const htR = hasH && R.heat ? (R.heat[0] ? ` · Heat ${R.heat[1]} °C` : " · Heat off") : "";
  const taNames = ["Delicate", "Balanced", "Fast"];
  const taR = R.tauto ? (R.tauto[0] ? ` · Auto: ${taNames[R.tauto[1]] || "Balanced"}` : " · Manual") : "";
  if ($("rpheatgrp")) $("rpheatgrp").hidden = !hasH;
  const hasNow = !!(act && job && th);
  if ($("rpnowwrap")) $("rpnowwrap").hidden = !hasNow;
  $("rpnow").hidden = !hasNow;
  $("rpnow").textContent = hasNow ? `${Math.round(th)} µm` + (R.row >= 0 ? ` → ${exFmt(cur)}${uvTxt}${xyR}${htR}${taR}` : " → no matching thickness, using file time") : "";
  const xst = $("rpxyst"), XY = L && L.xy;
  if (xst) {
    if (XY && XY.on && (XY.ok > 0 || XY.sk > 0 || XY.err)) {
      xst.hidden = false;
      const parts = [`Live XY: ${(XY.sx / 100).toFixed(2)}% × ${(XY.sy / 100).toFixed(2)}% (${XY.aa ? "Area AA" : "Nearest"})`];
      if (XY.ok > 0) parts.push(`${XY.ok} layers scaled (last ${XY.ms} ms)`);
      if (XY.clip > 0) parts.push(`⚠ ${XY.clip} clipped at LCD border`);
      if (XY.sk > 0) parts.push(`${XY.sk} skipped`);
      if (XY.err) parts.push(XY.err);
      xst.textContent = parts.join(" · ");
    } else {
      xst.hidden = true;
    }
  }
  $("rpsub").textContent = !act
    ? "Off · prints use the exposure and wait times saved in your sliced file"
    : job
      ? `Active on layer ${E.layer + 1} of ${E.total || "?"} · ${R.err ? "profile file unreadable" : R.n + " thickness" + (R.n === 1 ? "" : "es")}`
      : "Active · applies automatically from the first layer of the next print";
  if (typeof exStudioSyncDots === "function") exStudioSyncDots();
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
  const effTh = rpJobThUm(job, th);
  const jobKey = same && effTh ? `${act}:${Math.round(effTh)}` : "";
  if (jobKey !== RP.autoJobKey) {
    RP.autoJobKey = jobKey;
    if (!RP.dirty && !RP.isnew) {
      RP.col = new Set();
      RP.rows.forEach((r, i) => {
        const um = Math.round(parseDec(r && r.um));
        if (!(jobKey && Math.abs(um - effTh) < 2)) RP.col.add(i);
      });
      rpApplyColDom();
    }
  }
  $("rpchk").textContent = RP.dirty && chk.err ? chk.err : "";
  $("rpsave").disabled = !!(RP.busy || chk.err || !(RP.dirty || RP.isnew));
  $("rpcancel").disabled = !RP.dirty && !RP.isnew;
  $("rpdel").disabled = !!(RP.busy || RP.isnew || !RP.name);
  for (const tr of document.querySelectorAll("#rptab tr[data-i]")) {
    const i = +tr.dataset.i, um = Math.round(parseDec(RP.rows[i] && RP.rows[i].um));
    tr.classList.toggle("cur", !!(same && effTh && Math.abs(um - effTh) < 2));
    tr.querySelector("[data-cn]").textContent = same && job && R.cnt[i] != null ? R.cnt[i] + " layers" : "";
  }
  const miss = R.miss || [];
  $("rpmiss").hidden = !(act && miss.length);
  if (miss.length) $("rpmiss").innerHTML = `<b>NO ROW</b>file times used for: ` + miss.map(m => `${Math.round(m[0])} µm × ${m[1]}`).join(" · ");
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
$("rpnew").addEventListener("click", () => { RP.name = ""; RP.rows = [{um: "50", b: "", n: "", wb: "", wn: "", uv: "", buv: "", bl: "", tl: ""}]; RP.col.clear(); RP.efc = null; RP.xy = null; RP.heat = null; RP.tauto = null; RP.man = null; RP.dirty = false; RP.isnew = true; rpSyncEfcUi(); rpSyncXyUi(); rpSyncHeatUi(); rpSyncTiltUi(); rpTable(); rpRender(); $("rpname").focus(); });
$("rpname").addEventListener("input", () => { RP.name = $("rpname").value; RP.dirty = true; RP.isnew = RP.isnew || !RP.list.some(p => p.name === RP.name); rpRender(); });
$("rptab").addEventListener("input", e => {
  const tr = e.target.closest("tr[data-i]");
  if (!tr || !e.target.dataset.k) return;
  const i = +tr.dataset.i;
  RP.rows[i][e.target.dataset.k] = e.target.value;
  const ttl = tr.querySelector("[data-title]");
  if (ttl) ttl.textContent = rpRowTitle(RP.rows[i]);
  const sum = tr.querySelector("[data-sum]");
  if (sum) sum.textContent = rpRowSummary(RP.rows[i]);
  RP.dirty = true; rpRender();
});
$("rptab").addEventListener("click", e => {
  const t = e.target.closest("[data-tog]");
  if (t) {
    const i = +t.dataset.tog, row = t.closest(".rp-row");
    const col = !RP.col.has(i);
    if (col) RP.col.add(i); else RP.col.delete(i);
    if (row) row.classList.toggle("col", col);
    t.setAttribute("aria-expanded", String(!col));
    return;
  }
  const b = e.target.closest("[data-del]"); if (!b) return;
  const di = +b.dataset.del, next = new Set();
  for (const idx of RP.col) { if (idx < di) next.add(idx); else if (idx > di) next.add(idx - 1); }
  RP.col = next;
  RP.rows.splice(di, 1); RP.dirty = true; rpTable(); rpRender();
});
$("rpadd").addEventListener("click", () => { RP.rows.push({um: "", b: "", n: "", wb: "", wn: "", uv: "", buv: "", bl: "", tl: ""}); RP.dirty = true; rpTable(); rpRender(); });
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
if ($("rpxysw")) {
  $("rpxysw").addEventListener("change", () => {
    if ($("rpxysw").checked) {
      RP.xy = RP.xy || {sx: 10000, sy: 10000, aa: 1};
    } else {
      RP.xy = null;
    }
    RP.dirty = true; rpSyncXyUi(); rpRender();
  });
  const onXyInput = () => {
    if (!RP.xy) RP.xy = {sx: 10000, sy: 10000, aa: 1};
    const sx = parseDec($("rpxyx").value), sy = parseDec($("rpxyy").value);
    RP.xy.sx = isFinite(sx) ? Math.round(sx * 100) : 0;
    RP.xy.sy = isFinite(sy) ? Math.round(sy * 100) : 0;
    RP.dirty = true; rpRender();
  };
  $("rpxyx").addEventListener("input", onXyInput);
  $("rpxyy").addEventListener("input", onXyInput);
  $("rpxyaa").addEventListener("click", e => {
    const b = e.target.closest("button[data-aa]");
    if (!b) return;
    if (!RP.xy) RP.xy = {sx: 10000, sy: 10000, aa: 1};
    RP.xy.aa = +b.dataset.aa ? 1 : 0;
    RP.dirty = true; rpSyncXyUi(); rpRender();
  });
}
if ($("rpheatsw")) {
  $("rpheatsw").addEventListener("change", () => {
    if ($("rpheatsw").checked) {
      const H = typeof heat === "function" ? heat() : null;
      const curT = H && H.tprint >= 20 && H.tprint <= 45 ? Math.round(H.tprint) : 30;
      const curOn = H ? (H.hp ? 1 : 0) : 1;
      RP.heat = RP.heat || {on: curOn, temp: curT};
    } else {
      RP.heat = null;
    }
    RP.dirty = true; rpSyncHeatUi(); rpRender();
  });
  $("rpheattemp").addEventListener("input", () => {
    if (!RP.heat) RP.heat = {on: 1, temp: 30};
    const v = parseDec($("rpheattemp").value);
    RP.heat.temp = isFinite(v) ? Math.round(v) : 0;
    RP.dirty = true; rpRender();
  });
  $("rpheaton").addEventListener("click", e => {
    const b = e.target.closest("button[data-hon]");
    if (!b) return;
    if (!RP.heat) RP.heat = {on: 1, temp: 30};
    RP.heat.on = +b.dataset.hon ? 1 : 0;
    RP.dirty = true; rpSyncHeatUi(); rpRender();
  });
}
if ($("rptiltsw")) {
  $("rptiltsw").addEventListener("change", () => {
    if ($("rptiltsw").checked) {
      const TA = tiltAuto();
      RP.tauto = RP.tauto || {on: TA && TA.on ? 1 : 0, pre: TA ? TA.pre : 1, st: TA ? (TA.st_set || 0) : 0};
    } else {
      RP.tauto = null;
    }
    RP.dirty = true; rpSyncTiltUi(); rpRender();
  });
  $("rptiltmode").addEventListener("click", e => {
    const b = e.target.closest("button[data-rpm]"); if (!b) return;
    if (!RP.tauto) RP.tauto = {on: 1, pre: 1, st: 0};
    RP.tauto.on = +b.dataset.rpm ? 1 : 0;
    RP.dirty = true; rpSyncTiltUi(); rpRender();
  });
  $("rptiltpre").addEventListener("click", e => {
    const b = e.target.closest("button[data-rpp]"); if (!b) return;
    if (!RP.tauto) RP.tauto = {on: 1, pre: 1, st: 0};
    RP.tauto.pre = +b.dataset.rpp;
    RP.dirty = true; rpSyncTiltUi(); rpRender();
  });
  $("rptiltst").addEventListener("input", () => {
    if (!RP.tauto) RP.tauto = {on: 1, pre: 1, st: 0};
    const v = parseDec($("rptiltst").value);
    RP.tauto.st = isFinite(v) ? Math.round(v) : 0;
    RP.dirty = true; rpRender();
  });
  $("rpmancap").addEventListener("click", () => {
    const W = wait(), D = L && L.dl, P = L && L.peel, T = tiltNow(), M = manAdv();
    const m = {};
    if (W) {
      m.wait = `${W.dw ? 1 : 0} ${W.wh ? 1 : 0} ${W.grad.toFixed(2)} ${W.win.toFixed(1)} ${W.min.toFixed(1)} ${W.db ? 1 : 0} 0 ${(W.maxw || 45).toFixed(1)}`;
      m.wearly = `${W.en !== undefined ? W.en : 20} ${(W.egrad || 7).toFixed(2)} ${(W.emin || 2).toFixed(1)} ${(W.emax || 45).toFixed(1)}`;
    }
    if (T) m.tilt = T.join(" ");
    if (D) m.dl = `${D.on ? 1 : 0} ${D.lim} ${D.as !== 0 ? 1 : 0} ${D.suc !== 0 ? 1 : 0}`;
    if (P && P.ok) m.peel = `set ${P.on ? 1 : 0} ${P.min} ${P.bl} ${P.win} ${P.grad} ${P.vis ? 1 : 0} ${P.snap ? 1 : 0}`;
    m.man = `${M.ra ? 1 : 0} ${M.rr} ${M.dwr ? 1 : 0} ${M.dwa ? 1 : 0} ${M.dws ? 1 : 0} ${M.rsq || 0} ${M.dlsm ? 1 : 0} ${M.dlst} ${M.dln ? 1 : 0} ${M.dlaw ? 1 : 0} ${M.dlm} ${M.dlr}`;
    RP.tauto = {on: 0, pre: 1, st: 0};
    RP.man = m;
    RP.dirty = true;
    rpSyncTiltUi(); rpRender();
    toast("Captured current Manual settings — press Save profile to keep");
  });
}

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
const FXPILL = [["OFF · standard plate", ""], ["ON · flex plate", " on"], ["CUSTOM · matches neither", " red"]];
const FANU = {open: false, dragging: false, val: 60, lastMode: 2, busy: false};
function fanOpen(open) {
  FANU.open = !!open;
  if (typeof featRender === "function") featRender(true);
}
function fanRender() {
  const F = L && L.fan;
  const tf = $("tuvfan");
  if (tf) {
    if (F && F.ok && F.state === "hot") tf.textContent = "· fan 100% (HOT)";
    else if (F && F.ok && F.state === "cool") tf.textContent = `· fan ${F.pct}% (cool)`;
    else if (F && F.ok && F.pct > 0) tf.textContent = `· fan ${F.pct}%${F.en === 2 ? " (auto)" : ""}`;
    else tf.textContent = "";
  }
  if (!F || !F.ok) return;
  if (F.en > 0) FANU.lastMode = F.en;
  if (!FANU.dragging && !FANU.busy) {
    FANU.val = F.speed;
    const sl = $("faninline"), sv = $("faninlinev");
    if (sl && document.activeElement !== sl) sl.value = F.speed;
    if (sv) sv.textContent = F.speed + "%";
  }
}
async function fanSetCfg(mode, spd) {
  const m = mode === 0 || mode === 1 || mode === 2 ? mode : (FANU.lastMode || 2);
  const v = Math.max(35, Math.min(100, Math.round(+spd || FANU.val || 60)));
  if (m > 0) FANU.lastMode = m;
  FANU.val = v;
  FANU.busy = true;
  try {
    await cmd(`fan set ${m} ${v}`);
    toast(m === 2 ? "Cooling Fan: auto (35→100%, 30–40 °C)" : m === 1 ? `Cooling Fan: manual ${v}%` : "Cooling Fan: stock 100%");
  } catch (e) {
    toast("Cooling Fan: " + e.message, true);
  } finally {
    FANU.busy = false;
    FANU.dragging = false;
    fanRender();
    if (typeof featRender === "function") featRender(true);
  }
}

const TTAB = {cur: (() => {
  try {
    const s = localStorage.getItem("sgTuneTab");
    return ["dw", "spd", "dl", "sp", "cpl"].includes(s) ? s : "dw";
  } catch (e) { return "dw"; }
})()};
const SPU = {open: true, dirty: false, busy: false, d: null, scen: "sim"};
const SPB = {min: [40, 130, 5], win: [0, 40, 1], grad: [10, 80, 5]};
const spClamp = (k, v) => {
  const [lo, hi] = SPB[k];
  const n = k === "win" || k === "grad" ? Math.round(v * 10) / 10 : Math.round(v);
  return Math.max(lo, Math.min(hi, n));
};
const spLine = (on, d) => `peel set ${on ? 1 : 0} ${d.min} ${d.bl !== undefined ? d.bl : sharedN()} ${d.win} ${d.grad} ${d.vis ? 1 : 0} ${d.snap ? 1 : 0}`;
window.sgTuneCur = () => TTAB.cur;
function tiltTab(tab, scroll) {
  if (!["dw", "spd", "dl", "sp", "cpl"].includes(tab)) tab = "dw";
  TTAB.cur = tab;
  try { localStorage.setItem("sgTuneTab", tab); } catch (e) {}
  const isTilt = tab === "spd" || tab === "dl" || tab === "sp";
  $("tiltcard").hidden = !isTilt;
  $("tspdpanel").hidden = tab !== "spd";
  $("dlcard").hidden = tab !== "dl";
  $("spcard").hidden = tab !== "sp";
  $("dwcard").hidden = tab !== "dw";
  if ($("cplcard")) $("cplcard").hidden = tab !== "cpl";
  for (const b of document.querySelectorAll("#ttabs button[data-ttab]")) {
    const on = b.dataset.ttab === tab;
    b.classList.toggle("on", on);
    b.setAttribute("aria-selected", on ? "true" : "false");
  }
  if (tab === "spd") tFit();
  if (tab === "dl") { DLS.open = true; if (!DLS.dirty) DLS.d = null; DLS.html = ""; dlRender(); if (typeof dlDiagDraw === "function") dlDiagDraw(); }
  if (tab === "sp") { SPU.open = true; spRender(); spDiagDraw(); }
  if (tab === "dw") { if (wait()) waitOpen(true); else waitRender(); }
  if (tab === "cpl" && typeof cplRender === "function") cplRender();
  if (scroll) {
    const target = tab === "dw" ? $("dwcard") : (tab === "cpl" ? $("cplcard") : $("tiltcard"));
    if (target) target.scrollIntoView({behavior: "smooth", block: "nearest"});
  }
}
for (const b of document.querySelectorAll("#ttabs button[data-ttab]"))
  b.addEventListener("click", () => tiltTab(b.dataset.ttab));
tiltTab(TTAB.cur, false);
const TAUTO = {busy: false};
const TAUTO_NAMES = ["Delicate", "Balanced", "Fast"];
function tiltAuto() {
  const A = L && L.tauto;
  return A && A.ok ? A : null;
}
async function tiltAutoWarn5Hz() {
  const gSup = typeof GMODE !== "undefined" && GMODE.supported;
  const liveHz = L && L.gauge && L.gauge.hz ? +L.gauge.hz : 0;
  const is5Hz = (gSup && (GMODE.live_mode === "5hz" || (!GMODE.live_mode && GMODE.file_mode === "5hz"))) || (liveHz > 0 && liveHz < 12);
  if (!is5Hz) return;
  if (($("dlg") && $("dlg").open) || ($("welcomedlg") && $("welcomedlg").open)) return;
  if (gSup && GMODE.file_mode === "40hz" && GMODE.pending) {
    await ask({
      title: "5 Hz Sensor Active — Power Cycle for 40 Hz",
      ok: "Got it",
      cancel: false,
      body: `<p><b>5 Hz force sensor mode is still active</b> because <b>40 Hz mode</b> is staged on disk and waiting for a physical power cycle.</p>` +
        `<p>The new <b>Full Auto</b> Tilt Control mode is specifically tuned for <b>40 Hz</b>. Power-cycle the printer (OFF, wait 5 s, ON) before printing so 40 Hz activates.</p>`
    });
    return;
  }
  const goSys = await ask({
    title: "5 Hz Force Sensor Detected — 40 Hz Recommended",
    ok: gSup ? "Open 40 Hz Switch →" : "Got it",
    cancel: gSup,
    body: `<p><b>Your force sensor is currently running at stock 5 Hz.</b></p>` +
      `<p>The new <b>Full Auto</b> Tilt Control mode is specifically tuned for <b>40 Hz</b> force sensor speed. On 5 Hz, peel spikes and timing are sampled much more slowly, so switching to <b>40 Hz</b> is strongly recommended.</p>` +
      `<p class="sub">Where to enable it: <b>System → Diagnostics &amp; Services → Force sensor 40 Hz mode</b> (requires a physical power cycle; reversible anytime).</p>`
  });
  if (goSys && gSup && typeof tabSet === "function") {
    tabSet("system");
    requestAnimationFrame(() => {
      const row = $("gmoderow"), sw = $("gmodesw");
      if (row) row.scrollIntoView({behavior: "smooth", block: "center"});
      if (sw) sw.focus({preventScroll: true});
    });
  }
}
async function tiltAutoSet(on, preset) {
  if (TAUTO.busy) return;
  const A = tiltAuto();
  const wasOn = !!(A && A.on);
  const pre = preset !== undefined ? preset : (A ? A.pre : 1);
  TAUTO.busy = true;
  tiltAutoRender();
  let ok = false;
  try {
    const stress = A && pre === A.pre ? (A.st_set || 0) : 0;
    await cmd(`tiltauto ${on ? 1 : 0} ${pre} ${stress}`);
    ok = true;
    toast(on ? `Full Auto Tilt: ${TAUTO_NAMES[pre] || "Balanced"}` : "Tilt Control switched to Manual (your saved settings restored)");
  } catch (e) {
    toast("Full Auto: " + e.message, true);
  } finally {
    TAUTO.busy = false;
    tiltTabsSync();
    if (typeof waitRender === "function") waitRender();
    if (typeof tiltRender === "function") tiltRender();
    if (typeof dlRender === "function") dlRender();
    spRender();
    if (typeof featRender === "function") featRender(true);
  }
  if (ok && on && !wasOn) tiltAutoWarn5Hz();
}
const _autoPrevVals = Object.create(null);
function sgAutoPulseChanges(taOn) {
  if (!taOn) {
    for (const k in _autoPrevVals) delete _autoPrevVals[k];
    return;
  }
  const boxes = document.querySelectorAll("#dwcard.auto-locked .fgrp-box:not(.auto-keep) input[type='number'], #tiltcard.auto-locked .fgrp-box:not(.auto-keep) input[type='number'], #tiltcard.auto-locked .tbar-n input[type='number']");
  for (let i = 0; i < boxes.length; i++) {
    const inp = boxes[i], key = inp.id || ("i" + i), val = inp.value;
    if (key in _autoPrevVals && _autoPrevVals[key] !== val) {
      const wrap = inp.closest(".step, .vstep");
      if (wrap) {
        wrap.classList.remove("auto-changed");
        void wrap.offsetWidth;
        wrap.classList.add("auto-changed");
      }
    }
    _autoPrevVals[key] = val;
  }
}
function tiltAutoRender() {
  const A = tiltAuto(), hub = $("tautohub");
  const taOn = !!(A && A.on);
  if (hub) hub.hidden = !A;
  if ($("tunhubbar")) $("tunhubbar").classList.toggle("auto-active", taOn);
  if ($("dwcard")) $("dwcard").classList.toggle("auto-locked", taOn);
  if ($("tiltcard")) $("tiltcard").classList.toggle("auto-locked", taOn);
  sgAutoPulseChanges(taOn);
  if (!A || !hub) return;
  for (const b of document.querySelectorAll("#tautomode button[data-tamode]")) {
    const on = (+b.dataset.tamode === 1) === taOn;
    b.classList.toggle("on", on);
    b.setAttribute("aria-pressed", on ? "true" : "false");
    b.disabled = TAUTO.busy;
  }
  const preWrap = $("tautopre");
  if (preWrap) {
    preWrap.hidden = !taOn;
    for (const b of preWrap.querySelectorAll("button[data-tapre]")) {
      const on = +b.dataset.tapre === A.pre;
      b.classList.toggle("on", on);
      b.setAttribute("aria-pressed", on ? "true" : "false");
      b.disabled = TAUTO.busy;
    }
  }
  const manLoad = $("tmanload");
  if (manLoad) {
    manLoad.hidden = taOn;
    for (const b of manLoad.querySelectorAll("button[data-mload]")) b.disabled = TAUTO.busy;
  }
  const st = $("tautostat");
  if (st) {
    st.hidden = !taOn;
    if (taOn) {
      const printing = !!(L && L.job && L.job.active);
      const parts = [];
      if (printing && A.l > 0) {
        parts.push(`Layer ${A.l}`);
        if (A.raft) parts.push("Auto-N raft");
        if (A.pb > 0.1) parts.push(`front ${A.pb.toFixed(1)} cm²`);
        parts.push(`lim ${A.lim} g`);
        if (A.fl & 4) parts.push(`FEP margin active`);
        if (A.fl & 8) parts.push("suction");
        if (A.fl & 128) parts.push(A.fn > 0 && A.fn < 0.99 ? `neck ×${A.fn.toFixed(2)}` : "neck guard");
        if (A.fl & 16) parts.push("overhang");
        if (A.aw) parts.push("static peel");
      } else {
        parts.push(`${TAUTO_NAMES[A.pre] || "Balanced"} · ${A.st} g/cm²`);
        parts.push(`lim ~${A.lim} g`);
      }
      st.textContent = parts.join(" · ");
    }
  }
}
for (const b of document.querySelectorAll("#tautomode button[data-tamode]")) {
  b.addEventListener("click", () => {
    const A = tiltAuto();
    const want = +b.dataset.tamode === 1;
    if (A && !!A.on === want) return;
    tiltAutoSet(want, A ? A.pre : 1);
  });
}
for (const b of document.querySelectorAll("#tautopre button[data-tapre]")) {
  b.addEventListener("click", () => {
    const A = tiltAuto();
    const pre = +b.dataset.tapre;
    if (A && A.on && A.pre === pre) return;
    tiltAutoSet(true, pre);
  });
}
function tiltTabsSync() {
  const T = L && L.tilt, D = L && L.dl, P = L && L.peel, W = wait(), TA = tiltAuto();
  const taOn = !!(TA && TA.on);
  tiltAutoRender();
  $("tdot-spd").classList.toggle("live", !taOn && !!(T && T.cust));
  $("tdot-dl").classList.toggle("live", !taOn && !!(D && D.on));
  $("tdot-sp").classList.toggle("live", !taOn && !!(P && P.on));
  if ($("tdot-dw")) $("tdot-dw").classList.toggle("live", !taOn && !!(W && W.dw));
  if ($("tdot-cpl")) $("tdot-cpl").classList.toggle("live", !!(L && L.cpl && L.cpl.on));
  for (const id of ["tdot-dw", "tdot-spd", "tdot-dl", "tdot-sp", "tdot-auto"]) {
    if ($(id)) $(id).classList.toggle("auto", taOn);
  }
  const nSlow = liveSharedN();
  if (taOn) {
    const parts = [`Full Auto (${TAUTO_NAMES[TA.pre] || "Balanced"} · ${TA.st} g/cm²)`];
    parts.push(TA.raft ? `Auto-N raft (Layer ${TA.l || 1})` : `Lim ${TA.lim} g`);
    parts.push(`S1 ${autoMotion(TA).start} (max ${TA.r1}) · S2 ${TA.r2} · Ret ${TA.t1}/${TA.t2} °/s`);
    parts.push(`Min ${TA.min}° · +${TA.win.toFixed(1)}°`);
    $("tpillsum").textContent = parts.join(" · ");
  } else {
    const parts = [nSlow > 0 ? `First ${nSlow} layers slow` : "No slow start"];
    parts.push(T && T.cust ? "Speed: Custom" : "Speed: Stock");
    const lastD = D && D.h && D.h.length ? D.h[D.h.length - 1] : null;
    parts.push(D && D.on ? (lastD ? `Lift: ON (${lastD[2].toFixed(0)} °/s)` : "Lift: ON") : "Lift: Off");
    const lastP = P && P.h && P.h.length ? P.h[P.h.length - 1] : null;
    parts.push(P && P.on ? (lastP ? `Tilt: ON (${(lastP[2] ? lastP[5] : 140).toFixed(0)}°)` : "Tilt: ON") : "Tilt: Off");
    $("tpillsum").textContent = parts.join(" · ");
  }
  const hasLift = !!(D && D.on) || taOn, hasTilt = !!(P && P.on) || taOn, authed = typeof isLoggedIn === "function" ? isLoggedIn() : true;
  if ($("spvis") && P) {
    const en = hasLift || hasTilt;
    $("spvis").checked = taOn ? true : !!P.vis;
    $("spvis").disabled = taOn || !en || SPU.busy || !authed;
    $("spviswrap").classList.toggle("dis", !taOn && !en);
  }
  if ($("spauto") && P) {
    const en = hasTilt && P.auto !== undefined;
    $("spauto").checked = taOn ? true : !!P.auto;
    $("spauto").disabled = taOn || !en || SPU.busy || !authed;
    $("spautowrap").classList.toggle("dis", !taOn && !en);
  }
  if ($("dlas") && D) {
    $("dlas").checked = taOn ? true : D.as !== 0;
    $("dlas").disabled = taOn || !hasLift || DLS.busy || TL.busy || !authed;
    $("dlaswrap").classList.toggle("dis", !taOn && !hasLift);
  }
  if ($("dlsuc") && D) {
    $("dlsuc").checked = taOn ? true : D.suc !== 0;
    $("dlsuc").disabled = taOn || DLS.busy || TL.busy || !authed;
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
  const n = sharedN(), P = L && L.peel, W = wait();
  if (W && !manAdv().ra) {
    try { await cmd(`waitearly ${n} ${(W.egrad || 7).toFixed(2)} ${(W.emin || 2).toFixed(1)} ${(W.emax || 45).toFixed(1)}`); } catch (e) {}
  }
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
const tiltReasons = new Map(Object.entries({
  MIN_ANGLE: "Minimum angle", MULTI_GATE: "Multi-part geometry gate",
  AUTO_SLOW_GATE: "Auto-Slow geometry gate", SUCTION_GATE: "Suction cup geometry gate", NO_GEOMETRY: "Missing geometry fallback",
  AUTO_ANGLE: "Angle from part size", LARGE_PART: "Large part, full 140°",
  FOLLOW: "Follow-through after separation", LIGHT_FOLLOW: "Follow-through below force threshold",
  RAFT: "Automatic raft protection", BASE: "Base layer protection",
  SENSOR_LOST: "Force signal lost or frozen", NO_SAMPLES: "No force samples",
  OBSERVE: "Monitoring only", STOP_NOT_APPLIED: "Early stop not applied",
  REBOUND_LOST: "Force rebound lost", SECOND_PULL: "Secondary pull",
  NO_RELEASE: "Release unconfirmed", STOP_MARGIN: "Target inside braking margin",
  LATE_TRIGGER: "Stop conditions met too late or incomplete"
}));

function spRender() {
  const P = L && L.peel, box = $("spcard"), TA = tiltAuto(), taOn = !!(TA && TA.on);
  if (!P || !P.ok) return;
  const vis = P.vis ? 1 : 0, snap = P.snap ? 1 : 0;
  const visTxt = vis ? "ON" : "OFF", snapTxt = snap ? (taOn ? " · snap enabled" : " · snap ON") : "";
  const last = P.h && P.h.length ? P.h[P.h.length - 1] : null;
  const reason = last && tiltReasons.get(P.tilt_reason);
  const lastStop = last && (last[2]
    ? `last stopped at ${last[5].toFixed(0)}° (saved ${(140 - last[5]).toFixed(0)}°)`
    : "last stroke 140°");
  $("spreason").hidden = !reason;
  $("spreason").textContent = reason ? `Layer ${last[0]} · ${reason}${P.snap_fired ? " · Snap-off fired" : ""}` : "";
  if (taOn) {
    $("spstate").textContent = last
      ? `Full Auto · ${lastStop}`
      : "Full Auto · adaptive hinge + FEP";
    $("spstate").className = "status auto-st";
    const fepTxt = TA.fep > 1.0 ? ` · FEP lag ${TA.fep.toFixed(0)}°` : "";
    const deffTxt = TA.deff > 0 ? ` · brake ${TA.deff.toFixed(0)} °/s²` : "";
    const raftTxt = TA.raft ? " · Auto-N raft (full 140°)" : "";
    $("spsub").textContent = `Min ${TA.min}° · +${TA.win.toFixed(1)}° margin · ${TA.reb}% drop · gate ON${fepTxt}${deffTxt}${raftTxt}${snapTxt}` +
      (P.sn > 0 ? ` · avg saved ${P.sav.toFixed(1)}° (${P.sn} layers)` : "");
    SPU.d = {min: TA.min, win: TA.win, grad: TA.reb, vis: 1, snap};
    SPU.dirty = false;
    $("spon").checked = true;
    $("spon").disabled = true;
    $("spmin").value = TA.min; $("spmin").disabled = true;
    $("spwin").value = TA.win; $("spwin").disabled = true;
    $("spgrad").value = TA.reb; $("spgrad").disabled = true;
    box.querySelectorAll("button[data-sp]").forEach(b => b.disabled = true);
    $("spsave").hidden = true;
    $("spres").textContent = TA.recovery ? `Peel recovery · ${TA.recovery} clean releases left · Snap-off paused` : "Managed by Full Auto · Snap-off is optional";
    spDiagDraw();
    return;
  }
  $("spsave").hidden = false;
  $("spstate").className = "status" + (P.on ? " printing" : "");
  $("spstate").textContent = P.on
    ? (last ? `On · ${lastStop}` : "On · ready for next print")
    : (last && P.tilt_reason === "OBSERVE" ? `Off (watching) · would stop ~${last[5].toFixed(0)}°` : "Off · watching only");
  const minTxt = P.auto ? `Min ${P.min}° (auto by size)` : `Min ${P.min}°`;
  const blTxt = P.bl > 0 ? ` · first ${P.bl} layers full 140°` : "";
  $("spsub").textContent = P.on
    ? `${minTxt} · +${P.win}° margin · ${P.grad}% drop${blTxt} · guard ${visTxt}${snapTxt}` + (P.sn > 0 ? ` · avg saved ${P.sav.toFixed(1)}° (${P.sn} layers)` : "")
    : `Using full 140° tilt · min ${P.min}° · +${P.win}° margin · ${P.grad}% drop · guard ${visTxt}${snapTxt}`;
  if (!SPU.dirty || !SPU.d) {
    SPU.d = {min: P.min, win: P.win, grad: P.grad, vis, snap};
  }
  const d = SPU.d;
  $("spon").checked = !!P.on;
  $("spon").disabled = SPU.busy;
  for (const k of ["min", "win", "grad"]) {
    const el = $("sp" + k);
    el.disabled = SPU.busy;
    if (document.activeElement !== el) el.value = d[k];
  }
  box.querySelectorAll("button[data-sp]").forEach(b => b.disabled = SPU.busy);
  const canSave = SPU.dirty || TL.nDirty;
  $("spsave").disabled = SPU.busy || !canSave;
  if (canSave && !SPU.busy) $("spres").textContent = "Changed, not applied";
  else if (!SPU.busy && (!$("spres").textContent || $("spres").textContent === "Changed, not applied" || $("spres").textContent.startsWith("Managed by Full Auto"))) $("spres").textContent = "Applies from the next layer · saved on the printer";
  spDiagDraw();
}
function spDiagDraw() {
  const svg = $("spdiag");
  if (!svg) return;
  const P = L && L.peel, d = SPU.d;
  const num = (id, fb) => { const v = parseDec($(id) ? $(id).value : ""); return Number.isFinite(v) ? v : fb; };
  const minA = Math.max(40, Math.min(130, num("spmin", d ? d.min : (P ? P.min : 45))));
  const followA = Math.max(0, Math.min(40, num("spwin", d ? d.win : (P ? P.win : 12))));
  const rebPct = Math.max(10, Math.min(80, num("spgrad", d ? d.grad : (P ? P.grad : 35))));
  const A = tiltAuto(), auto = !!A?.on;
  const gateOn = auto || ($("spvis") ? $("spvis").checked : !!(P && P.vis));
  const snapOn = !(L && L.tauto && L.tauto.on && (L.tauto.recovery || L.tauto.raft)) &&
    ($("spsnap") ? $("spsnap").checked : !!(P && P.snap));
  const TD = (typeof TL !== "undefined" && TL.d) || (typeof tiltNow === "function" && tiltNow()) || (typeof TSTOCK !== "undefined" ? TSTOCK : [50, 36, 36, 36, 36, 0, 0, 72, 72, 72, 72, 0, 0]);
  const rAng = TD[12], rS1 = Math.max(10, TD[9]), rS2 = Math.max(10, TD[10]);
  const tAng = TD[11], tS1 = Math.max(10, TD[7]), tS2 = Math.max(10, TD[8]);
  const C = L && L.curve, hasCur = !!(C && C.ok && C.cur && C.cur.length >= 6);
  const scene = hasCur && SPU.scen === "last" ? "last" : "sim";
  if ($("spscenseg")) {
    $("spscenseg").hidden = !hasCur;
    if ($("spsc-last")) {
      $("spsc-last").hidden = !hasCur;
      if (hasCur) $("spsc-last").textContent = `Last (L${C.l || 0})`;
    }
    $("spscenseg").querySelectorAll("button[data-spsc]").forEach(b => {
      const on = b.dataset.spsc === scene;
      b.classList.toggle("on", on);
      b.setAttribute("aria-selected", on ? "true" : "false");
    });
  }
  const useLast = scene === "last";
  const last = useLast && auto && P?.h?.at(-1);
  const measured = last && last[0] === C.l && last[1] ? last : null;
  const cSig = useLast ? `${C.l}:${C.cur.join(",")}:${measured || ""}` : "";
  const dkey = `${auto && A.raft}|${useLast ? "L" + cSig : "S"}|${minA}|${followA}|${rebPct}|${gateOn ? 1 : 0}|${snapOn ? 1 : 0}|${rAng}|${rS1}|${rS2}|${tAng}|${tS1}|${tS2}`;
  if (svg.dataset.dkey === dkey) return;
  svg.dataset.dkey = dkey;

  const xL = 38, xR = 442, yTop = 28, yBot = 162, plotW = xR - xL, plotH = yBot - yTop;
  const xOf = deg => xL + (Math.max(0, Math.min(140, deg)) / 140) * plotW;
  const yOf = norm => yBot - Math.max(0, Math.min(1, norm)) * plotH;

  let degPeak = 48, fAt;
  if (useLast) {
    const arr = C.cur, pk = Math.max(50, ...arr), pi = arr.indexOf(pk);
    degPeak = Math.max(3.5, pi * 3.5 + 1.75);
    fAt = deg => {
      const idx = Math.min(arr.length - 1, Math.max(0, Math.floor(deg / 3.5)));
      return arr[idx] / pk;
    };
  } else {
    fAt = deg => {
      if (deg <= 8) return 0.03 * (deg / 8);
      if (deg <= degPeak) return 0.03 + 0.97 * Math.pow(Math.sin(((deg - 8) / (degPeak - 8)) * Math.PI / 2), 1.45);
      return Math.exp(-Math.pow((deg - degPeak) / 15, 1.85));
    };
  }
  const rebLevel = 1 - rebPct / 100;
  let degReb = degPeak + 15 * Math.pow(-Math.log(Math.max(0.05, rebLevel)), 1 / 1.85);
  if (useLast) {
    const arr = C.cur, pk = Math.max(50, ...arr), pi = arr.indexOf(pk), lvl = pk * rebLevel;
    degReb = Math.min(140, degPeak + 18);
    for (let i = pi + 1; i < arr.length; i++) {
      if (arr[i] <= lvl) { degReb = i * 3.5 + 1.75; break; }
    }
  }
  if (measured && measured[10] > 0) degReb = measured[10];
  const degGate = measured ? measured[4] : gateOn ? Math.max(minA, 58) : minA;
  // Mirror sp_det_stop_target and SP_STOP_MARGIN. The margin starts at separation.
  const target = Math.max(degGate, degReb + followA);
  const predicted = (auto && A.raft) || target >= 134 ? 140 : target;
  const degStop = measured ? (measured[2] ? measured[5] : 140) : predicted;
  const saved = Math.max(0, 140 - degStop);
  const fullStroke = saved < 1;

  // Estimate tilt cycle time saved per normal layer using current tilt speeds
  const relT = a => rAng > 0 ? (a > rAng ? rAng / rS1 + (a - rAng) / rS2 : a / rS1) : a / rS2;
  const retT = a => tAng > 0 ? (a > tAng ? (a - tAng) / tS1 + tAng / tS2 : a / tS2) : a / tS1;
  const tFull = relT(140) + retT(140), tShort = relT(degStop) + retT(degStop);
  const tSaved = Math.max(0, tFull - tShort);
  const pctSaved = tFull > 0 ? Math.round((tSaved / tFull) * 100) : 0;

  const xMin = xOf(minA), xGate = xOf(degGate), xReb = xOf(degReb), xStop = xOf(degStop);
  const yReb = yOf(rebLevel);
  const pts = [];
  for (let i = 0; i <= 96; i++) {
    const deg = (i / 96) * 140;
    pts.push(`${xOf(deg).toFixed(1)},${yOf(fAt(deg)).toFixed(1)}`);
  }
  const curveD = "M" + pts.join(" L");
  const areaD = `${curveD} L${xR},${yBot} L${xL},${yBot} Z`;
  const stopCol = fullStroke ? "var(--warn)" : "var(--gfill)";
  const stopLine = fullStroke ? "url(#sp-wl)" : "url(#sp-gl)";
  const pillLbl = fullStroke ? "FULL 140°" : `RETURN ~${Math.round(degStop)}°`;
  const pillW = fullStroke ? 90 : 102;
  const pillX = Math.max(xL + 2, Math.min(xR - pillW - 2, xStop - pillW / 2));
  const snapDeg1 = Math.max(degReb, degStop - 12);
  const xSnap1 = xOf(snapDeg1);
  const hasSnap = snapOn && !fullStroke && xStop > xSnap1;
  const followEndX = Math.min(xOf(degReb + followA), hasSnap ? xSnap1 : xStop);

  const stopTrigSvg = `<line class="dg-stroke" x1="${xStop.toFixed(1)}" y1="25" x2="${xStop.toFixed(1)}" y2="${yBot}" stroke="${stopLine}" stroke-width="1.6" stroke-linecap="round"/>`
    + sgDgDot(xStop, yOf(fAt(degStop)), stopCol)
    + sgDgPill(pillX, 4, pillW, pillLbl, fullStroke ? "w" : "g");

  svg.innerHTML =
    sgDgDefs("sp", xL, yTop, plotW, plotH)
    + sgDgGrid(xL, xR, yTop, yBot)
    + `<text x="${(xL - 6)}" y="${(yTop + 7)}" text-anchor="end" fill="var(--muted)" font-size="9">Peak</text>`
    + `<text x="${(xL - 6)}" y="${(yBot + 3)}" text-anchor="end" fill="var(--muted)" font-size="9">0g</text>`
    + `<text x="${xL}" y="${(yBot + 15)}" fill="var(--muted)" font-size="9">0°</text>`
    + `<text x="${((xL + xR) / 2).toFixed(1)}" y="193" text-anchor="middle" fill="var(--muted)" font-size="9">Vat tilt angle →</text>`
    // Part 1: Min angle + Geometry gate guard zone
    + `<g class="dg-p" data-p="1">`
    + `<rect class="dg-zone" clip-path="url(#sp-clip)" x="${xL}" y="${yTop}" width="${Math.max(4, xMin - xL).toFixed(1)}" height="${plotH}" fill="url(#sp-b)" opacity=".18"/>`
    + `<line class="dg-stroke" x1="${xMin.toFixed(1)}" y1="${yTop}" x2="${xMin.toFixed(1)}" y2="${yBot}" stroke="var(--cblue)" stroke-width="1.2" stroke-dasharray="3 3" opacity=".82"/>`
    + (gateOn && xGate > xMin + 4
      ? `<rect class="dg-zone" clip-path="url(#sp-clip)" x="${xMin.toFixed(1)}" y="${yTop}" width="${(xGate - xMin).toFixed(1)}" height="${plotH}" fill="url(#sp-bl)" opacity=".12"/>`
        + `<line x1="${xGate.toFixed(1)}" y1="${yTop}" x2="${xGate.toFixed(1)}" y2="${yBot}" stroke="var(--lotagtxt)" stroke-width="1" stroke-dasharray="2 3" opacity=".7"/>`
        + `<text x="${(xL + 8)}" y="${(yTop + 13)}" fill="var(--lotagtxt)" font-size="8.6" font-weight="600" opacity=".88">Back-plate gate ON</text>`
      : `<text x="${(xL + 8)}" y="${(yTop + 13)}" fill="${gateOn ? "var(--lotagtxt)" : "var(--muted)"}" font-size="8.6" font-weight="${gateOn ? "600" : "400"}" opacity="${gateOn ? ".88" : ".6"}">Back-plate gate ${gateOn ? "ON" : "OFF"}</text>`)
    + `<text x="${Math.min(xR - 58, Math.max(xL + 22, xMin)).toFixed(1)}" y="${(yBot + 15)}" text-anchor="middle" fill="var(--cblue)" font-size="9.5" font-weight="600">Min ${minA.toFixed(0)}°</text>`
    + `</g>`
    // Part 2: Peel rebound + follow-through (+ labeled snap-off without overlapping muddy tint)
    + `<g class="dg-p" data-p="2">`
    + (followA > 0 && followEndX > xReb ? `<rect class="dg-zone" clip-path="url(#sp-clip)" x="${xReb.toFixed(1)}" y="${yTop}" width="${Math.max(2, followEndX - xReb).toFixed(1)}" height="${plotH}" fill="url(#sp-g)" opacity=".24"/>` : "")
    + (hasSnap ? `<rect class="dg-zone" clip-path="url(#sp-clip)" x="${xSnap1.toFixed(1)}" y="${yTop}" width="${Math.max(3, xStop - xSnap1).toFixed(1)}" height="${plotH}" fill="url(#sp-w)" opacity=".24"/>`
      + `<text x="${((xSnap1 + xStop) / 2).toFixed(1)}" y="${(yTop + 14)}" text-anchor="middle" fill="var(--warn)" font-size="8.6" font-weight="600">Snap</text>` : "")
    + `<line class="dg-stroke" x1="${xL}" y1="${yReb.toFixed(1)}" x2="${xStop.toFixed(1)}" y2="${yReb.toFixed(1)}" stroke="var(--gfill)" stroke-width="1.2" stroke-dasharray="4 3" opacity=".82"/>`
    + sgDgDot(xReb, yReb, "var(--gfill)")
    + `<text x="${(xL - 6)}" y="${(yReb + 3).toFixed(1)}" text-anchor="end" fill="var(--gtxt)" font-size="9" font-weight="600">-${rebPct.toFixed(0)}%</text>`
    + (!fullStroke ? stopTrigSvg : "")
    + `</g>`
    // Part 3: Early return / saved travel & time vs stock 140°
    + `<g class="dg-p" data-p="3">`
    + (!fullStroke ? `<rect class="dg-zone" clip-path="url(#sp-clip)" x="${xStop.toFixed(1)}" y="${yTop}" width="${Math.max(2, xR - xStop).toFixed(1)}" height="${plotH}" fill="url(#sp-g)" opacity=".12"/>` : "")
    + `<line class="dg-stroke" x1="${xR}" y1="${yTop}" x2="${xR}" y2="${yBot}" stroke="var(--warn)" stroke-width="1.35" stroke-dasharray="4 3" opacity=".85"/>`
    + (saved >= 16 ? `<text x="${((xStop + xR) / 2).toFixed(1)}" y="${(yTop + 26)}" text-anchor="middle" fill="var(--gtxt)" font-size="9.6" font-weight="600">Saved ~${Math.round(saved)}°</text>`
      + `<text x="${((xStop + xR) / 2).toFixed(1)}" y="${(yTop + 39)}" text-anchor="middle" fill="var(--muted)" font-size="8.8">~${tSaved.toFixed(1)} s/layer (−${pctSaved}%)</text>` : "")
    + `<text x="${xR}" y="${(yBot + 15)}" text-anchor="end" fill="var(--warn)" font-size="9.5" font-weight="600">Stock 140°</text>`
    + (fullStroke ? stopTrigSvg : "")
    + `</g>`
    // Peel force curve (always crisp foreground)
    + sgDgCurve(curveD, areaD, "sp");

  if ($("spdiagsub")) {
    const el = $("spdiagsub");
    el.textContent = fullStroke
      ? "Full 140° stroke · no angle saved"
      : `Stops ~${Math.round(degStop)}° · saves ~${tSaved.toFixed(1)} s/layer (−${pctSaved}%)`;
    el.className = "dlpill" + (fullStroke ? " red" : "");
  }
  if ($("spsteps")) {
    const snapTxt = hasSnap ? " with an optional final speed boost" : "";
    const gateTxt = gateOn ? "back-plate guard ON" : "back-plate guard OFF";
    $("spsteps").innerHTML =
      `<div class="dw-step" data-hl="1"><div class="dw-step-h"><i style="background:var(--cblue)"></i>1. Minimum tilt (${minA.toFixed(0)}°)</div><small>Never turns back earlier · ${gateTxt}.</small></div>`
      + `<div class="dw-step" data-hl="2"><div class="dw-step-h"><i style="background:var(--gfill)"></i>2. Peel + margin (-${rebPct.toFixed(0)}% +${followA.toFixed(0)}°)</div><small>Waits for force to drop, adds safety margin${snapTxt}.</small></div>`
      + `<div class="dw-step" data-hl="3"><div class="dw-step-h"><i style="background:var(--warn)"></i>3. Early return (vs 140°)</div><small>${fullStroke ? "Tilts the full factory 140°." : `Skips ~${Math.round(saved)}° (~${tSaved.toFixed(1)} s saved per layer).`}</small></div>`;
  }
}
$("spcard").addEventListener("click", e => {
  const scb = e.target.closest("#spscenseg button[data-spsc]");
  if (scb) { SPU.scen = scb.dataset.spsc; spDiagDraw(); return; }
  const b = e.target.closest("button[data-sp]");
  if (!b || b.disabled) return;
  spStep(b.dataset.sp, +b.dataset.d);
});
$("spvis").addEventListener("change", async () => {
  const P = L && L.peel; if (!P) return;
  const want = $("spvis").checked ? 1 : 0;
  spDiagDraw();
  const cur = {min: P.min, bl: P.bl, win: P.win, grad: P.grad, vis: want, snap: P.snap ? 1 : 0};
  if (await spSend(spLine(P.on, cur), want ? "Geometry gate enabled" : "Geometry gate disabled")) {
    if (SPU.d) SPU.d.vis = want;
  } else { $("spvis").checked = !want; spDiagDraw(); }
});
$("spauto").addEventListener("change", async () => {
  const P = L && L.peel; if (!P) return;
  const want = $("spauto").checked ? 1 : 0;
  if (!await spSend(`peel auto ${want}`, want ? "Tilt angle follows the part size" : "Tilt angle uses Minimum tilt only")) $("spauto").checked = !want;
});
$("spsnap").addEventListener("change", async () => {
  const P = L && L.peel; if (!P) return;
  const want = $("spsnap").checked ? 1 : 0;
  spDiagDraw();
  const cur = {min: P.min, bl: P.bl, win: P.win, grad: P.grad, vis: P.vis ? 1 : 0, snap: want};
  if (await spSend(spLine(P.on, cur), want ? "Snap-off finish enabled" : "Snap-off finish disabled")) {
    if (SPU.d) SPU.d.snap = want;
  } else { $("spsnap").checked = !want; spDiagDraw(); }
});
for (const k of ["min", "win", "grad"]) {
  $("sp" + k).addEventListener("input", () => spDiagDraw());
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
  if ($("ffx")) $("ffx").hidden = !F;
  if ($("fxpill")) {
    $("fxpill").hidden = !F;
    if (F) { $("fxpill").textContent = "FLEX PLATE " + ["OFF", "ON", "CUSTOM"][F.st]; $("fxpill").className = "dlpill" + FXPILL[F.st][1]; }
  }
  if (!F) return;
  if ($("fxpill2")) {
    $("fxpill2").textContent = "CUSTOM";
    $("fxpill2").className = "dlpill" + FXPILL[F.st][1];
    $("fxpill2").hidden = F.st !== 2;
  }
  const ok = fxIdle() && !FX.busy;
  if ($("fxsw")) { $("fxsw").checked = F.st === 1; $("fxsw").disabled = !ok; }
  if (typeof window.sgSetTip === "function") window.sgSetTip("fxsw", "Flex Plate Compensation", ok ? "Applies or reverts the +3.0 mm Flex Plate machine parameter offsets (creates an automatic backup first)." : "Only while the printer is idle.");
  if ($("fxbusy")) $("fxbusy").hidden = fxIdle();
  if ($("fxcustom")) $("fxcustom").hidden = F.st !== 2;
  if ($("fxoff")) $("fxoff").disabled = !ok;
  if ($("fxon")) $("fxon").disabled = !ok;
  const stale = F.axz >= 0 && Math.abs(F.axz - F.v[0]) > 0.01;
  if ($("fxaxis")) {
    $("fxaxis").hidden = !stale;
    if (stale) $("fxaxis").textContent = `The Z axis still holds its lower limit ${F.axz.toFixed(2)} mm (the setting is ${F.v[0].toFixed(2)} mm): it is refreshed at the next start of the printer, or when the switch is used.`;
  }
}
async function fxApply(on) {
  const F = L && L.flex; if (!F || FX.busy) return;
  const ok = await ask(on ? {title: "Turn on Flex Plate compensation?", ok: "Turn on",
      body: `This writes the factory values plus 3.0 mm: the Z zero position goes to <b>3.0</b> and the volume compensation to <b>204.7 ml</b>. No speed changes. The values of this printer (zero ${F.v[0].toFixed(1)} mm …) are replaced.`,
      checks: ["The flex plate is mounted", "The printer is idle"]}
    : {title: "Turn off Flex Plate compensation?", ok: "Turn off", danger: true,
      body: `This writes the factory values: the Z zero position goes to <b>0.0</b> and the volume compensation to <b>100.0 ml</b>. No speed changes.` +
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

// ---- Elephant Foot Compensation (Calibration Zone sub-tab #efccard) ----
const EFC = { open: false, dirty: false, busy: false, mode: 0, taper: 0, laymode: 0, view: "tune", svgKey: "", calSvgKey: "" };

function efcSetVal(el, val) {
  if (el && document.activeElement !== el && el.value !== val) el.value = val;
}

function efcSetView(view) {
  EFC.view = view === "cal" ? "cal" : "tune";
  if ($("efctune")) $("efctune").hidden = EFC.view !== "tune";
  if ($("efccalbox")) $("efccalbox").hidden = EFC.view !== "cal";
  const bar = $("efcviewbar");
  if (bar) {
    for (const b of bar.querySelectorAll("button[data-ev]")) {
      const on = b.dataset.ev === EFC.view;
      b.classList.toggle("on", on);
      b.setAttribute("aria-selected", on ? "true" : "false");
    }
  }
  if (EFC.view === "cal") efcRenderCalSvg();
  else efcRenderSvg();
}

function efcTimes() {
  if (typeof window.efcResolveCalParams === "function") return window.efcResolveCalParams();
  return {lhUm: 50, botExpo: 25, normExpo: 2.5, botN: 4, transN: 6, rpName: "", fromProfile: false};
}

function efcRenderSvg() {
  const svg = $("efcdiag");
  if (!svg) return;
  const insetMm = Math.max(0, Math.min(1, parseDec($("efcinset") && $("efcinset").value) || 0));
  const edgePct = Math.max(50, Math.min(150, Math.round(parseDec($("efcedge") && $("efcedge").value) || 100)));
  const dimPct = Math.max(10, Math.min(90, Math.round(parseDec($("efcdim") && $("efcdim").value) || 40)));
  const layN = EFC.laymode === 1 ? Math.max(1, Math.min(30, Math.round(parseDec($("efclay") && $("efclay").value) || 8))) : 0;
  const rp = efcTimes();
  const tBot = rp.botExpo > 0 ? rp.botExpo : 25;
  const tNorm = rp.normExpo > 0 ? rp.normExpo : 2.5;
  const t2 = tNorm * edgePct / 100;
  const t1 = Math.max(0, tBot - t2);
  const tCore = t1 + t2;
  const fT = v => (+v.toFixed(2)).toString();
  const rpTag = rp.fromProfile ? (rp.rpName.length > 22 ? rp.rpName.slice(0, 21) + "…" : rp.rpName) : "";
  const key = `${EFC.mode}|${insetMm.toFixed(2)}|${edgePct}|${dimPct}|${EFC.taper}|${layN}|${fT(tBot)}|${fT(tNorm)}|${rp.fromProfile ? 1 : 0}|${rpTag}`;
  if (key === EFC.svgKey) return;
  EFC.svgKey = key;

  const modeTags = ["2-Stage · Core + Edge", "Erosion · 1-Stage Shrink", "Edge Dim · Grayscale Border"];
  const taperNames = ["Auto fade", "Linear fade", "Flat"];
  if ($("efcvtag")) $("efcvtag").textContent = modeTags[EFC.mode] || modeTags[0];
  if ($("efcvbadge")) {
    const extra = EFC.mode === 0 ? `${fT(t1)} + ${fT(t2)} s` : EFC.mode === 2 ? `Gray ${dimPct}%` : taperNames[EFC.taper || 0];
    $("efcvbadge").textContent = `Inset ${insetMm.toFixed(2)} mm · ${extra}`;
  }
  if ($("efcguide")) {
    $("efcguide").innerHTML = EFC.mode === 0
      ? "<b>About 2-Stage (Recommended)</b>Splits each bottom layer into two passes: the inner core cures first while the outer border stays dark, then the full layer flashes at normal exposure time. Strong center adhesion with crisp, flush outer walls."
      : EFC.mode === 1
        ? "<b>About Erosion</b>Trims the outer contour before bottom exposure and fades back to full size over transition layers. Works in a single pass, though very thin walls or tiny supports on Layer 1 may become thinner."
        : "<b>About Edge Dimming</b>Dims LCD brightness along the outer border during a single bottom exposure so the rim cures less than the center. Keeps full bed contact and thin details intact — start around 30–60%.";
  }

  // Scaled visual border thickness (0 or 7..24 px) inside equal 152 px nominal walls
  const bw = insetMm <= 0.005 ? 0 : Math.max(7, Math.min(24, Math.round(6 + insetMm * 18)));
  const bvy = Math.min(bw, 17);
  const layLbl = layN > 0 ? `First ${layN} layers` : "Bottom + transition";
  const srcNote = rp.fromProfile ? `${esc(rpTag)} · ${fT(tBot)}s / ${fT(tNorm)}s` : `Example · ${fT(tBot)}s / ${fT(tNorm)}s`;

  const dimTop = (0.35 + (dimPct / 100) * 0.65).toFixed(2);
  const dimBot = (0.12 + (dimPct / 100) * 0.22).toFixed(2);
  const defs = `<defs>` +
    `<linearGradient id="ef-surf" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--fill1)" stop-opacity=".95"/><stop offset="100%" stop-color="var(--card2)" stop-opacity=".65"/></linearGradient>` +
    `<linearGradient id="ef-bad" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--bad)" stop-opacity=".95"/><stop offset="100%" stop-color="var(--bad)" stop-opacity=".35"/></linearGradient>` +
    `<linearGradient id="ef-g" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--gfill)" stop-opacity=".95"/><stop offset="100%" stop-color="var(--gfill)" stop-opacity=".32"/></linearGradient>` +
    `<linearGradient id="ef-b" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--cblue)" stop-opacity=".95"/><stop offset="100%" stop-color="var(--cblue)" stop-opacity=".32"/></linearGradient>` +
    `<linearGradient id="ef-a" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--warn)" stop-opacity=".90"/><stop offset="100%" stop-color="var(--warn)" stop-opacity=".28"/></linearGradient>` +
    `<linearGradient id="ef-p" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--pu)" stop-opacity="${dimTop}"/><stop offset="100%" stop-color="var(--pu)" stop-opacity="${dimBot}"/></linearGradient>` +
    `</defs>`;

  let rightCross = "", bottomSec = "", stepsHtml = "", maskTitle = `SINGLE-PASS EXPOSURE · ${fT(tBot)} S`;
  if (EFC.mode === 0) {
    maskTitle = `BOTTOM LAYER TIMELINE · ${fT(tCore)} S TOTAL`;
    const mW = 96, mH = 44, mbw = insetMm <= 0.005 ? 0 : Math.max(5, Math.min(14, Math.round(4 + insetMm * 10)));
    const mbvy = Math.min(mbw, 11);
    const barX = 24, barW = 572, barY = 256, barH = 26, gap = 4;
    const frac1 = tCore > 0 ? Math.max(0.30, Math.min(0.73, t1 / tCore)) : 0.72;
    const w1 = Math.round((barW - gap) * frac1), w2 = barW - gap - w1;
    const x2 = barX + w1 + gap;
    const c1 = barX + w1 / 2, c2 = x2 + w2 / 2;
    const m1X = Math.round(c1 - mW / 2), m2X = Math.round(c2 - mW / 2), mY = 200;
    const arrMid = Math.round((m1X + mW + m2X) / 2);
    const splitX = barX + w1 + gap / 2;
    const splitLblX = Math.max(120, Math.min(480, Math.round(splitX)));
    const s1BarTxt = w1 >= 220 ? `Stage 1 · Core only · ${fT(t1)} s` : `Stage 1 · ${fT(t1)} s`;

    rightCross =
      `<g class="dg-p" data-p="1 2">` +
        `<rect class="dg-zone" x="${389 + bw}" y="90" width="${152 - bw * 2}" height="42" fill="url(#ef-g)" opacity=".28"/>` +
        `<rect class="dg-stroke" x="${389 + bw}" y="90" width="${152 - bw * 2}" height="42" fill="none" stroke="var(--gfill)" stroke-width="1.6"/>` +
        `<text x="465" y="109" text-anchor="middle" fill="var(--gtxt)" font-size="11" font-weight="700" font-family="var(--font-sans)">Core</text>` +
        `<text x="465" y="123" text-anchor="middle" fill="var(--ink2)" font-size="9.5" font-family="var(--font-mono)">${fT(tCore)} s</text>` +
      `</g>` +
      `<g class="dg-p" data-p="2">` +
        (bw > 0
          ? `<rect class="dg-zone" x="389" y="90" width="${bw}" height="42" fill="url(#ef-b)" opacity=".30"/>` +
            `<rect class="dg-stroke" x="389" y="90" width="${bw}" height="42" fill="none" stroke="var(--cblue)" stroke-width="1.5"/>` +
            `<rect class="dg-zone" x="${541 - bw}" y="90" width="${bw}" height="42" fill="url(#ef-b)" opacity=".30"/>` +
            `<rect class="dg-stroke" x="${541 - bw}" y="90" width="${bw}" height="42" fill="none" stroke="var(--cblue)" stroke-width="1.5"/>`
          : "") +
        `<text x="465" y="152" text-anchor="middle" fill="var(--cblue)" font-size="10.5" font-weight="600" font-family="var(--font-mono)">Edge (${insetMm.toFixed(2)} mm): ${fT(t2)} s · Core: ${fT(tCore)} s</text>` +
      `</g>`;

    bottomSec =
      // Stage 1: mini LCD mask + proportional green timeline bar
      `<g class="dg-p" data-p="1">` +
        `<rect x="${m1X}" y="${mY}" width="${mW}" height="${mH}" rx="7" fill="none" stroke="var(--bd3)" stroke-width="1.2" stroke-dasharray="3 2" opacity=".8"/>` +
        `<rect class="dg-zone" x="${m1X + mbw}" y="${mY + mbvy}" width="${mW - mbw * 2}" height="${mH - mbvy * 2}" rx="4" fill="url(#ef-g)" opacity=".32"/>` +
        `<rect class="dg-stroke" x="${m1X + mbw}" y="${mY + mbvy}" width="${mW - mbw * 2}" height="${mH - mbvy * 2}" rx="4" fill="none" stroke="var(--gfill)" stroke-width="1.6"/>` +
        `<text x="${c1.toFixed(1)}" y="${mY + 26}" text-anchor="middle" fill="var(--gtxt)" font-size="10" font-weight="700" font-family="var(--font-sans)">Core only</text>` +
        `<line x1="${c1.toFixed(1)}" y1="${mY + mH + 2}" x2="${c1.toFixed(1)}" y2="${barY - 2}" stroke="var(--gfill)" stroke-width="1" stroke-dasharray="2 2" opacity=".45"/>` +
        `<rect class="dg-zone" x="${barX}" y="${barY}" width="${w1}" height="${barH}" rx="6" fill="url(#ef-g)" opacity=".28"/>` +
        `<rect class="dg-stroke" x="${barX}" y="${barY}" width="${w1}" height="${barH}" rx="6" fill="none" stroke="var(--gfill)" stroke-width="1.5"/>` +
        `<text x="${c1.toFixed(1)}" y="${barY + 17}" text-anchor="middle" fill="var(--gtxt)" font-size="10.5" font-weight="600" font-family="var(--font-mono)">${s1BarTxt}</text>` +
      `</g>` +
      // Arrow between masks
      `<path d="M${arrMid - 14} ${mY + 22} H${arrMid + 12} M${arrMid + 7} ${mY + 17} L${arrMid + 13} ${mY + 22} L${arrMid + 7} ${mY + 27}" stroke="var(--muted)" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"/>` +
      // Stage 2: mini LCD mask + proportional blue timeline bar
      `<g class="dg-p" data-p="2">` +
        `<rect class="dg-zone" x="${m2X}" y="${mY}" width="${mW}" height="${mH}" rx="7" fill="url(#ef-b)" opacity=".32"/>` +
        `<rect class="dg-stroke" x="${m2X}" y="${mY}" width="${mW}" height="${mH}" rx="7" fill="none" stroke="var(--cblue)" stroke-width="1.6"/>` +
        `<rect x="${m2X + mbw}" y="${mY + mbvy}" width="${mW - mbw * 2}" height="${mH - mbvy * 2}" rx="4" fill="none" stroke="var(--cblue)" stroke-width="1" stroke-dasharray="2 2" opacity=".55"/>` +
        `<text x="${c2.toFixed(1)}" y="${mY + 26}" text-anchor="middle" fill="var(--cblue)" font-size="10" font-weight="700" font-family="var(--font-sans)">Full layer</text>` +
        `<line x1="${c2.toFixed(1)}" y1="${mY + mH + 2}" x2="${c2.toFixed(1)}" y2="${barY - 2}" stroke="var(--cblue)" stroke-width="1" stroke-dasharray="2 2" opacity=".45"/>` +
        `<rect class="dg-zone" x="${x2}" y="${barY}" width="${w2}" height="${barH}" rx="6" fill="url(#ef-b)" opacity=".30"/>` +
        `<rect class="dg-stroke" x="${x2}" y="${barY}" width="${w2}" height="${barH}" rx="6" fill="none" stroke="var(--cblue)" stroke-width="1.5"/>` +
        `<text x="${c2.toFixed(1)}" y="${barY + 17}" text-anchor="middle" fill="var(--cblue)" font-size="10.5" font-weight="600" font-family="var(--font-mono)">Stage 2 · ${fT(t2)} s</text>` +
      `</g>` +
      // Timeline ticks
      `<text x="${barX}" y="297" fill="var(--muted)" font-size="9.5" font-family="var(--font-mono)">0 s</text>` +
      `<text x="${splitLblX}" y="297" text-anchor="middle" fill="var(--ink2)" font-size="9.5" font-family="var(--font-mono)">${fT(t1)} s · swap to full layer</text>` +
      `<g class="dg-p" data-p="3">` +
        `<text x="${barX + barW}" y="297" text-anchor="end" fill="var(--gtxt)" font-size="9.5" font-weight="700" font-family="var(--font-mono)">${fT(tCore)} s</text>` +
      `</g>`;

    stepsHtml =
      `<div class="dw-step" data-hl="1"><div class="dw-step-h"><i class="g"></i>1. Stage 1 · Core only (${fT(t1)} s)</div><small>Inner core cures first (${fT(tBot)} − ${fT(t2)} s) while the ${insetMm.toFixed(2)} mm edge stays dark.</small></div>` +
      `<div class="dw-step" data-hl="2"><div class="dw-step-h"><i class="b"></i>2. Stage 2 · Full layer (${fT(t2)} s)</div><small>Full image flashes at ${edgePct}% normal time to finish the core and cure the edge.</small></div>` +
      `<div class="dw-step" data-hl="3"><div class="dw-step-h"><i></i>3. Flush wall (${fT(tCore)} s / ${fT(t2)} s)</div><small>Core gets full ${fT(tCore)} s grip, edge gets ${fT(t2)} s only · ${layLbl.toLowerCase()}.</small></div>`;
  } else if (EFC.mode === 1) {
    const tTop = EFC.taper === 2 ? bw : Math.round(bw * 0.42);
    rightCross =
      `<g class="dg-p" data-p="1">` +
        (bw > 0
          ? `<rect class="dg-zone" x="389" y="90" width="${bw}" height="42" fill="url(#ef-a)" opacity=".26"/>` +
            `<rect class="dg-stroke" x="389" y="90" width="${bw}" height="42" fill="none" stroke="var(--warn)" stroke-width="1.4" stroke-dasharray="3 2"/>` +
            `<rect class="dg-zone" x="${541 - bw}" y="90" width="${bw}" height="42" fill="url(#ef-a)" opacity=".26"/>` +
            `<rect class="dg-stroke" x="${541 - bw}" y="90" width="${bw}" height="42" fill="none" stroke="var(--warn)" stroke-width="1.4" stroke-dasharray="3 2"/>`
          : "") +
        `<text x="465" y="152" text-anchor="middle" fill="var(--ambertxt)" font-size="10.5" font-weight="600" font-family="var(--font-mono)">Trimmed ${insetMm.toFixed(2)} mm · ${taperNames[EFC.taper || 0]}</text>` +
      `</g>` +
      `<g class="dg-p" data-p="2">` +
        `<polygon class="dg-zone" points="${389 + tTop},90 ${541 - tTop},90 ${541 - bw},132 ${389 + bw},132" fill="url(#ef-g)" opacity=".28"/>` +
        `<polygon class="dg-stroke" points="${389 + tTop},90 ${541 - tTop},90 ${541 - bw},132 ${389 + bw},132" fill="none" stroke="var(--gfill)" stroke-width="1.6"/>` +
        `<text x="465" y="109" text-anchor="middle" fill="var(--gtxt)" font-size="11" font-weight="700" font-family="var(--font-sans)">Core</text>` +
        `<text x="465" y="123" text-anchor="middle" fill="var(--ink2)" font-size="9.5" font-family="var(--font-mono)">${fT(tBot)} s</text>` +
      `</g>`;

    bottomSec =
      `<g class="dg-p" data-p="1">` +
        `<rect class="dg-zone" x="24" y="206" width="160" height="62" rx="9" fill="url(#ef-a)" opacity=".26"/>` +
        `<rect class="dg-stroke" x="24" y="206" width="160" height="62" rx="9" fill="none" stroke="var(--warn)" stroke-width="1.5" stroke-dasharray="5 3"/>` +
        `<text x="104" y="286" text-anchor="middle" fill="var(--ambertxt)" font-size="9.5" font-family="var(--font-mono)">${insetMm.toFixed(2)} mm blanked</text>` +
      `</g>` +
      `<g class="dg-p" data-p="2">` +
        `<rect x="${24 + bw}" y="${206 + bvy}" width="${160 - bw * 2}" height="${62 - bvy * 2}" rx="5" fill="var(--canvas-bg)"/>` +
        `<rect class="dg-zone" x="${24 + bw}" y="${206 + bvy}" width="${160 - bw * 2}" height="${62 - bvy * 2}" rx="5" fill="url(#ef-g)" opacity=".30"/>` +
        `<rect class="dg-stroke" x="${24 + bw}" y="${206 + bvy}" width="${160 - bw * 2}" height="${62 - bvy * 2}" rx="5" fill="none" stroke="var(--gfill)" stroke-width="1.6"/>` +
        `<text x="104" y="241" text-anchor="middle" fill="var(--gtxt)" font-size="11" font-weight="700" font-family="var(--font-sans)">Core</text>` +
        `<rect class="dg-zone" x="216" y="224" width="380" height="28" rx="6" fill="url(#ef-g)" opacity=".28"/>` +
        `<rect class="dg-stroke" x="216" y="224" width="380" height="28" rx="6" fill="none" stroke="var(--gfill)" stroke-width="1.5"/>` +
        `<text x="406" y="242" text-anchor="middle" fill="var(--gtxt)" font-size="10.5" font-weight="600" font-family="var(--font-mono)">Single pass · Shrunken core · ${fT(tBot)} s</text>` +
      `</g>` +
      `<text x="216" y="269" fill="var(--muted)" font-size="9.5" font-family="var(--font-mono)">0 s</text>` +
      `<text x="406" y="269" text-anchor="middle" fill="var(--ink2)" font-size="9.5" font-family="var(--font-mono)">${taperNames[EFC.taper || 0]} · ${layLbl}</text>` +
      `<g class="dg-p" data-p="3">` +
        `<text x="596" y="269" text-anchor="end" fill="var(--gtxt)" font-size="9.5" font-weight="700" font-family="var(--font-mono)">${fT(tBot)} s</text>` +
      `</g>`;

    stepsHtml =
      `<div class="dw-step" data-hl="1"><div class="dw-step-h"><i class="w"></i>1. Trimmed edge (${insetMm.toFixed(2)} mm)</div><small>Blanks the outer rim so bottom light bleed lands right on the true wall.</small></div>` +
      `<div class="dw-step" data-hl="2"><div class="dw-step-h"><i class="g"></i>2. Single-pass core (${fT(tBot)} s)</div><small>Exposes the shrunken core in one pass — no mid-layer LCD swap.</small></div>` +
      `<div class="dw-step" data-hl="3"><div class="dw-step-h"><i></i>3. ${layLbl} · ${taperNames[EFC.taper || 0]}</div><small>Fades inset back to 0 mm smoothly across transition layers.</small></div>`;
  } else {
    const op = (0.35 + (dimPct / 100) * 0.65).toFixed(2);
    rightCross =
      `<g class="dg-p" data-p="1">` +
        (bw > 0
          ? `<rect class="dg-zone" x="389" y="90" width="${bw}" height="42" fill="url(#ef-p)" opacity=".28"/>` +
            `<rect class="dg-stroke" x="389" y="90" width="${bw}" height="42" fill="none" stroke="var(--pu)" stroke-width="1.5" opacity="${op}"/>` +
            `<rect class="dg-zone" x="${541 - bw}" y="90" width="${bw}" height="42" fill="url(#ef-p)" opacity=".28"/>` +
            `<rect class="dg-stroke" x="${541 - bw}" y="90" width="${bw}" height="42" fill="none" stroke="var(--pu)" stroke-width="1.5" opacity="${op}"/>`
          : "") +
        `<text x="465" y="152" text-anchor="middle" fill="var(--pu)" font-size="10.5" font-weight="600" font-family="var(--font-mono)">Border ${insetMm.toFixed(2)} mm @ ${dimPct}% gray</text>` +
      `</g>` +
      `<g class="dg-p" data-p="2">` +
        `<rect class="dg-zone" x="${389 + bw}" y="90" width="${152 - bw * 2}" height="42" fill="url(#ef-g)" opacity=".28"/>` +
        `<rect class="dg-stroke" x="${389 + bw}" y="90" width="${152 - bw * 2}" height="42" fill="none" stroke="var(--gfill)" stroke-width="1.6"/>` +
        `<text x="465" y="109" text-anchor="middle" fill="var(--gtxt)" font-size="11" font-weight="700" font-family="var(--font-sans)">Core 100%</text>` +
        `<text x="465" y="123" text-anchor="middle" fill="var(--ink2)" font-size="9.5" font-family="var(--font-mono)">${fT(tBot)} s</text>` +
      `</g>`;

    bottomSec =
      `<g class="dg-p" data-p="1">` +
        `<rect class="dg-zone" x="24" y="206" width="160" height="62" rx="9" fill="url(#ef-p)" opacity=".28"/>` +
        `<rect class="dg-stroke" x="24" y="206" width="160" height="62" rx="9" fill="none" stroke="var(--pu)" stroke-width="1.6" opacity="${op}"/>` +
        `<text x="104" y="286" text-anchor="middle" fill="var(--pu)" font-size="9.5" font-family="var(--font-mono)">${insetMm.toFixed(2)} mm @ ${dimPct}% gray</text>` +
      `</g>` +
      `<g class="dg-p" data-p="2">` +
        `<rect x="${24 + bw}" y="${206 + bvy}" width="${160 - bw * 2}" height="${62 - bvy * 2}" rx="5" fill="var(--canvas-bg)"/>` +
        `<rect class="dg-zone" x="${24 + bw}" y="${206 + bvy}" width="${160 - bw * 2}" height="${62 - bvy * 2}" rx="5" fill="url(#ef-g)" opacity=".30"/>` +
        `<rect class="dg-stroke" x="${24 + bw}" y="${206 + bvy}" width="${160 - bw * 2}" height="${62 - bvy * 2}" rx="5" fill="none" stroke="var(--gfill)" stroke-width="1.6"/>` +
        `<text x="104" y="241" text-anchor="middle" fill="var(--gtxt)" font-size="11" font-weight="700" font-family="var(--font-sans)">Core</text>` +
        `<rect class="dg-zone" x="216" y="224" width="380" height="28" rx="6" fill="url(#ef-g)" opacity=".28"/>` +
        `<rect class="dg-stroke" x="216" y="224" width="380" height="28" rx="6" fill="none" stroke="var(--gfill)" stroke-width="1.5"/>` +
        `<text x="406" y="242" text-anchor="middle" fill="var(--gtxt)" font-size="10.5" font-weight="600" font-family="var(--font-mono)">Single pass · Core 100% / Edge ${dimPct}% · ${fT(tBot)} s</text>` +
      `</g>` +
      `<text x="216" y="269" fill="var(--muted)" font-size="9.5" font-family="var(--font-mono)">0 s</text>` +
      `<text x="406" y="269" text-anchor="middle" fill="var(--ink2)" font-size="9.5" font-family="var(--font-mono)">${taperNames[EFC.taper || 0]} · ${layLbl}</text>` +
      `<g class="dg-p" data-p="3">` +
        `<text x="596" y="269" text-anchor="end" fill="var(--gtxt)" font-size="9.5" font-weight="700" font-family="var(--font-mono)">${fT(tBot)} s</text>` +
      `</g>`;

    stepsHtml =
      `<div class="dw-step" data-hl="1"><div class="dw-step-h"><i class="p"></i>1. Dimmed edge (${dimPct}% gray)</div><small>Lowers UV brightness on the ${insetMm.toFixed(2)} mm border during the ${fT(tBot)} s flash.</small></div>` +
      `<div class="dw-step" data-hl="2"><div class="dw-step-h"><i class="g"></i>2. Full-power core (${fT(tBot)} s)</div><small>Center stays at 100% UV for full bed grip and thin details.</small></div>` +
      `<div class="dw-step" data-hl="3"><div class="dw-step-h"><i></i>3. ${layLbl} · ${taperNames[EFC.taper || 0]}</div><small>Single pass fading smoothly back to 100% on normal layers.</small></div>`;
  }

  svg.innerHTML = defs +
    // Subtle center divider & horizontal section divider
    `<line x1="310" y1="14" x2="310" y2="158" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 4" opacity=".7"/>` +
    `<line x1="20" y1="168" x2="600" y2="168" stroke="var(--line)" stroke-width="1" opacity=".7"/>` +

    // Left: Uncompensated reference (exact same 152 px nominal width as right!)
    `<text x="155" y="24" text-anchor="middle" fill="var(--muted)" font-size="10" font-weight="700" letter-spacing="0.8" font-family="var(--font-sans)">WITHOUT COMPENSATION</text>` +
    `<line x1="79" y1="36" x2="79" y2="140" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 3" opacity=".85"/>` +
    `<line x1="231" y1="36" x2="231" y2="140" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 3" opacity=".85"/>` +
    `<rect x="79" y="38" width="152" height="52" rx="4" fill="url(#ef-surf)" stroke="var(--bd3)" stroke-width="1.3"/>` +
    `<text x="155" y="68" text-anchor="middle" fill="var(--ink2)" font-size="11.5" font-weight="500" font-family="var(--font-sans)">Normal layers</text>` +
    `<path d="M79 90 H231 L252 132 H58 Z" fill="url(#ef-bad)" opacity=".28"/>` +
    `<path d="M79 90 H231 L252 132 H58 Z" fill="none" stroke="var(--bad)" stroke-width="1.6" stroke-linejoin="round"/>` +
    `<text x="155" y="115" text-anchor="middle" fill="var(--errtxt)" font-size="11" font-weight="700" font-family="var(--font-sans)">Over-cured flare</text>` +
    `<text x="155" y="152" text-anchor="middle" fill="var(--errtxt)" font-size="10.5" font-family="var(--font-sans)">Full ${fT(tBot)} s to edge · base bulges</text>` +
    `<line x1="38" y1="133" x2="272" y2="133" stroke="var(--bd3)" stroke-width="2" stroke-linecap="round"/>` +

    // Right: Active compensation (exact same 152 px nominal width!)
    `<g class="dg-p" data-p="3">` +
      `<text x="465" y="24" text-anchor="middle" fill="var(--gtxt)" font-size="10" font-weight="700" letter-spacing="0.8" font-family="var(--font-sans)">WITH COMPENSATION</text>` +
      `<line class="dg-stroke" x1="389" y1="36" x2="389" y2="140" stroke="var(--gfill)" stroke-width="1" stroke-dasharray="3 3" opacity=".55"/>` +
      `<line class="dg-stroke" x1="541" y1="36" x2="541" y2="140" stroke="var(--gfill)" stroke-width="1" stroke-dasharray="3 3" opacity=".55"/>` +
    `</g>` +
    `<rect x="389" y="38" width="152" height="52" rx="4" fill="url(#ef-surf)" stroke="var(--bd3)" stroke-width="1.3"/>` +
    `<text x="465" y="68" text-anchor="middle" fill="var(--ink2)" font-size="11.5" font-weight="500" font-family="var(--font-sans)">Normal layers</text>` +
    rightCross +
    `<g class="dg-p" data-p="3">` +
      `<rect class="dg-stroke" x="389" y="90" width="152" height="42" fill="none" stroke="var(--accent-bar)" stroke-width="0" opacity=".9"/>` +
    `</g>` +
    `<line x1="348" y1="133" x2="582" y2="133" stroke="var(--bd3)" stroke-width="2" stroke-linecap="round"/>` +

    // Bottom: Visual exposure timeline + LCD masks (no duplicate text legend)
    `<text x="24" y="186" fill="var(--muted)" font-size="10" font-weight="700" letter-spacing="0.8" font-family="var(--font-sans)">${maskTitle}</text>` +
    `<text x="596" y="186" text-anchor="end" fill="var(--muted)" font-size="9.5" font-family="var(--font-mono)">${srcNote}</text>` +
    bottomSec;

  if ($("efcsteps")) $("efcsteps").innerHTML = stepsHtml;
}

function efcRenderCalSvg() {
  const svg = $("efccalsvg");
  if (!svg) return;
  const vals = [0, 0.1, 0.2, 0.3, 0.4, 0.5];
  document.querySelectorAll(".efccz").forEach(inp => {
    const z = +inp.dataset.z;
    const v = parseDec(inp.value);
    if (z >= 0 && z < 6 && isFinite(v)) vals[z] = Math.max(0, Math.min(1, v));
  });
  const mnames = ["2-Stage", "Erosion", "Edge Dim"];
  const key = `${EFC.mode}|${vals.map(v => v.toFixed(2)).join(",")}`;
  if (key === EFC.calSvgKey) return;
  EFC.calSvgKey = key;

  if ($("efccalbadge")) $("efccalbadge").textContent = `${mnames[EFC.mode] || "2-Stage"} · 6 × 10 mm`;

  const names = ["Rear Left", "Rear Mid", "Rear Right", "Front Left", "Front Mid", "Front Right"];
  const ringCol = EFC.mode === 0 ? "var(--cblue)" : (EFC.mode === 2 ? "var(--pu)" : "var(--warn)");
  const ringGrad = EFC.mode === 0 ? "url(#ec-b)" : (EFC.mode === 2 ? "url(#ec-p)" : "url(#ec-a)");

  const defs = `<defs>` +
    `<linearGradient id="ec-g" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--gfill)" stop-opacity=".30"/><stop offset="100%" stop-color="var(--gfill)" stop-opacity=".10"/></linearGradient>` +
    `<linearGradient id="ec-b" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--cblue)" stop-opacity=".34"/><stop offset="100%" stop-color="var(--cblue)" stop-opacity=".10"/></linearGradient>` +
    `<linearGradient id="ec-a" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--warn)" stop-opacity=".28"/><stop offset="100%" stop-color="var(--warn)" stop-opacity=".08"/></linearGradient>` +
    `<linearGradient id="ec-p" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--pu)" stop-opacity=".32"/><stop offset="100%" stop-color="var(--pu)" stop-opacity=".10"/></linearGradient>` +
    `</defs>`;

  let cells = "";
  for (let i = 0; i < 6; i++) {
    const col = i % 3, row = Math.floor(i / 3);
    const x = 36 + col * 186, y = 38 + row * 136;
    const v = vals[i];
    const bw = v <= 0.005 ? 0 : Math.max(3, Math.min(15, Math.round(3 + v * 20)));
    const cx = x + 86, cy = y + 63;
    const cubeSz = 54, half = cubeSz / 2;
    cells +=
      `<rect x="${x}" y="${y}" width="172" height="124" rx="9" fill="var(--card2)" fill-opacity=".45" stroke="var(--line)" stroke-width="1"/>` +
      `<text x="${x + 12}" y="${y + 20}" fill="var(--muted)" font-size="10.5" font-weight="700" font-family="var(--font-sans)">Z${i + 1} · ${names[i]}</text>` +
      `<rect x="${cx - half}" y="${cy - half}" width="${cubeSz}" height="${cubeSz}" rx="6" fill="${bw > 0 ? ringGrad : "url(#ec-g)"}" stroke="${bw > 0 ? ringCol : "var(--gfill)"}" stroke-width="1.7"${EFC.mode === 1 && bw > 0 ? ' stroke-dasharray="4 2"' : ""}/>` +
      (bw > 0 ? `<rect x="${cx - half + bw}" y="${cy - half + bw}" width="${cubeSz - bw * 2}" height="${cubeSz - bw * 2}" rx="3" fill="url(#ec-g)" stroke="var(--gfill)" stroke-width="1.4"/>` : "") +
      `<text x="${cx}" y="${cy + 5}" text-anchor="middle" fill="var(--ink)" font-size="13" font-weight="700" font-family="var(--font-mono)">${i + 1}</text>` +
      `<rect x="${cx - 44}" y="${y + 96}" width="88" height="21" rx="10.5" fill="var(--canvas-bg)" fill-opacity=".86" stroke="${v > 0 ? ringCol : "var(--bd2)"}" stroke-width="1.1"/>` +
      `<text x="${cx}" y="${y + 110}" text-anchor="middle" fill="${v > 0 ? ringCol : "var(--ink2)"}" font-size="11" font-weight="700" font-family="var(--font-mono)">${v.toFixed(2)} mm</text>`;
  }

  svg.innerHTML = defs +
    `<text x="310" y="18" text-anchor="middle" fill="var(--muted)" font-size="10.5" font-weight="700" letter-spacing="1.1" font-family="var(--font-sans)">BACK OF PLATE (Z COLUMN)</text>` +
    `<rect x="24" y="26" width="572" height="284" rx="13" fill="none" stroke="var(--bd3)" stroke-width="1.4" stroke-dasharray="4 3" opacity=".7"/>` +
    cells +
    `<text x="310" y="331" text-anchor="middle" fill="var(--ink2)" font-size="10.5" font-weight="700" letter-spacing="1.1" font-family="var(--font-sans)">▲ FRONT OF PRINTER (TOUCHSCREEN) ▲</text>`;
}

function efcSyncModeUi() {
  $("efcedgerow").hidden = EFC.mode !== 0;
  $("efcdimrow").hidden = EFC.mode !== 2;
  $("efctaperrow").hidden = EFC.mode === 0;
  $("efclayrow").hidden = EFC.laymode === 0;
  $("efcmode").querySelectorAll("button").forEach(b => b.classList.toggle("on", +b.dataset.m === EFC.mode));
  $("efctaper").querySelectorAll("button").forEach(b => b.classList.toggle("on", +b.dataset.t === EFC.taper));
  $("efclaymode").querySelectorAll("button").forEach(b => b.classList.toggle("on", +b.dataset.l === EFC.laymode));
  efcRenderSvg();
  efcRenderCalSvg();
}

function efcOpen(open, fromSub) {
  const card = $("efccard");
  if (!card) return;
  if (open && !fromSub) {
    if (typeof tabSet === "function") tabSet("calibration");
    if (typeof calSubSet === "function") calSubSet("efc");
    return;
  }
  EFC.open = !!open;
  if (!fromSub) card.hidden = !EFC.open;
  if (EFC.open) {
    EFC.dirty = false;
    EFC.calLayDirty = false;
    efcRender();
  }
}

function efcRender() {
  const EF = L && L.efc;
  const card = $("efccard");
  if (!card) return;
  if (!EF) {
    if (L) {
      if ($("efcstate")) $("efcstate").textContent = "Unavailable";
      if ($("efcpill")) { $("efcpill").textContent = "N/A"; $("efcpill").className = "dlpill"; }
    }
    return;
  }
  const mnames = ["2-STAGE", "EROSION", "EDGE DIM"];
  const snames = ["2-Stage (Core + Edge)", "Erosion", "Edge Dimming"];
  const tnames = ["Auto", "Linear", "Flat"];
  const rpOvr = !!(EF.rp_ovr && !EF.cal);
  const effMode = rpOvr ? (EF.rp_mode || 0) : (EF.mode || 0);
  const effInset = rpOvr ? (EF.rp_inset != null ? EF.rp_inset : 0) : (EF.inset || 0);
  const stEl = $("efcstate");
  if (stEl) stEl.textContent = !EF.on
    ? "Off · Stops the first layers from flaring out · works with any slicer"
    : EF.cal
      ? "6-zone calibration armed · turns off automatically after the test print"
      : `${snames[effMode] || "2-Stage"} · ${(effInset / 1000).toFixed(2)} mm${rpOvr ? " (Resin Profile)" : ""} · ${EF.layers > 0 ? `first ${EF.layers} layers` : "bottom & transition layers"}`;
  const pill = $("efcpill");
  if (pill) {
    pill.textContent = !EF.on ? "OFF" : EF.cal ? "CAL 6-ZONE" : `${mnames[effMode] || "2-STAGE"} ${(effInset / 1000).toFixed(2)}mm`;
    pill.className = "dlpill" + (EF.on ? (EF.cal ? " red" : " on") : "");
  }
  if ($("cdot-efc")) $("cdot-efc").classList.toggle("live", !!EF.on);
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
    const cz = EF.cal && Array.isArray(EF.cz) ? EF.cz : [0, 100, 200, 300, 400, 500];
    document.querySelectorAll(".efccz").forEach(inp => {
      const z = +inp.dataset.z;
      if (cz[z] != null) efcSetVal(inp, (cz[z] / 1000).toFixed(2));
    });
    efcSyncModeUi();
  } else {
    efcRenderSvg();
  }
  const st = $("efcstat");
  if (st) {
    if (EF.layer > 0) {
      const tstr = EF.mode === 0 && EF.t2 > 0 ? ` · ${EF.t1.toFixed(1)}s + ${EF.t2.toFixed(1)}s` : "";
      st.textContent = `Last compensated: layer ${EF.layer}/${EF.nlay || "?"}${tstr} · ${EF.ms} ms`;
    } else {
      const layTxt = EF.layers > 0 ? `the first ${EF.layers} layers` : "bottom & transition layers";
      st.textContent = EF.on ? `Ready: will compensate ${layTxt} on the next print.` : "Off: prints use the original sliced layers untouched.";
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
      rpEl.textContent = `Resin Profile "${p.rpName}": ${p.lhUm} µm · Bottom ${p.botExpo.toFixed(1)}s (${p.botN}L) · Trans ${p.transN}L · Normal ${p.normExpo.toFixed(2)}s · Wait ${wStr} · UV ${p.botUvPct !== p.uvPct ? p.botUvPct + "% → " : ""}${p.uvPct}%`;
    } else {
      rpEl.className = "mxban warn";
      rpEl.textContent = `No active Resin Profile — fallback defaults will be used (${p.lhUm} µm · Bottom ${p.botExpo.toFixed(1)}s (${p.botN}L) · Trans ${p.transN}L · Normal ${p.normExpo.toFixed(2)}s · Wait ${wStr} · UV ${p.uvPct}%). Activate a Resin Profile first to avoid over-exposure.`;
    }
  }
}

async function efcSaveToProfile(act, mode, insetUm, edgePct, dimPct, taper) {
  const prof = act && RP.list.find(p => p.name === act);
  if (!prof) return false;
  const {lines, err} = rpCheck({...prof, efc: {mode, inset: insetUm, edge: edgePct, dim: dimPct, taper}}, act);
  if (err) throw new Error(err);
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
  EFC.busy = true;
  try {
    await cmd(`efc set ${EFC.mode} ${insetUm} ${edgePct} ${dimPct} ${EFC.taper} ${layers}`);
    let savedRp = "";
    const act = rpAct();
    if (act && L && L.efc && L.efc.rp_ovr) {
      if (await efcSaveToProfile(act, EFC.mode, insetUm, edgePct, dimPct, EFC.taper)) savedRp = act;
    }
    await cmd("efc cal 0");
    await cmd(on ? "efc on" : "efc off");
    EFC.dirty = false;
    toast(savedRp ? `Elephant Foot saved to "${savedRp}" (${(insetUm / 1000).toFixed(2)} mm)` : (on ? `Elephant Foot on (${(insetUm / 1000).toFixed(2)} mm)` : "Elephant Foot off"));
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
  if ($("efcclose")) $("efcclose").addEventListener("click", () => efcOpen(false));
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
  if ($("efccalpre")) $("efccalpre").addEventListener("click", e => {
    const b = e.target.closest("button[data-pre]"); if (!b) return;
    const arr = b.dataset.pre.split(",");
    document.querySelectorAll(".efccz").forEach(inp => {
      const z = +inp.dataset.z;
      if (arr[z] != null) inp.value = (+arr[z]).toFixed(2);
    });
    EFC.dirty = true;
    efcRenderCalSvg();
  });
  $("efcinsetm").addEventListener("click", () => { efcStep("efcinset", -0.02, 0, 1.0, 2); efcRenderSvg(); });
  $("efcinsetp").addEventListener("click", () => { efcStep("efcinset", 0.02, 0, 1.0, 2); efcRenderSvg(); });
  $("efcedgem").addEventListener("click", () => { efcStep("efcedge", -5, 50, 150, 0); efcRenderSvg(); });
  $("efcedgep").addEventListener("click", () => { efcStep("efcedge", 5, 50, 150, 0); efcRenderSvg(); });
  $("efcdimm").addEventListener("click", () => { efcStep("efcdim", -5, 10, 90, 0); efcRenderSvg(); });
  $("efcdimp").addEventListener("click", () => { efcStep("efcdim", 5, 10, 90, 0); efcRenderSvg(); });
  $("efclaym").addEventListener("click", () => { efcStep("efclay", -1, 1, 30, 0); efcRenderSvg(); });
  $("efclayp").addEventListener("click", () => { efcStep("efclay", 1, 1, 30, 0); efcRenderSvg(); });
  $("efccalbotm").addEventListener("click", () => { EFC.calLayDirty = true; efcStep("efccalbot", -1, 1, 20, 0); efcRender(); });
  $("efccalbotp").addEventListener("click", () => { EFC.calLayDirty = true; efcStep("efccalbot", 1, 1, 20, 0); efcRender(); });
  $("efccaltransm").addEventListener("click", () => { EFC.calLayDirty = true; efcStep("efccaltrans", -1, 0, 30, 0); efcRender(); });
  $("efccaltransp").addEventListener("click", () => { EFC.calLayDirty = true; efcStep("efccaltrans", 1, 0, 30, 0); efcRender(); });
  $("efccalbot").addEventListener("input", () => { EFC.calLayDirty = true; efcRender(); });
  $("efccaltrans").addEventListener("input", () => { EFC.calLayDirty = true; efcRender(); });
  $("efccard").addEventListener("input", () => { EFC.dirty = true; efcRenderSvg(); efcRenderCalSvg(); });
  $("efccard").addEventListener("change", () => { EFC.dirty = true; efcRenderSvg(); efcRenderCalSvg(); });
  $("efcsw").addEventListener("change", () => { efcApply(); });
  if ($("efcviewbar")) {
    $("efcviewbar").addEventListener("click", e => {
      const b = e.target.closest("button[data-ev]");
      if (b) efcSetView(b.dataset.ev);
    });
  }
  efcSetView("tune");
  efcSyncModeUi();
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
    let armedCal = false;
    try {
      if (doUpload) {
        const insetUm = Math.max(0, Math.min(1000, Math.round((parseDec($("efcinset").value) || 0) * 1000)));
        const edgePct = Math.max(50, Math.min(150, Math.round(parseDec($("efcedge").value) || 100)));
        const dimPct = Math.max(10, Math.min(90, Math.round(parseDec($("efcdim").value) || 40)));
        const layers = EFC.laymode === 1 ? Math.max(1, Math.min(30, Math.round(parseDec($("efclay").value) || 8))) : 0;
        if (prog) prog.textContent = "Arming 6-zone EFC calibration…";
        await cmd(`efc set ${EFC.mode} ${insetUm} ${edgePct} ${dimPct} ${EFC.taper} ${layers}`);
        await cmd(`efc cal 1 ${cz[0] || 0} ${cz[1] || 0} ${cz[2] || 0} ${cz[3] || 0} ${cz[4] || 0} ${cz[5] || 0}`);
        armedCal = true;
        $("efcsw").checked = true;
        EFC.dirty = false;
      }
      const fname = await window.efcGenCalibrationGOO(cz, doUpload, (_p, msg) => { if (prog) prog.textContent = msg; }, opts);
      if (doUpload) {
        let started = false, lastErr = null;
        for (let attempt = 0; attempt < 6; attempt++) {
          await new Promise(r => setTimeout(r, attempt === 0 ? 2000 : 1500));
          if (prog) prog.textContent = attempt === 0 ? `Starting ${fname}…` : `Waiting for printer ready (${attempt + 1}/6)…`;
          try {
            await sdcpAck(128, {Filename: "/local/" + fname, StartLayer: 0});
            started = true;
            break;
          } catch (e1) {
            lastErr = e1;
          }
        }
        if (!started) throw lastErr || new Error("the printer refused to start");
        if (prog) prog.textContent = `Print started: ${fname}`;
        toast(`EFC calibration print started: ${fname}`);
      } else {
        toast(`Downloaded ${fname}`);
      }
    } catch (e) {
      if (armedCal) { try { await cmd("efc cal 0"); } catch (_) {} }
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


