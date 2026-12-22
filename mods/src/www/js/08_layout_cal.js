// ---------- Two columns: always on (no switch); from 900 px the cards are moved into two columns ----------
const WIDE = {mq: window.matchMedia("(min-width: 900px)"), active: false, cols: []};
(function () {
  const lay = document.querySelector(".layout");
  WIDE.lay = lay;
  WIDE.cols = Array.from(lay.querySelectorAll(":scope > .col")).map(c => [c, Array.from(c.children)]);
  for (const [k, id] of [["za", "wza"], ["zb", "wzb"]]) { const d = document.createElement("div"); d.id = id; d.className = "wzone"; WIDE[k] = d; }
  WIDE.top = document.createElement("div"); WIDE.top.id = "wtop";   // Dynamic wait + Dynamic lift, always shown, the same height
  WIDE.work = document.createElement("div"); WIDE.work.id = "wwork";
  WIDE.fc = document.createElement("div"); WIDE.fc.id = "wfc";         // Force card + Camera card (when the live view is on)
  WIDE.full = document.createElement("div"); WIDE.full.id = "wfull";   // the full-width cards (Tilt speed, Slow layers) under the half-width ones
  WIDE.tailParent = $("setcard").parentNode; WIDE.tailNext = $("devcard").nextSibling;   // Settings + Machine settings sit after .layout (outside the columns)
  const ZT = ["dwcard", "tiltcard"], ZW = ["platecard", "featcard", "xmcard", "zmcard", "wtcard", "fxcard", "heatcard", "fancard", "gscard", "calcard", "excard", "rpcard", "efccard", "mxcard", "slsetcard", "calstudio", "telstudio"], ZS = ["setcard", "fwcard", "machcard", "devcard"];   // left column = everything else: Status, Preview, Files list, Job history, Slow layers list
  WIDE.zoneOf = id => id === "forcecard" ? "f" : id === "camcard" ? "c" : ZT.includes(id) ? "t" : ZW.includes(id) ? "w" : ZS.includes(id) ? "s" : "a";
  // a card opened from a button goes to the top of the work area, right after Dynamic wait + Tilt & Peel
  const openObs = new MutationObserver(ms => { for (const m of ms) { const el = m.target;
    if (!el.hidden && WIDE.active && el.parentNode === WIDE.work) WIDE.work.insertBefore(el, $("tiltcard").nextSibling); } });   // after Dynamic wait + Tilt & Peel, which stay first
  for (const id of ZW) if (id !== "tiltcard" && id !== "slsetcard") openObs.observe($(id), {attributes: true, attributeFilter: ["hidden"]});
  // masonry: the row span of every card follows its height (4 px rows, 12 px gap under a card)
  const masSpan = el => {
    if (!WIDE.active || el.hidden) { el.style.gridRowEnd = ""; return; }
    const mb = parseFloat(getComputedStyle(el).marginBottom) || 0;
    el.style.gridRowEnd = "span " + Math.max(1, Math.ceil((el.offsetHeight + mb) / 4));
  };
  const masRO = new ResizeObserver(es => requestAnimationFrame(() => { for (const e of es) masSpan(e.target); }));
  for (const id of [...ZT, ...ZW, ...ZS, "forcecard", "camcard"]) masRO.observe($(id));
  // three columns + live view on: the Force card and the Camera card are the first two cards of the masonry (no empty space under the shorter one:
  // Dynamic wait and the other cards fill up under it); otherwise they sit in the wrapper on top of the right zone
  WIDE.tri = window.matchMedia("(min-width: 1200px)");
  WIDE.camPlace = () => {
    if (!WIDE.active) return;
    const cam = $("camcard"), f = $("forcecard");
    if (f.parentNode !== WIDE.fc) { f.style.gridRowEnd = cam.style.gridRowEnd = ""; WIDE.fc.append(f, cam); }
  };
  new MutationObserver(WIDE.camPlace).observe($("camcard"), {attributes: true, attributeFilter: ["hidden"]});
  WIDE.tri.addEventListener("change", WIDE.camPlace);
  WIDE.syncCols = () => {
    if (!WIDE.work) return;
    let vis = 0;
    for (const el of WIDE.work.children) {
      if (el.classList && el.classList.contains("card") && !el.hidden && !el.classList.contains("tab-off")) vis++;
    }
    WIDE.work.dataset.n = String(Math.min(3, vis));
  };
  new MutationObserver(ms => {
    let ch = false;
    for (const m of ms) if (m.target.parentNode === WIDE.work) { masSpan(m.target); ch = true; }
    if (ch) WIDE.syncCols();
  }).observe(document.body, {subtree: true, attributes: true, attributeFilter: ["hidden", "class"], attributeOldValue: false});
  WIDE.masSpan = masSpan;
})();
function wideApply() {
  const want = WIDE.mq.matches;
  if (want === WIDE.active) return;
  if (want) {
    const tops = [];
    WIDE.lay.append(WIDE.za, WIDE.zb); WIDE.zb.append(WIDE.top, WIDE.work, WIDE.full);
    for (const [, kids] of WIDE.cols) for (const k of kids) {
      const z = WIDE.zoneOf(k.id);
      if (z === "f" || z === "c") continue; else if (z === "t") tops.push(k); else if (z === "w") WIDE.work.append(k); else WIDE.za.append(k);
    }
    WIDE.fc.append($("forcecard"), $("camcard")); WIDE.zb.insertBefore(WIDE.fc, WIDE.top);
    WIDE.work.prepend(...tops);                      // Dynamic wait, Dynamic lift: the first two cards of the masonry
    WIDE.work.append($("setcard"), $("fwcard"), $("machcard"), $("devcard"));
  } else {
    for (const [col, kids] of WIDE.cols) for (const k of kids) col.append(k);
    WIDE.tailParent.insertBefore($("setcard"), WIDE.tailNext); WIDE.tailParent.insertBefore($("fwcard"), WIDE.tailNext); WIDE.tailParent.insertBefore($("machcard"), WIDE.tailNext); WIDE.tailParent.insertBefore($("devcard"), WIDE.tailNext);
    WIDE.za.remove(); WIDE.zb.remove(); WIDE.top.remove(); WIDE.fc.remove(); WIDE.work.remove(); WIDE.full.remove();
  }
  WIDE.active = want; document.body.classList.toggle("wide-on", want);
  if (want) { WIDE.camPlace(); WIDE.syncCols(); }
  window.dispatchEvent(new Event("resize"));
}
WIDE.mq.addEventListener("change", wideApply);
wideApply();

// ---------- Top-level tab navigation (Overview | Print Tuning | Files & Exposure | System) ----------
const TAB_CARDS = {
  overview:    ["statuscard", "previewcard", "camcard", "forcecard", "platecard", "featcard", "heatcard", "calcard", "gscard"],
  telemetry:   ["telstudio"],
  tuning:      ["tiltcard", "dwcard", "slsetcard", "fancard", "fxcard"],
  files:       ["filescard", "histcard", "slowcard", "excard", "rpcard", "efccard"],
  calibration: ["calstudio"],
  system:      ["setcard", "fwcard", "machcard", "devcard", "xmcard", "zmcard", "wtcard", "calcard", "gscard"]
};
const CARD_PRIMARY_TAB = {
  statuscard: "overview", previewcard: "overview", camcard: "overview", forcecard: "overview", platecard: "overview", featcard: "overview", heatcard: "overview",
  telstudio: "telemetry",
  tiltcard: "tuning", dwcard: "tuning", slsetcard: "tuning", fancard: "tuning", fxcard: "tuning",
  filescard: "files", histcard: "files", slowcard: "files", excard: "files", rpcard: "files", efccard: "files", mxcard: "files",
  calstudio: "calibration",
  setcard: "system", fwcard: "system", machcard: "system", devcard: "system", xmcard: "system",
  zmcard: "system", wtcard: "system", calcard: "overview", gscard: "overview"
};
const ALL_TAB_CARDS = Object.keys(CARD_PRIMARY_TAB);
let curTab = (() => {
  try {
    const t = localStorage.getItem("sgTab");
    return t && TAB_CARDS[t] ? t : "overview";
  } catch (e) { return "overview"; }
})();

