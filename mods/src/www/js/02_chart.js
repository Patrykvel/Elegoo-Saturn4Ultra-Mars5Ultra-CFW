function niceStep(span, n) { const raw = span / n, p = Math.pow(10, Math.floor(Math.log10(raw)));
  return [1, 2, 2.5, 5, 10].map(m => m * p).find(s => s >= raw); }

// Shared Force-Chart visual effects (Single Source of Truth for Overview & Telemetry)
const SGChartFx = {
  STAGES: [
    ["Lift", "st0", "LIFT"],
    ["Retract", "st1", "RETRACT"],
    ["Wait before exposure", "st2", "WAIT"],
    ["Exposure", "st3", "EXPOSURE"],
    ["Wait after exposure", "st4", "REST"]
  ],
  STAGE_OF: {
    lift: 0, release: 0,
    drop: 1, settle: 1, retract: 1,
    layer: 2, wait: 2,
    exposure: 3, expose: 3,
    rest: 4
  },
  drawStages(c, r, segs, colors, yline, font) {
    if (!segs.length) return;
    c.save();
    c.beginPath(); c.rect(r.x, r.y, r.w, r.h); c.clip();
    c.textAlign = "center"; c.textBaseline = "top";
    c.font = "bold 10px " + (font || "Roboto, system-ui, sans-serif");
    for (let k = 0; k < segs.length; k++) {
      const g = segs[k], x0 = Math.max(r.x, g[1]), x1 = Math.min(r.x + r.w, g[2]);
      if (g[0] >= 0 && x1 > x0) {
        c.globalAlpha = 0.15;
        c.fillStyle = colors[g[0]];
        c.fillRect(x0, r.y, x1 - x0, r.h);
        c.globalAlpha = 1;
        if (x1 - x0 > 34) {
          c.fillStyle = colors[g[0]];
          c.fillText(this.STAGES[g[0]][2], (x0 + x1) / 2, r.y + 3);
        }
      }
      if (k && g[1] > r.x && g[1] < r.x + r.w) {
        c.strokeStyle = yline; c.lineWidth = 1; c.setLineDash([2, 3]);
        c.beginPath(); c.moveTo(Math.round(g[1]) + 0.5, r.y); c.lineTo(Math.round(g[1]) + 0.5, r.y + r.h); c.stroke();
        c.setLineDash([]);
      }
    }
    c.restore();
  },
  drawDlLimit(c, r, yLim, yBand, dlLim, warnCol, font) {
    const col = warnCol || "#f59e0b";
    const yTop = Math.max(r.y, yBand), yBot = Math.min(r.y + r.h, yLim);
    c.save();
    if (yBot > yTop) {
      c.fillStyle = col + "18";
      c.fillRect(r.x, yTop, r.w, yBot - yTop);
    }
    if (yLim >= r.y && yLim <= r.y + r.h) {
      c.strokeStyle = col; c.lineWidth = 1.25; c.setLineDash([5, 4]);
      c.beginPath(); c.moveTo(r.x, Math.round(yLim) + 0.5); c.lineTo(r.x + r.w, Math.round(yLim) + 0.5); c.stroke();
      c.setLineDash([]);
      c.fillStyle = col;
      c.font = "11px " + (font || "Roboto, system-ui, sans-serif");
      c.textAlign = "right"; c.textBaseline = "bottom";
      c.fillText(`Peel Limit -${dlLim} g`, r.x + r.w - 4, yLim - 2);
    }
    c.restore();
  },
  drawForceCurve(c, r, runs, yZero, o) {
    const posCol = o.posCol || "#4ade80", negCol = o.negCol || "#38bdf8", strokeCol = o.strokeCol || posCol;
    if (o.fill !== false) {
      const yZ = Math.min(r.y + r.h, Math.max(r.y, yZero));
      const gPos = c.createLinearGradient(0, r.y, 0, yZ);
      gPos.addColorStop(0, posCol + "30");
      gPos.addColorStop(1, posCol + "05");
      const gNeg = c.createLinearGradient(0, yZ, 0, r.y + r.h);
      gNeg.addColorStop(0, negCol + "05");
      gNeg.addColorStop(1, negCol + "2e");

      c.save();
      c.shadowBlur = 0;
      for (const run of runs) {
        if (run.length < 2) continue;
        c.save();
        c.beginPath(); c.rect(r.x, r.y, r.w, Math.max(0, yZ - r.y)); c.clip();
        c.beginPath(); c.moveTo(run[0][0], yZ);
        for (let j = 0; j < run.length; j++) c.lineTo(run[j][0], run[j][1]);
        c.lineTo(run[run.length - 1][0], yZ); c.closePath();
        c.fillStyle = gPos; c.fill();
        c.restore();

        c.save();
        c.beginPath(); c.rect(r.x, yZ, r.w, Math.max(0, r.y + r.h - yZ)); c.clip();
        c.beginPath(); c.moveTo(run[0][0], yZ);
        for (let j = 0; j < run.length; j++) c.lineTo(run[j][0], run[j][1]);
        c.lineTo(run[run.length - 1][0], yZ); c.closePath();
        c.fillStyle = gNeg; c.fill();
        c.restore();
      }
      c.restore();
    }

    c.strokeStyle = strokeCol;
    c.lineWidth = o.lineWidth || 2;
    c.lineJoin = "round";
    c.beginPath();
    for (const run of runs) {
      for (let j = 0; j < run.length; j++) {
        if (!j) c.moveTo(run[j][0], run[j][1]); else c.lineTo(run[j][0], run[j][1]);
      }
    }
    c.stroke();
  },
  drawLayerBounds(c, r, bounds, axis2Col, mutedCol, font, bgCol) {
    if (!bounds.length) return;
    let lastEnd = -999;
    c.save();
    c.font = "600 10px " + (font || "Roboto, system-ui, sans-serif");
    c.textAlign = "left"; c.textBaseline = "bottom";
    for (let i = 0; i < bounds.length; i++) {
      const lx = bounds[i][0], ln = bounds[i][1];
      const lbl = "L" + ln;
      const tw = c.measureText(lbl).width;
      if (lx < r.x + 2 || lx + tw + 8 > r.x + r.w || lx < lastEnd + 16) continue;
      lastEnd = lx + 4 + tw;
      c.strokeStyle = axis2Col + "55"; c.lineWidth = 1; c.setLineDash([2, 3]);
      c.beginPath(); c.moveTo(Math.round(lx) + 0.5, r.y); c.lineTo(Math.round(lx) + 0.5, r.y + r.h); c.stroke();
      c.setLineDash([]);
      if (bgCol) {
        c.save();
        c.globalAlpha = 0.78;
        c.fillStyle = bgCol;
        c.fillRect(lx + 2, r.y + r.h - 14, tw + 4, 12);
        c.restore();
      }
      c.fillStyle = mutedCol;
      c.fillText(lbl, lx + 4, r.y + r.h - 3);
    }
    c.restore();
  },
  drawSettleDots(c, r, dots, greenCol, cardCol, showLbl, font) {
    if (!dots.length) return;
    c.save();
    for (let i = 0; i < dots.length; i++) {
      const xs = dots[i][0], ys = dots[i][1], ws = dots[i][2];
      if (xs < r.x || xs > r.x + r.w) continue;
      c.fillStyle = greenCol; c.strokeStyle = cardCol; c.lineWidth = 2;
      c.beginPath(); c.arc(xs, ys, 4, 0, Math.PI * 2); c.fill(); c.stroke();
      if (showLbl) {
        c.fillStyle = greenCol;
        c.font = "600 10px " + (font || "Roboto, system-ui, sans-serif");
        c.textAlign = "right"; c.textBaseline = "bottom";
        c.fillText(Number.isFinite(ws) ? `${ws.toFixed(1)}s` : "✓", xs - 6, ys - 3);
      }
    }
    c.restore();
  },
  drawExtrema(c, r, items, orangeCol, blueCol, cardCol) {
    if (!items.length) return;
    c.save();
    c.lineWidth = 1.5; c.strokeStyle = cardCol;
    for (let i = 0; i < items.length; i++) {
      const e = items[i];
      if (e.xMx >= r.x && e.xMx <= r.x + r.w) {
        const y = e.yMx - 6;
        c.fillStyle = orangeCol;
        c.beginPath(); c.moveTo(e.xMx, y + 5); c.lineTo(e.xMx - 4, y - 3); c.lineTo(e.xMx + 4, y - 3);
        c.closePath(); c.stroke(); c.fill();
      }
      if (e.xMn >= r.x && e.xMn <= r.x + r.w) {
        const y = e.yMn + 6;
        c.fillStyle = blueCol;
        c.beginPath(); c.moveTo(e.xMn, y - 5); c.lineTo(e.xMn - 4, y + 3); c.lineTo(e.xMn + 4, y + 3);
        c.closePath(); c.stroke(); c.fill();
      }
    }
    c.restore();
  }
};

