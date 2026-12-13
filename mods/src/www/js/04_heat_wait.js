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
  $("hpre").parentElement.title = $("hpre").disabled ? "Pre-heat is not possible while printing" : "";
  $("hwarn").hidden = !(+$("htpre").value > PRE_WARN);
  for (const p of document.querySelectorAll("#heatcard .presets")) {
    const v = +$(p.dataset.t).value;
    for (const b of p.children) b.classList.toggle("on", +b.textContent === v);
  }
  // Wait & heat: needs heating during print (draft) and the heater; with or without the dynamic wait
  const W = wait(), why = !W ? "Not available (logger not running, or unknown app version)" :
    !$("hhp").checked ? "Needs Heating during print on" : !W.heat_ok ? "Heating control is not available" : "";
  $("hwait").disabled = !!why;
  $("hwait").parentElement.title = why;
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

// ---------- dynamic wait after retract (sgwait.c, Variant B: "wait ..." + "waitearly N EGRAD EMIN EMAX") ----------
const DW = {open: false, busy: false, hov: null};
const waitLine = (dw, wh, g, w, m, db, wt, maxw) => {
  const mw = maxw !== undefined ? maxw : (wait() && wait().maxw) || 45;
  return `wait ${dw ? 1 : 0} ${wh ? 1 : 0} ${(+g).toFixed(2)} ${(+w).toFixed(1)} ${(+m).toFixed(1)} ${db ? 1 : 0} ${wt ? 1 : 0} ${(+mw).toFixed(1)}`;
};
const isEarlyLayer = (W, layer0) => (W.en || 0) > 0 && (layer0 | 0) + 1 <= W.en;
const effGrad = (W, layer0) => isEarlyLayer(W, layer0) ? (W.egrad || 6) : W.grad;
const effWin = W => W.win;
const effMin = (W, layer0) => isEarlyLayer(W, layer0) ? (W.emin || 2) : W.min;
const effMax = (W, layer0) => isEarlyLayer(W, layer0) ? (W.emax || 20) : (W.maxw || 45);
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
    $("dweg").value = (W.egrad !== undefined ? W.egrad : 6).toFixed(2);
    $("dwem").value = (W.emin !== undefined ? W.emin : 2).toFixed(1);
    $("dwemax").value = (W.emax !== undefined ? W.emax : 20).toFixed(0);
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
  const last = W.last || [], mx = Math.max(W.max || 0, ...last.map(x => x[1]), 1), n = 30, bw = (w - 46) / n;
  let o = `<line x1="0" y1="${top}" x2="${w - 46}" y2="${top}" stroke="var(--cyellow)" stroke-opacity=".5" stroke-dasharray="4 4"/>` +
    `<text x="${w - 40}" y="${top + 4}" fill="var(--cyellow)" font-size="11">${mx.toFixed(0)} s</text>` +
    `<line x1="0" y1="${base + .5}" x2="${w - 46}" y2="${base + .5}" stroke="var(--axis)"/>`;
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
  const en = W.en !== undefined ? W.en : 20, eg = W.egrad !== undefined ? W.egrad : 6, em = W.emin !== undefined ? W.emin : 2, emx = W.emax !== undefined ? W.emax : 20;
  // Force card: the wait in progress (no permanent yellow card alarm; note only while actually waiting on an excluded bottom layer)
  $("dwbox").hidden = !W.dw;
  $("dwbox").classList.remove("nobot"); $("dwcard").classList.remove("nobot");
  $("dwboxnb").hidden = !(W.dw && W.active && W.bottom && !W.db);
  if (W.dw) {
    const printing = H ? H.printing : L && L.job.active;
    const curL = printing && W.layer >= 0 ? W.layer : (en > 0 ? en : 0);
    const earlyAct = printing && W.layer >= 0 && isEarlyLayer(W, W.layer);
    $("dwnow").textContent = W.active ? (W.fixed ? `Layer ${W.layer}: ${W.bottom ? "bottom layer, " : ""}slicer wait · ${W.el.toFixed(1)} s` :
      `Layer ${W.layer}: settling… ${W.el.toFixed(1)} s`) : printing ? "On · between waits" : "On · waiting for a print";
    $("dwmax").textContent = W.active ? `max ${W.max.toFixed(0)} s` : "";
    $("dwbar").style.width = W.active && W.max > 0 ? Math.min(100, W.el / W.max * 100) + "%" : "0%";
    $("dwgrad").innerHTML = W.active && !W.fixed
      ? `Force variation <b>${W.g >= 0 ? (W.g * W.win).toFixed(2) + " g" : "–"}</b> over last ${W.win.toFixed(1)} s · target &lt; ${effGrad(W, W.layer).toFixed(2)} g${earlyAct ? ` (early L1–${en})` : ""}`
      : `Settled${earlyAct ? ` (early L1–${en})` : ""}: &lt; ${effGrad(W, curL).toFixed(2)} g over ${W.win.toFixed(1)} s · ${effMin(W, curL).toFixed(1)}–${effMax(W, curL).toFixed(0)} s` +
        (!earlyAct && en > 0 ? ` (L1–${en}: &lt; ${eg.toFixed(2)} g, ${em.toFixed(1)}–${emx.toFixed(0)} s)` : "");
    $("dwsaved").innerHTML = W.n && W.saved > 0 ? `Saved this job <b class="ok-txt">${fmtS(W.saved)}</b>` : "";
  }
  if (!DW.open) return;
  $("dwstate").textContent = W.dw ? "On" : "Off";
  $("dwstate").className = "status" + (W.dw ? " printing" : "");
  const botNote = !W.db ? " · bottom layers excluded" : "";
  const earlyNote = en > 0 ? ` · early L1–${en} (${em.toFixed(1)}–${emx.toFixed(0)} s)` : "";
  $("dwsub").textContent = (W.n ? `${W.n} layers this job · ${W.ns} settled, ${W.nm} reached max` : `< ${W.grad.toFixed(2)} g / ${W.win.toFixed(1)} s · ${W.min.toFixed(1)}–${maxw.toFixed(0)} s`) + earlyNote + botNote;
  $("dwon").checked = !!W.dw;
  $("dwon").disabled = DW.busy;
  $("dwbotn").textContent = W.botf ? `· this print: ${W.botn} layers` : `· first ${W.botn} layers`;
  const dirtyW = Math.abs((+$("dwg").value) - W.grad) > 0.004 || Math.abs((+$("dww").value) - W.win) > 0.049 ||
    Math.abs((+$("dwm").value) - W.min) > 0.049 || Math.abs((+$("dwmaxw").value || 45) - maxw) > 0.49 ||
    Math.round(+$("dwen").value || 0) !== en || Math.abs((+$("dweg").value) - eg) > 0.004 ||
    Math.abs((+$("dwem").value) - em) > 0.049 || Math.abs((+$("dwemax").value || 20) - emx) > 0.49 ||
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
  const earlyOff = !(+$("dwen").value > 0);
  for (const id of ["dwg", "dww", "dwm", "dwmaxw", "dwen", "dwdb"]) $(id).disabled = DW.busy;
  document.querySelectorAll("#dwset1 .sb, [data-w=dwen]").forEach(b => { b.disabled = DW.busy; });
  $("dwearlygrid").style.opacity = earlyOff ? ".45" : "";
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
  const g = clampW("dwg", parseDec($("dwg").value) || 2.5);
  const w = clampW("dww", parseDec($("dww").value) || 1.0);
  let m = clampW("dwm", parseDec($("dwm").value) || 1.0);
  let mw = clampW("dwmaxw", parseDec($("dwmaxw").value) || 45);
  if (mw < m + 0.5) mw = Math.min(300, Math.ceil(m + 1));
  const enRaw = parseDec($("dwen").value);
  const en = clampW("dwen", Number.isFinite(enRaw) ? enRaw : 20);
  const eg = clampW("dweg", parseDec($("dweg").value) || 6.0);
  let em = clampW("dwem", parseDec($("dwem").value) || 2.0);
  let emx = clampW("dwemax", parseDec($("dwemax").value) || 20);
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

