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
  const ZT = ["dwcard", "tiltcard", "cplcard"], ZW = ["featcard", "xmcard", "zmcard", "wtcard", "heatcard", "excard", "rpcard", "efccard", "awcard", "tunhubbar", "calhubbar", "calstudio", "lvlcard", "calforcehub", "telstudio"], ZS = ["setcard", "fwcard", "machcard", "devcard"];   // left column = everything else: Status, Preview, Files list, Job history
  WIDE.zoneOf = id => id === "forcecard" ? "f" : id === "camcard" ? "c" : ZT.includes(id) ? "t" : ZW.includes(id) ? "w" : ZS.includes(id) ? "s" : "a";
  // a card opened from a button goes to the top of the work area, right after Dynamic wait + Tilt & Peel
  const openObs = new MutationObserver(ms => { for (const m of ms) { const el = m.target;
    if (!el.hidden && WIDE.active && el.parentNode === WIDE.work) WIDE.work.insertBefore(el, $("tiltcard").nextSibling); } });   // after Dynamic wait + Tilt & Peel, which stay first
  for (const id of ZW) if (id !== "tiltcard" && id !== "tunhubbar" && id !== "calhubbar" && id !== "calstudio" && id !== "efccard" && id !== "awcard" && id !== "lvlcard" && id !== "calforcehub") openObs.observe($(id), {attributes: true, attributeFilter: ["hidden"]});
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
  if (typeof WIDE.sbDockApply === "function") WIDE.sbDockApply();
  if (want) { WIDE.camPlace(); WIDE.syncCols(); }
  window.dispatchEvent(new Event("resize"));
}
WIDE.sbMq = window.matchMedia("(min-width: 1024px)");
WIDE.sbDocked = false;
WIDE.sbDockApply = () => {
  const want = WIDE.sbMq.matches;
  const dock = $("sbdock"), sc = $("statuscard"), pv = $("previewcard");
  if (!dock || !sc || !pv) return;
  if (want) {
    for (const el of [sc, pv]) {
      if (el.parentNode !== dock) {
        el.style.gridRowEnd = "";
        el.style.order = "";
        dock.appendChild(el);
      }
      el.classList.remove("tab-off");
    }
  } else if (WIDE.sbDocked || sc.parentNode === dock || pv.parentNode === dock) {
    const dest = WIDE.active ? WIDE.za : (WIDE.cols[0] && WIDE.cols[0][0]);
    if (dest) dest.prepend(sc, pv);
  }
  const changed = WIDE.sbDocked !== want;
  WIDE.sbDocked = want;
  document.body.classList.toggle("sb-dock", want);
  if (changed && document.body.dataset.tab) {
    if (typeof tabSet === "function") tabSet(document.body.dataset.tab, false);
    if (typeof liveActSync === "function") liveActSync();
    window.dispatchEvent(new Event("resize"));
  }
};
WIDE.mq.addEventListener("change", wideApply);
WIDE.sbMq.addEventListener("change", WIDE.sbDockApply);
WIDE.mobMq = window.matchMedia("(max-width: 639px), (max-width: 932px) and (max-height: 500px) and (orientation: landscape)");
WIDE.mobCompact = false;
WIDE.mobApply = () => {
  const want = WIDE.mobMq.matches && !WIDE.sbMq.matches;
  const wrap = $("jthumbwrap"), slot = $("mobpvslot"), stage = $("previewcard") && $("previewcard").querySelector(".pv-stage"), emp = $("pvempty");
  if (wrap && slot && stage) {
    if (want && wrap.parentNode !== slot) slot.appendChild(wrap);
    else if (!want && wrap.parentNode !== stage) stage.insertBefore(wrap, emp || null);
  }
  const changed = WIDE.mobCompact !== want;
  WIDE.mobCompact = want;
  document.body.classList.toggle("mob-compact", want);
  if (changed) requestAnimationFrame(() => { if (typeof drawChart === "function") drawChart(); });
};
WIDE.mobMq.addEventListener("change", WIDE.mobApply);
WIDE.sbMq.addEventListener("change", WIDE.mobApply);
if ($("fcoptbtn")) $("fcoptbtn").addEventListener("click", () => {
  const fc = $("forcecard"), b = $("fcoptbtn");
  if (!fc || !b) return;
  const on = fc.classList.toggle("fc-opt-open");
  b.setAttribute("aria-expanded", String(on));
  b.classList.toggle("active", on);
});
wideApply();
WIDE.mobApply();

// ---------- Top-level tab navigation (Overview | Print Tuning | Files & Exposure | System) ----------
const TAB_CARDS = {
  overview:    ["statuscard", "previewcard", "camcard", "forcecard", "featcard", "heatcard"],
  telemetry:   ["telstudio"],
  tuning:      ["tunhubbar", "tiltcard", "dwcard", "cplcard"],
  files:       ["fileshubbar", "filescard", "histcard", "excard", "rpcard"],
  calibration: ["calhubbar", "calstudio", "efccard", "awcard", "lvlcard", "calforcehub"],
  system:      ["setcard", "fwcard", "machcard", "devcard", "xmcard", "zmcard", "wtcard"],
  camera:      ["camcard"]
};
const CARD_PRIMARY_TAB = {
  statuscard: "overview", previewcard: "overview", camcard: "overview", forcecard: "overview", featcard: "overview", heatcard: "overview",
  telstudio: "telemetry",
  tunhubbar: "tuning", tiltcard: "tuning", dwcard: "tuning", cplcard: "tuning",
  fileshubbar: "files", filescard: "files", histcard: "files", excard: "files", rpcard: "files",
  calhubbar: "calibration", calstudio: "calibration", efccard: "calibration", awcard: "calibration", lvlcard: "calibration", calforcehub: "calibration",
  setcard: "system", fwcard: "system", machcard: "system", devcard: "system", xmcard: "system",
  zmcard: "system", wtcard: "system"
};
const ALL_TAB_CARDS = Object.keys(CARD_PRIMARY_TAB);
let curTab = (() => {
  try {
    const t = localStorage.getItem("sgTab");
    if (t === "camera" && WIDE.sbDocked) return "overview";
    return t && TAB_CARDS[t] ? t : "overview";
  } catch (e) { return "overview"; }
})();

function tabAutoOpen(tab) {
  if (!L) return;
  const closed = typeof cardClosedMap === "function" ? cardClosedMap() : {};
  if (tab === "tuning") {
    if (typeof tiltTab === "function") tiltTab(TTAB.cur, false);
  } else if (tab === "files") {
    if (L.expo && !EX.open) exOpen(true);
    if (L.expo && L.expo.rp && !RP.open) rpOpen(true);
    exStudioSet(curExTab);
    if (!WIDE.active) filesSubSet(curFilesSub, false);
  } else if (tab === "telemetry" && typeof telOnTabOpen === "function") {
    telOnTabOpen();
  }
}

// Files & Resins right-column switcher: Resin Profiles (#rpcard) | Manual Exposure (#excard)
const EX_STUDIO_IDS = ["rpcard", "excard"];
let curExTab = (() => {
  try { const s = localStorage.getItem("sgExTab"); return EX_STUDIO_IDS.includes(s) ? s : "rpcard"; }
  catch (e) { return "rpcard"; }
})();
const exStudioBar = document.createElement("div");
exStudioBar.id = "extabs";
exStudioBar.hidden = true;
exStudioBar.innerHTML = `<div class="seg" role="tablist" aria-label="Resin &amp; Exposure tools">`
  + `<button type="button" role="tab" class="on" data-ex="rpcard" aria-selected="true" data-tip-t="Resin Profiles" data-tip-d="Saved exposure, wait, and UV power settings per resin and layer height"><span class="ttdot" id="exdot-rp"></span>Resin Profiles</button>`
  + `<button type="button" role="tab" data-ex="excard" aria-selected="false" data-tip-t="Manual Exposure" data-tip-d="Quick one-print cure time override that resets when the print finishes"><span class="ttdot" id="exdot-ex"></span>Manual Exposure</button>`
  + `</div>`;
exStudioBar.addEventListener("click", e => {
  const b = e.target.closest("button[data-ex]");
  if (b) exStudioSet(b.dataset.ex);
});
function exStudioMount() {
  const host = WIDE && WIDE.active ? WIDE.work : ($("rpcard") ? $("rpcard").parentNode : null);
  if (!host) return;
  if (WIDE && WIDE.active) {
    if (exStudioBar.parentNode !== host || host.firstChild !== exStudioBar) host.prepend(exStudioBar);
  } else if ($("rpcard") && exStudioBar.nextSibling !== $("rpcard")) {
    host.insertBefore(exStudioBar, $("rpcard"));
  }
}
function exStudioSet(id) {
  if (EX_STUDIO_IDS.includes(id)) {
    curExTab = id;
    try { localStorage.setItem("sgExTab", id); } catch (e) {}
  }
  for (const cid of EX_STUDIO_IDS) {
    const el = $(cid);
    if (el) el.classList.toggle("ex-tab-off", cid !== curExTab);
  }
  for (const b of exStudioBar.querySelectorAll("button[data-ex]")) {
    const on = b.dataset.ex === curExTab;
    b.classList.toggle("on", on);
    b.setAttribute("aria-selected", on ? "true" : "false");
  }
  exStudioSyncDots();
}
function exStudioSyncDots() {
  const E = L && L.expo, rpOn = !!(E && E.rp && E.rp.name), exOn = !!(E && (E.bon || E.non));
  for (const id of ["exdot-rp", "fdot-rp"]) { const d = $(id); if (d) d.classList.toggle("live", rpOn); }
  for (const id of ["exdot-ex", "fdot-ex"]) { const d = $(id); if (d) d.classList.toggle("live", exOn); }
}

// Mobile (<900px) unified Files & Resins sub-tab bar: Files | History | Resins | Exposure
const FILES_SUB_IDS = ["filescard", "histcard", "rpcard", "excard"];
let curFilesSub = (() => {
  try { const s = localStorage.getItem("sgFilesSub"); return FILES_SUB_IDS.includes(s) ? s : "filescard"; }
  catch (e) { return "filescard"; }
})();
function filesSubPaint() {
  for (const cid of FILES_SUB_IDS) {
    const el = $(cid);
    if (el) el.classList.toggle("mob-fsub-off", cid !== curFilesSub);
  }
  const seg = $("fileshubseg");
  if (seg) {
    for (const b of seg.querySelectorAll("button[data-fsub]")) {
      const on = b.dataset.fsub === curFilesSub;
      b.classList.toggle("on", on);
      b.setAttribute("aria-selected", on ? "true" : "false");
    }
  }
}
function filesSubSet(id, save = true) {
  if (!FILES_SUB_IDS.includes(id)) id = "filescard";
  curFilesSub = id;
  if (save) { try { localStorage.setItem("sgFilesSub", id); } catch (e) {} }
  if (id === "histcard") {
    if (typeof hOpen === "function") hOpen(true, true);
  } else if (id === "filescard") {
    if (typeof hOpen === "function") hOpen(false, true);
  } else if (id === "rpcard") {
    if (L && L.expo && L.expo.rp && !RP.open && typeof rpOpen === "function") rpOpen(true);
    exStudioSet("rpcard");
  } else if (id === "excard") {
    if (L && L.expo && !EX.open && typeof exOpen === "function") exOpen(true);
    exStudioSet("excard");
  }
  filesSubPaint();
  exStudioSyncDots();
}
window.filesSubSync = id => {
  if (!FILES_SUB_IDS.includes(id)) return;
  curFilesSub = id;
  try { localStorage.setItem("sgFilesSub", id); } catch (e) {}
  filesSubPaint();
};
if ($("fileshubseg")) {
  $("fileshubseg").addEventListener("click", e => {
    const b = e.target.closest("button[data-fsub]");
    if (b) filesSubSet(b.dataset.fsub);
  });
}

function navPillSync(instant) {
  const nav = $("navtabs"), pill = $("navpill");
  if (!nav || !pill) return;
  const active = nav.querySelector("button[data-tab].on");
  if (!active || !active.offsetWidth) return;
  if (instant) nav.classList.add("no-anim");
  pill.style.width = active.offsetWidth + "px";
  pill.style.height = active.offsetHeight + "px";
  pill.style.transform = `translate3d(${active.offsetLeft}px, ${active.offsetTop}px, 0)`;
  nav.classList.add("has-pill");
  if (instant) requestAnimationFrame(() => nav.classList.remove("no-anim"));
}

