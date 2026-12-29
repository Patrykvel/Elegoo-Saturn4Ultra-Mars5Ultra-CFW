// ---------- resin heating (sgheat.c + sgheat_ctl.h, single target 20-45 C, instant switches) ----------
// One unified target temperature controls both Pre-heat now and Auto-heat for prints (writes tpre = tprint).
// Turning Pre-heat now ON also enables Auto-heat for prints so starting a print always waits for target.
const HT = {open: false, busy: false, timer: 0, last: null, bumpT: 0};
const HMIN = 20, HMAX = 45, PRE_WARN = 30;
const VISC_NAMES = ["Learning", "Thin", "Normal", "Viscous", "Heavy"];
window.sgViscLabel = cls => VISC_NAMES[cls] || "Learning";
window.sgViscInfo = function (TA) {
  if (!TA) return null;
  const cls = Number.isFinite(TA.visc_cls) ? TA.visc_cls : 0;
  const n = Number.isFinite(TA.visc_n) ? TA.visc_n : 0;
  const idx = Number.isFinite(TA.visc) ? TA.visc : 1.0;
  const tail = Number.isFinite(TA.visc_tail) ? TA.visc_tail : 0;
  const tr = Number.isFinite(TA.visc_tr) ? TA.visc_tr : 0;
  const run = Number.isFinite(TA.visc_run) ? TA.visc_run : 0;
  const arrow = Math.abs(tr) >= 0.10 ? (tr > 0 ? " ↑" : " ↓") : "";
  return {cls, label: VISC_NAMES[cls] || "Learning", n, idx, tail, tr, arrow, run};
};
const clampT = (id, v) => Math.min(+(($(id) && $(id).max) || HMAX), Math.max(HMIN, Math.round(v)));
const curHeatTemp = () => clampT("htemp", +$("htemp").value || 30);

function heatOpen(open) {
  const H = heat();
  if (open && !H) return toast("Heating / mixing control is not available (logger not running, or unknown app version)", true);
  if (open && !hasHeater(H)) {
    if (typeof MIXU === "object") { MIXU.open = true; if (typeof featRender === "function") featRender(true); }
    return;
  }
  HT.open = open;
  $("heatcard").hidden = !open;
  if (open) {
    if (hasHeater(H)) {
      $("hpre").checked = !!H.pre; $("hhp").checked = !!H.hp;
      if ($("hvboost")) $("hvboost").checked = !!H.vboost;
      $("htemp").value = clampT("htemp", H.tprint || H.tpre || 30);
    }
    HT.last = null;
    heatRender();
  }
}

async function heatSend(pre, hp, temp, msg) {
  const t = clampT("htemp", temp);
  const p = pre ? 1 : 0;
  const h = p ? 1 : (hp ? 1 : 0);
  clearTimeout(HT.timer);
  HT.timer = 0;
  HT.busy = true;
  heatRender();
  try {
    await cmd(`heat ${p} ${t} ${h} ${t}`);
    const W = wait();
    if (W && W.heat_ok && W.wh !== h)
      await cmd(waitLine(W.dw, h, W.grad, W.win, W.min, W.db, 0));
    if (msg) toast(msg);
  } catch (e) {
    toast("Heating: " + e.message, true);
    const H = heat();
    if (H && hasHeater(H)) {
      $("hpre").checked = !!H.pre;
      $("hhp").checked = !!H.hp;
      $("htemp").value = clampT("htemp", H.tprint || H.tpre || 30);
    }
  }
  HT.busy = false;
  HT.last = null;
  heatRender();
}

function heatRender() {
  const H = heat();
  if (!H) { if (HT.open) heatOpen(false); return; }
  if (!HT.open) return;
  const hasH = hasHeater(H);
  $("heatcard").classList.toggle("mixonly", !hasH);
  $("hlabel").textContent = hasH ? "Resin heating" : "Resin mixing";
  const mixing = !!H.mix;                                   // live.json heat.mix: 0 off, 1 going to Z low, 2 up, 3 down
  $("mixbox").hidden = H.mix === undefined;
  if ($("mixgrp")) $("mixgrp").hidden = H.mix === undefined;
  $("hmin").disabled = mixing;
  for (const b of document.querySelectorAll('#mixbox .sb')) b.disabled = mixing;
  $("mixgo").textContent = mixing ? "Stop mixing" : "Start mixing";
  $("mixgo").className = "btn" + (mixing ? " danger" : "");
  $("mixgo").disabled = HT.busy || (!mixing && (H.printing || !!H.zmove));
  $("mixz").textContent = H.mixlo !== undefined ? `Z low ${H.mixlo.toFixed(1)} mm · Z high ${H.mixhi.toFixed(1)} mm` : "";
  $("hzmsg").textContent = mixing ? (H.mix === 1 ? "going to Z low" : `${fmtT(Math.max(0, H.mixleft) * 1000)} left · stroke ${H.mixn + 1}`) : H.zmsg ? "Plate: " + H.zmsg : "";
  if (!hasH) {
    $("hstate").textContent = mixing ? "Mixing" : "Off";
    $("hstate").className = "status" + (mixing ? " printing" : "");
    $("hsub").textContent = mixing ? (H.mix === 1 ? "Moving to Z low" : `Stroke ${H.mixn + 1} · ${fmtT(Math.max(0, H.mixleft) * 1000)} left`) :
      H.printing ? "Paused · printing" : "Build plate stirring (no built-in vat heater)";
    return;
  }
  const curTemp = H.tprint || H.tpre || 30;
  const cur = {pre: !!H.pre, hp: !!H.hp, vb: !!H.vboost, temp: curTemp}, was = HT.last || cur;
  if (!HT.busy) {
    if (cur.pre !== was.pre) $("hpre").checked = cur.pre;
    if (cur.hp !== was.hp) $("hhp").checked = cur.hp;
    if ($("hvboost") && cur.vb !== was.vb) $("hvboost").checked = cur.vb;
    if (cur.temp !== was.temp && document.activeElement !== $("htemp") && !HT.timer) $("htemp").value = clampT("htemp", cur.temp);
  }
  HT.last = cur;
  const boostC = H.boost > 0 ? H.boost : 0;
  const tgt = heatTarget();
  const effTgt = boostC > 0 && H.eff_t > 0 ? H.eff_t : tgt;
  $("hstate").textContent = H.state === 3 ? "Pre-heating" : H.printing && H.hp ? (boostC > 0 ? `Heating (+${boostC} °C boost)` : "Heating during print") :
    H.state ? "Heating" : H.pre || H.hp ? "Armed" : "Off";
  $("hstate").className = "status" + (H.state || (H.printing && H.hp) ? " warm" : H.pre || H.hp ? " printing" : "");
  if ($("hpill")) {
    const isHeating = !!(H.on || H.state > 0);
    $("hpill").textContent = isHeating ? "HEATING" : (H.pre || H.hp) ? "ARMED" : "OFF";
    $("hpill").className = "dlpill honly" + (isHeating ? " red" : (H.pre || H.hp) ? " on" : "");
  }
  $("hsub").innerHTML = H.t == null ? "Vat temperature: no sensor reading" :
    `Vat ${H.t.toFixed(1)} °C` + (effTgt != null ? ` → <span class="warm">${effTgt} °C</span>` + (boostC > 0 ? ` (+${boostC} °C viscosity boost)` : "") : "");
  const f = H.t != null && effTgt != null ? (H.t - HMIN) / (effTgt - HMIN) : 0;
  $("hbar").style.width = Math.max(0, Math.min(1, f)) * 100 + "%";
  $("hscalet").textContent = effTgt != null ? `${effTgt} °C` : "no target";
  $("hpre").disabled = HT.busy || (H.printing && !H.pre);
  $("hhp").disabled = HT.busy;
  if ($("hvboost")) $("hvboost").disabled = HT.busy;
  if ($("hvboostsub")) {
    $("hvboostsub").textContent = boostC > 0
      ? `Active: boosted ${curTemp} °C → ${effTgt} °C (+${boostC} °C, resets when print ends)`
      : (H.vboost && !H.hp
        ? "Armed (enable Auto-heat for prints above to allow automatic +2 °C steps)"
        : "Automatically raises print target (+2 °C steps, max +6 °C / 40 °C) when resin measures Viscous or Heavy");
  }
  if (typeof window.sgSetTip === "function") window.sgSetTip("hpre", "Pre-heat Now", $("hpre").disabled ? (H.printing ? "Pre-heat is not possible while printing." : "Updating…") : "Starts warming the vat immediately while idle and enables Auto-heat so any print waits until target temperature is reached.");
  $("hwarn").hidden = !(+$("htemp").value > PRE_WARN && $("hpre").checked);
  const TA = L && L.tauto && L.tauto.ok ? L.tauto : null;
  const vi = window.sgViscInfo ? window.sgViscInfo(TA) : null;
  const maxSafe = Math.min(40, H.max > 1 ? H.max - 1 : 40);
  const bumpBase = H.hp ? (effTgt || curTemp) : Math.max(curTemp, H.t != null ? Math.round(H.t) : 25);
  const bumpT = Math.min(maxSafe, bumpBase + 3);
  const showSuggest = !!(H.printing && vi && vi.cls >= 3 && vi.run >= 5 && H.t != null && H.t < 35 && (!H.vboost || !H.hp) && bumpT > (H.hp ? (effTgt || curTemp) : Math.round(H.t)));
  if ($("hvwrap")) {
    $("hvwrap").hidden = !showSuggest;
    if (showSuggest) {
      HT.bumpT = bumpT;
      $("hvmsg").textContent = `${vi.label} (${vi.idx.toFixed(2)}×) at ${H.t.toFixed(1)} °C — warm vat to ${bumpT} °C?`;
      $("hvbump").textContent = `+3 °C → ${bumpT} °C`;
      $("hvbump").disabled = HT.busy;
    }
  }
  for (const p of document.querySelectorAll("#heatcard .presets")) {
    const v = +$(p.dataset.t).value;
    for (const b of p.children) b.classList.toggle("on", +b.textContent === v);
  }
  const W = wait();
  const showLive = !!(H.hp && H.printing && W);
  if ($("hwwrap")) $("hwwrap").hidden = !showLive;
  $("hwbox").hidden = !showLive;
  if (showLive) {
    const tot = W.ntot || W.n;
    $("hwnow").textContent = W.active ? `Layer ${sessionLayerNumber(W.layer)}: ${W.heating ? "heating" : "off (UV guard / at target)"} · ${W.el.toFixed(1)} s` :
      (W.heating ? "heating (between exposures)" : "off (UV / at target)");
    $("hwprev").textContent = W.prev >= 0 ? `last wait ${W.prev.toFixed(1)} s` : "";
    $("hwcount").textContent = tot ? `Heated ${W.nh} of ${tot} layers this job` : "No layers yet this job";
  }
}