// ---------- settings: save / restore saved / restore defaults (sgwait.c "settings ...") ----------
const SET_DEF = {dw: 0, wh: 0, grad: 2.5, win: 1, min: 1, maxw: 45, we: [20, 6, 2, 20], db: 1, wt: 0, auto: 1, hp: 1, tpre: 30, tprint: 40,
  slow: [18, 18, 18, 18, 0, 0], ui: [50, 200],
  gs: [1, 1, 0], ov: 0, beep: 0, zo: 0, tcs: 0, sen: 1, jl: 1, dl: [0, 2000],
  fan: [0, 60, 60, 32, 42, 45, 0], peel: [0, 45, 140, 30, 12, 35, 0, 1]};
// tilt [N, A..Y] in one line: release angle stage1/stage2 | after N, return the same (one stage: the speed)
const fmtTilt = t => { const rel = (a, s1, s2) => a > 0 ? `${a}° ${s1}/${s2}` : `${s2}`, ret = (a, s1, s2) => a > 0 ? `${a}° ${s1}/${s2}` : `${s1}`;
  return `N ${t[0]} · release ${rel(t[6], t[3], t[4])} | ${rel(t[12], t[9], t[10])} · return ${ret(t[5], t[1], t[2])} | ${ret(t[11], t[7], t[8])}`; };