function tabSet(tab, save = true) {
  if (!TAB_CARDS[tab] || (WIDE.sbDocked && tab === "camera")) tab = "overview";
  const prevTab = curTab;
  curTab = tab;
  document.body.dataset.tab = tab;
  if (save) { try { localStorage.setItem("sgTab", tab); } catch (e) {} }
  if (typeof CAM === "object" && CAM) {
    if (prevTab === "camera" && tab !== "camera") {
      if (WIDE.sbDocked) CAM.tabAuto = false;
      else if (CAM.tabAuto) camOpen(false);
    } else if (tab === "camera" && !CAM.open) {
      CAM.tabAuto = true;
      camOpen(true);
    }
  }
  for (const b of $("navtabs").querySelectorAll("button[data-tab]")) {
    const on = b.dataset.tab === tab;
    b.classList.toggle("on", on);
    b.setAttribute("aria-current", on ? "page" : "false");
  }
  navPillSync(!save);
  const allow = new Set(TAB_CARDS[tab]);
  for (const id of ALL_TAB_CARDS) {
    const el = $(id);
    if (!el) continue;
    const pinned = WIDE.sbDocked && (id === "statuscard" || id === "previewcard");
    el.classList.toggle("tab-off", !pinned && !allow.has(id));
  }
  if (save && tab !== prevTab) {
    const lay = document.querySelector(".app-main > .layout");
    if (lay) {
      lay.classList.remove("tab-enter");
      void lay.offsetWidth;
      lay.classList.add("tab-enter");
    }
  }
  if (typeof liveActSync === "function") liveActSync();
  if (typeof wakeSyncAuto === "function") wakeSyncAuto();
  exStudioMount();
  exStudioBar.hidden = tab !== "files";
  if (tab === "files") {
    exStudioSet(curExTab);
    if (!WIDE.active) filesSubSet(curFilesSub, false);
    else filesSubPaint();
  }
  if (tab === "calibration") {
    if (typeof calSubApply === "function") calSubApply();
  } else if (typeof window.calIsOpen === "function" && window.calIsOpen()) {
    calClose();
  }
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
  if (FILES_SUB_IDS.includes(id)) filesSubSet(id);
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
    if (el.id === "dwcard" || el.id === "tiltcard" || el.id === "cplcard" || el.id === "featcard") continue;
    if (!el.hidden && el.classList.contains("tab-off")) tabEnsureCard(el.id);
  }
});
for (const id of ALL_TAB_CARDS) {
  const el = $(id);
  if (el) tabOpenObs.observe(el, {attributes: true, attributeFilter: ["hidden"]});
}
WIDE.mq.addEventListener("change", () => tabSet(curTab, false));
if (window.ResizeObserver && $("navtabs")) {
  new ResizeObserver(() => navPillSync(true)).observe($("navtabs"));
}
window.addEventListener("resize", () => navPillSync(true));
const TAB_KEYS = ["overview", "telemetry", "tuning", "files", "calibration", "system"];
document.addEventListener("keydown", e => {
  if (e.ctrlKey || e.metaKey || e.altKey || e.shiftKey) return;
  const k = e.key;
  if (k < "1" || k > "6") return;
  const t = e.target;
  if (t && (t.tagName === "INPUT" || t.tagName === "TEXTAREA" || t.tagName === "SELECT" || t.isContentEditable)) return;
  if (document.querySelector("dialog[open]")) return;
  const targetTab = TAB_KEYS[Number(k) - 1];
  if (targetTab && targetTab !== curTab) { e.preventDefault(); tabSet(targetTab); }
});
tabSet(curTab, false);
requestAnimationFrame(() => navPillSync(true));

