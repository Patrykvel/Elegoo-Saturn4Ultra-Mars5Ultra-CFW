// ---------- printer API: SDCP V3 over the app's websocket ----------
const SD = {ws: null, mb: "", pending: new Map(), t: 0};

function sdcpSend(cmd, data = {}, id = hex32()) {
  SD.ws.send(JSON.stringify({Id: "", Data: {Cmd: cmd, Data: data, RequestID: id, MainboardID: SD.mb,
    TimeStamp: Math.floor(Date.now() / 1000), From: 0}, Topic: "sdcp/request/" + SD.mb}));
  return id;
}

// a command and the printer's answer (its Data, Ack 0 = OK)
function sdcp(cmd, data) {
  return new Promise((res, rej) => {
    if (!SD.ws || SD.ws.readyState !== 1) return rej(new Error("printer API not connected"));
    const id = sdcpSend(cmd, data);
    const t = setTimeout(() => { SD.pending.delete(id); rej(new Error("no answer from the printer")); }, 10000);
    SD.pending.set(id, {res: d => { clearTimeout(t); res(d); }, rej: e => { clearTimeout(t); rej(e); }});
  });
}

async function sdcpAck(cmd, data) {
  const ack = (await sdcp(cmd, data)).Ack || 0;
  if (ack) throw new Error(`the printer refused (code ${ack})`);
}

function sdcpConnect() {
  const ws = new WebSocket(`ws://${location.host}/websocket`);
  SD.ws = ws;
  ws.onopen = () => { ST.sdcp = {ok: false, err: "waiting for status"}; sdcpSend(1); sdcpSend(0); };
  ws.onmessage = e => {
    let m; try { m = JSON.parse(e.data); } catch (err) { return; }
    if (m.MainboardID) SD.mb = m.MainboardID;          // the printer answers any id with its own
    const d = m.Data;
    if (d && d.RequestID && SD.pending.has(d.RequestID)) {
      SD.pending.get(d.RequestID).res(d.Data || {}); SD.pending.delete(d.RequestID);
    }
    if (m.Status) {
      SD.jobStart = L && L.job && L.job.active ? L.job.start : null;
      status = m.Status; SD.t = Date.now(); ST.sdcp = {ok: true};
      render(); calRender(); renderPrintCtl(); alertsStatus();
    } else if (m.Attributes) attrs = m.Attributes;
  };
  ws.onclose = () => {
    if (SD.ws !== ws) return;
    SD.ws = null; ST.sdcp = {ok: false, err: "connection lost, retrying"};
    for (const p of SD.pending.values()) p.rej(new Error("printer API connection lost"));
    SD.pending.clear(); render();
    setTimeout(sdcpConnect, 3000);
  };
}
setInterval(() => {
  if (SD.ws && SD.ws.readyState === 1) sdcpSend(0);
  if (ST.sdcp.ok && Date.now() - SD.t > 10000) { ST.sdcp = {ok: false, err: "no status for 10 s"}; render(); }
}, 2000);

// ---------- live force: /tmp/sgweb/live.json (libsgtap, 4 Hz / 250 ms) ----------
const PCODE = ["", "lift", "drop", "settle", "wait", "exposure", "rest", "calibrate", "probe", "level", "start"];
let liveSame = 0;                                  // polls without a new live.json
let layerTrend = new Map(), layerTrendCsv = null, ltSaved = 0;  // per-layer summary for Per Layer chart: layer -> {layer, peak, min, cm2, wait}
function layerTrendSave(force) {
  const n = Date.now();
  if (!force && n - ltSaved < 5000) return;
  ltSaved = n;
  try {
    const arr = Array.from(layerTrend.values()).slice(-400);
    sessionStorage.setItem("sgLayerTrendV2", JSON.stringify({csv: layerTrendCsv, d: arr}));
  } catch (e) {}
}
window.addEventListener("pagehide", () => layerTrendSave(true));
try {
  const lt = JSON.parse(sessionStorage.getItem("sgLayerTrendV2") || "null");
  if (lt && Array.isArray(lt.d)) {
    layerTrendCsv = lt.csv || null;
    for (const o of lt.d) if (o && typeof o.layer === "number") layerTrend.set(o.layer, o);
  }
} catch (e) {}