const onoff = v => v ? "on" : "off";
function setRows(x) {
  const mwTxt = x.maxw !== undefined ? `–${(+x.maxw).toFixed(0)} s` : "";
  const weTxt = x.we ? (x.we[0] > 0 ? ` · early L1–${x.we[0]} (< ${(+x.we[1]).toFixed(2)} g, ${(+x.we[2]).toFixed(1)}–${(+x.we[3]).toFixed(0)} s)` : " · early off") : "";
  return [["Dynamic wait", `${onoff(x.dw)} · ${x.db ? "bottom layers too" : "not on bottom layers"} · < ${(+x.grad).toFixed(2)} g over ${(+x.win).toFixed(1)} s · ${(+x.min).toFixed(1)}${mwTxt || " s min"}${weTxt}`],
    ["Wait & heat", onoff(x.wh)], ["Tare (in the wait)", onoff(x.wt)], ["Auto-tare when idle", onoff(x.auto)],
    ["Heating", x.hp === 0 || x.hp === 1 ? `pre-heat ${x.tpre} °C · during print ${onoff(x.hp)} ${x.tprint} °C` : "not available"]]
    .concat(x.tilt ? [["Tilt", fmtTilt(x.tilt)]] : [])
    .concat(x.slow ? [["Slow set", fmtSlow(x.slow)]] : [])
    .concat(x.ui ? [["UI loop sleep", `${x.ui[0]} ms idle · ${x.ui[1]} ms printing`]] : [])
    .concat(x.gs ? [["Gauge sync", `${onoff(x.gs[0])} · auto search ${onoff(x.gs[1])} · offset ${x.gs[2]} ms`]] : [])
    .concat(x.beep !== undefined && x.beep !== null ? [["Slow-layer beep", onoff(x.beep)]] : [])
    .concat(x.zo !== undefined && x.zo !== null ? [["Plate move", onoff(x.zo)]] : [])
    .concat(x.tcs !== undefined && x.tcs !== null ? [["Custom tilt speeds", onoff(x.tcs)]] : [])
    .concat(x.sen !== undefined && x.sen !== null ? [["Slow layers", onoff(x.sen)]] : [])
    .concat(x.jl !== undefined && x.jl !== null ? [["Job logging", onoff(x.jl)]] : [])
    .concat(x.dl ? [["Dynamic lift", `${onoff(x.dl[0])} · max ${x.dl[1]} g`]] : [])
    .concat(x.fan ? [["Cooling Fan", `${onoff(x.fan[0])} · ${x.fan[1]} %`]] : [])
    .concat(x.peel ? [["Dynamic Tilt", `${onoff(x.peel[0])} · N ${x.peel[3]}L · min ${x.peel[1]}° · follow +${(+x.peel[4]).toFixed(0)}° · reb ${(+x.peel[5]).toFixed(0)}% · gate ${onoff(x.peel[7])}`]] : []);
}
function setNow() {
  const W = wait(), H = heat();
  const U = L.sys && L.sys.ui;
  return W && {...W, auto: L.auto.on, hp: H ? H.hp : 9, tpre: H ? H.tpre : 0, tprint: H ? H.tprint : 0, tilt: tiltNow(),
    we: W.en !== undefined ? [W.en, W.egrad, W.emin, W.emax] : null,
    slow: L.slow ? L.slow.set : null, ui: U && U.ok ? [U.idle, U.print] : null,
    gs: L.gsync ? [L.gsync.on, L.gsync.auto, L.gsync.off] : null, beep: L.slow && L.slow.beep !== undefined ? L.slow.beep : null,
    zo: H && H.zopt !== undefined ? H.zopt : null, tcs: L.tilt && L.tilt.cust !== undefined ? L.tilt.cust : null, sen: L.slow ? L.slow.en : null, jl: L.job ? L.job.log : null,
    dl: L.dl ? [L.dl.on, L.dl.lim] : null,
    fan: L.fan && L.fan.ok ? [L.fan.en, L.fan.speed, L.fan.speed, 32, 42, 45, 0] : null,
    peel: L.peel && L.peel.ok ? [L.peel.on, L.peel.min, 140, L.peel.bl, L.peel.win, L.peel.grad, 0, L.peel.vis ? 1 : 0] : null};
}
const setList = x => "<ul>" + setRows(x).map(r => `<li>${r[0]}: <b>${r[1]}</b></li>`).join("") + "</ul>";

function setRender() {
  const W = wait(), now = setNow();
  if (W && W.pf) return profRender();
  $("plist").hidden = true; $("sumhead").hidden = true; $("setsave").textContent = "Save settings"; $("setrestore").textContent = "Restore saved";
  for (const id of ["setsave", "setrestore", "setdef"]) $(id).disabled = !W;
  if (!W) { $("setinfo").textContent = "Not available (logger not running, or unknown app version)"; $("setsum").innerHTML = ""; return; }
  $("setinfo").innerHTML = W.snap ? `Saved on the printer: <b>${new Date(W.snap.t * 1000).toLocaleString([], {hour12: false, timeZone: "UTC"})}</b>` : "No settings saved on the printer yet";
  $("setrestore").disabled = !W.snap;
  const html = setRows(now).map(r => `<span>${r[0]}</span><b>${r[1]}</b>`).join("") +
    `<span>Force calibration k</span><b class="off">${L.k} · not included</b>`;
  if ($("setsum").innerHTML !== html) $("setsum").innerHTML = html;
}

