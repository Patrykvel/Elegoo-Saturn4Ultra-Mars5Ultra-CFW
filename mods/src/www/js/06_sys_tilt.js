// ---------- CPU, RAM, storage (live.json "sys", sgsys.c) ----------
const FSNAME = {files: "Print files", logs: "Logs and job CSVs", machine: "Thumbnails, machine data", app: "App volume"};
const fmtKB = kb => kb >= 1048576 ? (kb / 1048576).toFixed(1) + " GB" : Math.round(kb / 1024) + " MB";
function meter(id, pct) {
  const p = Math.max(0, Math.min(100, pct));
  $(id).firstElementChild.style.width = p + "%"; $(id).setAttribute("aria-valuenow", Math.round(p));
}
function sysRender() {
  const S = L && L.sys;
  $("sys").hidden = !S; $("hdrmeters").hidden = !S; if (!S) { $("sysfs").hidden = true; return; }
  $("scpu").textContent = Math.round(S.cpu) + " %"; meter("mcpu", S.cpu);
  $("hcpu").textContent = Math.round(S.cpu) + "%";
  $("scpus").textContent = `${S.cores} core${S.cores === 1 ? "" : "s"} · load ${S.load.toFixed(1)}` + (S.ui && S.ui.ok ? ` · UI ${S.ui.cur} ms` : "");
  uiRender(S.ui);
  const used = S.mt - S.ma, rp = S.mt ? used / S.mt * 100 : 0;
  $("sram").textContent = Math.round(rp) + " %"; meter("mram", rp);
  $("hram").textContent = Math.round(rp) + "%";
  $("srams").textContent = `${Math.round(used / 1024)} of ${Math.round(S.mt / 1024)} MB`;
  const f = S.fs.find(x => x[0] === "files");
  const dp = f && f[2] ? f[1] / f[2] * 100 : 0;
  $("sdisk").textContent = f ? Math.round(dp) + " %" : "–"; meter("mdisk", dp);
  $("hdisk").textContent = f ? Math.round(dp) + "%" : "–";
  $("sdisks").textContent = f ? `${fmtKB(f[1])} / ${fmtKB(f[2])}` : "";
  const html = S.fs.map(x => `<span>${FSNAME[x[0]] || x[0]}</span><b>${fmtKB(x[1])} / ${fmtKB(x[2])} · ${Math.round(x[2] ? x[1] / x[2] * 100 : 0)} %</b>`).join("");
  if ($("sysfs").innerHTML !== html) $("sysfs").innerHTML = html;
}
$("sysdisk").addEventListener("click", () => {
  const open = $("sysfs").hidden; $("sysfs").hidden = !open; $("sysdisk").setAttribute("aria-expanded", open);
});
$("syscpu").addEventListener("click", () => {
  const open = $("sysui").hidden; $("sysui").hidden = !open; $("syscpu").setAttribute("aria-expanded", open);
});
$("hcpubtn").addEventListener("click", () => {
  if (!document.body.classList.contains("sb-dock") && typeof tabSet === "function") tabSet("overview");
  const open = $("sysui").hidden; $("sysui").hidden = !open; $("syscpu").setAttribute("aria-expanded", open);
  if (open) requestAnimationFrame(() => $("sysui").scrollIntoView({behavior: "smooth", block: "nearest"}));
});
$("hdiskbtn").addEventListener("click", () => {
  if (!document.body.classList.contains("sb-dock") && typeof tabSet === "function") tabSet("overview");
  const open = $("sysfs").hidden; $("sysfs").hidden = !open; $("sysdisk").setAttribute("aria-expanded", open);
  if (open) requestAnimationFrame(() => $("sysfs").scrollIntoView({behavior: "smooth", block: "nearest"}));
});

// ---------- UI loop sleep (8.22, sgsys.c): "uisleep IDLE PRINT" ms ----------
const USTEPS = [5, 10, 20, 50, 100, 200, 500];
const UI = {d: null, dirty: false, busy: false};
function uiRender(U) {
  if (!U) return;
  if (!UI.dirty || !UI.d) UI.d = [U.idle, U.print];
  $("uidle").textContent = UI.d[0] + " ms"; $("uprint").textContent = UI.d[1] + " ms";
  $("uidle").classList.toggle("hi", UI.d[0] > 50); $("uprint").classList.toggle("hi", UI.d[1] > 50);
  const printing = curStatus() === 1;
  $("uinow").textContent = U.ok ? `now: ${printing ? "printing" : "idle"} · ${U.cur} ms in use` : "not available";
  $("sysui").querySelectorAll("button").forEach(b => b.disabled = UI.busy || !U.ok);
  $("uapply").disabled = UI.busy || !U.ok || !UI.dirty;
  $("ures").textContent = !U.ok ? "This chitu has no CPU patch (or sguisleep_disable is set)" : UI.dirty ? "Changed, not applied" : "";
}
$("sysui").addEventListener("click", e => {
  const b = e.target.closest("button[data-u]"); if (!b || b.disabled || !UI.d) return;
  const i = +b.dataset.u, d = +b.dataset.d, v = UI.d[i];
  const k = d > 0 ? USTEPS.find(x => x > v) : [...USTEPS].reverse().find(x => x < v);
  if (k !== undefined) { UI.d[i] = k; UI.dirty = true; uiRender(L.sys.ui); }
});
$("udef").addEventListener("click", () => { UI.d = [50, 200]; UI.dirty = true; uiRender(L.sys.ui); });
$("uapply").addEventListener("click", async () => {
  UI.busy = true; uiRender(L.sys.ui);
  try { await cmd(`uisleep ${UI.d[0]} ${UI.d[1]}`); UI.dirty = false; toast(`UI loop sleep: ${UI.d[0]} ms idle, ${UI.d[1]} ms printing`); }
  catch (e) { toast("UI sleep: " + e.message, true); }
  UI.busy = false; uiRender(L.sys.ui);
});

// ---------- tilt card (sgtilt.c, "tilt N A B C D E F S P R T X Y" | "tilt stock") ----------
// Draft D = [N, A..Y] as in the machine file's I200 (A/B return stage 1/2 speed, C/D release
// stage 1/2 speed, E return stage-2 angle, F release stage-1 angle; S P R T X Y the same after
// N layers). It follows live.json until a value is changed; Apply sends it, libsgtap writes it in
// the next wait after retract (or at once when idle) and saves it with the app's own saver.
// Angles are the tilting motor's (eccentric to the vat); angle 0 = one stage (the firmware then
// uses D for the release, A for the return).
const TSTOCK = [50, 36, 36, 36, 36, 0, 0, 72, 72, 72, 72, 0, 0];
const TL = {d: null, dirty: false, sent: false, busy: false, html: {}, blk: 0};
// per dial: [angle, stage 1 speed, stage 2 speed] indexes into D
const TDIAL = {r0: [6, 3, 4], r1: [12, 9, 10], t0: [5, 1, 2], t1: [11, 7, 8]};
// the values of the card = the custom profile (T.cv = [N, A..Y]); before the first one exists the printer's live profile
const tiltNow = () => { const T = L && L.tilt; return T && T.cv && !T.cnone ? T.cv.slice() : T && T.prof ? [T.n, ...T.prof] : null; };
const isAng = i => i === 5 || i === 6 || i === 11 || i === 12;
function tStep(i, dir) {
  const D = TL.d; let v = D[i];
  if (i === 0) v = Math.max(0, Math.min(999, Math.round(v) + dir));
  else if (isAng(i)) v = dir < 0 && v <= 10 ? 0 : dir > 0 && v < 10 ? 10 : Math.max(10, Math.min(120, 2 * Math.round(v / 2) + 2 * dir));
  else v = Math.max(10, Math.min(144, 2 * Math.round(v / 2) + 2 * dir));
  D[i] = v; TL.dirty = true; TL.sent = false; tiltRender();
}
// the values the firmware accepts (sgtilt.c tp_valid): even, in range
const tNorm = D => D.map((v, i) => i === 0 ? Math.max(0, Math.min(999, Math.round(v))) :
  isAng(i) ? (v < 5 ? 0 : Math.max(10, Math.min(120, 2 * Math.round(v / 2)))) : Math.max(10, Math.min(144, 2 * Math.round(v / 2))));
