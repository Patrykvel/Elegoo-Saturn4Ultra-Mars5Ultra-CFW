/* live-deploy test marker (safe to remove) */
/* Dashboard hosted on the printer itself (step 8.6). Served by the app's own web server
 * (port 3030, read only), like everything it reads:
 *   - status / job / temperatures + file commands: the SDCP V3 websocket ws://<host>:3030/websocket
 *   - files: the server's directory index of /media/mmcblk0p3 (local) and /media/sd* (USB),
 *     thumbnails /media/mmcblk0p1/file_info/<stem>_<ext>.bmp, upload POST /uploadFile/upload
 *   - live force: /tmp/sgweb/live.json, written every 0.5 s by libsgtap (zero reference,
 *     k, auto-tare and job phase included), job logs in /media/mmcblk0p2/sglog/
 *   - vat heating state + temperature: live.json "heat" (sgheat.c), null if not available
 *   - dynamic wait after retract + Wait & heat: live.json "wait" (sgwait.c), null if not available
 *   - tilt profile + two-stage fix: live.json "tilt" (sgtilt.c); CPU/RAM/storage: "sys" (sgsys.c)
 * Writes (tare, auto-tare, calibration k, heating, dynamic wait) go to sgwebd.tcl on port 8080. */
// Keep bookmarks and reloads on the permanent entry point. The stock :3030
// server lists the filesystem at / and resolves /customer/mod/www/ to index.html.
if (location.port !== "3030") {
  location.replace(`http://${location.hostname}:3030/customer/mod/www/${location.hash}`);
} else if (location.pathname === "/tmp/sgweb/index.html" || location.pathname === "/customer/mod/www/index.html") {
  const url = new URL(location.href);
  url.pathname = "/customer/mod/www/";
  url.searchParams.delete("v");
  history.replaceState(history.state, "", url);
}
const $ = id => document.getElementById(id);
const parseDec = s => { const t = String(s ?? "").trim().replace(",", "."); return /^\d*(?:\.\d+)?$/.test(t) && t !== "" && t !== "." ? Number(t) : NaN; };
// AbortController-backed fetch timeout so half-open keep-alive sockets on :3030/:8080 never hang polling
function fetchT(url, opts, ms = 4000) {
  if (typeof AbortController === "undefined") return fetch(url, opts);
  const ac = new AbortController();
  const tid = setTimeout(() => ac.abort(), ms);
  return fetch(url, Object.assign({}, opts, {signal: ac.signal})).finally(() => clearTimeout(tid));
}
const HELPER = `http://${location.hostname}:8080`, LIVE = "/tmp/sgweb/live.json", LAYER_PGM = "/tmp/sgweb/layer.pgm", SGLOG = "/media/mmcblk0p2/sglog/", TLDIR = "/media/mmcblk0p3/.timelapse/";
const MANUAL_URL = "https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/manual.html";
const manualBtnHtml = (ch, topic) =>
  `<a class="qbtn" href="${MANUAL_URL}#${ch}" target="_blank" rel="noopener noreferrer" aria-label="Open User Manual: ${topic}" data-tip-t="User Manual · ${topic}" data-tip-d="Opens the online guide for this section in a new tab.">?</a>`;
// ---------- live current-layer preview (sglayer.c -> /tmp/sgweb/layer.pgm + live.json "limg") ----------
const LPV = {mode: (() => { try { return localStorage.getItem("sglpmode") || "layer"; } catch (e) { return "layer"; } })(),
             seq: 0, fetching: false, img: null, w: 640, h: 360};