async function setDo(what, title, body, ok, danger, done) {
  if (!await ask({title, body, ok, danger})) return;
  try { await cmd("settings " + what); toast(done); } catch (e) { toast("Settings: " + e.message, true); }
}
// fully collapsible cards (Dynamic wait, Dynamic lift, Tilt speed, Files): a Hide / Show button in the header folds everything below it, like the Settings card
for (const id of ["dwcard", "tiltcard", "filescard", "devcard", "forcecard"]) {
  const card = $(id), host = card.querySelector(".hbtns, .fbtns"); if (!host) continue;
  const b = document.createElement("button"); b.type = "button"; b.className = "foldbtn"; b.textContent = "Hide";
  b.setAttribute("aria-expanded", "true"); b.setAttribute("aria-controls", id);
  b.addEventListener("click", () => { const f = card.classList.toggle("folded"); b.textContent = f ? "Show" : "Hide"; b.setAttribute("aria-expanded", f ? "false" : "true"); });
  host.insertBefore(b, host.firstChild);
}
$("setopen").addEventListener("click", () => {          // collapsed by default, opened by the user only
  const open = $("setbody").hidden;
  $("setbody").hidden = !open;
  $("setopen").setAttribute("aria-expanded", open ? "true" : "false");
  $("setopen").textContent = open ? "Hide" : "Show";
});
$("setsave").addEventListener("click", () => {
  if (pfOn()) return profSaveAs();
  const W = wait();
  setDo("save", "Save settings?", "Saves these settings on the printer:" + setList(setNow()) +
    (W.snap ? `<p class="sub">Replaces the settings saved on ${new Date(W.snap.t * 1000).toLocaleString([], {hour12: false, timeZone: "UTC"})}.</p>` : ""),
    "Save settings", false, "Settings saved on the printer");
});
$("setrestore").addEventListener("click", () => {
  if (pfOn()) return profRestore();
  const W = wait(); if (!W.snap) return;
  setDo("restore", "Restore saved settings?", `This sets on the printer (saved ${new Date(W.snap.t * 1000).toLocaleString([], {hour12: false, timeZone: "UTC"})}):` +
    setList(W.snap) + `<p class="sub">The force calibration (k) is kept. Pre-heat now is not changed.</p>`,
    "Restore saved", false, "Saved settings restored");
});
$("setdef").addEventListener("click", () => {
  setDo("defaults", "Restore default settings?", "This sets on the printer:" + setList(SET_DEF) +
    `<p class="sub">The force calibration (k) and your saved settings are kept. Pre-heat now is not changed.</p>`,
    "Restore defaults", true, "Default settings restored");
});

// ---------- printer password: the root password; sgwebd asks for it on critical actions (take_auth / auth_check) ----------
const pwBox = (id, label, auto) => `<label class="sub" for="${id}" style="display: block; margin-top: 8px">${label}</label><input id="${id}" class="dfield" type="password" maxlength="64" autocomplete="${auto}" spellcheck="false">`;
const withAuth = (payload, pw) => payload + "\nauth:" + pw;             // a protected request body = payload + last line "auth:<password>"
const pwTake = id => { const v = $(id).value; $(id).value = ""; return v; };   // read once, then clear the field
const pwEnter = ids => ids.forEach(id => $(id).addEventListener("keydown", e => { if (e.key === "Enter") { e.preventDefault(); $("dok").click(); } }));   // Enter would press the first button = Cancel

$("pwchange").addEventListener("click", async () => {
  if ($("accdlg").open) $("accdlg").close();
  if (!AUTH.in && !await loginAsk()) return;
  if (!await ask({title: "Change printer password", ok: "Change password",
      body: `<div id="pwq"><div style="display: flex; justify-content: flex-end"><button class="qbtn" type="button" data-q="pwq" aria-expanded="false" aria-label="Show or hide the explanation" title="Explanation">?</button></div>
        <div class="sub qnote" hidden>The printer password is the telnet root password. It is asked before critical actions and kept on the printer as a hash. A change ends all logins. A firmware flash sets it back to the one of the flashed image.</div></div>` +
        pwBox("pwold", "Current password", "current-password") + pwBox("pwnew", "New password", "new-password") + pwBox("pwnew2", "New password again", "new-password") +
        `<div class="sub" style="margin-top: 6px">1 to 64 characters.</div><div class="derr" data-err></div>`,
      init: () => { $("pwold").focus(); pwEnter(["pwold", "pwnew", "pwnew2"]); },
      check: () => { const n = $("pwnew").value;
        return !$("pwold").value ? "Enter the current password" : !n || n.length > 64 ? "The new password needs 1 to 64 characters" :
          n !== $("pwnew2").value ? "The two new passwords differ" : ""; }})) { ["pwold", "pwnew", "pwnew2"].forEach(pwTake); return; }
  const old = pwTake("pwold"), nw = pwTake("pwnew"); pwTake("pwnew2");
  try { const j = await helper("/api/password", withAuth(nw, old)); if (j.loggedout) authOut(); toast("Printer password changed; log in again"); }
  catch (e) { toast("Password: " + e.message, true); }
});

