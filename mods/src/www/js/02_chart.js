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
  rgba(col, a) {
    if (!col) return `rgba(128,128,128,${a})`;
    const s = col.trim();
    if (s[0] === "#") {
      let h = s.slice(1);
      if (h.length === 3) h = h[0] + h[0] + h[1] + h[1] + h[2] + h[2];
      if (h.length >= 6) {
        const r = parseInt(h.slice(0, 2), 16), g = parseInt(h.slice(2, 4), 16), b = parseInt(h.slice(4, 6), 16);
        if (Number.isFinite(r) && Number.isFinite(g) && Number.isFinite(b)) return `rgba(${r},${g},${b},${a})`;
      }
    }
    const m = s.match(/^rgba?\(\s*([\d.]+)\s*,\s*([\d.]+)\s*,\s*([\d.]+)/);
    if (m) return `rgba(${m[1]},${m[2]},${m[3]},${a})`;
    return s;
  },
  rrect(c, x, y, w, h, rad) {
    const r = Math.min(rad, w / 2, h / 2);
    c.beginPath();
    c.moveTo(x + r, y);
    c.arcTo(x + w, y, x + w, y + h, r);
    c.arcTo(x + w, y + h, x, y + h, r);
    c.arcTo(x, y + h, x, y, r);
    c.arcTo(x, y, x + w, y, r);
    c.closePath();
  },
  pill(c, x, y, text, fg, bg, bd, align, font, sz) {
    const fsz = sz || 10.5;
    c.save();
    c.font = `600 ${fsz}px ` + (font || "ui-monospace, Roboto Mono, monospace");
    const tw = c.measureText(text).width;
    const w = tw + 11, h = Math.round(fsz + 7);
    let rx = x;
    if (align === "center") rx = x - w / 2;
    else if (align === "right") rx = x - w;
    this.rrect(c, rx, y - h / 2, w, h, h / 2);
    c.fillStyle = bg; c.fill();
    if (bd) { c.strokeStyle = bd; c.lineWidth = 1; c.stroke(); }
    c.fillStyle = fg; c.textAlign = "center"; c.textBaseline = "middle";
    c.fillText(text, rx + w / 2, y + 0.5);
    c.restore();
    return w;
  },
  glowDot(c, x, y, col, r, ringCol) {
    c.save();
    c.fillStyle = this.rgba(col, 0.24);
    c.beginPath(); c.arc(x, y, r * 2.15, 0, Math.PI * 2); c.fill();
    c.fillStyle = col;
    c.beginPath(); c.arc(x, y, r, 0, Math.PI * 2); c.fill();
    c.strokeStyle = ringCol || "#090c14"; c.lineWidth = 1.6; c.stroke();
    c.restore();
  },
  fontPx(delta) {
    const base = TH.fsLbl || 11.5;
    return Math.max(9.5, Math.min(16, Math.round((base + (delta || 0)) * 2) / 2));
  },
  drawStages(c, r, segs, colors, yline, font, bgCol) {
    if (!segs.length) return;
    const fSans = font || "Roboto, system-ui, sans-serif";
    const fsz = Math.max(8.5, this.fontPx(-2.5));
    const pillBg = this.rgba(bgCol || TH.canvasBg || "#090c14", 0.88);
    c.save();
    c.beginPath(); c.rect(r.x, r.y, r.w, r.h); c.clip();
    c.font = `700 ${fsz}px ${fSans}`;
    for (let k = 0; k < segs.length; k++) {
      const g = segs[k], x0 = Math.max(r.x, g[1]), x1 = Math.min(r.x + r.w, g[2]);
      const sw = x1 - x0;
      if (g[0] >= 0 && sw > 0) {
        const col = colors[g[0]];
        const grad = c.createLinearGradient(0, r.y, 0, r.y + r.h);
        grad.addColorStop(0, this.rgba(col, 0.17));
        grad.addColorStop(0.55, this.rgba(col, 0.055));
        grad.addColorStop(1, this.rgba(col, 0.01));
        c.fillStyle = grad;
        c.fillRect(x0, r.y, sw, r.h);
        c.fillStyle = this.rgba(col, 0.68);
        c.fillRect(x0, r.y, sw, 2);
        const lbl = this.STAGES[g[0]][2];
        const tw = c.measureText(lbl).width + 9;
        if (sw >= tw + 4) {
          const mx = (x0 + x1) / 2, ph = Math.round(fsz + 6);
          this.rrect(c, mx - tw / 2, r.y + 5, tw, ph, ph / 2);
          c.fillStyle = pillBg; c.fill();
          c.strokeStyle = this.rgba(col, 0.38); c.lineWidth = 1; c.stroke();
          c.fillStyle = col; c.textAlign = "center"; c.textBaseline = "middle";
          c.fillText(lbl, mx, r.y + 5 + ph / 2 + 0.5);
        }
      }
      if (k && g[1] > r.x && g[1] < r.x + r.w) {
        c.strokeStyle = this.rgba(yline, 0.28); c.lineWidth = 1; c.setLineDash([2, 3]);
        c.beginPath(); c.moveTo(Math.round(g[1]) + 0.5, r.y + 2); c.lineTo(Math.round(g[1]) + 0.5, r.y + r.h); c.stroke();
        c.setLineDash([]);
      }
    }
    c.restore();
  },
  drawDlLimit(c, r, yLim, yBand, dlLim, warnCol, font, bgCol) {
    const col = warnCol || "#f59e0b";
    const yTop = Math.max(r.y, yBand), yBot = Math.min(r.y + r.h, yLim);
    c.save();
    if (yBot > yTop) {
      c.fillStyle = this.rgba(col, 0.08);
      c.fillRect(r.x, yTop, r.w, yBot - yTop);
    }
    if (yLim >= r.y && yLim <= r.y + r.h) {
      c.strokeStyle = col; c.lineWidth = 1.25; c.setLineDash([5, 4]);
      c.beginPath(); c.moveTo(r.x, Math.round(yLim) + 0.5); c.lineTo(r.x + r.w, Math.round(yLim) + 0.5); c.stroke();
      c.setLineDash([]);
      const py = yLim - 12 >= r.y + 10 ? yLim - 12 : yLim + 12;
      this.pill(c, r.x + r.w - 6, py, `Peel Limit -${dlLim} g`, col, this.rgba(bgCol || TH.canvasBg || "#090c14", 0.88), this.rgba(col, 0.5), "right", font, this.fontPx(-1));
    }
    c.restore();
  },
  drawForceCurve(c, r, runs, yZero, o) {
    const posCol = o.posCol || "#4ade80", negCol = o.negCol || "#38bdf8", strokeCol = o.strokeCol || posCol;
    if (o.fill !== false) {
      const yZ = Math.min(r.y + r.h, Math.max(r.y, yZero));
      const gPos = c.createLinearGradient(0, r.y, 0, yZ);
      gPos.addColorStop(0, this.rgba(posCol, 0.22));
      gPos.addColorStop(1, this.rgba(posCol, 0.02));
      const gNeg = c.createLinearGradient(0, yZ, 0, r.y + r.h);
      gNeg.addColorStop(0, this.rgba(negCol, 0.02));
      gNeg.addColorStop(1, this.rgba(negCol, 0.20));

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

    const tracePath = () => {
      c.beginPath();
      for (const run of runs) {
        for (let j = 0; j < run.length; j++) {
          if (!j) c.moveTo(run[j][0], run[j][1]); else c.lineTo(run[j][0], run[j][1]);
        }
      }
    };
    const lw = o.lineWidth || 2;
    c.save();
    c.lineJoin = "round"; c.lineCap = "round";
    tracePath();
    c.strokeStyle = this.rgba(strokeCol, 0.22);
    c.lineWidth = lw + 3;
    c.stroke();
    tracePath();
    c.strokeStyle = strokeCol;
    c.lineWidth = lw;
    c.stroke();
    c.restore();
  },
  drawLayerBounds(c, r, bounds, axis2Col, mutedCol, font, bgCol) {
    if (!bounds.length) return;
    let lastEnd = -999;
    const fsz = Math.max(9.5, this.fontPx(-1.5));
    c.save();
    c.font = `600 ${fsz}px ` + (font || "ui-monospace, Roboto Mono, monospace");
    for (let i = 0; i < bounds.length; i++) {
      const lx = bounds[i][0], ln = bounds[i][1];
      const lbl = "L" + ln;
      const tw = c.measureText(lbl).width + 10;
      if (lx < r.x + 2 || lx + tw + 4 > r.x + r.w || lx < lastEnd + 28) continue;
      lastEnd = lx + tw + 4;
      c.strokeStyle = this.rgba(axis2Col, 0.34); c.lineWidth = 1; c.setLineDash([2, 3]);
      c.beginPath(); c.moveTo(Math.round(lx) + 0.5, r.y); c.lineTo(Math.round(lx) + 0.5, r.y + r.h); c.stroke();
      c.setLineDash([]);
      this.pill(c, lx + 2, r.y + r.h - 11, lbl, mutedCol, this.rgba(bgCol || TH.canvasBg || "#090c14", 0.86), this.rgba(axis2Col, 0.34), "left", font, fsz);
    }
    c.restore();
  },
  drawSettleDots(c, r, dots, greenCol, cardCol, showLbl, font) {
    if (!dots.length) return;
    const fsz = Math.max(9.5, this.fontPx(-1.5));
    c.save();
    for (let i = 0; i < dots.length; i++) {
      const xs = dots[i][0], ys = dots[i][1], ws = dots[i][2];
      if (xs < r.x || xs > r.x + r.w) continue;
      this.glowDot(c, xs, ys, greenCol, 3.8, cardCol);
      if (showLbl) {
        c.fillStyle = greenCol;
        c.font = `600 ${fsz}px ` + (font || "ui-monospace, Roboto Mono, monospace");
        c.textAlign = "right"; c.textBaseline = "bottom";
        c.fillText(Number.isFinite(ws) ? `${ws.toFixed(1)}s` : "✓", xs - 6, ys - 4);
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
        c.fillStyle = this.rgba(orangeCol, 0.22);
        c.beginPath(); c.arc(e.xMx, y + 1, 6.5, 0, Math.PI * 2); c.fill();
        c.fillStyle = orangeCol;
        c.beginPath(); c.moveTo(e.xMx, y + 5); c.lineTo(e.xMx - 4, y - 3); c.lineTo(e.xMx + 4, y - 3);
        c.closePath(); c.stroke(); c.fill();
      }
      if (e.xMn >= r.x && e.xMn <= r.x + r.w) {
        const y = e.yMn + 6;
        c.fillStyle = this.rgba(blueCol, 0.22);
        c.beginPath(); c.arc(e.xMn, y - 1, 6.5, 0, Math.PI * 2); c.fill();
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
  for (const k of ["cyellow", "axis", "grid", "cgreen", "cforce", "muted", "yline", "axis2", "card", "st0", "st1", "st2", "st3", "st4", "cblue", "orange", "warn", "ink", "ink2", "gtxt"]) TH[k] = s.getPropertyValue("--" + k).trim();
  TH.caxisY = s.getPropertyValue("--caxis-y").trim() || TH.cgreen;
  TH.canvasBg = s.getPropertyValue("--canvas-bg").trim() || TH.card;
  TH.onAcc = s.getPropertyValue("--on-accent").trim() || "#061b0b";
  TH.fontSans = s.getPropertyValue("--font-sans").trim() || "Roboto, system-ui, sans-serif";
  TH.fontMono = s.getPropertyValue("--font-mono").trim() || "ui-monospace, Roboto Mono, monospace";
  TH.fsLbl = parseFloat(s.getPropertyValue("--fs-label")) || 11.5;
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

// Exposure segment spans and exposure-to-exposure layer cycle durations computed from readings (cached per tick)
let _ltLen = -1, _ltSeq = -1, _ltCache = null;
function layerTimings() {
  if (_ltCache && _ltLen === readings.length && _ltSeq === lastSeq) return _ltCache;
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
  _ltLen = readings.length; _ltSeq = lastSeq;
  _ltCache = {expSpan, cycles, last};
  return _ltCache;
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

function humanCurveFlag(f) {
  return ({
    "M-peak": "2-stage peel",
    "Work drop": "Weak pull",
    "Shape shift": "Shape changed",
    "Chatter": "Sticky peel",
    "Plateau": "Slow release"
  })[f] || f;
}
window.sgHumanCurveFlag = humanCurveFlag;

function curveFlagLabels(fl) {
  const out = [];
  if (fl & 1) out.push("M-peak");
  if (fl & 2) out.push("Work drop");
  if (fl & 4) out.push("Shape shift");
  if (fl & 8) out.push("Chatter");
  if (fl & 16) out.push("Plateau");
  return out;
}
window.sgCurveFlagLabels = curveFlagLabels;

function fmtAvgPull(wk, spanDeg) {
  if (!Number.isFinite(wk)) return "–";
  const deg = (Number.isFinite(spanDeg) && spanDeg >= 5) ? spanDeg : 60;
  const g = wk / deg;
  if (g >= 1000) return `${fmtFix(g / 1000, 2)} kg`;
  return `${Math.round(g)} g`;
}
window.sgFmtAvgPull = fmtAvgPull;

window.sgBuildWaveSvg = function(cur, ref, opts) {
  const o = opts || {};
  const tile = !!o.tile;
  const W = o.w || (tile ? 260 : 360), H = tile ? 62 : 94;
  const pL = tile ? 3 : 42, pR = tile ? 3 : 8, pT = tile ? 6 : 8, pB = tile ? 4 : 18;
  const pw = W - pL - pR, ph = H - pT - pB;
  const isTime = o.xMode === "time";
  const stepX = isTime ? (o.stepS > 0 ? o.stepS : 0.1) : ((o.nb && o.nb > 0) ? (140 / o.nb) : (140 / 40));
  const arrC = Array.isArray(cur) ? cur : [];
  const arrR = Array.isArray(ref) ? ref : [];
  let peakG = 0;
  for (let i = 0; i < arrC.length; i++) if (arrC[i] > peakG) peakG = arrC[i];
  for (let i = 0; i < arrR.length; i++) if (arrR[i] > peakG) peakG = arrR[i];
  let maxG = tile ? Math.max(20, peakG * 1.18) : Math.max(isTime ? 100 : 200, peakG);
  if (!tile) maxG = Math.ceil((maxG * 1.12) / 100) * 100;
  const useKg = maxG >= 2000;
  const fmtY = v => useKg ? `${fmtFix(v / 1000, v >= 10000 ? 0 : 1)} kg` : `${Math.round(v)} g`;
  const rawMaxX = Math.max(arrC.length, arrR.length) * stepX;
  const maxX = isTime
    ? Math.max(0.8, Math.min(1.6, Math.ceil(rawMaxX * 5) / 5))
    : tile
      ? Math.max(24, Math.min(140, Math.max(rawMaxX, Number.isFinite(o.stopDeg) ? o.stopDeg : 0) * 1.04))
      : Math.max(70, Math.min(140, Math.ceil(rawMaxX / 10) * 10));
  const xAt = xv => pL + (Math.max(0, Math.min(maxX, xv)) / maxX) * pw;
  const yAt = g => pT + ph - (Math.max(0, Math.min(maxG, g)) / maxG) * ph;

  const mkPath = arr => {
    if (!arr.length) return "";
    let d = "";
    for (let i = 0; i < arr.length; i++) {
      const xv = (i + 0.5) * stepX;
      d += (i ? "L" : "M") + xAt(xv).toFixed(1) + "," + yAt(arr[i]).toFixed(1);
    }
    return d;
  };
  const dC = mkPath(arrC), dR = mkPath(arrR);
  let areaC = "";
  if (arrC.length) {
    const x0 = xAt(0.5 * stepX).toFixed(1), x1 = xAt((arrC.length - 0.5) * stepX).toFixed(1), yb = (pT + ph).toFixed(1);
    areaC = `${dC}L${x1},${yb}L${x0},${yb}Z`;
  }
  let grid = "";
  if (tile) {
    const yb = (pT + ph).toFixed(1), ym = (pT + ph * 0.5).toFixed(1);
    grid += `<line x1="${pL}" y1="${ym}" x2="${W - pR}" y2="${ym}" stroke="var(--line)" stroke-width="1" stroke-dasharray="2,4" opacity=".55"/>`;
    grid += `<line x1="${pL}" y1="${yb}" x2="${W - pR}" y2="${yb}" stroke="var(--line)" stroke-width="1" opacity=".8"/>`;
    if (peakG > 0.5) {
      grid += `<text x="${pL + 2}" y="${pT + 7}" text-anchor="start" fill="var(--muted)" font-size="9" font-weight="500">${fmtY(peakG)}</text>`;
    }
  } else {
    [0, 0.5, 1].forEach(f => {
      const y = (pT + ph * (1 - f)).toFixed(1);
      grid += `<line x1="${pL}" y1="${y}" x2="${W - pR}" y2="${y}" stroke="var(--line)" stroke-width="1"/>`;
      if (f > 0) grid += `<text x="${pL - 4}" y="${(+y + 3).toFixed(1)}" text-anchor="end" fill="var(--muted)" font-size="8.5">${fmtY(maxG * f)}</text>`;
    });
    if (isTime) {
      const preS = Number.isFinite(o.preS) ? o.preS : 0.25;
      const tStep = 0.25;
      for (let t = 0; t <= maxX + 1e-6; t += tStep) {
        const x = xAt(t).toFixed(1);
        const rel = t - preS;
        const lbl = Math.abs(rel) < 0.03 ? "0s" : `${rel > 0 ? "+" : ""}${+rel.toFixed(2)}s`;
        grid += `<text x="${x}" y="${H - 4}" text-anchor="middle" fill="var(--muted)" font-size="8.5">${lbl}</text>`;
      }
    } else {
      for (let deg = 0; deg <= maxX; deg += (maxX <= 90 ? 20 : 30)) {
        const x = xAt(deg).toFixed(1);
        grid += `<text x="${x}" y="${H - 4}" text-anchor="middle" fill="var(--muted)" font-size="8.5">${deg}°</text>`;
      }
    }
  }
  let marks = "";
  if (isTime) {
    const preS = Number.isFinite(o.preS) ? o.preS : 0.25;
    if (preS > 0 && preS <= maxX) {
      const x = xAt(preS).toFixed(1);
      marks += `<line x1="${x}" y1="${pT}" x2="${x}" y2="${pT + ph}" stroke="var(--muted)" stroke-width="1" stroke-dasharray="2,2"/>`;
    }
    if (Number.isFinite(o.waitS) && o.waitS > 0 && preS + o.waitS <= maxX) {
      const x = xAt(preS + o.waitS).toFixed(1);
      marks += `<line x1="${x}" y1="${pT}" x2="${x}" y2="${pT + ph}" stroke="var(--pu)" stroke-width="1" stroke-dasharray="2,2"/>`;
    }
  } else {
    if (Number.isFinite(o.sepDeg) && o.sepDeg > 0 && o.sepDeg <= maxX) {
      const x = xAt(o.sepDeg).toFixed(1);
      marks += `<line x1="${x}" y1="${pT}" x2="${x}" y2="${pT + ph}" stroke="var(--gfill)" stroke-width="1" stroke-dasharray="2,2" opacity=".85"/>`;
    }
    if (Number.isFinite(o.stopDeg) && o.stopDeg > 0 && o.stopDeg <= maxX) {
      const x = xAt(o.stopDeg).toFixed(1);
      marks += `<line x1="${x}" y1="${pT}" x2="${x}" y2="${pT + ph}" stroke="var(--pu)" stroke-width="1" stroke-dasharray="2,2" opacity=".85"/>`;
    }
  }
  const gid = o.gid || "sgwgrad";
  const strokeCol = o.stroke || (isTime ? "var(--cgreen)" : "var(--cblue)");
  const defs = tile
    ? `<defs><linearGradient id="${gid}" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="${strokeCol}" stop-opacity=".34"/><stop offset="100%" stop-color="${strokeCol}" stop-opacity=".02"/></linearGradient></defs>`
    : "";
  const areaAttrs = tile
    ? `fill="url(#${gid})"`
    : (isTime ? `fill="var(--cgreen)" fill-opacity=".16"` : `fill="var(--area-tint)"`);
  return defs + grid + marks
    + (dR ? `<path d="${dR}" fill="none" stroke="var(--muted)" stroke-width="${tile ? "1.3" : "1.4"}" stroke-dasharray="3,2.5" opacity=".75"/>` : "")
    + (areaC ? `<path d="${areaC}" ${areaAttrs} stroke="none"/>` : "")
    + (dC ? `<path d="${dC}" fill="none" stroke="${strokeCol}" stroke-width="${tile ? "2.1" : "1.8"}" stroke-linejoin="round" stroke-linecap="round"/>` : "");
};

let _curveKey = "";
function renderCurvePanel() {
  const box = $("curvebox");
  if (!box) return;
  const printing = !!(L && L.job && L.job.active);
  const C = printing && L.curve && L.curve.ok ? L.curve : null;
  if (!C || !Array.isArray(C.cur) || !C.cur.length) {
    if (_curveKey === "empty") return;
    _curveKey = "empty";
    $("curvetitle").textContent = "Peel Curve";
    $("curvesub").textContent = "";
    $("curvesub").className = "fstat-sub";
    $("curvesvg").innerHTML = window.sgBuildWaveSvg([], null, {tile: true, w: 360});
    $("curvemeta").textContent = "";
    box.dataset.tipT = "Peel Force Curve";
    box.dataset.tipD = "The curve appears when the printer records a release with enough force samples.";
    return;
  }
  const waveAdj = !!(L && L.tauto && L.tauto.on && (L.tauto.fl & 64));
  const last = L.peel && L.peel.h && L.peel.h.length ? L.peel.h[L.peel.h.length - 1] : null;
  const P = last && last[0] === C.l ? last : null;
  const stop = P ? (P[2] ? P[5] : 140) : 0;
  const key = `${C.l}|${C.fl}|${C.wk}|${C.r}|${C.en}|${C.nb}|${waveAdj ? 1 : 0}|${P ? stop + "," + P[10] : ""}`;
  if (key === _curveKey) return;
  _curveKey = key;
  const fls = curveFlagLabels(C.fl || 0);
  const bad = (C.fl & (2 | 4)) !== 0;
  const humanFlag = f => ({
    "M-peak": "2-stage peel",
    "Work drop": "Weak pull",
    "Shape shift": "Shape changed",
    "Chatter": "Sticky peel",
    "Plateau": "Slow release"
  })[f] || f;
  $("curvetitle").textContent = `Peel Curve · L${C.l}`;
  const sub = $("curvesub");
  sub.textContent = fls.length
    ? humanFlag(fls[0])
    : waveAdj
      ? "Auto-adjusted"
      : C.r >= 70
        ? `Steady · ${C.r}%`
        : C.r > 0
          ? `Match ${C.r}%`
          : (C.en < 2 ? "Learning" : "Light layer");
  sub.className = "fstat-sub" + (!fls.length && !waveAdj ? " ok" : bad ? " bad" : " warn");
  const waveOpts = { nb: C.nb || 40, tile: true, w: 360 };
  if (P) { waveOpts.sepDeg = P[10]; waveOpts.stopDeg = stop; }
  $("curvesvg").innerHTML = window.sgBuildWaveSvg(C.cur, C.en >= 2 ? C.ema : null, waveOpts);
  const wpkTxt = C.wpk >= 2 ? `${C.wpk} peaks` : C.wpk === 1 ? "1 clean peak" : "flat";
  const avgPull = fmtAvgPull(C.wk, C.md || stop);
  box.dataset.tipT = `Peel Force Curve · Layer ${C.l}`;
  box.dataset.tipD = [
    "• Cyan — this layer's pull off the film",
    C.en >= 3 ? `• Dashed — average of last ${Math.min(C.en, 5)} layers` : "• Dashed — baseline (building…)",
    "• Green — layer released from film",
    "• Purple — tilt stopped",
    "",
    `Avg pull: ${avgPull} · Vibration: ${(C.cht || 0).toFixed(1)} g`,
    `Consistency: ${C.r > 0 ? C.r + "%" : "light/flat layer"} · Shape: ${wpkTxt}`
  ].join("\n");
  $("curvemeta").innerHTML =
    `<span>Avg pull <b>${avgPull}</b></span>` +
    `<span>Vibration <b>${(C.cht || 0).toFixed(1)} g</b></span>` +
    (stop > 0 ? `<span>Stop <b>${stop.toFixed(0)}°</b></span>` : (C.plt > 0 ? `<span>Hold <b>${C.plt.toFixed(0)}°</b></span>` : ""));
}

let _sigKey = "";
function renderPrintSignals() {
  const box = $("sigbox"), st = $("sigst"), ch = $("sigchips"), sub = $("sigsub");
  const flim = $("flim"), phm = $("phmode");
  if (!box || !st || !ch || !sub) return;
  if (!L) {
    if (_sigKey !== "none") {
      delete box.dataset.tipT; delete box.dataset.tipD;
      _sigKey = "none"; st.textContent = "–"; st.className = "fstat-sub"; ch.innerHTML = ""; sub.innerHTML = "";
      box.classList.remove("is-bad", "is-warn");
      if (flim) flim.textContent = "–";
      if (phm) { phm.textContent = "–"; phm.className = "fstat-mode"; }
    }
    return;
  }
  const flags = [];
  const TA = L.tauto && L.tauto.ok ? L.tauto : null;
  const taOn = !!(TA && TA.on);
  const printing = !!(L.job && L.job.active);
  const C = printing && L.curve && L.curve.ok ? L.curve : null;
  const sucSt = printing ? ((L.peel && typeof L.peel.suc === "number") ? L.peel.suc : (L.dl && typeof L.dl.sucst === "number" ? L.dl.sucst : 0)) : 0;
  if (flim) {
    if (taOn) flim.textContent = printing && TA.lim > 0 ? `${fmtG(TA.lim)} g` : "Auto";
    else if (L.dl && L.dl.on && L.dl.lim > 0) flim.textContent = `${fmtG(L.dl.lim)} g`;
    else flim.textContent = "Off";
  }
  if (phm) {
    if (taOn) {
      const pName = ["Delicate", "Balanced", "Fast"][TA.pre] || "Balanced";
      phm.textContent = `Full Auto · ${pName}`;
      phm.className = "fstat-mode auto";
    } else {
      phm.textContent = "Manual Tilt";
      phm.className = "fstat-mode";
    }
  }
  const vi = printing && TA && typeof window.sgViscInfo === "function" ? window.sgViscInfo(TA) : null;
  const H = typeof heat === "function" ? heat() : null;
  if (printing) {
    if (taOn) {
      if (TA.fl & 8) flags.push(["Suction guard", "bad"]);
      if (TA.fl & 128) flags.push([TA.fn > 0 && TA.fn < 0.99 ? `Neck ×${TA.fn.toFixed(2)}` : "Neck guard", "warn"]);
      if (TA.recovery) flags.push([`Peel recovery · ${TA.recovery}`, "warn"]);
      else if (TA.fl & 64) flags.push(["Wave tune", "info"]);
      if (TA.fl & 16) flags.push(["Overhang", "warn"]);
      if (TA.fl & 4) flags.push([`FEP +${(TA.fep || 0).toFixed(0)}°`, "warn"]);
      if (TA.fl & 32) flags.push([`${vi && vi.cls >= 4 ? "Heavy" : "Viscous"} ${(TA.visc || 1).toFixed(1)}×`, "warn"]);
      if (TA.aw) flags.push(["Static peel", "info"]);
      if (TA.fl & 2) flags.push(["Raft", "info"]);
    } else if (vi && vi.cls >= 3) {
      flags.push([`${vi.label} ${vi.idx.toFixed(1)}×${vi.arrow}`, "warn"]);
    }
    if (H && hasHeater(H) && H.boost > 0) flags.push([`Heat +${H.boost}°`, "info"]);
    if (C && C.fl) {
      if (C.fl & 2) flags.push(["Work drop", "bad"]);
      if (C.fl & 4) flags.push(["Shape shift", "bad"]);
      if (C.fl & 1) flags.push(["M-peak", "warn"]);
      if (C.fl & 8) flags.push(["Chatter", "warn"]);
      if (C.fl & 16) flags.push(["Plateau", "warn"]);
    }
    if (L.dl && L.dl.mode === 3) flags.push(["Auto-slow", "info"]);
    if (L.limg && L.limg.cav >= 0.5) {
      if (sucSt === 2 && !(taOn && (TA.fl & 8))) flags.push(["Suction cup", "bad"]);
      else if (sucSt !== 2) flags.push([`Cavity ${L.limg.cav.toFixed(1)} cm²`, "info"]);
    }
  }
  const viscValTxt = printing && vi
    ? (vi.n >= 2 ? `${vi.label} ${vi.idx.toFixed(2)}×${vi.arrow}` : "Learning")
    : "–";
  const fepTxt = printing && TA ? `${(TA.fep || 0) >= 0 ? "+" : ""}${(TA.fep || 0).toFixed(1)}°` : "–";
  const frontTxt = printing
    ? (TA && TA.ec > 0 ? `${TA.ec.toFixed(1)} cm²` : (L.limg && L.limg.cm2 > 0 ? `${L.limg.cm2.toFixed(1)} cm²` : "–"))
    : "–";
  const brakeTxt = printing && TA && TA.deff > 0 ? `${TA.deff.toFixed(0)} °/s²` : "–";
  const physHtml = TA
    ? `<span>Resin <b>${viscValTxt}</b></span><span>FEP <b>${fepTxt}</b></span><span>Front <b>${frontTxt}</b></span><span>Brake <b>${brakeTxt}</b></span>`
    : (C
      ? `<span>Match <b>${C.r >= 0 ? C.r + "%" : "…"}</b></span><span>Pull <b>${fmtAvgPull(C.wk, C.md)}</b></span><span>Area <b>${frontTxt}</b></span><span>Islands <b>${L.limg && L.limg.isl > 0 ? L.limg.isl : "–"}</b></span>`
      : `<span>Resin <b>–</b></span><span>Area <b>${frontTxt}</b></span>`);
  // Keep alerts visible even when several Full Auto guards share the three slots.
  const priority = {bad: 0, warn: 1, info: 2};
  flags.sort((a, b) => priority[a[1]] - priority[b[1]]);
  const viscHint = vi && vi.cls >= 3
    ? (H && hasHeater(H) ? " Open Resin Heating to bump target (+3 °C) or enable Auto-Heat Boost." : " Consider warming resin or giving extra Max Wait / softer Return S2.")
    : "";
  const tailTxt = vi && vi.n >= 2 && vi.tail > 0 ? ` (drainage tail ${Math.round(vi.tail)} ms)` : "";
  const neckTxt = taOn && (TA.fl & 128) && TA.nk > 0 ? ` Neck guard reduces the peel force limit to protect narrow supports (${TA.nk.toFixed(1)} cm²).` : "";
  const awTxt = taOn && TA.aw ? " Static peel raises the minimum release speed because slowing down had little effect on peel stress." : "";
  const deffTxt = taOn && TA.deff > 0 ? `, estimated braking deceleration ${TA.deff.toFixed(0)} °/s²` : "";
  const tip = (flags.length ? `Active: ${flags.map(f => f[0]).join(", ")}. ` : "No anomalies or guard overrides active. ") +
    (TA ? `Squish Viscosity Index: ${viscValTxt}${tailTxt}, FEP stretch lag ${(TA.fep || 0).toFixed(1)}°${deffTxt}.${neckTxt}${awTxt}${viscHint}` : "Monitors Auto Tilt guards, suction cups, and waveform anomalies.");
  const key = `${printing ? 1 : 0}|${physHtml}|${tip}`;
  if (key === _sigKey) return;
  _sigKey = key;
  const hasBad = flags.some(f => f[1] === "bad");
  const hasWarn = flags.some(f => f[1] === "warn");
  box.classList.toggle("is-bad", hasBad);
  box.classList.toggle("is-warn", !hasBad && hasWarn);
  if (flags.length) {
    st.textContent = hasBad ? `${flags.length} alert` : `${flags.length} active`;
    st.className = "fstat-sub " + (hasBad ? "bad" : hasWarn ? "warn" : "info");
    const shown = flags.slice(0, 3);
    const extra = flags.length - shown.length;
    ch.innerHTML = shown.map(([t, c]) => `<span class="sig-chip ${c}">${esc(t)}</span>`).join("") +
      (extra > 0 ? `<span class="sig-chip neu">+${extra}</span>` : "");
  } else {
    st.textContent = printing ? "All clear" : "";
    st.className = "fstat-sub" + (printing ? " ok" : "");
    ch.innerHTML = `<span class="sig-idle">${printing ? "Normal peel" : "No active flags"}</span>`;
  }
  sub.innerHTML = physHtml;
  box.dataset.tipT = "Live Print Signals";
  box.dataset.tipD = tip;
}

function renderClosedLoopPills() {
  const el = $("clpills");
  if (!el) return;
  if (!L) { el.hidden = true; renderCurvePanel(); renderPrintSignals(); return; }
  const TA = L.tauto && L.tauto.ok ? L.tauto : null;
  const autoTilt = !!(TA && TA.on);
  const printing = !!(L.job && L.job.active);
  const inRaft = !!(printing && autoTilt && (TA.fl & 2));
  const sucSt = printing ? ((L.peel && typeof L.peel.suc === "number") ? L.peel.suc : (L.dl && typeof L.dl.sucst === "number" ? L.dl.sucst : 0)) : 0;
  const cells = [];

  // 1. Geometry cell
  if (printing && L.limg && L.limg.seq > 0 && L.limg.cm2 > 0) {
    const li = L.limg;
    let detail;
    if (li.isl > 1) detail = `max ${(li.max_isl || 0).toFixed(1)} cm² · ${li.isl} islands`;
    else if (li.isl === 1) detail = `${li.pct.toFixed(1)}% · 1 island`;
    else {
      const mt = li.chord > 0 ? (li.mono >= 0.55 ? " · Solid" : li.mono <= 0.15 ? " · Islands" : " · Mixed") : "";
      detail = `${li.pct.toFixed(1)}%${mt}`;
    }
    let gTag = "Solid body", gCls = "info", cellSt = "";
    if (li.cav >= 0.5 && sucSt === 2) { gTag = `Suction ${li.cav.toFixed(1)} cm²`; gCls = "bad"; cellSt = " is-bad"; }
    else if (li.cav >= 0.5) { gTag = `Cavity ${li.cav.toFixed(1)} cm²`; gCls = "warn"; cellSt = " is-warn"; }
    else if (inRaft) { gTag = "Raft layer"; gCls = "info"; }
    else if (li.max_isl > 0 && li.max_isl < 1.5) { gTag = "Thin supports"; gCls = "ok"; }
    cells.push(`<div class="logic-cell geom${cellSt}" data-tip-t="Layer Geometry &amp; Classification" data-tip-d="Decoded directly from the LCD RLE stream. Largest connected island drives suction and chooses between Thin supports shortcut (&lt; 1.5 cm²) and Solid body gate.">` +
      `<div class="logic-head"><span class="logic-k">Geometry</span><span class="sig-chip ${gCls}">${gTag}</span></div>` +
      `<div class="logic-main"><span class="logic-val">${li.cm2.toFixed(1)} cm²</span><span class="logic-det">${detail}</span></div></div>`);
  } else {
    cells.push(`<div class="logic-cell geom"><div class="logic-head"><span class="logic-k">Geometry</span><span class="sig-chip neu">Waiting</span></div>` +
      `<div class="logic-main"><span class="logic-val">–</span><span class="logic-det">No layer decoded</span></div></div>`);
  }

  // 2. Dynamic Wait cell
  const W = L.wait;
  const lw = printing && W && Array.isArray(W.last) && W.last.length ? W.last[W.last.length - 1] : null;
  if (W && (W.dw || autoTilt)) {
    const wSec = lw && typeof lw[1] === "number" ? lw[1] : null;
    const hitMax = !!(lw && lw[2]);
    const wWin = autoTilt ? TA.dww : (W.win || 0);
    const wGrad = autoTilt ? TA.dwg : (W.grad || 0);
    let wTag = "Ready", wCls = "neu", cellSt = "";
    if (hitMax) { wTag = "Hit max"; wCls = "warn"; cellSt = " is-warn"; }
    else if (inRaft) { wTag = "Raft settle"; wCls = "info"; }
    else if (wSec !== null) {
      wTag = wSec <= 1.0 ? "Fast settle" : "Settling";
      wCls = wSec <= 1.0 ? "ok" : "info";
    }
    const det = (autoTilt && !printing) ? "Closed-loop" : (wWin > 0 ? `${wWin.toFixed(1)} s win · ${wGrad.toFixed(1)} g` : "Closed-loop");
    cells.push(`<div class="logic-cell wait${cellSt}" data-tip-t="Dynamic Wait Settling" data-tip-d="Holds before UV exposure until squish force stops decaying below the active threshold over the hold window.">` +
      `<div class="logic-head"><span class="logic-k">Dynamic Wait</span><span class="sig-chip ${wCls}">${wTag}</span></div>` +
      `<div class="logic-main"><span class="logic-val">${wSec !== null ? wSec.toFixed(1) + " s" : "–"}</span><span class="logic-det">${det}</span></div></div>`);
  } else {
    cells.push(`<div class="logic-cell wait"><div class="logic-head"><span class="logic-k">Dynamic Wait</span><span class="sig-chip neu">Off</span></div>` +
      `<div class="logic-main"><span class="logic-val">Stock</span><span class="logic-det">Fixed slicer wait</span></div></div>`);
  }

  // 3. Dynamic Lift cell
  if (L.dl && (L.dl.on || autoTilt)) {
    const D = L.dl, sp = typeof dlSpeeds === "function" ? dlSpeeds() : null;
    if (!printing) {
      const det = autoTilt ? "Full Auto" : (sp ? `${sp[0]} °/s base` : "100% base");
      cells.push(`<div class="logic-cell lift" data-tip-t="Dynamic Lift Speed Controller" data-tip-d="Closed-loop peel speed controller. Slows down when peel force exceeds Peel Limit and ramps back up when layers peel cleanly.">` +
        `<div class="logic-head"><span class="logic-k">Dynamic Lift</span><span class="sig-chip neu">Ready</span></div>` +
        `<div class="logic-main"><span class="logic-val">–</span><span class="logic-det">${det}</span></div></div>`);
    } else {
      const spd = sp ? Math.round(Math.min(sp[0], Math.max(10, sp[0] * D.f))) : 0;
      let lTag = "Steady", lCls = "ok", cellSt = "";
      if (autoTilt && TA.aw) { lTag = "Static peel"; lCls = "info"; }
      else if (D.mode === 3) { lTag = "Auto-slow"; lCls = "warn"; cellSt = " is-warn"; }
      else if (D.mode === 1) { lTag = "Reducing"; lCls = "warn"; cellSt = " is-warn"; }
      else if (D.mode === 2 && D.f < 0.999) { lTag = "Ramping ↑"; lCls = "info"; }
      else if (D.f >= 0.999) { lTag = "Max speed"; lCls = "ok"; }
      const dlLast = Array.isArray(D.h) && D.h.length ? D.h[D.h.length - 1] : null;
      const dlPk = dlLast && typeof dlLast[1] === "number" && dlLast[1] > 0 ? dlLast[1] : 0;
      const det = dlPk > 0 ? `last ${fmtG(dlPk)} g` : `${Math.round(D.f * 100)}% base`;
      cells.push(`<div class="logic-cell lift${cellSt}" data-tip-t="Dynamic Lift Speed Controller" data-tip-d="Closed-loop peel speed controller. Slows down when peel force exceeds Peel Limit and ramps back up when layers peel cleanly.">` +
        `<div class="logic-head"><span class="logic-k">Dynamic Lift</span><span class="sig-chip ${lCls}">${lTag}</span></div>` +
        `<div class="logic-main"><span class="logic-val">${spd ? spd + " °/s" : "ON"}</span><span class="logic-det">${det}</span></div></div>`);
    }
  } else {
    cells.push(`<div class="logic-cell lift"><div class="logic-head"><span class="logic-k">Dynamic Lift</span><span class="sig-chip neu">Off</span></div>` +
      `<div class="logic-main"><span class="logic-val">Fixed</span><span class="logic-det">Static release speed</span></div></div>`);
  }

  // 4. Dynamic Tilt cell
  const P = L.peel;
  if (P && P.ok && (P.on || autoTilt)) {
    const last = printing && P.h && P.h.length ? P.h[P.h.length - 1] : null;
    const r = printing ? (P.tilt_reason || "") : "";
    const reason = last && tiltReasons.get(r);
    const min = autoTilt ? TA.min : P.min;
    const tone = (r === "SENSOR_LOST" || r === "NO_SAMPLES" || r === "NO_GEOMETRY" || r === "STOP_NOT_APPLIED") ? "bad"
      : (r === "AUTO_SLOW_GATE" || r === "SUCTION_GATE" || r === "SECOND_PULL" || r === "REBOUND_LOST" || r === "NO_RELEASE" || r === "LATE_TRIGGER") ? "warn"
      : (r === "MULTI_GATE" || r === "RAFT" || r === "BASE" || r === "OBSERVE" || r === "AUTO_ANGLE" || r === "LARGE_PART") ? "info" : "ok";
    const shortRule = {
      MIN_ANGLE: "Min angle", MULTI_GATE: "Multi-part gate", AUTO_SLOW_GATE: "Auto-Slow gate",
      SUCTION_GATE: "Suction gate", NO_GEOMETRY: "No geometry", FOLLOW: "Follow-through",
      AUTO_ANGLE: "Part size", LARGE_PART: "Large 140°",
      LIGHT_FOLLOW: "Light follow", RAFT: "Raft 140°", BASE: "Base 140°",
      SENSOR_LOST: "Sensor lost", NO_SAMPLES: "No samples", OBSERVE: "Observing",
      STOP_NOT_APPLIED: "Not applied", REBOUND_LOST: "Rebound lost", SECOND_PULL: "2nd pull",
      NO_RELEASE: "No release", STOP_MARGIN: "Brake margin", LATE_TRIGGER: "Late trigger"
    }[r] || (last ? "Active" : (autoTilt && !printing ? "Ready" : `Min ${min}°`));
    let valTxt = (autoTilt && !printing) ? "–" : `min ${min}°`, detTxt = (autoTilt && !printing) ? "Full Auto" : "Ready";
    if (last) {
      const ang = last[5].toFixed(0);
      if (last[2]) { valTxt = `${ang}°`; detTxt = `saved ${(140 - last[5]).toFixed(0)}°`; }
      else if (r === "OBSERVE") { valTxt = `~${ang}°`; detTxt = "estimated"; }
      else { valTxt = "140°"; detTxt = "full stroke"; }
    }
    const cellSt = tone === "bad" ? " is-bad" : tone === "warn" ? " is-warn" : "";
    const tip = reason ? ` data-tip-t="Dynamic Tilt · ${r}" data-tip-d="Active rule on layer ${Number(last[0])}: ${reason}."` : "";
    cells.push(`<div class="logic-cell tilt${cellSt}"${tip}>` +
      `<div class="logic-head"><span class="logic-k">Dynamic Tilt</span><span class="sig-chip ${last ? tone : "neu"}">${shortRule}</span></div>` +
      `<div class="logic-main"><span class="logic-val">${valTxt}</span><span class="logic-det">${detTxt}</span></div></div>`);
  } else {
    cells.push(`<div class="logic-cell tilt"><div class="logic-head"><span class="logic-k">Dynamic Tilt</span><span class="sig-chip neu">Off</span></div>` +
      `<div class="logic-main"><span class="logic-val">140°</span><span class="logic-det">Fixed full stroke</span></div></div>`);
  }

  el.hidden = false;
  const html = cells.join("");
  if (el.innerHTML !== html) el.innerHTML = html;
  renderCurvePanel();
  renderPrintSignals();
}

const CHART_JITTER_BUF_S = 0.22; // 220 ms playback buffer absorbs 100 ms live.json cadence + Wi-Fi/eMMC jitter
let _chartHead = null;           // smoothed right-edge timestamp (printer seconds)
let _chartClockOff = null;       // EMA of (latestSampleT - performance.now() / 1000)
let _chartRaf = 0;               // active requestAnimationFrame handle
let _chartLastFrameMs = 0;       // performance.now() of previous rAF
let _chartLastDataMs = 0;        // performance.now() when readings last advanced
let _chartLastLatestT = -Infinity;

function chartNeedRaf() {
  if (document.hidden || chartMode !== "live" || chartPaused) return false;
  if (typeof curTab !== "undefined" && curTab !== "overview") return false;
  if (!L || !L.ref || !readings.length) return false;
  const box = $("chartbox");
  return !!(box && box.clientWidth && box.clientHeight);
}

function chartStopRaf() {
  if (_chartRaf) { cancelAnimationFrame(_chartRaf); _chartRaf = 0; }
  _chartLastFrameMs = 0;
}

function chartStartRaf() {
  if (!_chartRaf && chartNeedRaf()) {
    _chartLastFrameMs = 0;
    _chartRaf = requestAnimationFrame(chartFrame);
  }
}

function chartFrame(nowMs) {
  _chartRaf = 0;
  if (!chartNeedRaf()) { _chartLastFrameMs = 0; return; }
  const latestT = readings[readings.length - 1][1];
  const firstT = readings[0][1];
  const nowS = nowMs / 1000;
  if (_chartClockOff === null || !Number.isFinite(_chartClockOff)) {
    _chartClockOff = latestT - nowS;
  }
  const idealT = Math.min(latestT, Math.max(firstT, nowS + _chartClockOff - CHART_JITTER_BUF_S));
  const dt = _chartLastFrameMs ? Math.min(0.1, Math.max(0, (nowMs - _chartLastFrameMs) / 1000)) : 0;
  _chartLastFrameMs = nowMs;
  if (_chartHead === null || !Number.isFinite(_chartHead) || Math.abs(idealT - _chartHead) > 1.0) {
    _chartHead = idealT;
  } else if (dt > 0) {
    _chartHead += dt;
    const err = idealT - _chartHead;
    // Gentle PLL slew keeps scroll speed steady (~1.00x) while tracking long-term clock drift
    _chartHead += err * Math.min(1, dt * 2.0);
    if (_chartHead > latestT) _chartHead = latestT;
    if (_chartHead < firstT) _chartHead = firstT;
  }
  drawChart(_chartHead);
  if (nowMs - _chartLastDataMs < 1500 || _chartHead < latestT - 0.002) {
    _chartRaf = requestAnimationFrame(chartFrame);
  } else {
    _chartLastFrameMs = 0;
  }
}

function chartOnData() {
  renderClosedLoopPills();
  const nowMs = performance.now();
  const latestT = readings.length ? readings[readings.length - 1][1] : -Infinity;
  if (Number.isFinite(latestT) && latestT !== _chartLastLatestT) {
    const sampleOff = latestT - nowMs / 1000;
    if (latestT < _chartLastLatestT - 2 || _chartClockOff === null || Math.abs(sampleOff - _chartClockOff) > 1.0) {
      _chartClockOff = sampleOff;
      _chartHead = null;
    } else {
      _chartClockOff += (sampleOff - _chartClockOff) * 0.12;
    }
    _chartLastLatestT = latestT;
    _chartLastDataMs = nowMs;
  }
  if (chartNeedRaf()) {
    chartStartRaf();
  } else {
    chartStopRaf();
    drawChart();
  }
}

function drawChart(tEndOverride) {
  if (tEndOverride === undefined) {
    renderClosedLoopPills();
    if (chartNeedRaf()) {
      chartStartRaf();
      if (_chartHead !== null && Number.isFinite(_chartHead)) tEndOverride = _chartHead;
    }
  }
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
  const useSmooth = typeof tEndOverride === "number" && Number.isFinite(tEndOverride) && !chartPaused && srcReadings.length > 0;
  const tEnd = useSmooth ? tEndOverride : (srcReadings.length ? srcReadings[srcReadings.length - 1][1] : Date.now() / 1000);
  const t0 = tEnd - winS;
  const pts = [];
  if (L && L.ref && srcReadings.length) {
    // Binary search for the first reading near t0 so 60fps rAF stays O(window) even with 15m/36k samples
    let bLo = 0, bHi = srcReadings.length;
    while (bLo < bHi) {
      const mid = (bLo + bHi) >> 1;
      if (srcReadings[mid][1] < t0) bLo = mid + 1; else bHi = mid;
    }
    const startIdx = Math.max(0, bLo - 4);
    let prevT = -Infinity, needSort = false, nextAfter = null;
    for (let i = startIdx; i < srcReadings.length; i++) {
      const r = srcReadings[i], t = r[1];
      if (t < t0) continue;
      if (t > tEnd) {
        if (useSmooth) { nextAfter = r; break; }
        if (t > tEnd + 1) break;
      }
      if (t < prevT) needSort = true;
      prevT = t;
      pts.push([t, grams(r[2]), r]);
    }
    if (needSort) pts.sort((a, b) => a[0] - b[0]);
    // Linearly interpolate right-edge sample at tEnd so the live curve & glowing head dot glide smoothly at display FPS
    if (useSmooth && nextAfter && pts.length) {
      const prev = pts[pts.length - 1], dtSpan = nextAfter[1] - prev[0];
      if (dtSpan > 1e-4 && dtSpan <= 1.0 && tEnd > prev[0]) {
        const f = (tEnd - prev[0]) / dtSpan;
        const interpRaw = prev[2][2] + (nextAfter[2] - prev[2][2]) * f;
        pts.push([tEnd, grams(interpRaw), prev[2]]);
      }
    }
  }
  const tp = srcTemps.filter(p => p[0] >= t0 && p[0] <= tEnd), tgt = heatTarget();
  const showTempAxis = !!(L && L.heat && L.heat.has_heater) || tp.length > 0 || tgt != null;
  const dlLim = CDL_ON && L ? ((L.job && L.job.active && L.tauto && L.tauto.on && L.tauto.lim > 0) ? L.tauto.lim : (L.dl && L.dl.lim > 0 ? L.dl.lim : 0)) : 0;

  const fAx = SGChartFx.fontPx(-0.5);
  const L_ = Math.max(50, Math.round(fAx * 4.5)), R = showTempAxis ? Math.max(38, Math.round(fAx * 3.4)) : 14, T = 10, B = Math.max(22, Math.round(fAx * 2.1)), pw = W - L_ - R, ph = H - T - B;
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

  c.font = `${fAx}px ${TH.fontMono}`; c.textBaseline = "middle";
  // right axis: vat temperature ONLY on heater-equipped printers (hidden on 12K / M5U!)
  if (showTempAxis) {
    c.fillStyle = TH.cyellow; c.textAlign = "left";
    for (let d = 0; d <= TMAX; d += 10) c.fillText(d + "°", W - R + 6, YT(d));
  }
  // recessive dashed grid + bold 0 g baseline + y labels
  for (let g = lo; g <= hi + 1e-9; g += step) {
    const isZero = Math.abs(g) < 1e-6;
    c.strokeStyle = isZero ? TH.axis : TH.grid; c.lineWidth = 1;
    if (!isZero) c.setLineDash([2, 4]);
    c.beginPath(); c.moveTo(L_, Math.round(Y(g)) + .5); c.lineTo(W - R, Math.round(Y(g)) + .5); c.stroke();
    c.setLineDash([]);
    c.fillStyle = isZero ? TH.ink2 : TH.caxisY; c.textAlign = "right";
    c.fillText(step < 1 ? fmtFix(g, 1) : fmtNum(Math.round(g)), L_ - 6, Y(g));
  }
  // x labels: seconds ago
  c.fillStyle = TH.muted; c.textAlign = "center"; c.textBaseline = "top";
  const xs = winS <= 15 ? 5 : winS <= 30 ? 10 : winS <= 120 ? 30 : 120;
  for (let a = 0; a <= winS; a += xs) c.fillText(a ? `-${a >= 60 ? a / 60 + "m" : a + "s"}` : "now", X(tEnd - a), H - B + 6);

  const plotR = {x: L_, y: T, w: pw, h: ph};
  // stages: gradient shaded bands behind the lines, top accent bar, frosted pills
  $("stglg").hidden = !STG_ON;
  if (STG_ON && pts.length) {
    const segs = [];                                         // [stage, x0, x1]
    pts.forEach((p, i) => {
      const st = STAGE_OF[p[2][3]] ?? -1, xa = i ? (X(pts[i - 1][0]) + X(p[0])) / 2 : X(p[0]), last = segs[segs.length - 1];
      if (last && last[0] === st) last[2] = X(p[0]); else { if (last) last[2] = xa; segs.push([st, xa, X(p[0])]); }
    });
    if (segs.length) segs[segs.length - 1][2] = Math.min(X(tEnd), L_ + pw);
    SGChartFx.drawStages(c, plotR, segs, STAGES.map(s => TH[s[1]]), TH.yline, TH.fontSans, TH.canvasBg);
  }

  // Dynamic Lift limit + 75-100% steady deadband (peel force is negative on the live chart)
  $("lg-lim").hidden = !showDlLine;
  if (showDlLine) {
    SGChartFx.drawDlLimit(c, plotR, Y(-dlLim), Y(-dlLim * 0.75), dlLim, TH.warn, TH.fontMono, TH.canvasBg);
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
    c.fillStyle = SGChartFx.rgba(TH.cgreen, 0.11);
    c.fillRect(L_, yTop, pw, yBot - yTop);
    c.strokeStyle = SGChartFx.rgba(TH.cgreen, 0.55); c.lineWidth = 1; c.setLineDash([4, 3]);
    c.beginPath(); c.moveTo(L_, yTop); c.lineTo(W - R, yTop); c.moveTo(L_, yBot); c.lineTo(W - R, yBot); c.stroke();
    c.setLineDash([]);
    SGChartFx.pill(c, W - R - 6, Math.max(T + 10, yTop - 11), `DW ±${gr.toFixed(1)} g`, TH.cgreen, SGChartFx.rgba(TH.canvasBg, 0.88), SGChartFx.rgba(TH.cgreen, 0.45), "right", TH.fontMono, fAx - 0.5);
  }

  // Dual-color subtle gradient fill (+g emerald above 0, -g cyan below 0) + glowing 2px force curve
  c.save(); c.beginPath(); c.rect(L_, T, pw, ph); c.clip();
  const runs = [[]];
  if (pts.length > pw * 2.5) {
    // Min/max decimation per pixel column so 5m/15m windows render in <1 ms without losing peel peaks
    const nCol = Math.max(1, Math.ceil(pw));
    let curCol = -1, cMin = null, cMax = null, prevT = null;
    const flushCol = () => {
      if (!cMin) return;
      if (cMin === cMax) runs[runs.length - 1].push([X(cMin[0]), Y(cMin[1])]);
      else if (cMin[0] <= cMax[0]) { runs[runs.length - 1].push([X(cMin[0]), Y(cMin[1])], [X(cMax[0]), Y(cMax[1])]); }
      else { runs[runs.length - 1].push([X(cMax[0]), Y(cMax[1])], [X(cMin[0]), Y(cMin[1])]); }
      cMin = cMax = null;
    };
    for (let i = 0; i < pts.length; i++) {
      const p = pts[i];
      if (prevT !== null && p[0] - prevT > 3) { flushCol(); runs.push([]); curCol = -1; }
      prevT = p[0];
      const col = Math.floor(((p[0] - t0) / winS) * nCol);
      if (col !== curCol) { flushCol(); curCol = col; cMin = cMax = p; }
      else { if (p[1] < cMin[1]) cMin = p; if (p[1] > cMax[1]) cMax = p; }
    }
    flushCol();
  } else {
    for (let i = 0; i < pts.length; i++) {
      if (i && pts[i][0] - pts[i - 1][0] > 3) runs.push([]);
      runs[runs.length - 1].push([X(pts[i][0]), Y(pts[i][1])]);
    }
  }
  SGChartFx.drawForceCurve(c, plotR, runs, Y(0), {posCol: TH.cforce, negCol: TH.cblue, strokeCol: TH.cforce, lineWidth: 2, fill: CFILL_ON});
  c.restore();

  // Layer boundary rounded pills (L10, L11, ...) near the bottom of the plot area
  {
    const bounds = [];
    let prevL = null;
    for (let i = 0; i < pts.length; i++) {
      const ln = pts[i][2][4];
      if (ln === "" || ln === prevL) continue;
      prevL = ln;
      if (i > 0) bounds.push([X(pts[i][0]), sessionLayerNumber(ln)]);
    }
    SGChartFx.drawLayerBounds(c, plotR, bounds, TH.axis2, TH.muted, TH.fontMono, TH.canvasBg);
  }

  // Dynamic Wait "Settled" markers: haloed green dot where phase transitions from wait -> exposure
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
    SGChartFx.drawSettleDots(c, plotR, dots, TH.cgreen, TH.canvasBg, winS <= 30, TH.fontMono);
  }

  // per layer: ▲ at the highest and ▼ at the lowest reading (only layers with a clear spread, so the idle noise stays clean)
  { const ext = layerExt(), items = [];
    for (const e of ext.values()) {
      if (e.mx[1] < t0 && e.mn[1] < t0) continue;
      if (e.mx[2] - e.mn[2] < 2 * (L && L.k ? L.k : 100)) continue;                  // spread under ~2 g: no marks
      items.push({xMx: X(e.mx[1]), yMx: Y(grams(e.mx[2])), xMn: X(e.mn[1]), yMn: Y(grams(e.mn[2]))});
    }
    SGChartFx.drawExtrema(c, plotR, items, TH.orange, TH.cblue, TH.canvasBg); }

  // Live glowing head dot at the latest sample
  if (pts.length && hover == null) {
    const lp = pts[pts.length - 1], lx = Math.min(L_ + pw, X(lp[0])), ly = Math.max(T + 9, Math.min(T + ph - 9, Y(lp[1])));
    SGChartFx.glowDot(c, lx, ly, TH.cforce, 3.8, TH.canvasBg);
  }

  // crosshair (vertical + horizontal + Y-axis pill) + structured tooltip
  const tip = $("tip");
  if (hover != null) {
    const tx = t0 + (hover - L_) / pw * winS;
    let best = pts[0]; for (const p of pts) if (Math.abs(p[0] - tx) < Math.abs(best[0] - tx)) best = p;
    const x = X(best[0]), y = Math.max(T, Math.min(T + ph, Y(best[1])));
    c.save();
    c.strokeStyle = SGChartFx.rgba(TH.axis2, 0.58); c.lineWidth = 1; c.setLineDash([3, 3]);
    c.beginPath(); c.moveTo(Math.round(x) + .5, T); c.lineTo(Math.round(x) + .5, T + ph); c.stroke();
    c.beginPath(); c.moveTo(L_, Math.round(y) + .5); c.lineTo(W - R, Math.round(y) + .5); c.stroke();
    c.restore();
    SGChartFx.glowDot(c, x, y, TH.cforce, 4.3, TH.canvasBg);
    SGChartFx.pill(c, L_ - 2, Math.max(T + 9, Math.min(T + ph - 9, y)), fmtG(best[1]), TH.onAcc, TH.cforce, TH.cforce, "right", TH.fontMono, fAx - 0.5);
    const r = best[2];
    let tc = null;
    for (const p of tp) if (tc == null || Math.abs(p[0] - best[0]) < Math.abs(tc[0] - best[0])) tc = p;
    if (tc && Math.abs(tc[0] - best[0]) > 2) tc = null;
    if (tc) SGChartFx.glowDot(c, x, YT(tc[1]), TH.cyellow, 4.2, TH.canvasBg);

    const phTxt = r[3] ? (STG_ON && STAGE_OF[r[3]] !== undefined ? STAGES[STAGE_OF[r[3]]][0] : PHASE[r[3]] || r[3]) : "";
    const hdL = (r[4] !== "" ? `Layer ${sessionLayerNumber(r[4])}` : "Live") + (phTxt ? ` · ${phTxt}` : "");
    let rowsHtml = `<div class="tip-r"><span><i class="tip-dot g"></i>Force</span><b class="ok-txt">${fmtG(best[1])} g</b></div>`;
    if (tc) rowsHtml += `<div class="tip-r"><span><i class="tip-dot w"></i>Vat temp</span><b class="warm">${tc[1].toFixed(1)} °C</b></div>`;
    const key = r[5] && r[4] !== "" ? r[5] + "|" + r[4] : null;
    const lt = key ? layerTimings() : null;
    if (r[3] === "exposure" && key) {
      const ln = +r[4], E = L && L.expo;
      const run = E && E.runs ? E.runs.find(x => ln >= x[0] && ln <= x[1]) : null;
      if (run && run[4] > 0) {
        const meas = (run[4] / 1000).toFixed(2) + " s";
        const plan = run[3] >= 0 ? ` (${(run[3] / 1000).toFixed(2)}s set)` : run[2] >= 0 ? ` (${(run[2] / 1000).toFixed(2)}s file)` : "";
        rowsHtml += `<div class="tip-r"><span><i class="tip-dot g"></i>Exposure</span><b>${meas}${plan}</b></div>`;
      } else {
        const sp = lt.expSpan.get(key);
        if (sp && sp.t1 > sp.t0) rowsHtml += `<div class="tip-r"><span><i class="tip-dot g"></i>Exposure</span><b>${(sp.t1 - sp.t0).toFixed(1)} s</b></div>`;
      }
    }
    const cyc = lt ? lt.cycles.get(key) : null;
    const e = key ? layerExt().get(key) : null;
    const tr = r[4] !== "" ? layerTrend.get(+r[4]) : null;
    if (tr && tr.cm2 != null) rowsHtml += `<div class="tip-r"><span><i class="tip-dot b"></i>Area</span><b class="c-blue">${tr.cm2.toFixed(1)} cm²</b></div>`;
    if (tr && tr.wait != null) rowsHtml += `<div class="tip-r"><span><i class="tip-dot p"></i>Dynamic Wait</span><b>${tr.wait.toFixed(2)} s</b></div>`;
    if (e) rowsHtml += `<div class="tip-r"><span><i class="tip-dot a"></i>Layer range</span><b>${fmtG(grams(e.mn[2]))}…${fmtG(grams(e.mx[2]))} g</b></div>`;
    if (cyc != null) rowsHtml += `<div class="tip-r"><span><i class="tip-dot"></i>Cycle</span><b>${cyc.toFixed(1)} s</b></div>`;

    tip.innerHTML = `<div class="tip-h"><span>${hdL}</span><span>${clock(best[0])}</span></div>` + rowsHtml;
    tip.style.display = "block";
    tip.style.left = Math.min(Math.max(x + 12, 4), W - tip.offsetWidth - 4) + "px";
    tip.style.top = Math.max(4, Math.min(H - tip.offsetHeight - 4, y - tip.offsetHeight - 10)) + "px";
  } else tip.style.display = "none";
}

function drawLayerChart(c, W, H) {
  $("lg-t").hidden = true; $("lg-tt").hidden = true;
  const all = Array.from(layerTrend.values()).sort((a, b) => a.layer - b.layer);
  const slice = winL >= all.length ? all : all.slice(all.length - winL);
  const dlLim = CDL_ON && L ? ((L.job && L.job.active && L.tauto && L.tauto.on && L.tauto.lim > 0) ? L.tauto.lim : (L.dl && L.dl.lim > 0 ? L.dl.lim : 0)) : 0;
  $("lg-lim").hidden = !(dlLim > 0);
  if (slice.length < 2) {
    c.fillStyle = TH.muted; c.font = `${SGChartFx.fontPx(0.5)}px ${TH.fontSans}`;
    c.textBaseline = "middle"; c.textAlign = "center";
    c.fillText("Per-layer trend builds automatically during a print (need ≥ 2 layers)", W / 2, H / 2);
    $("tip").style.display = "none";
    return;
  }
  const hasArea = slice.some(d => d.cm2 != null && d.cm2 > 0);
  const fAx = SGChartFx.fontPx(-0.5);
  const L_ = Math.max(50, Math.round(fAx * 4.5)), R = hasArea ? Math.max(48, Math.round(fAx * 4.4)) : 14, T = 10, B = Math.max(22, Math.round(fAx * 2.1)), pw = W - L_ - R, ph = H - T - B;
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

  c.font = `${fAx}px ${TH.fontMono}`; c.textBaseline = "middle";
  for (let g = 0; g <= hiG + 1e-9; g += stepG) {
    const y = Math.round(YG(g)) + .5;
    c.strokeStyle = g === 0 ? TH.axis : TH.grid; c.lineWidth = 1;
    if (g !== 0) c.setLineDash([2, 4]);
    c.beginPath(); c.moveTo(L_, y); c.lineTo(W - R, y); c.stroke();
    c.setLineDash([]);
    c.fillStyle = g === 0 ? TH.ink2 : TH.caxisY; c.textAlign = "right";
    c.fillText(fmtNum(Math.round(g)), L_ - 6, y);
  }
  if (hasArea) {
    c.fillStyle = TH.cblue; c.textAlign = "left";
    for (let a = 0; a <= hiA + 1e-9; a += stepA) c.fillText(`${Math.round(a)}cm²`, W - R + 6, YA(a));
  }
  // X layer ticks
  c.fillStyle = TH.muted; c.textAlign = "center"; c.textBaseline = "top";
  const ls = Math.max(1, Math.round(niceStep(lSpan, 5)));
  const firstL = Math.ceil((lMin + 1) / ls) * ls - 1;
  for (let l = firstL; l <= lMax; l += ls) c.fillText("L" + sessionLayerNumber(l), X(l), H - B + 6);

  // Shaded Area (cm²) silhouette
  if (hasArea) {
    const aPts = slice.filter(d => d.cm2 != null);
    if (aPts.length > 1) {
      const gA = c.createLinearGradient(0, T, 0, T + ph);
      gA.addColorStop(0, SGChartFx.rgba(TH.cblue, 0.22));
      gA.addColorStop(1, SGChartFx.rgba(TH.cblue, 0.02));
      c.beginPath();
      c.moveTo(X(aPts[0].layer), YA(0));
      for (const d of aPts) c.lineTo(X(d.layer), YA(d.cm2));
      c.lineTo(X(aPts[aPts.length - 1].layer), YA(0));
      c.closePath();
      c.fillStyle = gA; c.fill();
      c.strokeStyle = SGChartFx.rgba(TH.cblue, 0.65); c.lineWidth = 1.4; c.beginPath();
      aPts.forEach((d, i) => { const x = X(d.layer), y = YA(d.cm2); i ? c.lineTo(x, y) : c.moveTo(x, y); });
      c.stroke();
    }
  }
  // Dynamic Lift limit + 75-100% deadband + pill
  if (dlLim > 0) {
    const yLim = YG(dlLim), yBand = YG(dlLim * 0.75);
    c.fillStyle = SGChartFx.rgba(TH.warn, 0.08);
    c.fillRect(L_, Math.max(T, yLim), pw, Math.min(T + ph, yBand) - Math.max(T, yLim));
    c.strokeStyle = TH.warn; c.lineWidth = 1.25; c.setLineDash([5, 4]); c.beginPath();
    c.moveTo(L_, Math.round(yLim) + .5); c.lineTo(W - R, Math.round(yLim) + .5); c.stroke(); c.setLineDash([]);
    SGChartFx.pill(c, W - R - 6, yLim - 12 >= T + 10 ? yLim - 12 : yLim + 12, `Peel Limit ${dlLim} g`, TH.warn, SGChartFx.rgba(TH.canvasBg, 0.88), SGChartFx.rgba(TH.warn, 0.5), "right", TH.fontMono, fAx - 0.5);
  }
  // Peak Peel Force curve with subtle gradient fill & glow (matching Live mode)
  const plotR = {x: L_, y: T, w: pw, h: ph};
  const run = slice.map(d => [X(d.layer), YG(peelOf(d))]);
  SGChartFx.drawForceCurve(c, plotR, [run], YG(0), {posCol: TH.cforce, negCol: TH.cblue, strokeCol: TH.cforce, lineWidth: 2, fill: CFILL_ON});

  // Hover crosshair (vertical + horizontal + Y pill) + structured tooltip
  const tip = $("tip");
  if (hover != null && hover >= L_ && hover <= L_ + pw) {
    const tl = lMin + (hover - L_) / pw * lSpan;
    let best = slice[0]; for (const d of slice) if (Math.abs(d.layer - tl) < Math.abs(best.layer - tl)) best = d;
    const x = X(best.layer), pv = peelOf(best), yG = YG(pv);
    c.save();
    c.strokeStyle = SGChartFx.rgba(TH.axis2, 0.58); c.lineWidth = 1; c.setLineDash([3, 3]);
    c.beginPath(); c.moveTo(Math.round(x) + .5, T); c.lineTo(Math.round(x) + .5, T + ph); c.stroke();
    c.beginPath(); c.moveTo(L_, Math.round(yG) + .5); c.lineTo(W - R, Math.round(yG) + .5); c.stroke();
    c.restore();
    if (best.cm2 != null) SGChartFx.glowDot(c, x, YA(best.cm2), TH.cblue, 3.8, TH.canvasBg);
    SGChartFx.glowDot(c, x, yG, TH.cforce, 4.3, TH.canvasBg);
    SGChartFx.pill(c, L_ - 2, Math.max(T + 9, Math.min(T + ph - 9, yG)), String(Math.round(pv)), TH.onAcc, TH.cforce, TH.cforce, "right", TH.fontMono, fAx - 0.5);

    let rowsHtml = `<div class="tip-r"><span><i class="tip-dot g"></i>Peel peak</span><b class="ok-txt">${Math.round(pv)} g</b></div>` +
      `<div class="tip-r"><span><i class="tip-dot a"></i>Squeeze</span><b>${Math.round(best.peak || 0)} g</b></div>`;
    if (best.cm2 != null) rowsHtml += `<div class="tip-r"><span><i class="tip-dot b"></i>Area</span><b class="c-blue">${best.cm2.toFixed(1)} cm²</b></div>`;
    if (best.wait != null) rowsHtml += `<div class="tip-r"><span><i class="tip-dot p"></i>Dynamic Wait</span><b>${best.wait.toFixed(2)} s</b></div>`;
    tip.innerHTML = `<div class="tip-h"><span>Layer ${sessionLayerNumber(best.layer)}</span><span>Per-layer trend</span></div>` + rowsHtml;
    tip.style.display = "block";
    tip.style.left = Math.min(Math.max(x + 12, 4), W - tip.offsetWidth - 4) + "px";
    tip.style.top = Math.max(4, Math.min(H - tip.offsetHeight - 4, yG - tip.offsetHeight - 10)) + "px";
  } else tip.style.display = "none";
}

const box = $("chartbox");
box.addEventListener("pointermove", e => { const r = box.getBoundingClientRect(); hover = r.width ? (e.clientX - r.left) * (box.clientWidth / r.width) : 0; drawChart(); });
box.addEventListener("pointerleave", () => { hover = null; drawChart(); });
$("cmode").addEventListener("click", e => { const b = e.target.closest("button"); if (!b) return;
  chartMode = b.dataset.m; hover = null; chartModeSync();
  if (chartMode === "live") chartOnData(); else { chartStopRaf(); drawChart(); } });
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
  if (chartPaused) { chartStopRaf(); drawChart(); } else { _chartHead = null; chartOnData(); }
});
document.addEventListener("visibilitychange", () => {
  if (document.hidden) chartStopRaf();
  else { _chartHead = null; chartOnData(); }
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