function lpDrawCanvas(cv, drawBorder) {
  if (!LPV.img) return;
  const ctx = cv.getContext("2d"), W = cv.width, H = cv.height;
  ctx.fillStyle = "#000"; ctx.fillRect(0, 0, W, H);
  const iw = LPV.w, ih = LPV.h;
  const off = document.createElement("canvas"); off.width = iw; off.height = ih;
  const octx = off.getContext("2d"), id = octx.createImageData(iw, ih), d = id.data, s = LPV.img;
  for (let i = 0, j = 0; i < s.length; i++, j += 4) {
    const v = s[i];
    if (v) { d[j] = Math.min(255, v + 8); d[j + 1] = Math.min(255, v + 14); d[j + 2] = 255; d[j + 3] = 255; }
    else { d[j] = d[j + 1] = d[j + 2] = 0; d[j + 3] = 255; }
  }
  octx.putImageData(id, 0, 0);
  const sc = Math.min(W / iw, H / ih), dw = Math.round(iw * sc), dh = Math.round(ih * sc);
  const ox = Math.floor((W - dw) / 2), oy = Math.floor((H - dh) / 2);
  ctx.imageSmoothingEnabled = false;
  /* Physical LCD panel is rotated 180 deg vs SPI stream (row 0 = front edge, col 0 = right):
   * draw rotated 180 deg so PRINT PREVIEW matches looking down at the LCD from the front. */
  ctx.save();
  ctx.translate(ox + dw, oy + dh);
  ctx.scale(-1, -1);
  ctx.drawImage(off, 0, 0, dw, dh);
  ctx.restore();
  ctx.strokeStyle = "rgba(255,255,255,0.08)"; ctx.lineWidth = 1;
  for (let i = 1; i < 8; i++) { const x = ox + dw * i / 8; ctx.beginPath(); ctx.moveTo(x, oy); ctx.lineTo(x, oy + dh); ctx.stroke(); }
  for (let i = 1; i < 4; i++) { const y = oy + dh * i / 4; ctx.beginPath(); ctx.moveTo(ox, y); ctx.lineTo(ox + dw, y); ctx.stroke(); }
  if (drawBorder) { ctx.strokeStyle = "rgba(121,216,83,0.3)"; ctx.strokeRect(ox + 0.5, oy + 0.5, dw - 1, dh - 1); }
}
async function lpFetch(seq) {
  if (LPV.fetching) return;
  LPV.fetching = true;
  try {
    const r = await fetch(`${LAYER_PGM}?s=${seq}`, {cache: "no-store"});
    if (!r.ok) return;
    const buf = new Uint8Array(await r.arrayBuffer());
    let p = 0, tok = [];
    while (p < buf.length && tok.length < 4) {
      while (p < buf.length && (buf[p] <= 32 || buf[p] === 35)) {
        if (buf[p] === 35) while (p < buf.length && buf[p] !== 10) p++;
        else p++;
      }
      let q = p; while (q < buf.length && buf[q] > 32) q++;
      if (q > p) tok.push(new TextDecoder().decode(buf.subarray(p, q)));
      p = q;
    }
    if (p < buf.length && buf[p] <= 32) p++;
    const w = +tok[1], h = +tok[2];
    if (tok[0] === "P5" && w > 0 && h > 0 && p + w * h <= buf.length) {
      LPV.w = w; LPV.h = h; LPV.img = buf.subarray(p, p + w * h); LPV.seq = seq;
      lpDrawCanvas($("jlayer"), true);
      if ($("lpmodal").open) lpDrawCanvas($("lpzoom"), false);
    }
  } catch (e) {} finally { LPV.fetching = false; }
}
function lpRender() {
  const active = curStatus() === 1 || !!(L && L.job && L.job.active);
  const li = L && L.limg && L.limg.seq > 0 ? L.limg : null;
  const has3d = !!$("jthumb").dataset.src && $("jthumb").dataset.err !== "1";
  const canLayer = active && !!li;
  if (canLayer && li.seq !== LPV.seq) lpFetch(li.seq);
  const showLayer = canLayer && (LPV.mode !== "3d" || !has3d);
  $("jlayer").hidden = !showLayer;
  $("jlbar").hidden = !showLayer;
  $("jthumb").hidden = showLayer || !has3d;
  $("jltog").hidden = !(canLayer && has3d);
  $("jltog").textContent = showLayer ? "3D" : "LAYER";
  $("jthumbwrap").hidden = $("jthumb").hidden && $("jlayer").hidden;
  if ($("pvempty")) $("pvempty").hidden = !$("jthumbwrap").hidden;
  const lap = $("lapill");
  if (lap) {
    const LA = L && L.la;
    if (LA && LA.act && LA.src && LA.src !== "none") {
      const src = String(LA.src).toUpperCase();
      const sc = (LA.scan >= 0 ? LA.scan + 1 : 0);
      const tot = LA.tot || 0;
      const fl = LA.fl || 0;
      const tags = [];
      if ((fl & 1) && LA.re >= 0) tags.push(`Raft exit L${LA.re + 1}`);
      if (fl & 2) tags.push("Neck ahead");
      if (fl & 4) tags.push("Overhang");
      if (fl & 8) tags.push("Cavity");
      if (fl & 16) tags.push("Area jump");
      lap.textContent = `${src} +${LA.ahead || 0}`;
      lap.className = "dlpill " + ((LA.mis || 0) >= 3 ? "red" : (tags.length ? "lo" : "on"));
      lap.dataset.tipT = `Lookahead (${src} · +${LA.ahead || 0} layers)`;
      lap.dataset.tipD = `Pre-scanned L${sc}${tot ? "/" + tot : ""} · SPI checks: ${LA.chk || 0} (${LA.mis || 0} mismatch) · Used: ${LA.used || 0}` + (tags.length ? ` · Ahead: ${tags.join(", ")}` : " · Window clear");
      lap.hidden = false;
    } else {
      lap.hidden = true;
    }
  }
  if (li) {
    const areaStr = `${li.cm2.toFixed(1)} cm² (${li.pct.toFixed(1)}%)`;
    const islStr = li.isl > 0 ? ` · ${li.isl} ${li.isl === 1 ? "island" : "islands"} (max ${(li.max_isl || 0).toFixed(1)} cm²)` : "";
    const sucSt = (L && L.peel && typeof L.peel.suc === "number") ? L.peel.suc : (L && L.dl && typeof L.dl.sucst === "number" ? L.dl.sucst : 0);
    const cavStr = li.cav >= 0.5 ? ` · Cavity ${li.cav.toFixed(1)} cm²${sucSt === 2 ? " (SUCTION)" : ""}` : "";
    $("jlarea").textContent = areaStr;
    if ($("lpmodal").open) {
      const pi = status && status.PrintInfo, ln = pi && pi.TotalLayer ? `${pi.CurrentLayer} / ${pi.TotalLayer}` : (L && L.job && L.job.layer >= 0 ? String(L.job.layer + 1) : "–");
      $("lpmtitle").textContent = `Current layer ${ln}`;
      $("lpmarea").textContent = `Lit area: ${areaStr}${islStr}${cavStr}`;
      $("lpmplate").textContent = `${li.mmw.toFixed(1)} × ${li.mmh.toFixed(1)} mm`;
    }
  }
}
$("jltog").addEventListener("click", e => {
  e.stopPropagation();
  LPV.mode = LPV.mode === "3d" ? "layer" : "3d";
  try { localStorage.setItem("sglpmode", LPV.mode); } catch (e) {}
  lpRender();
});
function lpOpenZoom() {
  if (!LPV.img) return;
  const dlg = $("lpmodal");
  if (!dlg.open) dlg.showModal();
  lpRender();
  lpDrawCanvas($("lpzoom"), false);
}
$("jlayer").addEventListener("click", lpOpenZoom);
$("jlbar").addEventListener("click", lpOpenZoom);
$("lpmodal").addEventListener("click", e => { if (e.target === $("lpmodal")) $("lpmodal").close(); });
const THUMBS = "/media/mmcblk0p1/file_info/";
const CUR = {0: "Idle", 1: "Printing", 2: "File transfer", 3: "Exposure test", 4: "Device test"};
const PRINT = {0: "", 1: "Homing", 2: "Dropping", 3: "Exposing", 4: "Lifting", 5: "Pausing",
               6: "Paused", 7: "Stopping", 8: "Stopped", 9: "Complete", 10: "Checking file"};
const PHASE = {start: "Start", calibrate: "Calibrate", probe: "Probe", level: "Level", layer: "Wait", wait: "Wait",
               exposure: "Exposure", rest: "Rest", lift: "Lift", drop: "Retract", settle: "Settle"};
