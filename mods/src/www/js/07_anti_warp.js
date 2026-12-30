// Calibration Zone — Anti-Warp Settings, Live Pass Diagram & A/B Flatness .goo Test
const awRender = (() => {
  const card = $("awcard"), fields = ["awpitch", "awpct", "awdwell", "awfrom"].map($);
  let stages = 3, dirty = false, busy = false, error = "";
  let testRun = "b", calLayDirty = false, calRpSig = "";

  const conflict = () => L?.mx?.on ? "Multi Exposure" : L?.efc?.cal ? "Elephant Foot calibration" : "";
  const printing = () => L?.job?.active || cfwIsPrinting() || !!L?.aw?.st;
  const toggleable = () => !!L?.aw?.avail && ST.sensor.ok;
  const writable = () => toggleable() && !printing();
  const fT = v => (+v.toFixed(2)).toString();
  const rpInfo = () => typeof window.efcResolveCalParams === "function"
    ? window.efcResolveCalParams()
    : {lhUm: 50, botExpo: 25, normExpo: 2.5, waitS: 2.0, botWaitS: 2.0, uvPct: 100, botN: 4, transN: 6, rpName: "", fromProfile: false};

  function setVal(el, v) {
    if (el && document.activeElement !== el && el.value !== String(v)) el.value = String(v);
  }

  function readDraft() {
    const pitch = Math.max(300, Math.min(3000, Math.round(fields[0].valueAsNumber || 300)));
    const pct = Math.max(50, Math.min(100, Math.round(isFinite(fields[1].valueAsNumber) ? fields[1].valueAsNumber : 100)));
    const dwell = Math.max(0, Math.min(5000, Math.round(isFinite(fields[2].valueAsNumber) ? fields[2].valueAsNumber : 1000)));
    const from = Math.max(0, Math.min(1000, Math.round(isFinite(fields[3].valueAsNumber) ? fields[3].valueAsNumber : 0)));
    return {stages, pitch, pct, dwell, from, phase: $("awphase").checked, prev: $("awprev").checked};
  }

  // ---------- View 1: Apple/OrbitOS Multi-Pass Schematic (620 × 306, matches #efcdiag) ----------
  function renderSettingsSvg() {
    const svg = $("awdiag");
    if (!svg) return;
    const d = readDraft();
    const rp = rpInfo();
    const tNorm = rp.normExpo > 0 ? rp.normExpo : 2.5;
    const tPass = Math.max(0.1, tNorm * (d.pct / 100));
    const dwellS = d.dwell / 1000;
    const tTotal = d.stages * tPass + (d.stages - 1) * dwellS;
    const livePass = !dirty && L?.aw?.st === 2 ? (L.aw.pass || 0) : 0;
    const rpTag = rp.fromProfile ? (rp.rpName.length > 22 ? rp.rpName.slice(0, 21) + "…" : rp.rpName) : "";
    const key = `${d.stages}|${d.pitch}|${d.pct}|${d.dwell}|${d.from}|${d.phase ? 1 : 0}|${d.prev ? 1 : 0}|${fT(tNorm)}|${rp.fromProfile ? 1 : 0}|${rpTag}|${livePass}`;
    if (svg.dataset.dkey === key) return;
    svg.dataset.dkey = key;

    const two = d.stages === 2;
    if ($("awvtag")) $("awvtag").textContent = two ? "2-Pass · Checkerboard Split" : "3-Pass · Islands → Bridges → Fill";
    if ($("awbadge")) $("awbadge").textContent = `${d.pitch} µm · ${d.pct}% · ${d.dwell} ms`;

    const srcNote = rp.fromProfile
      ? `${esc(rpTag)} · ${d.pct < 100 ? d.pct + "% · " : ""}${fT(tPass)}s/pass`
      : `Example · ${d.pct < 100 ? d.pct + "% · " : ""}${fT(tPass)}s/pass`;
    const per = Math.round((two ? 14 : 10) + ((d.pitch - 300) / 2700) * (two ? 14 : 10));
    const core = two ? per * 0.5 : per * (2 / 3);
    const gap = per - core;
    const r = (x, y, w, h) => `<rect x="${x.toFixed(2)}" y="${y.toFixed(2)}" width="${w.toFixed(2)}" height="${h.toFixed(2)}"/>`;
    const mA = r(0, 0, core, core), mB = r(core, 0, gap, core) + r(0, core, core, gap), mC = r(core, core, gap, gap);

    const defs = `<defs>` +
      `<linearGradient id="aw-bad" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--bad)" stop-opacity=".95"/><stop offset="100%" stop-color="var(--bad)" stop-opacity=".30"/></linearGradient>` +
      `<linearGradient id="aw-b" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--cblue)" stop-opacity=".95"/><stop offset="100%" stop-color="var(--cblue)" stop-opacity=".32"/></linearGradient>` +
      `<linearGradient id="aw-g" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--gfill)" stop-opacity=".95"/><stop offset="100%" stop-color="var(--gfill)" stop-opacity=".32"/></linearGradient>` +
      `<linearGradient id="aw-a" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--warn)" stop-opacity=".95"/><stop offset="100%" stop-color="var(--warn)" stop-opacity=".30"/></linearGradient>` +
      `<pattern id="aw-p1" width="${per}" height="${per}" patternUnits="userSpaceOnUse"><g fill="var(--cblue)" fill-opacity=".55">${two ? mA + mC : mA}</g></pattern>` +
      `<pattern id="aw-p2" width="${per}" height="${per}" patternUnits="userSpaceOnUse"><g fill="var(--gfill)" fill-opacity=".55">${mB}</g></pattern>` +
      `<pattern id="aw-p3" width="${per}" height="${per}" patternUnits="userSpaceOnUse"><g fill="var(--warn)" fill-opacity=".62">${mC}</g></pattern>` +
      `</defs>`;

    // Top-right: segmented flat cured bar (linked to hover spotlight data-p="1|2|3")
    const segs = two
      ? [[0, 30, 1], [30, 30, 2], [60, 30, 1], [90, 30, 2], [120, 30, 1], [150, 30, 2]]
      : [[0, 28, 1], [28, 14, 2], [42, 18, 3], [60, 28, 1], [88, 14, 2], [102, 18, 3], [120, 28, 1], [148, 14, 2], [162, 18, 3]];
    const fills = ["", "url(#aw-b)", "url(#aw-g)", "url(#aw-a)"];
    const cols = ["", "var(--cblue)", "var(--gfill)", "var(--warn)"];
    const rightSegs = segs.map(([ox, sw, p]) =>
      `<g class="dg-p" data-p="${p}">` +
        `<rect class="dg-zone" x="${375 + ox}" y="88" width="${sw}" height="28" rx="2" fill="${fills[p]}" opacity=".34"/>` +
        `<rect class="dg-stroke" x="${375 + ox}" y="88" width="${sw}" height="28" rx="2" fill="none" stroke="${cols[p]}" stroke-width="1.3"/>` +
      `</g>`
    ).join("");

    // Bottom: mini frosted LCD masks + proportional horizontal timeline
    const passes = two
      ? [{p: 1, lbl: "1 · Checks A", pat: "url(#aw-p1)", grad: "url(#aw-b)", col: "var(--cblue)", txt: "var(--cblue)"},
         {p: 2, lbl: "2 · Checks B", pat: "url(#aw-p2)", grad: "url(#aw-g)", col: "var(--gfill)", txt: "var(--gtxt)"}]
      : [{p: 1, lbl: "1 · Islands", pat: "url(#aw-p1)", grad: "url(#aw-b)", col: "var(--cblue)", txt: "var(--cblue)"},
         {p: 2, lbl: "2 · Bridges", pat: "url(#aw-p2)", grad: "url(#aw-g)", col: "var(--gfill)", txt: "var(--gtxt)"},
         {p: 3, lbl: "3 · Fill",    pat: "url(#aw-p3)", grad: "url(#aw-a)", col: "var(--warn)",  txt: "var(--ambertxt)"}];

    const barX = 24, barW = 572, barY = 256, barH = 26;
    const darkGap = d.dwell > 0 ? (two ? 54 : 42) : 12;
    const segW = Math.floor((barW - darkGap * (passes.length - 1)) / passes.length);
    const mW = two ? 132 : 108, mH = 44, mY = 198;

    let bottomSec = "";
    passes.forEach((ps, i) => {
      const bx = barX + i * (segW + darkGap);
      const cx = bx + segW / 2;
      const mx = Math.round(cx - mW / 2);
      const isLive = livePass === ps.p;
      bottomSec +=
        `<g class="dg-p" data-p="${ps.p}">` +
          `<rect x="${mx}" y="${mY}" width="${mW}" height="${mH}" rx="7" fill="var(--card2)" fill-opacity=".55"/>` +
          `<rect class="dg-zone" x="${mx + 2}" y="${mY + 2}" width="${mW - 4}" height="${mH - 4}" rx="5" fill="${ps.pat}" opacity="${isLive ? ".95" : ".80"}"/>` +
          `<rect class="dg-stroke" x="${mx}" y="${mY}" width="${mW}" height="${mH}" rx="7" fill="none" stroke="${isLive ? "var(--ink)" : ps.col}" stroke-width="${isLive ? "2.2" : "1.5"}"/>` +
          `<rect x="${(cx - 38).toFixed(1)}" y="${mY + 13}" width="76" height="18" rx="9" fill="var(--canvas-bg)" fill-opacity=".86" stroke="${ps.col}" stroke-width="1"/>` +
          `<text x="${cx.toFixed(1)}" y="${mY + 25.5}" text-anchor="middle" fill="${ps.txt}" font-size="9.5" font-weight="700" font-family="var(--font-sans)">${ps.lbl}</text>` +
          `<line x1="${cx.toFixed(1)}" y1="${mY + mH + 2}" x2="${cx.toFixed(1)}" y2="${barY - 2}" stroke="${ps.col}" stroke-width="1" stroke-dasharray="2 2" opacity=".45"/>` +
          `<rect class="dg-zone" x="${bx}" y="${barY}" width="${segW}" height="${barH}" rx="6" fill="${ps.grad}" opacity=".28"/>` +
          `<rect class="dg-stroke" x="${bx}" y="${barY}" width="${segW}" height="${barH}" rx="6" fill="none" stroke="${ps.col}" stroke-width="1.5"/>` +
          `<text x="${cx.toFixed(1)}" y="${barY + 17}" text-anchor="middle" fill="${ps.txt}" font-size="10.5" font-weight="600" font-family="var(--font-mono)">Pass ${ps.p} · ${fT(tPass)} s</text>` +
        `</g>`;
      if (i < passes.length - 1) {
        const gx = bx + segW + darkGap / 2;
        bottomSec +=
          `<path d="M${(gx - 12).toFixed(1)} ${mY + 22} H${(gx + 10).toFixed(1)} M${(gx + 5).toFixed(1)} ${mY + 17} L${(gx + 11).toFixed(1)} ${mY + 22} L${(gx + 5).toFixed(1)} ${mY + 27}" stroke="var(--muted)" stroke-width="1.4" stroke-linecap="round" stroke-linejoin="round"/>` +
          (d.dwell > 0
            ? `<text x="${gx.toFixed(1)}" y="${barY + 16}" text-anchor="middle" fill="var(--muted)" font-size="9" font-family="var(--font-mono)">${dwellS >= 1 ? fT(dwellS) + "s" : d.dwell + "ms"}</text>`
            : "");
      }
    });

    const optLine = `Shift ${d.phase ? "ON" : "OFF"} · Prev ${d.prev ? "ON" : "OFF"} · Start ${d.from > 0 ? "L" + d.from : "Auto"}`;
    svg.innerHTML = defs +
      `<line x1="310" y1="14" x2="310" y2="158" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 4" opacity=".7"/>` +
      `<line x1="20" y1="168" x2="600" y2="168" stroke="var(--line)" stroke-width="1" opacity=".7"/>` +

      // Top-left: Without Anti-Warp (bowing bar)
      `<text x="155" y="24" text-anchor="middle" fill="var(--muted)" font-size="10" font-weight="700" letter-spacing="0.8" font-family="var(--font-sans)">WITHOUT ANTI-WARP</text>` +
      `<line x1="54" y1="124" x2="256" y2="124" stroke="var(--bd3)" stroke-width="1.5" stroke-dasharray="3 3" opacity=".65"/>` +
      `<path d="M65 72 Q155 104 245 72 L245 98 Q155 128 65 98 Z" fill="url(#aw-bad)" opacity=".28"/>` +
      `<path d="M65 72 Q155 104 245 72 L245 98 Q155 128 65 98 Z" fill="none" stroke="var(--bad)" stroke-width="1.6" stroke-linejoin="round"/>` +
      `<path d="M84 62 H126 M121 58 L127 62 L121 66 M226 62 H184 M189 58 L183 62 L189 66" stroke="var(--errtxt)" stroke-width="1.4" stroke-linecap="round" stroke-linejoin="round" opacity=".85"/>` +
      `<text x="155" y="65" text-anchor="middle" fill="var(--errtxt)" font-size="9.5" font-weight="600" font-family="var(--font-sans)">shrink</text>` +
      `<text x="155" y="152" text-anchor="middle" fill="var(--errtxt)" font-size="10.5" font-family="var(--font-sans)">Single ${fT(tNorm)} s flash · cumulative warp</text>` +

      // Top-right: With Anti-Warp (flat segmented bar)
      `<g class="dg-p" data-p="3">` +
        `<text x="465" y="24" text-anchor="middle" fill="var(--gtxt)" font-size="10" font-weight="700" letter-spacing="0.8" font-family="var(--font-sans)">WITH ANTI-WARP</text>` +
        `<line class="dg-stroke" x1="364" y1="124" x2="566" y2="124" stroke="var(--gfill)" stroke-width="1.5" stroke-dasharray="3 3" opacity=".55"/>` +
      `</g>` +
      rightSegs +
      `<text x="465" y="68" text-anchor="middle" fill="var(--ink2)" font-size="10.5" font-weight="500" font-family="var(--font-sans)">Isolated stress cells · flat plane</text>` +
      `<text x="465" y="152" text-anchor="middle" fill="var(--gtxt)" font-size="10.5" font-weight="600" font-family="var(--font-mono)">${d.stages}-Pass · ${d.pitch} µm · ${d.pct < 100 ? d.pct + "% time" : "1× dose/px"}</text>` +

      // Bottom: Sequence header + masks + timeline
      `<text x="24" y="186" fill="var(--muted)" font-size="10" font-weight="700" letter-spacing="0.8" font-family="var(--font-sans)">NORMAL LAYER SEQUENCE · NO LIFT BETWEEN PASSES</text>` +
      `<text x="596" y="186" text-anchor="end" fill="var(--muted)" font-size="9.5" font-family="var(--font-mono)">${srcNote}</text>` +
      bottomSec +
      `<text x="${barX}" y="297" fill="var(--muted)" font-size="9.5" font-family="var(--font-mono)">0 s</text>` +
      `<text x="310" y="297" text-anchor="middle" fill="var(--ink2)" font-size="9.5" font-family="var(--font-mono)">${optLine}</text>` +
      `<g class="dg-p" data-p="3">` +
        `<text x="${barX + barW}" y="297" text-anchor="end" fill="var(--gtxt)" font-size="9.5" font-weight="700" font-family="var(--font-mono)">${fT(tTotal)} s → 1 peel</text>` +
      `</g>`;

    if ($("awsteps")) {
      $("awsteps").innerHTML = two
        ? `<div class="dw-step" data-hl="1"><div class="dw-step-h"><i class="b"></i>1. Checks A (${fT(tPass)} s)</div><small>Cures alternating squares first, breaking continuous shrinkage across the layer.</small></div>` +
          `<div class="dw-step" data-hl="2"><div class="dw-step-h"><i class="g"></i>2. Checks B (${fT(tPass)} s)</div><small>Fills the complementary squares after a ${d.dwell} ms dark pause.</small></div>` +
          `<div class="dw-step" data-hl="3"><div class="dw-step-h"><i></i>3. Single peel (${fT(tTotal)} s)</div><small>Each pixel cures once at ${d.pct}% time · zero extra lift or tilt motion.</small></div>`
        : `<div class="dw-step" data-hl="1"><div class="dw-step-h"><i class="b"></i>1. Islands (${fT(tPass)} s)</div><small>Isolated ${d.pitch} µm cores cure first and shrink freely without pulling neighbors.</small></div>` +
          `<div class="dw-step" data-hl="2"><div class="dw-step-h"><i class="g"></i>2. Bridges (${fT(tPass)} s)</div><small>Short bridges join cured islands after a ${d.dwell} ms dark relaxation pause.</small></div>` +
          `<div class="dw-step" data-hl="3"><div class="dw-step-h"><i class="w"></i>3. Fill (${fT(tPass)} s)</div><small>Remaining gaps${d.prev ? " & overhangs" : ""} finish the layer before a single peel.</small></div>`;
    }
    if ($("awguide")) {
      $("awguide").innerHTML =
        `<b>About Anti-Warp &amp; Pass Exposure</b>` +
        `Splits each normal layer into mutually exclusive masks with no lift between passes so resin shrinks in small isolated cells instead of bowing the whole part. ` +
        `Start at <b>100%</b> pass exposure (${fT(tNorm)} s); if fine grids (300–500 µm) or translucent resins show slight overexposure from UV bleed across cell borders, reduce <b>Pass exposure</b> to <b>85–95%</b> instead of lowering UV PWM.`;
    }
  }

  // ---------- View 2: Apple/OrbitOS Build Plate + Breakaway Support Preview (620 × 340, matches #efccalsvg) ----------
  function calOpts() {
    const d = readDraft();
    const botRaw = parseDec($("awcalbot") && $("awcalbot").value);
    const transRaw = parseDec($("awcaltrans") && $("awcaltrans").value);
    return {
      run: testRun,
      stages: d.stages,
      pct: d.pct,
      dwell: d.dwell,
      botN: isFinite(botRaw) ? Math.max(1, Math.min(20, Math.round(botRaw))) : null,
      transN: isFinite(transRaw) ? Math.max(0, Math.min(30, Math.round(transRaw))) : null
    };
  }

  function renderCalSvg() {
    const svg = $("awcalsvg");
    if (!svg) return;
    const opts = calOpts();
    const tgt = window.SG_TARGET || {tid: "s4u12k_revB", mmW: 218.88, mmH: 122.88};
    const plan = typeof window.awCalcFlatnessStats === "function" ? window.awCalcFlatnessStats(opts) : null;
    const isB = opts.run === "b";
    const estMin = plan ? Math.max(1, Math.round(plan.estSec / 60)) : 12;
    const liftZ = plan ? plan.liftZ : 3.5;
    const liftL = plan ? plan.liftLayers : 70;
    const totalL = plan ? plan.totalLayers : 110;
    const btL = plan ? (plan.botN + plan.transN) : 10;
    const key = `${tgt.tid}|${isB ? "b" : "a"}|${liftL}|${totalL}|${btL}|${estMin}|${opts.stages}`;
    if (svg.dataset.dkey === key) return;
    svg.dataset.dkey = key;

    if ($("awcalbadge")) $("awcalbadge").textContent = `3 × 100×15 mm · ${isB ? "Print B (AW)" : "Print A (STD)"}`;

    const accent = isB ? "var(--gfill)" : "var(--cblue)";
    const accentTxt = isB ? "var(--gtxt)" : "var(--cblue)";
    const gradId = isB ? "ac-g" : "ac-b";
    const tag = isB ? "AW" : "STD";

    // Fit real printer build plate proportionally inside (36..584, 30..234)
    const boxW = 548, boxH = 200;
    const sc = Math.min(boxW / tgt.mmW, boxH / tgt.mmH);
    const pw = tgt.mmW * sc, ph = tgt.mmH * sc;
    const px0 = (620 - pw) * 0.5, py0 = 30 + (boxH - ph) * 0.5;
    const sw = 100 * sc, sh = 15 * sc, pitch = 21 * sc;
    const sx = px0 + (pw - sw) * 0.5;
    const syStart = py0 + (ph - (3 * sh + 2 * (pitch - sh))) * 0.5;
    const rm = 1.0 * sc;

    const defs = `<defs>` +
      `<linearGradient id="ac-b" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--cblue)" stop-opacity=".34"/><stop offset="100%" stop-color="var(--cblue)" stop-opacity=".12"/></linearGradient>` +
      `<linearGradient id="ac-g" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--gfill)" stop-opacity=".34"/><stop offset="100%" stop-color="var(--gfill)" stop-opacity=".12"/></linearGradient>` +
      `<linearGradient id="ac-surf" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--fill1)" stop-opacity=".95"/><stop offset="100%" stop-color="var(--card2)" stop-opacity=".55"/></linearGradient>` +
      `<pattern id="ac-grid" width="8" height="8" patternUnits="userSpaceOnUse"><rect x="1" y="1" width="4" height="4" rx="1" fill="var(--gfill)" fill-opacity=".24"/></pattern>` +
      `</defs>`;

    const labels = ["2.0 mm", "1.5 mm", "1.0 mm"];
    const stripsSvg = labels.map((lbl, i) => {
      const sy = syStart + i * pitch;
      return `<rect x="${(sx - rm).toFixed(1)}" y="${(sy - rm).toFixed(1)}" width="${(sw + rm * 2).toFixed(1)}" height="${(sh + rm * 2).toFixed(1)}" rx="5" fill="var(--card2)" fill-opacity=".38" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 2"/>` +
        `<rect x="${sx.toFixed(1)}" y="${sy.toFixed(1)}" width="${sw.toFixed(1)}" height="${sh.toFixed(1)}" rx="3.5" fill="url(#${gradId})" stroke="${accent}" stroke-width="1.5"/>` +
        (isB ? `<rect x="${(sx + 1).toFixed(1)}" y="${(sy + 1).toFixed(1)}" width="${(sw - 2).toFixed(1)}" height="${(sh - 2).toFixed(1)}" rx="2.5" fill="url(#ac-grid)"/>` : "") +
        `<text x="${(sx + 10).toFixed(1)}" y="${(sy + sh * 0.5 + 3.5).toFixed(1)}" fill="var(--ink)" font-size="9.5" font-weight="700" font-family="var(--font-mono)">${lbl.replace(" ", "")} · ${tag}</text>` +
        `<rect x="${(sx + sw - 54).toFixed(1)}" y="${(sy + sh * 0.5 - 8.5).toFixed(1)}" width="48" height="17" rx="8.5" fill="var(--canvas-bg)" fill-opacity=".86" stroke="${accent}" stroke-width="1"/>` +
        `<text x="${(sx + sw - 30).toFixed(1)}" y="${(sy + sh * 0.5 + 3.2).toFixed(1)}" text-anchor="middle" fill="${accentTxt}" font-size="9.5" font-weight="700" font-family="var(--font-mono)">${lbl}</text>`;
    }).join("");

    // Side-elevation diagram of breakaway supports & strip (y = 266..332)
    let pillars = "";
    for (let i = 0; i < 11; i++) {
      const px = 42 + i * 31.6;
      pillars += `<path d="M${(px - 3.5).toFixed(1)} 321 L${(px - 2.2).toFixed(1)} 314 L${(px - 2.2).toFixed(1)} 297 L${(px - 0.9).toFixed(1)} 290 H${(px + 0.9).toFixed(1)} L${(px + 2.2).toFixed(1)} 297 L${(px + 2.2).toFixed(1)} 314 L${(px + 3.5).toFixed(1)} 321 Z" fill="var(--ink2)" fill-opacity=".42"/>`;
    }

    svg.innerHTML = defs +
      `<text x="310" y="17" text-anchor="middle" fill="var(--muted)" font-size="10" font-weight="700" letter-spacing="1.1" font-family="var(--font-sans)">BACK OF PLATE (Z COLUMN)</text>` +
      `<rect x="${px0.toFixed(1)}" y="${py0.toFixed(1)}" width="${pw.toFixed(1)}" height="${ph.toFixed(1)}" rx="12" fill="var(--card2)" fill-opacity=".22" stroke="var(--bd3)" stroke-width="1.3" stroke-dasharray="4 3"/>` +
      `<line x1="${(px0 + pw / 2).toFixed(1)}" y1="${(py0 + 6).toFixed(1)}" x2="${(px0 + pw / 2).toFixed(1)}" y2="${(py0 + ph - 6).toFixed(1)}" stroke="var(--grid)" stroke-width="1"/>` +
      `<line x1="${(px0 + 6).toFixed(1)}" y1="${(py0 + ph / 2).toFixed(1)}" x2="${(px0 + pw - 6).toFixed(1)}" y2="${(py0 + ph / 2).toFixed(1)}" stroke="var(--grid)" stroke-width="1"/>` +
      stripsSvg +
      `<text x="${(px0 + pw - 8).toFixed(1)}" y="${(py0 + ph - 6).toFixed(1)}" text-anchor="end" fill="var(--muted)" font-size="9" font-family="var(--font-mono)">${tgt.mmW.toFixed(0)}×${tgt.mmH.toFixed(0)} mm</text>` +
      `<text x="310" y="249" text-anchor="middle" fill="var(--ink2)" font-size="10" font-weight="700" letter-spacing="1.1" font-family="var(--font-sans)">▲ FRONT OF PRINTER (TOUCHSCREEN) ▲</text>` +

      // Bottom architectural side-profile strip
      `<line x1="24" y1="260" x2="596" y2="260" stroke="var(--line)" stroke-width="1" opacity=".7"/>` +
      `<text x="28" y="274" fill="var(--muted)" font-size="9.5" font-weight="700" letter-spacing="0.7" font-family="var(--font-sans)">SIDE PROFILE · SUPPORTED ABOVE BOTTOM &amp; TRANSITION (${btL} L)</text>` +
      `<line x1="28" y1="327" x2="372" y2="327" stroke="var(--bd3)" stroke-width="2" stroke-linecap="round"/>` +
      `<polygon points="36,327 364,327 368,321 32,321" fill="url(#ac-surf)" stroke="var(--bd2)" stroke-width="1"/>` +
      `<line x1="28" y1="311" x2="372" y2="311" stroke="var(--warn)" stroke-width="1" stroke-dasharray="3 3" opacity=".65"/>` +
      pillars +
      `<rect x="36" y="278" width="328" height="12" rx="2.5" fill="url(#${gradId})" stroke="${accent}" stroke-width="1.5"/>` +
      `<text x="200" y="287" text-anchor="middle" fill="var(--ink)" font-size="8.5" font-weight="700" font-family="var(--font-mono)">100 mm strip · 100% normal layers · flush engraved top</text>` +

      // Right-hand spec readout
      `<rect x="392" y="272" width="200" height="58" rx="9" fill="var(--card2)" fill-opacity=".48" stroke="var(--line)" stroke-width="1"/>` +
      `<text x="404" y="288" fill="var(--ink2)" font-size="10" font-family="var(--font-mono)">Support lift: <tspan fill="var(--ink)" font-weight="700">${liftZ.toFixed(1)} mm (${liftL} L)</tspan></text>` +
      `<text x="404" y="304" fill="var(--ink2)" font-size="10" font-family="var(--font-mono)">Total height: <tspan fill="var(--ink)" font-weight="700">${totalL} layers</tspan></text>` +
      `<text x="404" y="320" fill="var(--ink2)" font-size="10" font-family="var(--font-mono)">Est. print: <tspan fill="${accentTxt}" font-weight="700">~${estMin} min (${tag})</tspan></text>`;
  }

  function renderCalPanel() {
    const rpEl = $("awcalrp");
    if (!rpEl || typeof window.efcResolveCalParams !== "function") return;
    const baseP = window.efcResolveCalParams();
    const sig = `${baseP.rpName}:${baseP.botN}:${baseP.transN}`;
    if (calRpSig !== sig) {
      calRpSig = sig;
      calLayDirty = false;
    }
    if (!calLayDirty) {
      setVal($("awcalbot"), baseP.botN);
      setVal($("awcaltrans"), baseP.transN);
    }
    const p = window.efcResolveCalParams(calOpts());
    const wStr = p.botWaitS !== p.waitS ? `${p.botWaitS.toFixed(1)}/${p.waitS.toFixed(1)}s` : `${p.waitS.toFixed(1)}s`;
    if (p.fromProfile) {
      rpEl.className = "mxban";
      rpEl.textContent = `Resin Profile "${p.rpName}": ${p.lhUm} µm · Bottom ${p.botExpo.toFixed(1)}s (${p.botN}L) · Trans ${p.transN}L · Normal ${p.normExpo.toFixed(2)}s · Wait ${wStr} · UV ${p.botUvPct !== p.uvPct ? p.botUvPct + "% → " : ""}${p.uvPct}%`;
    } else {
      rpEl.className = "mxban warn";
      rpEl.textContent = `No active Resin Profile — fallback defaults will be used (${p.lhUm} µm · Bottom ${p.botExpo.toFixed(1)}s (${p.botN}L) · Trans ${p.transN}L · Normal ${p.normExpo.toFixed(2)}s · Wait ${wStr} · UV ${p.uvPct}%). Activate a Resin Profile first to match your resin.`;
    }
    for (const b of $("awrunmode").querySelectorAll("button[data-run]")) {
      const sel = b.dataset.run === testRun;
      b.classList.toggle("on", sel);
      b.setAttribute("aria-pressed", sel);
    }
    $("awgencal").textContent = testRun === "b" ? "Generate & Print B (AW ON)" : "Generate & Print A (AW OFF)";
    $("awgencal").disabled = busy || !writable() || (testRun === "b" && !!conflict());
    $("awdlcal").disabled = busy;
    renderCalSvg();
  }

  function render() {
    const aw = L?.aw, on = !!aw?.on;
    $("cdot-aw").classList.toggle("live", on);
    if (card.hidden) return;
    const locked = !writable() || busy;
    if (printing() && !busy && dirty) { dirty = false; error = "Print started — unsaved edits were discarded."; }
    const reason = !L ? "Waiting for printer data"
      : !aw?.avail ? "Anti-Warp is unavailable on this firmware."
      : !ST.sensor.ok ? "Waiting for live printer readings."
      : printing() ? "Parameters are locked during a print. You can still toggle Anti-Warp ON/OFF (takes effect from the next layer)."
      : conflict() ? "Turn off " + conflict() + " before enabling Anti-Warp." : "";
    $("awban").hidden = !reason;
    $("awban").textContent = reason;
    $("awpill").textContent = !aw?.avail ? "N/A" : on ? `${aw.stages}-PASS ${aw.pitch}µm` : "OFF";
    $("awpill").className = "dlpill" + (on ? " on" : "");
    const pct = aw?.pct >= 50 && aw?.pct <= 100 ? aw.pct : 100;
    $("awstate").textContent = !aw?.avail
      ? "Unavailable on this firmware"
      : on
        ? `${aw.stages}-Pass · ${aw.pitch} µm · ${pct}% time · ${aw.dwell} ms dark · ${aw.from > 0 ? `from layer ${aw.from}` : "after bottom & transition layers"}`
        : "Off · Splits normal layers into complementary passes to cut resin shrinkage";
    if (!busy) $("awsw").checked = on;
    $("awsw").disabled = !toggleable() || busy || (!on && !!conflict());
    if (!dirty && !busy && aw?.avail) {
      stages = aw.stages;
      [aw.pitch, pct, aw.dwell, aw.from].forEach((val, i) => setVal(fields[i], val));
      $("awphase").checked = !!aw.phase;
      $("awprev").checked = !!aw.prev;
    }
    for (const b of $("awmode").querySelectorAll("button")) {
      const selected = stages === +b.dataset.passes;
      b.classList.toggle("on", selected);
      b.setAttribute("aria-pressed", selected);
    }
    for (const el of $("awsettings").querySelectorAll("input,button")) el.disabled = locked;
    $("awapply").disabled = locked || !dirty;
    $("awreset").disabled = locked || !dirty;

    const liveTxt = aw?.layer && (aw.st || aw.ok || aw.skip || aw.fail)
      ? `${aw.st ? "Layer" : "Last layer"} ${aw.layer} · ${aw.st === 1 ? "Preparing" : "Pass " + aw.pass + "/" + aw.stages} · ${aw.tx_ms} ms transfer · ${aw.ok} ok · ${aw.skip} skip · ${aw.fail} fail`
      : "";
    $("awstat").textContent = busy ? "Saving…" : dirty ? "Unsaved changes — press Apply to save." : liveTxt || "Ready · each pixel receives 1× normal exposure with no extra lift.";
    $("awerr").textContent = error || aw?.err || "";
    $("awerr").hidden = !$("awerr").textContent;

    renderSettingsSvg();
    renderCalPanel();
  }

  function changed() { dirty = true; error = ""; render(); }
  $("awsettings").addEventListener("input", changed);
  $("awsettings").addEventListener("click", e => {
    const btn = e.target.closest("button");
    if (!btn || btn.disabled) return;
    if (btn.dataset.passes) {
      stages = +btn.dataset.passes;
      changed();
    } else if (btn.dataset.delta) {
      const input = btn.closest(".sg-step").querySelector("input");
      const next = (+input.value || 0) + (+btn.dataset.delta) * (+input.dataset.inc || 1);
      input.value = Math.max(+input.min, Math.min(+input.max, next));
      changed();
    }
  });
  $("awreset").onclick = () => { dirty = false; error = ""; render(); };

  async function save(toggle) {
    const canRun = toggle ? toggleable() : writable();
    if (busy || !AUTH.in || !canRun) return render();
    const enable = $("awsw").checked;
    if (toggle && enable && conflict()) return render();
    const isPrinting = printing();
    const sendSettings = !isPrinting && dirty && (!toggle || enable);
    if (sendSettings && !fields.every(el => el.reportValidity())) return render();
    busy = true;
    error = "";
    render();
    try {
      if (toggle && isPrinting) {
        const ok = await ask({
          title: enable ? "Enable Anti-Warp during print?" : "Disable Anti-Warp during print?",
          body: enable
            ? "Starting from the <b>next normal layer</b>, Anti-Warp will split each layer using the currently saved settings. Multi-pass exposure adds time per layer."
            : "The current layer will finish cleanly. Starting from the <b>next layer</b>, normal single-pass exposure will be used.",
          ok: enable ? "Enable from next layer" : "Disable from next layer"
        });
        if (!ok) return;
      }
      if (sendSettings) {
        const d = readDraft();
        await cmd(`aw set ${d.stages} ${d.pitch} ${+d.phase} ${d.dwell} ${+d.prev} ${d.from} ${d.pct}`);
        dirty = false;
      }
      if (toggle) {
        if (!toggleable() || (enable && conflict())) throw new Error("Printer state changed — check settings and try again.");
        await cmd(enable ? "aw on" : "aw off");
      }
      toast(toggle
        ? (isPrinting ? "Anti-Warp " + (enable ? "enabled" : "disabled") + " (next layer)" : "Anti-Warp " + (enable ? "on" : "off"))
        : "Anti-Warp settings saved");
    } catch (e) { error = e.message; }
    finally { busy = false; render(); }
  }
  $("awapply").onclick = () => save(false);
  $("awsw").onchange = () => save(true);

  for (const btn of [$("awtune"), $("awcal")]) btn.onclick = () => {
    for (const tab of [$("awtune"), $("awcal")]) {
      tab.classList.toggle("on", tab === btn);
      tab.setAttribute("aria-selected", tab === btn);
      $(tab.getAttribute("aria-controls")).hidden = tab !== btn;
    }
    render();
  };

  // Calibration tab interactions
  $("awrunmode").addEventListener("click", e => {
    const b = e.target.closest("button[data-run]");
    if (!b) return;
    testRun = b.dataset.run;
    renderCalPanel();
  });
  $("awtest").addEventListener("click", e => {
    const b = e.target.closest("button[data-caldelta]");
    if (!b || b.disabled) return;
    const inp = $(b.dataset.for);
    if (!inp) return;
    const next = (+inp.value || 0) + (+b.dataset.caldelta);
    inp.value = Math.max(+inp.min, Math.min(+inp.max, Math.round(next)));
    calLayDirty = true;
    renderCalPanel();
  });
  for (const id of ["awcalbot", "awcaltrans"]) {
    $(id).addEventListener("input", () => { calLayDirty = true; renderCalPanel(); });
  }

  async function runFlatnessGen(doUpload) {
    if (busy || typeof window.awGenFlatnessGOO !== "function") return;
    const opts = calOpts();
    const isB = opts.run === "b";
    if (doUpload && (!AUTH.in || !writable() || (isB && conflict()))) return render();
    if (typeof window.efcResolveCalParams === "function") {
      const p = window.efcResolveCalParams(opts);
      if (!p.fromProfile) {
        const ok = await ask({
          title: "No active Resin Profile",
          body: `No Resin Profile is currently active. The flatness test will use fallback defaults (<b>${p.lhUm} µm · Bottom ${p.botExpo.toFixed(1)} s (${p.botN}L) · Trans ${p.transN}L · Normal ${p.normExpo.toFixed(2)} s · UV ${p.uvPct}%</b>), which may not match your resin.<br><br>Activate a Resin Profile first, or continue with fallback defaults?`,
          ok: "Continue anyway"
        });
        if (!ok) return;
      }
    }
    const prog = $("awcalprog");
    busy = true;
    render();
    try {
      if (doUpload) {
        if (isB) {
          if (dirty && fields.every(el => el.reportValidity())) {
            const d = readDraft();
            if (prog) prog.textContent = "Applying Anti-Warp settings…";
            await cmd(`aw set ${d.stages} ${d.pitch} ${+d.phase} ${d.dwell} ${+d.prev} ${d.from} ${d.pct}`);
            dirty = false;
          }
          if (prog) prog.textContent = "Enabling Anti-Warp for Print B…";
          await cmd("aw on");
        } else {
          if (L?.aw?.on) {
            if (prog) prog.textContent = "Turning Anti-Warp OFF for Print A…";
            await cmd("aw off");
          }
        }
      }
      const fname = await window.awGenFlatnessGOO(opts, doUpload, (_p, msg) => { if (prog) prog.textContent = msg; });
      if (doUpload) {
        let started = false, lastErr = null;
        for (let attempt = 0; attempt < 6; attempt++) {
          await new Promise(r => setTimeout(r, attempt === 0 ? 2000 : 1500));
          if (prog) prog.textContent = attempt === 0 ? `Starting ${fname}…` : `Waiting for printer ready (${attempt + 1}/6)…`;
          try {
            await sdcpAck(128, {Filename: "/local/" + fname, StartLayer: 0});
            started = true;
            break;
          } catch (e1) { lastErr = e1; }
        }
        if (!started) throw lastErr || new Error("the printer refused to start");
        if (prog) prog.textContent = `Print started: ${fname}`;
        toast(`Anti-Warp flatness test started (${isB ? "Print B · ON" : "Print A · OFF"}): ${fname}`);
      } else {
        if (prog) prog.textContent = `Downloaded ${fname}`;
        toast(`Downloaded ${fname}`);
      }
    } catch (e) {
      if (prog) prog.textContent = e.message;
      toast("Anti-Warp Test: " + e.message, true);
    } finally {
      busy = false;
      render();
    }
  }
  $("awgencal").onclick = () => runFlatnessGen(true);
  $("awdlcal").onclick = () => runFlatnessGen(false);

  return render;
})();