$("heatclose").addEventListener("click", () => heatOpen(false));
for (const b of document.querySelectorAll("#heatcard .sb")) b.addEventListener("click", () => {
  const i = $(b.dataset.t);
  if (b.dataset.t === "hmin") {                             // mixing minutes (no max, no temperature clamp)
    i.value = Math.max(1, Math.floor(+i.value || 10) + +b.dataset.d);
    try { localStorage.sgmixmin = i.value; } catch (e) {}
    return;
  }
  const v = clampT(b.dataset.t, (+i.value || 30) + +b.dataset.d);
  i.value = v;
  heatRender();
  clearTimeout(HT.timer);
  HT.timer = setTimeout(() => {
    HT.timer = 0;
    heatSend($("hpre").checked ? 1 : 0, $("hhp").checked ? 1 : 0, v, `Target temperature set to ${v} °C`);
  }, 450);
});
for (const p of document.querySelectorAll("#heatcard .presets")) p.addEventListener("click", e => {
  if (e.target.tagName !== "BUTTON") return;
  const v = clampT(p.dataset.t, +e.target.textContent);
  $(p.dataset.t).value = v;
  heatSend($("hpre").checked ? 1 : 0, $("hhp").checked ? 1 : 0, v, `Target temperature set to ${v} °C`);
});
$("htemp").addEventListener("input", heatRender);
$("htemp").addEventListener("change", () => {
  const v = curHeatTemp();
  $("htemp").value = v;
  heatSend($("hpre").checked ? 1 : 0, $("hhp").checked ? 1 : 0, v, `Target temperature set to ${v} °C`);
});
$("hpre").addEventListener("change", () => {
  const on = $("hpre").checked, t = curHeatTemp();
  if (on) $("hhp").checked = true;
  heatSend(on ? 1 : 0, on ? 1 : ($("hhp").checked ? 1 : 0), t, on ? `Pre-heating to ${t} °C (Auto-heat enabled)` : "Pre-heat off");
});
$("hhp").addEventListener("change", () => {
  const on = $("hhp").checked, t = curHeatTemp();
  heatSend($("hpre").checked ? 1 : 0, on ? 1 : 0, t, on ? `Auto-heat for prints on (${t} °C)` : "Auto-heat for prints off");
});
if ($("hvboost")) $("hvboost").addEventListener("change", async () => {
  const on = $("hvboost").checked;
  HT.busy = true; heatRender();
  try {
    await cmd(`heatboost ${on ? 1 : 0}`);
    toast(on ? "Viscosity Auto-Heat Boost enabled (+2 °C steps, max +6 °C / 40 °C)" : "Viscosity Auto-Heat Boost off");
  } catch (e) {
    toast("Auto-Heat Boost: " + e.message, true);
    const H = heat();
    if (H) $("hvboost").checked = !!H.vboost;
  }
  HT.busy = false; HT.last = null; heatRender();
});
if ($("hvbump")) $("hvbump").addEventListener("click", () => {
  const H = heat();
  if (!H || !HT.bumpT) return;
  const t = clampT("htemp", HT.bumpT);
  $("htemp").value = t;
  $("hhp").checked = true;
  heatSend($("hpre").checked ? 1 : 0, 1, t, `Target raised to ${t} °C for viscous resin (Auto-heat on)`);
});
$("hmin").addEventListener("change", () => { $("hmin").value = Math.max(1, Math.floor(+$("hmin").value) || 10); try { localStorage.sgmixmin = $("hmin").value; } catch (e) {} });
try { if (localStorage.sgmixmin) $("hmin").value = localStorage.sgmixmin; } catch (e) {}
async function mixConfirm(min, H) {
  const lo = H && Number.isFinite(H.mixlo) ? H.mixlo.toFixed(0) : "3";
  const hi = H && Number.isFinite(H.mixhi) ? H.mixhi.toFixed(0) : "15";
  return ask({
    title: `Start Resin Mixing (${min} min)?`,
    body: `The build plate will home/lower to <b>Z ${lo} mm</b> and stroke between ${lo}–${hi} mm to stir resin.`,
    checks: [
      "Build plate is clean, empty, and securely locked",
      "Vat is clear of cured debris and has resin inside",
    ],
    ok: "Start Mixing",
    danger: true,
  });
}
$("mixgo").addEventListener("click", async () => {
  const H = heat(); if (!H) return;
  const min = Math.max(1, Math.floor(+$("hmin").value) || 10);
  $("hmin").value = min;
  if (!H.mix && !await mixConfirm(min, H)) return;
  HT.busy = true; heatRender();
  try { await cmd(H.mix ? "mix 0" : `mix ${min}`); toast(H.mix ? "Mixing stopped" : `Mixing for ${min} min`); }
  catch (e) { toast("Mixing: " + e.message, true); }
  HT.busy = false; heatRender();
});

// ---------- Plate Control (Overview card: zmove / zstop in sgheat.c) ----------
const PC = {step: 1, busy: false, err: ""};
function plateRender() {
  if (!$("platecard")) return;
  const H = heat(), Z = L && L.zm;
  const zNow = Z && Z.now !== null && Z.now !== undefined ? Z.now : null;
  const zMax = Z && Z.max ? Math.round(Z.max) : 220;
  const zFloor = H && H.mixlo ? H.mixlo : 3;
  const X = L && L.xm;
  const printing = !!(H && H.printing) || (typeof sdcpPrinting === "function" && sdcpPrinting());
  const moving = !!(H && (H.zmove || H.mix));
  const zUnhomed = !!H && zNow === null;
  const xUnhomed = !!(X && !X.idle && /not homed/i.test(X.why || ""));
  const needsHome = !printing && !moving && !PC.busy && (zUnhomed || xUnhomed);
  $("pcz").textContent = printing ? "· locked" : zNow !== null ? `· ${zNow.toFixed(1)} mm` : "· not homed";
  if ($("pcdothome")) $("pcdothome").hidden = !needsHome;
  $("pctop").textContent = `Top (${zMax} mm)`;
  $("pcfloor").textContent = `Floor (${zFloor % 1 ? zFloor.toFixed(1) : zFloor.toFixed(0)} mm)`;
  const noMove = PC.busy || printing || !H || zNow === null || moving;
  for (const id of ["pcup", "pcdn", "pctop", "pcfloor"]) $(id).disabled = noMove;
  $("pchome").disabled = PC.busy || printing || !H || moving;
  $("pchome").classList.toggle("sg-btn-attn", needsHome);
  $("pcstop").disabled = PC.busy || printing || !H;
  let msg = "";
  if (PC.err) msg = PC.err;
  else if (printing) msg = "Disabled while printing";
  else if (!H) msg = "Plate control not available";
  else if (zUnhomed) msg = xUnhomed ? "Z & tilt are not homed — click Home to unlock" : "Z is not homed — click Home to unlock";
  else if (xUnhomed) msg = "Tilt is not homed — click Home to unlock";
  else if (H.zmsg) msg = H.zmsg;
  $("pcmsg").textContent = msg;
  $("pcmsg").style.color = PC.err || (msg && msg.startsWith("stopped:")) ? "var(--warn)" : "";
}
for (const b of document.querySelectorAll("#pcsteps .pc-step")) {
  b.addEventListener("click", () => {
    PC.step = +b.dataset.s || 1;
    for (const x of document.querySelectorAll("#pcsteps .pc-step")) x.classList.toggle("on", x === b);
  });
}
async function plateSend(line) {
  PC.busy = true; PC.err = ""; plateRender();
  try {
    await cmd(line);
  } catch (e) {
    PC.err = e.message;
    toast("Plate: " + e.message, true);
  }
  PC.busy = false; plateRender();
}
$("pchome").addEventListener("click", () => plateSend("zhome"));
$("pcup").addEventListener("click", () => plateSend(`zmove +${PC.step}`));
$("pcdn").addEventListener("click", () => plateSend(`zmove -${PC.step}`));
$("pctop").addEventListener("click", () => plateSend("zmove top"));
$("pcfloor").addEventListener("click", () => plateSend("zmove floor"));
$("pcstop").addEventListener("click", () => plateSend("zstop"));