// Gauge/session indices start at zero. Detector history and dashboard labels start at one.
function sessionLayerNumber(index) {
  return index !== "" && index != null && Number.isInteger(+index) && +index >= 0 ? +index + 1 : -1;
}
// readings: [seq, t, raw, phase, layer, job csv]; L = last live.json
// highest / lowest reading of each layer (of the readings kept, ~15 min): Map "csv|layer" -> {mx: reading, mn: reading}
let _lextLen = -1, _lextSeq = -1, _lextMap = new Map();
function layerExt() {
  if (_lextLen === readings.length && _lextSeq === lastSeq) return _lextMap;
  const m = new Map();
  for (const r of readings) {
    if (!r[5] || r[4] === "") continue;
    const k = r[5] + "|" + r[4]; let e = m.get(k);
    if (!e) { e = {layer: r[4], mx: r, mn: r}; m.set(k, e); }
    else { if (r[2] > e.mx[2]) e.mx = r; if (r[2] < e.mn[2]) e.mn = r; }
  }
  _lextLen = readings.length; _lextSeq = lastSeq; _lextMap = m;
  return m;
}
let readings = [], lastSeq = 0, L = null, winS = 120, hover = null;
let _jrLen = -1, _jrSeq = -1, _jrCsv = null, _jrVal = null;
function jobRawRange(jobCsv) {
  if (_jrLen === readings.length && _jrSeq === lastSeq && _jrCsv === jobCsv) return _jrVal;
  let mn = Infinity, mx = -Infinity, found = false;
  if (jobCsv) {
    for (let i = 0; i < readings.length; i++) {
      const r = readings[i];
      if (r[5] !== jobCsv) continue;
      const v = r[2];
      if (v > mx) mx = v;
      if (v < mn) mn = v;
      found = true;
    }
  }
  _jrLen = readings.length; _jrSeq = lastSeq; _jrCsv = jobCsv;
  _jrVal = found ? {mn, mx} : null;
  return _jrVal;
}
let temps = [];                                    // [t, vat C] from live.json "heat" (sgheat.c)
// the Force card history (readings + vat temperatures, last 15 min) survives a page reload: kept in localStorage of this browser
const FC_KEY = "sgfc:" + location.host;
let fcSaved = 0;
function fcRestore() {
  try {
    const d = JSON.parse(localStorage.getItem(FC_KEY) || "null");
    if (!d || !Array.isArray(d.r) || !d.r.length || !Array.isArray(d.t)) return;
    if (Date.now() / 1000 - d.at > 900) return;                    // saved over 15 min ago (browser clock): nothing worth showing
    let rows = d.r;
    if (d.v === 2 && Array.isArray(d.p) && Array.isArray(d.c)) {
      rows = rows.map(x => [x[0], x[1], x[2], d.p[x[3]] || "", x[4], x[5] >= 0 ? (d.c[x[5]] || null) : null]);
    }
    const tMax = rows.reduce((m, x) => (typeof x[1] === "number" && x[1] > m && x[1] < 4e9 ? x[1] : m), 0);
    readings = rows.filter(x => typeof x[1] === "number" && x[1] >= tMax - 900 && x[1] <= tMax + 5);
    temps = d.t; lastSeq = readings.length ? readings[readings.length - 1][0] : 0;
  } catch (e) {}
}
function fcSave(force) {
  const n = Date.now();
  if (!force && (document.hidden || n - fcSaved < 15000)) return;
  fcSaved = n;
  try {
    // Compact v2 format: deduplicate phase/csv strings and keep last 120 s at full rate + older samples thinned 4x (~400 KB vs ~4 MB)
    const pTab = [], pMap = new Map(), cTab = [], cMap = new Map();
    const tCut = readings.length ? readings[readings.length - 1][1] - 120 : 0;
    const out = [];
    for (let i = 0; i < readings.length; i++) {
      const r = readings[i];
      if (r[1] < tCut && (i & 3) !== 0) continue;
      let pi = pMap.get(r[3]);
      if (pi === undefined) { pi = pTab.length; pTab.push(r[3] || ""); pMap.set(r[3], pi); }
      let ci = -1;
      if (r[5]) {
        ci = cMap.get(r[5]);
        if (ci === undefined) { ci = cTab.length; cTab.push(r[5]); cMap.set(r[5], ci); }
      }
      out.push([r[0], Math.round(r[1] * 1000) / 1000, r[2], pi, r[4], ci]);
    }
    localStorage.setItem(FC_KEY, JSON.stringify({v: 2, at: n / 1000, p: pTab, c: cTab, r: out, t: temps}));
  } catch (e) {}   // a full / blocked storage just means no memory
}
fcRestore();
window.addEventListener("pagehide", () => fcSave(true));
const TMAX = 50;
let status = null, attrs = null;

// Detector state is a request. Only fresh SDCP state 6 confirms a paused job.
function detPauseConfirmed(job) {
  const pi = status && status.PrintInfo;
  if (!job || !job.active || !pi || pi.Status !== 6 || !SD.t || !ST.sdcp.ok ||
      Date.now() - SD.t > 5000 || SD.jobStart !== job.start) return false;
  const name = (job.file || "").split("/").pop();
  return !!name && name === (pi.Filename || "").split("/").pop();
}
const ST = {sdcp: {ok: false, err: "connecting"}, sensor: {ok: false, err: "connecting"}, helper: {ok: false, err: "connecting"}};

const fmtT = ms => { if (ms == null || ms < 0) return "–"; const s = Math.round(ms / 1000);
  const h = Math.floor(s / 3600), m = Math.floor(s % 3600 / 60), x = s % 60;
  return h ? `${h}h ${String(m).padStart(2, "0")}m` : `${m}m ${String(x).padStart(2, "0")}s`; };