// card stacking helper (kept for future non-modal cards opened from Force)
let STK = 0;
const stackObs = new MutationObserver(ms => { for (const m of ms) { const el = m.target; if (!el.hidden) el.style.order = String(5000000 - ++STK); } });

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
const C = {open: false, screen: "intro", firstRun: false, autoChecked: false, autoPaused: false, step: 0, noplate: null, plate: null, pts: [{}, {}, {}], cap: null, autoWas: true, result: null, last: "", savedMsg: ""};
window.calIsOpen = () => C.open;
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
const featPrinting = () => {
  const H = heat(), J = L && L.job;
  return !!(H && H.printing) || !!(J && J.active) || (typeof sdcpPrinting === "function" && sdcpPrinting());
};
async function featConfirmMidPrint(title, detail) {
  if (!featPrinting()) return true;
  return ask({
    title,
    body: `${detail} A print is currently running — this takes effect immediately on the active job.`,
    ok: "Change Now",
    danger: true,
  });
}
function featRows() {
  const H = heat(), W = wait(), T = L && L.tilt, S = L && L.slow, J = L && L.job;
  const z = H && H.zopt !== undefined ? ` ${H.zopt}` : "";
  const hl = (pre, hp, zz) => `heat ${pre} ${H.tpre} ${hp} ${H.tprint}` + (zz !== undefined ? ` ${zz}` : z);
  const wl = (dw, wh) => waitLine(dw, wh, W.grad, W.win, W.min, W.db, 0);
  const g = [];
  const heating = [];
  if (H && hasHeater(H)) {
    const ht = H.tprint || H.tpre || 30;
    heating.push({key: "pre", name: "Pre-heat now", on: !!H.pre, val: `${ht} °C` + (H.state === 3 ? " · heating" : ""),
      dis: H.printing && !H.pre ? "Pre-heat is not possible while printing" : "", open: () => heatOpen(true),
      note: H.mix !== undefined ? {label: "Resin mixing", on: !!H.mix, dis: !H.mix && H.printing ? "Mixing is not possible while printing" : !H.mix && H.zmove ? "The plate is moving" : "",
        go: async () => { const min = Math.max(1, Math.floor(+$("hmin").value) || 10);
          if (!H.mix && typeof mixConfirm === "function" && !await mixConfirm(min, H)) return;
          featSend("Resin mixing", [H.mix ? "mix 0" : `mix ${min}`], H.mix ? "Mixing stopped" : `Mixing for ${min} min`); }} : null,
      go: () => featSend("Pre-heat now", [`heat ${H.pre ? 0 : 1} ${ht} ${H.pre ? H.hp : 1} ${ht}` + z]
        .concat(!H.pre && W && !W.wh ? [wl(W.dw, 1)] : []), H.pre ? "Pre-heat off" : `Pre-heating to ${ht} °C (Auto-heat enabled)`)});
    const hpVal = H.boost > 0
      ? `${ht} → ${H.eff_t || (ht + H.boost)} °C (+${H.boost}° boost)`
      : `${ht} °C · off on UV${H.vboost ? " · auto-boost" : ""}`;
    heating.push({key: "hp", name: "Auto-heat for prints", on: !!H.hp, val: hpVal, open: () => heatOpen(true),
      go: () => featSend("Auto-heat for prints", [`heat ${H.pre} ${ht} ${H.hp ? 0 : 1} ${ht}` + z]
        .concat(W && W.wh !== (H.hp ? 0 : 1) ? [wl(W.dw, H.hp ? 0 : 1)] : []),
                         "Auto-heat for prints " + (H.hp ? "off" : "on"))});
    g.push({t: "Heating", rows: heating});
  } else if (H && H.mix !== undefined) {
    const min = Math.max(1, Math.floor(+$("hmin").value) || 10);
    const mixing = !!H.mix;
    const mixSub = mixing
      ? (H.mix === 1 ? "Moving to Z low…" : `Stroke ${H.mixn + 1} · ${fmtT(Math.max(0, H.mixleft) * 1000)} left`)
      : (H.zmsg ? `Plate: ${H.zmsg}` : `Z low ${H.mixlo.toFixed(1)} mm · Z high ${H.mixhi.toFixed(1)} mm`);
    heating.push({key: "mix", name: "Resin mixing", on: mixing, inline: true, expanded: !!MIXU.open,
      mixMin: min, mixSub, mixBtnDis: !!(!mixing && (H.printing || H.zmove)),
      val: mixing ? (H.mix === 1 ? "going to Z low" : `${fmtT(Math.max(0, H.mixleft) * 1000)} left · stroke ${H.mixn + 1}`) : `${min} min · Z ${H.mixlo.toFixed(0)}–${H.mixhi.toFixed(0)} mm`,
      dis: !mixing && H.printing ? "Mixing is not possible while printing" : !mixing && H.zmove ? "The plate is moving" : "",
      open: () => { MIXU.open = !MIXU.open; featRender(true); },
      go: async () => { const m = Math.max(1, Math.floor(+$("hmin").value) || 10);
        if (!H.mix && typeof mixConfirm === "function" && !await mixConfirm(m, H)) return;
        featSend("Resin mixing", [H.mix ? "mix 0" : `mix ${m}`], H.mix ? "Mixing stopped" : `Mixing for ${m} min`); }});
    g.push({t: "Resin", rows: heating});
  }
  const tilt = [];
  const tcard = () => tiltTab("spd", true);
  const TA = L && L.tauto && L.tauto.ok ? L.tauto : null;
  const taOn = !!(TA && TA.on);
  const printingNow = !!(J && J.active);
  const DLv = L && L.dl, SPv = L && L.peel;
  if (W) {
    if (taOn) {
      const viscTxt = printingNow && TA.visc > 1.15 ? ` · visc ${TA.visc.toFixed(1)}×` : "";
      const val = `< ${TA.dwg.toFixed(2)} g / ${TA.dww.toFixed(1)} s · ${TA.dwm.toFixed(1)}–${TA.dwmx} s${viscTxt}`;
      tilt.push({key: "dw", name: "Dynamic Wait", on: true, auto: true, val,
        open: () => { if (typeof tiltTab === "function") tiltTab("dw", true); else waitOpen(true); }});
    } else {
      const weSum = W.en > 0 ? ` · L1–${W.en}: ${(W.emin || 2).toFixed(1)}–${(W.emax || 20).toFixed(0)} s` : "";
      tilt.push({key: "dw", name: "Dynamic Wait", on: !!W.dw,
        val: `< ${W.grad.toFixed(2)} g over ${W.win.toFixed(1)} s · ${W.min.toFixed(1)}–${(W.maxw || 45).toFixed(0)} s${weSum}`, open: () => { if (typeof tiltTab === "function") tiltTab("dw", true); else waitOpen(true); },
        go: () => featSend("Dynamic Wait", [wl(W.dw ? 0 : 1, W.wh)], "Dynamic Wait " + (W.dw ? "off" : "on"))});
    }
  }
  if (T && T.cv && !T.cnone) {       // custom speeds: ON = the values of the Tilt speed card (or Dynamic lift on), OFF = stock
    const cv = T.cv;
    if (taOn) {
      const curS1 = DLv && DLv.h && DLv.h.length ? Math.round(DLv.h[DLv.h.length - 1][2]) : TA.r1;
      const val = printingNow && TA.raft
        ? `Auto-N raft (Layer ${TA.l || 1}) · S1 ${TA.r1} · S2 ${TA.r2} · Ret ${TA.t1}/${TA.t2} °/s`
        : printingNow
          ? `S1 ${curS1}/${TA.r1} · S2 ${TA.r2} · Ret ${TA.t1}/${TA.t2} °/s`
          : `Auto-N raft · S1 ${TA.r1} · S2 ${TA.r2} · Ret ${TA.t1}/${TA.t2} °/s`;
      tilt.push({key: "tcs", name: "Tilt Speed", on: true, auto: true, val, open: tcard});
    } else {
      tilt.push({key: "tcs", name: "Tilt Custom Speed", on: !!T.cust, val: `N ${cv[0]} · ${cv[1]}/${cv[2]} · ${cv[3]}/${cv[4]} deg/s`, open: tcard,
        go: () => featSend("Tilt Custom Speed", ["tiltmode " + (T.cust ? 0 : 1)], "Tilt Custom Speed " + (T.cust ? "off: stock speeds" : "on"))});
    }
  }
  if (DLv) {
    if (taOn) {
      const pName = ["Delicate", "Balanced", "Fast"][TA.pre] || "Balanced";
      const tagExtra = (TA.fl & 8) ? " · suction" : (TA.fl & 128) ? " · neck guard" : (TA.fl & 16) ? " · overhang" : TA.aw ? " · static peel" : "";
      const val = printingNow
        ? `lim ${TA.lim} g (${TA.st} g/cm² · ${TA.ec.toFixed(1)} cm²)${tagExtra}`
        : `${pName} (${TA.st} g/cm²) · Auto-Slow + Suction`;
      tilt.push({key: "dl", name: "Dynamic Lift", on: true, auto: true, val, open: () => tiltTab("dl", true)});
    } else {
      tilt.push({key: "dl", name: "Dynamic Lift", on: !!DLv.on, val: `max ${DLv.lim} g (steady ${dlLow(DLv.lim)}–${DLv.lim} g)`, open: () => tiltTab("dl", true),
        dis: !DLv.on && !DLv.fix ? "Needs the two-stage fix" : "",
        go: () => featSend("Dynamic Lift", [dlLine(!DLv.on, DLv)], "Dynamic Lift " + (DLv.on ? "off" : "on"))});
    }
  }
  if (SPv && SPv.ok) {
    if (taOn) {
      const lastP = SPv.h && SPv.h.length ? SPv.h[SPv.h.length - 1] : null;
      const fepTxt = TA.fep > 1.0 ? ` (FEP lag ${TA.fep.toFixed(0)}°)` : "";
      const val = printingNow
        ? `min ${TA.min}° · +${TA.win.toFixed(1)}°${fepTxt}` + (lastP ? ` · last ${(lastP[2] ? lastP[5] : 140).toFixed(0)}°` : "")
        : `min ${TA.min}° · +${TA.win.toFixed(0)}° · hinge + FEP adaptive`;
      tilt.push({key: "sp", name: "Dynamic Tilt", on: true, auto: true, val, open: () => spOpen(true)});
    } else {
      const spVisTxt = SPv.vis ? "on" : "off";
      const spval = SPv.on
        ? `min ${SPv.min}° · base 140° (${SPv.bl}L) · gate ${spVisTxt} · +${SPv.win}° / ${SPv.grad}%` + (SPv.sn > 0 ? ` · −${SPv.sav.toFixed(0)}° avg` : "")
        : `stock 140° · gate ${spVisTxt} (observe)`;
      tilt.push({key: "sp", name: "Dynamic Tilt", on: !!SPv.on, val: spval, open: () => spOpen(true),
        go: async () => {
          if (!await featConfirmMidPrint(SPv.on ? "Turn Dynamic Tilt off mid-print?" : "Turn Dynamic Tilt on mid-print?",
              SPv.on ? "Tilt will revert to full 140° strokes." : "Dynamic Tilt will shorten peel strokes dynamically.")) return;
          featSend("Dynamic Tilt", [spLine(!SPv.on, SPv)], "Dynamic Tilt " + (SPv.on ? "off (stock 140°)" : "on"));
        }});
    }
  }
  if (tilt.length) g.push({t: "Tilt", rows: tilt, tauto: TA});
  const E = L && L.expo, M = L && L.mx, exrows = [];
  if (M && M.on) {
    exrows.push({key: "mx", name: "Multi Exposure", on: true,
      val: mxSummary(M).short,
      open: () => { if (typeof tabSet === "function") tabSet("calibration"); },
      go: async () => {
        if (!await featConfirmMidPrint("Turn Multi Exposure off mid-print?",
            "Turning Multi Exposure off stops multi-zone exposure overrides for remaining layers.")) return;
        featSend("Multi Exposure", ["mx off"], "Multi Exposure off");
      }});
  }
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
      go: async () => {
        if (!await featConfirmMidPrint(eon ? "Turn Manual Exposure off mid-print?" : "Enable Manual Exposure mid-print?",
            eon ? "Remaining layers will revert to the sliced file's exposure times." : "Manual exposure override will apply to remaining layers.")) return;
        eon ? featSend("Manual Exposure", ["expo off"], "Manual exposure off: back to the file") : ((EX.bd && !botDone) || EX.nd) ? exApply() : featSend("Manual Exposure", [effMem], "Manual exposure on" + (E.job ? "" : ": from the first layer of the next job"));
      }});
  }
  if (E && E.rp) {
    const R = E.rp, pick = R.name || (RP.list.some(p => p.name === localStorage.getItem("sgresin")) ? localStorage.getItem("sgresin") : RP.list.length ? RP.list[0].name : "");
    exrows.push({key: "rpr", name: "Resin profile", on: !!R.name, open: () => rpOpen(true),
      val: R.name ? `${R.name} · ${R.n} thickness${R.n === 1 ? "" : "es"}` : "exposure times per layer thickness",
      dis: M && M.on ? "Multi Exposure is on: switch it off first" : !R.name && !pick ? "Create a profile in the Resin profiles card first" : "",
      go: async () => {
        if (!await featConfirmMidPrint(R.name ? "Turn Resin profile off mid-print?" : `Enable Resin profile "${pick}" mid-print?`,
            R.name ? "Exposure and wait overrides will revert to the sliced file." : "Profile exposure and wait settings will override the sliced file.")) return;
        featSend("Resin profile", [R.name ? "resin off" : "resin " + pick], R.name ? "Resin profile off: the times of the file" : "Resin profile on: " + pick);
      }});
  }
  const EF = L && L.efc;
  if (EF) {
    const mnames = ["2-Stage", "Erosion", "Edge Dim"];
    const evals = EF.on
      ? (EF.cal ? `Cal 6-zone (${mnames[EF.mode] || "2-Stage"})` : `${mnames[EF.mode] || "2-Stage"} · ${(EF.inset / 1000).toFixed(2)} mm`)
      : "bottom & transition edge compensation";
    exrows.push({key: "efc", name: "Elephant Foot", on: !!EF.on, open: () => {
      if (typeof tabSet === "function") tabSet("calibration");
      if (typeof calSubSet === "function") calSubSet("efc");
    },
      val: evals,
      go: async () => {
        if (!await featConfirmMidPrint(EF.on ? "Turn Elephant Foot Compensation off mid-print?" : "Enable Elephant Foot Compensation mid-print?",
            EF.on ? "Remaining bottom/transition layers will cure without edge compensation." : "Edge compensation will apply to remaining target layers.")) return;
        featSend("Elephant Foot", [EF.on ? "efc off" : "efc on"], EF.on ? "Elephant Foot Compensation off" : "Elephant Foot Compensation on");
      }});
  }
  if (exrows.length) g.push({t: "Exposure", rows: exrows});
  const FN = L && L.fan;
  if (FN && FN.ok) {
    const fnow = FN.state === "hot" ? " · HOT 100%"
      : FN.state === "cool" ? ` · cool ${FN.pct}%`
      : FN.pct > 0 ? ` · now ${FN.pct}%` : "";
    const fval = FN.en === 2
      ? `auto 35→100% (30–40 °C)${fnow}`
      : FN.en === 1
        ? `manual ${FN.speed}%${fnow}`
        : `stock 100%${fnow}`;
    const nextM = FN.en > 0 ? 0 : (FANU.lastMode || 2);
    g.push({t: "Cooling", rows: [{key: "fan", name: "Cooling Fan", on: FN.en > 0, val: fval, inline: true, expanded: !!FANU.open, fanMode: FN.en, speed: FN.speed,
      open: () => fanOpen(!FANU.open),
      go: () => featSend("Cooling Fan", [`fan set ${nextM} ${FN.speed}`],
                         nextM === 2 ? "Cooling Fan auto (35→100%, 30–40 °C)"
                         : nextM === 1 ? `Cooling Fan manual ${FN.speed}%` : "Cooling Fan off (stock)")}]});
  }
  const V = L && L.vat, D = L && L.det;
  const detMode = (V && V.ok && typeof V.det === "number") ? V.det : ((typeof telDetachAlertOn === "function" && telDetachAlertOn()) ? 1 : 0);
  const detBeep = !!(V && V.ok && V.det_beep);
  if (detMode > 0) DETU.lastOn = detMode;
  const detOn = detMode > 0;
  const detVal = (D && D.ok && (D.st === 2 || D.failed))
    ? `${detPauseConfirmed(L.job) ? "PAUSED" : D.failed ? "Pause delivery failed" : "PAUSE REQUESTED"} · Layer ${D.pl || D.l}`
    : (D && D.ok && D.st === 1)
      ? `ALERT · Layer ${D.l}${D.rule ? " · " + D.rule : ""}`
      : (D && D.ok && D.st === 3)
        ? "Ignored for this print"
        : (detMode === 2
            ? "Auto-Pause armed" + (detBeep ? " · buzzer" : "")
            : (detMode === 1 ? "Alert only" + (detBeep ? " · buzzer" : "") : "Off (Telemetry banner only)"));
  const safRows = [{key: "det", name: "Failed Print Guard", on: detOn,
    val: detVal, inline: true, expanded: !!DETU.open, detMode, detBeep,
    act: {label: "View", tipT: "Open Telemetry Studio", tipD: "Jump to Telemetry Studio to inspect live peel force, stress, and detachment markers."},
    open: () => { DETU.open = !DETU.open; featRender(true); },
    actGo: () => { if (typeof tabSet === "function") tabSet("telemetry"); },
    go: () => {
      const next = detOn ? 0 : (DETU.lastOn || 1);
      if (typeof telSetDetachAlert === "function") telSetDetachAlert(next > 0);
      if (V && V.ok) {
        featSend("Failed Print Guard", [`vatguard det ${next}`], "Failed Print Guard " + (next === 2 ? "Auto-Pause" : next === 1 ? "Alert" : "off"));
      } else {
        toast("Failed Print Alert popup " + (next ? "on" : "off"));
        featRender(true);
      }
    }}];
  if (V && V.ok) {
    const busy = V.st > 0;
    const vval = busy
      ? `Testing… Z ${V.z_now.toFixed(2)} mm · ${Math.round(V.g_now)} g`
      : (V.trip
          ? `TRIPPED · ${V.tmsg || "inspect vat"}`
          : `base ${V.z_base.toFixed(2)} mm` + (V.n_base ? ` (auto, ${V.n_base} prints)` : " (machine zero)"));
    safRows.push({
      key: "vat",
      name: "Vat Debris Guard",
      on: !!V.on,
      val: vval,
      act: {label: "Test", tipT: "Vat Debris Test", tipD: "Open the Vat Debris Test popup to run a gentle probe check and compare detected Z against your saved baseline."},
      open: () => vatOpen(),
      go: () => featSend("Vat Debris Guard", [`vatguard ${V.on ? 0 : 1}`],
                         "Vat Debris Guard " + (V.on ? "off" : "on"))
    });
  }
  g.push({t: "Safety", rows: safRows});
  return g;
}
const DETU = {open: false, lastOn: 1};
const MIXU = {open: false};
let vatTripStopped = false;
function vatRender() {
  const V = L && L.vat;
  if (V && V.ok) {
    if (V.trip && !vatTripStopped) {
      vatTripStopped = true;
      if (typeof sdcpAck === "function") sdcpAck(130).catch(() => {});
    } else if (!V.trip) {
      vatTripStopped = false;
    }
  }
  const dlg = $("vatdlg");
  if (!dlg || !dlg.open || !V || !V.ok) return;
  const busy = V.st > 0;
  $("vatzbase").textContent = `${V.z_base.toFixed(2)} mm`;
  $("vatzhit").textContent = busy
    ? `${V.z_now.toFixed(2)} mm`
    : (V.has_res ? `${V.z_hit.toFixed(2)} mm` : "–");
  const stEl = $("vatstatus");
  const metaEl = $("vatmeta");
  if (busy) {
    stEl.textContent = V.st === 5
      ? "Lifting the build plate back up…"
      : (V.st === 3 && V.vp > 0
        ? "Thick resin detected — slowing probe to reach bottom…"
        : "Checking the vat — lowering the build plate gently…");
    stEl.style.color = "var(--warn)";
    metaEl.textContent = V.st === 3 && V.vp > 0
      ? "Force relaxed on stop (fluid drag), stepping down probe speed."
      : "Stops automatically as soon as gentle contact is felt.";
  } else if (V.has_res) {
    if (V.verdict === "debris" || V.verdict === "warn") {
      stEl.textContent = `⚠ Something was detected in the vat (${V.dz >= 0 ? "+" : ""}${V.dz.toFixed(2)} mm higher than usual).`;
      stEl.style.color = V.verdict === "debris" ? "var(--bad)" : "var(--warn)";
      metaEl.textContent = "Inspect the vat for leftover resin or supports, or run Vat Clean before printing.";
    } else if (V.verdict === "viscous") {
      stEl.textContent = `~ Thick resin prevented reaching the bottom (${V.dz >= 0 ? "+" : ""}${V.dz.toFixed(2)} mm — force relaxed on stop).`;
      stEl.style.color = "var(--warn)";
      metaEl.textContent = `Fluid drag peaked at ${V.g_peak.toFixed(0)} g then relaxed to ${V.g_set.toFixed(0)} g without rigid contact. Warm the resin or inspect visually.`;
    } else {
      stEl.textContent = "✓ Vat is clean — no debris detected.";
      stEl.style.color = "var(--gtxt)";
      metaEl.textContent = V.vp > 0
        ? `Slowed for thick resin (${V.vp}×) and reached bottom cleanly — safe to print.`
        : "Safe to start your next print.";
    }
  } else {
    stEl.textContent = "Press Run Test to check if anything is left in the vat.";
    stEl.style.color = "var(--ink)";
    metaEl.textContent = V.n_base
      ? "Expected bottom height is learned automatically from your recent prints."
      : "Expected bottom height updates automatically after your first print.";
  }
  $("vatgo").hidden = busy;
  $("vatstop").hidden = !busy;
}
function vatOpen() {
  const dlg = $("vatdlg");
  if (!dlg) return;
  if (!dlg.open) dlg.showModal();
  vatRender();
}
if ($("vatgo")) $("vatgo").addEventListener("click", async () => {
  try { await cmd("vatcheck start"); toast("Vat check started"); vatRender(); }
  catch (e) { toast(e.message, true); }
});
if ($("vatstop")) $("vatstop").addEventListener("click", async () => {
  try { await cmd("vatcheck stop"); toast("Vat check stopped"); vatRender(); }
  catch (e) { toast(e.message, true); }
});
function mxSummary(M) {
  const nz = M.nz === 8 ? 8 : (M.nz === 6 ? 6 : 4);
  const raw = nz === 8 ? M.t8 : (nz === 6 ? M.t6 : M.t);
  const arr = Array.isArray(raw) && raw.length ? raw.slice(0, nz) : [];
  const lo = arr.length ? Math.min(...arr) : 0, hi = arr.length ? Math.max(...arr) : 0;
  const rng = arr.length ? (Math.abs(hi - lo) < 0.005 ? `${lo.toFixed(2)} s` : `${lo.toFixed(2)}–${hi.toFixed(2)} s`) : "";
  const stg = M.st === 2 && M.n > 0 ? ` · stage ${M.k}/${M.n}` : "";
  return {
    nz,
    short: `${nz} zones` + (rng ? ` · ${rng}` : "") + stg,
    tip: (arr.length ? "Zones: " + arr.map((v, i) => `Z${i + 1} ${v.toFixed(2)}s`).join(" · ") + ". " : "") +
         "Per-zone exposure active for normal layers; turns off automatically when the print ends."
  };
}
function mxBadgeRender() {
  const M = L && L.mx, mxOn = !!(M && M.on);
  const dryAvail = !!(M && M.dry_ui === 1 && Array.isArray(M.dry));
  const dryOn = dryAvail && !!M.dry[0], dryCuts = dryAvail ? (M.dry[1] || 0) : 0;
  const EF = L && L.efc, efcCalOn = !!(EF && EF.cal);
  const wrap = $("mxbadgewrap"), badge = $("mxbadge"), efcBadge = $("efccalstatus"), dryBadge = $("drybadge");
  const dryRow = $("dryrow"), drySw = $("drysw");
  if (dryRow) dryRow.hidden = !dryAvail;
  if (drySw && !drySw.dataset.busy) drySw.checked = dryOn;
  if (wrap) wrap.hidden = !(mxOn || efcCalOn || dryOn);
  if (dryBadge) {
    dryBadge.hidden = !dryOn;
    if (dryOn) {
      dryBadge.textContent = dryCuts > 0 ? `DRY-RUN · UV OFF (${dryCuts})` : "DRY-RUN · UV OFF";
      const tip = "The UV lamp is COMPLETELY DISABLED for this print job (LCD still masks layers and axes still move). Turns off automatically after the job ends.";
      if (typeof window.sgSetTip === "function") window.sgSetTip("drybadge", "Dry-Run Active (UV OFF)", tip);
      else { dryBadge.setAttribute("data-tip-t", "Dry-Run Active (UV OFF)"); dryBadge.setAttribute("data-tip-d", tip); }
    }
  }
  if (badge) {
    badge.hidden = !mxOn;
    if (mxOn) {
      const info = mxSummary(M);
      badge.textContent = `Multi Exposure · ${info.short}`;
      if (typeof window.sgSetTip === "function") window.sgSetTip("mxbadge", "Multi Exposure Active", info.tip);
      else { badge.setAttribute("data-tip-t", "Multi Exposure Active"); badge.setAttribute("data-tip-d", info.tip); }
    }
  }
  if (efcBadge) {
    efcBadge.hidden = !efcCalOn;
    if (efcCalOn) {
      const cz = Array.isArray(EF.cz) && EF.cz.length === 6 ? EF.cz : [0, 100, 200, 300, 400, 500];
      const lo = (Math.min(...cz) / 1000).toFixed(2), hi = (Math.max(...cz) / 1000).toFixed(2);
      const mname = ["2-Stage", "Erosion", "Edge Dim"][EF.mode || 0] || "2-Stage";
      const rng = lo === hi ? `${lo} mm` : `${lo}–${hi} mm`;
      const tip = "Zones: " + cz.map((v, i) => `Z${i + 1} ${(v / 1000).toFixed(2)} mm`).join(" · ") +
        `. ${mname} 6-zone Elephant Foot calibration is active for bottom & transition layers; turns off automatically when the print ends.`;
      efcBadge.textContent = `6-Zone EFC · ${mname} · ${rng}`;
      if (typeof window.sgSetTip === "function") window.sgSetTip("efccalstatus", "6-Zone Elephant Foot Calibration Active", tip);
      else { efcBadge.setAttribute("data-tip-t", "6-Zone Elephant Foot Calibration Active"); efcBadge.setAttribute("data-tip-d", tip); }
    }
  }
  const cp = $("calpill");
  if (cp && !($("calprog") && !$("calprog").hidden && cp.textContent === "Working…")) {
    if (mxOn) {
      cp.textContent = `Active · ${mxSummary(M).nz} zones`;
      cp.className = "dlpill on";
    } else if (cp.classList.contains("on")) {
      cp.textContent = "Ready";
      cp.className = "dlpill";
    }
  }
}
if ($("drysw")) {
  $("drysw").addEventListener("change", async () => {
    const sw = $("drysw"), want = sw.checked;
    if (want) {
      sw.checked = false;
      const ok = await ask({
        title: "Enable Dry-Run (UV lamp completely OFF)?",
        body: "<b>This completely disables the UV LED lamp during printing!</b><ul style=\"margin: 8px 0 0; padding-left: 18px\"><li>The resin will <b>NOT</b> cure at all.</li><li>The LCD screen still masks each layer and the Z-axis and tilt mechanism still move normally.</li><li>Intended only for testing (e.g. lookahead, Z/tilt motion, LCD stream).</li><li>Automatically turns back <b>OFF</b> after the print job ends.</li></ul>",
        ok: "Yes, disable UV lamp",
        danger: true
      });
      if (!ok) return;
    }
    sw.dataset.busy = "1";
    sw.disabled = true;
    try {
      await cmd(want ? "dryrun 1" : "dryrun 0");
      sw.checked = want;
      toast(want ? "Dry-Run ON — UV lamp completely disabled for next/current job" : "Dry-Run OFF — UV lamp enabled");
    } catch (e) {
      sw.checked = !want;
      toast("Failed to toggle Dry-Run: " + (e.message || e), true);
    } finally {
      delete sw.dataset.busy;
      sw.disabled = false;
    }
  });
}
function featRender(force) {
  exStudioSyncDots();
  featSelCheck();
  vatRender();
  mxBadgeRender();
  const g = featRows(), rows = g.flatMap(x => x.rows);
  if ($("featcard")) $("featcard").hidden = !rows.length;
  $("feat").hidden = !rows.length;
  if (!rows.length) return;
  const on = rows.filter(r => r.on === true).length, off = rows.filter(r => r.on === false).length, cu = rows.filter(r => r.tag === "custom").length;
  $("fcount").innerHTML = `<b>${on} active</b>` + (cu ? ` · ${cu} custom` : "");
  $("featlist").hidden = false;
  if ($("fxm")) $("fxm").hidden = !(L && L.xm);
  const FEAT_TIPS = {
    mx:   ["Multi Exposure", "Per-zone calibration exposure is active for normal layers (auto-disables when the print ends). Toggle off to abort multi-zone masking, or click to open Calibration Studio."],
    pre:  ["Pre-heat now", "Starts warming the resin vat immediately while idle and enables Auto-heat for prints so starting a job always waits until target temperature is reached."],
    hp:   ["Auto-heat for prints", "Warms the resin to your target temperature before layer 1 starts, then keeps heating continuously between UV exposures (off on UV, pause, or completion)."],
    mix:  ["Resin mixing", "Cycles the build plate smoothly through the vat for the chosen duration to stir settled pigments before printing."],
    tcs:  ["Tilt Custom Speed", "Replaces the printer's stock tilt speeds with your custom two-stage release and return profiles for early (1–N) and normal layers."],
    dw:   ["Dynamic wait", "Uses the force sensor to start UV exposure the moment resin squish settles below your threshold instead of waiting a fixed slicer delay."],
    dl:   ["Dynamic lift", "Starts each release gently (down to 10 °/s) and jumps to fast stage-2 speed as soon as separation is confirmed, staying under your peel force limit."],
    sp:   ["Dynamic Tilt", "Stops the tilt release early once separation and follow-through angle are confirmed, skipping unnecessary empty travel up to 140°."],
    mex:  ["Manual Exposure", "Overrides the print file's bottom and/or normal exposure times on the fly without re-slicing. Resets automatically when the job finishes."],
    rpr:  ["Resin profile", "Automatically matches each layer's exact thickness to your saved exposure time, max wait ceiling, and UV Power % PWM."],
    efc:  ["Elephant Foot", "Automatically compensates bottom and transition layers to eliminate bottom flare/over-exposure while preserving bed adhesion."],
    fan:  ["Cooling Fan", "Silent 25 kHz UV fan controller with Off (stock 100%), Auto (smooth 25 s temperature curve + 60 s cool-down), and Manual modes — both protected by a hard 40 °C thermal safety override to 100%. Click to choose mode and tune settings."],
    det:  ["Failed Print Guard", "On-printer detachment detector (runs in C even with browser closed). Monitors solid layers (≥ 1.5 cm², island ≥ 1.2 cm²) for consecutive No-Peel, low stress, or bare-plate angle collapse with squish & suction vetoes. Click to choose Off / Alert / Auto-Pause and Buzzer."],
    vat:  ["Vat Debris Guard", "Monitors the first descent (probe & levelling) of every print against your auto-learned LEVELS.csv Z baseline and halts Z immediately if cured resin debris is detected before it can crush the PFA or LCD."]
  };
  const NOTE_TIPS = {
    pre:  ["Resin mixing", "Cycles the build plate smoothly through the vat to stir settled pigments before printing."]
  };
  const rowHtml = r => {
    const tip = FEAT_TIPS[r.key] || [r.name, ""];
    const swTipD = r.dis ? r.dis : `Toggle ${r.name} ${r.on ? "off" : "on"}.`;
    const act = r.act ? `<button class="btn sm" type="button" data-act="${r.key}" data-tip-t="${esc(r.act.tipT)}" data-tip-d="${esc(r.act.tipD)}">${esc(r.act.label)}</button>` : "";
    const right = r.auto
      ? `<svg class="fauto-chev" viewBox="0 0 12 12" width="12" height="12" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><polyline points="4.25 2.5 7.75 6 4.25 9.5"/></svg>`
      : r.tag ? `<span class="ftag ${r.tag}">${esc(r.tagTxt || r.tag.toUpperCase())}</span>` :
      `${act}<button class="fsw ${r.on ? "on" : "off"}" role="switch" aria-checked="${r.on}" data-sw="${r.key}" aria-label="${esc(r.name)} ${r.on ? "on" : "off"}"` +
      ` data-tip-t="${esc(r.name)}" data-tip-d="${esc(swTipD)}"${r.dis ? " disabled" : ""}><i></i></button>`;
    const ntip = r.note ? (NOTE_TIPS[r.key] || [r.note.label, ""]) : null;
    const note = r.note ? `<label class="fnote${r.note.dis ? " dis" : ""}" data-tip-t="${esc(ntip[0])}" data-tip-d="${esc(r.note.dis ? r.note.dis : ntip[1])}"><span>${esc(r.note.label)}</span>` +
      `<input type="checkbox" role="switch" data-note="${r.key}"${r.note.on ? " checked" : ""}${r.note.dis ? " disabled" : ""}></label>` : "";
    const drawer = (r.inline && r.expanded)
      ? (r.key === "mix"
          ? `<div class="fdrawer" id="mixdrawer">`
            + `<div class="fslider-row fmix-row">`
            + `<div class="sg-step" data-tip-t="Mixing Duration" data-tip-d="How many minutes to cycle the build plate up and down in the vat to stir resin.">`
            + `<button type="button" class="sg-step-btn" data-mixd="-1" aria-label="Fewer minutes"${r.on ? " disabled" : ""}>−</button>`
            + `<span class="sg-step-val"><input id="mixmin" type="number" min="1" step="1" inputmode="numeric" value="${r.mixMin}" aria-label="Mixing minutes"${r.on ? " disabled" : ""}><em>min</em></span>`
            + `<button type="button" class="sg-step-btn" data-mixd="1" aria-label="More minutes"${r.on ? " disabled" : ""}>+</button>`
            + `</div>`
            + `<button type="button" class="btn${r.on ? " danger" : ""}" id="mixinlinego" data-tip-t="${r.on ? "Stop Mixing" : "Start Mixing"}" data-tip-d="${r.on ? "Stops resin mixing and raises the build plate to Z = 50 mm." : "Starts build-plate stirring for the chosen duration with active debris guard."}"${r.mixBtnDis ? " disabled" : ""}>${r.on ? "Stop mixing" : "Start mixing"}</button>`
            + `</div>`
            + (r.mixSub ? `<div class="sub mt-2">${esc(r.mixSub)}</div>` : "")
            + `</div>`
          : r.key === "det"
          ? `<div class="fdrawer" id="detdrawer">`
            + `<div class="seg full" id="detseg">`
            + `<button type="button" class="${r.detMode === 0 ? "on" : ""}" data-detm="0" data-tip-t="Failed Print Guard Off" data-tip-d="Disables on-printer detachment alerts and auto-pause. Telemetry Studio still highlights detachment layers when reviewing logs.">Off</button>`
            + `<button type="button" class="${r.detMode === 1 ? "on" : ""}" data-detm="1" data-tip-t="Alert Only" data-tip-d="Detects detachment on the printer (3× No-Peel, 4× Bare-Plate, 4/6 Angle Collapse, or 5× Low Stress), logs an alert, optionally beeps, and shows a popup with a Pause Print button without pausing automatically.">Alert</button>`
            + `<button type="button" class="${r.detMode === 2 ? "on" : ""}" data-detm="2" data-tip-t="Alert + Auto-Pause" data-tip-d="Triggers a native print pause (and lifts the build plate cleanly) on sustained detachment confirmation (5+ layers or ≥ 2 rules with no active squish/suction veto), at most once per print so Resume never loops.">Auto-Pause</button>`
            + `</div>`
            + `<div class="fslider-row mt-2"><label class="fnote" style="flex:1 1 auto;margin-top:0" data-tip-t="Detachment Buzzer" data-tip-d="Sounds the printer's built-in buzzer when detachment is detected (2 short beeps on Alert, 3 beeps on Auto-Pause), even if touchscreen click sounds are muted."><span>Printer buzzer on alert / pause</span><input type="checkbox" role="switch" id="detbeep"${r.detBeep ? " checked" : ""}></label>`
            + `<button type="button" class="btn sm" id="detbeeptest" data-tip-t="Test Printer Buzzer" data-tip-d="Plays a short double-beep on the printer's built-in buzzer (idle printer only) to verify audio volume and hardware mapping.">Test</button></div>`
            + `</div>`
          : `<div class="fdrawer" id="fandrawer">`
            + `<div class="seg full" id="fanseg">`
            + `<button type="button" class="${r.fanMode === 0 ? "on" : ""}" data-fanm="0" data-tip-t="Stock Fan Control" data-tip-d="Restores stock firmware fan control (100% during print, 0% idle).">Off (Stock)</button>`
            + `<button type="button" class="${r.fanMode === 2 ? "on" : ""}" data-fanm="2" data-tip-t="Auto Temperature Curve" data-tip-d="Scales fan speed smoothly from 35% (≤ 30 °C) to 100% (40 °C) using a symmetric 25 s UV LED temperature average (no per-layer pulsing), with 40 °C safety override and 60 s post-print cool-down.">Auto</button>`
            + `<button type="button" class="${r.fanMode === 1 ? "on" : ""}" data-fanm="1" data-tip-t="Manual Fixed Speed" data-tip-d="Runs at your chosen fixed 25 kHz PWM % (35–100%) during print, while still overriding to 100% if UV LED temperature hits 40 °C.">Manual</button>`
            + `</div>`
            + (r.fanMode === 2
                ? `<div class="sub mt-2">35→100% over 30–40 °C · 40 °C safety · 60 s cool-down</div>`
                : r.fanMode === 1
                  ? `<div class="fslider-row mt-2" data-tip-t="Manual Fan Speed" data-tip-d="Fixed 25 kHz PWM % (35–100%) during print. Hard thermal safety still forces 100% if UV LED temperature reaches 40 °C.">`
                    + `<span class="sub">Speed</span>`
                    + `<input id="faninline" class="fslider" type="range" min="35" max="100" step="1" value="${r.speed}" aria-label="Manual cooling fan speed">`
                    + `<b class="fslider-val" id="faninlinev">${r.speed}%</b></div>`
                    + `<div class="sub mt-2">Fixed during print · Safety 100% at 40 °C</div>`
                  : `<div class="sub mt-2">Stock firmware control (100% during print, 0% idle).</div>`)
            + `</div>`)
      : "";
    const chev = r.inline ? `<svg class="fchev${r.expanded ? " on" : ""}" viewBox="0 0 12 12" width="12" height="12" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><polyline points="2.5 4.25 6 7.75 9.5 4.25"/></svg>` : "";
    return `<div class="frow${r.auto ? " fauto" : r.on === false ? " off" : ""}${r.expanded ? " exp" : ""}"><div class="ftop"><button class="fname" data-open="${r.key}"${r.inline ? ` aria-expanded="${r.expanded ? "true" : "false"}"` : ""} data-tip-t="${esc(tip[0])}" data-tip-d="${esc(tip[1])}">` +
      `<b>${esc(r.name)}${chev}</b>${r.val ? `<span>${esc(r.val)}</span>` : ""}</button>${right}</div>${note}${drawer}</div>`;
  };
  const autoHead = ta => {
    if (!ta) return "";
    const on = !!ta.on;
    const pName = ["Delicate", "Balanced", "Fast"][ta.pre] || "Balanced";
    const flags = [];
    if (on && L && L.job && L.job.active && ta.raft) flags.push("Raft");
    if (on && (ta.fl & 8)) flags.push("Suction");
    if (on && (ta.fl & 128)) flags.push("Neck");
    if (on && (ta.fl & 16)) flags.push("Overhang");
    if (on && ta.aw) flags.push("Static");
    const sub = on ? `${pName} · ${ta.st} g/cm²${flags.length ? " · " + flags.join(" · ") : ""}` : "Adaptive tilt, lift & wait";
    const preRow = on
      ? `<div class="fauto-pre"><div class="seg full" role="group" aria-label="Full Auto stress budget">`
        + `<button type="button" class="${ta.pre === 0 ? "on" : ""}" data-tapre="0" data-tip-t="Delicate (320 g/cm²)" data-tip-d="Gentle peel stress budget for fragile miniatures, fine supports, and brittle resins (72°/s S1, up to 8.0 kg S4U / 5.0 kg M5U).">Delicate</button>`
        + `<button type="button" class="${ta.pre === 1 ? "on" : ""}" data-tapre="1" data-tip-t="Balanced (480 g/cm²)" data-tip-d="Balanced speed and safety for standard and ABS-like resins (100°/s S1, up to 8.5 kg S4U / 5.5 kg M5U).">Balanced</button>`
        + `<button type="button" class="${ta.pre === 2 ? "on" : ""}" data-tapre="2" data-tip-t="Fast (640 g/cm²)" data-tip-d="Speed-first mode for strong/ABS-like/tough resins and well-supported parts (128°/s S1, up to 10.0 kg S4U / 6.5 kg M5U).">Fast</button>`
        + `</div></div>`
      : "";
    return `<div class="frow fauto-head${on ? " on" : " off"}"><div class="ftop">`
      + `<button class="fname" data-open="tcs" data-tip-t="Full Auto Mode" data-tip-d="Closed-loop 40 Hz adaptive overlay across Dynamic Wait, Tilt Speed, Dynamic Lift, and Dynamic Tilt. Your manual settings stay safely preserved.">`
      + `<b>${on ? `<i class="fauto-dot" aria-hidden="true"></i>` : ""}Full Auto</b><span>${esc(sub)}</span></button>`
      + `<button class="fsw ${on ? "on" : "off"}" role="switch" aria-checked="${on}" data-tamode="${on ? 0 : 1}" aria-label="Full Auto ${on ? "on" : "off"}" data-tip-t="Full Auto Mode" data-tip-d="${on ? "Switch back to your saved manual Tilt Control settings." : "Enable closed-loop Full Auto across all 4 Tilt Control tools."}"><i></i></button>`
      + `</div>${preRow}</div>`;
  };
  const grp = x => `<div class="fgrp"><div class="flabel">${esc(x.t)}</div><div class="fgrp-box${x.tauto && x.tauto.on ? " fauto-grp" : ""}">${autoHead(x.tauto)}${x.rows.map(rowHtml).join("")}</div></div>`;
  const html = `<div class="fcol">${g.map(grp).join("")}</div>`;
  const editingMix = document.activeElement && document.activeElement.id === "mixmin";
  if (!FANU.dragging && !editingMix && (force || html !== FEAT.html)) { $("featlist").innerHTML = html; FEAT.html = html; }
  FEAT.rows = rows;
}
$("featlist").addEventListener("input", e => {
  if (e.target && e.target.id === "faninline") {
    FANU.dragging = true;
    FANU.val = +e.target.value;
    if ($("faninlinev")) $("faninlinev").textContent = e.target.value + "%";
  }
});
$("featlist").addEventListener("change", e => {
  if (e.target && e.target.id === "faninline") {
    FANU.dragging = false;
    fanSetCfg(1, e.target.value);
  } else if (e.target && e.target.id === "detbeep") {
    const on = e.target.checked ? 1 : 0;
    featSend("Detachment Buzzer", [`vatguard det beep ${on}`], "Detachment buzzer " + (on ? "on" : "off"));
  } else if (e.target && e.target.id === "mixmin") {
    const v = Math.max(1, Math.floor(+e.target.value) || 10);
    e.target.value = v;
    if ($("hmin")) $("hmin").value = v;
    try { localStorage.sgmixmin = String(v); } catch (err) {}
    featRender(true);
  }
});
$("featlist").addEventListener("click", e => {
  const md = e.target.closest("[data-mixd]");
  if (md && !md.disabled) {
    const v = Math.max(1, Math.floor((+$("hmin").value || 10)) + +md.dataset.mixd);
    if ($("hmin")) $("hmin").value = v;
    try { localStorage.sgmixmin = String(v); } catch (err) {}
    featRender(true);
    return;
  }
  if (e.target && e.target.id === "mixinlinego" && !e.target.disabled) {
    const r = (FEAT.rows || []).find(x => x.key === "mix");
    if (r && r.go) r.go();
    return;
  }
  const tam = e.target.closest("[data-tamode]");
  if (tam && typeof tiltAutoSet === "function") {
    const A = typeof tiltAuto === "function" ? tiltAuto() : null;
    const want = +tam.dataset.tamode === 1;
    if (!A || !!A.on !== want) tiltAutoSet(want, A ? A.pre : 1);
    return;
  }
  const tap = e.target.closest("[data-tapre]");
  if (tap && typeof tiltAutoSet === "function") {
    const A = typeof tiltAuto === "function" ? tiltAuto() : null;
    const pre = +tap.dataset.tapre;
    if (!A || !A.on || A.pre !== pre) tiltAutoSet(true, pre);
    return;
  }
  const fm = e.target.closest("[data-fanm]");
  if (fm) {
    fanSetCfg(+fm.dataset.fanm, FANU.val);
    return;
  }
  if (e.target && e.target.id === "detbeeptest") {
    featSend("Buzzer Test", ["slowbeep test"], "Buzzer test sent");
    return;
  }
  const dm = e.target.closest("[data-detm]");
  if (dm) {
    const m = +dm.dataset.detm;
    if (m > 0) DETU.lastOn = m;
    if (typeof telSetDetachAlert === "function") telSetDetachAlert(m > 0);
    featSend("Failed Print Guard", [`vatguard det ${m}`], "Failed Print Guard: " + (m === 2 ? "Auto-Pause" : m === 1 ? "Alert" : "off"));
    return;
  }
  const sw = e.target.closest("[data-sw]"), act = e.target.closest("[data-act]"), op = e.target.closest("[data-open]");
  const row = k => (FEAT.rows || []).find(r => r.key === k);
  if (sw && !sw.disabled) { const r = row(sw.dataset.sw); if (r) r.go(); }
  else if (act) { const r = row(act.dataset.act); if (r) { if (r.actGo) r.actGo(); else if (r.open) r.open(); } }
  else if (op) { const r = row(op.dataset.open); if (r && r.open) r.open(); }
});
// a feature clicked in the Features card: the page scrolls to its card and the card takes the green of the "on" switches, fading out in
// 10 s (CSS animation fselfade; class removed at its end); the card of a feature that is OFF is greyed instead (.fsoff, no fade). The open
// handlers above run first: this listener sits on the parent.
const FEAT_CARD = {pre: "heatcard", hp: "heatcard", sp: "tiltcard", tcs: "tiltcard", dw: "dwcard", dl: "tiltcard", mex: "excard", rpr: "rpcard", efc: "efccard", log: "histcard",
                   xmopen: "xmcard", zmopen: "zmcard"}, FEAT_KEY = {};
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
  const b = e.target.closest("[data-open], #xmopen, #zmopen");
  if (!b) return;
  const key = b.dataset.open || FEAT_KEY[b.id], r = key && (FEAT.rows || []).find(x => x.key === key);
  featFocus(FEAT_CARD[b.dataset.open || b.id], key, !!r && (r.on === false || !!r.idle));
});
$("featlist").addEventListener("change", e => {
  const n = e.target.closest("[data-note]");
  if (n && !n.disabled) { const r = (FEAT.rows || []).find(x => x.key === n.dataset.note); if (r && r.note && !r.note.dis) r.note.go(); }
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
  $("w" + i).addEventListener("input", () => {
    lsSet("sgweb.w" + i, $("w" + i).value);
    const nv = W(i);
    if (C.pts[i].w != null && C.pts[i].w !== nv) { C.pts[i] = {}; C.result = null; if (C.step > i + 2) C.step = i + 2; }
    calRender();
  }); });