function tabAutoOpen(tab) {
  if (!L) return;
  const closed = typeof cardClosedMap === "function" ? cardClosedMap() : {};
  if (tab === "tuning") {
    if (L.tilt && $("slsetcard").hidden && !closed.slsetcard) slsetOpen(true);
    if (L.fan && !FANU.open && !closed.fancard) fanOpen(true);
    if (L.flex && !FX.open && !closed.fxcard) fxOpen(true);
  } else if (tab === "files") {
    if (L.expo && !EX.open && !closed.excard) exOpen(true);
    if (L.expo && L.expo.rp && !RP.open && !closed.rpcard) rpOpen(true);
    if (L.efc && !EFC.open && !closed.efccard) efcOpen(true);
    if (L.mx && !MX.open && !closed.mxcard) mxOpen(true);
  } else if (tab === "telemetry" && typeof telOnTabOpen === "function") {
    telOnTabOpen();
  }
}

// Files & Exposure: Resin Profiles (#rpcard) and Manual Override (#excard) stacked directly (no sub-tab bar)
const EX_STUDIO_IDS = ["rpcard", "excard", "efccard"];
let curExTab = "rpcard";
const exStudioBar = document.createElement("div");
exStudioBar.id = "extabs";
exStudioBar.hidden = true;
function exStudioMount() {
  if (exStudioBar.parentNode) exStudioBar.parentNode.removeChild(exStudioBar);
  for (const cid of EX_STUDIO_IDS) {
    const el = $(cid);
    if (el) el.classList.remove("ex-tab-off");
  }
}
function exStudioSet(id) {
  if (EX_STUDIO_IDS.includes(id)) curExTab = id;
  for (const cid of EX_STUDIO_IDS) {
    const el = $(cid);
    if (el) el.classList.remove("ex-tab-off");
  }
}
function exStudioSyncDots() {}

function tabSet(tab, save = true) {
  if (!TAB_CARDS[tab]) tab = "overview";
  curTab = tab;
  document.body.dataset.tab = tab;
  if (save) { try { localStorage.setItem("sgTab", tab); } catch (e) {} }
  for (const b of $("navtabs").querySelectorAll("button[data-tab]")) {
    const on = b.dataset.tab === tab;
    b.classList.toggle("on", on);
    b.setAttribute("aria-current", on ? "page" : "false");
  }
  const allow = new Set(TAB_CARDS[tab]);
  for (const id of ALL_TAB_CARDS) {
    const el = $(id);
    if (el) el.classList.toggle("tab-off", !allow.has(id));
  }
  exStudioMount();
  exStudioBar.hidden = tab !== "files";
  if (tab === "files") exStudioSet(curExTab);
  tabAutoOpen(tab);
  if (typeof cardApplyOrder === "function") cardApplyOrder(tab);
  if (WIDE.active) {
    WIDE.syncCols();
    requestAnimationFrame(() => {
      for (const el of WIDE.work.children) WIDE.masSpan(el);
      if (tab === "overview") drawChart();
      if (tab === "telemetry" && typeof telOnTabOpen === "function") telOnTabOpen();
    });
  } else if (tab === "overview") {
    requestAnimationFrame(drawChart);
  } else if (tab === "telemetry" && typeof telOnTabOpen === "function") {
    requestAnimationFrame(telOnTabOpen);
  }
}
function tabEnsureCard(id) {
  if (!id || !CARD_PRIMARY_TAB[id]) return;
  if (EX_STUDIO_IDS.includes(id)) exStudioSet(id);
  const allow = TAB_CARDS[curTab] || [];
  if (!allow.includes(id)) tabSet(CARD_PRIMARY_TAB[id]);
}
$("navtabs").addEventListener("click", e => {
  const b = e.target.closest("button[data-tab]");
  if (b) tabSet(b.dataset.tab);
});
// Auto-switch tab when a hidden card is explicitly opened (ignore boot auto-unhide of dwcard / tiltcard / featcard)
const tabOpenObs = new MutationObserver(ms => {
  for (const m of ms) {
    const el = m.target;
    if (el.id === "dwcard" || el.id === "tiltcard" || el.id === "featcard") continue;
    if (!el.hidden && el.classList.contains("tab-off")) tabEnsureCard(el.id);
  }
});
for (const id of ALL_TAB_CARDS) {
  const el = $(id);
  if (el) tabOpenObs.observe(el, {attributes: true, attributeFilter: ["hidden"]});
}
WIDE.mq.addEventListener("change", () => tabSet(curTab, false));
tabSet(curTab, false);

// Slow layers card (the slow tilt set), opened from the Tilt speed card
function slsetOpen(open) {
  $("slsetcard").hidden = !open; $("slsetopen").setAttribute("aria-expanded", open);
  if (open) tiltRender();
}
$("slsetopen").addEventListener("click", () => slsetOpen($("slsetcard").hidden));
$("slsetclose").addEventListener("click", () => slsetOpen(false));
// the cards opened from the Force card stack below it, the one opened last on top (CSS order: smaller = higher)
let STK = 0;
const stackObs = new MutationObserver(ms => { for (const m of ms) { const el = m.target; if (!el.hidden) el.style.order = String(5000000 - ++STK); } });
for (const id of ["gscard", "calcard"]) stackObs.observe($(id), {attributes: true, attributeFilter: ["hidden"]});

// ---------- slow layers (8.20): slow set on the Tilt card, "slowset A B C D E F" ----------
// S = [A, B, C, D, E, F]: return stage 1/2 speed, release stage 1/2 speed, return / release
// stage angle (I200 meaning). libsgtap writes it into both blocks on the listed layers.
const SLDEF = [18, 18, 18, 18, 0, 0];
const SW = {d: null, dirty: false, busy: false, html: {}};
const SDIAL = {sr: [5, 2, 3, false], st: [4, 0, 1, true]};
function sStep(i, dir) {
  const D = SW.d; let v = D[i];
  if (i >= 4) v = dir < 0 && v <= 10 ? 0 : dir > 0 && v < 10 ? 10 : Math.max(10, Math.min(120, 2 * Math.round(v / 2) + 2 * dir));
  else v = Math.max(10, Math.min(144, 2 * Math.round(v / 2) + 2 * dir));
  D[i] = v; SW.dirty = true; tiltRender();
}
const fmtSlow = S => `release ${S[5] > 0 ? `${S[5]}° ${S[2]}/${S[3]}` : S[3]} · return ${S[4] > 0 ? `${S[4]}° ${S[0]}/${S[1]}` : S[0]} °/s`;
function slowRender(fix) {
  const SLo = L && L.slow;
  if (!SLo) { $("slstrip").hidden = true; $("slres").textContent = "Not available"; $("slapply").disabled = $("slreload").disabled = true; return; }
  if (!SW.dirty || !SW.d) SW.d = SLo.set.slice();
  for (const k of Object.keys(SDIAL)) {
    const [ia, i1, i2, ret] = SDIAL[k], html = dialSvg(SW.d, ia, i1, i2, ret, "slow set", "s");
    if (SW.html[k] !== html) { $("dial-" + k).innerHTML = html; SW.html[k] = html; }
  }
  $("slcap-r").textContent = SW.d[5] > 0 ? "Release · two stages" : "Release · one speed";
  $("slcap-t").textContent = SW.d[4] > 0 ? "Return · two stages" : "Return · one speed";
  const two = SW.d[4] > 0 || SW.d[5] > 0;
  $("slapply").disabled = SW.busy || !SW.dirty || (two && !fix);
  $("slreload").disabled = SW.busy || !SW.dirty;
  $("slres").textContent = two && !fix ? "A stage angle needs the two-stage fix (sglog/TILT2)" :
    SW.dirty ? "Changed, not applied" : `Slow set: ${fmtSlow(SLo.set)}`;
  // strip: only while a job with a layer list runs
  const job = L.job && L.job.active, pi = status && status.PrintInfo, tot = pi && pi.TotalLayer;
  const show = !!SLo.file && (job || SLo.on);
  $("slstrip").hidden = !show; $("slstrip").classList.toggle("err", !!SLo.err);
  if (!show) return;
  $("slst1").innerHTML = SLo.err ? `<b style="color: var(--bad)">Layer list error</b> · no slow layers in this print` :
    SLo.on ? `<b>Slow layer</b> · layer ${SLo.layer}${tot ? " of " + tot : ""}` : `<b>Slow layers loaded</b> · layer ${SLo.layer || "–"}${tot ? " of " + tot : ""}`;
  $("slst2").textContent = SLo.err ? `${SLo.file}: ${SLo.err}` :
    `${SLo.file} · ${SLo.nl} slow layer${SLo.nl === 1 ? "" : "s"} · next slow: ${SLo.next || "none"}`;
}
$("slapply").addEventListener("click", async () => {
  SW.busy = true; tiltRender();
  try { await cmd("slowset " + SW.d.join(" ")); SW.dirty = false; toast("Slow set saved on the printer: used from the next slow layer"); }
  catch (e) { toast("Slow set: " + e.message, true); }
  SW.busy = false; tiltRender();
});
$("slreload").addEventListener("click", () => { SW.dirty = false; tiltRender(); });
$("slstbtn").addEventListener("click", () => { const f = L && L.slow && L.slow.file; if (f) slowOpen(f); });
async function tSend(line, done) {
  TL.busy = true; tiltRender();
  try { await cmd(line); TL.sent = true; TL.dirty = true; toast(done); }
  catch (e) { toast("Tilt: " + e.message, true); }
  TL.busy = false; tiltRender();
}
$("tapply").addEventListener("click", () => {
  TL.d[0] = sharedN();
  TL.d = tNorm(TL.d);
  TL.nDirty = false; TL.nVal = null; $("tnapply").hidden = true;
  tSend("tilt " + TL.d.join(" "), "Tilt values sent: applied in the next wait after retract (or now, when idle) and saved on the printer");
});
$("treload").addEventListener("click", () => { TL.dirty = false; TL.sent = false; TL.nDirty = false; TL.nVal = null; tiltRender(); spRender(); });
$("tstock").addEventListener("click", () => { TL.d = TSTOCK.slice(); TL.nVal = TSTOCK[0]; TL.nDirty = TL.nVal !== liveSharedN(); TL.dirty = true; TL.sent = false; tiltRender(); spRender(); });
$("tcon").addEventListener("change", async () => {
  const want = $("tcon").checked;
  TL.busy = true; tiltRender();
  try { await cmd("tiltmode " + (want ? 1 : 0)); toast(want ? "Custom tilt speeds on: applied in the next wait after retract (or now, when idle)" : "Custom tilt speeds off: the stock speeds apply (next wait after retract, or now when idle)"); }
  catch (e) { toast("Tilt: " + e.message, true); $("tcon").checked = !want; }
  TL.busy = false; tiltRender();
});