// ---------- dynamic wait after retract (sgwait.c, Variant B: "wait ..." + "waitearly N EGRAD EMIN EMAX") ----------
const DW = {open: false, busy: false, hov: null, vmode: null, diagBlk: "norm", scen: "sim", base: (() => { try { return localStorage.getItem("sgdwpre") || ""; } catch (e) { return ""; } })()};
function manAdv() {
  const M = L && L.man;
  return M ? M : {ra: 0, rr: 4, dwr: 0, dwa: 0, dws: 0, rsq: 0, dlsm: 0, dlst: 400, dln: 0, dlaw: 0, dlm: 10, dlr: 6, raft: 0, rn: 0, fn: 1, nk: 0};
}
async function sendManAdv(patch, msg) {
  const c = {...manAdv(), ...(patch || {})};
  const line = `manadv ${c.ra ? 1 : 0} ${Math.max(0, Math.min(10, Math.round(c.rr)))} ${c.dwr ? 1 : 0} ${c.dwa ? 1 : 0} ${c.dws ? 1 : 0} ${c.rsq > 0 ? Math.max(1500, Math.min(6000, Math.round(c.rsq))) : 0} ${c.dlsm ? 1 : 0} ${Math.max(80, Math.min(700, Math.round(c.dlst)))} ${c.dln ? 1 : 0} ${c.dlaw ? 1 : 0} ${Math.max(10, Math.min(40, Math.round(c.dlm)))} ${Math.max(4, Math.min(15, Math.round(c.dlr)))}`;
  await cmd(line);
  if (msg) toast(msg);
}
window.manAdv = manAdv;
window.sendManAdv = sendManAdv;
const DW_PRESETS = {
  fast:  {g: 3.50, w: 0.5, m: 0.5, mw: 30, en: 15, eg: 7.00, em: 1.5, emx: 30},
  bal:   {g: 3.50, w: 1.0, m: 1.0, mw: 45, en: 20, eg: 7.00, em: 2.0, emx: 45},
  thick: {g: 3.50, w: 1.5, m: 2.0, mw: 60, en: 25, eg: 7.50, em: 3.0, emx: 75}
};
function dwPresetMatch() {
  const g = parseDec($("dwg").value), w = parseDec($("dww").value), m = parseDec($("dwm").value), mw = parseDec($("dwmaxw").value);
  const en = parseDec($("dwen").value), eg = parseDec($("dweg").value), em = parseDec($("dwem").value), emx = parseDec($("dwemax").value);
  for (const [k, p] of Object.entries(DW_PRESETS)) {
    if (Math.abs(g - p.g) < 0.005 && Math.abs(w - p.w) < 0.05 && Math.abs(m - p.m) < 0.05 && Math.abs(mw - p.mw) < 0.5 &&
        Math.round(en) === p.en && Math.abs(eg - p.eg) < 0.005 && Math.abs(em - p.em) < 0.05 && Math.abs(emx - p.emx) < 0.5)
      return k;
  }
  return "";
}
const waitLine = (dw, wh, g, w, m, db, wt, maxw) => {
  const mw = maxw !== undefined ? maxw : (wait() && wait().maxw) || 45;
  return `wait ${dw ? 1 : 0} ${wh ? 1 : 0} ${(+g).toFixed(2)} ${(+w).toFixed(1)} ${(+m).toFixed(1)} ${db ? 1 : 0} ${wt ? 1 : 0} ${(+mw).toFixed(1)}`;
};
const isEarlyLayer = (W, layer0) => (W.en || 0) > 0 && (layer0 | 0) + 1 <= W.en;
const effGrad = (W, layer0) => isEarlyLayer(W, layer0) ? (W.egrad || 7) : W.grad;
const effWin = W => W.win;
const effMin = (W, layer0) => isEarlyLayer(W, layer0) ? (W.emin || 2) : W.min;
const effMax = (W, layer0) => isEarlyLayer(W, layer0) ? (W.emax || 45) : (W.maxw || 45);
const clampW = (id, v) => { const i = $(id); return Math.min(i.max === "" ? Infinity : +i.max, Math.max(+i.min, Math.round(v / +i.step) * +i.step)); };
const dwSig = () => JSON.stringify(["dwg", "dww", "dwm", "dwmaxw", "dwen", "dweg", "dwem", "dwemax"].map(i => $(i).value).concat($("dwdb").checked));
const fmtS = s => s >= 60 ? `${Math.round(s / 60)} min` : `${s.toFixed(1)} s`;

function waitOpen(open) {
  const W = wait();
  if (open && !W) return toast("Dynamic wait is not available (logger not running, or unknown app version)", true);
  DW.open = open;
  const activeDw = typeof window.sgTuneCur === "function" ? window.sgTuneCur() === "dw" : true;
  $("dwcard").hidden = !(open && activeDw);
  $("dwopen").setAttribute("aria-expanded", open);
  if (open) {
    $("dwdb").checked = !!W.db;
    $("dwg").value = W.grad.toFixed(2); $("dww").value = W.win.toFixed(1); $("dwm").value = W.min.toFixed(1);
    $("dwmaxw").value = (W.maxw || 45).toFixed(0);
    $("dwen").value = W.en !== undefined ? W.en : 20;
    $("dweg").value = (W.egrad !== undefined ? W.egrad : 7).toFixed(2);
    $("dwem").value = (W.emin !== undefined ? W.emin : 2).toFixed(1);
    $("dwemax").value = (W.emax !== undefined ? W.emax : 25).toFixed(0);
    waitRender();
  }
}