// number format of the numbers shown on the page (System → Number format, kept in this browser). Display only: inputs, commands and files never use it.
const NUM_SEPS = {comma: ",", space: "\u00a0", none: "", eu: "\u00a0"};
const NUM_DECS = {comma: ".", space: ".", none: ".", eu: ","};
const NF = {sep: (() => { try { const s = localStorage.getItem("sgNumFmt"); return Object.keys(NUM_SEPS).includes(s) ? s : "comma"; } catch (e) { return "comma"; } })()};
const fmtDec = s => NUM_DECS[NF.sep] === "," ? String(s).replace(/\./g, ",") : String(s);
const fmtNum = n => { const s = n.toLocaleString("en-US").replace(/,/g, NUM_SEPS[NF.sep]); return NUM_DECS[NF.sep] === "," ? s.replace(/\./g, ",") : s; };
const fmtFix = (n, d) => fmtDec(n.toFixed(d));
const fmtG = g => g == null ? "–" : (Math.abs(g) >= 1000 ? fmtNum(Math.round(g)) : fmtFix(g, Math.abs(g) < 10 ? 1 : 0));
const grams = raw => L && L.ref ? (raw - L.ref.raw) / L.k : null;
// printer timestamps are the printer's wall clock (= the router's time, 8.23): print them as they are, no browser zone
const clock = t => new Date(t * 1000).toLocaleTimeString([], {hour12: false, timeZone: "UTC"});
const curStatus = () => status ? (status.CurrentStatus || [0])[0] : null;
const heat = () => L && L.heat ? L.heat : null;
const hasHeater = H => !!(H && H.has_heater !== 0);
function vatTemperature() {
  const H = heat();
  if (H && !hasHeater(H)) return NaN;
  if (H && Number.isFinite(H.t)) return H.t;
  const t = status && status.TempOfTank;
  return t != null && String(t).trim() && Number.isFinite(+t) ? +t : NaN;
}
const wait = () => L && L.wait ? L.wait : null;
// the target the heater works to now: printing -> print target (if heating during print is on),
// idle -> pre-heat target (if pre-heating); without sgheat: what the printer reports
function heatTarget() {
  const H = heat();
  if (H && !hasHeater(H)) return null;
  if (!H) return status && status.TempTargetTank ? status.TempTargetTank : null;
  return H.printing ? (H.hp ? H.tprint : null) : (H.pre ? H.tpre : null);
}
// firmware build next to the printer's name: /customer/mod/BUILD (written by tools/build_mod.sh,
// "<n>_<name>" + build date), the mod version from /customer/mod/VERSION, and target metadata from /customer/mod/TARGET
(async () => {
  const get = async u => { try { const r = await fetch(u, {cache: "no-store"}); return r.ok ? await r.text() : ""; } catch (e) { return ""; } };
  const [b, v, t] = await Promise.all([get("/customer/mod/BUILD"), get("/customer/mod/VERSION"), get("/customer/mod/TARGET")]);
  const n = (b.match(/^(\d+)_/) || [])[1], ver = (v.match(/mod ([0-9][0-9a-z.]*)/) || [])[1];
  const rel = (v.match(/RELEASE (V[0-9][0-9.]*)/) || [])[1];            // a release mark in VERSION ("RELEASE V1.0") shows first
  $("build").textContent = ["OrbitOS", rel, n && "build " + n, ver && "mod " + ver, /pre-production ready/.test(v) && "pre-production ready"].filter(Boolean).join(" · ");
  $("build").dataset.tipT = "OrbitOS Firmware Build"; $("build").dataset.tipD = b.trim().replace(/\n/, " · built ");
  const tid = (t.match(/^TARGET_ID=(.+)$/m) || [])[1] || "";
  const lcdW = +(t.match(/^LCD_W=(\d+)$/m) || [])[1] || 11520;
  const lcdH = +(t.match(/^LCD_H=(\d+)$/m) || [])[1] || 5120;
  const zMax = +(t.match(/^Z_MAX_MM=(\d+)$/m) || [])[1] || 220;
  const csM = t.match(/^GAUGE_CS1237=([01])$/m);
  const cs1237 = csM ? +csM[1] : (/^s4u16k_/i.test(tid) ? 0 : 1);
  const kDef = +(t.match(/^GAUGE_K_DEF=([0-9.]+)$/m) || [])[1] || (cs1237 ? 400 : 100.33);
  let defName = "", mmW = 218.88, mmH = 122.88, mirx = 1, miry = 1;
  if (/^m5u_/i.test(tid)) { defName = "Mars 5 Ultra"; mmW = 153.36; mmH = 77.76; mirx = 1; miry = 1; }
  else if (/^s4u12k_/i.test(tid)) { defName = "Saturn 4 Ultra 12K"; mmW = 218.88; mmH = 122.88; mirx = 1; miry = 1; }
  else if (/^s4u16k_/i.test(tid)) { defName = "Saturn 4 Ultra 16K"; mmW = 211.68; mmH = 118.37; mirx = 1; miry = 1; }
  window.SG_TARGET = {tid, name: defName || "OrbitOS", lcdW, lcdH, zMax, mmW, mmH, mirx, miry, cs1237, kDef};
  window.SG_VERSION = rel || "";
  if (defName) {
    if (!attrs || !attrs.MachineName) {
      $("name").textContent = defName;
      if (typeof window.sgSetPwaBrand === "function") window.sgSetPwaBrand("OrbitOS · " + defName, "OrbitOS");
    }
    window.SG_BASE_NAME = defName;
    window.SG_BASE_TITLE = defName + " · OrbitOS";
    if (typeof liveActSync === "function") liveActSync(); else document.title = window.SG_BASE_TITLE;
  }
  if (typeof window.cfwAutoCheck === "function") window.cfwAutoCheck();
})();
const sgDefaultK = () => (L && L.k_def > 0 ? L.k_def : (window.SG_TARGET && window.SG_TARGET.kDef) || 400);
const hex32 = () => Array.from({length: 32}, () => (Math.random() * 16 | 0).toString(16)).join("");

function dot(id, st) { $(id).className = "dot " + (st.ok ? "ok" : st.err === "connecting" ? "" : "bad"); }

// Remaining time. The app's TotalTicks estimate keeps the slicer's waits and runs long when Dynamic Wait
// shortens them, so use a trimmed mean of recent clean single-layer durations (immune to pauses, tab sleeps,
// and isolated slow layers). Falls back to TotalTicks - CurrentTicks until 3 clean layers are timed.
const LP = {file: "", lastC: 0, lastT: 0, exact: 0, durs: []};
try { const s = JSON.parse(localStorage.getItem("sgLayerPace") || "null");
  if (s && typeof s.file === "string" && Array.isArray(s.durs)) {
    LP.file = s.file; LP.lastC = s.lastC | 0; LP.lastT = +s.lastT || 0; LP.exact = s.exact ? 1 : 0; LP.durs = s.durs.slice(-30);
  } } catch (e) {}