const CAL_SHORT = ["No plate", "Plate", "Weight 1", "Weight 2", "Weight 3"];
function calArt(st) {
  // Unified 620x240 telemetry-studio elevation across all 5 steps (zero height/font jump vs Intro & Summary)
  const defs = `<defs>` +
    `<linearGradient id="cf-s" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--fill1)" stop-opacity=".9"/><stop offset="100%" stop-color="var(--card2)" stop-opacity=".45"/></linearGradient>` +
    `<linearGradient id="cf-g" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--gfill)" stop-opacity=".32"/><stop offset="100%" stop-color="var(--gfill)" stop-opacity=".08"/></linearGradient>` +
    `<linearGradient id="cf-a" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--warn)" stop-opacity=".34"/><stop offset="100%" stop-color="var(--warn)" stop-opacity=".10"/></linearGradient>` +
    `</defs>`;
  const chassis =
    `<line x1="120" y1="194" x2="500" y2="194" stroke="var(--line)" stroke-width="1.3"/>` +
    `<rect x="130" y="194" width="360" height="6" rx="3" fill="var(--fill1)" opacity=".55"/>` +
    `<rect x="166" y="34" width="32" height="160" rx="4" fill="url(#cf-s)" stroke="var(--bd3)" stroke-width="1.5"/>` +
    `<rect x="162" y="29" width="40" height="6" rx="2" fill="var(--bd2)" stroke="var(--bd3)" stroke-width="1.1"/>` +
    `<line x1="182" y1="43" x2="182" y2="185" stroke="var(--bd2)" stroke-width="2.2" stroke-linecap="round"/>` +
    `<rect x="195" y="64" width="22" height="38" rx="4" fill="var(--card2)" stroke="var(--bd3)" stroke-width="1.5"/>` +
    `<path d="M217 75 H376 V93 H332 V89 H217 Z" fill="var(--card2)" stroke="var(--bd3)" stroke-width="1.5" stroke-linejoin="round"/>` +
    `<rect x="330" y="93" width="48" height="11" rx="2.5" fill="var(--bd2)" stroke="var(--bd3)" stroke-width="1.3"/>` +
    `<circle cx="374" cy="98.5" r="2.2" fill="var(--ink2)"/>`;

  const plateShape = (dy, stroke, fill, extra) =>
    `<g transform="translate(0 ${dy})"${extra || ""}>` +
      `<rect x="338" y="104" width="32" height="22" rx="3" fill="${fill}" stroke="${stroke}" stroke-width="1.6"/>` +
      `<line x1="348" y1="108" x2="348" y2="122" stroke="${stroke}" stroke-width="1.2" opacity=".65"/>` +
      `<line x1="360" y1="108" x2="360" y2="122" stroke="${stroke}" stroke-width="1.2" opacity=".65"/>` +
      `<path d="M256 142 L264 126 H444 L452 142 Z" fill="${fill}" stroke="${stroke}" stroke-width="1.7" stroke-linejoin="round"/>` +
      `<line x1="261" y1="138" x2="447" y2="138" stroke="${stroke}" stroke-width="1.1" opacity=".6"/>` +
    `</g>`;

  if (st.kind === "noplate") {
    const leverOpen =
      `<line x1="374" y1="98" x2="399" y2="72" stroke="var(--ambertxt)" stroke-width="2.8" stroke-linecap="round"/>` +
      `<circle cx="401" cy="70" r="3.2" fill="var(--ambertxt)"/>`;
    return `<svg viewBox="0 0 620 240" fill="none">${defs}${chassis}${leverOpen}` +
      `<rect x="336" y="106" width="36" height="5" rx="2" stroke="var(--amberbd)" stroke-width="1.2" stroke-dasharray="3 2"/>` +
      `<line x1="354" y1="115" x2="354" y2="134" stroke="var(--ambertxt)" stroke-width="2.2" stroke-linecap="round"/>` +
      `<path d="M347 128 L354 136 L361 128" stroke="var(--ambertxt)" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"/>` +
      plateShape(34, "var(--ambertxt)", "url(#cf-a)", ` stroke-dasharray="5 3"`) +
      `<text x="310" y="224" text-anchor="middle" fill="var(--ink2)" font-size="12" font-family="var(--font-sans)">Unlock lever &amp; slide build plate completely off the Z arm</text>` +
      `</svg>`;
  }

  const leverLocked =
    `<line x1="374" y1="98" x2="408" y2="98" stroke="var(--gtxt)" stroke-width="3" stroke-linecap="round"/>` +
    `<circle cx="410" cy="98" r="3.2" fill="var(--gtxt)"/>`;

  if (st.kind === "plate") {
    return `<svg viewBox="0 0 620 240" fill="none">${defs}${chassis}${leverLocked}` +
      plateShape(0, "var(--gfill)", "url(#cf-g)") +
      `<circle cx="486" cy="118" r="22" fill="var(--gfill)" opacity=".14"/>` +
      `<circle cx="486" cy="118" r="15" fill="var(--onbg)" stroke="var(--gfill)" stroke-width="1.8"/>` +
      `<path d="M479 118 L484 123 L494 113" stroke="var(--gtxt)" stroke-width="2.3" stroke-linecap="round" stroke-linejoin="round"/>` +
      `<text x="310" y="224" text-anchor="middle" fill="var(--ink2)" font-size="12" font-family="var(--font-sans)">Dry, empty build plate mounted under the Z arm &amp; lever locked</text>` +
      `</svg>`;
  }

  const wVal = W(st.i), lbl = wVal > 0 ? `${wVal} g` : `W${st.i + 1}`;
  const note = st.i > 0
    ? `Remove Weight ${st.i} first — place only ${lbl} centered on the arm end`
    : `Place ${lbl} centered directly on top of the arm end`;
  const noteCol = st.i > 0 ? "var(--ambertxt)" : "var(--ink2)";
  const weight =
    `<line x1="354" y1="8" x2="354" y2="24" stroke="var(--ambertxt)" stroke-width="2.2" stroke-linecap="round"/>` +
    `<path d="M347 18 L354 26 L361 18" stroke="var(--ambertxt)" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"/>` +
    `<rect x="342" y="29" width="24" height="8" rx="3" fill="url(#cf-a)" stroke="var(--ambertxt)" stroke-width="1.6"/>` +
    `<path d="M332 37 H376 L383 75 H325 Z" fill="url(#cf-a)" stroke="var(--ambertxt)" stroke-width="1.7" stroke-linejoin="round"/>` +
    `<text x="354" y="61" text-anchor="middle" fill="var(--ambertxt)" font-size="12" font-weight="700" font-family="var(--font-mono)">${esc(lbl)}</text>`;
  return `<svg viewBox="0 0 620 240" fill="none">${defs}${chassis}${leverLocked}` +
    plateShape(0, "var(--bd3)", "url(#cf-s)") +
    weight +
    `<text x="310" y="224" text-anchor="middle" fill="${noteCol}" font-size="12" font-family="var(--font-sans)">${esc(note)}</text>` +
    `</svg>`;
}