function sgBarPath(x, y, w, h, rad) {
  if (h <= 1.2) return `M${x.toFixed(1)},${(y + h).toFixed(1)}h${w.toFixed(1)}v-${Math.max(1, h).toFixed(1)}h-${w.toFixed(1)}Z`;
  const r = Math.min(rad, w / 2, h);
  const x0 = x.toFixed(1), x1 = (x + r).toFixed(1), x2 = (x + w - r).toFixed(1), x3 = (x + w).toFixed(1);
  const y0 = y.toFixed(1), y1 = (y + r).toFixed(1), y2 = (y + h).toFixed(1);
  return `M${x0},${y2}L${x0},${y1}Q${x0},${y0} ${x1},${y0}L${x2},${y0}Q${x3},${y0} ${x3},${y1}L${x3},${y2}Z`;
}
function wbTip(W, w, padL, sw) {
  const tip = $("wbtip"), x = DW.hov != null && W && W.last ? W.last[DW.hov] : null;
  if (!x) { tip.style.display = "none"; return; }
  tip.innerHTML = `<b>Layer ${sessionLayerNumber(x[0])}</b><br>Wait <b class="ok-txt">${x[1].toFixed(1)} s</b><br>${["settled", "reached the maximum", "slicer wait"][x[2]]}${x[3] ? " · <span class=\"warm\">heated</span>" : ""}`;
  tip.style.display = "block";
  const cx = padL + DW.hov * sw + sw / 2;
  const tw = tip.offsetWidth || 120;
  tip.style.left = Math.min(Math.max(cx + 12 + tw > w ? cx - tw - 12 : cx + 12, 6), Math.max(6, w - tw - 6)) + "px";
  tip.style.top = "8px";
}
function wbMove(e) {
  const W = wait(), svg = $("wbars");
  if (!W || !W.last || !W.last.length) return;
  const rect = svg.getBoundingClientRect(), w = rect.width || 520, padL = 6, padR = 54;
  const sw = Math.max(1, (w - padL - padR) / 30);
  const i = Math.floor((e.clientX - rect.left - padL) / sw);
  const next = i >= 0 && i < W.last.length ? i : null;
  if (next !== DW.hov) { DW.hov = next; waitBars(W); }
}
$("wbars").parentElement.addEventListener("pointermove", wbMove);
$("wbars").parentElement.addEventListener("pointerleave", () => { if (DW.hov != null) { DW.hov = null; const W = wait(); if (W) waitBars(W); } });
addEventListener("resize", () => { const W = wait(); if (W && !$("dwcard").hidden) waitBars(W); });
function waitBars(W) {
  const svg = $("wbars"), w = Math.max(240, svg.clientWidth || 520), h = 132;
  const bkey = JSON.stringify([w, W.last || [], W.max || 0, !!W.dw, W.en || 0, W.emax || 0, DW.hov]);
  if (svg.dataset.bkey === bkey) { waitLastInfo(W); return; }
  svg.dataset.bkey = bkey;
  const padL = 6, padR = 54, top = 16, base = 100, pw = w - padL - padR, ph = base - top;
  const last = W.last || [], maxBar = last.length ? Math.max(...last.map(x => x[1])) : 0;
  const wMax = W.max || 0;
  const mx = last.length ? Math.max(2, maxBar * 1.2, wMax > 0 && wMax <= maxBar * 1.6 ? wMax * 1.08 : 0) : Math.max(wMax, 1);
  const n = 30, sw = pw / n, bw = Math.max(3, Math.min(18, sw * 0.68)), bxOff = (sw - bw) / 2;
  const ceilOf = x => W.dw ? effMax(W, x[0]) : wMax;
  const yOf = v => Math.max(top, Math.min(base, base - (v / mx) * ph));
  const ceils = last.length ? last.map(ceilOf) : [];
  const hasMixedCeil = W.dw && ceils.length > 1 && Math.min(...ceils) !== Math.max(...ceils);
  const showMax = !hasMixedCeil && wMax > 0 && wMax <= mx * 1.05;
  const yMax = showMax ? yOf(wMax) : top;
  const yMid = top + ph / 2;
  const fmtS = v => (v < 10 && Math.abs(v - Math.round(v)) > 0.05 ? v.toFixed(1) : v.toFixed(0)) + " s";
  let o = `<line x1="${padL}" y1="${yMid.toFixed(1)}" x2="${padL + pw}" y2="${yMid.toFixed(1)}" stroke="var(--grid)" stroke-dasharray="2 3"/>`;
  if (Math.abs(yMid - yMax) >= 18 && Math.abs(base - yMid) >= 18) {
    o += `<text x="${w - 4}" y="${(yMid + 4).toFixed(1)}" fill="var(--muted)" font-size="12" text-anchor="end">${fmtS(mx / 2)}</text>`;
  }
  if (hasMixedCeil) {
    const pts = ceils.map((c, i) => `${(padL + i * sw).toFixed(1)},${yOf(c).toFixed(1)} ${(padL + (i + 1) * sw).toFixed(1)},${yOf(c).toFixed(1)}`).join(" ");
    const cLast = ceils[ceils.length - 1], yC = Math.max(top + 2, Math.min(base - 17, yOf(cLast)));
    o += `<polyline points="${pts}" fill="none" stroke="var(--cyellow)" stroke-opacity=".7" stroke-dasharray="4 3" stroke-width="1.2"/>` +
      `<text x="${w - 4}" y="${(yC + 4).toFixed(1)}" fill="var(--cyellow)" font-size="12.5" font-weight="600" text-anchor="end">${fmtS(cLast)}</text>`;
  } else {
    const yL = Math.max(top + 2, Math.min(base - 17, yMax));
    o += `<line x1="${padL}" y1="${yMax.toFixed(1)}" x2="${padL + pw}" y2="${yMax.toFixed(1)}" stroke="${showMax ? "var(--cyellow)" : "var(--grid)"}" stroke-opacity="${showMax ? ".7" : ".9"}" stroke-dasharray="4 3" stroke-width="1.2"/>` +
      `<text x="${w - 4}" y="${(yL + 4).toFixed(1)}" fill="${showMax ? "var(--cyellow)" : "var(--muted)"}" font-size="12.5" font-weight="${showMax ? "600" : "400"}" text-anchor="end">${showMax ? fmtS(wMax) : fmtS(mx)}</text>`;
  }
  o += `<line x1="${padL}" y1="${base + .5}" x2="${padL + pw}" y2="${base + .5}" stroke="var(--line)"/>` +
    `<text x="${w - 4}" y="${(base + 4).toFixed(1)}" fill="var(--muted)" font-size="12" text-anchor="end">0 s</text>`;
  last.forEach((x, i) => {
    const bh = Math.max(2, (x[1] / mx) * ph), xx = padL + i * sw + bxOff, yy = base - bh;
    const isHov = DW.hov === i;
    const fill = x[2] === 0 ? "var(--cgreen)" : x[2] === 1 ? "var(--cyellow)" : "var(--swoff)";
    o += `<path d="${sgBarPath(xx, yy, bw, bh, 3)}" fill="${fill}" fill-opacity="${isHov ? "1" : "0.86"}"${isHov ? ` stroke="var(--ink)" stroke-width="1.2"` : ""}/>`;
    if (x[3]) o += `<circle cx="${(xx + bw / 2).toFixed(1)}" cy="${Math.max(5, yy - 5).toFixed(1)}" r="2.5" fill="var(--cyellow)"/>`;
  });
  if (DW.hov != null && last[DW.hov]) {
    const cx = padL + DW.hov * sw + sw / 2;
    o += `<line x1="${cx.toFixed(1)}" y1="${top - 4}" x2="${cx.toFixed(1)}" y2="${base}" stroke="var(--ink2)" stroke-opacity=".55" stroke-width="1" stroke-dasharray="2 2"/>`;
  }
  const ticks = last.length > 2 ? [...new Set([0, last.length >> 1, last.length - 1])] : last.length === 2 ? [0, 1] : last.length === 1 ? [0] : [];
  ticks.forEach(i => {
    const cx = padL + i * sw + sw / 2;
    o += `<text x="${cx.toFixed(1)}" y="120" fill="var(--ink2)" font-size="12" text-anchor="middle">L${sessionLayerNumber(last[i][0])}</text>`;
  });
  if (!last.length) o += `<text x="${(padL + pw / 2).toFixed(1)}" y="${(top + ph / 2 + 5).toFixed(1)}" fill="var(--muted)" font-size="14" text-anchor="middle">No layers yet this job</text>`;
  svg.setAttribute("viewBox", `0 0 ${w} ${h}`);
  svg.innerHTML = o;
  wbTip(W, w, padL, sw);
  waitLastInfo(W);
}

// last waits: the tag on the chart and the four tiles (W.last = [layer, seconds, 0 settled / 1 maximum / 2 slicer wait, heated])
function waitLastInfo(W) {
  const last = W.last || [], has = last.length > 0;
  $("wlast").hidden = !has; $("wtiles").hidden = !has;
  if (!has) return;
  $("wlast").innerHTML = `Last wait <b>${last[last.length - 1][1].toFixed(1)} s</b>`;
  const settled = last.filter(x => x[2] === 0), cap = last.filter(x => x[2] === 1).length;
  const avg = last.reduce((a, x) => a + x[1], 0) / last.length;
  const mn = settled.length ? settled.reduce((a, x) => x[1] < a[1] ? x : a) : null;
  const mx = settled.length ? settled.reduce((a, x) => x[1] > a[1] ? x : a) : null;
  $("wtavg").textContent = avg.toFixed(1) + " s"; $("wtavgs").textContent = `of the last ${last.length}`;
  $("wtmin").textContent = mn ? mn[1].toFixed(1) + " s" : "–"; $("wtmins").textContent = mn ? "Layer " + sessionLayerNumber(mn[0]) : "no settled wait";
  $("wtmax").textContent = mx ? mx[1].toFixed(1) + " s" : "–"; $("wtmaxs").textContent = mx ? "Layer " + sessionLayerNumber(mx[0]) : "no settled wait";
  $("wtcap").textContent = `${cap} of ${last.length}`; $("wtcaps").textContent = W.max > 0 ? `${W.rpw ? "resin wait" : W.dw ? "max wait" : "slicer wait"} ${W.max.toFixed(1).replace(/\.0$/, "")} s` : "";
}