// theme colours for the canvas drawing (the CSS variables of the dark / light set), read again when the theme changes
const TH = {};
function themeRead() {
  const s = getComputedStyle(document.documentElement);
  for (const k of ["cyellow", "axis", "grid", "cgreen", "cforce", "muted", "yline", "axis2", "card", "st0", "st1", "st2", "st3", "st4", "cblue", "orange", "warn"]) TH[k] = s.getPropertyValue("--" + k).trim();
  TH.caxisY = s.getPropertyValue("--caxis-y").trim() || TH.cgreen;
  if (!TH.cforce) TH.cforce = TH.cgreen;
}
themeRead();

// print stages in the chart: per-sample 25ms-accurate phase (or live.json job.phase fallback) -> a stage
let STG_ON = (() => { try { return localStorage.getItem("sgStages") !== "0"; } catch (e) { return true; } })();
let CDL_ON = (() => { try { return localStorage.getItem("sgDlLimit") !== "0"; } catch (e) { return true; } })();
let CFILL_ON = (() => { try { return localStorage.getItem("sgForceFill") !== "0"; } catch (e) { return true; } })();
function setDlLimitOn(v) {
  CDL_ON = !!v;
  try { localStorage.setItem("sgDlLimit", CDL_ON ? "1" : "0"); } catch (e) {}
  if ($("cdl")) $("cdl").checked = CDL_ON;
  if ($("teldl")) $("teldl").checked = CDL_ON;
  drawChart();
  if (typeof window._telRedraw === "function") window._telRedraw();
}
function setForceFillOn(v) {
  CFILL_ON = !!v;
  try { localStorage.setItem("sgForceFill", CFILL_ON ? "1" : "0"); } catch (e) {}
  if ($("cfill")) $("cfill").checked = CFILL_ON;
  if ($("telfill")) $("telfill").checked = CFILL_ON;
  drawChart();
  if (typeof window._telRedraw === "function") window._telRedraw();
}
let chartMode = "live";   // "live" | "layer"
let chartPaused = false, pauseSnap = null, waitZoom = false;
let winL = 100;           // Per Layer window: 50, 100, 9999
const STAGES = SGChartFx.STAGES;
const STAGE_OF = SGChartFx.STAGE_OF;