let liveTimer = 0, liveAc = null, liveStartMs = 0, liveInFlight = false;
async function pollLive() {
  if (liveInFlight) return;
  liveInFlight = true;
  if (liveTimer) { clearTimeout(liveTimer); liveTimer = 0; }
  liveStartMs = Date.now();
  const ac = typeof AbortController !== "undefined" ? new AbortController() : null;
  liveAc = ac;
  const abortTid = ac ? setTimeout(() => ac.abort(), 3500) : 0;
  try {
    const r = await fetch(LIVE + "?" + Date.now(), ac ? {cache: "no-store", signal: ac.signal} : {cache: "no-store"});
    if (!r.ok) throw new Error(r.status === 404 ? "no live feed (logger not running?)" : "HTTP " + r.status);
    const j = await r.json();
    if (typeof j.now === "number") {
      clockOff = j.now - Date.now() / 1000; tickClock();
      const tzMin = -new Date().getTimezoneOffset();
      if (j.now < 1577836800 || (tzMin !== 0 && Math.abs(j.now - Date.now() / 1000) < 120)) clockFromBrowser();
    }
    liveSame = L && j.now === L.now ? liveSame + 1 : 0;
    if (j.seq < lastSeq || (L && L.boot && j.boot && j.boot !== L.boot)) { readings = []; temps = []; lastSeq = 0; }   // the app restarted or printer rebooted
    // If the printer's wall clock stepped backward (e.g. router/NTP sync overriding browser fallback clock), reset history so the chart never stalls
    if (readings.length && typeof j.now === "number" && j.now < readings[readings.length - 1][1] - 5) {
      readings = []; temps = [];
    }
    const jb = j.job;
    if (jb && jb.active && jb.csv && jb.csv !== layerTrendCsv) {
      layerTrend = new Map();
      layerTrendCsv = jb.csv;
    }
    const refRaw = j.ref ? j.ref.raw : null, kVal = j.k || 100;
    let trendDirty = false;
    for (const x of j.r) if (x[0] > lastSeq) {
      lastSeq = x[0];
      // Guard against corrupt/underflowed timestamps (e.g. uint64_t race in older libsgtap.so)
      if (typeof x[1] !== "number" || !isFinite(x[1]) || Math.abs(j.now - x[1]) > 60) continue;
      const ts = x[1];
      const ph = x.length >= 4 ? (PCODE[x[3]] || "") : (jb.active ? jb.phase : "");
      const ly = x.length >= 5 ? (x[4] >= 0 ? x[4] : "") : (jb.active && jb.layer >= 0 ? jb.layer : "");
      readings.push([x[0], ts, x[2], ph, ly, jb.active ? jb.csv : null]);
      if (jb.active && ly !== "" && refRaw != null) {
        const g = (x[2] - refRaw) / kVal;
        let e = layerTrend.get(+ly);
        if (!e) { e = {layer: +ly, peak: g, min: g, peel: null, cm2: null, wait: null}; layerTrend.set(+ly, e); }
        if (g > e.peak) e.peak = g;
        if (g < e.min) e.min = g;
        trendDirty = true;
      }
    }
    // Enrich per-layer trend with live cross-section area (sglayer.c), Dynamic Wait history, and Dynamic Lift peaks
    if (jb && jb.active && jb.layer >= 0 && j.limg && j.limg.seq > 0 && j.limg.cm2 > 0) {
      let e = layerTrend.get(jb.layer);
      if (!e) { e = {layer: jb.layer, peak: 0, min: 0, cm2: j.limg.cm2, wait: null}; layerTrend.set(jb.layer, e); }
      else e.cm2 = j.limg.cm2;
      trendDirty = true;
    }
    if (j.dl && Array.isArray(j.dl.h)) {
      for (const h of j.dl.h) {
        // dl.h is 1-based. Keep the same 0-based key as readings, job and wait.last.
        if (!h || !Number.isInteger(h[0]) || h[0] < 1) continue;
        const layer = h[0] - 1;
        if (jb && jb.active && layer > jb.layer) continue;
        let e = layerTrend.get(layer);
        if (!e) { e = {layer, peak: 0, min: -h[1], peel: h[1], cm2: null, wait: null}; layerTrend.set(layer, e); trendDirty = true; }
        else if (e.peel == null || h[1] > e.peel) { e.peel = h[1]; trendDirty = true; }
      }
    }
    if (j.wait && Array.isArray(j.wait.last)) {
      for (const w of j.wait.last) {
        if (!w || w[0] < 0) continue;
        let e = layerTrend.get(w[0]);
        if (!e) { e = {layer: w[0], peak: 0, min: 0, cm2: null, wait: w[1]}; layerTrend.set(w[0], e); trendDirty = true; }
        else if (e.wait !== w[1]) { e.wait = w[1]; trendDirty = true; }
      }
    }
    if (trendDirty) layerTrendSave();
    if (readings.length && readings[0][1] < readings[readings.length - 1][1] - 900)
      readings = readings.filter(x => x[1] >= readings[readings.length - 1][1] - 900);
    fxClass(j.flex);
    const firstL = !L;
    L = j;
    if (firstL && typeof tabAutoOpen === "function") tabAutoOpen(curTab);
    fcSave(false);
    if (j.heat && j.heat.t != null && (!temps.length || temps[temps.length - 1][0] !== j.now)) {
      temps.push([j.now, j.heat.t]);
      if (temps[0][0] < j.now - 900) temps = temps.filter(p => p[0] >= j.now - 900);
    }
    ST.sensor = liveSame >= 40 ? {ok: false, err: "the logger stopped updating"} :
      !j.have ? {ok: false, err: "no readings from the gauge board yet"} : {ok: true};
  } catch (e) {
    ST.sensor = {ok: false, err: e && e.name === "AbortError" ? "live feed timed out, retrying" : (e && e.message) || "fetch error"};
  } finally {
    if (abortTid) clearTimeout(abortTid);
    if (liveAc === ac) liveAc = null;
    liveInFlight = false;
    if (liveSame === 0 || !ST.sensor.ok) {
      try { render(); calAutoCheck(); calTick(); calRender(); } catch (e) { console.error("live render:", e); }
      try { if (typeof telOnLiveTick === "function") telOnLiveTick(); } catch (e) { console.error("tel tick:", e); }
    }
    if (!liveTimer) liveTimer = setTimeout(pollLive, Math.max(25, 125 - (Date.now() - liveStartMs)));
  }
}
// Wake stalled keep-alive fetches immediately when Chrome brings a backgrounded/throttled tab back to foreground
document.addEventListener("visibilitychange", () => {
  if (document.visibilityState !== "visible") return;
  if (liveInFlight && liveAc && Date.now() - liveStartMs > 1500) {
    try { liveAc.abort(); } catch (e) {}
  } else if (!liveInFlight) {
    if (liveTimer) { clearTimeout(liveTimer); liveTimer = 0; }
    pollLive();
  }
});