function waitRender() {
  const W = wait(), H = heat();
  const TA = typeof tiltAuto === "function" ? tiltAuto() : null, taOn = !!(TA && TA.on);
  $("dwopen").disabled = !W;
  if (!W) { $("dwbox").hidden = true; if (DW.open) waitOpen(false); return; }
  $("wlgheat").hidden = !W.heat_ok;
  const maxw = taOn ? TA.dwmx : (W.maxw || 45);
  const en = W.en !== undefined ? W.en : 20, eg = W.egrad !== undefined ? W.egrad : 7, em = W.emin !== undefined ? W.emin : 2, emx = W.emax !== undefined ? W.emax : 25;
  const dwEff = !!(W.dw || taOn);
  // Force card: the wait in progress (no permanent yellow card alarm; note only while actually waiting on an excluded bottom layer)
  $("dwbox").hidden = !dwEff;
  $("dwbox").classList.remove("nobot"); $("dwcard").classList.remove("nobot");
  $("dwboxnb").hidden = !(dwEff && !taOn && W.active && W.bottom && !W.db);
  let liveNow = "", liveMax = "", livePct = "0%", liveGrad = "", liveSaved = "";
  if (dwEff) {
    const printing = H ? H.printing : L && L.job.active;
    const curL = printing && W.layer >= 0 ? W.layer : (en > 0 ? en : 0);
    const earlyAct = !taOn && printing && W.layer >= 0 && isEarlyLayer(W, W.layer);
    const cooling = !!(H && H.hp && W.active && W.settled && !W.fixed);
    const gTgt = taOn ? TA.dwg : effGrad(W, W.active ? W.layer : curL);
    const wTgt = taOn ? TA.dww : W.win;
    const mTgt = taOn ? TA.dwm : effMin(W, curL);
    const mxTgt = taOn ? TA.dwmx : effMax(W, curL);
    liveNow = W.active ? (W.fixed ? `Layer ${sessionLayerNumber(W.layer)}: ${W.bottom ? "bottom layer, " : ""}slicer wait · ${W.el.toFixed(1)} s` :
      cooling ? `Layer ${sessionLayerNumber(W.layer)}: settled · cooling before UV · ${W.el.toFixed(1)} s` :
      `Layer ${sessionLayerNumber(W.layer)}: settling… ${W.el.toFixed(1)} s`) : printing ? (taOn ? "Full Auto · between waits" : "On · between waits") : (taOn ? "Full Auto · waiting for a print" : "On · waiting for a print");
    liveMax = W.active ? `max ${W.max.toFixed(0)} s` : "";
    livePct = W.active && W.max > 0 ? Math.min(100, W.el / W.max * 100) + "%" : "0%";
    liveGrad = W.active && !W.fixed
      ? (cooling ? `Settled · waiting for heater off before UV` :
        `Force variation <b>${W.g >= 0 ? (W.g * wTgt).toFixed(2) + " g" : "–"}</b> over last ${wTgt.toFixed(1)} s · target &lt; ${gTgt.toFixed(2)} g${taOn ? (TA.raft ? " (Auto-N raft)" : " (Full Auto)") : earlyAct ? ` (early L1–${en})` : ""}`)
      : `Settled${taOn ? " (Full Auto)" : earlyAct ? ` (early L1–${en})` : ""}: &lt; ${gTgt.toFixed(2)} g over ${wTgt.toFixed(1)} s · ${mTgt.toFixed(1)}–${mxTgt.toFixed(0)} s` +
        (!taOn && !earlyAct && en > 0 ? ` (L1–${en}: &lt; ${eg.toFixed(2)} g, ${em.toFixed(1)}–${emx.toFixed(0)} s)` : "");
    liveSaved = W.n && Math.abs(W.saved) >= 0.5
      ? (W.saved > 0 ? `Saved this job <b class="ok-txt">${fmtS(W.saved)}</b>` : `Extended <b class="warn-txt">+${fmtS(-W.saved)}</b> vs slicer`)
      : "";
    $("dwnow").textContent = liveNow;
    $("dwmax").textContent = liveMax;
    $("dwbar").style.width = livePct;
    $("dwgrad").innerHTML = liveGrad;
    $("dwsaved").innerHTML = liveSaved;
  }
  if (!DW.open) return;
  if ($("dwlivebox")) {
    const showLive = !!(dwEff && (W.active || (L && L.job && L.job.active)));
    $("dwlivebox").hidden = !showLive;
    if (showLive) {
      $("dwlivenow").textContent = liveNow;
      $("dwlivemax").textContent = liveMax;
      $("dwlivebar").style.width = livePct;
      $("dwlivegrad").innerHTML = liveGrad;
      $("dwlivesaved").innerHTML = liveSaved;
    }
  }
  if ($("dwnfwarn")) {
    const nfWarn = !!(W.dw && !taOn && W.nf >= 0 && W.nf >= W.grad * 0.9 && W.nm >= 2);
    $("dwnfwarn").hidden = !nfWarn;
    if (nfWarn) $("dwnfwarn").textContent = `Sensor noise (~${W.nf.toFixed(2)} g) is close to your ${W.grad.toFixed(2)} g threshold (${W.nm} layers hit the max wait cap) — try raising Settle threshold.`;
  }
  if (taOn) {
    if ($("dwratemod")) $("dwratemod").hidden = true;
    if ($("dwwautorow")) $("dwwautorow").hidden = true;
    if ($("dwarearow")) $("dwarearow").hidden = true;
    if ($("dwenrow")) $("dwenrow").hidden = false;
    if ($("dwgunit")) $("dwgunit").textContent = "g";
    if ($("dwegunit")) $("dwegunit").textContent = "g";
    $("dwstate").textContent = "Full Auto";
    $("dwstate").className = "status auto-st";
    const raftTxt = TA.raft ? "Auto-N raft · " : "";
    const viscTxt = TA.visc > 1.15 ? ` · visc ${TA.visc.toFixed(1)}×` : "";
    $("dwsub").textContent = `${raftTxt}Settle < ${TA.dwg.toFixed(2)} g for ${TA.dww.toFixed(1)} s · wait ${TA.dwm.toFixed(1)}–${TA.dwmx} s${viscTxt}` +
      (W.n ? ` · ${W.n} layers (${W.ns} settled)` : "");
    $("dwbotn").textContent = W.botf ? `· this print: ${W.botn} layers (Auto-N)` : `· Auto-N raft detection`;
    $("dwg").value = TA.dwg.toFixed(2);
    $("dww").value = TA.dww.toFixed(1);
    $("dwm").value = TA.dwm.toFixed(1);
    $("dwmaxw").value = TA.dwmx.toFixed(0);
    $("dwen").value = TA.rn || 0;
    $("dwdb").checked = true;
    if ($("dwgrate")) $("dwgrate").textContent = TA.dww > 0 ? `· ${(TA.dwg / TA.dww).toFixed(2)} g/s` : "";
    for (const b of document.querySelectorAll("[data-dwpre]")) { b.classList.remove("on", "mod"); b.disabled = true; }
    for (const id of ["dwg", "dww", "dwm", "dwmaxw", "dwen", "dwdb", "dweg", "dwem", "dwemax"]) $(id).disabled = true;
    document.querySelectorAll("#dwset1 .sb, [data-w=dwen], #dwearlygrid .sb").forEach(b => { b.disabled = true; });
    $("dwearlygrid").hidden = true;
    $("dwapply").hidden = true;
    $("dwres").textContent = "Managed by Full Auto · your manual settings stay saved";
    DW.wasAuto = true;
    dwSyncView(W);
    if (!$("dwlivepane").hidden) waitBars(W);
    dwDiagDraw();
    return;
  }
  if (DW.wasAuto) {
    DW.wasAuto = false;
    $("dwg").value = W.grad.toFixed(2);
    $("dww").value = W.win.toFixed(1);
    $("dwm").value = W.min.toFixed(1);
    $("dwmaxw").value = maxw.toFixed(0);
    $("dwen").value = en;
    $("dweg").value = eg.toFixed(2);
    $("dwem").value = em.toFixed(1);
    $("dwemax").value = emx.toFixed(0);
    $("dwdb").checked = !!W.db;
  }
  if ($("dwratemod")) $("dwratemod").hidden = false;
  if ($("dwwautorow")) $("dwwautorow").hidden = false;
  if ($("dwarearow")) $("dwarearow").hidden = false;
  const M = manAdv(), isRate = !!M.dwr, winAuto = !!M.dwa, areaOn = !!M.dws, raftAuto = !!M.ra;
  const hzNow = L && L.gauge ? (L.gauge.hz || 40) : 40;
  const effAutoW = hzNow > 0 && hzNow < 15 ? 1.0 : 0.5;
  if ($("dwgunit")) $("dwgunit").textContent = isRate ? "g/s" : "g";
  if ($("dwegunit")) $("dwegunit").textContent = isRate ? "g/s" : "g";
  if ($("dwrate")) $("dwrate").querySelectorAll("button[data-dwr]").forEach(b => b.classList.toggle("on", +b.dataset.dwr === (isRate ? 1 : 0)));
  if ($("dwwauto")) { $("dwwauto").checked = winAuto; $("dwwauto").disabled = DW.busy; }
  if ($("dwarea")) { $("dwarea").checked = areaOn; $("dwarea").disabled = DW.busy; }
  if ($("dwenrow")) $("dwenrow").hidden = raftAuto;
  if ($("dwensub")) $("dwensub").textContent = raftAuto ? "Managed by Auto-N raft detection" : "Synced with Slow start layers (0 = off)";
  $("dwapply").hidden = false;
  $("dwstate").textContent = W.dw ? "On" : "Off";
  $("dwstate").className = "status" + (W.dw ? " printing" : "");
  const botNote = !W.db ? " · skipping bottom layers" : "";
  const earlyNote = en > 0 ? ` · first ${en} layers: ${em.toFixed(1)}–${emx.toFixed(0)} s` : "";
  $("dwsub").textContent = (W.n ? `${W.n} layers this job · ${W.ns} settled, ${W.nm} hit max wait` : `Settle < ${W.grad.toFixed(2)} g for ${W.win.toFixed(1)} s · wait ${W.min.toFixed(1)}–${maxw.toFixed(0)} s`) + earlyNote + botNote;
  $("dwbotn").textContent = W.botf ? `· this print: ${W.botn} layers` : `· first ${W.botn} layers`;
  const dirtyW = Math.abs(parseDec($("dwg").value) - W.grad) > 0.004 || Math.abs(parseDec($("dww").value) - W.win) > 0.049 ||
    Math.abs(parseDec($("dwm").value) - W.min) > 0.049 || Math.abs((Number.isFinite(parseDec($("dwmaxw").value)) ? parseDec($("dwmaxw").value) : 45) - maxw) > 0.49 ||
    Math.round(Number.isFinite(parseDec($("dwen").value)) ? parseDec($("dwen").value) : 0) !== en || Math.abs(parseDec($("dweg").value) - eg) > 0.004 ||
    Math.abs(parseDec($("dwem").value) - em) > 0.049 || Math.abs((Number.isFinite(parseDec($("dwemax").value)) ? parseDec($("dwemax").value) : 25) - emx) > 0.49 ||
    $("dwdb").checked !== !!W.db;
  if (!dirtyW && !DW.sent) {
    if (document.activeElement !== $("dwg")) $("dwg").value = W.grad.toFixed(2);
    if (document.activeElement !== $("dww")) $("dww").value = W.win.toFixed(1);
    if (document.activeElement !== $("dwm")) $("dwm").value = W.min.toFixed(1);
    if (document.activeElement !== $("dwmaxw")) $("dwmaxw").value = maxw.toFixed(0);
    if (document.activeElement !== $("dwen")) $("dwen").value = en;
    if (document.activeElement !== $("dweg")) $("dweg").value = eg.toFixed(2);
    if (document.activeElement !== $("dwem")) $("dwem").value = em.toFixed(1);
    if (document.activeElement !== $("dwemax")) $("dwemax").value = emx.toFixed(0);
    $("dwdb").checked = !!W.db;
  }
  if ($("dwgrate")) {
    const gCur = parseDec($("dwg").value), wCur = winAuto ? effAutoW : parseDec($("dww").value);
    $("dwgrate").textContent = isRate
      ? `· rate mode`
      : (Number.isFinite(gCur) && Number.isFinite(wCur) && wCur > 0 ? `· ${(gCur / wCur).toFixed(2)} g/s` : "");
  }
  const earlyOff = !raftAuto && !(+$("dwen").value > 0);
  const preExact = dwPresetMatch();
  if (preExact && preExact !== DW.base) { DW.base = preExact; try { localStorage.setItem("sgdwpre", preExact); } catch (e) {} }
  for (const b of document.querySelectorAll("[data-dwpre]")) {
    const k = b.dataset.dwpre;
    b.classList.toggle("on", k === preExact);
    b.classList.toggle("mod", !preExact && k === DW.base);
    b.disabled = DW.busy;
  }
  for (const id of ["dwg", "dwm", "dwmaxw", "dwen", "dwdb"]) $(id).disabled = DW.busy;
  $("dww").disabled = DW.busy || winAuto;
  if (winAuto && document.activeElement !== $("dww")) $("dww").value = effAutoW.toFixed(1);
  document.querySelectorAll("#dwset1 .sb, [data-w=dwen]").forEach(b => { b.disabled = DW.busy || (winAuto && b.dataset.w === "dww"); });
  $("dwearlygrid").hidden = earlyOff;
  for (const id of ["dweg", "dwem", "dwemax"]) $(id).disabled = DW.busy || earlyOff;
  document.querySelectorAll("#dwearlygrid .sb").forEach(b => { b.disabled = DW.busy || earlyOff; });
  dwSyncView(W);
  if (!$("dwlivepane").hidden) waitBars(W);
  dwDiagDraw();
  if (DW.sent && (!dirtyW || Date.now() > DW.hold)) DW.sent = null;
  const dirty = DW.sent ? dwSig() !== DW.sent : dirtyW;
  $("dwapply").disabled = DW.busy || !dirty;
  $("dwres").textContent = dirty ? "Changed, not applied" : "Applies from the next layer · saved on the printer";
}