function tCtrl(lbl, sub, cls, i, txt, unit, aria, attr = "f") {
  return `<div class="tune-row vrow ${cls}"><div class="minw0"><b>${lbl}</b>${sub ? `<span class="sub d-blk">${sub}</span>` : ""}</div><div class="vstep">` +
    `<button type="button" data-${attr}="${i}" data-d="-1" aria-label="${aria} minus">−</button>` +
    `<output>${txt}${unit ? `<small>${unit}</small>` : ""}</output>` +
    `<button type="button" data-${attr}="${i}" data-d="1" aria-label="${aria} plus">+</button></div></div>`;
}
function tmPanel(key) {
  const [ia, i1, i2] = TDIAL[key], D = TL.d, ret = key[0] === "t";
  const taOn = !!(L && L.tauto && L.tauto.ok && L.tauto.on);
  const auto = !ret && (!!(L && L.dl && L.dl.on) || taOn);
  const blk = key[1] === "0" ? `Layers 1-${D[0]}` : `Layers after ${D[0]}`;
  return dialSvg(D, ia, i1, i2, ret, blk, "f", auto);
}
// Inset grouped rows for each Release / Return block (clean, no repeated vat diagrams)
function dialSvg(D, ia, i1, i2, ret, blk, attr, auto) {
  const a = D[ia], what = ret ? "Return" : "Release", two = auto || a > 0;
  if (!ret) {
    if (two) {
      const motion = auto && attr === "f" && tiltAuto()?.on && autoMotion(L.tauto);
      const switchText = motion?.done ? (motion.split < motion.stop ? `Peel at ${motion.split}°` : "No switch") : "Auto (Dyn. Lift)";
      const sw = auto
        ? `<div class="tune-row vrow sw"><div class="minw0"><b>Switch to fast at</b><span class="sub d-blk">Handled automatically by Dynamic Lift</span></div><div class="vauto" data-tip-t="Auto (Dynamic Lift)" data-tip-d="Dynamic Lift uses the force sensor to detect separation. It can skip the speed increase when the vat is about to return.">${switchText}</div></div>`
        : tCtrl("Switch to fast at", "Tilt angle where peeling speeds up", "", ia, a, "°", `${what} stage angle, ${blk}`, attr);
      return tCtrl("Stage 1 · Slow peel", motion ? `${motion.done ? "Recorded start" : "Estimated start"} · limit ${L.tauto.r1} °/s` : "Gentle start to pull the layer off the film", "s1", i1, D[i1], "°/s", `${what} stage 1 speed, ${blk}`, attr) +
        sw +
        tCtrl("Stage 2 · Fast finish", motion ? "Speed limit after separation" : "Faster tilt once the layer breaks free", "s2", i2, D[i2], "°/s", `${what} stage 2 speed, ${blk}`, attr);
    }
    return tCtrl("Release speed", "One steady speed for the whole peel", "s2", i2, D[i2], "°/s", `${what} speed, ${blk}`, attr) +
      tCtrl("Speed-up angle", "Set to 60° or higher to start slow and finish fast", "", ia, "off", "", `${what} stage angle, ${blk}`, attr);
  }
  if (two) {
    return tCtrl("Stage 1 · Fast return", "Quickly lifts the vat back up", "s1", i1, D[i1], "°/s", `${what} stage 1 speed, ${blk}`, attr) +
      tCtrl("Slow down at", "Angle where the vat slows down before landing", "", ia, a, "°", `${what} stage angle, ${blk}`, attr) +
      tCtrl("Stage 2 · Soft landing", "Gentle finish so resin settles cleanly", "s2", i2, D[i2], "°/s", `${what} stage 2 speed, ${blk}`, attr);
  }
  return tCtrl("Return speed", "Speed for lifting the vat back flat", "s1", i1, D[i1], "°/s", `${what} speed, ${blk}`, attr) +
    tCtrl("Soft landing angle", "Slow down near flat so resin doesn't splash (0 = off)", "", ia, "off", "", `${what} stage angle, ${blk}`, attr);
}
function tBlockSet(blk) {
  TL.blk = blk ? 1 : 0;
  if ($("tpair-0")) $("tpair-0").hidden = TL.blk !== 0;
  if ($("tpair-1")) $("tpair-1").hidden = TL.blk !== 1;
  for (const b of document.querySelectorAll("#tblockseg button[data-tblk]")) {
    const on = +b.dataset.tblk === TL.blk;
    b.classList.toggle("on", on);
    b.setAttribute("aria-selected", on ? "true" : "false");
  }
  tCurveDraw();
}
for (const b of document.querySelectorAll("#tblockseg button[data-tblk]")) {
  b.addEventListener("click", () => tBlockSet(+b.dataset.tblk));
}
// History is one-based. Never attach a previous release to the new layer.
function autoMotion(A) {
  const active = L.job?.active && A.l > 0;
  const dl = active && L.dl?.h?.at(-1);
  const peel = active && L.peel?.h?.at(-1);
  const done = dl && dl[0] === A.l;
  const stop = peel && peel[0] === A.l && peel[2] && peel[5] > 0 ? peel[5] : 140;
  const start = done ? dl[2] : active ? dlStart(A.r1, L.dl) : A.r1;
  const split = done ? (dl[4] === 0 || dl[4] === 1 ? dl[3] : stop) : 55;
  return {start, stop, split: Math.max(0, Math.min(stop, split)), done};
}
function dlStart(base, D) {
  return +Math.min(base, Math.max(10, base * (D?.f ?? 1))).toFixed(1);
}
function tCurveDraw() {
  const svg = $("tcurve");
  if (!svg || !TL.d) return;
  const D = TL.d, b = TL.blk ? 1 : 0;
  const [rAngI, rS1I, rS2I] = TDIAL["r" + b], [tAngI, tS1I, tS2I] = TDIAL["t" + b];
  const taOn = !!(L && L.tauto && L.tauto.ok && L.tauto.on);
  const auto = !!(L && L.dl && L.dl.on) || taOn;
  const motion = taOn && autoMotion(L.tauto);
  const stroke = motion ? motion.stop : 140;
  const rAng = motion ? motion.split : auto ? 55 : D[rAngI], rTwo = rAng > 0;
  const singleSpeed = rAng >= stroke ? D[rS1I] : D[rS2I];
  const rS1 = D[rS1I], rS2 = D[rS2I], tS1 = D[tS1I], tAng = D[tAngI], tS2 = D[tS2I];
  const early = taOn ? L.tauto.l > 0 && L.tauto.l <= TSTOCK[0] : b === 0;
  const fast = !!(L?.tilt?.s2 || L?.tilt?.s2o);
  const dkey = `${fast}|${early}|${stroke}|${motion.done}|${b}|${D[0]}|${auto ? 1 : 0}|${taOn ? 1 : 0}|${rAng}|${rS1}|${rS2}|${tS1}|${tAng}|${tS2}`;
  const lbl = $("tcurvelbl"), badge = $("tcurvebadge");
  if (lbl) lbl.textContent = taOn
    ? (L.tauto.raft ? `Full Auto ${motion.done ? "release" : "preview"} · Auto-N raft (L${L.tauto.l || 1})` : `Full Auto ${motion.done ? "release" : "preview"}${L.tauto.l > 0 ? ` · Layer ${L.tauto.l}` : ""}`)
    : b === 0
      ? (D[0] > 0 ? `Tilt motion preview · First layers (1–${D[0]})` : "Tilt motion preview · First layers (off)")
      : `Tilt motion preview · Rest of print (> ${D[0]})`;

  if (svg.dataset.dkey === dkey) return;
  svg.dataset.dkey = dkey;

  // Compute proportional horizontal durations so faster speeds visibly look steeper
  // Return moves stroke -> tAng° at tS1 (fast), then tAng° -> 0° at tS2 (soft landing)
  const y0 = 128, y140 = 32;
  const yOf = deg => y0 - (Math.max(0, Math.min(140, deg)) / stroke) * (y0 - y140);
  const rDur1 = rTwo ? (rAng / Math.max(10, rS1)) : 0;
  const rDur2 = rTwo ? ((stroke - rAng) / Math.max(10, rS2)) : (stroke / Math.max(10, rS2));
  const tTwo = tAng > 0;
  const tDur1 = tTwo ? (Math.max(0, stroke - tAng) / Math.max(10, tS1)) : (stroke / Math.max(10, tS1));
  const tDur2 = tTwo ? (Math.min(stroke, tAng) / Math.max(10, tS2)) : 0;
  const tCycle = rDur1 + rDur2 + tDur1 + tDur2;
  const stSpd = early ? TSTOCK[4] : fast ? 144 : TSTOCK[10];
  const tStock = 280 / stSpd;
  const pct = Math.round(((tCycle - tStock) / tStock) * 100);
  const pctTxt = `${pct > 0 ? "+" : ""}${pct}% vs stock`;
  if (badge) badge.textContent = `~${tCycle.toFixed(1)} s/cycle · ${pctTxt} ${early ? "start" : fast ? "Fast" : "Normal"}`;

  const pauseDur = Math.max(0.25, tCycle * 0.08);
  const tot = Math.max(0.5, tCycle + pauseDur);
  const xL = 18, xR = 342, span = xR - xL;
  const xSw = xL + span * (rDur1 / tot);
  const xPeak1 = xL + span * ((rDur1 + rDur2) / tot);
  const xPeak2 = xPeak1 + span * (pauseDur / tot);
  const xRetSw = xPeak2 + span * (tDur1 / tot);
  const xEnd = xR;
  const ySw = yOf(rAng);
  const yRetSw = yOf(tAng);

  // Smooth ramped linear paths so slope steepness directly reflects °/s
  const dS1 = `M${xL.toFixed(1)},${y0} Q${(xL + (xSw - xL) * 0.25).toFixed(1)},${(y0 - (y0 - ySw) * 0.14).toFixed(1)} ${xSw.toFixed(1)},${ySw.toFixed(1)}`;
  const dS2 = `M${xSw.toFixed(1)},${ySw.toFixed(1)} Q${(xSw + (xPeak1 - xSw) * 0.72).toFixed(1)},${(y140 + (ySw - y140) * 0.14).toFixed(1)} ${xPeak1.toFixed(1)},${y140}`;
  const dSingle = `M${xL.toFixed(1)},${y0} C${(xL + (xPeak1 - xL) * 0.22).toFixed(1)},${y0} ${(xL + (xPeak1 - xL) * 0.78).toFixed(1)},${y140} ${xPeak1.toFixed(1)},${y140}`;
  const dRet = tTwo
    ? `M${xPeak1.toFixed(1)},${y140} L${xPeak2.toFixed(1)},${y140} L${xRetSw.toFixed(1)},${yRetSw.toFixed(1)} Q${(xRetSw + (xEnd - xRetSw) * 0.75).toFixed(1)},${(y0 - (y0 - yRetSw) * 0.12).toFixed(1)} ${xEnd.toFixed(1)},${y0}`
    : `M${xPeak1.toFixed(1)},${y140} L${xPeak2.toFixed(1)},${y140} C${(xPeak2 + (xEnd - xPeak2) * 0.22).toFixed(1)},${y140} ${(xPeak2 + (xEnd - xPeak2) * 0.78).toFixed(1)},${y0} ${xEnd.toFixed(1)},${y0}`;

  const twoStages = rTwo && rAng < stroke;
  const relSvg = twoStages
    ? `<g class="dg-p" data-p="1">`
      + `<path class="dg-zone" d="${dS1} L${xSw.toFixed(1)},${y0} Z" fill="url(#tc-bl)" opacity=".20"/>`
      + `<path d="${dS1}" fill="none" stroke="var(--blue)" stroke-width="6" stroke-linecap="round" opacity=".12"/>`
      + `<path class="dg-stroke" d="${dS1}" fill="none" stroke="var(--blue)" stroke-width="2.6" stroke-linecap="round"/>`
      + `<text x="${Math.max(xL + 16, Math.min(xSw - 8, (xL + xSw) / 2)).toFixed(1)}" y="${Math.max(y140 + 18, ySw - 8).toFixed(1)}" text-anchor="middle" fill="var(--lotagtxt)" font-size="10.2" font-weight="600">S1 ${rS1}°/s</text>`
      + `</g>`
      + `<g class="dg-p" data-p="2">`
      + `<path class="dg-zone" d="${dS2} L${xPeak1.toFixed(1)},${y0} L${xSw.toFixed(1)},${y0} Z" fill="url(#tc-g)" opacity=".18"/>`
      + `<line x1="${xSw.toFixed(1)}" y1="${ySw.toFixed(1)}" x2="${xSw.toFixed(1)}" y2="${y0}" stroke="var(--gfill)" stroke-width="1" stroke-dasharray="2 3" opacity=".5"/>`
      + `<path d="${dS2}" fill="none" stroke="var(--gfill)" stroke-width="6" stroke-linecap="round" opacity=".12"/>`
      + `<path class="dg-stroke" d="${dS2}" fill="none" stroke="var(--gfill)" stroke-width="2.6" stroke-linecap="round"/>`
      + sgDgDot(xSw, ySw, "var(--gfill)")
      + `<text x="${Math.min(xPeak1 - 10, Math.max(xSw + 8, (xSw + xPeak1) / 2 - 4)).toFixed(1)}" y="${Math.max(24, (ySw + y140) / 2 - 8).toFixed(1)}" text-anchor="end" fill="var(--gtxt)" font-size="10.2" font-weight="600">S2 ${rS2}°/s</text>`
      + `</g>`
    : `<g class="dg-p" data-p="1">`
      + `<path class="dg-zone" d="${dSingle} L${xPeak1.toFixed(1)},${y0} Z" fill="url(#tc-g)" opacity=".18"/>`
      + `<path d="${dSingle}" fill="none" stroke="var(--gfill)" stroke-width="6" stroke-linecap="round" opacity=".12"/>`
      + `<path class="dg-stroke" d="${dSingle}" fill="none" stroke="var(--gfill)" stroke-width="2.6" stroke-linecap="round"/>`
      + `<text x="${((xL + xPeak1) / 2).toFixed(1)}" y="${((y0 + y140) / 2 - 8).toFixed(1)}" text-anchor="middle" fill="var(--gtxt)" font-size="10.2" font-weight="600">Release ${singleSpeed}°/s</text>`
      + `</g>`;

  const retSvg = `<g class="dg-p" data-p="3">`
    + `<path class="dg-zone" d="${dRet} L${xPeak1.toFixed(1)},${y0} Z" fill="url(#tc-b)" opacity=".14"/>`
    + (tTwo ? `<line x1="${xRetSw.toFixed(1)}" y1="${yRetSw.toFixed(1)}" x2="${xRetSw.toFixed(1)}" y2="${y0}" stroke="var(--cblue)" stroke-width="1" stroke-dasharray="2 3" opacity=".5"/>` : "")
    + `<path d="${dRet}" fill="none" stroke="var(--cblue)" stroke-width="5.5" stroke-linecap="round" stroke-linejoin="round" opacity=".10"/>`
    + `<path class="dg-stroke" d="${dRet}" fill="none" stroke="var(--cblue)" stroke-width="2.3" stroke-linecap="round" stroke-linejoin="round" stroke-dasharray="5 3.5"/>`
    + (tTwo ? sgDgDot(xRetSw, yRetSw, "var(--cblue)") + `<text x="${Math.min(xEnd - 4, xRetSw + 6).toFixed(1)}" y="${Math.max(y140 + 14, yRetSw - 7).toFixed(1)}" fill="var(--cblue)" font-size="9.2" font-weight="600">${tAng}°</text>` : "")
    + `<text x="${(xEnd - 2).toFixed(1)}" y="21" text-anchor="end" fill="var(--cblue)" font-size="10.2" font-weight="600">Return ${tS1}°/s${tTwo ? ` → ${tS2}°/s` : ""}</text>`
    + `</g>`;

  svg.innerHTML =
    sgDgDefs("tc", xL, y140, span, y0 - y140)
    + sgDgGrid(xL, xR, y140, y0)
    + `<line x1="${xL}" y1="${y140}" x2="${xR}" y2="${y140}" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 3" opacity=".7"/>`
    + `<text x="${xL}" y="21" fill="var(--muted)" font-size="9.5">${+stroke.toFixed(1)}° tilted</text>`
    + `<text x="${xL}" y="144" fill="var(--muted)" font-size="9.5">0° level</text>`
    + `<text x="${xR}" y="144" text-anchor="end" fill="var(--muted)" font-size="9.5">${motion ? (motion.done ? twoStages ? `Peel @ ${rAng}°` : "Single stage" : "Preview · assumed 55°") : auto ? "Auto switch · Dyn. Lift" : rTwo ? `Release switch @ ${rAng}°` : "Single-stage release"} · ~${tCycle.toFixed(1)} s</text>`
    + relSvg + retSvg;

  if ($("tsteps")) {
    $("tsteps").innerHTML = twoStages
      ? `<div class="dw-step" data-hl="1"><div class="dw-step-h"><i style="background:var(--blue)"></i>1. Slow peel (${rS1} °/s)</div><small>Gently starts tilting the vat off the film.</small></div>`
        + `<div class="dw-step" data-hl="2"><div class="dw-step-h"><i class="g"></i>2. Fast finish (${rS2} °/s)</div><small>${auto ? "Dynamic Lift can speed up after peel." : `Speeds up past ${rAng}° to finish the tilt.`}</small></div>`
        + `<div class="dw-step" data-hl="3"><div class="dw-step-h"><i></i>3. Return (${tS1}${tAng > 0 ? ` → ${tS2}` : ""} °/s)</div><small>${tAng > 0 ? `Lifts back fast, then slows past ${tAng}° to land gently.` : "Lifts the vat back flat for the next layer."}</small></div>`
      : `<div class="dw-step" data-hl="1"><div class="dw-step-h"><i class="g"></i>1. Release (${singleSpeed} °/s)</div><small>Single steady speed for the whole peel.</small></div>`
        + `<div class="dw-step" data-hl="3"><div class="dw-step-h"><i></i>2. Return (${tS1}${tAng > 0 ? ` → ${tS2}` : ""} °/s)</div><small>${tAng > 0 ? `Lifts back fast, then slows past ${tAng}° to land gently.` : "Lifts the vat back flat for the next layer."}</small></div>`;
  }
}
function liveSharedN() {
  const P = L && L.peel, now = tiltNow();
  return P && P.ok ? P.bl : now ? now[0] : 30;
}
function sharedN() {
  return TL.nVal !== undefined && TL.nVal !== null ? TL.nVal : liveSharedN();
}
function setSharedN(v) {
  const n = Math.max(0, Math.min(999, Math.round(Number.isFinite(v) ? v : liveSharedN())));
  TL.nVal = n;
  if (TL.d) TL.d[0] = n;
  $("tN").value = n;
  const dirtyN = n !== liveSharedN();
  TL.nDirty = dirtyN;
  $("tnapply").hidden = !dirtyN;
  tiltRender();
  spRender();
}
function tiltRender() {
  const T = L && L.tilt, now = tiltNow();
  const TA = typeof tiltAuto === "function" ? tiltAuto() : null, taOn = !!(TA && TA.on);
  const pane = $("tspdpanel");
  if (!now) {
    pane.querySelectorAll("button").forEach(b => b.disabled = true);
    $("tres").textContent = T === undefined || !L ? "" : "Not available (logger not running, or unknown app version)";
    return;
  }
  if (taOn) {
    const autoN = TA.raft ? (TA.l || 1) : (TA.rn || 0);
    const motion = autoMotion(TA);
    const block = [TA.t1, TA.t2, motion.start, TA.r2, TA.ta, motion.split];
    const liveD = [autoN, ...block, ...block];
    TL.d = liveD;
    TL.dirty = false;
    TL.nDirty = false;
    TL.sent = false;
    $("tcstate").textContent = TA.raft ? "Full Auto · Raft" : "Full Auto";
    $("tcstate").className = "status auto-st";
    if ($("tblockseg")) $("tblockseg").hidden = true;
    if ($("traftmode")) $("traftmode").hidden = true;
    if ($("trampwrap")) $("trampwrap").hidden = true;
    if ($("tretsqbox")) $("tretsqbox").hidden = true;
    if ($("tN")) { $("tN").value = autoN; $("tN").disabled = true; }
    $("tnm").disabled = $("tnp").disabled = true;
    $("tnapply").hidden = true;
    if ($("tblk0")) $("tblk0").textContent = TA.raft ? `Auto-N raft (L${autoN})` : (autoN > 0 ? `Auto-N raft (1–${autoN})` : "Auto-N raft");
    if ($("tblk1")) $("tblk1").textContent = TA.l > 0 ? `Live layer (L${TA.l})` : "Adaptive profile";
    for (const k of Object.keys(TDIAL)) {
      const html = tmPanel(k);
      if (TL.html[k] !== html) { $("dial-" + k).innerHTML = html; TL.html[k] = html; }
    }
    tCurveDraw();
    pane.querySelectorAll("button:not(.cxbar):not([data-tblk])").forEach(b => b.disabled = true);
    $("tcon").disabled = true;
    $("tapply").hidden = $("tstock").hidden = $("treload").hidden = true;
    $("tres").textContent = "Managed by Full Auto · switches back to your saved speeds in Manual";
    return;
  }
  if ($("tblockseg")) $("tblockseg").hidden = false;
  if ($("traftmode")) $("traftmode").hidden = false;
  if ($("tretsqbox")) $("tretsqbox").hidden = false;
  const M = typeof manAdv === "function" ? manAdv() : {ra: 0, rr: 4, rsq: 0};
  if ($("traftmode")) $("traftmode").querySelectorAll("button[data-traft]").forEach(b => {
    const on = +b.dataset.traft === (M.ra ? 1 : 0);
    b.classList.toggle("on", on);
    b.setAttribute("aria-pressed", on ? "true" : "false");
  });
  if ($("tnstepwrap")) $("tnstepwrap").hidden = !!M.ra;
  if ($("tnmodesub")) $("tnmodesub").textContent = M.ra ? "Auto-N raft detector active for Wait, Tilt Speed & Dynamic Tilt" : "Shared base/raft phase for Wait, Tilt Speed, and Dynamic Tilt";
  if ($("trampwrap")) $("trampwrap").hidden = false;
  if ($("tramp") && document.activeElement !== $("tramp")) $("tramp").value = M.rr;
  if ($("tret-sq") && document.activeElement !== $("tret-sq")) $("tret-sq").value = M.rsq || 0;
  $("tapply").hidden = $("tstock").hidden = $("treload").hidden = false;
  if (TL.sent && !T.pend) { TL.sent = false; TL.dirty = false; TL.nDirty = false; TL.nVal = null; }
  if (!TL.dirty || !TL.d) TL.d = now.slice();
  if (!TL.nDirty) {
    TL.nVal = liveSharedN();
    TL.d[0] = TL.nVal;
  } else if (TL.nVal !== null && TL.nVal !== undefined) {
    TL.d[0] = TL.nVal;
  }
  const D = TL.d, fix = !!(T.on && T.inst), dlOn = !!(L.dl && L.dl.on);
  $("tcstate").textContent = T.cust ? "On" : "Off";
  $("tcstate").className = "status" + (T.cust ? " printing" : "");
  $("tcon").checked = !!T.cust;
  $("tcnote").textContent = T.cust ? "· on: custom speeds active" : dlOn ? "· off, but Dynamic Lift uses these speeds" : "· off: stock speeds";
  if (document.activeElement !== $("tN")) $("tN").value = D[0];
  $("tnapply").hidden = !TL.nDirty;
  $("tnapply").disabled = TL.busy || SPU.busy;
  $("tnm").disabled = $("tnp").disabled = $("tN").disabled = TL.busy || SPU.busy;
  if ($("tblk0")) $("tblk0").textContent = D[0] > 0 ? `First layers (1–${D[0]})` : "First layers (off)";
  if ($("tblk1")) $("tblk1").textContent = `Rest of print (> ${D[0]})`;
  for (const k of Object.keys(TDIAL)) {
    const html = tmPanel(k);
    if (TL.html[k] !== html) { $("dial-" + k).innerHTML = html; TL.html[k] = html; }
  }
  tCurveDraw();
  const two = [5, 6, 11, 12].some(i => D[i] > 0);
  pane.querySelectorAll("button:not(.cxbar):not([data-tblk])").forEach(b => b.disabled = TL.busy);
  $("tcon").disabled = TL.busy;
  $("tapply").disabled = TL.busy || (!TL.dirty && !TL.nDirty) || TL.sent || (two && !fix);
  $("tstock").disabled = TL.busy;
  $("treload").disabled = TL.busy || (!TL.dirty && !TL.nDirty);
  $("tres").textContent = two && !fix ? "A stage angle needs the two-stage fix (not installed yet)" :
    T.pend ? "Waiting for the next wait after retract…" :
    (TL.dirty || TL.nDirty) ? "Changed, not applied" : !T.eff && T.cv ? "Custom speeds are off: values stored, stock speeds active" :
    (T.res ? T.res[0].toUpperCase() + T.res.slice(1) : "") +
    (T.s2o ? " · overriding Fast mode" : T.s2 ? " · Fast mode (stock speeds)" : "");
}
function tFit() { tCurveDraw(); }
addEventListener("resize", tFit);
$("tiltcard").addEventListener("click", e => {
  const b = e.target.closest("button[data-f]");
  if (!b || b.disabled || !TL.d) return;
  tStep(+b.dataset.f, +b.dataset.d);
});

