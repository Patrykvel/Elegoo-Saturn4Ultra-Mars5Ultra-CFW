// ---------- resin heating (sgheat.c in libsgtap, via "heat P TPRE H TPRINT") ----------
// The card edits a draft taken from live.json when it opens; Apply sends it all at once and
// closes the card, × drops it. Range per field = the input's max (pre-heat 50 C, print 50 C),
// same as sgwebd.tcl and sgheat.c. Pre-heat above 30 C is allowed but warned about (no stirring).
const HT = {open: false, busy: false};
const HMIN = 20, PRE_WARN = 30;
const clampT = (id, v) => Math.min(+$(id).max, Math.max(HMIN, Math.round(v)));

function heatOpen(open) {
  const H = heat();
  if (open && !H) return toast("Heating / mixing control is not available (logger not running, or unknown app version)", true);
  HT.open = open;
  $("heatcard").hidden = !open;
  if (open) {
    if (hasHeater(H)) {
      $("hpre").checked = !!H.pre; $("hhp").checked = !!H.hp;
      $("htpre").value = H.tpre; $("htprint").value = H.tprint;
      const W = wait(); $("hwait").checked = !!(W && W.wh);
    }
    HT.last = null;
    heatRender();
  }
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
  // a change made elsewhere (Features list, the status line switch, Settings restore) moves the card's switches; a field the user is
  // editing (draft) is only overwritten when the live value of that field itself changed
  const Wl = wait(), cur = {pre: !!H.pre, hp: !!H.hp, wh: !!(Wl && Wl.wh), tpre: H.tpre, tprint: H.tprint}, was = HT.last || cur;
  if (cur.pre !== was.pre) $("hpre").checked = cur.pre;
  if (cur.hp !== was.hp) $("hhp").checked = cur.hp;
  if (cur.wh !== was.wh) $("hwait").checked = cur.wh;
  if (cur.tpre !== was.tpre && document.activeElement !== $("htpre")) $("htpre").value = cur.tpre;
  if (cur.tprint !== was.tprint && document.activeElement !== $("htprint")) $("htprint").value = cur.tprint;
  HT.last = cur;
  const tgt = heatTarget();
  $("hstate").textContent = H.state === 3 ? "Pre-heating" : H.printing && H.hp ? "Heating during print" :
    H.state ? "Heating" : H.pre || H.hp ? "On" : "Off";
  $("hstate").className = "status" + (H.state || (H.printing && H.hp) ? " warm" : H.pre || H.hp ? " printing" : "");
  $("hsub").innerHTML = H.t == null ? "Vat temperature: no sensor reading" :
    `Vat ${H.t.toFixed(1)} °C` + (tgt != null ? ` → <span class="warm">${tgt} °C</span>` : "");
  const f = H.t != null && tgt != null ? (H.t - HMIN) / (tgt - HMIN) : 0;
  $("hbar").style.width = Math.max(0, Math.min(1, f)) * 100 + "%";
  $("hscalet").textContent = tgt != null ? `${tgt} °C` : "no target";
  $("hpre").disabled = H.printing && !H.pre;
  if (typeof window.sgSetTip === "function") window.sgSetTip("hpre", "Pre-heat Vat", $("hpre").disabled ? "Pre-heat is not possible while printing." : "Warms the resin vat to your target temperature before starting a print job (16K heater models).");
  $("hwarn").hidden = !(+$("htpre").value > PRE_WARN);
  for (const p of document.querySelectorAll("#heatcard .presets")) {
    const v = +$(p.dataset.t).value;
    for (const b of p.children) b.classList.toggle("on", +b.textContent === v);
  }
  // Wait & heat: needs heating during print (draft) and the heater; with or without the dynamic wait
  const W = wait(), why = !W ? "Not available (logger not running, or unknown app version)" :
    !$("hhp").checked ? "Needs Heating during print on" : !W.heat_ok ? "Heating control is not available" : "";
  $("hwait").disabled = !!why;
  if (typeof window.sgSetTip === "function") window.sgSetTip("hwait", "Wait & Heat", why || "Pulses the vat heater specifically during the wait-after-retract pause and switches it off cleanly before UV exposure begins.");
  if (!W || !W.heat_ok) $("hwait").checked = false;
  $("hwneed").hidden = !why; $("hwneed").textContent = why;
  $("hwbox").hidden = !(W && W.wh);
  if (W && W.wh) {
    $("hwnow").textContent = W.active ? `Layer ${W.layer}: ${W.heating ? "heating" : "not heating"} · ${W.el.toFixed(1)} s` :
      H.printing ? "between waits" : "waiting for a print";
    $("hwprev").textContent = W.prev >= 0 ? `last wait ${W.prev.toFixed(1)} s` : "";
    $("hwcount").textContent = W.n ? `Heated ${W.nh} of ${W.n} layers this job` : "No layers yet this job";
  }
  // Apply is faded out while the card shows what the printer runs (same as the Dynamic wait and Tilt speed cards)
  const dirtyH = $("hpre").checked !== cur.pre || $("hhp").checked !== cur.hp ||
    ($("hwait").checked && $("hhp").checked) !== cur.wh || clampT("htpre", +$("htpre").value || HMIN) !== cur.tpre || clampT("htprint", +$("htprint").value || HMIN) !== cur.tprint;
  $("heatapply").disabled = HT.busy || !dirtyH;
}