// ---------- controls: sgwebd.tcl on port 8080 ----------
// Login: POST /api/login gives a random token; every write sends it as X-SG-Token, a missing or
// expired one = 401 and the login dialog opens (the action is not repeated by itself). Reads stay open.
const AUTH = {tok: "", in: false, setup: false, checked: false, left: 0, ttl: 1800};
const tokGet = () => { try { return sessionStorage.getItem("sgtok") || localStorage.getItem("sgtok") || ""; } catch (e) { return ""; } };
const tokPut = (t, stay) => {                              // stay = keep it after closing the browser (localStorage), else this tab only
  try { sessionStorage.removeItem("sgtok"); localStorage.removeItem("sgtok"); if (t) (stay ? localStorage : sessionStorage).setItem("sgtok", t); } catch (e) {}
  AUTH.tok = t;
};
AUTH.tok = tokGet(); AUTH.in = !!AUTH.tok; AUTH.left = AUTH.ttl;   // until the first session check
const NOAUTH = ["/api/clock", "/api/login", "/api/setup_password", "/api/logout", "/api/calskip"];
async function helper(path, body) {
  if (!AUTH.tok && !NOAUTH.includes(path)) { loginAsk(); throw new Error("log in first"); }
  let r;
  try {
    r = await fetch(HELPER + path, {method: "POST", headers: AUTH.tok ? {"Content-Type": "text/plain", "X-SG-Token": AUTH.tok} : {"Content-Type": "text/plain"}, body});
  } catch (e) { throw new Error("controls not reachable (port 8080)"); }
  let j = {}; try { j = await r.json(); } catch (e) {}
  if (r.status === 401) { tokPut(""); AUTH.in = false; AUTH.left = 0; authUi(); loginAsk(); throw new Error("log in first"); }
  if (!r.ok) throw new Error(j.error || r.statusText);
  if (AUTH.in && !NOAUTH.includes(path)) { AUTH.left = AUTH.ttl; authUi(); }
  return j;
}
async function helperGet(path, opts = {}) {
  if (!AUTH.tok && !await loginAsk()) throw new Error("log in first");
  const headers = Object.assign({}, opts.headers || {}, AUTH.tok ? {"X-SG-Token": AUTH.tok} : {});
  let r;
  try {
    r = await fetch(HELPER + path, Object.assign({cache: "no-store"}, opts, {headers}));
  } catch (e) { throw new Error("controls not reachable (port 8080)"); }
  if (r.status === 401) { tokPut(""); AUTH.in = false; AUTH.left = 0; authUi(); loginAsk(); throw new Error("log in first"); }
  if (AUTH.in) { AUTH.left = AUTH.ttl; authUi(); }
  return r;
}