// ---------- Dynamic lift (sgtilt.c / sgdl.c): "dynlift ON LIMIT" | "dynlift reset" ----------
const DLS = {d: null, dirty: false, busy: false, html: "", open: true, hov: null, lastD: null, vmode: "sim", scen: "sweet"};
const DLB = {lim: [100, 20000, 100]};
const dlClamp = (k, v) => Math.max(DLB[k][0], Math.min(DLB[k][1], Math.round(v)));
const dlLow = lim => Math.max(50, Math.min(lim - 1, Math.round(lim * 0.75)));
const dlLine = (on, d) => `dynlift ${on ? 1 : 0} ${d.lim}`;
function dlStep(k, dir) {
  const d = DLS.d; d[k] = dlClamp(k, d[k] + dir * DLB[k][2]);
  DLS.dirty = true; dlRender();
}
// the release speeds of the block the next layer uses: [stage 1, stage 2] °/s
function dlSpeeds() {
  const TA = typeof tiltAuto === "function" ? tiltAuto() : null;
  if (TA && TA.on) return [TA.r1, TA.r2];
  const T = L && L.tilt, p = T && T.prof; if (!p) return null;
  const lay = L.job && L.job.layer >= 0 ? L.job.layer + 1 : 0, b = lay <= T.n ? 0 : 1;
  return b === 0 ? [p[2], p[3]] : [p[8], p[9]];
}
function dlTip(D, w, padL, sw) {
  const tip = $("dltip"), h = D && D.h ? D.h : [];
  const e = DLS.hov != null && h[DLS.hov] ? h[DLS.hov] : null;
  if (!tip) return;
  if (!e) { tip.style.display = "none"; return; }
  const lim = e[5] > 0 ? e[5] : D.lim;
  const low = e[5] > 0 ? dlLow(lim) : (D.low || dlLow(D.lim));
  const band = e[1] > lim ? `<span class="warm">above limit</span>` : e[1] < low ? `ramping up` : `<span class="ok-txt">steady band</span>`;
  const sep = e[4] === 0 ? ` · sep ${e[3]}°` : e[4] === 1 ? ` · light (${e[3]}°)` : "";
  const limTxt = e[5] > 0 && D.adaptive ? ` · limit <b>${lim} g</b>` : "";
  tip.innerHTML = `<b>Layer ${e[0]}</b><br>Peak <b>−${e[1]} g</b> · ${band}${limTxt}<br>Start <b>${+e[2].toFixed(1)} °/s</b>${sep}`;
  tip.style.display = "block";
  const slot = 14 - h.length + DLS.hov, cx = padL + slot * sw + sw / 2, tw = tip.offsetWidth || 140;
  tip.style.left = Math.min(Math.max(cx + 12 + tw > w ? cx - tw - 12 : cx + 12, 6), Math.max(6, w - tw - 6)) + "px";
  tip.style.top = "8px";
}
function dlDrawChart(D) {
  const svg = $("dlbars");
  if (!svg || !D) return;
  DLS.lastD = D;
  const w = Math.max(240, svg.clientWidth || 520), h = 144;
  const padL = 6, padR = 66, top = 16, base = 104, pw = w - padL - padR, ph = base - top;
  const low = D.low || dlLow(D.lim), arr = D.h || [];
  const adaptive = !!(D.adaptive || arr.some(e => e[5] > 0 && e[5] !== D.lim));
  const limVals = arr.map(e => e[5] > 0 ? e[5] : D.lim);
  const ymax = Math.max(D.lim * 1.25, ...limVals.map(v => v * 1.15), ...arr.map(e => e[1] * 1.12), 100);
  const yOf = v => Math.max(top, Math.min(base, base - (v / ymax) * ph));
  const col = (v, limI, lowI) => v > limI ? "var(--orange)" : v < lowI ? "var(--cblue)" : "var(--cgreen)";
  const sw = pw / 14, bw = Math.max(6, Math.min(28, sw * 0.62)), bxOff = (sw - bw) / 2;
  const lastLim = arr.length && arr[arr.length - 1][5] > 0 ? arr[arr.length - 1][5] : D.lim;
  const lastLow = dlLow(lastLim);
  const yLim = yOf(lastLim), yLow = yOf(lastLow), yMid = top + ph / 2;
  // Spread right-axis threshold labels if they are too close vertically so they never collide
  let yLimLbl = yLim, yLowLbl = yLow;
  const minGap = 17;
  if (yLowLbl - yLimLbl < minGap) {
    const mid = (yLimLbl + yLowLbl) / 2;
    yLimLbl = Math.max(top + 3, mid - minGap / 2);
    yLowLbl = Math.min(base - 14, yLimLbl + minGap);
    if (yLowLbl - yLimLbl < minGap) yLimLbl = Math.max(top + 3, yLowLbl - minGap);
  }
  let o = `<line x1="${padL}" y1="${yMid.toFixed(1)}" x2="${padL + pw}" y2="${yMid.toFixed(1)}" stroke="var(--grid)" stroke-dasharray="2 3"/>`;
  if (!adaptive || !arr.length) {
    o += `<rect x="${padL}" y="${yLim.toFixed(1)}" width="${pw.toFixed(1)}" height="${Math.max(1, yLow - yLim).toFixed(1)}" fill="var(--cgreen)" fill-opacity="0.08"/>` +
      `<line x1="${padL}" y1="${yLim.toFixed(1)}" x2="${padL + pw}" y2="${yLim.toFixed(1)}" stroke="var(--orange)" stroke-opacity=".8" stroke-dasharray="4 3" stroke-width="1.2"/>` +
      `<line x1="${padL}" y1="${yLow.toFixed(1)}" x2="${padL + pw}" y2="${yLow.toFixed(1)}" stroke="var(--cgreen)" stroke-opacity=".65" stroke-dasharray="3 3" stroke-width="1.1"/>`;
  } else {
    const ptsLim = [], ptsLow = [];
    arr.forEach((e, i) => {
      const slot = 14 - arr.length + i, x0 = padL + slot * sw, x1 = x0 + sw;
      const li = e[5] > 0 ? e[5] : D.lim, lo = dlLow(li);
      ptsLim.push(`${x0.toFixed(1)},${yOf(li).toFixed(1)}`, `${x1.toFixed(1)},${yOf(li).toFixed(1)}`);
      ptsLow.push(`${x0.toFixed(1)},${yOf(lo).toFixed(1)}`, `${x1.toFixed(1)},${yOf(lo).toFixed(1)}`);
    });
    o += `<polyline points="${ptsLim.join(" ")}" fill="none" stroke="var(--orange)" stroke-opacity=".85" stroke-dasharray="4 2" stroke-width="1.4"/>` +
      `<polyline points="${ptsLow.join(" ")}" fill="none" stroke="var(--cgreen)" stroke-opacity=".55" stroke-dasharray="2 3" stroke-width="1.0"/>`;
  }
  o += `<line x1="${padL}" y1="${base + .5}" x2="${padL + pw}" y2="${base + .5}" stroke="var(--line)"/>` +
    `<text x="${w - 4}" y="${(yLimLbl + 4).toFixed(1)}" fill="var(--orange)" font-size="12.5" font-weight="600" text-anchor="end">${lastLim} g</text>` +
    `<text x="${w - 4}" y="${(yLowLbl + 4).toFixed(1)}" fill="var(--cgreen)" font-size="12.5" font-weight="500" text-anchor="end">${lastLow} g</text>` +
    `<text x="${w - 4}" y="${(base + 4).toFixed(1)}" fill="var(--muted)" font-size="12" text-anchor="end">0 g</text>`;
  arr.forEach((e, i) => {
    const slot = 14 - arr.length + i, xx = padL + slot * sw + bxOff, yy = yOf(e[1]), bh = Math.max(2, base - yy);
    const li = e[5] > 0 ? e[5] : D.lim, lo = dlLow(li);
    const isHov = DLS.hov === i;
    o += `<path d="${sgBarPath(xx, yy, bw, bh, 3.5)}" fill="${col(e[1], li, lo)}" fill-opacity="${isHov ? "1" : "0.86"}"${isHov ? ` stroke="var(--ink)" stroke-width="1.2"` : ""}/>` +
      `<text x="${(xx + bw / 2).toFixed(1)}" y="128" fill="${isHov ? "var(--ink)" : "var(--ink2)"}" font-size="12.5" font-weight="${isHov ? "600" : "400"}" text-anchor="middle">${+e[2].toFixed(1)}</text>`;
  });
  if (DLS.hov != null && arr[DLS.hov]) {
    const slot = 14 - arr.length + DLS.hov, cx = padL + slot * sw + sw / 2;
    o += `<line x1="${cx.toFixed(1)}" y1="${top - 4}" x2="${cx.toFixed(1)}" y2="${base}" stroke="var(--ink2)" stroke-opacity=".55" stroke-width="1" stroke-dasharray="2 2"/>`;
  }
  if (!arr.length) o += `<text x="${(padL + pw / 2).toFixed(1)}" y="${(top + ph / 2 + 5).toFixed(1)}" fill="var(--muted)" font-size="14" text-anchor="middle">No layers yet this job</text>`;
  o += `<text x="${w - 4}" y="128" fill="var(--muted)" font-size="12" text-anchor="end">°/s</text>`;
  svg.setAttribute("viewBox", `0 0 ${w} ${h}`);
  svg.innerHTML = o;
  dlTip(D, w, padL, sw);
}
$("dlstat").addEventListener("pointermove", e => {
  const svg = $("dlbars"), D = DLS.lastD;
  if (!svg || !D || !D.h || !D.h.length) return;
  const rect = svg.getBoundingClientRect(), w = rect.width || 520, padL = 6, padR = 66;
  if (e.clientY < rect.top || e.clientY > rect.bottom) { if (DLS.hov != null) { DLS.hov = null; dlDrawChart(D); } return; }
  const sw = Math.max(1, (w - padL - padR) / 14);
  const slot = Math.floor((e.clientX - rect.left - padL) / sw);
  const idx = slot - (14 - D.h.length);
  const next = idx >= 0 && idx < D.h.length ? idx : null;
  if (next !== DLS.hov) { DLS.hov = next; dlDrawChart(D); }
});
$("dlstat").addEventListener("pointerleave", () => {
  if (DLS.hov != null) { DLS.hov = null; if (DLS.lastD) dlDrawChart(DLS.lastD); }
});
addEventListener("resize", () => { if (DLS.lastD && !$("dlcard").hidden) dlDrawChart(DLS.lastD); });
function dlRender(fix) {
  const D = L && L.dl, P = L && L.peel, box = $("dlcard");
  const TA = typeof tiltAuto === "function" ? tiltAuto() : null, taOn = !!(TA && TA.on);
  $("dlopen").hidden = !D;
  if (!D) { if (DLS.open) dlOpen(false); return; }
  if (!DLS.open) return;
  if (!DLS.dirty || !DLS.d || taOn) DLS.d = {lim: taOn ? TA.lim : D.lim};
  const d = DLS.d, busy = DLS.busy || TL.busy;
  const effOn = !!(D.on || taOn);
  const effLim = taOn ? TA.lim : d.lim;
  if (document.activeElement !== $("dl-lim") || taOn) $("dl-lim").value = effLim;
  const bandLo = dlLow(effLim);
  const M = typeof manAdv === "function" ? manAdv() : {dlsm: 0, dlst: 400, dln: 0, dlaw: 0, dlm: 10, dlr: 6};
  const smOn = !taOn && !!M.dlsm;
  if ($("dllimlbl")) $("dllimlbl").textContent = smOn ? "Max force cap" : "Max peel force";
  if ($("dlsmwrap")) $("dlsmwrap").hidden = taOn;
  if ($("dlstressrow")) $("dlstressrow").hidden = taOn || !smOn;
  if ($("dlneckwrap")) $("dlneckwrap").hidden = taOn;
  if ($("dlawwrap")) $("dlawwrap").hidden = taOn;
  if ($("dlminrow")) $("dlminrow").hidden = taOn;
  if ($("dlramprow")) $("dlramprow").hidden = taOn;
  if (!taOn) {
    if ($("dlsmode")) $("dlsmode").querySelectorAll("button[data-dlsm]").forEach(b => b.classList.toggle("on", +b.dataset.dlsm === (smOn ? 1 : 0)));
    if ($("dl-stress") && document.activeElement !== $("dl-stress")) $("dl-stress").value = M.dlst;
    if ($("dlneck")) { $("dlneck").checked = !!M.dln; $("dlneck").disabled = busy; }
    if ($("dlaw")) { $("dlaw").checked = !!M.dlaw; $("dlaw").disabled = busy; }
    if ($("dlmin") && document.activeElement !== $("dlmin")) $("dlmin").value = M.dlm;
    if ($("dlramp") && document.activeElement !== $("dlramp")) $("dlramp").value = M.dlr;
  }
  $("dlband").textContent = taOn
    ? `Full Auto (${TA.st} g/cm² · effective ${TA.ec.toFixed(1)} cm²) · sweet spot ${bandLo}–${effLim} g`
    : smOn
      ? `Stress budget ${M.dlst} g/cm² · cap ${effLim} g${M.dln ? " · Neck guard ON" : ""}`
      : `Sweet spot: ${bandLo}–${effLim} g · slows down above ${effLim} g, speeds up below ${bandLo} g`;
  if ($("dlstate")) {
    $("dlstate").textContent = taOn ? "Full Auto" : (D.on ? "On" : "Off");
    $("dlstate").className = "status" + (taOn ? " auto-st" : D.on ? " printing" : "");
  }
  const autoSlow = effOn && D.mode === 3, red = effOn && D.mode === 1, rising = effOn && D.mode === 2 && D.f < 0.999;
  $("dlpill").hidden = !effOn;
  $("dlpill").textContent = !effOn ? "OFF" : autoSlow ? "AUTO-SLOW" : red ? "REDUCING" : rising ? "RAISING" : D.f >= 0.999 ? (taOn ? "AUTO MAX" : "AT SET SPEED") : (taOn ? "AUTO" : "IN RANGE");
  $("dlpill").className = "dlpill" + (!effOn ? "" : (red || autoSlow) ? " red" : taOn ? " lo" : " on");
  $("dl-lim").disabled = busy || taOn;
  box.querySelectorAll("button[data-dl]").forEach(b => b.disabled = busy || taOn);
  $("dlapply").hidden = taOn;
  $("dlapply").disabled = busy || !DLS.dirty; $("dlreset").disabled = busy || !effOn;
  dlSyncView(D);
  const st = $("dlstat"); st.hidden = false;
  if (!$("dllivepane").hidden) {
    const e = D.h[D.h.length - 1], sp = dlSpeeds();
    const next = sp ? dlStart(sp[0], D) : 0;
    const headTxt = `Peel peak and ${effOn ? "start speed" : "speed"}, last ${D.h.length || 14} layers`;
    const sumHtml = (e ? `Layer ${e[0]} · peak <b>−${e[1]} g</b> · ` +
      (e[4] === 0 ? `separation seen at <b>${e[3]}°</b>` : effOn ? (e[4] === 1 ? `light peel: fast from <b>${e[3]}°</b>` : `no switch: separation not seen`) : e[4] === 1 ? `light peel (below floor)` : `separation not seen`) +
      (effOn ? ` · ${autoSlow ? "auto-slow transition" : red ? "proportional step-down" : rising ? "gently raising speed" : D.f >= 0.999 ? "at set ceiling" : "holding steady speed"}` : "") : "No release measured in this print yet") +
      (sp && effOn ? `<br>Next release: <b>${+next.toFixed(1)} °/s</b> until separation, then <b>${sp[1]} °/s</b>${taOn ? " (Full Auto)" : " (set in the dials)"}` +
        (sp[1] <= next ? `<br><span class="c-warn">The stage 2 speed is not above the start speed: there is nothing faster to switch to.</span>` : "") : "");
    if (!$("dlbars")) {
      st.innerHTML = `<div class="dlhead"><span class="label" id="dlchtitle"></span>` +
        `<span class="dlleg"><span><i style="background:var(--orange)"></i>above limit</span><span><i style="background:var(--cgreen)"></i>steady band</span><span><i style="background:var(--cblue)"></i>ramping up</span></span></div>` +
        `<div class="wchart"><svg id="dlbars" role="img" aria-label="Peel peaks of the last layers against the max peel force limit and steady band, with the start speed of each layer"></svg><div class="tip" id="dltip"></div></div>` +
        `<div class="dlsum" id="dlsum"></div>`;
    }
    if ($("dlchtitle").textContent !== headTxt) $("dlchtitle").textContent = headTxt;
    if ($("dlsum").innerHTML !== sumHtml) $("dlsum").innerHTML = sumHtml;
    const chartData = {...D, lim: effLim, low: bandLo, adaptive: taOn};
    const chartKey = JSON.stringify([effLim, bandLo, taOn, D.h, DLS.hov, $("dlbars").clientWidth || 0]);
    if (DLS.html !== chartKey) { dlDrawChart(chartData); DLS.html = chartKey; }
  }
  $("dlres").textContent = taOn ? "Managed by Full Auto · adaptive per-layer limit active" : !D.fix && !D.on ? "Needs the two-stage tilt mod to run" : DLS.dirty ? "Changed, not applied" : "";
  dlDiagDraw();
}
function dlSyncView(D) {
  const arr = D && D.h ? D.h : [], n = arr.length;
  const lastE = n ? arr[n - 1] : null;
  const hasLast = !!(lastE && lastE[1] > 50);
  if (!hasLast && DLS.scen === "last") DLS.scen = "sweet";
  const mode = DLS.vmode;
  if ($("dlsimpane")) $("dlsimpane").hidden = mode !== "sim";
  if ($("dllivepane")) $("dllivepane").hidden = mode !== "live";
  if ($("dlvlivebtn")) $("dlvlivebtn").textContent = n > 0 ? `Live layers (${n})` : "Live layers";
  for (const b of document.querySelectorAll("#dlvseg button[data-dlv]")) {
    const on = b.dataset.dlv === mode;
    b.classList.toggle("on", on);
    b.setAttribute("aria-selected", on ? "true" : "false");
  }
  if ($("dlscenseg")) {
    $("dlscenseg").hidden = mode !== "sim";
    if ($("dlsc-last")) {
      $("dlsc-last").hidden = !hasLast;
      if (hasLast) $("dlsc-last").textContent = `Last (${Math.round(lastE[1])}g)`;
    }
    for (const b of document.querySelectorAll("#dlscenseg button[data-dlsc]")) {
      const on = b.dataset.dlsc === DLS.scen;
      b.classList.toggle("on", on);
      b.setAttribute("aria-selected", on ? "true" : "false");
    }
  }
}
for (const b of document.querySelectorAll("#dlvseg button[data-dlv]")) {
  b.addEventListener("click", () => {
    DLS.vmode = b.dataset.dlv;
    DLS.html = "";
    dlRender();
  });
}
for (const b of document.querySelectorAll("#dlscenseg button[data-dlsc]")) {
  b.addEventListener("click", () => {
    DLS.scen = b.dataset.dlsc;
    dlSyncView(L && L.dl);
    dlDiagDraw();
  });
}
function dlDiagDraw() {
  const svg = $("dldiag");
  if (!svg) return;
  const D = L && L.dl, P = L && L.peel, d = DLS.d;
  const rawLim = parseFloat($("dl-lim") ? $("dl-lim").value : "");
  const lim = Math.max(100, Math.min(20000, Number.isFinite(rawLim) ? rawLim : (d ? d.lim : (D ? D.lim : 3000))));
  const bandLo = dlLow(lim);
  const A = tiltAuto();
  const rebPct = A?.on ? A.reb : P && P.ok ? P.grad : 35;
  const asOn = A?.on || ($("dlas") ? $("dlas").checked : !(D && D.as === 0));
  const sp = dlSpeeds();
  const s1 = A?.on ? autoMotion(A).start : sp ? dlStart(sp[0], D) : 10;
  const s2 = sp ? Math.round(sp[1]) : 60;
  const lastE = D && D.h && D.h.length ? D.h[D.h.length - 1] : null;
  const sc = DLS.scen || "sweet";
  const refPeak = sc === "last" && lastE && lastE[1] > 50 ? lastE[1]
    : sc === "light" ? Math.max(80, Math.round(lim * 0.52))
    : sc === "heavy" ? Math.round(lim * 1.18)
    : Math.round(lim * 0.87);
  const dkey = `${sc}|${lim}|${bandLo}|${rebPct}|${asOn ? 1 : 0}|${s1}|${s2}|${Math.round(refPeak)}`;
  if (svg.dataset.dkey === dkey) return;
  svg.dataset.dkey = dkey;
  const zone = refPeak > lim ? "over" : refPeak < bandLo ? "low" : "steady";

  const xL = 46, xR = 442, yTop = 28, yBot = 162, plotW = xR - xL, plotH = yBot - yTop;
  const yMax = Math.max(lim * 1.28, refPeak * 1.14, 500);
  const xOf = deg => xL + (Math.max(0, Math.min(140, deg)) / 140) * plotW;
  const yOf = g => yBot - Math.max(0, Math.min(1, g / yMax)) * plotH;

  const degPeak = 46;
  const fAt = deg => {
    if (deg <= 8) return refPeak * 0.03 * (deg / 8);
    if (deg <= degPeak) return refPeak * (0.03 + 0.97 * Math.pow(Math.sin(((deg - 8) / (degPeak - 8)) * Math.PI / 2), 1.45));
    return refPeak * Math.exp(-Math.pow((deg - degPeak) / 15, 1.85));
  };
  const rebLevel = 1 - rebPct / 100;
  const degSep = degPeak + 15 * Math.pow(-Math.log(Math.max(0.05, rebLevel)), 1 / 1.85);

  const xPeak = xOf(degPeak), xSep = xOf(degSep);
  const yLim = yOf(lim), yLo = yOf(bandLo), yPeak = yOf(refPeak), ySep = yOf(refPeak * rebLevel);
  const pts = [];
  for (let i = 0; i <= 96; i++) {
    const deg = (i / 96) * 140;
    pts.push(`${xOf(deg).toFixed(1)},${yOf(fAt(deg)).toFixed(1)}`);
  }
  const curveD = "M" + pts.join(" L");
  const areaD = `${curveD} L${xR},${yBot} L${xL},${yBot} Z`;
  const zCol = zone === "over" ? "var(--warn)" : zone === "low" ? "var(--cblue)" : "var(--gfill)";
  const zTone = zone === "over" ? "w" : zone === "low" ? "b" : "g";
  const zLbl = zone === "over" ? "OVER LIMIT → SLOWS" : zone === "low" ? "BELOW 75% → RAMPS" : `FAST ${s2} °/s`;
  const pillW = zone === "steady" ? 96 : 138;
  const pillX = Math.max(xL + 2, Math.min(xR - pillW - 2, xSep - pillW / 2));

  const pillSvg = sgDgPill(pillX, 4, pillW, zLbl, zTone);
  const asTag = `<text x="${(xL + 8)}" y="${(yTop + 13)}" fill="${asOn ? "var(--cblue)" : "var(--muted)"}" font-size="8.8" font-weight="${asOn ? "600" : "400"}" opacity="${asOn ? ".9" : ".6"}">Auto-Slow ${asOn ? "ON" : "OFF"}</text>`;

  svg.innerHTML =
    sgDgDefs("dl", xL, yTop, plotW, plotH)
    + sgDgGrid(xL, xR, yTop, yBot)
    + `<text x="${(xL - 6)}" y="${(yBot + 3)}" text-anchor="end" fill="var(--muted)" font-size="9">0g</text>`
    + `<text x="${((xL + xR) / 2).toFixed(1)}" y="193" text-anchor="middle" fill="var(--muted)" font-size="9">Tilt release progress →</text>`
    // Part 1: Slow start phase (left of separation)
    + `<g class="dg-p" data-p="1">`
    + `<rect class="dg-zone" clip-path="url(#dl-clip)" x="${xL}" y="${yTop}" width="${Math.max(4, xSep - xL).toFixed(1)}" height="${plotH}" fill="url(#dl-b)" opacity=".18"/>`
    + asTag
    + `<text x="${((xL + xSep) / 2).toFixed(1)}" y="${(yBot + 15)}" text-anchor="middle" fill="var(--cblue)" font-size="9.5" font-weight="600">Slow ${s1} °/s</text>`
    + `</g>`
    // Part 2: Force sweet spot / steady band + limit
    + `<g class="dg-p" data-p="2">`
    + `<rect class="dg-zone" clip-path="url(#dl-clip)" x="${xL}" y="${yLim.toFixed(1)}" width="${plotW}" height="${Math.max(2, yLo - yLim).toFixed(1)}" fill="url(#dl-band)" opacity=".20"/>`
    + (zone === "over" ? `<rect class="dg-zone" clip-path="url(#dl-clip)" x="${xL}" y="${yTop}" width="${plotW}" height="${Math.max(2, yLim - yTop).toFixed(1)}" fill="url(#dl-w)" opacity=".16"/>` : "")
    + `<line class="dg-stroke" x1="${xL}" y1="${yLim.toFixed(1)}" x2="${xR}" y2="${yLim.toFixed(1)}" stroke="var(--warn)" stroke-width="1.3" stroke-dasharray="4 3" opacity=".85"/>`
    + `<line class="dg-stroke" x1="${xL}" y1="${yLo.toFixed(1)}" x2="${xR}" y2="${yLo.toFixed(1)}" stroke="var(--gfill)" stroke-width="1.15" stroke-dasharray="3 3" opacity=".75"/>`
    + sgDgDot(xPeak, yPeak, zCol)
    + `<text x="${(xPeak + 10).toFixed(1)}" y="${Math.max(yTop + 12, yPeak - 4).toFixed(1)}" fill="${zCol}" font-size="9" font-weight="600">${Math.round(refPeak)}g</text>`
    + `<text x="${(xR - 8)}" y="${(yLim - 6).toFixed(1)}" text-anchor="end" fill="var(--warn)" font-size="9.2" font-weight="600">Limit ${lim}g</text>`
    + `<text x="${(xR - 8)}" y="${Math.min(yBot - 6, yLo + 12).toFixed(1)}" text-anchor="end" fill="var(--gtxt)" font-size="9">Sweet spot ${bandLo}–${lim}g</text>`
    + (yBot - yLim >= 11 ? `<text x="${(xL - 6)}" y="${(yLim + 3).toFixed(1)}" text-anchor="end" fill="var(--warn)" font-size="9" font-weight="600">${lim}g</text>` : "")
    + (yLo - yLim >= 11 && yBot - yLo >= 10 ? `<text x="${(xL - 6)}" y="${(yLo + 3).toFixed(1)}" text-anchor="end" fill="var(--gtxt)" font-size="9">${bandLo}g</text>` : "")
    + (zone !== "steady" ? pillSvg : "")
    + `</g>`
    // Part 3: Fast stage 2 after peel
    + `<g class="dg-p" data-p="3">`
    + `<rect class="dg-zone" clip-path="url(#dl-clip)" x="${xSep.toFixed(1)}" y="${yTop}" width="${Math.max(4, xR - xSep).toFixed(1)}" height="${plotH}" fill="url(#dl-g)" opacity=".14"/>`
    + `<line class="dg-stroke" x1="${xSep.toFixed(1)}" y1="25" x2="${xSep.toFixed(1)}" y2="${yBot}" stroke="url(#dl-gl)" stroke-width="1.6" stroke-linecap="round"/>`
    + sgDgDot(xSep, ySep, "var(--gfill)")
    + `<text x="${((xSep + xR) / 2).toFixed(1)}" y="${(yBot + 15)}" text-anchor="middle" fill="var(--gtxt)" font-size="9.5" font-weight="600">Fast stage 2 · ${s2} °/s →</text>`
    + (zone === "steady" ? pillSvg : "")
    + `</g>`
    // Peel force curve (always crisp foreground)
    + sgDgCurve(curveD, areaD, "dl");

  if ($("dldiagsub")) {
    const el = $("dldiagsub");
    el.textContent = zone === "over"
      ? `${Math.round(refPeak)} g > ${lim} g · slows next layer`
      : zone === "low"
        ? `${Math.round(refPeak)} g < ${bandLo} g · speeds up`
        : `${Math.round(refPeak)} g · sweet spot · keeps speed`;
    el.className = "dlpill" + (zone === "over" ? " red" : zone === "low" ? " lo" : "");
  }
  if ($("dlsteps")) {
    $("dlsteps").innerHTML =
      `<div class="dw-step" data-hl="1"><div class="dw-step-h"><i style="background:var(--cblue)"></i>1. Gentle start (${s1} °/s)</div><small>Pulls slowly while suction builds on the film.</small></div>`
      + `<div class="dw-step" data-hl="2"><div class="dw-step-h"><i style="background:var(--gfill)"></i>2. Force sweet spot (${bandLo}–${lim} g)</div><small>Too hard? Slows down. Very light? Speeds up.</small></div>`
      + `<div class="dw-step" data-hl="3"><div class="dw-step-h"><i style="background:${zCol}"></i>3. Fast finish (${s2} °/s)</div><small>Speeds up after peel · Auto-Slow ${asOn ? "ON" : "OFF"}.</small></div>`;
  }
}
// Shared hover / tap spotlight linking .dw-steps[data-for] cards to their SVG diagram
(function () {
  const setHl = (wrap, step) => {
    const svg = wrap && wrap.dataset.for ? $(wrap.dataset.for) : null;
    if (!svg) return;
    const hl = step ? step.dataset.hl : "";
    for (const s of wrap.querySelectorAll(".dw-step")) s.classList.toggle("hl", !!(hl && s === step));
    if (hl) svg.dataset.hl = hl; else delete svg.dataset.hl;
  };
  document.addEventListener("pointerover", e => {
    if (e.pointerType === "touch") return;
    const step = e.target.closest(".dw-steps[data-for] .dw-step[data-hl]");
    if (step) setHl(step.closest(".dw-steps[data-for]"), step);
  });
  document.addEventListener("pointerout", e => {
    if (e.pointerType === "touch") return;
    const wrap = e.target.closest(".dw-steps[data-for]");
    if (!wrap) return;
    if (e.relatedTarget && wrap.contains(e.relatedTarget)) {
      if (!e.relatedTarget.closest(".dw-step[data-hl]")) setHl(wrap, null);
    } else setHl(wrap, null);
  });
  document.addEventListener("click", e => {
    if (matchMedia("(hover: hover)").matches) return;
    const step = e.target.closest(".dw-steps[data-for] .dw-step[data-hl]");
    if (!step) return;
    const wrap = step.closest(".dw-steps[data-for]");
    const svg = $(wrap.dataset.for);
    if (!svg) return;
    setHl(wrap, svg.dataset.hl === step.dataset.hl ? null : step);
  });
})();
$("dlcard").addEventListener("click", e => {
  const b = e.target.closest("button[data-dl]"); if (!b || b.disabled || !DLS.d) return;
  dlStep(b.dataset.dl, +b.dataset.d);
});
$("dl-lim").addEventListener("input", () => dlDiagDraw());
$("dl-lim").addEventListener("change", () => {
  const v = parseFloat($("dl-lim").value); if (!DLS.d) return;
  DLS.d.lim = dlClamp("lim", isNaN(v) ? DLS.d.lim : v); DLS.dirty = true; dlRender();
});
async function dlSend(line, done) {
  DLS.busy = true; dlRender();
  try { await cmd(line); toast(done); return true; } catch (e) { toast("Dynamic lift: " + e.message, true); return false; }
  finally { DLS.busy = false; dlRender(); }
}
$("dlapply").addEventListener("click", async () => {
  const D = L && L.dl, d = DLS.d; if (!D || !d) return;
  if (await dlSend(dlLine(D.on, d), "Dynamic lift saved on the printer")) DLS.dirty = false;
});
$("dlreset").addEventListener("click", () => dlSend("dynlift reset", "Start speed reset to the lowest safe speed"));
$("dlas").addEventListener("change", () => {
  const on = $("dlas").checked ? 1 : 0;
  dlDiagDraw();
  dlSend("dynlift autoslow " + on, on ? "Auto-Slow on area jump enabled" : "Auto-Slow on area jump disabled");
});
if ($("dlsuc")) $("dlsuc").addEventListener("change", () => {
  const on = $("dlsuc").checked ? 1 : 0;
  dlSend("dynlift suction " + on, on ? "Suction Cup Protection enabled" : "Suction Cup Protection disabled (observe-only)");
});
if ($("traftmode")) $("traftmode").addEventListener("click", async e => {
  const b = e.target.closest("button[data-traft]"); if (!b) return;
  const ra = +b.dataset.traft ? 1 : 0;
  try { await sendManAdv({ra}, ra ? "Shared Auto-N raft detector enabled" : "Fixed N raft count enabled"); }
  catch (err) { toast("Raft mode: " + err.message, true); }
});
const wireManStep = (mId, pId, iId, key, lo, hi, stp, label) => {
  const apply = async v => {
    const val = Math.max(lo, Math.min(hi, Math.round(v)));
    if ($(iId)) $(iId).value = val;
    try { await sendManAdv({[key]: val}, `${label}: ${val}`); }
    catch (err) { toast(`${label}: ` + err.message, true); }
  };
  if ($(mId)) $(mId).addEventListener("click", () => apply((parseFloat($(iId).value) || lo) - stp));
  if ($(pId)) $(pId).addEventListener("click", () => apply((parseFloat($(iId).value) || lo) + stp));
  if ($(iId)) $(iId).addEventListener("change", () => apply(parseFloat($(iId).value) || lo));
};
wireManStep("trm", "trp", "tramp", "rr", 0, 10, 1, "Post-raft ramp (layers)");
wireManStep("dlstm", "dlstp", "dl-stress", "dlst", 80, 700, 20, "Stress budget (g/cm²)");
wireManStep("dlminm", "dlminp", "dlmin", "dlm", 10, 40, 2, "Min peel speed (°/s)");
wireManStep("dlrmpm", "dlrmpp", "dlramp", "dlr", 4, 15, 1, "Ramp-up speed (%)");
if ($("tretsqm") && $("tretsqp") && $("tret-sq")) {
  const applySq = async v => {
    let val = Math.round(v);
    if (val > 0 && val < 1500) val = v > (manAdv().rsq || 0) ? 1500 : 0;
    if (val > 6000) val = 6000;
    $("tret-sq").value = val;
    try { await sendManAdv({rsq: val}, val ? `Max return squish: ${val} g` : "Max return squish off"); }
    catch (err) { toast("Return squish: " + err.message, true); }
  };
  $("tretsqm").addEventListener("click", () => applySq((parseFloat($("tret-sq").value) || 0) - 250));
  $("tretsqp").addEventListener("click", () => applySq((parseFloat($("tret-sq").value) || 0) + 250));
  $("tret-sq").addEventListener("change", () => applySq(parseFloat($("tret-sq").value) || 0));
}
if ($("dlsmode")) $("dlsmode").addEventListener("click", async e => {
  const b = e.target.closest("button[data-dlsm]"); if (!b) return;
  const sm = +b.dataset.dlsm ? 1 : 0;
  try { await sendManAdv({dlsm: sm}, sm ? "Dynamic Lift: Stress budget mode (g/cm²)" : "Dynamic Lift: Fixed force mode (g)"); }
  catch (err) { toast("Force mode: " + err.message, true); }
});
if ($("dlneck")) $("dlneck").addEventListener("change", async () => {
  try { await sendManAdv({dln: $("dlneck").checked ? 1 : 0}, $("dlneck").checked ? "Support-Neck Guard enabled" : "Support-Neck Guard disabled"); }
  catch (err) { toast("Neck guard: " + err.message, true); }
});
if ($("dlaw")) $("dlaw").addEventListener("change", async () => {
  try { await sendManAdv({dlaw: $("dlaw").checked ? 1 : 0}, $("dlaw").checked ? "Static-peel Anti-Windup enabled" : "Static-peel Anti-Windup disabled"); }
  catch (err) { toast("Anti-Windup: " + err.message, true); }
});
if ($("tmanload")) $("tmanload").addEventListener("click", async e => {
  const b = e.target.closest("button[data-mload]"); if (!b) return;
  const pre = +b.dataset.mload;
  const presets = [
    {name: "Delicate", st: 320, r1: 72, r2: 120, t1: 120, t2: 42, min: 48, win: 14, reb: 40, dwg: 4.2, dww: 0.6, dwm: 0.7, dwmx: 45, egrad: 7.0, emx: 60, dlr: 6},
    {name: "Balanced", st: 480, r1: 100, r2: 140, t1: 140, t2: 56, min: 45, win: 11, reb: 35, dwg: 9.0, dww: 0.5, dwm: 0.5, dwmx: 45, egrad: 10.0, emx: 60, dlr: 8},
    {name: "Fast",     st: 640, r1: 128, r2: 144, t1: 144, t2: 68, min: 45, win: 9, reb: 32, dwg: 15.0, dww: 0.4, dwm: 0.4, dwmx: 30, egrad: 14.0, emx: 45, dlr: 12}
  ];
  const p = presets[pre]; if (!p) return;
  if (!await ask({title: `Load ${p.name} base into Manual?`, body: `Replaces your Manual Tilt, Dynamic Wait, Dynamic Lift, and Dynamic Tilt values with the <b>${p.name} (${p.st} g/cm²)</b> Physics v2 starting profile. Stays 100% Manual afterward.`, ok: `Load ${p.name}`})) return;
  const W = wait(), P = L && L.peel, n = 20;
  try {
    await sendManAdv({ra: 1, rr: 4, dwr: 1, dwa: 1, dws: 1, rsq: 3500, dlsm: 1, dlst: p.st, dln: 1, dlaw: 1, dlm: 10, dlr: p.dlr});
    if (W) {
      await cmd(waitLine(1, W.wh, p.dwg, p.dww, p.dwm, 1, 0, p.dwmx));
      await cmd(`waitearly ${n} ${p.egrad.toFixed(2)} ${p.dwm.toFixed(1)} ${p.emx.toFixed(1)}`);
    }
    const tv = [n, 100, 30, 30, 90, 30, 50, p.t1, p.t2, p.r1, p.r2, 30, 50];
    await cmd("tilt " + tv.join(" "));
    await cmd(`dynlift 1 4000 1 1`);
    if (P && P.ok) await cmd(spLine(1, {min: p.min, bl: n, win: p.win, grad: p.reb, vis: 1, snap: P.snap ? 1 : 0}));
    if (typeof DW !== "undefined") { DW.wasAuto = true; DW.sent = null; }
    TL.dirty = false; TL.nDirty = false; TL.nVal = null; TL.sent = false; TL.d = null; TL.html = {};
    DLS.dirty = false; DLS.d = null; DLS.html = "";
    if (typeof SPU !== "undefined") { SPU.dirty = false; SPU.d = null; }
    if (typeof waitRender === "function") waitRender(wait());
    tiltRender();
    dlRender();
    if (typeof spRender === "function") spRender();
    if (typeof tiltAutoRender === "function") tiltAutoRender();
    toast(`${p.name} base loaded into Manual`);
  } catch (err) { toast("Load base: " + err.message, true); }
});
function dlOpen(open) {
  if (open && !(L && L.dl)) return toast("Dynamic lift is not available (an older library)", true);
  DLS.open = open;
  if (open) tiltTab("dl", true);
  $("dlopen").setAttribute("aria-expanded", open);
}
$("dlopen").addEventListener("click", () => dlOpen(!DLS.open));
$("dlclose").addEventListener("click", () => dlOpen(false));
// ---------- Z monitor (sgzmon.c): live.json "zm" {now, n, max, ref, h: [[layer, z mm, step um | null] x14]}; read-only ----------
const ZM = {open: false, html: "", th: ""};
function zmChart(h) {
  // bars = the Z step per layer (um); dotted lines = the layer heights of the file (per layer, from the app's layer block, e[4]); bars thicker than the thinnest layer height are yellow, the thinnest ones green
  const lhs = [...new Set(h.map(e => e[4]).filter(v => v > 0))].sort((a, b) => a - b), low = lhs.length > 1 ? lhs[0] : 0;
  const st = h.map(e => e[2]).filter(v => v !== null), ymax = Math.max(...lhs.map(v => v * 1.4), ...st.map(v => Math.abs(v) * 1.1), 20), y = v => 60 - Math.max(0, v) / ymax * 52;
  let svg = `<svg viewBox="0 0 520 100" role="img" aria-label="Z step per layer of the last layers against the layer heights of the file, with the Z position under each bar"><line x1="0" y1="60.5" x2="480" y2="60.5" stroke="var(--axis)"/>`;
  for (const v of lhs) svg += `<line x1="0" y1="${y(v).toFixed(1)}" x2="480" y2="${y(v).toFixed(1)}" stroke="var(--ink2)" stroke-opacity=".8" stroke-dasharray="1.5 4" stroke-linecap="round" stroke-width="1.5"/><text x="483" y="${(y(v) + 3.5).toFixed(1)}" fill="var(--ink2)" font-size="9.5">${v} µm</text>`;
  h.forEach((e, i) => { const x = 2 + (14 - h.length + i) * 34.3, c = x + 15;
    if (e[2] !== null) svg += `<rect x="${x.toFixed(1)}" y="${y(e[2]).toFixed(1)}" width="30.3" height="${Math.max(1, 60 - y(e[2])).toFixed(1)}" fill="${low && e[4] > low ? "var(--cyellow)" : "var(--cgreen)"}"><title>layer ${e[0]}: height ${e[1].toFixed(3)} mm, ${e[3] ? "height above the floor contact" : "step"} ${e[2]} µm` + (e[4] ? `, file layer height ${e[4]} µm` : "") + `</title></rect>`;
    svg += `<text x="${c.toFixed(1)}" y="76" fill="var(--ink2)" font-size="9" text-anchor="middle">${e[1].toFixed(2)}</text><text x="${c.toFixed(1)}" y="90" fill="var(--muted)" font-size="9" text-anchor="middle">${e[0]}</text>`; });
  if (!h.length) svg += `<text x="240" y="38" fill="var(--muted)" font-size="12" text-anchor="middle">No layers yet this job</text>`;
  return svg + `<text x="484" y="76" fill="var(--ink2)" font-size="10">mm</text><text x="484" y="90" fill="var(--muted)" font-size="10">layer</text></svg>`;
}
function zmRender() {
  const Z = L && L.zm;
  if ($("fzm")) $("fzm").hidden = !Z;
  if (!ZM.open) return;
  if (!Z) { zmOpen(false); return; }
  const h = Z.h || [], e = h[h.length - 1], run = !!(L.job && L.job.active);
  $("zmstate").textContent = e ? `Layer ${e[0]} · height ${e[1].toFixed(3)} mm` : Z.now !== null ? `Plate at ${Z.now.toFixed(3)} mm (machine position)` : "Z not homed";
  $("zmpill").textContent = run ? "PRINTING" : "IDLE"; $("zmpill").className = "dlpill" + (run ? " on" : "");
  const html = `<div style="display:flex;justify-content:space-between;align-items:baseline;flex-wrap:wrap;gap:4px 12px"><span class="label">Z step per layer, last ${h.length || 14} layers</span></div>` +
    `<div style="margin-top:6px">${zmChart(h)}</div>`;
  if (ZM.html !== html) { $("zmstat").innerHTML = html; ZM.html = html; }
  const tl = `<div><b>${e ? e[1].toFixed(3) + " mm" : "–"}</b><span>print height after the last retract</span></div>` +
    `<div><b>${e && e[2] !== null ? e[2].toFixed(1) + " µm" : "–"}</b><span>${e && e[3] ? "height above the floor contact (first layer)" : "step from the layer before"}${e && e[4] ? " · file: " + e[4] + " µm" : ""}</span></div>` +
    `<div><b>${Z.n > 0 && e && e[4] ? "±" + Z.max.toFixed(1) + " µm" : "–"}</b><span>largest deviation from the file, this job</span></div>`;
  if (ZM.th !== tl) { $("zmtiles").innerHTML = tl; ZM.th = tl; }
}
function zmOpen(open) {
  if (open && !(L && L.zm)) return toast("Z monitor is not available (an older library)", true);
  ZM.open = open; $("zmcard").hidden = !open; if ($("zmopen")) $("zmopen").setAttribute("aria-expanded", open);
  if (open) { ZM.html = ZM.th = ""; zmRender(); }
}
if ($("zmopen")) $("zmopen").addEventListener("click", () => zmOpen(!ZM.open));
$("zmclose").addEventListener("click", () => zmOpen(false));