$("heatclose").addEventListener("click", () => heatOpen(false));
for (const b of document.querySelectorAll("#heatcard .sb")) b.addEventListener("click", () => {
  const i = $(b.dataset.t);
  if (b.dataset.t === "hmin") {                             // mixing minutes (no max, no temperature clamp)
    i.value = Math.max(1, Math.floor(+i.value || 10) + +b.dataset.d);
    try { localStorage.sgmixmin = i.value; } catch (e) {}
    return;
  }
  i.value = clampT(b.dataset.t, (+i.value || HMIN) + +b.dataset.d); heatRender(); });
for (const p of document.querySelectorAll("#heatcard .presets")) p.addEventListener("click", e => {
  if (e.target.tagName !== "BUTTON") return;
  $(p.dataset.t).value = +e.target.textContent; heatRender(); });
for (const id of ["htpre", "htprint"]) {
  $(id).addEventListener("input", heatRender);
  $(id).addEventListener("change", () => { $(id).value = clampT(id, +$(id).value || HMIN); heatRender(); });
}
$("hpre").addEventListener("change", heatRender);
$("hmin").addEventListener("change", () => { $("hmin").value = Math.max(1, Math.floor(+$("hmin").value) || 10); try { localStorage.sgmixmin = $("hmin").value; } catch (e) {} });
try { if (localStorage.sgmixmin) $("hmin").value = localStorage.sgmixmin; } catch (e) {}
$("mixgo").addEventListener("click", async () => {
  const H = heat(); if (!H) return;
  const min = Math.max(1, Math.floor(+$("hmin").value) || 10);
  $("hmin").value = min;
  HT.busy = true; heatRender();
  try { await cmd(H.mix ? "mix 0" : `mix ${min}`); toast(H.mix ? "Mixing stopped" : `Mixing for ${min} min`); }
  catch (e) { toast("Mixing: " + e.message, true); }
  HT.busy = false; heatRender();
});
$("hhp").addEventListener("change", heatRender);
$("hwait").addEventListener("change", heatRender);