function remainingMs(pi) {
  const c = pi.CurrentLayer, tl = pi.TotalLayer, now = pi.CurrentTicks, file = pi.Filename || "";
  if (!tl || !(c >= 1) || !(now >= 0)) return null;
  const paused = pi.Status === 5 || pi.Status === 6;
  if (LP.file !== file || (LP.lastC > 0 && (c < LP.lastC || now < LP.lastT))) {
    LP.file = file; LP.lastC = 0; LP.lastT = 0; LP.exact = 0; LP.durs = [];
  }
  if (paused) LP.exact = 0;
  if (c !== LP.lastC) {
    const prevC = LP.lastC;
    if (LP.exact && !paused && c === prevC + 1) {
      const d = now - LP.lastT;
      if (d >= 500 && d <= 600000) {
        LP.durs.push(d);
        if (LP.durs.length > 30) LP.durs.shift();
      }
    }
    LP.lastC = c; LP.lastT = now; LP.exact = (!paused && prevC > 0 && c === prevC + 1) ? 1 : 0;
    try { localStorage.setItem("sgLayerPace", JSON.stringify(LP)); } catch (e) {}
  }
  const n = LP.durs.length;
  let rate, est = false;
  if (n >= 3) {
    const s = LP.durs.slice().sort((a, b) => a - b);
    const cut = Math.floor(s.length * 0.15);
    const mid = s.slice(cut, s.length - cut);
    rate = mid.reduce((a, b) => a + b, 0) / mid.length;
    est = n < 6;
  } else if (pi.TotalTicks > now) {
    return {ms: Math.max(0, pi.TotalTicks - now), est: true};
  } else if (n >= 1) {
    rate = LP.durs.reduce((a, b) => a + b, 0) / n;
    est = true;
  } else if (c > 1) {
    rate = now / (c - 1);
    est = true;
  } else return null;
  const inLayer = LP.exact ? Math.min(rate, Math.max(0, now - LP.lastT)) : 0;
  return {ms: Math.max(0, rate * (tl - c + 1) - inLayer), est};
}

// Printer clock offset (live.json "now" vs browser epoch s) — kept for browser clock sync fallback.
let clockOff = null;
const pad2 = n => String(n).padStart(2, "0");
function tickClock() {}

// Clock fallback: the printer takes its time from the router (hook.sh). If it still has none (before 2020), this page
// gives it the browser's wall time (no time zone, same convention as the router time); sgwebd only accepts it while
// the clock is unset, and a later router sync wins. Tried at most every 20 s.
let clockSent = 0;
async function clockFromBrowser() {
  if (Date.now() - clockSent < 20000) return;
  clockSent = Date.now();
  const d = new Date(), tz = -d.getTimezoneOffset();
  try {
    await helper("/api/clock", `${d.getFullYear()}-${pad2(d.getMonth() + 1)}-${pad2(d.getDate())} ` +
      `${pad2(d.getHours())}:${pad2(d.getMinutes())}:${pad2(d.getSeconds())} ${tz}`);
  } catch (e) {}
}