function dwSyncView(W) {
  const n = W && W.last ? W.last.length : 0;
  const earlyN = Math.max(0, Math.round(parseDec($("dwen") ? $("dwen").value : "") || 0));
  if (!earlyN && DW.diagBlk === "early") DW.diagBlk = "norm";
  const printing = !!(L && L.job && L.job.active);
  const mode = DW.vmode || (printing && n > 0 ? "live" : "sim");
  if ($("dwsimpane")) $("dwsimpane").hidden = mode !== "sim";
  if ($("dwlivepane")) $("dwlivepane").hidden = mode !== "live";
  if ($("dwvlivebtn")) $("dwvlivebtn").textContent = n > 0 ? `Live layers (${n})` : "Live layers";
  for (const b of document.querySelectorAll("#dwvseg button[data-dwv]")) {
    const on = b.dataset.dwv === mode;
    b.classList.toggle("on", on);
    b.setAttribute("aria-selected", on ? "true" : "false");
  }
  if ($("dwblkseg")) {
    $("dwblkseg").hidden = mode !== "sim" || earlyN <= 0;
    if ($("dwblkearly")) $("dwblkearly").textContent = `First ${earlyN} layers`;
    for (const b of document.querySelectorAll("#dwblkseg button[data-dwblk]")) {
      const on = b.dataset.dwblk === DW.diagBlk;
      b.classList.toggle("on", on);
      b.setAttribute("aria-selected", on ? "true" : "false");
    }
  }
  const hasBins = !!(W && W.wbins && W.wbins.length >= 4);
  if (!hasBins && DW.scen === "last") DW.scen = "sim";
  if ($("dwscenseg")) {
    $("dwscenseg").hidden = mode !== "sim" || !hasBins;
    if ($("dwsc-last")) {
      $("dwsc-last").hidden = !hasBins;
      if (hasBins) $("dwsc-last").textContent = `Last (L${sessionLayerNumber(W.wbl >= 0 ? W.wbl : 0)})`;
    }
    for (const b of document.querySelectorAll("#dwscenseg button[data-dwsc]")) {
      const on = b.dataset.dwsc === DW.scen;
      b.classList.toggle("on", on);
      b.setAttribute("aria-selected", on ? "true" : "false");
    }
  }
}
for (const b of document.querySelectorAll("#dwscenseg button[data-dwsc]")) {
  b.addEventListener("click", () => {
    DW.scen = b.dataset.dwsc;
    dwSyncView(wait());
    dwDiagDraw();
  });
}
for (const b of document.querySelectorAll("#dwvseg button[data-dwv]")) {
  b.addEventListener("click", () => {
    DW.vmode = b.dataset.dwv;
    const W = wait();
    dwSyncView(W);
    if (DW.vmode === "live" && W) waitBars(W);
    else dwDiagDraw();
  });
}
for (const b of document.querySelectorAll("#dwblkseg button[data-dwblk]")) {
  b.addEventListener("click", () => {
    DW.diagBlk = b.dataset.dwblk;
    dwSyncView(wait());
    dwDiagDraw();
  });
}

// Shared SVG telemetry-studio helpers for Print Tuning live preview diagrams
function sgDgDefs(p, xL, yTop, plotW, plotH) {
  const g = (id, col, a0, a1) =>
    `<linearGradient id="${p}-${id}" x1="0" y1="0" x2="0" y2="1">`
    + `<stop offset="0%" stop-color="${col}" stop-opacity="${a0}"/>`
    + `<stop offset="100%" stop-color="${col}" stop-opacity="${a1}"/></linearGradient>`;
  const gl = (id, col, a0, a1) =>
    `<linearGradient id="${p}-${id}" gradientUnits="userSpaceOnUse" x1="0" y1="25" x2="0" y2="${yTop + plotH}">`
    + `<stop offset="0%" stop-color="${col}" stop-opacity="${a0}"/>`
    + `<stop offset="100%" stop-color="${col}" stop-opacity="${a1}"/></linearGradient>`;
  return `<defs>`
    + `<clipPath id="${p}-clip"><rect x="${xL}" y="${yTop}" width="${plotW}" height="${plotH}" rx="6"/></clipPath>`
    + g("b", "var(--cblue)", ".95", ".06")
    + g("bl", "var(--blue)", ".95", ".06")
    + g("g", "var(--gfill)", ".95", ".06")
    + g("w", "var(--warn)", ".95", ".06")
    + g("band", "var(--gfill)", ".85", ".28")
    + g("area", "var(--ink)", ".13", "0")
    + gl("gl", "var(--gfill)", ".95", ".35")
    + gl("wl", "var(--warn)", ".95", ".35")
    + gl("bll", "var(--cblue)", ".95", ".35")
    + `</defs>`;
}
function sgDgGrid(xL, xR, yTop, yBot) {
  const h = yBot - yTop;
  return [0.25, 0.5, 0.75].map(f =>
    `<line x1="${xL}" y1="${(yTop + h * f).toFixed(1)}" x2="${xR}" y2="${(yTop + h * f).toFixed(1)}" stroke="var(--grid)" stroke-width="1" stroke-dasharray="2 4"/>`
  ).join("")
    + `<line x1="${xL}" y1="${yTop}" x2="${xL}" y2="${yBot}" stroke="var(--grid)" stroke-width="1"/>`
    + `<line x1="${xL}" y1="${yBot}" x2="${xR}" y2="${yBot}" stroke="var(--line)" stroke-width="1"/>`;
}
function sgDgDot(cx, cy, col) {
  return `<circle cx="${cx.toFixed(1)}" cy="${cy.toFixed(1)}" r="7" fill="${col}" fill-opacity=".22"/>`
    + `<circle cx="${cx.toFixed(1)}" cy="${cy.toFixed(1)}" r="3.2" fill="${col}" stroke="var(--canvas-bg)" stroke-width="1.6"/>`;
}
function sgDgPill(x, y, w, lbl, tone) {
  const bg = tone === "w" ? "var(--amberbg)" : tone === "b" ? "var(--lobg)" : "var(--onbg)";
  const bd = tone === "w" ? "var(--amberbd)" : tone === "b" ? "var(--dlo)" : "var(--gbd)";
  const tx = tone === "w" ? "var(--ambertxt)" : tone === "b" ? "var(--lotagtxt)" : "var(--gtxt)";
  const dt = tone === "w" ? "var(--warn)" : tone === "b" ? "var(--cblue)" : "var(--gfill)";
  return `<rect x="${x.toFixed(1)}" y="${y}" width="${w}" height="19" rx="9.5" fill="var(--canvas-bg)" opacity=".78"/>`
    + `<rect x="${x.toFixed(1)}" y="${y}" width="${w}" height="19" rx="9.5" fill="${bg}" stroke="${bd}" stroke-width="1"/>`
    + `<circle cx="${(x + 11).toFixed(1)}" cy="${(y + 9.5).toFixed(1)}" r="2.4" fill="${dt}"/>`
    + `<text x="${(x + w / 2 + 4).toFixed(1)}" y="${(y + 12.6).toFixed(1)}" text-anchor="middle" fill="${tx}" font-size="9.2" font-weight="600" letter-spacing=".3">${lbl}</text>`;
}
function sgDgCurve(curveD, areaD, p) {
  return `<path d="${areaD}" fill="url(#${p}-area)"/>`
    + `<path d="${curveD}" fill="none" stroke="var(--ink)" stroke-width="5.5" stroke-linecap="round" stroke-linejoin="round" opacity=".09"/>`
    + `<path d="${curveD}" fill="none" stroke="var(--ink)" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" opacity=".94"/>`;
}