$("stockrestore").addEventListener("click", async () => {
  if (!AUTH.in && !await loginAsk()) return;
  const b = $("stockrestore"), info = $("stockinfo");
  b.disabled = true; info.textContent = "Checking the stock image and printer state…";
  try {
    const r = await fetch(HELPER + "/api/stock/check", {cache: "no-store"});
    const j = await r.json();
    if (!r.ok || !j.ok) throw new Error(j.error || "stock image check failed");
    info.textContent = `Stock ${j.version} verified (${j.md5}). No USB or internet needed.`;
    const flexOn = L && L.flex && L.flex.st === 1;
    if (!await ask({title: "Return to stock firmware?", danger: true, ok: "Install stock and restart",
      body: `The verified <b>${esc(j.version)}</b> stock image will replace this modified firmware. The printer will restart and flash it from its internal storage. The dashboard and its features will be removed. Saved machine settings and print files stay on their separate storage partitions.` +
        `<p style="color:var(--warn)"><b>Do not switch the printer off while the update bar is on its screen</b> (several minutes). The stock image also rewrites the boot loader; a power loss during that write cannot be repaired without opening the printer.</p>` +
        `<p style="color:var(--warn)"><b>Manually restart printer after reboot.</b> When the automatic reboot finishes, turn the printer off and back on with its physical power switch. A soft reboot can cause a self-check error.</p>` +
        (flexOn ? `<p style="color:var(--warn)"><b>Flex Plate compensation is on.</b> Its Z settings will stay in the machine settings file after stock firmware returns. Keep the flex plate mounted until those values are reset for a standard plate.</p>` : "") +
        pwBox("dpw", "Printer password", "current-password") + `<div class="derr" data-err></div>`,
      init: () => pwEnter(["dpw"]),
      check: () => $("dpw").value ? "" : "Enter the printer password",
      checks: ["The printer is idle", "I want to remove the modified firmware", "I will not switch the printer off during the update", "Manually restart printer after reboot"].concat(flexOn ? ["I will keep the flex plate mounted until its Z settings are reset"] : [])})) { pwTake("dpw"); return; }
    const pw = pwTake("dpw");
    await helper("/api/stock/restore", withAuth("RESTORE STOCK " + j.version, pw));
    info.textContent = "Stock update armed. The printer is restarting…";
    toast("Stock update armed; printer restarting");
  } catch (e) { info.textContent = "Return to stock unavailable: " + e.message; toast(info.textContent, true); }
  finally { b.disabled = false; }
});