// ---------- calibration wizard (5 steps: 1. no plate, 2. empty plate, 3-5. 3 weights; fits k + build-plate weight) ----------
const STEADY_N = 15, AVG_N = 25, SD_G = 1.5, SD_RAW_MIN = 80, SD_RAW_MAX = 400, NOLOAD_RAW = 1000, PLATE_MIN_RAW = 4000, PLATE_BUOY_K = 0.27, TIMEOUT_S = 60;
const C = {open: false, firstRun: false, autoChecked: false, autoPaused: false, step: 0, noplate: null, plate: null, pts: [{}, {}, {}], cap: null, autoWas: true, result: null, last: ""};
const STEPS = [{kind: "noplate"}, {kind: "plate"}, {kind: "load", i: 0}, {kind: "load", i: 1}, {kind: "load", i: 2}];
const lsGet = k => { try { return localStorage.getItem(k); } catch (e) { return null; } };
const lsSet = (k, v) => { try { localStorage.setItem(k, v); } catch (e) {} };

// ---------- feature overview (Status card bottom): what is on / off, switches, collapsible ----------
// Rows come from live.json; the pill is a switch (same commands and checks as the cards), the name opens the card.
const FEAT = {open: true, html: "", busy: false};
const TILT_STOCK = [50, 36, 36, 36, 36, 0, 0, 72, 72, 72, 72, 0, 0];
const featSend = async (what, lines, after) => {
  if (FEAT.busy) return;
  FEAT.busy = true;
  try { for (const l of lines) await cmd(l); toast(after); } catch (e) { toast(what + ": " + e.message, true); }
  FEAT.busy = false; featRender(true);
};
function featRows() {
  const H = heat(), W = wait(), T = L && L.tilt, S = L && L.slow, J = L && L.job;
  const z = H && H.zopt !== undefined ? ` ${H.zopt}` : "";
  const hl = (pre, hp, zz) => `heat ${pre} ${H.tpre} ${hp} ${H.tprint}` + (zz !== undefined ? ` ${zz}` : z);
  const wl = (dw, wh) => waitLine(dw, wh, W.grad, W.win, W.min, W.db, W.wt);
  const g = [];
  const heating = [];
  if (H && hasHeater(H)) {
    heating.push({key: "pre", name: "Pre-heat", on: !!H.pre, val: `${H.tpre} °C` + (H.state === 3 ? " · heating" : ""),
      dis: H.printing && !H.pre ? "Pre-heat is not possible while printing" : "", open: () => heatOpen(true),
      note: H.mix !== undefined ? {label: "Resin mixing", on: !!H.mix, dis: !H.mix && H.printing ? "Mixing is not possible while printing" : !H.mix && H.zmove ? "The plate is moving" : "",
        go: () => { const min = Math.max(1, Math.floor(+$("hmin").value) || 10);
          featSend("Resin mixing", [H.mix ? "mix 0" : `mix ${min}`], H.mix ? "Mixing stopped" : `Mixing for ${min} min`); }} : null,
      go: () => featSend("Pre-heat", [hl(H.pre ? 0 : 1, H.hp)], "Pre-heat " + (H.pre ? "off" : "on"))});
    heating.push({key: "hp", name: "Heating during print", on: !!H.hp, val: `${H.tprint} °C`, open: () => heatOpen(true),
      note: W ? {label: "Wait & heat", on: !!W.wh, dis: !H.hp ? "Switch heating during print on to change this" : !W.heat_ok ? "Heating control is not available" : "",
        go: () => featSend("Wait & heat", [wl(W.dw, W.wh ? 0 : 1)], "Wait & heat " + (W.wh ? "off" : "on"))} : null,
      go: () => featSend("Heating during print", [hl(H.pre, H.hp ? 0 : 1)].concat(H.hp && W && W.wh ? [wl(W.dw, 0)] : []),
                         "Heating during print " + (H.hp ? "off" : "on"))});
    g.push({t: "Heating", rows: heating});
  } else if (H && H.mix !== undefined) {
    const min = Math.max(1, Math.floor(+$("hmin").value) || 10);
    heating.push({key: "mix", name: "Resin mixing", on: !!H.mix,
      val: H.mix ? (H.mix === 1 ? "going to Z low" : `${fmtT(Math.max(0, H.mixleft) * 1000)} left · stroke ${H.mixn + 1}`) : `${min} min · Z ${H.mixlo.toFixed(0)}–${H.mixhi.toFixed(0)} mm`,
      dis: !H.mix && H.printing ? "Mixing is not possible while printing" : !H.mix && H.zmove ? "The plate is moving" : "",
      open: () => heatOpen(true),
      go: () => { const m = Math.max(1, Math.floor(+$("hmin").value) || 10);
        featSend("Resin mixing", [H.mix ? "mix 0" : `mix ${m}`], H.mix ? "Mixing stopped" : `Mixing for ${m} min`); }});
    g.push({t: "Resin", rows: heating});
  }
  const tilt = [];
  const tcard = () => tiltTab("spd", true);
  if (T && T.cv && !T.cnone) {       // custom speeds: ON = the values of the Tilt speed card (or Dynamic lift on), OFF = stock
    const cv = T.cv;
    tilt.push({key: "tcs", name: "Tilt Custom Speed", on: !!T.cust, val: `N ${cv[0]} · ${cv[1]}/${cv[2]} · ${cv[3]}/${cv[4]} deg/s`, open: tcard,
      go: () => featSend("Tilt Custom Speed", ["tiltmode " + (T.cust ? 0 : 1)], "Tilt Custom Speed " + (T.cust ? "off: stock speeds" : "on"))});
  }
  if (W) {
    const weSum = W.en > 0 ? ` · L1–${W.en}: ${(W.emin || 2).toFixed(1)}–${(W.emax || 20).toFixed(0)} s` : "";
    tilt.push({key: "dw", name: "Dynamic wait", on: !!W.dw,
      val: `< ${W.grad.toFixed(2)} g over ${W.win.toFixed(1)} s · ${W.min.toFixed(1)}–${(W.maxw || 45).toFixed(0)} s${weSum}`, open: () => { waitOpen(true); $("dwcard").scrollIntoView({behavior: "smooth", block: "nearest"}); },
      go: () => featSend("Dynamic wait", [wl(W.dw ? 0 : 1, W.wh)], "Dynamic wait " + (W.dw ? "off" : "on"))});
  }
  const DLv = L && L.dl;
  if (DLv) tilt.push({key: "dl", name: "Dynamic lift", on: !!DLv.on, val: `max ${DLv.lim} g (steady ${dlLow(DLv.lim)}–${DLv.lim} g)`, open: () => tiltTab("dl", true),
    dis: !DLv.on && !DLv.fix ? "Needs the two-stage fix" : "",
    go: () => featSend("Dynamic lift", [dlLine(!DLv.on, DLv)], "Dynamic lift " + (DLv.on ? "off" : "on"))});
  const SPv = L && L.peel;
  if (SPv && SPv.ok) {
    const spVisTxt = SPv.vis ? "on" : "off";
    const spval = SPv.on
      ? `min ${SPv.min}° · base 140° (${SPv.bl}L) · gate ${spVisTxt} · +${SPv.win}° / ${SPv.grad}%` + (SPv.sn > 0 ? ` · −${SPv.sav.toFixed(0)}° avg` : "")
      : `stock 140° · gate ${spVisTxt} (observe)`;
    tilt.push({key: "sp", name: "Dynamic Tilt", on: !!SPv.on, val: spval, open: () => spOpen(true),
      go: () => featSend("Dynamic Tilt", [spLine(!SPv.on, SPv)],
                         "Dynamic Tilt " + (SPv.on ? "off (stock 140°)" : "on"))});
  }
  if (S) tilt.push({key: "slow", name: "Slow layers", on: !!S.en, idle: !S.file, open: () => slowOpen(S.file || null),
    val: S.err ? "layer list error" : !S.file ? "no print file yet" : S.nl ? `${S.file}: ${S.nl} layer${S.nl === 1 ? "" : "s"}` + (S.next ? ` · next ${S.next}` : "") : "no list for this file",
    note: S.beep !== undefined ? {label: "Beep before slow layers", on: !!S.beep, dis: S.en ? "" : "Switch slow layers on to change this",
      go: () => featSend("Beep", ["slowbeep " + (S.beep ? 0 : 1)], "Beep before slow layers " + (S.beep ? "off" : "on"))} : null,
    go: () => featSend("Slow layers", ["slowlayers " + (S.en ? 0 : 1)], "Slow layers " + (S.en ? "off" : "on"))});
  if (tilt.length) g.push({t: "Tilt", rows: tilt});
  const E = L && L.expo, M = L && L.mx, exrows = [];
  if (E) {
    if (EX.wasJob && !E.job) EX.last = null;                     // an override ends with the job (times set before a job end with that job)
    EX.wasJob = !!E.job;
    const eon = !!(E.bon || E.non);
    const botDone = !!(E.job && E.layer >= 0 && E.layer >= E.bot + E.trans);
    const rawMem = EX.last || exMem;
    const effMem = (() => {
      if (!rawMem) return null;
      if (!botDone) return rawMem;
      const m = rawMem.match(/^expo \S+ (\S+)$/);
      return m && m[1] !== "-" ? `expo - ${m[1]}` : null;
    })();
    exrows.push({key: "mex", name: "Manual Exposure", on: eon, open: () => exOpen(true),
      val: eon ? [E.bon && !botDone ? `bottom ${exFmt(E.b)}` : "", E.non ? `normal ${exFmt(E.n)}` : ""].filter(Boolean).join(" · ") : E.job ? "times from the file" : "set before or during a print",
      dis: M && M.on ? "Multi Exposure is on: switch it off first" : !E.mode ? "The app is in a different exposure mode here" : (!eon && !effMem && !((EX.bd && !botDone) || EX.nd) ? (botDone ? "Bottom layers already printed: set a normal exposure time in the Manual Exposure card first" : "Type the exposure times in the Manual Exposure card first") : ""),
      go: () => eon ? featSend("Manual Exposure", ["expo off"], "Manual exposure off: back to the file") : ((EX.bd && !botDone) || EX.nd) ? exApply() : featSend("Manual Exposure", [effMem], "Manual exposure on" + (E.job ? "" : ": from the first layer of the next job"))});
  }
  if (E && E.rp) {
    const R = E.rp, pick = R.name || (RP.list.some(p => p.name === localStorage.getItem("sgresin")) ? localStorage.getItem("sgresin") : RP.list.length ? RP.list[0].name : "");
    exrows.push({key: "rpr", name: "Resin profile", on: !!R.name, open: () => rpOpen(true),
      val: R.name ? `${R.name} · ${R.n} thickness${R.n === 1 ? "" : "es"}` : "exposure times per layer thickness",
      dis: M && M.on ? "Multi Exposure is on: switch it off first" : !R.name && !pick ? "Create a profile in the Resin profiles card first" : "",
      go: () => featSend("Resin profile", [R.name ? "resin off" : "resin " + pick], R.name ? "Resin profile off: the times of the file" : "Resin profile on: " + pick)});
  }
  if (M) {
    const man = mxMan();
    exrows.push({key: "mxe", name: "Multi Exposure", on: !!M.on && !man, open: () => mxOpen(true),
      val: M.on ? M.t.map(mxf).join(" · ") + " s" : "own UV time per screen quadrant",
      dis: man ? "Manual Exposure is on: switch it off first" : "",
      go: async () => { if (MX.dirty) { clearTimeout(MX.tmr); await mxSend(); }       // typed times first, then the switch
        featSend("Multi Exposure", [M.on ? "mx off" : "mx on"], M.on ? "Multi Exposure off: back to the file" : "Multi Exposure on: from the next print layer"); }});
  }
  const EF = L && L.efc;
  if (EF) {
    const mnames = ["2-Stage", "Erosion", "Edge Dim"];
    const evals = EF.on
      ? (EF.cal ? `Cal 6-zone (${mnames[EF.mode] || "2-Stage"})` : `${mnames[EF.mode] || "2-Stage"} · ${(EF.inset / 1000).toFixed(2)} mm`)
      : "bottom & transition edge compensation";
    exrows.push({key: "efc", name: "Elephant Foot", on: !!EF.on, open: () => efcOpen(true),
      val: evals,
      go: () => featSend("Elephant Foot", [EF.on ? "efc off" : "efc on"], EF.on ? "Elephant Foot Compensation off" : "Elephant Foot Compensation on")});
  }
  if (exrows.length) g.push({t: "Exposure", rows: exrows});
  const FN = L && L.fan;
  if (FN && FN.ok) {
    const fval = FN.en
      ? `manual ${FN.speed}%` + (FN.pct > 0 ? ` · now ${FN.pct}%` : "")
      : `stock 100%` + (FN.pct > 0 ? ` · now ${FN.pct}%` : "");
    g.push({t: "Cooling", rows: [{key: "fan", name: "Cooling Fan", on: !!FN.en, val: fval, open: () => fanOpen(true),
      go: () => featSend("Cooling Fan", [`fan set ${FN.en ? 0 : 1} ${FN.speed}`],
                         "Cooling Fan " + (FN.en ? "off (stock)" : `manual ${FN.speed}%`))}]});
  }
  const detOn = typeof telDetachAlertOn === "function" ? telDetachAlertOn() : true;
  g.push({t: "Safety", rows: [{key: "det", name: "Detach Alert", on: detOn,
    val: detOn ? "live popup + Pause Print" : "Telemetry banner only",
    open: () => { if (typeof tabSet === "function") tabSet("telemetry"); },
    go: () => {
      if (typeof telSetDetachAlert === "function") telSetDetachAlert(!detOn);
      toast("Detach Alert popup " + (!detOn ? "on" : "off"));
      featRender(true);
    }}]});
  return g;
}
function featRender(force) {
  exStudioSyncDots();
  featSelCheck();
  const g = featRows(), rows = g.flatMap(x => x.rows);
  if ($("featcard")) $("featcard").hidden = !rows.length;
  $("feat").hidden = !rows.length;
  if (!rows.length) return;
  const on = rows.filter(r => r.on === true).length, off = rows.filter(r => r.on === false).length, cu = rows.filter(r => r.tag === "custom").length;
  $("fcount").innerHTML = `<b>${on} active</b>` + (cu ? ` · ${cu} custom` : "");
  if (!$("slowcard").hidden) slbeepSync();                  // the card switch shows the same setting
  $("featlist").hidden = false;
  $("fxm").hidden = !(L && L.xm);
  const FEAT_TIPS = {
    pre:  ["Pre-heat", "Warms the resin vat to your target temperature before starting a print job (16K built-in heater). Click to open Heater settings."],
    hp:   ["Heating during print", "Maintains the target resin temperature throughout the print job by pulsing the built-in heater when needed. Click to open Heater settings."],
    mix:  ["Resin mixing", "Cycles the build plate smoothly through the vat for the chosen duration to stir settled pigments before printing."],
    tcs:  ["Tilt Custom Speed", "Replaces the printer's stock tilt speeds with your custom two-stage release and return profiles for early (1–N) and normal layers."],
    dw:   ["Dynamic wait", "Uses the strain gauge to start UV exposure the moment resin squish settles below your threshold instead of waiting a fixed slicer delay."],
    dl:   ["Dynamic lift", "Starts each release gently (down to 10 °/s) and jumps to fast stage-2 speed as soon as separation is confirmed, staying under your peel force limit."],
    sp:   ["Dynamic Tilt", "Stops the tilt release early once separation and follow-through angle are confirmed, skipping unnecessary empty travel up to 140°."],
    slow: ["Slow layers", "Applies the dedicated slow tilt speed set to specific layer ranges configured for the active print file."],
    mex:  ["Manual Exposure", "Overrides the print file's bottom and/or normal exposure times on the fly without re-slicing. Resets automatically when the job finishes."],
    rpr:  ["Resin profile", "Automatically matches each layer's exact thickness to your saved exposure time, max wait ceiling, and UV Power % PWM."],
    mxe:  ["Multi Exposure", "Splits the LCD into 4 independent exposure quadrants in a single print so you can calibrate resin exposure times in one run."],
    efc:  ["Elephant Foot", "Automatically compensates bottom and transition layers to eliminate bottom flare/over-exposure while preserving bed adhesion."],
    fan:  ["Cooling Fan", "Drives the UV cooling fan with silent 25 kHz PWM and lets you override automatic cooling with a custom fixed speed."],
    det:  ["Plate Detachment Alert", "Monitors live peel telemetry during a print and shows an immediate popup with a Pause Print button if early angle collapse, low stress, or consecutive No-Peel indicates detachment from the build plate."]
  };
  const NOTE_TIPS = {
    pre:  ["Resin mixing", "Cycles the build plate smoothly through the vat to stir settled pigments before printing."],
    hp:   ["Wait & heat", "Pulses the vat heater specifically during the wait-after-retract pause and switches it off cleanly before UV exposure begins."],
    slow: ["Beep before slow layers", "Sounds a short buzzer beep right before a configured slow-layer range starts (debug aid)."]
  };
  const rowHtml = r => {
    const tip = FEAT_TIPS[r.key] || [r.name, ""];
    const swTipD = r.dis ? r.dis : `Toggle ${r.name} ${r.on ? "off" : "on"}.`;
    const right = r.tag ? `<span class="ftag ${r.tag}">${r.tag.toUpperCase()}</span>` :
      `<button class="fsw ${r.on ? "on" : "off"}" role="switch" aria-checked="${r.on}" data-sw="${r.key}" aria-label="${esc(r.name)} ${r.on ? "on" : "off"}"` +
      ` data-tip-t="${esc(r.name)}" data-tip-d="${esc(swTipD)}"${r.dis ? " disabled" : ""}><i></i></button>`;
    const ntip = r.note ? (NOTE_TIPS[r.key] || [r.note.label, ""]) : null;
    const note = r.note ? `<label class="fnote${r.note.dis ? " dis" : ""}" data-tip-t="${esc(ntip[0])}" data-tip-d="${esc(r.note.dis ? r.note.dis : ntip[1])}"><span>${esc(r.note.label)}</span>` +
      `<input type="checkbox" role="switch" data-note="${r.key}"${r.note.on ? " checked" : ""}${r.note.dis ? " disabled" : ""}></label>` : "";
    return `<div class="frow${r.on === false ? " off" : ""}"><div class="ftop"><button class="fname" data-open="${r.key}" data-tip-t="${esc(tip[0])}" data-tip-d="${esc(tip[1])}">` +
      `<b>${esc(r.name)}</b>${r.val ? `<span>${esc(r.val)}</span>` : ""}</button>${right}</div>${note}</div>`;
  };
  const grp = x => `<div class="fgrp"><div class="flabel">${esc(x.t)}</div>${x.rows.map(rowHtml).join("")}</div>`;
  const html = `<div class="fcol">${g.map(grp).join("")}</div>`;
  if (force || html !== FEAT.html) { $("featlist").innerHTML = html; FEAT.html = html; }
  FEAT.rows = rows;
}
$("featlist").addEventListener("click", e => {
  const sw = e.target.closest("[data-sw]"), op = e.target.closest("[data-open]");
  const row = k => (FEAT.rows || []).find(r => r.key === k);
  if (sw && !sw.disabled) { const r = row(sw.dataset.sw); if (r) r.go(); }
  else if (op) { const r = row(op.dataset.open); if (r && r.open) r.open(); }
});
// a feature clicked in the Features card: the page scrolls to its card and the card takes the green of the "on" switches, fading out in
// 10 s (CSS animation fselfade; class removed at its end); the card of a feature that is OFF is greyed instead (.fsoff, no fade). The open
// handlers above run first: this listener sits on the parent.
const FEAT_CARD = {pre: "heatcard", hp: "heatcard", mix: "heatcard", fan: "fancard", det: "telstudio", sp: "tiltcard", tcs: "tiltcard", dw: "dwcard", dl: "tiltcard", slow: "slowcard", mex: "excard", rpr: "rpcard", efc: "efccard", mxe: "mxcard", log: "histcard",
                   xmopen: "xmcard", zmopen: "zmcard", fxopen: "fxcard"}, FEAT_KEY = {};