function calStepCopy(st) {
  if (st.kind === "noplate") return {
    title: "Remove the build plate",
    items: [
      "Loosen the locking handle and take the build plate completely off the Z arm.",
      "Make sure nothing is resting on or leaning against the arm.",
      "Take your hands off, wait a second, and press Measure."
    ],
    btn: "Measure empty arm"
  };
  if (st.kind === "plate") return {
    title: "Mount the empty build plate",
    items: [
      "Wipe the plate clean and <b>dry</b> (no resin or objects on it).",
      "Slide it onto the Z arm and <b>lock the handle</b> firmly.",
      "Take your hands off, check the live delta below, and press Measure."
    ],
    btn: "Measure empty plate"
  };
  const w = W(st.i), wTxt = `<b>${w} g</b>`;
  if (st.i === 0) return {
    title: `Place Weight 1 (${w} g)`,
    items: [
      `Set <b>only Weight 1</b> (${wTxt}) centered directly on top of the arm end holding the plate.`,
      "Avoid bumping the printer or leaning on the desk while it measures.",
      "Let go completely, wait a second, and press Measure."
    ],
    btn: `Measure Weight 1 (${w} g)`
  };
  return {
    title: `Swap to Weight ${st.i + 1} (${w} g)`,
    items: [
      `<b>Remove Weight ${st.i} first</b> so only ${wTxt} is resting on the arm.`,
      `Place Weight ${st.i + 1} (${wTxt}) centered directly on top of the arm end.`,
      "Let go completely, check the live delta below, and press Measure."
    ],
    btn: `Measure Weight ${st.i + 1} (${w} g)`
  };
}