// ---------- Camera (sgcam on the printer, port 8091): fragmented MP4 over HTTP -> MediaSource; live view only while the printer is idle ----------
// The stream starts when the card opens (or the On / Off line is switched on) and ends when the card closes, it is switched off, the page
// closes or a print starts. Leaving the stream = aborting the fetch = sgcam closes the camera session (TEARDOWN) at once.
const CAM = {open: false, on: false, ac: null, avail: false, probed: 0, tabAuto: false};
const camBase = () => "http://" + location.hostname + ":8091";
function camUi(state, msg) {
  const st = $("camstate");
  st.textContent = state; st.className = "status" + (CAM.on ? " printing" : "");
  st.setAttribute("aria-checked", String(CAM.on));
  $("cammsg").textContent = msg || "";
  if (typeof wakeSyncAuto === "function") wakeSyncAuto();
}
async function camProbe() {                                   // is sgcam there? (shows the Camera button in the Developer card)
  CAM.probed = Date.now();
  try { const r = await fetch(camBase() + "/status", {cache: "no-store"}); CAM.avail = r.ok; } catch (e) { CAM.avail = false; }
  if ($("fcam")) $("fcam").hidden = !CAM.avail;
}
async function camStart() {
  if (CAM.on) return;
  const MS = window.MediaSource || window.ManagedMediaSource;
  if (!MS) {
    camUi("Off", "Camera: live video requires MediaSource or iOS 17.1+ ManagedMediaSource");
    return;
  }
  const v = $("camvid"), ac = new AbortController();
  CAM.on = true; CAM.ac = ac; camUi("On", "Connecting…");
  let objUrl = "", rd = null;
  try {
    const r = await fetch(camBase() + "/cam?print=1", {signal: ac.signal, cache: "no-store"});
    if (!r.ok) throw new Error((await r.text()) || r.status);
    const codec = r.headers.get("X-Codec") || "avc1.64001f", mime = `video/mp4; codecs="${codec}"`;
    if (typeof MS.isTypeSupported === "function" && !MS.isTypeSupported(mime)) {
      throw new Error(`unsupported codec (${codec})`);
    }
    const ms = new MS();
    const isManaged = typeof window.ManagedMediaSource !== "undefined" && ms instanceof window.ManagedMediaSource;
    const opened = new Promise((resolve, reject) => {
      const tmr = setTimeout(() => reject(new Error("video player timeout")), 10000);
      const done = fn => arg => { clearTimeout(tmr); ac.signal.removeEventListener("abort", onAbort); fn(arg); };
      const onAbort = () => done(reject)(new DOMException("Aborted", "AbortError"));
      ms.addEventListener("sourceopen", done(resolve), {once: true});
      ac.signal.addEventListener("abort", onAbort, {once: true});
    });
    if (isManaged) {
      v.disableRemotePlayback = true;
      v.srcObject = ms;
    } else {
      objUrl = URL.createObjectURL(ms);
      v.src = objUrl;
    }
    await opened;
    const sb = ms.addSourceBuffer(mime), q = [];
    const pump = () => { if (!q.length || sb.updating || ms.readyState !== "open") return; try { sb.appendBuffer(q.shift()); } catch (e) { q.length = 0; } };
    sb.addEventListener("updateend", () => {
      if (v.buffered.length) {
        const e = v.buffered.end(v.buffered.length - 1), s0 = v.buffered.start(0);
        if (e - v.currentTime > 1.5) v.currentTime = e - 0.3;                // stay at the live edge
        if (e - s0 > 20 && !sb.updating) { try { sb.remove(s0, e - 10); } catch (x) {} }
      }
      pump();
    });
    v.play().catch(() => {});
    camUi("On", "");
    rd = r.body.getReader();
    for (;;) { const {done, value} = await rd.read(); if (done) break; q.push(value); pump(); }
    let endMsg = "The stream ended";
    try {
      const sr = await fetch(camBase() + "/status", {signal: ac.signal, cache: "no-store"});
      if (sr.ok) { const sj = await sr.json(); if (sj && sj.busy) endMsg = "Switched to another device"; }
    } catch (x) {}
    camUi("Off", endMsg);
  } catch (e) {
    if (e.name !== "AbortError") camUi("Off", "Camera: " + e.message);
  } finally {
    try { ac.abort(); } catch (e) {}
    if (rd) try { rd.cancel().catch(() => {}); } catch (e) {}
    CAM.on = false; CAM.ac = null;
    try { v.pause(); v.srcObject = null; v.removeAttribute("src"); v.load(); } catch (e) {}
    if (objUrl) try { URL.revokeObjectURL(objUrl); } catch (e) {}
    if (CAM.open && !$("cammsg").textContent) camUi("Off", "");
    else camUi("Off", $("cammsg").textContent);
  }
}
function camStop() { if (CAM.ac) CAM.ac.abort(); }
function camOpen(open) {
  CAM.open = open; if (!open) { CAM.tabAuto = false; camFsExit(); }
  $("camcard").hidden = !open; if ($("camopen")) $("camopen").setAttribute("aria-expanded", open);
  if (open) { camUi("Off", ""); camStart(); } else camStop();
}
const CAM_FS = {parent: null, next: null};
const CAM_FS_ICO_IN = '<svg viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M3 8V3h5M17 8V3h-5M3 12v5h5M17 12v5h-5"/></svg>';
const CAM_FS_ICO_OUT = '<svg viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M8 3v5H3M12 3v5h5M8 17v-5H3M12 17v-5h5"/></svg>';
function camFsIsOn() {
  const st = $("camstage"), v = $("camvid");
  const fse = document.fullscreenElement || document.webkitFullscreenElement;
  return (!!fse && (fse === v || fse === st)) || !!(v && v.webkitDisplayingFullscreen) || !!(st && st.classList.contains("cam-fs"));
}
function camFsSync() {
  const b = $("camfs");
  if (!b) return;
  const on = camFsIsOn();
  b.setAttribute("aria-pressed", String(on));
  b.setAttribute("aria-label", on ? "Exit full screen" : "Full screen");
  b.innerHTML = on ? CAM_FS_ICO_OUT : CAM_FS_ICO_IN;
}
function camFsCss(on) {
  const st = $("camstage");
  if (!st) return;
  if (on && !st.classList.contains("cam-fs")) {
    CAM_FS.parent = st.parentNode; CAM_FS.next = st.nextSibling;
    document.body.appendChild(st);
    st.classList.add("cam-fs");
    document.body.style.overflow = "hidden";
  } else if (!on && st.classList.contains("cam-fs")) {
    st.classList.remove("cam-fs");
    if (CAM_FS.parent) CAM_FS.parent.insertBefore(st, CAM_FS.next);
    CAM_FS.parent = CAM_FS.next = null;
    document.body.style.overflow = "";
  }
  camFsSync();
}
function camFsExit() {
  const st = $("camstage"), v = $("camvid");
  const fse = document.fullscreenElement || document.webkitFullscreenElement;
  if (fse && (fse === v || fse === st)) {
    if (document.exitFullscreen) document.exitFullscreen().catch(() => {});
    else if (document.webkitExitFullscreen) document.webkitExitFullscreen();
  }
  if (v && v.webkitDisplayingFullscreen && typeof v.webkitExitFullscreen === "function") {
    try { v.webkitExitFullscreen(); } catch (e) {}
  }
  if (st && st.classList.contains("cam-fs")) camFsCss(false);
}
function camFsToggle() {
  const st = $("camstage"), v = $("camvid");
  if (!st || !v) return;
  if (camFsIsOn()) { camFsExit(); return; }
  if (typeof v.webkitEnterFullscreen === "function") {
    try { v.webkitEnterFullscreen(); return; } catch (e) {}
  }
  if (typeof v.requestFullscreen === "function") {
    v.requestFullscreen().catch(() => camFsCss(true));
    return;
  }
  if (typeof st.requestFullscreen === "function") {
    st.requestFullscreen().catch(() => camFsCss(true));
    return;
  }
  camFsCss(true);
}
if ($("camfs")) $("camfs").addEventListener("click", camFsToggle);
document.addEventListener("fullscreenchange", camFsSync);
document.addEventListener("webkitfullscreenchange", camFsSync);
if ($("camvid")) $("camvid").addEventListener("webkitendfullscreen", () => { if (CAM.on) $("camvid").play().catch(() => {}); camFsSync(); });
document.addEventListener("keydown", e => { if (e.key === "Escape" && $("camstage") && $("camstage").classList.contains("cam-fs")) camFsCss(false); });
if ($("camopen")) $("camopen").addEventListener("click", () => { CAM.tabAuto = false; camOpen(!CAM.open); });
$("camclose").addEventListener("click", () => camOpen(false));
$("camsw").addEventListener("change", () => { CAM.tabAuto = false; camOpen($("camsw").checked); });       // the Status card switch = opens the card and starts the stream / stops it and closes the card
{ const st = $("camstate"); st.dataset.tg = "1"; st.setAttribute("role", "switch"); st.tabIndex = 0;
  const go = () => { if (CAM.on) camStop(); else camStart(); };
  st.addEventListener("click", go);
  st.addEventListener("keydown", e => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); go(); } }); }