let FSEL = null;                                           // {id, key}: the card in focus is greyed because its feature is off
function featFocus(id, key, off) {
  if (typeof tabEnsureCard === "function") tabEnsureCard(id);
  const c = $(id);
  for (const o of document.querySelectorAll(".card.fsel, .card.fsoff")) if (o !== c) o.classList.remove("fsel", "fsoff");
  FSEL = null;
  if (!c || c.hidden) return;
  c.classList.remove("fsel", "fsoff"); void c.offsetWidth;   // restart the fade when the same card is picked again
  c.classList.add(off ? "fsoff" : "fsel");
  if (off) FSEL = {id, key};
  requestAnimationFrame(() => c.scrollIntoView({behavior: "smooth", block: "start"}));
}
// the greyed card of an off feature: green (fading) once the feature is switched on, plain when the card is closed
function featSelCheck() {
  if (!FSEL) return;
  const c = $(FSEL.id), r = (FEAT.rows || []).find(x => x.key === FSEL.key);
  if (!c || c.hidden) { if (c) c.classList.remove("fsoff"); FSEL = null; }
  else if (r && r.on !== false && !r.idle) { c.classList.remove("fsoff"); void c.offsetWidth; c.classList.add("fsel"); FSEL = null; }
}
document.addEventListener("animationend", e => { if (e.animationName === "fselfade") e.target.classList.remove("fsel"); });
document.addEventListener("click", e => {          // the Features rows and the buttons of the Developer / Settings cards
  const b = e.target.closest("[data-open], #xmopen, #zmopen, #fxopen");
  if (!b) return;
  const key = b.dataset.open || FEAT_KEY[b.id], r = key && (FEAT.rows || []).find(x => x.key === key);
  featFocus(FEAT_CARD[b.dataset.open || b.id], key, !!r && (r.on === false || !!r.idle));
});
$("featlist").addEventListener("change", e => {
  const n = e.target.closest("[data-note]");
  if (n && !n.disabled) { const r = (FEAT.rows || []).find(x => x.key === n.dataset.note); if (r && r.note && !r.note.dis) r.note.go(); }
});