// Exposure segment spans and exposure-to-exposure layer cycle durations computed from readings
function layerTimings() {
  const expSpan = new Map(), cycles = new Map();
  let last = null, prevCsv = null, prevLayer = null, prevExpStart = null;
  for (let i = 0; i < readings.length; i++) {
    const r = readings[i];
    if (r[3] !== "exposure" || !r[5] || r[4] === "") continue;
    const key = r[5] + "|" + r[4];
    let sp = expSpan.get(key);
    if (!sp) {
      sp = {t0: r[1], t1: r[1]};
      expSpan.set(key, sp);
      const ln = +r[4];
      if (prevCsv === r[5] && prevExpStart != null && ln === prevLayer + 1 && r[1] > prevExpStart) {
        const sec = r[1] - prevExpStart;
        cycles.set(key, sec);
        last = {layer: ln, sec};
      }
      prevCsv = r[5]; prevLayer = ln; prevExpStart = r[1];
    } else if (r[1] > sp.t1) {
      sp.t1 = r[1];
    }
  }
  return {expSpan, cycles, last};
}

function chartModeSync() {
  const isLive = chartMode === "live";
  for (const b of $("cmode").children) b.classList.toggle("on", b.dataset.m === chartMode);
  $("win").hidden = !isLive;
  $("winl").hidden = isLive;
  $("cpause").hidden = !isLive;
  $("czoom").hidden = !isLive;
  $("stgwrap").hidden = !isLive;
  $("lg-mm").hidden = !isLive;
  $("lg-set").hidden = !isLive;
  $("lg-area").hidden = isLive;
  $("lg-f").innerHTML = isLive ? '<i class="lg-f"></i>Force, g' : '<i class="lg-f"></i>Peak peel force, g';
  if (!isLive) $("stglg").hidden = true;
}

function renderClosedLoopPills() {
  const el = $("clpills");
  if (!el) return;
  if (!L) { el.hidden = true; return; }
  const pills = [];
  if (L.limg && L.limg.seq > 0 && L.limg.cm2 > 0) {
    const mt = L.limg.chord > 0 ? (L.limg.mono >= 0.55 ? " · Solid" : L.limg.mono <= 0.15 ? " · Islands" : " · Mixed") : "";
    pills.push(`<span class="clpill area">Area <b>${L.limg.cm2.toFixed(1)} cm²</b> (${L.limg.pct.toFixed(1)}%${mt})</span>`);
  } else {
    pills.push(`<span class="clpill area">Area <b>–</b></span>`);
  }
  const lw = L.wait && Array.isArray(L.wait.last) && L.wait.last.length ? L.wait.last[L.wait.last.length - 1] : null;
  if (lw && typeof lw[1] === "number") {
    pills.push(`<span class="clpill wait">Last wait <b>${lw[1].toFixed(1)} s</b></span>`);
  } else {
    pills.push(`<span class="clpill wait">Last wait <b>–</b></span>`);
  }
  if (L.dl && L.dl.on) {
    const D = L.dl, sp = typeof dlSpeeds === "function" ? dlSpeeds() : null;
    const spd = sp ? Math.min(sp[0], Math.max(10, sp[0] * D.f)) : 0;
    const st = D.mode === 3 ? "auto-slow" : D.mode === 1 ? "reducing" : D.mode === 2 && D.f < 0.999 ? "ramping" : D.f >= 0.999 ? "max speed" : "steady";
    pills.push(`<span class="clpill lift">Dynamic Lift <b>${spd ? Math.round(spd) + " °/s" : "ON"}</b> · ${st}</span>`);
  } else {
    pills.push(`<span class="clpill lift">Dynamic Lift <b>Off</b></span>`);
  }
  if (L.peel && L.peel.ok && L.peel.on) {
    const P = L.peel, last = P.h && P.h.length ? P.h[P.h.length - 1] : null;
    const txt = last ? `${last[5].toFixed(0)}° <span style="opacity:.8">(saved ${(140 - last[5]).toFixed(0)}°)</span>` : `min ${P.min}°`;
    pills.push(`<span class="clpill tilt">Dynamic Tilt <b>${txt}</b></span>`);
  } else {
    pills.push(`<span class="clpill tilt">Dynamic Tilt <b>Off</b></span>`);
  }
  el.hidden = false;
  const html = pills.join("");
  if (el.innerHTML !== html) el.innerHTML = html;
}