window.addEventListener("pagehide", camStop);
// Timelapse (sgcam GET /tl): the switch = the file TIMELAPSE on the printer (command "tl on|off", needs the login), read at the start of a job
const TLS = {last: null, t: 0, busy: false};
async function tlPoll() {
  TLS.t = Date.now();
  try {
    const j = await (await fetch(camBase() + "/tl", {cache: "no-store"})).json();
    TLS.last = j;
    if (!TLS.busy) $("tlsw").checked = !!j.on;
    const act = L && L.job && L.job.active && j.job && L.job.csv && L.job.csv.replace(/\.csv$/, "") === j.job;
    const lim = j.limit_mb ? ` · timelapses ${fmtSize(j.total_mb * 1048576)} of ${fmtSize(j.limit_mb * 1048576)}` : "";
    $("tlinfo").textContent = act ? `· recording: ${j.frames} pictures${j.skipped ? `, ${j.skipped} skipped` : ""}${j.failed ? `, ${j.failed} failed` : ""} · ${fmtSize(j.bytes)}` +
      (j.free_mb >= 0 ? ` · ${fmtSize(j.free_mb * 1048576)} free` : "") : "· one picture per layer, for the next jobs" + (j.free_mb >= 0 ? ` · ${fmtSize(j.free_mb * 1048576)} free` : "");
    $("tlinfo").textContent += lim;
    const tw = $("tlwarn");
    tw.hidden = !j.deleted;
    if (j.deleted) tw.textContent = `⚠ Timelapse limit ${fmtSize(j.limit_mb * 1048576)} reached: the oldest timelapse${j.deleted > 1 ? "s were" : " was"} deleted (${j.deleted}, last: ${j.last_deleted})`;
  } catch (e) { $("tlinfo").textContent = "· not available"; }
}
$("tlsw").addEventListener("change", async () => {
  TLS.busy = true; const want = $("tlsw").checked;
  try { await cmd(want ? "tl on" : "tl off"); toast(want ? "Timelapse on: it records the next job" : "Timelapse off"); }
  catch (e) { toast("Timelapse: " + e.message, true); $("tlsw").checked = !want; }
  TLS.busy = false; tlPoll();
});
setInterval(() => {
  $("camrow").hidden = !CAM.avail; $("camsw").checked = CAM.open;
  if (!CAM.probed || (!CAM.avail && Date.now() - CAM.probed > 30000)) camProbe();
  if (CAM.open && CAM.avail && Date.now() - TLS.t > 3000) tlPoll();
}, 1000);
// ---------- X Move (manual tilt, a test tool): "xmove DEG", 0-140, printer idle only ----------
const XM = {open: false, sel: "c", val: null, busy: false};
const xmClamp = v => Math.max(0, Math.min(140, v));
function xmOpen(open) {
  if (open && !(L && L.xm)) return toast("Tilt Move is not available (an older library)", true);
  XM.open = open; $("xmcard").hidden = !open; if ($("xmopen")) $("xmopen").setAttribute("aria-expanded", open);
  if (open) { XM.val = null; xmRender(); }
}
function xmTrack(pos) {
  const x = 2 + xmClamp(pos) / 140 * 516;
  return `<svg viewBox="0 0 520 44" role="img" aria-label="Tilt position ${pos.toFixed(1)} degrees of 140"><rect x="2" y="14" width="516" height="8" rx="4" fill="var(--btnbg)"/>` +
    `<rect x="2" y="14" width="${(x - 2).toFixed(1)}" height="8" rx="4" fill="var(--cgreen)" opacity=".75"/><circle cx="${x.toFixed(1)}" cy="18" r="9" fill="var(--cgreen)"/>` +
    `<text x="2" y="42" fill="var(--ink2)" font-size="11">0°</text><text x="259" y="42" fill="var(--ink2)" font-size="11" text-anchor="middle">70°</text><text x="518" y="42" fill="var(--ink2)" font-size="11" text-anchor="end">140°</text></svg>`;
}
function xmRender() {
  const X = L && L.xm, ok = !!(X && X.idle) && !XM.busy && !(X && X.busy);
  $("xmqwrap").hidden = !(X && X.qok);
  if (X && X.qok) { $("xmqsw").checked = !!X.qf; $("xmqsw").disabled = !ok; }
  if (!XM.open) return;
  $("xmnow").textContent = X ? X.pos.toFixed(1) + "°" : "–";
  const moving = !!(X && X.busy) || XM.busy;
  $("xmpill").textContent = !X ? "N/A" : moving ? "MOVING" : X.idle ? "IDLE" : "LOCKED";
  $("xmpill").className = "dlpill" + (moving ? " red" : X && X.idle ? " on" : "");
  $("xmsub").textContent = !X ? "not available (an older library)" : X.idle ? "now · tilt position (0° = vat flat, 140° = fully tilted)" : `locked: ${X.why}`;
  const tr = X ? xmTrack(X.pos) : ""; if ($("xmtrack").innerHTML !== tr) $("xmtrack").innerHTML = tr;
  if (XM.val === null && X) XM.val = xmClamp(Math.round(X.pos / 2) * 2);
  if (document.activeElement !== $("xmval") && XM.val !== null) $("xmval").value = +XM.val.toFixed(1);
  for (const b of $("xmseg").querySelectorAll("button")) { b.classList.toggle("on", b.dataset.xm === XM.sel); b.disabled = !ok; }
  for (const id of ["xmminus", "xmplus", "xmgo", "xmval"]) $(id).disabled = !ok;
}
async function xmGo(deg) {
  deg = Math.round(xmClamp(deg) * 10) / 10; XM.val = deg;
  XM.busy = true; xmRender();
  try { await cmd("xmove " + deg); } catch (e) { toast("Tilt Move: " + e.message, true); }
  XM.busy = false; xmRender();
}
$("xmseg").addEventListener("click", e => {
  const b = e.target.closest("button[data-xm]"); if (!b || b.disabled) return;
  XM.sel = b.dataset.xm;
  if (b.dataset.xm !== "c") xmGo(+b.dataset.xm); else xmRender();
});
$("xmminus").addEventListener("click", () => { XM.sel = "c"; xmGo((XM.val === null ? 0 : XM.val) - 2); });
$("xmplus").addEventListener("click", () => { XM.sel = "c"; xmGo((XM.val === null ? 0 : XM.val) + 2); });
$("xmgo").addEventListener("click", () => { XM.sel = "c"; const v = parseFloat($("xmval").value); if (isNaN(v)) return toast("Tilt Move: type an angle from 0 to 140", true); xmGo(v); });
$("xmval").addEventListener("keydown", e => { if (e.key === "Enter") $("xmgo").click(); });
if ($("xmopen")) $("xmopen").addEventListener("click", () => xmOpen(!XM.open));
$("xmclose").addEventListener("click", () => xmOpen(false));
$("xmqsw").addEventListener("change", async () => {
  const on = $("xmqsw").checked ? 1 : 0;
  XM.busy = true; xmRender();
  try {
    const r = await cmd("quiettilt " + on);
    if (r && r.res) toast(r.res);
  } catch (e) { toast("Quiet Tilt PWM: " + e.message, true); }
  XM.busy = false; xmRender();
});