// ---------- gauge sync (sgtilt.c "gsync ON AUTO OFFSET_MS" / "gsync search") ----------
// The release starts a fixed time after a gauge request: removes the beat in the peel peaks. The card edits a draft.
const GS = {open: false, busy: false, dirty: false, d: null};
const gsync = () => L && L.gsync ? L.gsync : null;
function gsOpen(open) {
  const G = gsync();
  if (open && !G) return toast("Gauge sync is not available (logger not running, or an older library)", true);
  GS.open = open; $("gscard").hidden = !open; $("gsopen").setAttribute("aria-expanded", open);
  if (open) { GS.d = {on: !!G.on, auto: !!G.auto, off: G.off}; GS.dirty = false; gsRender(); }
}
function gsRender() {
  const G = gsync();
  $("gsopen").hidden = !G;
  if (!G) { if (GS.open) gsOpen(false); return; }
  if (!GS.open) return;
  if (!GS.dirty) GS.d = {on: !!G.on, auto: !!G.auto, off: G.off};
  GS.d.on = !!G.on;                                              // the On / Off status line is the switch (no draft any more)
  const d = GS.d, st = ["", "SEARCHING", "FOUND", "MANUAL"][G.state] || "";
  $("gsstate").textContent = !G.on ? "Off" : G.paused ? `Search paused (Dynamic lift on) · offset ${G.off} ms` : G.state === 1 ? `Searching ${Math.min(8, Math.ceil(G.pos / 2))} / 8` :
    G.state === 2 ? `Offset found: ${G.off} ms` : G.state === 3 ? `Manual offset: ${G.off} ms` : "On · waiting for a job";
  $("gsstate").className = "status" + (G.on ? " printing" : "");
  $("gssub").textContent = G.fix ? "Sync the release to the gauge reading · removes the beat in the peel peaks" : "Needs the two-stage fix (sglog/TILT2)";
  $("gson").checked = d.on; $("gsauto").checked = d.auto; $("gsoff").value = d.off;
  $("gson").disabled = !G.fix && !G.on;
  $("gsoff").disabled = d.auto; for (const b of document.querySelectorAll("#gscard [data-gs]")) b.disabled = d.auto;
  $("gspoll").textContent = G.poll ? G.poll.toFixed(1) + " ms" : "–";
  $("gscost").textContent = G.n ? `+${(G.avg / 1000).toFixed(2)} s` : "+0.1 s";
  $("gsnote").textContent = G.paused ? "The automatic search is paused while Dynamic lift is on: Dynamic lift changes the start speed from layer to layer, and the search compares neighbouring layers. The offset stays in use (the releases are still held for the poll clock); the search runs again, once per job, when Dynamic lift is off." : G.state === 1 ? "Trying one offset per layer between reference layers (about 17 layers); the offset with the highest logged peel peak relative to its neighbours is kept." :
    "The release starts a fixed time after a gauge request, so every layer is read at the same instants after the start of the release. The logged peak stays lower than the true one, by the same amount on every layer.";
  $("gslive").innerHTML = G.on && G.n ? `Gauge poll <b>${G.poll.toFixed(1)} ms</b> · last release delayed <b>${G.delay} ms</b> (average ${G.avg} ms) · ${G.n} releases this job` : "";
  const r = G.ratio || [], mx = Math.max(0, ...r), show = G.state === 2 && mx > 0;
  $("gschart").hidden = !show;
  if (show) {
    const w = $("gsbars").clientWidth || 520, bw = (w - 20) / r.length, base = 60;
    $("gsbars").setAttribute("viewBox", `0 0 ${w} 80`);
    $("gsbars").innerHTML = `<line x1="0" y1="${base + .5}" x2="${w - 20}" y2="${base + .5}" stroke="var(--axis)"/>` + r.map((v, i) => {
      const h = v / mx * (base - 6), best = v === mx;
      return `<rect x="${(i * bw + 3).toFixed(1)}" y="${(base - h).toFixed(1)}" width="${(bw - 6).toFixed(1)}" height="${h.toFixed(1)}" fill="${best ? "var(--cgreen)" : "var(--swoff)"}"></rect>` +
        `<text x="${(i * bw + bw / 2).toFixed(1)}" y="76" fill="var(--muted2)" font-size="11" text-anchor="middle">${Math.round(i * G.poll / 8)}</text>`;
    }).join("");
  }
  $("gssearch").disabled = GS.busy || !G.on || !G.auto || !G.fix || G.paused;
  $("gsapply").disabled = GS.busy || !GS.dirty;
}
$("gsopen").addEventListener("click", () => gsOpen(!GS.open));
$("gsclose").addEventListener("click", () => gsOpen(false));
for (const id of ["gson", "gsauto"]) $(id).addEventListener("change", () => { GS.d[id === "gson" ? "on" : "auto"] = $(id).checked; GS.dirty = true; gsRender(); });
$("gsoff").addEventListener("input", () => { GS.d.off = Math.max(0, Math.min(999, Math.round(+$("gsoff").value || 0))); GS.dirty = true; gsRender(); });
for (const b of document.querySelectorAll("#gscard [data-gs]")) b.addEventListener("click", () => {
  GS.d.off = Math.max(0, Math.min(999, GS.d.off + +b.dataset.gs)); GS.dirty = true; gsRender(); });