function render() {
  dot("d-sdcp", ST.sdcp); dot("d-sensor", ST.sensor); dot("d-helper", ST.helper);
  if (attrs && attrs.MachineName) {
    let mn = attrs.MachineName;
    if (mn === "Saturn 4 Ultra" && window.SG_TARGET && window.SG_TARGET.name === "Saturn 4 Ultra 12K") mn = window.SG_TARGET.name;
    $("name").textContent = mn;
    window.SG_BASE_NAME = mn;
    window.SG_BASE_TITLE = mn + " · OrbitOS";
    if (typeof window.sgSetPwaBrand === "function") window.sgSetPwaBrand("OrbitOS · " + mn, "OrbitOS");
  }
  $("sdcp-err").textContent = ST.sdcp.ok ? "" : "Printer API: " + ST.sdcp.err;
  $("sensor-err").textContent = !ST.sensor.ok ? "Force sensor: " + ST.sensor.err :
    !ST.helper.ok && ST.helper.err !== "connecting" ? "Controls (port 8080): " + ST.helper.err : "";

  // status + job (SDCP)
  const st = status, pi = st && st.PrintInfo;
  if (st) {
    const cur = curStatus(), active = cur === 1;
    $("status").textContent = CUR[cur] ?? `Status ${cur}`;
    $("status").className = "status" + (active ? " printing" : "");
    const ps = pi ? (PRINT[pi.Status] ?? `State ${pi.Status}`) : "";
    $("phase").textContent = active ? ps : (pi && pi.Filename ? "Last job" + (ps ? " · " + ps : "") : "");
    $("file").textContent = pi && pi.Filename ? pi.Filename : "No job";
    const fname = pi && pi.Filename ? pi.Filename.split("/").pop() : "";
    const jf = files.find(f => f.name === fname);
    const turl = fname ? thumbUrl({name: fname, mtime: jf ? jf.mtime : ""}) : "";
    if ($("jthumb").dataset.src !== turl) {
      $("jthumb").dataset.src = turl;
      $("jthumb").dataset.err = "";
      if (turl) { $("jthumb").hidden = false; $("jthumb").src = turl; } else $("jthumb").hidden = true;
    }
    $("jthumb").classList.toggle("idle", !active);
    lpRender();
    $("file").style.color = active ? "var(--ink)" : "var(--muted)";
    const tl = pi ? pi.TotalLayer : 0;
    $("layer").textContent = tl ? `${pi.CurrentLayer} / ${tl}` : "–";
    // same as the printer screen: current layer / total layers (the app's time estimate lags when the dynamic wait shortens the waits)
    const p = tl ? Math.min(1, pi.CurrentLayer / tl) : 0;
    $("pct").textContent = tl ? Math.min(100, Math.floor(100 * pi.CurrentLayer / tl)) + "%" : "–";
    $("arc").setAttribute("stroke-dasharray", `${(p * 314.16).toFixed(1)} 400`);
    $("arc").style.stroke = active ? "var(--gfill)" : "var(--swoff)";
    $("elapsed").textContent = pi && pi.TotalTicks ? fmtT(pi.CurrentTicks) : "–";
    const rm = active && pi ? remainingMs(pi) : null;
    $("remain").textContent = rm ? (rm.est ? "~" : "") + fmtT(rm.ms) : "–";
    if (rm) { $("remain").dataset.tipT = "Estimated Remaining"; $("remain").dataset.tipD = "From the pace of the last layers" + (rm.est ? " (few layers timed yet)" : ""); } else { delete $("remain").dataset.tipT; delete $("remain").dataset.tipD; }
    $("tuv").textContent = st.TempOfUVLED != null ? fmtFix(st.TempOfUVLED, 1) + " °C" : "–";
    const H = heat(), hasH = hasHeater(H), tgt = heatTarget();
    const noVat = !!H && !hasH;
    $("ttankbox").hidden = noVat;
    $("tempsrow").classList.toggle("noheat", noVat);
    const tv = vatTemperature();
    const hon = hasH && (H.on !== undefined ? !!H.on : H.state > 0);                   // heater output on (the app's heat_control lines; an older library: the heater mode)
    $("ttank").innerHTML = (Number.isFinite(tv) ? `${fmtFix(tv, 1)} °C` + (tgt != null ? ` <span class="warm">/ ${tgt}</span>` : "") : "–") +
      (hon ? '<i class="hdot" data-tip-t="Heater On" aria-label="Heater on"></i>' : "");
    const Wt = wait();
    if (!active && hasH && H.pre) { $("phase").textContent = "Pre-heating vat"; $("phase").className = "phase warm"; }
    else if (active && Wt && Wt.heating) { $("phase").textContent = `Heating in the wait · layer ${sessionLayerNumber(Wt.layer)}`; $("phase").className = "phase warm"; }
    else $("phase").className = "phase";
    { const Z = L && L.zm;                                                 // live Z position = plate position minus the Z zero of the machine settings (rewritten by the levelling)
      const ok = Z && Z.now != null && Z.zero != null;
      $("zpos").textContent = ok ? `Z position ${fmtFix(Z.now - Z.zero, 3)} mm` : "";
      $("zpos").dataset.tipT = "Z Position"; $("zpos").dataset.tipD = "Live plate height above the Z zero (the floor contact measured by the last levelling); 0 = the plate touches the floor of the vat"; }
    $("film").textContent = st.ReleaseFilm != null ? fmtNum(st.ReleaseFilm) +
      (attrs && attrs.ReleaseFilmMax ? ` / ${attrs.ReleaseFilmMax / 1000}k` : "") : "–";
    if ($("filmbar")) {
      const hasMax = st.ReleaseFilm != null && attrs && attrs.ReleaseFilmMax > 0;
      $("filmbar").hidden = !hasMax;
      if (hasMax) {
        const p = Math.max(0, Math.min(100, (st.ReleaseFilm / attrs.ReleaseFilmMax) * 100));
        $("filmbar").firstElementChild.style.width = p.toFixed(1) + "%";
        $("filmbar").firstElementChild.style.background = p >= 90 ? "var(--bad)" : p >= 75 ? "var(--warn)" : "var(--cblue)";
      }
    }
  }

  // force (live.json) — adaptive display smoothing cuts idle ~0.3 g RMS jitter on steady reads
  // while snapping immediately to real ramps/peels (raw, chart, and logs stay untouched)
  const last = readings[readings.length - 1];
  let dispG = last ? grams(last[2]) : null;
  if (dispG !== null && L && L.ref && readings.length > 1) {
    const tCut = last[1] - 0.6;
    let sum = 0, cnt = 0;
    for (let i = readings.length - 1; i >= 0 && cnt < 10; i--) {
      if (readings[i][1] < tCut) break;
      sum += readings[i][2]; cnt++;
    }
    if (cnt > 1) {
      const avgG = grams(sum / cnt);
      const noiseG = L.gauge && L.gauge.sd > 0 ? L.gauge.sd : 0.3;
      if (Math.abs(dispG - avgG) <= Math.max(1.5, 5 * noiseG)) dispG = avgG;
    }
    if (Math.abs(dispG) < 0.2) dispG = 0;
  }
  const gTxt = dispG !== null ? fmtG(dispG) : "–";
  $("g").textContent = gTxt;
  if ($("gmob")) $("gmob").firstChild.textContent = gTxt;
  if ($("ftime")) $("ftime").textContent = last ? clock(last[1]) : "–";
  if ($("raw")) $("raw").textContent = last ? `raw ${fmtNum(last[2])}` : "";
  if ($("fhz")) {
    const hz = L && L.gauge && L.gauge.hz > 0 ? Math.round(L.gauge.hz) : 0;
    $("fhz").textContent = hz ? `${hz} Hz` : "–";
  }
  const printing = !!(L && L.job && L.job.active);
  const activeLim = L && ((printing && L.tauto && L.tauto.on && L.tauto.lim > 0) ? L.tauto.lim : (L.dl && L.dl.on && L.dl.lim > 0 ? L.dl.lim : 0));
  if ($("fherofill")) {
    const fill = $("fherofill"), hb = $("fherobox");
    const pct = dispG !== null && activeLim > 0 ? Math.min(100, Math.round(Math.abs(dispG) / activeLim * 100)) : 0;
    fill.style.width = pct + "%";
    fill.className = pct >= 100 ? "bad" : pct >= 75 ? "warn" : "";
    if (hb) {
      hb.classList.toggle("is-bad", pct >= 100);
      hb.classList.toggle("is-warn", pct >= 75 && pct < 100);
    }
  }
  const jobCsv = printing ? L.job.csv : null;
  const jr = L && L.ref && jobCsv ? jobRawRange(jobCsv) : null;
  if (jr) {
    $("peak").textContent = fmtG(grams(jr.mx)) + " g"; $("min").textContent = fmtG(grams(jr.mn)) + " g";
  } else { $("peak").textContent = "–"; $("min").textContent = "–"; }
  { const ext = layerExt(), jb = L && L.job;                // current layer while a job runs; cleared when idle
    let e = null;
    if (printing && jb.layer >= 0) e = ext.get(jb.csv + "|" + jb.layer);
    const ok = printing && e && L && L.ref;
    const mxG = ok ? grams(e.mx[2]) : null;
    const mnG = ok ? grams(e.mn[2]) : null;
    $("lmx").textContent = ok ? fmtG(mxG) + " g" : "–"; $("lmn").textContent = ok ? fmtG(mnG) + " g" : "–";
    $("lmxl").textContent = ok ? `L${sessionLayerNumber(e.layer)}` : "–";
    const fl = $("fload");
    if (fl) {
      const dlH = printing && L && L.dl && Array.isArray(L.dl.h) && L.dl.h.length ? L.dl.h[L.dl.h.length - 1] : null;
      const pkG = printing ? ((dlH && typeof dlH[1] === "number" && dlH[1] > 0) ? dlH[1] : (ok ? Math.max(Math.abs(mxG), Math.abs(mnG)) : null)) : null;
      const ec = printing ? (L && L.tauto && L.tauto.ec > 0 ? L.tauto.ec : (L && L.limg && L.limg.cm2 > 0 ? L.limg.cm2 : 0)) : 0;
      if (pkG !== null && activeLim > 0) {
        const pct = Math.round(pkG / activeLim * 100);
        const stTxt = ec >= 0.5 ? ` · ${Math.round(pkG / ec)} g/cm²` : "";
        fl.textContent = `${pct}%${stTxt}`;
        fl.className = pct >= 100 ? "bad" : pct >= 85 ? "warn" : "";
      } else if (pkG !== null && ec >= 0.5) {
        fl.textContent = `${Math.round(pkG / ec)} g/cm²`;
        fl.className = "";
      } else {
        fl.textContent = "–";
        fl.className = "";
      }
    }
  }
  { const lt = printing ? layerTimings() : null, lc = lt ? lt.last : null;
    $("lcyc").textContent = lc ? fmtFix(lc.sec, 1) + " s" : "–";
    $("lcyc").dataset.tipT = lc ? `Layer ${sessionLayerNumber(lc.layer)} Cycle` : "Layer Cycle"; }
  const job = L && L.job;
  $("ph").textContent = job && job.active ? (PHASE[job.phase] || job.phase) + (job.layer >= 0 ? " " + sessionLayerNumber(job.layer) : "") : "Idle";
  const r = L && L.ref, k = L ? L.k : "";
  $("ref").textContent = !L ? "" : !r ? "Zero: none yet (auto-tare after 10 s idle)" :
    r.src === "calibrate" ? `Zero: calibrate average of the last job · ${k} raw/g` :
    r.src === "job start" ? `Zero: job start, until its calibrate phase is over · ${k} raw/g` :
    r.src === "tare" ? `Zero: manual tare at ${clock(r.t)} · ${k} raw/g` :
    r.src === "wait tare" ? `Zero: settled level of layer ${sessionLayerNumber(r.layer)} (tare in the wait${L.wait ? `, < ${effGrad(L.wait, r.layer).toFixed(2)} g over ${effWin(L.wait, r.layer).toFixed(1)} s` : ""}) · ${k} raw/g` :
    `Zero: auto-tare at ${clock(r.t)} · ${k} raw/g`;
  const Wt = wait();
  $("dwopen").classList.toggle("primary", !!(Wt && Wt.dw));               // Dynamic wait / Dynamic lift on = the button is green
  $("dlopen").classList.toggle("primary", !!(L && L.dl && L.dl.on));
  if (L) {
    if (document.activeElement !== $("auto") && !C.open) $("auto").checked = !!L.auto.on;
    $("autonote").textContent = L.auto.on && L.auto.note ? "· " + L.auto.note : "";
  }
  {
    const G = L && L.gauge, BL = L && L.bl, bad = L && L.crc_bad || 0;
    const gp = $("gpill"), dp = $("gdiagpill"), ds = $("gdiagsub");
    const bd = $("bldumpbtn"), bl = $("bldlbtn");
    if (bd) {
      bd.hidden = !BL;
      bd.disabled = !BL || BL.st === 1 || (typeof curStatus === "function" && curStatus() === 1);
      bd.textContent = BL && BL.st === 1 ? `Dumping ${BL.n}/${BL.tot}` : "Dump BL";
    }
    if (bl) bl.hidden = !(BL && BL.st === 2);
    if (G && G.hz > 0) {
      if (typeof gaugeModeSyncLive === "function") gaugeModeSyncLive(G.hz);
      const tid = (window.SG_TARGET && window.SG_TARGET.tid) || "";
      const isCs1237 = /^(s4u12k_|m5u_)/i.test(tid) || (!tid && !BL);
      const csFixed = !!G.fix;
      const steady37 = G.hz >= 36.0 && G.uhz >= 32.0;
      const fast = G.hz >= 25 && G.uhz >= 25;
      const dup = G.hz >= 25 && G.uhz < 15;
      const cls = isCs1237
        ? ("dlpill" + (!dup && csFixed && steady37 ? " on" : " red"))
        : ("dlpill" + (dup ? " red" : fast ? " on" : ""));
      const txt = dup ? `Dup ${G.uhz.toFixed(0)} Hz` :
        fast ? `${fmtFix(G.hz, 1)} Hz · ${fmtFix(G.dt, 1)} ms` :
        `${fmtFix(G.hz, 1)} Hz · ${G.dt.toFixed(0)} ms`;
      if (gp) { gp.hidden = false; gp.className = cls; gp.textContent = txt; }
      if (dp) {
        dp.hidden = false; dp.className = cls;
        dp.textContent = dup ? "Cache dup" :
          isCs1237 ? (csFixed && steady37 ? "37 Hz · fix" : csFixed ? `${fmtFix(G.hz, 1)} Hz · drift` : `${fmtFix(G.hz, 1)} Hz · stock`) :
          (fast ? "40 Hz" : G.hz < 10 ? "5 Hz stock" : `${G.hz.toFixed(0)} Hz`);
      }
      if (ds) {
        const tot = L && L.frames > 0 ? L.frames : 0;
        const pct = tot > 0 && bad > 0 ? ` (${fmtFix(bad * 100 / tot, 1)}%)` : "";
        const drvTxt = isCs1237 ? (csFixed ? "CS1237 fix (raw) · " : "CS1237 stock (filtered) · ") : "";
        const errTxt = isCs1237 ? (csFixed ? `Rail rej ${bad}${pct}` : `Glitch rej ${bad}${pct}`) : `CRC err ${bad}${pct}`;
        const blTxt = !BL ? "" : BL.st === 1 ? ` · BL dump ${BL.n}/${BL.tot}` : BL.st === 2 ? " · BL dumped (16 KB)" : BL.st < 0 && BL.err ? ` · BL: ${BL.err}` : "";
        ds.textContent = `${drvTxt}Poll ${fmtFix(G.hz, 1)} Hz · Unique ${fmtFix(G.uhz, 1)} Hz · dt ${fmtFix(G.dt, 1)} ms · Noise ${fmtFix(G.sd, 2)} g RMS · ${errTxt}${blTxt}`;
      }
    } else {
      if (gp) gp.hidden = true;
      if (dp) dp.hidden = true;
      if (ds) ds.textContent = BL && BL.st < 0 && BL.err ? `BL: ${BL.err}` : "Waiting for sensor readings…";
    }
  }
  featRender();
  heatRender();
  plateRender();
  waitRender();
  setRender();
  sysRender();
  tiltRender();
  dlRender();
  xmRender();
  zmRender();
  wtRender();
  if (typeof lvlRender === "function") lvlRender();
  exRender(); rpRender();
  efcRender();
  awRender();
  if (typeof t6Render === "function") t6Render();
  fxRender();
  if (typeof msQuickRender === "function") msQuickRender();
  fanRender();
  spRender();
  zlRender();
  if (typeof cplRender === "function") cplRender();
  tiltTabsSync();
  lpRender();
  zchkRender();
  alertsCheck();
  liveActSync(dispG);
  if (typeof chartOnData === "function") chartOnData(); else drawChart();
}