function calWeightState() {
  const allW = [0, 1, 2].every(i => W(i) > 0);
  const sameW = allW && (W(0) === W(1) || W(1) === W(2) || W(0) === W(2));
  return {allW, sameW, ok: allW && !sameW};
}

function calLiveUpdate() {
  if (!C.open || C.screen !== "step" || !L) return;
  const st = STEPS[C.step];
  const k = Math.abs(L.k) || sgDefaultK(), sdLim = sdRawLim(k);
  const raw = readings.length ? readings[readings.length - 1][2] : NaN;
  const last = readings.slice(-STEADY_N).map(r => r[2]);
  const steady = last.length >= 6 && robustStats(last)[1] <= sdLim;
  const lbl = $("callivelbl"), val = $("calliveval"), pill = $("callivest");
  if (!Number.isFinite(raw)) {
    lbl.textContent = "Live sensor";
    val.textContent = ST.sensor.ok ? "Waiting for readings…" : "Sensor offline";
    pill.textContent = ST.sensor.ok ? "Waiting" : "Offline";
    pill.className = ST.sensor.ok ? "dlpill" : "dlpill bad";
    return;
  }
  const rawTxt = `${fmtNum(Math.round(raw))} raw`;
  if (st.kind === "noplate") {
    lbl.textContent = "Live Z-arm reading";
    val.textContent = rawTxt;
  } else if (st.kind === "plate" && C.noplate != null) {
    const dg = (C.noplate - raw) / k;
    lbl.textContent = "Change from empty arm (expected plate)";
    val.textContent = `${dg >= 0 ? "+" : ""}${fmtNum(Math.round(dg))} g · ${rawTxt}`;
  } else if (st.kind === "load" && C.plate != null) {
    const dg = (C.plate - raw) / k, exp = W(st.i);
    lbl.textContent = `Added on plate (expected ${exp} g)`;
    val.textContent = `${dg >= 0 ? "+" : ""}${fmtNum(Math.round(dg))} g · ${rawTxt}`;
  } else {
    lbl.textContent = "Live reading";
    val.textContent = rawTxt;
  }
  pill.textContent = C.cap ? "Measuring" : steady ? "Steady" : "Moving";
  pill.className = "dlpill " + (C.cap ? "lo" : steady ? "on" : "red");
}