// ---------- WebGUI CFW updater (cfw_update_*.tar.gz -> sgwebd /api/cfw/*) ----------
function bufToB64(ab) {
  const bytes = new Uint8Array(ab);
  let bin = "";
  for (let i = 0; i < bytes.length; i += 0x8000)
    bin += String.fromCharCode.apply(null, bytes.subarray(i, i + 0x8000));
  return btoa(bin);
}
async function cfwLoadInfo() {
  try {
    const r = await fetch(HELPER + "/api/cfw/info", {cache: "no-store"});
    const j = await r.json();
    if (r.ok && j.ok && j.target) {
      $("cfwinfo").textContent = `Target: ${j.target} (${j.stock_version}, board ${j.board}). Upload cfw_update_${j.target}.tar.gz — checks target, board & MD5s; keeps your password and settings.`;
    }
  } catch (e) {}
}
$("cfwup").addEventListener("click", async () => {
  if (!AUTH.in && !await loginAsk()) return;
  $("cfwfile").value = "";
  $("cfwfile").click();
});
$("cfwfile").addEventListener("change", async () => {
  const f = $("cfwfile").files && $("cfwfile").files[0];
  $("cfwfile").value = "";
  if (!f) return;
  const b = $("cfwup"), info = $("cfwinfo");
  if (/\.bin$/i.test(f.name)) {
    toast("Pick cfw_update_*.tar.gz for WebGUI updates (full ChituUpgrade.bin images are flashed via USB)", true);
    return;
  }
  if (f.size > 3 * 1024 * 1024) {
    toast("Update package too large (max 3 MB; select cfw_update_*.tar.gz)", true);
    return;
  }
  b.disabled = true;
  info.textContent = `Uploading & verifying ${f.name} (${(f.size / 1024).toFixed(0)} KB)…`;
  let staged = false;
  try {
    const b64 = bufToB64(await f.arrayBuffer());
    const st = await helper("/api/cfw/stage", b64);
    staged = true;
    info.textContent = `Verified ${st.build} for ${st.target} (${st.changed} of ${st.total} files changed).`;
    const fileList = st.files && st.files.length
      ? `<div class="sub" style="margin-top:8px;max-height:110px;overflow:auto;font-family:monospace">${st.files.map(esc).join("<br>")}</div>`
      : `<p class="sub">All ${st.total} files already match what is installed on the printer.</p>`;
    const warnPc = st.need_power_cycle
      ? `<p style="color:var(--warn)"><b>Power cycle required after update.</b> Native components (<code>libsgtap.so</code> / boot scripts) will be updated — switch the printer off and back on with its physical power switch after installing.</p>`
      : st.need_sgwebd_restart
      ? `<p class="sub">The helper service (<code>sgwebd</code>) will restart automatically (~10 s) after installing.</p>`
      : `<p class="sub">Only web dashboard files changed — takes effect right away after reloading the page.</p>`;
    if (!await ask({title: "Install CFW update?", ok: st.changed ? "Install update" : "Re-verify & finish",
      body: `<b>Target verified:</b> ${esc(st.label)} (<code>${esc(st.target)}</code> · <code>${esc(st.board)}</code> · ${esc(st.stock_version)})<br>` +
        `<b>Build:</b> <code>${esc(st.build)}</code>${st.date ? ` · ${esc(st.date)}` : ""}<br>` +
        `<b>Files to update:</b> ${st.changed} / ${st.total} (MD5 verified · password &amp; settings kept · automatic backup created)` +
        fileList + warnPc +
        pwBox("dpw", "Printer password", "current-password") + `<div class="derr" data-err></div>`,
      init: () => pwEnter(["dpw"]),
      check: () => $("dpw").value ? "" : "Enter the printer password"})) {
      pwTake("dpw");
      try { await helper("/api/cfw/clear", ""); } catch (e) {}
      cfwLoadInfo();
      return;
    }
    const pw = pwTake("dpw");
    info.textContent = `Installing ${st.build}…`;
    const res = await helper("/api/cfw/apply", withAuth("APPLY CFW " + st.build, pw));
    staged = false;
    if (res.need_power_cycle) {
      info.textContent = `Updated to ${res.build} (${res.applied} files; backup ${res.backup}). Switch the printer OFF and back ON now.`;
      toast("CFW updated — perform a full physical power cycle now!");
      await ask({title: "CFW update successful", ok: "OK", cancel: false,
        body: `<b>Installed build:</b> <code>${esc(res.build)}</code><br>` +
          `<b>Files updated:</b> ${res.applied} · <b>Backup:</b> <code>${esc(res.backup || "saved")}</code>` +
          `<p style="color:var(--warn)"><b>Power cycle required:</b> switch the printer OFF and back ON using its physical power switch so the updated native components load cleanly.</p>`});
    } else if (res.need_sgwebd_restart) {
      info.textContent = `Updated to ${res.build} (${res.applied} files). Helper restarting (~10 s)…`;
      toast("CFW updated — helper restarting (~10 s)");
      await ask({title: "CFW update successful", ok: "Reload dashboard", cancel: false,
        body: `<b>Installed build:</b> <code>${esc(res.build)}</code><br>` +
          `<b>Files updated:</b> ${res.applied} · <b>Backup:</b> <code>${esc(res.backup || "saved")}</code>` +
          `<p class="sub">The helper service (<code>sgwebd</code>) is restarting (~10 s). Wait a few seconds, then click <b>Reload dashboard</b>.</p>`});
      location.reload();
    } else {
      info.textContent = `Updated to ${res.build} (${res.applied} files; backup ${res.backup}).`;
      toast("CFW updated successfully");
      await ask({title: "CFW update successful", ok: "Reload dashboard", cancel: false,
        body: `<b>Installed build:</b> <code>${esc(res.build)}</code><br>` +
          `<b>Files updated:</b> ${res.applied} · <b>Backup:</b> <code>${esc(res.backup || "saved")}</code>` +
          `<p class="sub">No printer restart is needed. Click <b>Reload dashboard</b> to load the updated interface.</p>`});
      location.reload();
    }
  } catch (e) {
    if (staged) { try { await helper("/api/cfw/clear", ""); } catch (e2) {} }
    info.textContent = "CFW update failed: " + e.message;
    toast("CFW update: " + e.message, true);
  } finally { b.disabled = false; }
});

// ---------- Developer: Telnet (port 23) opt-in toggle ----------
const TEL = {busy: false, avail: false, on: false};
async function telnetPoll() {
  if (TEL.busy) return;
  try {
    const r = await fetch(HELPER + "/api/telnet", {cache: "no-store"});
    if (!r.ok) { $("telsw").disabled = true; return; }
    const j = await r.json();
    TEL.avail = true; TEL.on = !!j.on;
    const sw = $("telsw");
    sw.disabled = false;
    if (document.activeElement !== sw) sw.checked = TEL.on;
    $("telsub").textContent = TEL.on
      ? (j.boot ? "Running on port 23 (enabled at boot · uses the printer password)" : "Running on port 23 (this boot only)")
      : "Off (default · root shell over LAN on port 23)";
  } catch (e) { $("telsw").disabled = true; }
}
$("telsw").addEventListener("click", async e => {
  e.preventDefault();
  if (TEL.busy || !TEL.avail) return;
  if (!AUTH.in && !await loginAsk()) return;
  const want = TEL.on ? 0 : 1;
  TEL.busy = true; $("telsw").disabled = true;
  try {
    const j = await helper("/api/telnet", String(want));
    TEL.on = !!j.on;
    $("telsw").checked = TEL.on;
    $("telsub").textContent = TEL.on
      ? "Running on port 23 (enabled at boot · uses the printer password)"
      : "Off (default · root shell over LAN on port 23)";
    toast(TEL.on ? "Telnet enabled on port 23" : "Telnet disabled");
  } catch (err) { toast("Telnet: " + err.message, true); }
  finally { TEL.busy = false; $("telsw").disabled = false; }
});