$("heatapply").addEventListener("click", async () => {
  const tpre = clampT("htpre", +$("htpre").value || HMIN), tprint = clampT("htprint", +$("htprint").value || HMIN);
  const line = `heat ${$("hpre").checked ? 1 : 0} ${tpre} ${$("hhp").checked ? 1 : 0} ${tprint}`;
  HT.busy = true; heatRender();
  try {
    await cmd(line);
    const W = wait(), wh = $("hwait").checked && $("hhp").checked ? 1 : 0;
    if (W && W.wh !== wh) await cmd(waitLine(W.dw, wh, W.grad, W.win, W.min, W.db, W.wt));
    heatOpen(false);
    toast(`Heating saved: pre-heat ${$("hpre").checked ? "on" : "off"} (${tpre} °C), ` +
          `during print ${$("hhp").checked ? "on" : "off"} (${tprint} °C)` + (W ? `, Wait & heat ${wh ? "on" : "off"}` : ""));
  } catch (e) { toast("Heating: " + e.message, true); }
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
  $("pcz").textContent = zNow !== null ? `Z: ${zNow.toFixed(2)} mm` : "Z: not homed";
  $("pctop").textContent = `Top (${zMax} mm)`;
  $("pcfloor").textContent = `Floor (${zFloor % 1 ? zFloor.toFixed(1) : zFloor.toFixed(0)} mm)`;
  const X = L && L.xm;
  const printing = !!(H && H.printing) || (typeof sdcpPrinting === "function" && sdcpPrinting());
  const moving = !!(H && (H.zmove || H.mix));
  const zUnhomed = !!H && zNow === null;
  const xUnhomed = !!(X && !X.idle && /not homed/i.test(X.why || ""));
  const needsHome = !printing && !moving && !PC.busy && (zUnhomed || xUnhomed);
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
const DW = {open: false, busy: false, hov: null, base: (() => { try { return localStorage.getItem("sgdwpre") || ""; } catch (e) { return ""; } })()};
const DW_PRESETS = {
  fast:  {g: 3.50, w: 0.5, m: 0.5, mw: 30, en: 15, eg: 7.00, em: 1.5, emx: 20},
  bal:   {g: 3.50, w: 1.0, m: 1.0, mw: 45, en: 20, eg: 7.00, em: 2.0, emx: 25},
  thick: {g: 3.50, w: 1.5, m: 2.0, mw: 60, en: 25, eg: 7.50, em: 3.0, emx: 35}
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
const effMax = (W, layer0) => isEarlyLayer(W, layer0) ? (W.emax || 25) : (W.maxw || 45);
const clampW = (id, v) => { const i = $(id); return Math.min(i.max === "" ? Infinity : +i.max, Math.max(+i.min, Math.round(v / +i.step) * +i.step)); };
const dwSig = () => JSON.stringify(["dwg", "dww", "dwm", "dwmaxw", "dwen", "dweg", "dwem", "dwemax"].map(i => $(i).value).concat($("dwdb").checked));
const fmtS = s => s >= 60 ? `${Math.round(s / 60)} min` : `${s.toFixed(1)} s`;

function waitOpen(open) {
  const W = wait();
  if (open && !W) return toast("Dynamic wait is not available (logger not running, or unknown app version)", true);
  DW.open = open;
  $("dwcard").hidden = !open;
  $("dwopen").setAttribute("aria-expanded", open);
  if (open) {
    $("dwon").checked = !!W.dw; $("dwdb").checked = !!W.db;
    $("dwg").value = W.grad.toFixed(2); $("dww").value = W.win.toFixed(1); $("dwm").value = W.min.toFixed(1);
    $("dwmaxw").value = (W.maxw || 45).toFixed(0);
    $("dwen").value = W.en !== undefined ? W.en : 20;
    $("dweg").value = (W.egrad !== undefined ? W.egrad : 7).toFixed(2);
    $("dwem").value = (W.emin !== undefined ? W.emin : 2).toFixed(1);
    $("dwemax").value = (W.emax !== undefined ? W.emax : 25).toFixed(0);
    waitRender();
  }
}

function wbTip(W, w, bw) {
  const tip = $("wbtip"), x = DW.hov != null && W && W.last ? W.last[DW.hov] : null;
  if (!x) { tip.style.display = "none"; return; }
  tip.innerHTML = `<b>Layer ${x[0]}</b><br>Wait <b class="ok-txt">${x[1].toFixed(1)} s</b><br>${["settled", "reached the maximum", "slicer wait"][x[2]]}${x[3] ? " · <span class=\"warm\">heated</span>" : ""}`;
  tip.style.display = "block";
  tip.style.left = Math.min(Math.max(DW.hov * bw + bw / 2 + 10, 0), Math.max(0, w - tip.offsetWidth)) + "px";
  tip.style.top = "0px";
}
function wbMove(e) {
  const W = wait(), svg = $("wbars");
  if (!W || !W.last || !W.last.length) return;
  const w = svg.clientWidth || 520, bw = (w - 46) / 30, i = Math.floor((e.clientX - svg.getBoundingClientRect().left) / bw);
  DW.hov = i >= 0 && i < W.last.length ? i : null;
  waitBars(W);
}
$("wbars").parentElement.addEventListener("pointermove", wbMove);
$("wbars").parentElement.addEventListener("pointerleave", () => { DW.hov = null; const W = wait(); if (W) waitBars(W); });
function waitBars(W) {
  const svg = $("wbars"), w = svg.clientWidth || 520, h = 84, top = 10, base = 70;
  const last = W.last || [], maxBar = last.length ? Math.max(...last.map(x => x[1])) : 0;
  const wMax = W.max || 0;
  const mx = last.length ? Math.max(2, maxBar * 1.25) : Math.max(wMax, 1);
  const n = 30, bw = (w - 46) / n;
  const ceilOf = x => W.dw ? effMax(W, x[0]) : wMax;
  const yOf = v => Math.max(top, base - (v / mx) * (base - top));
  const ceils = last.length ? last.map(ceilOf) : [];
  const hasMixedCeil = W.dw && ceils.length > 1 && Math.min(...ceils) !== Math.max(...ceils);
  const showMax = !hasMixedCeil && wMax > 0 && wMax <= mx * 1.05;
  const yMax = showMax ? yOf(wMax) : top;
  let o = "";
  if (hasMixedCeil) {
    const pts = ceils.map((c, i) => `${(i * bw).toFixed(1)},${yOf(c).toFixed(1)} ${((i + 1) * bw).toFixed(1)},${yOf(c).toFixed(1)}`).join(" ");
    const cLast = ceils[ceils.length - 1];
    o += `<polyline points="${pts}" fill="none" stroke="var(--cyellow)" stroke-opacity=".55" stroke-dasharray="4 4"/>` +
      `<text x="${w - 40}" y="${(yOf(cLast) + 4).toFixed(1)}" fill="var(--cyellow)" font-size="11">${cLast.toFixed(0)} s</text>`;
  } else {
    o += `<line x1="0" y1="${yMax.toFixed(1)}" x2="${w - 46}" y2="${yMax.toFixed(1)}" stroke="${showMax ? "var(--cyellow)" : "var(--grid)"}" stroke-opacity="${showMax ? ".55" : ".9"}" stroke-dasharray="4 4"/>` +
      `<text x="${w - 40}" y="${(yMax + 4).toFixed(1)}" fill="${showMax ? "var(--cyellow)" : "var(--muted2)"}" font-size="11">${showMax ? wMax.toFixed(0) : (mx < 10 ? mx.toFixed(1) : mx.toFixed(0))} s</text>`;
  }
  o += `<line x1="0" y1="${base + .5}" x2="${w - 46}" y2="${base + .5}" stroke="var(--axis)"/>`;
  last.forEach((x, i) => {
    const bh = Math.max(1, x[1] / mx * (base - top)), xx = i * bw + 2;
    o += `<rect x="${xx.toFixed(1)}" y="${(base - bh).toFixed(1)}" width="${(bw - 4).toFixed(1)}" height="${bh.toFixed(1)}" fill="${x[2] === 0 ? "var(--cgreen)" : x[2] === 1 ? "var(--cyellow)" : "var(--swoff)"}"></rect>`;
    if (x[3]) o += `<circle cx="${(xx + bw / 2 - 2).toFixed(1)}" cy="${(base - bh - 5).toFixed(1)}" r="2.5" fill="var(--cyellow)"/>`;
  });
  if (DW.hov != null && last[DW.hov]) {                       // pointer cursor (like the Force card): dashed line through the bar, bar outlined
    const cx = DW.hov * bw + bw / 2, bh = Math.max(1, last[DW.hov][1] / mx * (base - top));
    o += `<line x1="${cx.toFixed(1)}" y1="${top - 4}" x2="${cx.toFixed(1)}" y2="${base}" stroke="var(--ink2)" stroke-width="1" stroke-dasharray="3 3"/>` +
      `<rect x="${(DW.hov * bw + 2).toFixed(1)}" y="${(base - bh).toFixed(1)}" width="${(bw - 4).toFixed(1)}" height="${bh.toFixed(1)}" fill="none" stroke="var(--ink)" stroke-width="1.5"/>`;
  }
  [0, last.length >> 1, last.length - 1].forEach(i => { if (last[i]) o += `<text x="${(i * bw + bw / 2).toFixed(1)}" y="82" fill="var(--muted2)" font-size="11" text-anchor="middle">${last[i][0]}</text>`; });
  if (!last.length) o += `<text x="${(w - 46) / 2}" y="44" fill="var(--muted)" font-size="12" text-anchor="middle">No layers yet this job</text>`;
  svg.setAttribute("viewBox", `0 0 ${w} ${h}`);
  svg.innerHTML = o;
  wbTip(W, w, bw);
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
  $("wtmin").textContent = mn ? mn[1].toFixed(1) + " s" : "–"; $("wtmins").textContent = mn ? "layer " + mn[0] : "no settled wait";
  $("wtmax").textContent = mx ? mx[1].toFixed(1) + " s" : "–"; $("wtmaxs").textContent = mx ? "layer " + mx[0] : "no settled wait";
  $("wtcap").textContent = `${cap} of ${last.length}`; $("wtcaps").textContent = W.max > 0 ? `${W.rpw ? "resin wait" : W.dw ? "max wait" : "slicer wait"} ${W.max.toFixed(1).replace(/\.0$/, "")} s` : "";
}

function waitRender() {
  const W = wait(), H = heat();
  $("dwopen").disabled = !W;
  if (!W) { $("dwbox").hidden = true; if (DW.open) waitOpen(false); return; }
  $("wlgheat").hidden = !W.heat_ok;
  const maxw = W.maxw || 45;
  const en = W.en !== undefined ? W.en : 20, eg = W.egrad !== undefined ? W.egrad : 7, em = W.emin !== undefined ? W.emin : 2, emx = W.emax !== undefined ? W.emax : 25;
  // Force card: the wait in progress (no permanent yellow card alarm; note only while actually waiting on an excluded bottom layer)
  $("dwbox").hidden = !W.dw;
  $("dwbox").classList.remove("nobot"); $("dwcard").classList.remove("nobot");
  $("dwboxnb").hidden = !(W.dw && W.active && W.bottom && !W.db);
  let liveNow = "", liveMax = "", livePct = "0%", liveGrad = "", liveSaved = "";
  if (W.dw) {
    const printing = H ? H.printing : L && L.job.active;
    const curL = printing && W.layer >= 0 ? W.layer : (en > 0 ? en : 0);
    const earlyAct = printing && W.layer >= 0 && isEarlyLayer(W, W.layer);
    const cooling = !!(W.active && W.settled && !W.fixed);
    liveNow = W.active ? (W.fixed ? `Layer ${W.layer}: ${W.bottom ? "bottom layer, " : ""}slicer wait · ${W.el.toFixed(1)} s` :
      cooling ? `Layer ${W.layer}: settled · cooling before UV · ${W.el.toFixed(1)} s` :
      `Layer ${W.layer}: settling… ${W.el.toFixed(1)} s`) : printing ? "On · between waits" : "On · waiting for a print";
    liveMax = W.active ? `max ${W.max.toFixed(0)} s` : "";
    livePct = W.active && W.max > 0 ? Math.min(100, W.el / W.max * 100) + "%" : "0%";
    liveGrad = W.active && !W.fixed
      ? (cooling ? `Settled · waiting for heater off before UV` :
        `Force variation <b>${W.g >= 0 ? (W.g * W.win).toFixed(2) + " g" : "–"}</b> over last ${W.win.toFixed(1)} s · target &lt; ${effGrad(W, W.layer).toFixed(2)} g${earlyAct ? ` (early L1–${en})` : ""}`)
      : `Settled${earlyAct ? ` (early L1–${en})` : ""}: &lt; ${effGrad(W, curL).toFixed(2)} g over ${W.win.toFixed(1)} s · ${effMin(W, curL).toFixed(1)}–${effMax(W, curL).toFixed(0)} s` +
        (!earlyAct && en > 0 ? ` (L1–${en}: &lt; ${eg.toFixed(2)} g, ${em.toFixed(1)}–${emx.toFixed(0)} s)` : "");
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
    $("dwlivebox").hidden = !W.dw;
    if (W.dw) {
      $("dwlivenow").textContent = liveNow;
      $("dwlivemax").textContent = liveMax;
      $("dwlivebar").style.width = livePct;
      $("dwlivegrad").innerHTML = liveGrad;
      $("dwlivesaved").innerHTML = liveSaved;
    }
  }
  if ($("dwnfwarn")) {
    const nfWarn = !!(W.dw && W.nf >= 0 && W.nf >= W.grad * 0.9 && W.nm >= 2);
    $("dwnfwarn").hidden = !nfWarn;
    if (nfWarn) $("dwnfwarn").textContent = `Sensor noise floor (~${W.nf.toFixed(2)} g) is near your ${W.grad.toFixed(2)} g threshold (${W.nm} layers hit max wait) — consider raising Force threshold.`;
  }
  $("dwstate").textContent = W.dw ? "On" : "Off";
  $("dwstate").className = "status" + (W.dw ? " printing" : "");
  const botNote = !W.db ? " · bottom layers excluded" : "";
  const earlyNote = en > 0 ? ` · early L1–${en} (${em.toFixed(1)}–${emx.toFixed(0)} s)` : "";
  $("dwsub").textContent = (W.n ? `${W.n} layers this job · ${W.ns} settled, ${W.nm} reached max` : `< ${W.grad.toFixed(2)} g / ${W.win.toFixed(1)} s · ${W.min.toFixed(1)}–${maxw.toFixed(0)} s`) + earlyNote + botNote;
  $("dwon").checked = !!W.dw;
  $("dwon").disabled = DW.busy;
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
    const gCur = parseDec($("dwg").value), wCur = parseDec($("dww").value);
    $("dwgrate").textContent = Number.isFinite(gCur) && Number.isFinite(wCur) && wCur > 0 ? `· ${(gCur / wCur).toFixed(2)} g/s` : "";
  }
  const earlyOff = !(+$("dwen").value > 0);
  const preExact = dwPresetMatch();
  if (preExact && preExact !== DW.base) { DW.base = preExact; try { localStorage.setItem("sgdwpre", preExact); } catch (e) {} }
  for (const b of document.querySelectorAll("[data-dwpre]")) {
    const k = b.dataset.dwpre;
    b.classList.toggle("on", k === preExact);
    b.classList.toggle("mod", !preExact && k === DW.base);
    b.disabled = DW.busy;
  }
  for (const id of ["dwg", "dww", "dwm", "dwmaxw", "dwen", "dwdb"]) $(id).disabled = DW.busy;
  document.querySelectorAll("#dwset1 .sb, [data-w=dwen]").forEach(b => { b.disabled = DW.busy; });
  $("dwearlygrid").hidden = earlyOff;
  for (const id of ["dweg", "dwem", "dwemax"]) $(id).disabled = DW.busy || earlyOff;
  document.querySelectorAll("#dwearlygrid .sb").forEach(b => { b.disabled = DW.busy || earlyOff; });
  waitBars(W);
  if (DW.sent && (!dirtyW || Date.now() > DW.hold)) DW.sent = null;
  const dirty = DW.sent ? dwSig() !== DW.sent : dirtyW;
  $("dwapply").disabled = DW.busy || !dirty;
  $("dwres").textContent = dirty ? "Changed, not applied" : "Applies from the next layer · saved on the printer";
}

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
$("dwdb").addEventListener("change", waitRender);
for (const b of document.querySelectorAll("[data-dwpre]")) b.addEventListener("click", () => {
  const k = b.dataset.dwpre, p = DW_PRESETS[k]; if (!p) return;
  DW.base = k; try { localStorage.setItem("sgdwpre", k); } catch (e) {}
  $("dwg").value = p.g.toFixed(2); $("dww").value = p.w.toFixed(1); $("dwm").value = p.m.toFixed(1); $("dwmaxw").value = p.mw.toFixed(0);
  $("dwen").value = p.en; $("dweg").value = p.eg.toFixed(2); $("dwem").value = p.em.toFixed(1); $("dwemax").value = p.emx.toFixed(0);
  waitRender();
});
$("dwon").addEventListener("change", async () => {
  const W = wait(); if (!W) return;
  const want = $("dwon").checked;
  DW.busy = true; waitRender();
  try {
    await cmd(waitLine(want, W.wh, W.grad, W.win, W.min, W.db, W.wt, W.maxw || 45));
    toast(want ? `Dynamic wait on (< ${W.grad.toFixed(2)} g / ${W.win.toFixed(1)} s, ${W.min.toFixed(1)}–${(W.maxw || 45).toFixed(0)} s)` : "Dynamic wait off (slicer default)");
  } catch (e) {
    $("dwon").checked = !want;
    toast("Dynamic wait: " + e.message, true);
  } finally {
    DW.busy = false; waitRender();
  }
});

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
    await cmd(waitLine(W.dw, W.wh, g, w, m, db, W.wt, mw));
    await cmd(`waitearly ${en} ${eg.toFixed(2)} ${em.toFixed(1)} ${emx.toFixed(1)}`);
    DW.sent = dwSig(); DW.hold = Date.now() + 6000;
    toast(`Dynamic wait saved: < ${g.toFixed(2)} g / ${w.toFixed(1)} s (${m.toFixed(1)}–${mw.toFixed(0)} s)` + (en > 0 ? ` · early L1–${en}: ${em.toFixed(1)}–${emx.toFixed(0)} s` : ""));
  } catch (e) { toast("Dynamic wait: " + e.message, true); }
  DW.busy = false; waitRender();
});