// ---------- Z Single Rise (sgzlift.c): "zlift on|off" / "zlift ON SPEED" ----------
const ZL = {busy: false, dirty: false, spd: 1.0};
const zlClamp = v => Math.round(Math.max(0.05, Math.min(5.0, v)) * 100) / 100;
function zlRender() {
  const Z = L && L.zl, row = $("zlrow");
  if (!row) return;
  row.hidden = !Z;
  if (!Z) return;
  if (!ZL.dirty) ZL.spd = Z.spd;
  $("zlon").checked = !!Z.on;
  $("zlon").disabled = ZL.busy;
  if (document.activeElement !== $("zlspd")) $("zlspd").value = ZL.spd.toFixed(ZL.spd < 0.2 ? 2 : 1);
  $("zlstep").classList.toggle("dis", !Z.on || ZL.busy);
  $("zlm").disabled = $("zlp").disabled = $("zlspd").disabled = !Z.on || ZL.busy;
  $("zlapply").hidden = !ZL.dirty;
  $("zlapply").disabled = ZL.busy;
  $("zlsub").textContent = Z.n > 0
    ? `Active · ${Z.n} layer${Z.n === 1 ? "" : "s"} lifted smoothly (last L${Z.layer}: +${Z.step.toFixed(2)} mm)`
    : "Smooth 1-step plate lift instead of factory 2-step (layers > 0.05 mm)";
}
$("zlon").addEventListener("change", async () => {
  const on = $("zlon").checked ? 1 : 0;
  ZL.busy = true; zlRender();
  try {
    const r = await cmd("zlift " + (on ? "on" : "off"));
    if (r && r.res && r.res !== "ok") toast(r.res, true);
  } catch (e) { toast("Z Single Rise: " + e.message, true); }
  ZL.busy = false; zlRender();
});
function zlStep(d) {
  const step = ZL.spd < 0.2 || (d < 0 && ZL.spd <= 0.2) ? 0.05 : 0.1;
  ZL.spd = zlClamp(ZL.spd + d * step);
  ZL.dirty = !(L && L.zl && Math.abs(ZL.spd - L.zl.spd) < 0.005);
  $("zlspd").value = ZL.spd.toFixed(ZL.spd < 0.2 ? 2 : 1);
  zlRender();
}
$("zlm").addEventListener("click", () => zlStep(-1));
$("zlp").addEventListener("click", () => zlStep(1));
$("zlspd").addEventListener("input", () => {
  const v = parseFloat($("zlspd").value);
  if (!isNaN(v)) { ZL.spd = zlClamp(v); ZL.dirty = !(L && L.zl && Math.abs(ZL.spd - L.zl.spd) < 0.005); }
  $("zlapply").hidden = !ZL.dirty;
});
$("zlspd").addEventListener("keydown", e => { if (e.key === "Enter" && !$("zlapply").hidden) $("zlapply").click(); });
$("zlapply").addEventListener("click", async () => {
  const v = parseFloat($("zlspd").value);
  if (isNaN(v) || v < 0.05 || v > 5.0) return toast("Z Single Rise speed must be 0.05–5.0 mm/s", true);
  ZL.spd = zlClamp(v);
  ZL.busy = true; zlRender();
  try {
    const r = await cmd("zlift speed " + ZL.spd);
    if (r && r.res && r.res !== "ok") toast(r.res, true);
    else { ZL.dirty = false; toast("Z Single Rise: " + ZL.spd + " mm/s"); }
  } catch (e) { toast("Z Single Rise: " + e.message, true); }
  ZL.busy = false; zlRender();
});