// ---------- settings profiles ----------
// Standard = the single snapshot sglog/SETTINGS (live.json wait.snap), the others sglog/profiles/<name>.txt (same one-line format,
// parsed here only to show / compare the values; the printer applies them: "settings restore NAME"). A print file remembers its
// profile in sglog/fileprofile/<stem>.txt (sgwebd /api/fprof). Needs wait.pf = 1 (library with named profiles), else the old buttons.
const STD = "Standard", PRDIR = SGLOG + "profiles/", FPDIR = SGLOG + "fileprofile/";
const PF = {list: [], links: {}, sel: STD};
const pfOn = () => { const W = wait(); return !!(W && W.pf); };
function snapParse(text) {                               // the order of sgwait.c load_snap; null = not a valid snapshot
  const v = text.trim().split(/\s+/).map(Number), n = v.length;
  if (![12, 25, 33, 38, 42, 47, 48, 63, 68, 69].includes(n) || v.some(x => !isFinite(x))) return null;
  const x = {dw: v[0], wh: v[1], grad: v[2], win: v[3], min: v[4], db: v[5], wt: v[6], auto: v[7], hp: v[8], tpre: v[9], tprint: v[10], t: v[11]};
  if (n >= 25) x.tilt = v.slice(12, 25);
  if (n >= 33) { x.slow = v.slice(25, 31); x.ui = [v[31], v[32]]; }
  if (n >= 38) { x.gs = [v[33], v[34], v[35]]; x.ov = v[36]; x.beep = v[37]; }
  if (n >= 42) { x.zo = v[38]; x.t2 = v[39]; x.sen = v[40]; x.jl = v[41]; }
  if (n >= 47) x.dl = v.slice(42, 47);
  if (n >= 48) x.tcs = v[47];
  if (n >= 63) { x.fan = v.slice(48, 55); x.peel = v.slice(55, 63); }
  if (n === 68) x.w2 = v.slice(63, 68);
  if (n === 69) { if (v[68] !== 1) return null; x.maxw = v[63]; x.we = v.slice(64, 68); }
  return x;
}
const profAll = () => { const W = wait(); return (W && W.snap ? [{name: STD, snap: W.snap}] : []).concat(PF.list); };
const profCmd = (verb, name) => `settings ${verb}` + (name === STD ? "" : " " + name);
const profUsed = name => files.filter(f => PF.links[stemOf(f.name)] === name).length;
const fmtSaved = t => new Date(t * 1000).toLocaleString([], {hour12: false, timeZone: "UTC"});
async function loadProfiles() {
  const list = [], links = {};
  const readDir = async (dir, fn) => {
    let items = []; try { items = await listDir(dir); } catch (e) { return; }        // the folder does not exist before the first save
    for (const f of items) {
      if (f.size < 0 || !/\.txt$/i.test(f.name)) continue;
      try {
        const r = await fetch(dir + encodeURIComponent(f.name) + "?m=" + f.mtime, {cache: "no-store"});
        if (r.ok) fn(f.name.slice(0, -4), await r.text());
      } catch (e) {}
    }
  };
  await readDir(PRDIR, (name, text) => { const snap = snapParse(text); if (snap) list.push({name, snap}); });
  await readDir(FPDIR, (stem, text) => { links[stem] = text.trim(); });
  PF.list = list.sort((a, b) => a.name.localeCompare(b.name)); PF.links = links;
  setRender(); renderFiles();
}
const SAVE_ICON = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M5 4h11l3 3v13H5zM8 4v5h7V4M8 20v-6h8v6"/></svg>';
function profRender() {
  const W = wait(), all = profAll();
  for (const id of ["setsave", "setdef"]) $(id).disabled = !W;
  $("setsave").textContent = "Save as…"; $("setrestore").textContent = "Restore selected";
  if (!all.some(p => p.name === PF.sel)) PF.sel = all.length ? all[0].name : null;
  $("setrestore").disabled = !PF.sel;
  $("setinfo").textContent = all.length ? `${all.length} profile${all.length === 1 ? "" : "s"} saved on the printer · Restore uses the one you select` : "No settings saved on the printer yet";
  $("plist").hidden = !all.length;
  const html = all.map(p => {
    const u = profUsed(p.name), sel = p.name === PF.sel;
    return `<li class="${sel ? "sel" : ""}" data-p="${esc(p.name)}"><input type="radio" name="prof" ${sel ? "checked" : ""} aria-label="Select profile ${esc(p.name)}">
      <div style="min-width: 0"><div class="fn">${esc(p.name)}</div><div class="sub">Saved ${fmtSaved(p.snap.t)} · ${u ? "used by " + u + " file" + (u === 1 ? "" : "s") : "not used"}</div></div>
      <div class="fa"><button class="ib" data-pa="over" title="Overwrite with the current settings" aria-label="Overwrite ${esc(p.name)} with the current settings">${SAVE_ICON}</button>` +
      (p.name === STD ? "" : `<button class="ib del" data-pa="del" title="Delete this profile" aria-label="Delete profile ${esc(p.name)}">${ICON.del}</button>`) + `</div></li>`;
  }).join("");
  if ($("plist").innerHTML !== html) $("plist").innerHTML = html;
  const sp = all.find(p => p.name === PF.sel);
  $("sumhead").hidden = !sp; if (sp) $("sumhead").textContent = sp.name + " · values";
  const rows = (sp ? setRows(sp.snap) : []).map(r => `<span>${r[0]}</span><b>${r[1]}</b>`).join("") +
    `<span>Force calibration k</span><b class="off">${L.k} · not included</b>`;
  if ($("setsum").innerHTML !== rows) $("setsum").innerHTML = rows;
}
function setDiff(snap) {                                 // [label, now, in the profile] of the rows that differ
  const now = new Map(setRows(setNow()).map(r => [r[0], r[1]]));
  return setRows(snap).filter(r => now.has(r[0]) && now.get(r[0]) !== r[1]).map(r => [r[0], now.get(r[0]), r[1]]);
}
const diffHtml = snap => { const d = setDiff(snap);
  return d.length ? `<div class="sub" style="margin-top: 10px">These settings change (${d.length}):</div><div class="chg">` +
      d.map(r => `<span>${r[0]}</span><b>${esc(r[1])} <i>→</i> ${esc(r[2])}</b>`).join("") + `</div>` : `<div class="sub" style="margin-top: 10px">No setting changes.</div>`; };