function drawChart() {
  renderClosedLoopPills();
  const cv = $("chart"), box = $("chartbox"), dpr = window.devicePixelRatio || 1;
  const W = box.clientWidth, H = box.clientHeight;
  if (!W || !H) return;
  if (cv.width !== Math.round(W * dpr) || cv.height !== Math.round(H * dpr)) {
    cv.width = Math.round(W * dpr); cv.height = Math.round(H * dpr);
  }
  const c = cv.getContext("2d"); c.setTransform(dpr, 0, 0, dpr, 0, 0); c.clearRect(0, 0, W, H);
  if (chartMode === "layer") { drawLayerChart(c, W, H); return; }

  const srcReadings = chartPaused && pauseSnap ? pauseSnap.readings : readings;
  const srcTemps = chartPaused && pauseSnap ? pauseSnap.temps : temps;
  const tEnd = srcReadings.length ? srcReadings[srcReadings.length - 1][1] : Date.now() / 1000, t0 = tEnd - winS;
  const pts = L && L.ref ? srcReadings.filter(r => r[1] >= t0 && r[1] <= tEnd + 1).map(r => [r[1], grams(r[2]), r]).sort((a, b) => a[0] - b[0]) : [];
  const tp = srcTemps.filter(p => p[0] >= t0), tgt = heatTarget();
  const showTempAxis = !!(L && L.heat && L.heat.has_heater) || tp.length > 0 || tgt != null;
  const dlLim = CDL_ON && L && L.dl && L.dl.lim > 0 ? L.dl.lim : 0;

  const L_ = 48, R = showTempAxis ? 34 : 12, T = 10, B = 22, pw = W - L_ - R, ph = H - T - B;
  let lo = 0, hi = 10, step, showDlLine = false, waitCenter = 0;
  if (waitZoom) {
    // Auto-center Wait Zoom on the actual settled baseline (median of exposure samples, fallback wait/last)
    let wv = pts.filter(p => p[2][3] === "exposure").map(p => p[1]);
    if (!wv.length) wv = pts.filter(p => p[2][3] === "wait" || p[2][3] === "layer").map(p => p[1]);
    if (wv.length) {
      wv.sort((a, b) => a - b);
      waitCenter = wv[wv.length >> 1];
    } else if (pts.length) {
      waitCenter = pts[pts.length - 1][1];
    }
    step = 50;
    const mid = Math.round(waitCenter / step) * step;
    lo = mid - 150; hi = mid + 150;
  } else {
    for (const p of pts) { if (p[1] < lo) lo = p[1]; if (p[1] > hi) hi = p[1]; }
    // Include Dynamic Lift limit (-dlLim, peel is negative) in Y scale only during active printing forces so idle noise stays readable
    showDlLine = dlLim > 0 && (-lo >= dlLim * 0.25 || hi >= dlLim * 0.4);
    if (showDlLine && lo > -dlLim * 1.08) lo = -dlLim * 1.08;
    step = niceStep(hi - lo || 1, 4); lo = Math.floor(lo / step) * step; hi = Math.ceil(hi / step) * step;
  }
  const X = t => L_ + (t - t0) / winS * pw, Y = g => T + (hi - g) / (hi - lo) * ph;
  const YT = d => T + (TMAX - d) / TMAX * ph;               // vat C, fixed 0..50 on the right

  c.font = "11px Roboto, system-ui, sans-serif"; c.textBaseline = "middle";
  // right axis: vat temperature ONLY on heater-equipped printers (hidden on 12K / M5U!)
  if (showTempAxis) {
    c.fillStyle = TH.cyellow; c.textAlign = "left";
    for (let d = 0; d <= TMAX; d += 10) c.fillText(d + "°", W - R + 6, YT(d));
  }
  // recessive grid + y labels (force green, like its line)
  for (let g = lo; g <= hi + 1e-9; g += step) {
    c.strokeStyle = g === 0 ? TH.axis : TH.grid; c.lineWidth = 1;
    c.beginPath(); c.moveTo(L_, Math.round(Y(g)) + .5); c.lineTo(W - R, Math.round(Y(g)) + .5); c.stroke();
    c.fillStyle = TH.caxisY; c.textAlign = "right"; c.fillText(step < 1 ? g.toFixed(1) : Math.round(g).toLocaleString("en-US"), L_ - 6, Y(g));
  }
  // x labels: seconds ago
  c.fillStyle = TH.muted; c.textAlign = "center"; c.textBaseline = "top";
  const xs = winS <= 15 ? 5 : winS <= 30 ? 10 : winS <= 120 ? 30 : 120;
  for (let a = 0; a <= winS; a += xs) c.fillText(a ? `-${a >= 60 ? a / 60 + "m" : a + "s"}` : "now", X(tEnd - a), H - B + 6);

  const plotR = {x: L_, y: T, w: pw, h: ph};
  // stages: shaded bands behind the lines, faint dotted separators, short labels
  $("stglg").hidden = !STG_ON;
  if (STG_ON && pts.length) {
    const segs = [];                                         // [stage, x0, x1]
    pts.forEach((p, i) => {
      const st = STAGE_OF[p[2][3]] ?? -1, xa = i ? (X(pts[i - 1][0]) + X(p[0])) / 2 : X(p[0]), last = segs[segs.length - 1];
      if (last && last[0] === st) last[2] = X(p[0]); else { if (last) last[2] = xa; segs.push([st, xa, X(p[0])]); }
    });
    if (segs.length) segs[segs.length - 1][2] = Math.min(X(tEnd), L_ + pw);
    SGChartFx.drawStages(c, plotR, segs, STAGES.map(s => TH[s[1]]), TH.yline);
  }

  // Dynamic Lift limit + 75-100% steady deadband (peel force is negative on the live chart)
  $("lg-lim").hidden = !showDlLine;
  if (showDlLine) {
    SGChartFx.drawDlLimit(c, plotR, Y(-dlLim), Y(-dlLim * 0.75), dlLim, TH.warn);
  }

  // vat temperature: target dashed, measured line in yellow (drawn under the force line)
  if (tgt != null) {
    c.strokeStyle = TH.yline; c.lineWidth = 1.5; c.setLineDash([5, 4]); c.beginPath();
    c.moveTo(L_, YT(tgt)); c.lineTo(W - R, YT(tgt)); c.stroke(); c.setLineDash([]);
  }
  if (tp.length) {
    c.strokeStyle = TH.cyellow; c.lineWidth = 2; c.lineJoin = "round"; c.beginPath();
    tp.forEach((p, i) => { const x = X(p[0]), y = YT(p[1]); i ? c.lineTo(x, y) : c.moveTo(x, y); });
    c.stroke();
  }
  $("lg-t").hidden = !tp.length; $("lg-tt").hidden = tgt == null;
  if (!pts.length) {
    c.fillStyle = TH.muted; c.textBaseline = "middle"; c.textAlign = "center";
    c.fillText(L && !L.ref ? "Waiting for a zero reference" : "Waiting for readings…", L_ + pw / 2, T + ph / 2);
    $("tip").style.display = "none";
    return;
  }

  // In Wait Zoom mode, draw the Dynamic Wait target band (±grad) centered on the actual settled baseline
  if (waitZoom && L && L.wait && L.wait.dw && L.wait.grad > 0) {
    const gr = L.wait.grad, yTop = Y(waitCenter + gr), yBot = Y(waitCenter - gr);
    c.fillStyle = (TH.cgreen || "#4ade80") + "1a";
    c.fillRect(L_, yTop, pw, yBot - yTop);
    c.strokeStyle = (TH.cgreen || "#4ade80") + "88"; c.lineWidth = 1; c.setLineDash([4, 3]);
    c.beginPath(); c.moveTo(L_, yTop); c.lineTo(W - R, yTop); c.moveTo(L_, yBot); c.lineTo(W - R, yBot); c.stroke();
    c.setLineDash([]);
    c.fillStyle = TH.cgreen; c.textAlign = "right"; c.textBaseline = "bottom";
    c.fillText(`DW ±${gr.toFixed(1)} g`, W - R - 4, yTop - 2);
    c.textBaseline = "middle";
  }

  // Dual-color subtle gradient fill (+g emerald above 0, -g cyan below 0) + crisp 2px force curve
  c.save(); c.beginPath(); c.rect(L_, T, pw, ph); c.clip();
  const runs = [[]];
  for (let i = 0; i < pts.length; i++) {
    if (i && pts[i][0] - pts[i - 1][0] > 3) runs.push([]);
    runs[runs.length - 1].push([X(pts[i][0]), Y(pts[i][1])]);
  }
  SGChartFx.drawForceCurve(c, plotR, runs, Y(0), {posCol: TH.cforce, negCol: TH.cblue, strokeCol: TH.cforce, lineWidth: 2, fill: CFILL_ON});
  c.restore();

  // Layer boundary labels (L10, L11, ...) near the bottom of the plot area
  {
    const bounds = [];
    let prevL = null;
    for (let i = 0; i < pts.length; i++) {
      const ln = pts[i][2][4];
      if (ln === "" || ln === prevL) continue;
      prevL = ln;
      if (i > 0) bounds.push([X(pts[i][0]), ln]);
    }
    SGChartFx.drawLayerBounds(c, plotR, bounds, TH.axis2, TH.muted, null, TH.card);
  }

  // Dynamic Wait "Settled" markers: green dot where phase transitions from wait -> exposure
  {
    const wMap = new Map(), dots = [];
    if (L && L.wait && Array.isArray(L.wait.last)) for (const w of L.wait.last) wMap.set(w[0], w[1]);
    for (let i = 1; i < pts.length; i++) {
      const prevPh = pts[i - 1][2][3], curPh = pts[i][2][3];
      if ((prevPh === "wait" || prevPh === "layer") && curPh === "exposure") {
        const ln = pts[i][2][4] !== "" ? +pts[i][2][4] : -1;
        dots.push([X(pts[i][0]), Y(pts[i][1]), wMap.has(ln) ? wMap.get(ln) : NaN]);
      }
    }
    SGChartFx.drawSettleDots(c, plotR, dots, TH.cgreen, TH.card, winS <= 30);
  }

  // per layer: ▲ at the highest and ▼ at the lowest reading (only layers with a clear spread, so the idle noise stays clean)
  { const ext = layerExt(), items = [];
    for (const e of ext.values()) {
      if (e.mx[2] - e.mn[2] < 2 * (L && L.k ? L.k : 100)) continue;                  // spread under ~2 g: no marks
      items.push({xMx: X(e.mx[1]), yMx: Y(grams(e.mx[2])), xMn: X(e.mn[1]), yMn: Y(grams(e.mn[2]))});
    }
    SGChartFx.drawExtrema(c, plotR, items, TH.orange, TH.cblue, TH.card); }

  // crosshair + tooltip
  const tip = $("tip");
  if (hover != null) {
    const tx = t0 + (hover - L_) / pw * winS;
    let best = pts[0]; for (const p of pts) if (Math.abs(p[0] - tx) < Math.abs(best[0] - tx)) best = p;
    const x = X(best[0]), y = Y(best[1]);
    c.strokeStyle = TH.axis2; c.lineWidth = 1; c.beginPath(); c.moveTo(x + .5, T); c.lineTo(x + .5, T + ph); c.stroke();
    c.fillStyle = TH.cforce; c.strokeStyle = TH.card; c.lineWidth = 2;
    c.beginPath(); c.arc(x, y, 4.5, 0, 7); c.fill(); c.stroke();
    const r = best[2];
    let tc = null;
    for (const p of tp) if (tc == null || Math.abs(p[0] - best[0]) < Math.abs(tc[0] - best[0])) tc = p;
    if (tc && Math.abs(tc[0] - best[0]) > 2) tc = null;
    if (tc) {
      c.fillStyle = TH.cyellow; c.strokeStyle = TH.card; c.lineWidth = 2;
      c.beginPath(); c.arc(x, YT(tc[1]), 4.5, 0, 7); c.fill(); c.stroke();
    }
    tip.innerHTML = `<b class="ok-txt">${fmtG(best[1])} g</b>` + (tc ? ` · <b class="warm">${tc[1].toFixed(1)} °C</b>` : "") +
      `<br>${clock(best[0])}` +
      (r[3] ? `<br>${STG_ON && STAGE_OF[r[3]] !== undefined ? STAGES[STAGE_OF[r[3]]][0] : PHASE[r[3]] || r[3]}${r[4] !== "" ? " · layer " + r[4] : ""}` : "") +
      (() => {
        const key = r[5] && r[4] !== "" ? r[5] + "|" + r[4] : null;
        const lt = key ? layerTimings() : null;
        let extra = "";
        if (r[3] === "exposure" && key) {
          const ln = +r[4], E = L && L.expo;
          const run = E && E.runs ? E.runs.find(x => ln >= x[0] && ln <= x[1]) : null;
          if (run && run[4] > 0) {
            const meas = (run[4] / 1000).toFixed(2) + " s";
            const plan = run[3] >= 0 ? `set ${(run[3] / 1000).toFixed(2)} s` : run[2] >= 0 ? `file ${(run[2] / 1000).toFixed(2)} s` : "";
            extra += `<br>exposure <b>${meas}</b>${plan ? ` (${plan})` : ""}`;
          } else {
            const sp = lt.expSpan.get(key);
            if (sp && sp.t1 > sp.t0) extra += `<br>exposure <b>${(sp.t1 - sp.t0).toFixed(1)} s</b>`;
          }
        }
        const cyc = lt ? lt.cycles.get(key) : null;
        const e = key ? layerExt().get(key) : null;
        const tr = r[4] !== "" ? layerTrend.get(+r[4]) : null;
        if (tr && tr.cm2 != null) extra += `<br>area <b>${tr.cm2.toFixed(1)} cm²</b>` + (tr.wait != null ? ` · wait <b>${tr.wait.toFixed(2)} s</b>` : "");
        if (e || cyc != null)
          extra += `<br>` + (e ? `layer max <b>${fmtG(grams(e.mx[2]))}</b> · min <b>${fmtG(grams(e.mn[2]))}</b> g` : "") +
            (cyc != null ? `${e ? " · " : ""}cycle <b>${cyc.toFixed(1)} s</b>` : "");
        return extra;
      })();
    tip.style.display = "block";
    tip.style.left = Math.min(Math.max(x + 10, 0), W - tip.offsetWidth) + "px";
    tip.style.top = Math.max(0, y - tip.offsetHeight - 8) + "px";
  } else tip.style.display = "none";
}