function dwDiagDraw() {
  const svg = $("dwdiag");
  if (!svg) return;
  const W = wait();
  const num = (id, fb) => { const v = parseDec($(id) ? $(id).value : ""); return Number.isFinite(v) ? v : fb; };
  const earlyN = Math.max(0, Math.round(num("dwen", W && W.en !== undefined ? W.en : 0)));
  const isEarly = earlyN > 0 && DW.diagBlk === "early";
  const thr = isEarly
    ? Math.max(0.05, Math.min(30, num("dweg", W ? (W.egrad || 7) : 7)))
    : Math.max(0.05, Math.min(30, num("dwg", W ? W.grad : 3.5)));
  const win = Math.max(0.3, Math.min(30, num("dww", W ? W.win : 0.5)));
  const minW = isEarly
    ? Math.max(0.3, Math.min(60, num("dwem", W ? (W.emin || 2) : 2)))
    : Math.max(0.3, Math.min(60, num("dwm", W ? W.min : 0.5)));
  const maxW = isEarly
    ? Math.max(2, Math.min(300, num("dwemax", W ? (W.emax || 25) : 25)))
    : Math.max(2, Math.min(300, num("dwmaxw", W ? (W.maxw || 30) : 30)));
  const isRate = !!(manAdv().dwr && !(L && L.tauto && L.tauto.on));
  const useLast = DW.scen === "last" && W && W.wbins && W.wbins.length >= 4;
  const binSig = useLast ? W.wbins.length + ":" + W.wbins[0] + ":" + W.wbins[2] : "";
  const dkey = `${isEarly ? "E" : "N"}|${isRate ? "R" : "W"}|${useLast ? "L" + binSig : "S"}|${thr}|${win}|${minW}|${maxW}|${earlyN}`;
  if (svg.dataset.dkey === dkey) return;
  svg.dataset.dkey = dkey;

  const thrWin = isRate ? thr * win : thr;
  const xL = 44, xR = 442, yTop = 28, yBot = 162, plotW = xR - xL, plotH = yBot - yTop;
  let fPeak, tCross, tSettleEnd, hitMax, tUv, tMaxPlot, fAt;
  if (useLast) {
    const bins = W.wbins;
    const nB = bins.length;
    fPeak = Math.max(20, ...bins);
    const durS = Math.max(nB * 0.1, win + 0.5);
    tMaxPlot = Math.max(durS * 1.15, maxW > 0 && durS > maxW ? durS : 4.0);
    fAt = t => {
      const idx = Math.min(nB - 1, Math.max(0, Math.floor(t / 0.1)));
      return bins[idx];
    };
    const wB = Math.max(2, Math.round(win * 10));
    let found = -1;
    for (let i = wB; i < nB; i++) {
      const ts = (i + 1) * 0.1;
      if (ts < minW || ts < win) continue;
      const drop = Math.abs(bins[i - wB] - bins[i]);
      if (drop < thrWin) { found = ts; break; }
    }
    tSettleEnd = found >= 0 ? found : Math.max(minW, nB * 0.1);
    tCross = Math.max(0, tSettleEnd - win);
    hitMax = tSettleEnd >= maxW;
    tUv = hitMax ? maxW : tSettleEnd;
  } else {
    fPeak = isEarly ? 32 : 22;
    const tau = isEarly ? 1.65 : 1.15;
    fAt = t => fPeak * Math.exp(-t / tau);
    tCross = Math.max(0, -tau * Math.log(Math.min(0.98, thrWin / fPeak)));
    tSettleEnd = Math.max(minW, tCross + win);
    hitMax = tSettleEnd >= maxW;
    tUv = hitMax ? maxW : tSettleEnd;
    tMaxPlot = Math.max(maxW, tUv * 1.15, 12);
  }

  // Piecewise-compressed X mapping: gives comfortable room to early seconds + max ceiling
  const xOf = t => {
    const u = Math.max(0, Math.min(1, t / tMaxPlot));
    return xL + plotW * Math.pow(u, 0.58);
  };
  const yOf = f => {
    const u = Math.max(0, Math.min(1, f / fPeak));
    return yBot - plotH * Math.pow(u, 0.8);
  };

  const xMin = xOf(Math.min(minW, tMaxPlot));
  const xCross = xOf(Math.min(tCross, tMaxPlot));
  const xUv = xOf(Math.min(tUv, tMaxPlot));
  const xMax = xOf(Math.min(maxW, tMaxPlot));
  const yThr = yOf(Math.min(fPeak, thrWin));

  // Build crisp exponential decay polyline (denser sampling near t=0 for a sharp initial drop)
  const pts = [];
  for (let i = 0; i <= 88; i++) {
    const t = tMaxPlot * Math.pow(i / 88, 1.72);
    pts.push(`${xOf(t).toFixed(1)},${yOf(fAt(t)).toFixed(1)}`);
  }
  const curveD = "M" + pts.join(" L");
  const areaD = `${curveD} L${xR},${yBot} L${xL},${yBot} Z`;
  const uvCol = hitMax ? "var(--warn)" : "var(--gfill)";
  const uvLine = hitMax ? "url(#dw-wl)" : "url(#dw-gl)";
  const uvTxtCol = hitMax ? "var(--warn)" : "var(--gtxt)";
  const uvLbl = hitMax ? `MAX CAP ${maxW.toFixed(0)}s` : `UV ON ~${tUv.toFixed(1)}s`;
  const winX1 = Math.max(xL, Math.min(xUv - 14, xCross));
  const winW = Math.max(12, xUv - winX1);
  const uvPillW = hitMax ? 102 : 96;
  const uvPillX = Math.max(xL + 2, Math.min(xR - uvPillW - 2, xUv - uvPillW / 2));

  const uvTrigSvg = `<line class="dg-stroke" x1="${xUv.toFixed(1)}" y1="25" x2="${xUv.toFixed(1)}" y2="${yBot}" stroke="${uvLine}" stroke-width="1.6" stroke-linecap="round"/>`
    + sgDgDot(xUv, yOf(fAt(tUv)), uvCol)
    + sgDgPill(uvPillX, 4, uvPillW, uvLbl, hitMax ? "w" : "g");

  svg.innerHTML =
    sgDgDefs("dw", xL, yTop, plotW, plotH)
    + sgDgGrid(xL, xR, yTop, yBot)
    + `<text x="${(xL - 6)}" y="${(yTop + 8)}" text-anchor="end" fill="var(--muted)" font-size="9">Drift</text>`
    + `<text x="${(xL - 6)}" y="${(yBot + 3)}" text-anchor="end" fill="var(--muted)" font-size="9">Calm</text>`
    + `<text x="${(xMax - 8).toFixed(1)}" y="${(yTop + 13)}" text-anchor="end" fill="var(--muted)" font-size="9.2">${isEarly ? `First ${earlyN} raft layers · ` : ""}Resin movement (shift per ${win.toFixed(1)}s)</text>`
    + `<text x="${((xL + xR) / 2).toFixed(1)}" y="193" text-anchor="middle" fill="var(--muted)" font-size="9">Time after retract →</text>`
    // Part 1: Min wait zone
    + `<g class="dg-p" data-p="1">`
    + `<rect class="dg-zone" clip-path="url(#dw-clip)" x="${xL}" y="${yTop}" width="${Math.max(4, xMin - xL).toFixed(1)}" height="${plotH}" fill="url(#dw-b)" opacity=".20"/>`
    + `<line class="dg-stroke" x1="${xMin.toFixed(1)}" y1="${yTop}" x2="${xMin.toFixed(1)}" y2="${yBot}" stroke="var(--cblue)" stroke-width="1.2" stroke-dasharray="3 3" opacity=".82"/>`
    + `<text x="${Math.min(xR - 6, xMin + 4).toFixed(1)}" y="${(yBot + 15)}" fill="var(--cblue)" font-size="9.5" font-weight="600">Min ${minW.toFixed(1)}s</text>`
    + `</g>`
    // Part 2: Drift threshold + Settle window
    + `<g class="dg-p" data-p="2">`
    + `<rect class="dg-zone" clip-path="url(#dw-clip)" x="${xL}" y="${yThr.toFixed(1)}" width="${plotW}" height="${Math.max(2, yBot - yThr).toFixed(1)}" fill="url(#dw-band)" opacity=".14"/>`
    + `<line class="dg-stroke" x1="${xL}" y1="${yThr.toFixed(1)}" x2="${xR}" y2="${yThr.toFixed(1)}" stroke="var(--gfill)" stroke-width="1.25" stroke-dasharray="4 3" opacity=".82"/>`
    + (!hitMax ? `<rect class="dg-zone" clip-path="url(#dw-clip)" x="${winX1.toFixed(1)}" y="${yThr.toFixed(1)}" width="${winW.toFixed(1)}" height="${Math.max(2, yBot - yThr).toFixed(1)}" fill="url(#dw-g)" opacity=".28"/>` : "")
    + `<text x="${(xL - 6)}" y="${(yThr + 3).toFixed(1)}" text-anchor="end" fill="var(--gtxt)" font-size="9" font-weight="600">${thr.toFixed(thr < 1 ? 2 : 1)}g</text>`
    + (!hitMax ? `<text x="${(xUv < xMax - 78 ? xUv + 9 : winX1 - 9).toFixed(1)}" y="${Math.min(yBot - 6, yThr + 14).toFixed(1)}" text-anchor="${xUv < xMax - 78 ? "start" : "end"}" fill="${uvTxtCol}" font-size="9.5" font-weight="600">Settle ${win.toFixed(1)}s</text>` : "")
    + (!hitMax ? uvTrigSvg : "")
    + `</g>`
    // Part 3: Max wait safety limit
    + `<g class="dg-p" data-p="3">`
    + `<rect class="dg-zone" clip-path="url(#dw-clip)" x="${Math.max(xL, xMax - 18).toFixed(1)}" y="${yTop}" width="${Math.min(18, xMax - xL).toFixed(1)}" height="${plotH}" fill="url(#dw-w)" opacity=".14"/>`
    + `<line class="dg-stroke" x1="${xMax.toFixed(1)}" y1="${yTop}" x2="${xMax.toFixed(1)}" y2="${yBot}" stroke="var(--warn)" stroke-width="1.35" stroke-dasharray="4 3" opacity=".85"/>`
    + `<text x="${Math.min(xR, xMax - 4).toFixed(1)}" y="${(yBot + 15)}" text-anchor="end" fill="var(--warn)" font-size="9.5" font-weight="600">Max ${maxW.toFixed(0)}s</text>`
    + (hitMax ? uvTrigSvg : "")
    + `</g>`
    // Resin pressure drift curve (always crisp foreground)
    + sgDgCurve(curveD, areaD, "dw");

  if ($("dwdiagsub")) {
    const el = $("dwdiagsub");
    const blkPrefix = isEarly ? `First ${earlyN}L · ` : "";
    el.textContent = hitMax
      ? `${blkPrefix}Hits ${maxW.toFixed(0)} s max cap`
      : `${blkPrefix}Calm < ${thr.toFixed(2)} g · ${win.toFixed(1)} s hold`;
    el.className = "dlpill" + (hitMax ? " red" : "");
  }
  if ($("dwsteps")) {
    $("dwsteps").innerHTML =
      `<div class="dw-step" data-hl="1"><div class="dw-step-h"><i></i>1. Minimum wait (${minW.toFixed(1)} s)</div><small>Always pauses briefly while squished resin starts flowing out.</small></div>`
      + `<div class="dw-step" data-hl="2"><div class="dw-step-h"><i class="g"></i>2. Settled (&lt; ${thr.toFixed(2)} g for ${win.toFixed(1)} s)</div><small>Turns on UV once pressure stays steady across the hold time.</small></div>`
      + `<div class="dw-step" data-hl="3"><div class="dw-step-h"><i class="w"></i>3. Safety cap (${maxW.toFixed(0)} s)</div><small>${isEarly ? `Cap for the first ${earlyN} wide base layers · switch above for Normal.` : earlyN > 0 ? `Never waits longer · first ${earlyN} layers use their own base limits.` : "Never waits longer, even with thick or cold resin."}</small></div>`;
  }
}
dwDiagDraw();