// ---------- Live Activity Pill (non-Overview tabs) + Dynamic Browser Tab Title ----------
let _laLastG = null;
function liveActSync(dispG) {
  if (dispG !== undefined) _laLastG = dispG;
  const gVal = _laLastG;
  const st = status, pi = st && st.PrintInfo;
  const cur = st ? curStatus() : 0;
  const active = cur === 1 || (!st && !!(L && L.job && L.job.active));
  const paused = !!(pi && (pi.Status === 5 || pi.Status === 6));
  const tl = pi && pi.TotalLayer > 0 ? pi.TotalLayer : 0;
  const cl = tl ? Math.min(tl, pi.CurrentLayer || 0) : (L && L.job && L.job.layer >= 0 ? L.job.layer + 1 : 0);
  const pct = tl ? Math.min(100, Math.floor(100 * cl / tl)) : 0;
  const rm = active && pi ? remainingMs(pi) : null;
  const fmtCompact = ms => {
    const s = Math.max(0, Math.round(ms / 1000));
    const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60);
    return h ? `${h}h ${String(m).padStart(2, "0")}m` : (m ? `${m}m` : `${s}s`);
  };
  const remShort = rm ? (rm.est ? "~" : "") + fmtCompact(rm.ms) : "";
  const fname = pi && pi.Filename ? pi.Filename.split("/").pop() : "";

  // Dynamic browser tab title (alert banner always takes precedence)
  const baseName = window.SG_BASE_NAME || ($("name") ? $("name").textContent : "OrbitOS");
  const baseTitle = window.SG_BASE_TITLE || (baseName + " · OrbitOS");
  const hasAlert = typeof window.sgHasAlert === "function" && window.sgHasAlert();
  if (hasAlert) {
    document.title = "⚠ " + baseTitle;
  } else if (active && tl > 0) {
    document.title = `${paused ? "⏸ " : ""}${pct}%${remShort ? " · " + remShort : ""} — ${baseName}`;
  } else if (active) {
    document.title = `${paused ? "⏸ Paused" : "Printing"} — ${baseName}`;
  } else {
    document.title = baseTitle;
  }

  // Floating Live Activity pill (mobile/tablet only — desktop shows full docked Status in sidebar)
  const pill = $("liveact");
  if (!pill) return;
  const activeTab = document.body.dataset.tab || "overview";
  const docked = document.body.classList.contains("sb-dock");
  const show = active && !docked && activeTab !== "overview";
  pill.hidden = !show;
  document.body.classList.toggle("la-vis", show);
  if (!show) return;
  pill.classList.toggle("paused", paused);
  const arc = $("la-arc");
  if (arc) {
    const circ = 91.1;
    arc.setAttribute("stroke-dashoffset", (circ * (1 - pct / 100)).toFixed(1));
  }
  if ($("la-pct")) $("la-pct").textContent = tl ? pct + "%" : (paused ? "⏸" : "…");
  if ($("la-file")) $("la-file").textContent = paused ? ("Paused" + (fname ? " · " + fname : "")) : (fname || "Printing");
  if ($("la-layer")) $("la-layer").textContent = tl ? `L${cl}/${tl}` : (cl ? `L${cl}` : "Printing");
  if ($("la-rem")) $("la-rem").textContent = paused ? "· Paused" : (remShort ? "· " + remShort : "");
  if ($("la-force")) $("la-force").textContent = gVal !== null && Number.isFinite(gVal) ? fmtG(gVal) + " g" : "";
}
if ($("liveact")) {
  $("liveact").addEventListener("click", () => {
    if (typeof tabSet === "function") tabSet("overview");
    window.scrollTo({top: 0, behavior: "smooth"});
  });
}