function drawLayerChart(c, W, H) {
  $("lg-t").hidden = true; $("lg-tt").hidden = true;
  const all = Array.from(layerTrend.values()).sort((a, b) => a.layer - b.layer);
  const slice = winL >= all.length ? all : all.slice(all.length - winL);
  const dlLim = CDL_ON && L && L.dl && L.dl.lim > 0 ? L.dl.lim : 0;
  $("lg-lim").hidden = !(dlLim > 0);
  if (slice.length < 2) {
    c.fillStyle = TH.muted; c.font = "12px Roboto, system-ui, sans-serif";
    c.textBaseline = "middle"; c.textAlign = "center";
    c.fillText("Per-layer trend builds automatically during a print (need ≥ 2 layers)", W / 2, H / 2);
    $("tip").style.display = "none";
    return;
  }
  const hasArea = slice.some(d => d.cm2 != null && d.cm2 > 0);
  const L_ = 48, R = hasArea ? 46 : 14, T = 10, B = 22, pw = W - L_ - R, ph = H - T - B;
  const peelOf = d => d.peel != null ? d.peel : Math.max(0, -(d.min || 0));
  let hiG = Math.max(200, dlLim ? dlLim * 1.1 : 0), hiA = 10;
  for (const d of slice) {
    const pv = peelOf(d);
    if (pv > hiG) hiG = pv;
    if (d.cm2 != null && d.cm2 > hiA) hiA = d.cm2;
  }
  const stepG = niceStep(hiG, 4); hiG = Math.ceil(hiG / stepG) * stepG;
  const stepA = niceStep(hiA, 4); hiA = Math.ceil(hiA / stepA) * stepA;
  const lMin = slice[0].layer, lMax = slice[slice.length - 1].layer, lSpan = Math.max(1, lMax - lMin);
  const X = l => L_ + (l - lMin) / lSpan * pw;
  const YG = g => T + (hiG - g) / hiG * ph;
  const YA = a => T + (hiA - a) / hiA * ph;

  c.font = "11px Roboto, system-ui, sans-serif"; c.textBaseline = "middle";
  for (let g = 0; g <= hiG + 1e-9; g += stepG) {
    const y = Math.round(YG(g)) + .5;
    c.strokeStyle = g === 0 ? TH.axis : TH.grid; c.lineWidth = 1;
    c.beginPath(); c.moveTo(L_, y); c.lineTo(W - R, y); c.stroke();
    c.fillStyle = TH.caxisY; c.textAlign = "right";
    c.fillText(Math.round(g).toLocaleString("en-US"), L_ - 6, y);
  }
  if (hasArea) {
    c.fillStyle = TH.cblue; c.textAlign = "left";
    for (let a = 0; a <= hiA + 1e-9; a += stepA) c.fillText(`${Math.round(a)}cm²`, W - R + 6, YA(a));
  }
  // X layer ticks
  c.fillStyle = TH.muted; c.textAlign = "center"; c.textBaseline = "top";
  const ls = Math.max(1, Math.round(niceStep(lSpan, 5)));
  const firstL = Math.ceil(lMin / ls) * ls;
  for (let l = firstL; l <= lMax; l += ls) c.fillText("L" + l, X(l), H - B + 6);

  // Shaded Area (cm²) silhouette
  if (hasArea) {
    const aPts = slice.filter(d => d.cm2 != null);
    if (aPts.length > 1) {
      c.beginPath();
      c.moveTo(X(aPts[0].layer), YA(0));
      for (const d of aPts) c.lineTo(X(d.layer), YA(d.cm2));
      c.lineTo(X(aPts[aPts.length - 1].layer), YA(0));
      c.closePath();
      c.fillStyle = TH.cblue + "26"; c.fill();
      c.strokeStyle = TH.cblue + "99"; c.lineWidth = 1.4; c.beginPath();
      aPts.forEach((d, i) => { const x = X(d.layer), y = YA(d.cm2); i ? c.lineTo(x, y) : c.moveTo(x, y); });
      c.stroke();
    }
  }
  // Dynamic Lift limit + 75-100% deadband
  if (dlLim > 0) {
    const yLim = YG(dlLim), yBand = YG(dlLim * 0.75);
    c.fillStyle = (TH.warn || "#f59e0b") + "18";
    c.fillRect(L_, Math.max(T, yLim), pw, Math.min(T + ph, yBand) - Math.max(T, yLim));
    c.strokeStyle = TH.warn || "#f59e0b"; c.lineWidth = 1.25; c.setLineDash([5, 4]); c.beginPath();
    c.moveTo(L_, Math.round(yLim) + .5); c.lineTo(W - R, Math.round(yLim) + .5); c.stroke(); c.setLineDash([]);
  }
  // Peak Peel Force line
  c.strokeStyle = TH.cforce; c.lineWidth = 2; c.lineJoin = "round"; c.beginPath();
  slice.forEach((d, i) => { const x = X(d.layer), y = YG(peelOf(d)); i ? c.lineTo(x, y) : c.moveTo(x, y); });
  c.stroke();

  // Hover crosshair + tooltip
  const tip = $("tip");
  if (hover != null && hover >= L_ && hover <= L_ + pw) {
    const tl = lMin + (hover - L_) / pw * lSpan;
    let best = slice[0]; for (const d of slice) if (Math.abs(d.layer - tl) < Math.abs(best.layer - tl)) best = d;
    const x = X(best.layer), pv = peelOf(best), yG = YG(pv);
    c.strokeStyle = TH.axis2; c.lineWidth = 1; c.beginPath(); c.moveTo(x + .5, T); c.lineTo(x + .5, T + ph); c.stroke();
    if (best.cm2 != null) {
      c.fillStyle = TH.cblue; c.strokeStyle = TH.card; c.lineWidth = 2;
      c.beginPath(); c.arc(x, YA(best.cm2), 4, 0, 7); c.fill(); c.stroke();
    }
    c.fillStyle = TH.cforce; c.strokeStyle = TH.card; c.lineWidth = 2;
    c.beginPath(); c.arc(x, yG, 4.5, 0, 7); c.fill(); c.stroke();
    tip.innerHTML = `<b>Layer ${best.layer}</b>` +
      `<br>Peel: <b class="ok-txt">${Math.round(pv)} g</b> · Squeeze: <b>${Math.round(best.peak || 0)} g</b>` +
      (best.cm2 != null ? `<br>Area: <b style="color:var(--cblue)">${best.cm2.toFixed(1)} cm²</b>` : "") +
      (best.wait != null ? `<br>Dynamic Wait: <b>${best.wait.toFixed(2)} s</b>` : "");
    tip.style.display = "block";
    tip.style.left = Math.min(Math.max(x + 10, 0), W - tip.offsetWidth) + "px";
    tip.style.top = Math.max(0, yG - tip.offsetHeight - 8) + "px";
  } else tip.style.display = "none";
}