// ---------- Custom Print Loop (sgcpl.c): "cpl on|off" (Z-Control stays CLI/code-only until further tested) ----------
const CPL = {busy: false};
const CPL_MP_NAMES = ["1-pass", ".lumen", "Multi-Expo", "Anti-Warp", "EFC 2-Stage"];
function cplRender() {
  const card = $("cplcard");
  if (!card) return;
  const C = L && L.cpl, authed = typeof isLoggedIn === "function" ? isLoggedIn() : true;
  const pill = $("cplpill"), st = $("cplstate"), sub = $("cplsub"), sw = $("cplsw");
  if (!C) {
    st.textContent = "Unavailable";
    sub.textContent = "Custom Print Loop is not active in this firmware build";
    pill.textContent = "N/A"; pill.className = "dlpill";
    sw.checked = false; sw.disabled = true;
    return;
  }
  const on = !!C.on, hook = !!C.hook, hasErr = (C.err || 0) !== 0 || (C.ab || 0) > 0;
  sw.checked = on;
  sw.disabled = CPL.busy || !authed;
  if (hook) {
    const mp = CPL_MP_NAMES[C.mp || 0] || "1-pass";
    st.textContent = C.l >= 0 ? `Active · Layer ${C.l + 1}` : "Active";
    sub.textContent = `Hooked in print loop · mode: ${mp}`;
    pill.textContent = hasErr ? `ERR ${C.err}` : "LIVE";
    pill.className = "dlpill " + (hasErr ? "red" : "on");
  } else if (on) {
    st.textContent = "Armed";
    sub.textContent = "Will hook automatically when the next print starts";
    pill.textContent = "ARMED";
    pill.className = "dlpill lo";
  } else {
    st.textContent = "Off";
    sub.textContent = "Stock print loop active · opt-in deterministic 40 Hz layer loop";
    pill.textContent = "OFF";
    pill.className = "dlpill";
  }
  $("cpl-wms").textContent = C.w_ms > 0 ? (C.w_ms / 1000).toFixed(2) + " s" : "–";
  $("cpl-lp").textContent = `${C.done || 0} / ${C.pass || 0}`;
  $("cpl-peel").textContent = `${C.peel || 0}`;
  const LA = L && L.la;
  const laAct = !!(LA && LA.act && LA.src && LA.src !== "none");
  $("cpl-la").textContent = laAct ? `${String(LA.src).toUpperCase()} · +${LA.ahead || 0}` : "SPI";
  $("cpl-err").textContent = `${C.fb || 0} / ${C.err || 0}`;
  if ($("cpl-mode")) $("cpl-mode").textContent = hook ? (CPL_MP_NAMES[C.mp || 0] || "1-pass") : (on ? "Armed" : "Stock");
  const labox = $("cpl-labox");
  if (labox) {
    if (laAct) {
      const src = String(LA.src).toUpperCase();
      const sc = LA.scan >= 0 ? LA.scan + 1 : 0, tot = LA.tot || 0, fl = LA.fl || 0;
      const tags = [];
      if ((fl & 1) && LA.re >= 0) tags.push(`Raft exit L${LA.re + 1}`);
      if (fl & 2) tags.push("Neck ahead");
      if (fl & 4) tags.push("Overhang");
      if (fl & 8) tags.push("Cavity");
      if (fl & 16) tags.push("Area jump");
      $("cpl-latitle").textContent = `Lookahead ${src} · Scanned L${sc}${tot ? " / " + tot : ""} (+${LA.ahead || 0} ahead)`;
      $("cpl-lasub").textContent = `SPI verified: ${LA.chk || 0} (${LA.mis || 0} mismatch, max Δ${(LA.mdcm2 || 0).toFixed(2)} cm²) · Used: ${LA.used || 0} layers`;
      const lp = $("cpl-lapill");
      lp.textContent = (LA.mis || 0) >= 3 ? "SPI FALLBACK" : (tags.length ? tags.join(" · ") : "CLEAR");
      lp.className = "dlpill " + ((LA.mis || 0) >= 3 ? "red" : (tags.length ? "lo" : "on"));
      labox.hidden = false;
    } else {
      labox.hidden = true;
    }
  }
}
if ($("cplsw")) {
  $("cplsw").addEventListener("change", async () => {
    const on = $("cplsw").checked;
    CPL.busy = true; cplRender();
    try {
      const r = await cmd(on ? "cpl on" : "cpl off");
      if (r && r.res) toast(r.res, /^error:/i.test(r.res));
    } catch (e) { toast("Custom Print Loop: " + e.message, true); }
    CPL.busy = false; cplRender();
  });
}

// ---------- Wait Times Testing (sgwtest.c): "wtest start H N" / "wtest stop"; logs in sglog/waittest ----------
const WT = {open: false, busy: false, logs: [], sel: new Set(), logT: 0, st: -1, init: false, dir: SGLOG + "waittest/"};
const WTPH = {prep: "Preparing", calibrate: "Calibrating (zero in air)", probe: "Probing for the resin", level: "Levelling", release: "Release", "return": "Return",
              wait: "Waiting for the resin", end: "Finishing", abort: "Stopping"};