// wait until libsgtap has run the command (its result shows up in live.json)
function waitCmd(id) {
  return new Promise((res, rej) => {
    const t0 = Date.now(), tick = () => {
      if (L && L.cmd && L.cmd.id === id) return /^error/.test(L.cmd.res) ? rej(new Error(L.cmd.res.replace(/^error: /, ""))) : res();
      if (Date.now() - t0 > 6000) return rej(new Error("the logger did not take the command"));
      setTimeout(tick, 250);
    };
    tick();
  });
}
const cmd = async line => waitCmd((await helper("/api/cmd", line)).id);

let WWW_VER = null;
setTimeout(() => {
  try {
    const raw = sessionStorage.getItem("sgWwwUpdated");
    if (!raw) return;
    sessionStorage.removeItem("sgWwwUpdated");
    let info = null;
    if (raw.charAt(0) === "{") { try { info = JSON.parse(raw); } catch (e) {} }
    let rb = null;
    try { rb = JSON.parse(localStorage.getItem("sgCfwReboot") || "null"); } catch (e) {}
    const needReboot = !!(info && info.reboot) || !!(rb && rb.build);
    const build = (info && info.build) || (rb && rb.build) || "";
    const applied = info && info.applied ? info.applied : 0;
    const t = $("wwwupdtitle"), b = $("wwwupdbody"), dlg = $("wwwupddlg");
    if (t && b) {
      b.textContent = "";
      if (needReboot) {
        t.textContent = "Update Complete — Restart Printer";
        const p1 = document.createElement("p"), b1 = document.createElement("b");
        b1.textContent = "The OrbitOS update completed successfully" +
          (build ? ` (${build}${applied ? `, ${applied} files` : ""})` : "") + ".";
        p1.appendChild(b1);
        const p2 = document.createElement("p");
        p2.innerHTML = "Restart the printer now using the <b>physical power switch</b> (OFF, wait 5 s, then ON) so the new firmware takes effect.";
        b.append(p1, p2);
        if (info && info.gaugeAuto40) {
          const p3 = document.createElement("p");
          p3.innerHTML = "<b>Force sensor 40 Hz unlocked:</b> OrbitOS also staged 40 Hz mode automatically (replacing stock 5 Hz) so it activates on this power cycle. You can always switch back to Stock 5 Hz in <b>System → Diagnostics &amp; Services</b>.";
          b.append(p3);
        }
      } else {
        t.textContent = "Update Complete";
        const p1 = document.createElement("p");
        p1.textContent = "The dashboard has been updated and automatically reloaded to the latest version.";
        b.appendChild(p1);
      }
    }
    if (dlg && !dlg.open) dlg.showModal();
  } catch (e) {}
}, 0);
async function pingHelper() {
  try {
    const r = await fetchT(HELPER + "/api/ping", {cache: "no-store"}, 5000);
    ST.helper = r.ok ? {ok: true} : {ok: false, err: "HTTP " + r.status};
    if (r.ok) {
      const d = await r.json().catch(() => null);
      const rb = d && "reboot" in d ? String(d.reboot || "") : null;
      if (rb !== null && typeof cfwSyncReboot === "function") cfwSyncReboot(rb);
      const v = d && d.www ? String(d.www) : "";
      if (v) {
        let prev = "";
        try { prev = sessionStorage.getItem("sgWwwReload") || ""; } catch (e) {}
        const urlV = new URLSearchParams(location.search).get("v") || "";
        const staleUrl = WWW_VER === null && urlV && urlV !== v;
        if (((WWW_VER !== null && v !== WWW_VER) || staleUrl) && prev !== v) {
          try {
            sessionStorage.setItem("sgWwwReload", v);
            sessionStorage.setItem("sgWwwUpdated", JSON.stringify({
              build: rb || "",
              applied: 0,
              reboot: !!rb
            }));
          } catch (e) {}
          const u = new URL(location.href);
          u.searchParams.set("v", v);
          location.replace(u.toString());
          return;
        }
        WWW_VER = v;
      }
    }
  } catch (e) { ST.helper = {ok: false, err: "not reachable"}; }
  authPoll();
}
setInterval(pingHelper, 10000);