const PNAME = /^[A-Za-z0-9_.-]([A-Za-z0-9 _.-]{0,30}[A-Za-z0-9_.-])?$/;
$("plist").addEventListener("click", async e => {
  const li = e.target.closest("li[data-p]"); if (!li) return;
  const name = li.dataset.p, b = e.target.closest("button[data-pa]");
  if (!b) { PF.sel = name; return profRender(); }
  if (b.dataset.pa === "over") {
    if (!await ask({title: `Overwrite “${name}”?`, body: "Replaces the profile with the settings now on the printer:" + setList(setNow()), ok: "Overwrite"})) return;
    try { await cmd(profCmd("save", name)); toast(`Profile ${name} saved`); } catch (err) { toast("Profile: " + err.message, true); }
  } else {
    if (!await ask({title: `Delete “${name}”?`, body: `The profile is removed from the printer. ${profUsed(name) ? "The files that use it fall back to “Keep the settings as they are now”." : ""}`, ok: "Delete", danger: true})) return;
    try { await helper("/api/profdel", name); toast(`Profile ${name} deleted`); } catch (err) { toast("Profile: " + err.message, true); }
  }
  loadProfiles();
});
async function profSaveAs() {
  const exists = n => profAll().find(p => p.name.toLowerCase() === n.toLowerCase());
  if (!await ask({title: "Save settings as…", ok: "Save profile",
      body: `<label class="sub" for="pfname">Profile name</label><input id="pfname" class="dfield" type="text" maxlength="32" autocomplete="off" spellcheck="false">
        <div class="sub" style="margin-top: 6px">Letters, digits, space, - _ . · up to 32 characters</div><div class="derr" data-err></div>
        <div class="sub" style="margin-top: 6px">Saves these settings:</div>` + setList(setNow()),
      init: () => { $("pfname").focus(); $("pfname").addEventListener("keydown", e => { if (e.key === "Enter") { e.preventDefault(); $("dok").click(); } }); },   // Enter would press the first button = Cancel
      check: () => { const n = $("pfname").value.trim();
        return !PNAME.test(n) ? "Use 1-32 letters, digits, space, - _ . (no space at either end)" :
          n.toLowerCase() === STD.toLowerCase() ? "“Standard” is the first profile: use the overwrite button on its row" : ""; }})) return;
  const name = $("pfname").value.trim(), old = exists(name);
  if (old && !await ask({title: `Replace “${old.name}”?`, body: `A profile with this name exists (saved ${fmtSaved(old.snap.t)}). It is replaced by the settings now on the printer.`, ok: "Replace"})) return;
  try { await cmd(profCmd("save", old ? old.name : name)); PF.sel = old ? old.name : name; toast(`Profile ${PF.sel} saved`); }
  catch (err) { toast("Profile: " + err.message, true); }
  loadProfiles();
}
async function profRestore() {
  const p = profAll().find(x => x.name === PF.sel); if (!p) return;
  setDo(profCmd("restore", p.name).slice(9), `Restore “${p.name}”?`, `This sets on the printer (saved ${fmtSaved(p.snap.t)}):` +
    setList(p.snap) + `<p class="sub">The force calibration (k) is kept. Pre-heat now is not changed.</p>`, "Restore", false, `Profile ${p.name} restored`);
}