let zchkBusy = false;
function zchkRender() {
  const bar = $("zchkbar"), msg = $("zchkmsg"), fix = $("zchkfix"), dis = $("zchkdis");
  if (!bar) return;
  const Z = L && L.zchk;
  if (!Z || !Z.ok || !Z.st) { bar.hidden = true; return; }
  const fmtOff = g => {
    const a = Math.abs(g), s = g >= 0 ? "+" : "−";
    return a >= 1000 ? `${s}${fmtFix(a / 1000, 1)} kg` : `${s}${Math.round(a)} g`;
  };
  if (Z.st === 1) {
    bar.hidden = false;
    msg.textContent = `⚠ Force sensor startup zero is off by ${fmtOff(Z.diff_g)} (may cause a false foreign-matter error when starting a print). Make sure the build plate is free and nothing is touching it, then click Reset Sensor Zero.`;
    fix.hidden = false; fix.disabled = zchkBusy; fix.textContent = zchkBusy ? "Resetting…" : "Reset Sensor Zero";
    dis.hidden = true;
  } else if (Z.st === 2) {
    const seen = +(lsGet("sgZchkSeen") || 0);
    if (Z.t && Z.t <= seen) { bar.hidden = true; return; }
    bar.hidden = false;
    msg.textContent = `✓ Force sensor startup zero was off by ${fmtOff(Z.fix_g)} and has been fixed automatically — no action needed, you can print normally.`;
    fix.hidden = true;
    dis.hidden = false;
  } else {
    bar.hidden = true;
  }
}
if ($("zchkfix")) $("zchkfix").addEventListener("click", async () => {
  if (zchkBusy) return;
  zchkBusy = true; zchkRender();
  try {
    const r = await sendCmd("sgzero");
    if (r && r.res) toast(r.res, r.res.startsWith("error"));
  } catch (err) { toast(err.message, true); }
  finally { zchkBusy = false; zchkRender(); }
});
if ($("zchkdis")) $("zchkdis").addEventListener("click", () => {
  const Z = L && L.zchk;
  if (Z && Z.t) lsSet("sgZchkSeen", String(Z.t));
  zchkRender();
});