// ---------- login: header button, session state, dialog ----------
const ICON_LOCK = '<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><rect x="5" y="11" width="14" height="9" rx="2"/><path d="M8 11V8a4 4 0 0 1 8 0v3"/></svg>';
const ICON_OPEN = '<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><rect x="5" y="11" width="14" height="9" rx="2"/><path d="M8 11V8a4 4 0 0 1 7.5-2"/></svg>';
function authUi() {
  const b = $("loginbtn"), t = AUTH.in ? "Login options" : (AUTH.setup ? "Set initial printer password" : "Log in");
  b.className = "loginbtn" + (AUTH.in ? " in" : ""); b.dataset.tipT = t; b.dataset.tipD = ""; b.setAttribute("aria-label", t);
  b.innerHTML = (AUTH.in ? ICON_OPEN : ICON_LOCK) + `<span>${AUTH.in ? "Logged in" : (AUTH.setup ? "Set password" : "Log in")}</span>`;
  $("vonly").hidden = AUTH.in;
  document.body.classList.toggle("out", !AUTH.in);
  $("loginfo").textContent = AUTH.in ? "Logged in" : (AUTH.setup ? "Initial password setup required" : "Logged out (view only)");
  if (!AUTH.in && $("accdlg").open) $("accdlg").close();         // the session ended while the dialog was open
}
async function authPoll() {
  try {
    const r = await fetchT(HELPER + "/api/session", {cache: "no-store", headers: AUTH.tok ? {"X-SG-Token": AUTH.tok} : {}}, 5000);
    const j = await r.json();
    AUTH.ttl = j.ttl;
    AUTH.setup = !!j.setup;
    AUTH.checked = true;
    if (j.in) { AUTH.in = true; AUTH.left = j.left; } else { if (AUTH.tok) tokPut(""); AUTH.in = false; AUTH.left = 0; }
    authUi();
    if (typeof welcomeMaybeOpen === "function") welcomeMaybeOpen();
    if (typeof welcomeRender === "function") welcomeRender();
  } catch (e) {}
}
// Every control that writes to the printer (through sgwebd): greyed while logged out, a click opens the login dialog instead.
// Draft edits (dial steps, number boxes) and the controls that only open a card stay usable. Not covered: the app's own
// print control, file delete and upload (SDCP on :3030).
const WRITE_SEL = ["#auto", "label:has(#auto)", "#htemp", "#hpre", "#hhp", "#dwdb", "label:has(#dwdb)", "#dwapply", "#dwmaxw", "#tnapply", "#uapply", "#setsave", "#setrestore", "#cfgrestore", "#setdef", "#vatgo", "#vatstop",
  "#dlapply", "#dlreset", "#dlas", "label:has(#dlas)", "#dlsuc", "label:has(#dlsuc)", "#spon", "label:has(#spon)", "#spvis", "label:has(#spvis)", "#spsnap", "label:has(#spsnap)", "#spsave", "#spstate", "#zlon", "label:has(#zlon)", "#zlapply", "#xmminus", "#xmplus", "#xmgo", '[data-xm]:not([data-xm="c"])', "#exapply", "#exrevert", "#rpsw", "label:has(#rpsw)", "#rpsave", "#rpnew", "#rpdel", "#rpadd", "#rpcancel", "#jlsw", "label:has(#jlsw)", "#dwstate", "#hstate", "#dlstate", "#exstate", "#fxstate", "#tcstate",
  "#fxsw", "#fxoff", "#fxon", "#tapply", "#tcon", "label:has(#tcon)",
  "#slsave", "#sldel", "#hdel", "#htldel", "#mapply", "#msqsave", "#mszsave", "#mszlmode button", "#calgo", "#calapply", "#logall", "#pwchange", "#cfwup", "#stockrestore", "#telsw", "label:has(#telsw)", "#gmodesw", "label:has(#gmodesw)",
  "#awsw", "label:has(#awsw)", "#awmode button", "#awapply", "#awreset", "#awgencal", "#awcard .sg-step-btn", "#awcard input", "label:has(#awphase)", "label:has(#awprev)",
  "#efcsw", "label:has(#efcsw)", "#efcmode button", "#efctaper button", "#efclaymode button", "#efcapply", "#efcsaverp", "#efcgencal", "#efccard .sg-step-btn", "#efccard input", "#rpefcsw", "label:has(#rpefcsw)", "#rpheatsw", "label:has(#rpheatsw)", "#rpheaton button", "#popdismiss", "#alertdismiss", "#zchkfix",
  "#plist button[data-pa]", "#mbaks button[data-restore]", "#mbaks button[data-delbak]", "#tlsw", "#featlist [data-sw]", "#featlist [data-note]", "#featlist label.fnote", "#featlist .fslider", "#featlist [data-detm]", "#featlist [data-tamode]", "#featlist [data-tapre]", "#featlist [data-mixd]", "#mixmin", "#mixinlinego", "#tautomode button", "#tautopre button", "#detbeep", "#detbeeptest",
  "#dwrate button", "#dwwauto", "label:has(#dwwauto)", "#dwarea", "label:has(#dwarea)", "#traftmode button", "#tmanload button", "#tramp", "#trm", "#trp", "#tret-sq", "#tretsqm", "#tretsqp",
  "#dlsmode button", "#dl-stress", "#dlstm", "#dlstp", "#dlneck", "label:has(#dlneck)", "#dlaw", "label:has(#dlaw)", "#dlmin", "#dlminm", "#dlminp", "#dlramp", "#dlrmpm", "#dlrmpp",
  "#rptiltsw", "label:has(#rptiltsw)", "#rptiltmode button", "#rptiltpre button", "#rpmancap"].join(",");