function calRender() {
  if (!C.open) return;
  if (C.result) C.screen = "done";
  const cal = L && L.cal;
  const plInfo = cal && cal.plate >= 50
    ? ` · plate ${cal.plate.toFixed(0)} g · peel floor ${cal.pmin.toFixed(0)} g`
    : cal && cal.pmin > 0 ? ` · default peel floor ${cal.pmin.toFixed(0)} g` : "";
  $("calcur").textContent = L ? `${cal && cal.done ? "Calibrated" : "Not calibrated yet (factory default)"} · ${L.k} raw/g${plInfo}` +
    (C.last ? ` · saved ${C.last} UTC` : "") : "";
  const uncal = !!(cal && !cal.done && !cal.skip);
  $("calfirst").hidden = !(C.screen === "intro" && (C.firstRun || uncal));
  $("calsaved").hidden = !C.savedMsg || C.screen !== "step";
  if (C.savedMsg && C.screen === "step") $("calsaved").textContent = C.savedMsg;
  const busy = (L && L.job && L.job.active) || (status && curStatus() !== 0);
  const ws = calWeightState();
  const isDone = n => (STEPS[n].kind === "noplate" && C.noplate != null) ||
    (STEPS[n].kind === "plate" && C.plate != null) ||
    (STEPS[n].kind === "load" && C.pts[STEPS[n].i].load != null);

  const railKey = `${C.screen}|${C.step}|${STEPS.map((_, n) => isDone(n) ? 1 : 0).join("")}`;
  if (C._railKey !== railKey) {
    C._railKey = railKey;
    const prepDone = C.screen !== "intro";
    const prepCur = C.screen === "intro";
    const prepCls = "lvl-step" + (prepDone ? " done" : prepCur ? " cur" : "");
    const prepEl = `<div class="${prepCls}"${prepCur ? ' aria-current="step"' : ""}><span class="lvl-step-n">${prepDone ? "✓" : 1}</span><span class="lvl-step-l">Prepare</span></div>`;
    $("calrail").innerHTML = prepEl + STEPS.map((s, n) => {
      const done = isDone(n) && !(C.screen === "step" && n === C.step);
      const cur = C.screen === "step" && n === C.step;
      const cls = "lvl-step" + (done ? " done" : cur ? " cur" : "");
      return `<div class="${cls}"${cur ? ' aria-current="step"' : ""}><span class="lvl-step-n">${done ? "✓" : n + 2}</span><span class="lvl-step-l">${CAL_SHORT[n]}</span></div>`;
    }).join("");
  }

  $("calintro").hidden = C.screen !== "intro";
  $("calstepbox").hidden = C.screen !== "step";
  $("calres").hidden = C.screen !== "done";
  $("calbtns").hidden = false;
  $("calstart").hidden = C.screen !== "intro";
  $("calgo").hidden = C.screen !== "step";
  $("calwedit").hidden = C.screen !== "step" || STEPS[C.step].kind !== "load";
  $("calskip").hidden = C.screen !== "intro" || !(C.firstRun || uncal);
  $("calback").hidden = C.screen !== "step";
  if ($("calbackres")) $("calbackres").hidden = C.screen !== "done";
  if ($("calredo")) $("calredo").hidden = C.screen !== "done";
  if ($("calapply")) {
    $("calapply").hidden = C.screen !== "done";
    $("calapply").disabled = !(C.result && C.result.plateOk && C.result.kValid);
  }

  if (C.screen === "intro") {
    $("calwpill").textContent = "Setup";
    $("calwpill").className = "dlpill lo";
    $("caltitle").textContent = "Before you start";
    if ($("calvtag")) $("calvtag").textContent = "Setup · 5 Steps";
    if ($("calvbadge")) $("calvbadge").textContent = "~2 min · Linear Fit";
    const introKey = `intro|${W(0)}|${W(1)}|${W(2)}`;
    if (C._artKey !== introKey) {
      C._artKey = introKey;
      $("calart").innerHTML = `<svg viewBox="0 0 620 240" fill="none" xmlns="http://www.w3.org/2000/svg">
        <defs>
          <linearGradient id="ci-a" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--warn)" stop-opacity=".32"/><stop offset="100%" stop-color="var(--warn)" stop-opacity=".08"/></linearGradient>
          <linearGradient id="ci-g" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--gfill)" stop-opacity=".32"/><stop offset="100%" stop-color="var(--gfill)" stop-opacity=".08"/></linearGradient>
        </defs>
        <line x1="206" y1="20" x2="206" y2="220" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 4" opacity=".7"/>
        <line x1="414" y1="20" x2="414" y2="220" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 4" opacity=".7"/>

        <g transform="translate(0, 14)">
          <rect x="74" y="34" width="58" height="22" rx="4" fill="var(--card2)" stroke="var(--ambertxt)" stroke-width="1.6"/>
          <line x1="132" y1="45" x2="154" y2="26" stroke="var(--ambertxt)" stroke-width="2.4" stroke-linecap="round"/>
          <circle cx="155" cy="25" r="2.8" fill="var(--ambertxt)"/>
          <path d="M58 92 L66 76 H140 L148 92 Z" fill="url(#ci-a)" stroke="var(--amberbd)" stroke-width="1.5" stroke-dasharray="4 3"/>
          <text x="103" y="142" text-anchor="middle" fill="var(--ambertxt)" font-size="12.5" font-weight="700" font-family="var(--font-sans)">Step 1 · Empty Arm</text>
          <text x="103" y="162" text-anchor="middle" fill="var(--muted)" font-size="11.5" font-family="var(--font-sans)">Zero reference with</text>
          <text x="103" y="179" text-anchor="middle" fill="var(--muted)" font-size="11.5" font-family="var(--font-sans)">build plate removed</text>
        </g>

        <g transform="translate(206, 14)">
          <rect x="75" y="34" width="58" height="22" rx="4" fill="var(--card2)" stroke="var(--gfill)" stroke-width="1.6"/>
          <line x1="133" y1="45" x2="160" y2="45" stroke="var(--gtxt)" stroke-width="2.6" stroke-linecap="round"/>
          <circle cx="161" cy="45" r="2.8" fill="var(--gtxt)"/>
          <path d="M54 74 L62 58 H146 L154 74 Z" fill="url(#ci-g)" stroke="var(--gfill)" stroke-width="1.7"/>
          <text x="104" y="142" text-anchor="middle" fill="var(--gtxt)" font-size="12.5" font-weight="700" font-family="var(--font-sans)">Step 2 · Dry Plate</text>
          <text x="104" y="162" text-anchor="middle" fill="var(--muted)" font-size="11.5" font-family="var(--font-sans)">Weighs build plate &amp;</text>
          <text x="104" y="179" text-anchor="middle" fill="var(--muted)" font-size="11.5" font-family="var(--font-sans)">sets peel detection floor</text>
        </g>

        <g transform="translate(414, 14)">
          <rect x="46" y="64" width="30" height="30" rx="5" fill="url(#ci-a)" stroke="var(--amberbd)" stroke-width="1.5"/>
          <rect x="88" y="50" width="30" height="44" rx="5" fill="url(#ci-a)" stroke="var(--amberbd)" stroke-width="1.5"/>
          <rect x="130" y="34" width="30" height="60" rx="5" fill="url(#ci-a)" stroke="var(--ambertxt)" stroke-width="1.7"/>
          <text x="103" y="142" text-anchor="middle" fill="var(--ink)" font-size="12.5" font-weight="700" font-family="var(--font-sans)">Steps 3–5 · 3 Weights</text>
          <text x="103" y="162" text-anchor="middle" fill="var(--ambertxt)" font-size="11.5" font-weight="600" font-family="var(--font-mono)">${W(0) || "?"} g · ${W(1) || "?"} g · ${W(2) || "?"} g</text>
          <text x="103" y="179" text-anchor="middle" fill="var(--muted)" font-size="11.5" font-family="var(--font-sans)">Fits exact sensor slope</text>
        </g>
      </svg>`;
    }
    const h = $("calwhint");
    if (busy) {
      h.textContent = "Printer is busy — wait until it is idle before starting calibration.";
      h.className = "mxban cal-wiz-hint warn";
    } else if (!ST.sensor.ok) {
      h.textContent = "Force sensor is not reporting right now. Check the connection and try again.";
      h.className = "mxban cal-wiz-hint warn";
    } else if (!ws.allW) {
      h.textContent = "Enter all 3 reference weights in grams above to continue (e.g. 200, 500, 1000).";
      h.className = "mxban cal-wiz-hint";
    } else if (ws.sameW) {
      h.textContent = "All 3 weights must be different — replace the duplicate value above.";
      h.className = "mxban cal-wiz-hint warn";
    } else if (!AUTH.in) {
      h.textContent = "Ready! You can start now — you will be asked to log in when measuring.";
      h.className = "mxban cal-wiz-hint";
    } else {
      h.textContent = `Ready to calibrate with ${W(0)} g, ${W(1)} g, and ${W(2)} g.`;
      h.className = "mxban cal-wiz-hint ok";
    }
    $("calstart").disabled = busy || !ST.sensor.ok || !ws.ok;
    $("calstart").textContent = C.noplate != null ? "Resume steps" : "Start 5 steps";
    return;
  }

  if (C.screen === "step") {
    const st = STEPS[C.step], copy = calStepCopy(st);
    $("calwpill").textContent = `Step ${C.step + 1} of ${STEPS.length}`;
    $("calwpill").className = "dlpill red";
    $("caltitle").textContent = copy.title;
    if ($("calvtag")) $("calvtag").textContent = `Step ${C.step + 1} of ${STEPS.length} · ${CAL_SHORT[C.step]}`;
    if ($("calvbadge")) $("calvbadge").textContent = C.cap ? "Measuring…" : "Hands Off";
    const stepArtKey = `step|${C.step}|${W(0)}|${W(1)}|${W(2)}`;
    if (C._artKey !== stepArtKey) {
      C._artKey = stepArtKey;
      $("calart").innerHTML = calArt(st);
      $("calchecks").innerHTML = copy.items.map(t => `<li><span>${t}</span></li>`).join("");
    }
    const needW = st.kind === "load" && !ws.ok;
    $("calgo").disabled = !!C.cap || busy || needW || !ST.sensor.ok;
    $("calgo").textContent = C.cap ? "Measuring…" : copy.btn;
    $("calback").disabled = !!C.cap;
    $("calwedit").disabled = !!C.cap;
    calLiveUpdate();
    return;
  }

  $("calwpill").textContent = "Summary";
  $("calwpill").className = "dlpill on";
  $("caltitle").textContent = "Review & apply";
  if ($("calvtag")) $("calvtag").textContent = "Calibration Complete";
  if ($("calvbadge")) $("calvbadge").textContent = C.result ? `Max error ±${C.result.max_err_g.toFixed(1)} g` : "Ready to Apply";
  const doneKey = C.result ? `done|${C.result.k.toFixed(3)}|${C.result.max_err_g.toFixed(2)}` : "done";
  if (C._artKey !== doneKey) {
    C._artKey = doneKey;
    let plotSvg = "";
    if (C.result && Array.isArray(C.result.rows) && C.result.rows.length) {
      const rows = C.result.rows;
      const maxW = Math.max(...rows.map(r => r.w), 1) * 1.12;
      const maxD = Math.max(...rows.map(r => Math.abs(r.d)), 1) * 1.12;
      const pxL = 290, pxR = 576, pyT = 38, pyB = 188;
      const xOf = w => pxL + (w / maxW) * (pxR - pxL);
      const yOf = d => pyB - (Math.abs(d) / maxD) * (pyB - pyT);
      const kAbs = Math.abs(C.result.k);
      const yFitEnd = yOf(kAbs * maxW);
      plotSvg =
        `<line x1="${pxL}" y1="${pyB}" x2="${pxR}" y2="${pyB}" stroke="var(--line)" stroke-width="1.2"/>` +
        `<line x1="${pxL}" y1="${pyT}" x2="${pxL}" y2="${pyB}" stroke="var(--line)" stroke-width="1.2"/>` +
        `<line x1="${pxL}" y1="${((pyT + pyB) / 2).toFixed(1)}" x2="${pxR}" y2="${((pyT + pyB) / 2).toFixed(1)}" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 4" opacity=".6"/>` +
        `<line x1="${pxL}" y1="${pyB}" x2="${pxR}" y2="${Math.max(pyT, yFitEnd).toFixed(1)}" stroke="var(--gfill)" stroke-width="2.2" stroke-linecap="round"/>` +
        rows.map(r => {
          const cx = xOf(r.w).toFixed(1), cy = yOf(r.d).toFixed(1);
          return `<circle cx="${cx}" cy="${cy}" r="9" fill="var(--gfill)" opacity=".18"/>` +
            `<circle cx="${cx}" cy="${cy}" r="4.5" fill="var(--gfill)" stroke="var(--canvas-bg)" stroke-width="1.6"/>` +
            `<text x="${cx}" y="${(+cy - 11).toFixed(1)}" text-anchor="middle" fill="var(--ink2)" font-size="10.5" font-weight="600" font-family="var(--font-mono)">${r.w} g</text>`;
        }).join("") +
        `<text x="${(pxL + pxR) / 2}" y="212" text-anchor="middle" fill="var(--muted)" font-size="10.5" font-family="var(--font-sans)">Known weight (g) → linear sensor fit</text>`;
    }
    $("calart").innerHTML = `<svg viewBox="0 0 620 240" fill="none" xmlns="http://www.w3.org/2000/svg">
      <line x1="252" y1="22" x2="252" y2="216" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 4" opacity=".7"/>
      <circle cx="132" cy="96" r="46" fill="var(--gfill)" opacity=".12"/>
      <circle cx="132" cy="96" r="34" fill="var(--onbg)" stroke="var(--gfill)" stroke-width="2.2"/>
      <path d="M116 96 L127 107 L149 85" stroke="var(--gtxt)" stroke-width="3.4" stroke-linecap="round" stroke-linejoin="round"/>
      <text x="132" y="160" text-anchor="middle" fill="var(--ink)" font-size="13" font-weight="700" font-family="var(--font-sans)">Linear Fit Ready</text>
      <text x="132" y="180" text-anchor="middle" fill="var(--muted)" font-size="11" font-family="var(--font-sans)">Review values &amp; apply</text>
      ${plotSvg}
    </svg>`;
  }
}

function calCapture() {
  if (C.open && AUTH.in && C.autoWas && !C.autoPaused) {
    C.autoPaused = true;
    cmd("auto 0").catch(e => toast("Could not pause auto-tare: " + e.message, true));
  }
  C.savedMsg = "";
  C.cap = {from: lastSeq, phase: "steady", t0: Date.now(), vals: []};
  $("progtxt").textContent = "Waiting for a steady reading…";
  $("bar").style.width = "0";
  calRender();
}

function calBtnSync() {
  const b = $("calopen");
  if (!b) return;
  const need = !!(L && L.cal && L.cal.ready && !L.cal.done);
  b.classList.toggle("sg-btn-attn-blue", need);
}