const wtH = () => Math.round(Math.max(0.01, +$("wth").value || 0.05) * 1000) / 1000;
const wtN = () => Math.max(1, Math.min(999, Math.floor(+$("wtn").value) || 20));
function wtOpen(open) {
  if (open && !(L && L.wt)) return toast("Wait Times Testing is not available (an older library)", true);
  WT.open = open; $("wtcard").hidden = !open; if ($("wtopen")) $("wtopen").setAttribute("aria-expanded", open);
  if (open) { WT.init = false; wtLoadLogs(); wtRender(); }
}
async function wtLoadLogs() {
  WT.logT = Date.now();
  try {
    WT.logs = (await listDir(WT.dir)).filter(f => f.size >= 0 && /^waittest_\d\.\d{3}mm_.+\.csv$/.test(f.name)).sort((a, b) => b.mtime - a.mtime);
  } catch (e) { WT.logs = []; }
  for (const n of [...WT.sel]) if (!WT.logs.some(f => f.name === n)) WT.sel.delete(n);
  wtRenderLogs();
}
function wtRunFile() { const T = L && L.wt; return T && T.st === 1 ? T.file : ""; }
function wtRenderLogs() {
  const run = wtRunFile(), tot = WT.logs.reduce((a, f) => a + f.size, 0);
  $("wtlogsub").textContent = WT.logs.length ? `sglog/waittest · ${WT.logs.length} file${WT.logs.length === 1 ? "" : "s"} · ${fmtSize(tot)}` : "";
  $("wtlogs").innerHTML = WT.logs.length ? WT.logs.map(f => {
    const h = f.name.match(/^waittest_(\d\.\d{3})mm_/)[1], isRun = f.name === run, sel = WT.sel.has(f.name);
    return `<li><input type="checkbox" data-n="${esc(f.name)}" ${sel ? "checked" : ""} ${isRun ? "disabled" : ""} aria-label="Select ${esc(f.name)}">
      <div><div class="fn">${esc(f.name)}${isRun ? ' <span class="pill">running</span>' : ""}</div><div class="sub">layer height ${h} mm · ${hDate(f.mtime)} · ${fmtSize(f.size)}</div></div>
      <a class="ib" href="${WT.dir + encodeURIComponent(f.name)}" download="${esc(f.name)}" data-tip-t="Download Log" aria-label="Download ${esc(f.name)}">⬇</a></li>`;
  }).join("") : '<li class="empty">No test logs on the printer yet.</li>';
  const n = WT.sel.size;
  $("wtdl").textContent = n ? `Download ${n}` : "Download"; $("wtdl").disabled = !n;
  $("wtdel").textContent = n ? `Delete ${n}` : "Delete"; $("wtdel").disabled = !n;
}
function wtChart(T) {
  const slots = Math.max(1, Math.min(T.n, 60)), first = Math.max(0, T.res.length + (T.ph === "wait" ? 1 : 0) - slots), X0 = 28, X1 = 514, Y0 = 100, YT = 8;
  const cur = T.st === 1 && T.ph === "wait" ? T.el : -1, vals = T.res.slice(first);
  const vmax = Math.max(10, ...vals, cur), ymax = Math.ceil(vmax * 1.1 / 10) * 10, bw = (X1 - X0) / slots;
  const y = v => Y0 - (Y0 - YT) * Math.min(v, ymax) / ymax;
  let o = `<line x1="${X0}" y1="${Y0}" x2="${X1}" y2="${Y0}" stroke="var(--line)"/><text x="2" y="${Y0 + 3}">0</text><text x="2" y="${y(ymax) + 8}">${ymax} s</text>`;
  vals.forEach((v, i) => { o += `<rect x="${(X0 + i * bw + 1).toFixed(1)}" y="${y(v).toFixed(1)}" width="${Math.max(1, bw - 2).toFixed(1)}" height="${(Y0 - y(v)).toFixed(1)}" fill="var(--cgreen)"/><rect class="wtbar" data-tip="Layer ${first + i + 1}: ${v.toFixed(1)} s" x="${(X0 + i * bw).toFixed(1)}" y="${YT}" width="${bw.toFixed(1)}" height="${Y0 - YT}" fill="transparent"/>`; });
  if (cur >= 0) { const i = vals.length; o += `<rect x="${(X0 + i * bw + 1).toFixed(1)}" y="${y(cur).toFixed(1)}" width="${Math.max(1, bw - 2).toFixed(1)}" height="${(Y0 - y(cur)).toFixed(1)}" fill="var(--cblue)" opacity=".75"/><rect class="wtbar" data-tip="Layer ${first + i + 1}: ${cur.toFixed(1)} s (running)" x="${(X0 + i * bw).toFixed(1)}" y="${YT}" width="${bw.toFixed(1)}" height="${Y0 - YT}" fill="transparent"/>`; }
  const step = slots > 30 ? 10 : slots > 12 ? 5 : 1;
  for (let i = 0; i < slots; i++) if ((first + i + 1) % step === 0 || i === 0) o += `<text x="${(X0 + i * bw + bw / 2).toFixed(1)}" y="${Y0 + 12}" text-anchor="middle">${first + i + 1}</text>`;
  return o;
}
function wtRender() {
  const T = L && L.wt;
  if ($("fwt")) $("fwt").hidden = !T;
  if (!T) { if (WT.open) wtOpen(false); return; }
  if (T.st !== WT.st) { if (WT.st === 1) wtLoadLogs(); WT.st = T.st; }
  if (!WT.open) return;
  const run = T.st === 1, locked = !run && !!T.why;
  if (!WT.init) { WT.init = true; try { if (localStorage.sgwth) $("wth").value = localStorage.sgwth; if (localStorage.sgwtn) $("wtn").value = localStorage.sgwtn; } catch (e) {} if (!run && T.h > 0) { /* keep the typed values */ } }
  $("wtstate").textContent = run ? (T.ph === "wait" || T.ph === "return" || T.ph === "release" ? `Layer ${T.layer + 1} of ${T.n} · ${(WTPH[T.ph] || T.ph).toLowerCase()}` : WTPH[T.ph] || T.ph)
    : T.st === 2 ? "Finished" : T.st === 3 ? "Stopped" : locked ? "Locked" : "Ready";
  $("wtsub").textContent = run ? `layer height ${T.h.toFixed(3)} mm · plate at ${T.z.toFixed(2)} mm · tilt ${T.x.toFixed(0)}°`
    : T.st === 2 ? `${T.res.length} layers · longest wait ${Math.max(0, ...T.res).toFixed(1)} s · shortest ${T.res.length ? Math.min(...T.res).toFixed(1) : "–"} s`
    : T.st === 3 && T.msg ? T.msg : locked ? T.why : "Dry run, no UV · no maximum wait";
  $("wtpill").textContent = run ? "RUNNING" : locked ? "LOCKED" : "IDLE";
  $("wtpill").className = "dlpill" + (run ? " red" : locked ? "" : " on");
  const ph = T.ph, order = ["calibrate", "probe", "level"], idx = order.indexOf(ph === "prep" ? "calibrate" : ph);
  $("wtchips").hidden = !run;
  if (run) $("wtchips").innerHTML = order.map((p, i) => `<span class="${ph === "prep" ? "" : i < idx || idx < 0 ? "done" : i === idx ? "now" : ""}">${p[0].toUpperCase() + p.slice(1)}</span>`).join("") +
    `<span class="${idx < 0 && ph !== "prep" ? "now" : ""}">Layers ${T.layer + 1} / ${T.n}</span>`;
  $("wtlive").hidden = !(run && ph === "wait");
  if (run && ph === "wait") $("wtlive").innerHTML = `<div><b>${T.el.toFixed(1)}</b><small>s since the retract</small></div><div><b style="font-size:22px">${T.g >= 0 ? T.g.toFixed(2) : "–"}</b><small>g between the last two ${Math.min(T.win, 380).toFixed(0)} s averages (needs &lt; ${T.grad.toFixed(2)})${T.g < 0 ? " · needs " + (2 * Math.min(T.win, 380)).toFixed(0) + " s of readings" : ""}</small></div>`;
  const showChart = run || T.st === 2 || T.st === 3 && T.res.length;
  $("wtchart").style.display = showChart ? "block" : "none"; if (showChart) { const c = wtChart(T); if ($("wtchart").innerHTML !== c) $("wtchart").innerHTML = c; }
  $("wtset").textContent = `Settled when the average of the last ${Math.min(T.win, 380).toFixed(0)} s differs from the average of the ${Math.min(T.win, 380).toFixed(0)} s before by less than ${T.grad.toFixed(2)} g (the Dynamic wait window and change values) · at least ${(2 * Math.min(T.win, 380)).toFixed(0)} s · no maximum wait · the minimum wait is not used · tilt always 36°/s, Continuous heating as set` + (run && T.file ? ` · log ${T.file}` : "");
  const off = run || locked || WT.busy;
  for (const id of ["wth", "wtn", "wthm", "wthp", "wtnm", "wtnp"]) $(id).disabled = run;
  for (const b of $("wtpre").querySelectorAll("button")) { b.disabled = run; b.classList.toggle("on", Math.abs(+b.dataset.h - wtH()) < 0.0005); }
  $("wtgo").textContent = run ? "Stop test" : "Start test"; $("wtgo").className = "btn " + (run ? "danger" : "primary");
  $("wtgo").disabled = WT.busy || (!run && locked);
  if (T.st === 1 || Date.now() - WT.logT > 15000) { if (T.st === 1 && Date.now() - WT.logT > 5000 || T.st !== 1) wtLoadLogs(); }
}
(() => {
  const tip = document.createElement("div");
  tip.style.cssText = "position:fixed;z-index:9999;pointer-events:none;padding:3px 8px;border-radius:6px;font-size:12px;background:var(--card,#222);color:var(--ink,#fff);border:1px solid var(--line,#555);box-shadow:0 2px 8px rgba(0,0,0,.4);display:none;white-space:nowrap";
  document.body.appendChild(tip);
  const ch = $("wtchart");
  ch.addEventListener("mousemove", e => { const r = e.target.closest && e.target.closest(".wtbar"); if (!r) { tip.style.display = "none"; return; }
    tip.textContent = r.dataset.tip; tip.style.display = "block"; tip.style.left = Math.min(e.clientX + 12, innerWidth - tip.offsetWidth - 4) + "px"; tip.style.top = (e.clientY - 30) + "px"; });
  ch.addEventListener("mouseleave", () => { tip.style.display = "none"; });
})();
function wtSave() { try { localStorage.sgwth = $("wth").value; localStorage.sgwtn = $("wtn").value; } catch (e) {} }
if ($("wtopen")) $("wtopen").addEventListener("click", () => wtOpen(!WT.open));
$("wtclose").addEventListener("click", () => wtOpen(false));
$("wthm").addEventListener("click", () => { $("wth").value = (Math.max(0.01, wtH() - (wtH() > 0.2 ? 0.1 : 0.005))).toFixed(3); wtSave(); wtRender(); });
$("wthp").addEventListener("click", () => { $("wth").value = (wtH() + (wtH() >= 0.2 ? 0.1 : 0.005)).toFixed(3); wtSave(); wtRender(); });
$("wth").addEventListener("change", () => { $("wth").value = wtH().toFixed(3); wtSave(); wtRender(); });
$("wtnm").addEventListener("click", () => { $("wtn").value = Math.max(1, wtN() - 1); wtSave(); });
$("wtnp").addEventListener("click", () => { $("wtn").value = Math.min(999, wtN() + 1); wtSave(); });
$("wtn").addEventListener("change", () => { $("wtn").value = wtN(); wtSave(); });
$("wtpre").addEventListener("click", e => { const b = e.target.closest("button[data-h]"); if (!b || b.disabled) return; $("wth").value = (+b.dataset.h).toFixed(3); wtSave(); wtRender(); });
$("wtgo").addEventListener("click", async () => {
  const T = L && L.wt; if (!T) return;
  if (T.st === 1) {
    try { await cmd("wtest stop"); toast("Stopping the test: the plate goes up to 50 mm"); } catch (e) { toast("Wait test: " + e.message, true); }
    return;
  }
  const h = wtH(), n = wtN();
  if (!await ask({title: "Start the wait test?", body: `Layer height <b>${h.toFixed(3)} mm</b>, <b>${n}</b> layers, no UV.<ul style="margin: 8px 0 0; padding-left: 18px"><li>Resin in the vat, build plate fitted and tight, lid closed</li><li>The plate goes down into the resin and presses on the vat floor (levelling), then the tilt works every layer</li><li>There is no maximum wait: Stop ends the test</li></ul>`, ok: "Start test"})) return;
  WT.busy = true; wtRender();
  try { await cmd(`wtest start ${h.toFixed(3)} ${n}`); toast("Wait test started"); } catch (e) { toast("Wait test: " + e.message, true); }
  WT.busy = false; wtRender();
});
$("wtlogs").addEventListener("change", e => {
  const c = e.target.closest("input[data-n]"); if (!c) return;
  c.checked ? WT.sel.add(c.dataset.n) : WT.sel.delete(c.dataset.n); wtRenderLogs();
});
$("wtdl").addEventListener("click", async () => {
  for (const n of [...WT.sel]) {
    const a = document.createElement("a"); a.href = WT.dir + encodeURIComponent(n); a.download = n;
    document.body.appendChild(a); a.click(); a.remove();
    await new Promise(res => setTimeout(res, 400));
  }
});
$("wtdel").addEventListener("click", async () => {
  const sel = WT.logs.filter(f => WT.sel.has(f.name) && f.name !== wtRunFile()); if (!sel.length) return;
  const list = sel.slice(0, 12).map(f => `<li>${esc(f.name)} · ${fmtSize(f.size)}</li>`).join("") + (sel.length > 12 ? `<li>… and ${sel.length - 12} more</li>` : "");
  if (!await ask({title: `Delete ${sel.length} test log${sel.length === 1 ? "" : "s"}?`, body: `${fmtSize(sel.reduce((a, f) => a + f.size, 0))} will be freed. This cannot be undone.<ul style="margin: 8px 0 0; padding-left: 18px">${list}</ul>`,
      ok: `Delete ${sel.length}`, danger: true})) return;
  try {
    const r = await helper("/api/wtdel", sel.map(x => x.name).join("\n"));
    toast(`Deleted ${r.deleted} test log${r.deleted === 1 ? "" : "s"}` + (r.skipped ? `, ${r.skipped} skipped` : ""));
  } catch (e) { toast("Delete failed: " + e.message, true); }
  WT.sel.clear(); wtLoadLogs();
});