$("gsapply").addEventListener("click", async () => {
  GS.busy = true; gsRender();
  try { await cmd(`gsync ${GS.d.on ? 1 : 0} ${GS.d.auto ? 1 : 0} ${GS.d.off}`); GS.dirty = false; toast("Gauge sync saved on the printer"); }
  catch (e) { toast("Gauge sync: " + e.message, true); }
  GS.busy = false; gsRender();
});
$("gssearch").addEventListener("click", async () => {
  GS.busy = true; gsRender();
  try { await cmd("gsync search"); toast("Search starts with the next layers"); } catch (e) { toast("Gauge sync: " + e.message, true); }
  GS.busy = false; gsRender();
});
const W = i => parseDec($("w" + i).value);
const robustStats = a => {
  const s = a.slice().sort((x, y) => x - y);
  const n = s.length, trim = n >= 10 ? Math.floor(n * 0.15) : 0;
  const mid = s.slice(trim, n - trim);
  const m = mid.reduce((x, y) => x + y, 0) / mid.length;
  const med = n % 2 ? s[n >> 1] : 0.5 * (s[(n >> 1) - 1] + s[n >> 1]);
  const ad = s.map(x => Math.abs(x - med)).sort((x, y) => x - y);
  const mad = n % 2 ? ad[n >> 1] : 0.5 * (ad[(n >> 1) - 1] + ad[n >> 1]);
  return [m, mad * 1.4826];                           // trimmed mean + robust σ (ignores CS1237 spikes)
};
const sdRawLim = k => Math.min(SD_RAW_MAX, Math.max(SD_RAW_MIN, Math.round(SD_G * k)));

[0, 1, 2].forEach(i => { $("w" + i).value = lsGet("sgweb.w" + i) || "";
  $("w" + i).addEventListener("input", () => { lsSet("sgweb.w" + i, $("w" + i).value); calRender(); }); });