// The cards made for writing are greyed as a whole while logged out, except their graphs (canvas / svg role="img"): a block of the card
// that holds no graph is greyed, the graph and the path to it stay. The other controls (Force card, Features list) are greyed one by one.
const WRITE_CARDS = "#platecard, #xmcard, #wtcard, #excard, #rpcard, #efccard, #awcard, #heatcard, #dwcard, #dlcard, #spcard, #tiltcard, #setcard, #machcard, #lvlcard";
const GFX = 'canvas, svg[role="img"]', GREY = "opacity: .45; filter: grayscale(.8);";
document.head.insertAdjacentHTML("beforeend", `<style>
  body.out :is(${WRITE_SEL}):not(:is(${WRITE_CARDS}) *) { opacity: .45; cursor: default; }
  body.out :is(${WRITE_CARDS}):not(:has(${GFX})) { ${GREY} }
  body.out :is(${WRITE_CARDS}):has(${GFX}) > :not(:has(${GFX})):not(${GFX}),
  body.out :is(${WRITE_CARDS}):has(${GFX}) :has(${GFX}) > :not(:has(${GFX})):not(${GFX}) { ${GREY} }
  body.out :is(${WRITE_SEL}) { cursor: default; }
</style>`);
document.addEventListener("click", e => {
  if (AUTH.in || !e.target.closest(WRITE_SEL)) return;
  e.preventDefault(); e.stopImmediatePropagation(); loginAsk();
}, true);
const authOut = () => { tokPut(""); AUTH.in = false; AUTH.left = 0; authUi(); };
let loginBusy = false;
async function loginAsk() {                                // true = logged in
  if (loginBusy || $("dlg").open) return false;
  loginBusy = true;
  try {
    let msg = "";
    if (AUTH.setup) {
      for (;;) {
        if (!await ask({title: "Set Printer Password", ok: "Save & Log in",
            body: `<div id="lgq"><p class="sub" style="margin-top:0">This firmware ships with no default password — controls, OTA updates, and telnet stay locked until you choose your own password (at least 4 characters).</p>` +
              pwBox("spw1", "New printer password", "new-password") +
              pwBox("spw2", "Confirm password", "new-password") + `<div class="derr" data-err></div>` +
              `<label style="display: flex; gap: 8px; align-items: center; margin-top: 8px; font-size: 14px"><input type="checkbox" id="lstay"> Stay logged in on this computer</label></div>`,
            init: () => { $("spw1").focus(); pwEnter(["spw1", "spw2"]); if (msg) $("dbody").querySelector("[data-err]").textContent = msg; },
            check: () => {
              const a = $("spw1").value, b = $("spw2").value;
              if (a.length < 4 || a.length > 64) return "Choose a password with 4 to 64 characters";
              if (a !== b) return "Passwords do not match";
              return "";
            }})) { pwTake("spw1"); pwTake("spw2"); return false; }
        const pw = pwTake("spw1"); pwTake("spw2");
        const stay = $("lstay").checked;
        try {
          const r = await fetch(HELPER + "/api/setup_password", {method: "POST", headers: {"Content-Type": "text/plain"}, body: pw});
          let j = {}; try { j = await r.json(); } catch (e) {}
          if (!r.ok) { msg = j.error || r.statusText; continue; }
          tokPut(j.token, stay); AUTH.setup = false; AUTH.in = true; AUTH.ttl = j.ttl; AUTH.left = j.ttl; authUi();
          if (typeof welcomeRender === "function") welcomeRender();
          toast("Printer password set — logged in");
          return true;
        } catch (e) { msg = "controls not reachable (port 8080)"; }
      }
    }
    for (;;) {
      if (!await ask({title: "Log in", ok: "Log in",
          body: `<div id="lgq"><div style="display: flex; justify-content: flex-end">${manualBtnHtml("login", "Login &amp; Password")}</div>` +
            pwBox("lpw", "Printer password", "current-password") + `<div class="derr" data-err></div>` +
            `<label style="display: flex; gap: 8px; align-items: center; margin-top: 8px; font-size: 14px"><input type="checkbox" id="lstay"> Stay logged in on this computer</label></div>`,
          init: () => { $("lpw").focus(); pwEnter(["lpw"]); if (msg) $("dbody").querySelector("[data-err]").textContent = msg; },
          check: () => $("lpw").value ? "" : "Enter the printer password"})) { pwTake("lpw"); return false; }
      const pw = pwTake("lpw"), stay = $("lstay").checked;
      try {
        const r = await fetch(HELPER + "/api/login", {method: "POST", headers: {"Content-Type": "text/plain"}, body: pw});
        let j = {}; try { j = await r.json(); } catch (e) {}
        if (!r.ok) { msg = j.error || r.statusText; continue; }
        tokPut(j.token, stay); AUTH.in = true; AUTH.ttl = j.ttl; AUTH.left = j.ttl; authUi();
        if (C.open && C.autoWas && !C.autoPaused) { C.autoPaused = true; cmd("auto 0").catch(() => {}); }
        toast("Logged in");
        return true;
      } catch (e) { msg = "controls not reachable (port 8080)"; }
    }
  } finally { loginBusy = false; }
}
// the header button: logged out = the login form, logged in = the Login dialog (session length, log out, log out all browsers, change password)
$("loginbtn").addEventListener("click", () => {
  if (!AUTH.in) return void loginAsk();
  $("accdlg").showModal();
});
$("accdlg").addEventListener("click", e => { if (e.target === $("accdlg")) $("accdlg").close(); });   // a click on the backdrop closes it
$("logbtn").addEventListener("click", async () => {
  try { await fetch(HELPER + "/api/logout", {method: "POST", headers: {"Content-Type": "text/plain", "X-SG-Token": AUTH.tok}, body: ""}); } catch (e) {}
  authOut(); $("accdlg").close(); toast("Logged out");
});
$("logall").addEventListener("click", async () => {
  try { await helper("/api/logout_all", ""); authOut(); $("accdlg").close(); toast("All logins ended"); } catch (e) { toast("Log out all: " + e.message, true); }
});
authUi();

// ---------- auto-tare ----------
$("auto").addEventListener("change", async e => {
  try { await cmd("auto " + (e.target.checked ? 1 : 0)); }
  catch (err) { toast("Auto-tare: " + err.message, true); e.target.checked = !e.target.checked; }
});