$("dwopen").addEventListener("click", () => waitOpen(!DW.open));
$("dwclose").addEventListener("click", () => waitOpen(false));
const dwDec = id => id === "dwg" || id === "dweg" ? 2 : id === "dwmaxw" || id === "dwen" || id === "dwemax" ? 0 : 1;
for (const b of document.querySelectorAll("#dwcard .sb")) b.addEventListener("click", () => {
  const id = b.dataset.w, i = $(id), stp = +b.dataset.st || +i.step;
  const cur = parseDec(i.value);
  i.value = clampW(id, (Number.isFinite(cur) ? cur : +i.min) + +b.dataset.d * stp).toFixed(dwDec(id));
  waitRender();
});
for (const id of ["dwg", "dww", "dwm", "dwmaxw", "dwen", "dweg", "dwem", "dwemax"]) {
  $(id).addEventListener("change", () => {
    const raw = parseDec($(id).value);
    $(id).value = clampW(id, Number.isFinite(raw) ? raw : +$(id).min).toFixed(dwDec(id));
    waitRender();
  });
  $(id).addEventListener("input", waitRender);
}
if ($("dwrate")) $("dwrate").addEventListener("click", async e => {
  const b = e.target.closest("button[data-dwr]");
  if (!b || DW.busy) return;
  const want = +b.dataset.dwr ? 1 : 0, M = manAdv(), W = wait();
  if (want === (M.dwr ? 1 : 0) || !W) return;
  const wVal = Math.max(0.3, parseDec($("dww").value) || W.win || 0.5);
  const curG = parseDec($("dwg").value) || W.grad;
  const curEg = parseDec($("dweg").value) || (W.egrad || 7);
  const newG = Math.max(0.05, Math.min(30, want ? curG / wVal : curG * wVal));
  const newEg = Math.max(0.05, Math.min(30, want ? curEg / wVal : curEg * wVal));
  DW.busy = true; waitRender();
  try {
    await sendManAdv({dwr: want}, want ? "Threshold switched to Rate (g/s)" : "Threshold switched to Per window (g)");
    await cmd(waitLine(W.dw, W.wh, newG, W.win, W.min, W.db, 0, W.maxw || 45));
    await cmd(`waitearly ${W.en !== undefined ? W.en : 20} ${newEg.toFixed(2)} ${(W.emin || 2).toFixed(1)} ${(W.emax || 45).toFixed(1)}`);
    $("dwg").value = newG.toFixed(2);
    $("dweg").value = newEg.toFixed(2);
  } catch (err) { toast("Threshold mode: " + err.message, true); }
  DW.busy = false; waitRender();
});
if ($("dwwauto")) $("dwwauto").addEventListener("change", async () => {
  DW.busy = true; waitRender();
  try { await sendManAdv({dwa: $("dwwauto").checked ? 1 : 0}, $("dwwauto").checked ? "Auto hold window enabled" : "Manual hold window enabled"); }
  catch (err) { toast("Auto window: " + err.message, true); }
  DW.busy = false; waitRender();
});
if ($("dwarea")) $("dwarea").addEventListener("change", async () => {
  DW.busy = true; waitRender();
  try { await sendManAdv({dws: $("dwarea").checked ? 1 : 0}, $("dwarea").checked ? "Area-scaled threshold enabled" : "Area-scaled threshold disabled"); }
  catch (err) { toast("Area scaling: " + err.message, true); }
  DW.busy = false; waitRender();
});
$("dwdb").addEventListener("change", waitRender);
for (const b of document.querySelectorAll("[data-dwpre]")) b.addEventListener("click", () => {
  const k = b.dataset.dwpre, p = DW_PRESETS[k]; if (!p) return;
  DW.base = k; try { localStorage.setItem("sgdwpre", k); } catch (e) {}
  $("dwg").value = p.g.toFixed(2); $("dww").value = p.w.toFixed(1); $("dwm").value = p.m.toFixed(1); $("dwmaxw").value = p.mw.toFixed(0);
  $("dwen").value = p.en; $("dweg").value = p.eg.toFixed(2); $("dwem").value = p.em.toFixed(1); $("dwemax").value = p.emx.toFixed(0);
  waitRender();
});
async function dwToggle() {
  const W = wait(); if (!W || DW.busy) return;
  const want = !W.dw;
  DW.busy = true; waitRender();
  try {
    await cmd(waitLine(want, W.wh, W.grad, W.win, W.min, W.db, 0, W.maxw || 45));
    toast(want ? `Dynamic wait on (< ${W.grad.toFixed(2)} g / ${W.win.toFixed(1)} s, ${W.min.toFixed(1)}–${(W.maxw || 45).toFixed(0)} s)` : "Dynamic wait off (slicer default)");
  } catch (e) {
    toast("Dynamic wait: " + e.message, true);
  } finally {
    DW.busy = false; waitRender();
  }
}

$("dwapply").addEventListener("click", async () => {
  const W = wait(); if (!W) return;
  const gRaw = parseDec($("dwg").value), wRaw = parseDec($("dww").value), mRaw = parseDec($("dwm").value), mwRaw = parseDec($("dwmaxw").value);
  const g = clampW("dwg", Number.isFinite(gRaw) ? gRaw : 3.5);
  const w = clampW("dww", Number.isFinite(wRaw) ? wRaw : 1.0);
  let m = clampW("dwm", Number.isFinite(mRaw) ? mRaw : 1.0);
  let mw = clampW("dwmaxw", Number.isFinite(mwRaw) ? mwRaw : 45);
  if (mw < m + 0.5) mw = Math.min(300, Math.ceil(m + 1));
  const enRaw = parseDec($("dwen").value), egRaw = parseDec($("dweg").value), emRaw = parseDec($("dwem").value), emxRaw = parseDec($("dwemax").value);
  const en = clampW("dwen", Number.isFinite(enRaw) ? enRaw : 20);
  const eg = clampW("dweg", Number.isFinite(egRaw) ? egRaw : 7.0);
  let em = clampW("dwem", Number.isFinite(emRaw) ? emRaw : 2.0);
  let emx = clampW("dwemax", Number.isFinite(emxRaw) ? emxRaw : 25);
  if (emx < em + 0.5) emx = Math.min(300, Math.ceil(em + 1));
  $("dwg").value = g.toFixed(2); $("dww").value = w.toFixed(1); $("dwm").value = m.toFixed(1); $("dwmaxw").value = mw.toFixed(0);
  $("dwen").value = en; $("dweg").value = eg.toFixed(2); $("dwem").value = em.toFixed(1); $("dwemax").value = emx.toFixed(0);
  const db = $("dwdb").checked;
  DW.busy = true; waitRender();
  try {
    await cmd(waitLine(W.dw, W.wh, g, w, m, db, 0, mw));
    await cmd(`waitearly ${en} ${eg.toFixed(2)} ${em.toFixed(1)} ${emx.toFixed(1)}`);
    DW.sent = dwSig(); DW.hold = Date.now() + 6000;
    toast(`Dynamic wait saved: < ${g.toFixed(2)} g / ${w.toFixed(1)} s (${m.toFixed(1)}–${mw.toFixed(0)} s)` + (en > 0 ? ` · early L1–${en}: ${em.toFixed(1)}–${emx.toFixed(0)} s` : ""));
  } catch (e) { toast("Dynamic wait: " + e.message, true); }
  DW.busy = false; waitRender();
});