function calRender() {
  if (!C.open) return;
  const cal = L && L.cal;
  const plInfo = cal && cal.plate >= 50
    ? ` · build plate ${cal.plate.toFixed(0)} g (peel floor ${cal.pmin.toFixed(0)} g)`
    : cal && cal.pmin > 0 ? ` · peel floor ${cal.pmin.toFixed(0)} g (default)` : "";
  $("calcur").textContent = L ? `${cal && cal.done ? "Current" : "Default (not calibrated yet)"}: ${L.k} raw/g${plInfo}` +
    (C.last ? ` · last calibration ${C.last} UTC` : "") : "";
  const uncal = !!(cal && !cal.done && !cal.skip);
  $("calfirst").hidden = !(C.firstRun || uncal);
  $("calskip").hidden = !(C.firstRun || uncal);
  const busy = (L && L.job && L.job.active) || (status && curStatus() !== 0);
  const allW = [0, 1, 2].every(i => W(i) > 0);
  const sameW = allW && (W(0) === W(1) || W(1) === W(2) || W(0) === W(2));
  $("steps").innerHTML = STEPS.map((s, n) => {
    const v = s.kind === "noplate" ? C.noplate : s.kind === "plate" ? C.plate : C.pts[s.i].load;
    const w = s.kind === "load" ? W(s.i) : 0;
    const lbl = s.kind === "noplate" ? "Printer without build plate" :
                s.kind === "plate" ? "Mounted empty build plate" :
                `Weight ${s.i + 1}` + (w ? ` · ${w} g` : "");
    const cls = n < C.step ? "done" : n === C.step && !C.result ? "cur" : "";
    return `<li class="${cls}"><span class="n">${n < C.step ? "✓" : n + 1}</span>` +
      `<span>${lbl}</span>` +
      `<span class="v">${v != null ? Math.round(v).toLocaleString("en-US") : ""}</span></li>`;
  }).join("");
  const st = STEPS[C.step];
  const needW = st && st.kind === "load" && (!allW || sameW);
  let ins;
  if (C.result) ins = "Done. Check the sensor calibration and build-plate weight below, then apply or close.";
  else if (busy) ins = "The printer is busy. Calibrate while it is idle.";
  else if (st.kind === "noplate") ins = "Step 1/5 — Remove the build plate completely from the Z arm. Hands off, then press Capture.";
  else if (st.kind === "plate") ins = "Step 2/5 — Mount the <b>dry, empty</b> build plate (no resin or weights on it) and lock the handle. Hands off, then press Capture.";
  else if (!allW) ins = "Enter the three reference weights in grams above (as different as possible, e.g. 200, 500, 1000).";
  else if (sameW) ins = "The three weights must all be different (no duplicate values).";
  else if (st.i === 0) ins = `Step 3/5 — Place <b>${W(0)} g</b> in the middle of the mounted build plate. Let go, then press Capture.`;
  else ins = `Step ${st.i + 3}/5 — Replace Weight ${st.i} with <b>${W(st.i)} g</b> in the middle of the build plate (only ${W(st.i)} g on the plate). Let go, then press Capture.`;
  $("instr").innerHTML = ins;
  $("calgo").disabled = !!C.cap || !!C.result || busy || needW || !ST.sensor.ok;
  $("calgo").textContent = C.cap ? "Measuring…" : !st ? "Capture" :
    st.kind === "noplate" ? "Capture without plate" :
    st.kind === "plate" ? "Capture build plate" : `Capture weight ${st.i + 1}`;
  $("calback").disabled = !!C.cap || (C.step === 0 && !C.result);
  $("calbtns").hidden = !!C.result;
}

function calCapture() {
  if (C.open && AUTH.in && C.autoWas && !C.autoPaused) {
    C.autoPaused = true;
    cmd("auto 0").catch(e => toast("Could not pause auto-tare: " + e.message, true));
  }
  C.cap = {from: lastSeq, phase: "steady", t0: Date.now(), vals: []};
  $("progtxt").textContent = "Waiting for a steady reading…";
  $("bar").style.width = "0";
  calRender();
}

// called on every poll: advances a running capture with the new readings
function calTick() {
  const c = C.cap;
  if (!c || !L) return;
  const k = Math.abs(L.k) || 100.33, sdLim = sdRawLim(k);
  if ((Date.now() - c.t0) / 1000 > TIMEOUT_S) {
    C.cap = null; $("progtxt").innerHTML = `<span class="warn-txt">No steady reading in ${TIMEOUT_S} s. Keep everything still and try again.</span>`;
    return calRender();
  }
  const fresh = readings.filter(r => r[0] > c.from).map(r => r[2]);
  if (c.phase === "steady") {
    const last = fresh.slice(-STEADY_N);
    if (last.length < STEADY_N) return;
    const sd = robustStats(last)[1];
    if (sd > sdLim) { $("progtxt").textContent = `Waiting for a steady reading… (moving ±${(sd / k).toFixed(1)} g)`; return; }
    c.phase = "avg"; c.from = readings[readings.length - 1][0];
    return;
  }
  const vals = fresh.slice(0, AVG_N);
  $("bar").style.width = (vals.length / AVG_N * 100) + "%";
  $("progtxt").textContent = `Averaging ${vals.length} / ${AVG_N} readings…`;
  if (vals.length < AVG_N) return;
  const [m, sd] = robustStats(vals);
  if (sd > sdLim) { c.phase = "steady"; c.from = readings[readings.length - 1][0]; return; }
  const st = STEPS[C.step];
  C.cap = null;
  if (st.kind === "noplate") {
    C.noplate = m;
    $("progtxt").textContent = `Captured without plate: ${Math.round(m).toLocaleString("en-US")} raw (±${(sd / k).toFixed(2)} g)`;
  } else if (st.kind === "plate") {
    if (Math.abs(m - C.noplate) < PLATE_MIN_RAW) {
      $("progtxt").innerHTML = `<span class="warn-txt">Build plate not detected (only ${Math.abs((C.noplate - m) / k).toFixed(1)} g change). Mount the empty build plate and try again.</span>`;
      return calRender();
    }
    C.plate = m;
    $("progtxt").textContent = `Captured build plate: ${Math.round(m).toLocaleString("en-US")} raw (±${(sd / k).toFixed(2)} g) · plate Δ ${Math.round(C.noplate - m).toLocaleString("en-US")} raw (~${Math.abs((C.noplate - m) / k).toFixed(0)} g)`;
  } else {
    if (Math.abs(m - C.plate) < NOLOAD_RAW) {
      $("progtxt").innerHTML = `<span class="warn-txt">No load seen on plate (only ${((C.plate - m) / k).toFixed(1)} g). Is Weight ${st.i + 1} on the plate?</span>`;
      return calRender();
    }
    const p = C.pts[st.i];
    p.zero = C.plate; p.load = m; p.w = W(st.i);
    $("progtxt").textContent = `Captured weight ${st.i + 1}: ${Math.round(m).toLocaleString("en-US")} raw (±${(sd / k).toFixed(2)} g) · change ${Math.round(C.plate - m).toLocaleString("en-US")} raw`;
  }
  C.step++;
  if (C.step === STEPS.length) calResult();
  calRender();
}