const box = $("chartbox");
box.addEventListener("pointermove", e => { const r = box.getBoundingClientRect(); hover = r.width ? (e.clientX - r.left) * (box.clientWidth / r.width) : 0; drawChart(); });
box.addEventListener("pointerleave", () => { hover = null; drawChart(); });
$("cmode").addEventListener("click", e => { const b = e.target.closest("button"); if (!b) return;
  chartMode = b.dataset.m; hover = null; chartModeSync(); drawChart(); });
$("czoom").addEventListener("click", () => {
  waitZoom = !waitZoom;
  $("czoom").classList.toggle("active", waitZoom);
  $("czoom").textContent = waitZoom ? "Wait Zoom ±150g" : "Wait Zoom";
  drawChart();
});
$("cpause").addEventListener("click", () => {
  chartPaused = !chartPaused;
  pauseSnap = chartPaused ? {readings: readings.slice(), temps: temps.slice()} : null;
  $("cpause").textContent = chartPaused ? "▶ Resume" : "⏸ Pause";
  $("cpause").classList.toggle("paused", chartPaused);
  drawChart();
});
$("win").addEventListener("click", e => { const b = e.target.closest("button"); if (!b) return;
  winS = +b.dataset.s; for (const x of $("win").children) x.classList.toggle("on", x === b); drawChart(); });
$("winl").addEventListener("click", e => { const b = e.target.closest("button"); if (!b) return;
  winL = +b.dataset.l; for (const x of $("winl").children) x.classList.toggle("on", x === b); drawChart(); });
window.addEventListener("resize", drawChart);
$("stglg").innerHTML = STAGES.map(g => `<span><i style="background:var(--${g[1]})"></i>${g[0]}</span>`).join("");
$("stg").checked = STG_ON;
$("stg").addEventListener("change", () => { STG_ON = $("stg").checked; try { localStorage.setItem("sgStages", STG_ON ? "1" : "0"); } catch (e) {} drawChart(); });
$("cdl").checked = CDL_ON;
$("cdl").addEventListener("change", () => setDlLimitOn($("cdl").checked));
if ($("cfill")) {
  $("cfill").checked = CFILL_ON;
  $("cfill").addEventListener("change", () => setForceFillOn($("cfill").checked));
}
chartModeSync();

function toast(msg, err) { const t = $("toast"); t.textContent = msg; t.className = "toast" + (err ? " err" : "");
  t.style.display = "block"; clearTimeout(toast.h); toast.h = setTimeout(() => t.style.display = "none", 8000); }