// called on every poll: advances a running capture & refreshes live sensor readout
function calTick() {
  calBtnSync();
  if (C.open && C.screen === "step") calLiveUpdate();
  const c = C.cap;
  if (!c || !L) return;
  const k = Math.abs(L.k) || sgDefaultK(), sdLim = sdRawLim(k);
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
    C.savedMsg = `✓ Step 1 saved: empty arm ${fmtNum(Math.round(m))} raw (±${(sd / k).toFixed(2)} g)`;
  } else if (st.kind === "plate") {
    if (Math.abs(m - C.noplate) < PLATE_MIN_RAW) {
      $("progtxt").innerHTML = `<span class="warn-txt">Build plate not detected (only ${Math.abs((C.noplate - m) / k).toFixed(1)} g change). Mount the empty build plate and try again.</span>`;
      $("bar").style.width = "0";
      return calRender();
    }
    C.plate = m;
    C.savedMsg = `✓ Step 2 saved: plate ~${Math.abs((C.noplate - m) / k).toFixed(0)} g (±${(sd / k).toFixed(2)} g)`;
  } else {
    if (Math.abs(m - C.plate) < NOLOAD_RAW) {
      $("progtxt").innerHTML = `<span class="warn-txt">No load seen on plate (only ${((C.plate - m) / k).toFixed(1)} g). Is Weight ${st.i + 1} on the plate?</span>`;
      $("bar").style.width = "0";
      return calRender();
    }
    const p = C.pts[st.i];
    p.zero = C.plate; p.load = m; p.w = W(st.i);
    C.savedMsg = `✓ Step ${st.i + 3} saved: Weight ${st.i + 1} (${p.w} g) · Δ ${fmtNum(Math.round(C.plate - m))} raw`;
  }
  $("progtxt").textContent = "";
  $("bar").style.width = "0";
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
  C.screen = "done";
  const kDisp = Math.abs(k) < 1000 ? k.toFixed(2) : Math.round(k);
  const deltaTxt = L ? ` (${((k / L.k - 1) * 100 >= 0 ? "+" : "") + ((k / L.k - 1) * 100).toFixed(1)}% vs ${L.k})` : "";
  const verdict = good
    ? `<b>Calibration looks great.</b> Linear fit error is ${maxErr.toFixed(1)} g (offset ${(off / k).toFixed(1)} g). Click <b>Apply on the printer</b> to save it.`
    : !plateOk
      ? `<b>Check build plate weight (${plate_g.toFixed(1)} g).</b> It should be between 50–5000 g. Verify Step 1 was empty arm and Step 2 was empty plate.`
      : `<b>Check accuracy before saving.</b> Max error is ${maxErr.toFixed(1)} g (${(maxRel * 100).toFixed(1)}%), offset ${(off / k).toFixed(1)} g. Make sure weights were centered and didn't move.`;
  $("calres").innerHTML =
    `<div class="cal-wiz-verdict ${good ? "ok" : "warn"}">${verdict}</div>` +
    `<div class="cal-wiz-kpis">` +
      `<div class="stat"><div class="label">Sensitivity</div><b>${kDisp}</b><div class="sub">raw/g${deltaTxt}</div></div>` +
      `<div class="stat"><div class="label">Build plate</div><b>${plateOk ? plate_g.toFixed(0) + " g" : "Check"}</b><div class="sub">${fmtNum(Math.round(dPlate))} raw</div></div>` +
      `<div class="stat"><div class="label">Peel floor</div><b>${plateOk ? peak_min.toFixed(0) + " g" : "–"}</b><div class="sub">${Math.round(PLATE_BUOY_K * 100)}% of plate</div></div>` +
    `</div>` +
    `<table class="res"><tr><th>Weight</th><th>Sensor change</th><th>Sensitivity</th><th>Measured</th><th>Error</th></tr>` +
    rows.map(r => `<tr><td>${r.w} g</td><td>${fmtNum(Math.round(r.d))}</td><td>${r.ki.toFixed(2)}</td>` +
      `<td>${r.reads.toFixed(1)} g</td><td>${(r.err >= 0 ? "+" : "") + r.err.toFixed(1)} g</td></tr>`).join("") + `</table>` +
    `<div class="sub mt-2">Tip: you can remove the last weight from the build plate now.</div>`;
  if ($("calapply")) $("calapply").onclick = calApply;
  if ($("calbackres")) $("calbackres").onclick = () => { C.result = null; C.screen = "step"; C.savedMsg = ""; $("calres").innerHTML = ""; C.step = STEPS.length - 1; $("progtxt").textContent = ""; $("bar").style.width = "0"; calRender(); };
  if ($("calredo")) $("calredo").onclick = calReset;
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
    calReset();
    welcomeRender();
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
  toast("Calibration skipped · open Calibrate Force Sensor in Calibration anytime");
}

// ---------- First-time Welcome & Setup Popup (#welcomedlg) ----------
let welcomeShown = false, welcomePwJustSet = false, welcomePwBusy = false;

function welcomeRender() {
  const dlg = $("welcomedlg");
  if (!dlg) return;
  const needPw = !!AUTH.setup;
  const calReady = !!(L && L.cal && L.cal.ready);
  const calDone = !!(calReady && L.cal.done);

  // Step 1: Password
  const s1 = $("welc-s1"), n1 = $("welc-n1"), p1 = $("welcpwpill"), sub1 = $("welcpwsub"), f1 = $("welcpwform");
  s1.className = "welc-step" + (needPw ? " cur" : " done");
  n1.textContent = needPw ? "1" : "✓";
  p1.className = "dlpill " + (needPw ? "red" : "on");
  p1.textContent = needPw ? "Required" : "Done";
  sub1.textContent = needPw
    ? "No default password is set — choose your own (4–64 characters) to unlock controls, updates, and telnet. No current password needed."
    : (welcomePwJustSet ? "Password saved — you are now logged in." : "Printer password is already configured.");
  f1.hidden = !needPw;

  // Step 2: Force Sensor Calibration
  const s2 = $("welc-s2"), n2 = $("welc-n2"), p2 = $("welccalpill"), sub2 = $("welccalsub"), row2 = $("welccalrow"), btn2 = $("welccal"), hint2 = $("welccalhint");
  s2.className = "welc-step" + (calDone ? " done" : (!needPw ? " cur" : ""));
  n2.textContent = calDone ? "✓" : "2";
  p2.className = "dlpill " + (calDone ? "on" : (calReady ? "lo" : ""));
  p2.textContent = calDone ? "Calibrated" : (calReady ? "Recommended" : "Checking…");
  sub2.textContent = calDone
    ? `Force sensor calibrated (${L.k} raw/g). You can re-run calibration anytime in Calibration → Force Sensor.`
    : "A quick 5-step wizard weighs your build plate and calibrates force readings in grams so Dynamic Wait, Dynamic Lift, and peel detection match your printer.";
  row2.hidden = calDone;
  btn2.disabled = needPw;
  btn2.className = "btn" + (!needPw && !calDone ? " primary" : "");
  hint2.hidden = !needPw;

  // Optional 16K Force Sensor 40 Hz banner (only shown on Saturn 4 Ultra 16K when 40 Hz is active/staged)
  const g40 = $("welc-gauge40");
  if (g40) {
    const showG40 = typeof GMODE !== "undefined" && GMODE.supported && GMODE.file_mode === "40hz";
    g40.hidden = !showG40;
    if (showG40) {
      const pend = !!GMODE.pending;
      g40.className = "welc-step " + (pend ? "cur" : "done");
      $("welcg40n").textContent = pend ? "!" : "✓";
      $("welcg40pill").className = "dlpill " + (pend ? "red" : "on");
      $("welcg40pill").textContent = pend ? "Power cycle" : "40 Hz active";
      $("welcg40t").textContent = pend ? "40 Hz Force Sensor Mode Staged" : "40 Hz Force Sensor Detected";
      $("welcg40sub").textContent = pend
        ? "40 Hz force sensor firmware is staged — perform a physical power cycle to activate it. The new Full Auto Tilt Control mode is specifically tuned for 40 Hz. You can switch back to Stock 5 Hz anytime in System → Diagnostics & Services."
        : "40 Hz force sensor mode detected — the new Full Auto Tilt Control mode is specifically tuned for 40 Hz. You can switch back to Stock 5 Hz anytime in System → Diagnostics & Services.";
    }
  }
  // Header badge & footer buttons
  const allDone = !needPw && calDone;
  $("welcbadge").className = "dlpill " + (allDone ? "on" : "lo");
  $("welcbadge").textContent = allDone ? "Setup complete" : "First-time setup";
  $("welcskip").hidden = allDone;
  $("welcdone").hidden = !allDone;
}

function welcomeOpen() {
  const dlg = $("welcomedlg");
  if (!dlg) return;
  $("welcpwerr").textContent = "";
  welcomeRender();
  if (!dlg.open) dlg.showModal();
  if (AUTH.setup && $("welcpw1")) $("welcpw1").focus();
}

function welcomeMaybeOpen() {
  if (welcomeShown) return;
  const dlg = $("welcomedlg");
  if (!dlg || dlg.open || $("dlg").open || $("wwwupddlg").open) return;
  const busy = (L && L.job && L.job.active) || (status && curStatus() !== 0);
  if (busy || !AUTH.checked) return;
  const needPw = !!AUTH.setup;
  if (needPw) {
    welcomeShown = true;
    welcomeOpen();
    return;
  }
  const calReady = !!(L && L.cal && L.cal.ready);
  if (!calReady) return;
  welcomeShown = true;
  if (!L.cal.done && !L.cal.skip && lsGet("sgweb.calskip") !== "1") {
    welcomeOpen();
  }
}

function calAutoCheck() {
  if (!L || !L.cal || !L.cal.ready) return;
  if ($("welcomedlg") && $("welcomedlg").open) welcomeRender();
  if (C.autoChecked) return;
  const busy = (L.job && L.job.active) || (status && curStatus() !== 0);
  if (busy || !AUTH.checked) return;
  C.autoChecked = true;
  welcomeMaybeOpen();
}

async function welcomeSavePassword() {
  if (welcomePwBusy || !AUTH.setup) return;
  const errEl = $("welcpwerr"), btn = $("welcpwsave");
  const a = $("welcpw1").value, b = $("welcpw2").value;
  if (a.length < 4 || a.length > 64) { errEl.textContent = "Choose a password with 4 to 64 characters"; $("welcpw1").focus(); return; }
  if (a !== b) { errEl.textContent = "Passwords do not match"; $("welcpw2").focus(); return; }
  errEl.textContent = "";
  const stay = $("welcstay").checked;
  welcomePwBusy = true; btn.disabled = true; btn.textContent = "Saving…";
  try {
    const r = await fetch(HELPER + "/api/setup_password", {method: "POST", headers: {"Content-Type": "text/plain"}, body: a});
    let j = {}; try { j = await r.json(); } catch (e) {}
    if (!r.ok) { errEl.textContent = j.error || r.statusText; return; }
    $("welcpw1").value = ""; $("welcpw2").value = "";
    tokPut(j.token, stay); AUTH.setup = false; AUTH.in = true; AUTH.ttl = j.ttl; AUTH.left = j.ttl; authUi();
    welcomePwJustSet = true;
    toast("Printer password set — logged in");
    welcomeRender();
  } catch (e) {
    errEl.textContent = "Controls not reachable (port 8080)";
  } finally {
    welcomePwBusy = false; btn.disabled = false; btn.textContent = "Save Password & Log in";
  }
}

$("welcpwsave").addEventListener("click", welcomeSavePassword);
["welcpw1", "welcpw2"].forEach(id => $(id).addEventListener("keydown", e => {
  if (e.key === "Enter") { e.preventDefault(); welcomeSavePassword(); }
}));
$("welccal").addEventListener("click", () => {
  if (AUTH.setup) { $("welcpw1").focus(); return; }
  if ($("welcomedlg").open) $("welcomedlg").close();
  C.firstRun = true;
  calOpen();
});
$("welcskip").addEventListener("click", async () => {
  if ($("welcomedlg").open) $("welcomedlg").close();
  if (!L || !L.cal || !L.cal.done) await calSkip();
});
$("welcdone").addEventListener("click", () => {
  if ($("welcomedlg").open) $("welcomedlg").close();
});
$("welcomedlg").addEventListener("click", e => {
  if (e.target === $("welcomedlg")) $("welcomedlg").close();
});
$("welcomedlg").addEventListener("close", () => {
  if (typeof GMODE !== "undefined" && GMODE.supported && GMODE.auto_notice && !GMODE.pending && GMODE.file_mode === "40hz" && typeof gaugeNoticeAck === "function") {
    gaugeNoticeAck();
  }
});
if ($("welcreopen")) $("welcreopen").addEventListener("click", () => { welcomeShown = true; welcomeOpen(); });

function calReset() {
  C.screen = "intro"; C.step = 0; C.noplate = null; C.plate = null; C.pts = [{}, {}, {}]; C.cap = null; C.result = null; C.savedMsg = "";
  $("calres").innerHTML = ""; $("progtxt").textContent = ""; $("bar").style.width = "0"; calRender();
}

async function calOpen(fromSub) {
  if (!fromSub) {
    if (typeof tabSet === "function") tabSet("calibration");
    if (typeof calSubSet === "function") calSubSet("sensor");
  }
  C.open = true; calReset();
  $("calopen").setAttribute("aria-expanded", "true");
  calBtnSync();
  C.autoWas = !L || !!L.auto.on;
  C.autoPaused = false;
  if (C.autoWas && AUTH.in) {
    C.autoPaused = true;
    cmd("auto 0").catch(e => toast("Could not pause auto-tare: " + e.message, true));   // no auto-tare while weights are on
  }
  try {                                            // date of the last calibration (sgwebd's log)
    const t = await (await fetch(SGLOG + "calibration.log", {cache: "no-store"})).text();
    const m = t.trim().split("\n").pop().match(/^(\S+ \S+) k=/);
    C.last = m ? m[1] : ""; calRender();
  } catch (e) {}
}
function calClose() {
  if (!C.open) return;
  C.open = false; C.firstRun = false; C.cap = null;
  $("calopen").setAttribute("aria-expanded", "false");
  calBtnSync();
  if (C.autoPaused) {
    C.autoPaused = false;
    cmd("auto 1").catch(e => toast("Could not restart auto-tare: " + e.message, true));
  }
}
$("calopen").addEventListener("click", () => calOpen());
$("calskip").addEventListener("click", calSkip);
$("calstart").addEventListener("click", () => {
  if (!calWeightState().ok) return;
  C.screen = "step";
  C.savedMsg = "";
  if (C.step >= STEPS.length) C.step = 0;
  $("progtxt").textContent = ""; $("bar").style.width = "0";
  calRender();
});
$("calwedit").addEventListener("click", () => {
  if (C.cap) return;
  C.screen = "intro"; C.savedMsg = ""; calRender();
});
$("calgo").addEventListener("click", calCapture);
$("calback").addEventListener("click", () => {
  if (C.cap) return;
  C.savedMsg = "";
  if (C.result) { C.result = null; $("calres").innerHTML = ""; C.screen = "step"; C.step = STEPS.length - 1; }
  else if (C.step === 0) { C.screen = "intro"; }
  else { C.step = Math.max(0, C.step - 1); }
  $("progtxt").textContent = ""; $("bar").style.width = "0"; calRender();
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