function calResult() {
  const P = C.pts.map(p => ({w: p.w, d: C.plate - p.load, zero: C.plate, load: p.load}));
  const n = P.length, sx = P.reduce((a, p) => a + p.w, 0), sy = P.reduce((a, p) => a + p.d, 0);
  const sxx = P.reduce((a, p) => a + p.w * p.w, 0), sxy = P.reduce((a, p) => a + p.w * p.d, 0);
  const den = n * sxx - sx * sx;
  if (Math.abs(den) < 1e-9) { $("calres").innerHTML = `<p class="warn-txt">The three weights must not all be the same.</p>`; return; }
  const k = (n * sxy - sx * sy) / den, off = (sy - k * sx) / n;
  const kValid = Math.abs(k) >= 1 && Math.abs(k) <= 100000;
  const dPlate = C.noplate - C.plate;
  const plate_g = kValid ? dPlate / k : 0;
  const plateOk = plate_g >= 50 && plate_g <= 5000;
  const peak_min = Math.min(800, Math.max(80, plate_g * PLATE_BUOY_K));
  const rows = P.map(p => ({...p, ki: p.d / p.w, reads: p.d / k, err: p.d / k - p.w}));
  const maxErr = Math.max(...rows.map(r => Math.abs(r.err))), maxRel = Math.max(...rows.map(r => Math.abs(r.err) / r.w));
  const good = maxRel < 0.01 && Math.abs(off / k) < 2 && plateOk && kValid;
  C.result = {k, plate_g, dPlate, peak_min, plateOk, kValid, offset_g: off / k, max_err_g: maxErr, rows};
  $("calres").innerHTML =
    `<div class="label" style="margin-top:6px">Result</div>` +
    `<div class="kbig">${Math.abs(k) < 1000 ? k.toFixed(2) : Math.round(k)} <span class="sub">raw counts per gram</span></div>` +
    (plateOk
      ? `<div style="font-size:14px;margin:4px 0 8px">Build plate weight: <b>${plate_g.toFixed(1)} g</b> (${Math.round(dPlate).toLocaleString("en-US")} raw) → peel buoyancy floor: <b>${peak_min.toFixed(0)} g</b> <span class="sub">(${Math.round(PLATE_BUOY_K * 100)}% of plate)</span></div>`
      : `<p class="warn-txt" style="font-size:13px;margin:4px 0 8px">Measured build plate weight (${plate_g.toFixed(1)} g) is outside 50–5000 g. Make sure Step 1 was without the plate and Step 2 with the empty plate mounted.</p>`) +
    `<table class="res"><tr><th>Weight</th><th>Change, raw</th><th>Counts/g</th><th>Reads</th><th>Error</th></tr>` +
    rows.map(r => `<tr><td>${r.w} g</td><td>${Math.round(r.d).toLocaleString("en-US")}</td><td>${r.ki.toFixed(2)}</td>` +
      `<td>${r.reads.toFixed(1)} g</td><td>${(r.err >= 0 ? "+" : "") + r.err.toFixed(1)} g</td></tr>`).join("") + `</table>` +
    `<p class="${good ? "ok-txt" : "warn-txt"}" style="font-size:13px;margin:0 0 10px">` +
    (good ? `Linear: max error ${maxErr.toFixed(1)} g, zero offset ${(off / k).toFixed(1)} g.`
          : `Check: max error ${maxErr.toFixed(1)} g (${(maxRel * 100).toFixed(1)}%), zero offset ${(off / k).toFixed(1)} g. ` +
            `A weight may have moved or been off-centre; consider repeating.`) +
    (L ? ` Current value ${L.k} → ${k.toFixed(2)} (${((k / L.k - 1) * 100).toFixed(1)}%).` : "") + `</p>` +
    `<div class="actions">` +
    `<button class="btn primary" id="calapply"${!plateOk || !kValid ? " disabled" : ""}>Apply on the printer</button>` +
    `<button class="btn" id="calbackres">Back one step</button>` +
    `<button class="btn" id="calredo">Start over</button></div>`;
  $("calapply").onclick = calApply;
  $("calbackres").onclick = () => { C.result = null; $("calres").innerHTML = ""; C.step = STEPS.length - 1; $("progtxt").textContent = ""; $("bar").style.width = "0"; calRender(); };
  $("calredo").onclick = calReset;
}

async function calApply() {
  const r = C.result;
  if (!r || !r.plateOk || !r.kValid) return;
  try {
    const q = `k=${r.k.toFixed(3)}&plate=${r.plate_g.toFixed(1)}`;
    const j = await helper("/api/calib?" + q, JSON.stringify({
      k: +r.k.toFixed(3),
      plate_g: +r.plate_g.toFixed(1),
      peak_min_g: +r.peak_min.toFixed(1),
      noplate_raw: C.noplate,
      plate_raw: C.plate,
      fit: {offset_g: r.offset_g, max_err_g: r.max_err_g},
      points: r.rows.map(x => ({w: x.w, zero: x.zero, load: x.load, d: x.d}))
    }));
    await waitCmd(j.id);
    lsSet("sgweb.calskip", "0");
    C.firstRun = false;
    toast(`Calibration applied: ${L.k} raw/g · plate ${r.plate_g.toFixed(0)} g (peel floor ${r.peak_min.toFixed(0)} g)`);
    calClose();
  } catch (e) { toast("Apply failed: " + e.message, true); }
}

async function calSkip() {
  lsSet("sgweb.calskip", "1");
  C.firstRun = false;
  try {
    const j = await helper("/api/calskip", "1");
    if (j && j.id) await waitCmd(j.id).catch(() => {});
  } catch (e) {}
  calClose();
  toast("Calibration skipped · open Calibrate in the Force Sensor card anytime");
}

function calAutoCheck() {
  if (C.autoChecked || !L || !L.cal || !L.cal.ready) return;
  const busy = (L.job && L.job.active) || (status && curStatus() !== 0);
  if (busy) return;
  C.autoChecked = true;
  if (!L.cal.done && !L.cal.skip && lsGet("sgweb.calskip") !== "1") {
    C.firstRun = true;
    calOpen();
  }
}

function calReset() { C.step = 0; C.noplate = null; C.plate = null; C.pts = [{}, {}, {}]; C.cap = null; C.result = null;
  $("calres").innerHTML = ""; $("progtxt").textContent = ""; $("bar").style.width = "0"; calRender(); }

async function calOpen() {
  C.open = true; calReset(); $("calcard").hidden = false;
  $("calopen").setAttribute("aria-expanded", "true");
  C.autoWas = !L || !!L.auto.on;
  C.autoPaused = false;
  if (C.autoWas && AUTH.in) {
    C.autoPaused = true;
    cmd("auto 0").catch(e => toast("Could not pause auto-tare: " + e.message, true));   // no auto-tare while weights are on
  }
  $("calcard").scrollIntoView({behavior: "smooth", block: "start"});
  try {                                            // date of the last calibration (sgwebd's log)
    const t = await (await fetch(SGLOG + "calibration.log", {cache: "no-store"})).text();
    const m = t.trim().split("\n").pop().match(/^(\S+ \S+) k=/);
    C.last = m ? m[1] : ""; calRender();
  } catch (e) {}
}
function calClose() {
  C.open = false; C.firstRun = false; C.cap = null; $("calcard").hidden = true;
  $("calopen").setAttribute("aria-expanded", "false");
  if (C.autoPaused) {
    C.autoPaused = false;
    cmd("auto 1").catch(e => toast("Could not restart auto-tare: " + e.message, true));
  }
}
$("calopen").addEventListener("click", () => C.open ? calClose() : calOpen());
$("calclose").addEventListener("click", calClose);
$("calskip").addEventListener("click", calSkip);
$("calgo").addEventListener("click", calCapture);
$("calback").addEventListener("click", () => {
  if (C.result) { C.result = null; $("calres").innerHTML = ""; }
  C.step = Math.max(0, C.step - 1); $("progtxt").textContent = ""; $("bar").style.width = "0"; calRender(); });

// "?" in a card header shows / hides the card's explanations (.qnote, hidden by default)
document.addEventListener("click", e => {
  const b = e.target.closest(".qbtn"); if (!b) return;
  const open = b.getAttribute("aria-expanded") !== "true";
  for (const n of $(b.dataset.q).querySelectorAll(".qnote")) n.hidden = !open;
  b.setAttribute("aria-expanded", open ? "true" : "false");
});

// ---------- confirmation dialog ----------
const esc = t => String(t).replace(/[&<>"']/g, c => ({"&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;"})[c]);
function ask({title, body = "", checks = [], notes = [], ok = "OK", cancel = true, danger = false, init = null, check = null}) {
  const d = $("dlg");
  $("dtitle").textContent = title; $("dbody").innerHTML = body;
  $("dchecks").innerHTML = checks.map((c, i) => `<label><input type="checkbox" data-i="${i}"> ${esc(c)}</label>`).join("") +
    (notes.length ? `<div class="notes">${notes.map(n => `<div>${esc(n)}</div>`).join("")}</div>` : "");
  $("dcancel").hidden = !cancel;
  $("dok").textContent = ok; $("dok").className = "btn " + (danger ? "danger" : "primary");
  const boxes = [...$("dchecks").querySelectorAll("input")];
  const upd = () => { $("dok").disabled = boxes.some(b => !b.checked); };
  boxes.forEach(b => b.addEventListener("change", upd)); upd();
  d.returnValue = "cancel";
  const chk = e => {                                       // check: "" = fine, else the message shown in [data-err]; the dialog stays open
    const m = check ? check() : "";
    if (m) { e.preventDefault(); const el = $("dbody").querySelector("[data-err]"); if (el) el.textContent = m; }
  };
  $("dok").addEventListener("click", chk);
  return new Promise(res => {
    d.addEventListener("close", () => { $("dok").removeEventListener("click", chk); res(d.returnValue === "ok"); }, {once: true});
    d.showModal(); if (init) init();
  });
}

