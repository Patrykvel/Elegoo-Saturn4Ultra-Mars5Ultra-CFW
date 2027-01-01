// ---------- Telemetry & Algorithm Inspector (Athena-style synchronized multi-axis viewer) ----------
(function () {
  const TEL = {
    mode: "replay",      // "live" | "replay"
    xmode: "time",       // "time" | "layer"
    preset: "all",
    job: "",             // current job CSV filename (from SGLOG) or local file name
    local: false,
    rows: [],            // parsed 0.5s session rows
    layers: [],          // aggregated per-layer records (sorted by layer)
    layerMap: new Map(), // layer# -> layer record
    peelMap: new Map(),  // layer# -> peel_log row
    hasPeel: false,
    hasIslands: false,
    hasCavities: false,
    hasSquish: false,
    hasHeat: false,
    hasHeatOn: false,
    hasZ: false,
    printer: "",
    view: [0, 1],        // visible [xMin, xMax] in current xmode units
    full: [0, 1],        // full [xMin, xMax]
    hoverX: null,        // current crosshair X in xmode units
    hoverY: null,        // current cursor Y in hovered chart
    hoverPane: 0,        // hovered pane (1|2)
    hoverRow: -1,        // nearest row index
    lastReadRow: -1,     // last hovered row kept when pointer leaves chart onto legend
    hoverSeries: null,   // legend-hovered series id (highlight + glow)
    hoverAxis: null,     // hovered Y-axis scale {pane, ag}
    pinLayer: null,      // pinned layer# in Inspector
    anoms: [],           // detected anomaly events
    tblFilt: "all",
    drag: null,          // {chart, x0, x1, pan, v0, v1}
    miniDrag: null,
    liveOff: 0,          // byte offset for incremental Range fetch in Live mode
    liveTimer: 0,
    livePeelLayer: -1,
    liveTickLayer: -1,
    liveTickReleased: false,
    liveActiveJob: "",
    livePolling: false,
    liveSeq: 0,          // last readings[] seq appended at 4 Hz from live.json
    liveT0: 0,           // Unix epoch (s) corresponding to CSV t_s = 0
    loading: false,
    loadedOnce: false,
    rawCsvText: "",
    rawPeelText: "",
    kpis: null,
    scatOn: false,
    scatHover: null,
    scatPts: [],
    cmpOn: false,
    cmpJob: "",
    cmp: null,
    detachAlertOn: (() => { try { return localStorage.getItem("sgDetachAlert") !== "0"; } catch (e) { return true; } })(),
    detachDismissedJob: "",
    detachDismissedSt: 0,
    detachCheckedLayer: -1,
    detachBusy: false,
    detachLastLayer: null,
    detHlOn: false,
    wavePipOn: (() => { try { return localStorage.getItem("sgTelWavePip") !== "0"; } catch (e) { return true; } })(),
    lastInspLayer: null,
    detLayers: [],
    detLayerSet: new Set(),
    detReasonMap: new Map(),
    detIdx: -1
  };

  // Series definitions: id, pane (1|2), label, unit, colorVar, axisGroup, kind, tip, get(row, layerRec)
  const SERIES = [
    // Pane 1: Force, Geometry & Layer Timing
    {id: "force",  p: 1, name: "Force",        u: "g",   c: "--cforce",   ag: "g",    kind: "force", on: true,
     tip: "Full force sensor reading in grams. Shaded band shows true 40 Hz (or 5 Hz on 16K) min–max extremes inside each 0.5 s log window so no peel spike is lost.",
     get: r => r.g},
    {id: "ppeak",  p: 1, name: "Peel Peak",    u: "g",   c: "--orange",   ag: "g",    kind: "step",  on: false,
     tip: "Per-layer peel force magnitude from the release detector, Dynamic Lift, or the recorded lift-window minimum.",
     get: (r, l) => l ? l.peakG : r.dlPeak},
    {id: "stress", p: 1, name: "Peel Stress",  u: "g/cm²", c: "--bad",    ag: "stress", kind: "step", on: false,
     tip: "Specific peel force per cm² of exposed cross-section (peakG / cm², layers ≥ 0.2 cm²). Blank on tiny tips/supports (< 0.2 cm²); base spikes above chart scale are marked along the top edge — zoom into base layers to expand.",
     get: (r, l) => l ? l.stress : NaN},
    {id: "squish", p: 1, name: "Squish Stress", u: "g/cm²", c: "--cyellow", ag: "stress", kind: "step", on: false,
     tip: "Specific hydraulic retract pressure (squish_g / max_island_cm², layers ≥ 0.2 cm²). Blank on tiny tips/supports (< 0.2 cm²); base spikes above chart scale are marked along the top edge.",
     get: (r, l) => l ? l.squishStress : NaN},
    {id: "lht",    p: 1, name: "Layer Height", u: "mm",  c: "--warn",     ag: "mm",   kind: "line",  on: true,
     tip: "Cumulative Z height in millimeters derived from Z-monitor step size (or nominal 0.05 mm when Z-monitor is absent).",
     get: (r, l) => l ? l.zMm : NaN},
    {id: "area",   p: 1, name: "Solid Area",   u: "cm²", c: "--cblue",    ag: "cm2",  kind: "step",  on: true,
     tip: "Decoded exposed cross-section area of the layer in cm² (from sglayer / .peel.csv). Compare against Max Island and Force to separate distributed supports from large monolith suction.",
     get: (r, l) => l ? l.cm2 : NaN},
    {id: "maxisl", p: 1, name: "Max Island",   u: "cm²", c: "--cgreen",   ag: "cm2",  kind: "step",  on: false,
     tip: "Area of the single largest connected island on the layer (cm²), decoded at full native LCD resolution. Diverges from Solid Area on support forests and converges on solid monoliths.",
     get: (r, l) => l ? l.maxIsl : NaN},
    {id: "cavity", p: 1, name: "Cavity",       u: "cm²", c: "--errtxt",   ag: "cm2",  kind: "step",  on: false,
     tip: "Area of the largest completely enclosed unlit interior cavity (cm²) not touching any LCD border. Cross-verified with peel stress and squish force to distinguish vented hollow parts from true suction cups.",
     get: (r, l) => l ? l.maxCav : NaN},
    {id: "islcnt", p: 1, name: "Islands",      u: "#",   c: "--pu",       ag: "cnt",  kind: "step",  on: false,
     tip: "Number of distinct connected islands on the layer (native RLE connected components, ignoring sub-0.005 mm² AA specks).",
     get: (r, l) => l ? l.islCnt : NaN},
    {id: "zones",  p: 1, name: "Zones",        u: "#",   c: "--ambertxt", ag: "cnt",  kind: "step",  on: false,
     tip: "Number of separate occupied front-to-hinge Y-bands (16-band projection used for rear-hinge multi-part gating).",
     get: (r, l) => l ? l.zones : NaN},
    {id: "chord",  p: 1, name: "Chord",        u: "mm",  c: "--blue",     ag: "mm",   kind: "step",  on: false,
     tip: "Effective peel chord length along the tilt direction in mm (used by Geometry Gate & Auto-Slow).",
     get: (r, l) => l ? l.chord : NaN},
    {id: "dwait",  p: 1, name: "Dynamic Wait", u: "s",   c: "--pu",       ag: "s",    kind: "step",  on: true,
     tip: "Time spent waiting after retract before UV exposure started. Compare against Layer Time to see how resin settling scales with area.",
     get: (r, l) => l ? l.waitS : r.waitS},
    {id: "ltime",  p: 1, name: "Layer Time",   u: "s",   c: "--st0",      ag: "s",    kind: "step",  on: true,
     tip: "Total wall-clock duration of each layer (cycle time from layer start to next layer start).",
     get: (r, l) => l ? l.cycS : NaN},
    {id: "cure",   p: 1, name: "Cure Time",    u: "s",   c: "--bad",      ag: "s",    kind: "step",  on: false,
     tip: "Actual UV exposure time used on the layer (including bottom burn-in and any Manual Exposure Override).",
     get: (r, l) => l ? l.expoUsed : r.expoUsed},

    // Pane 2: Algorithms — Tilt Speeds, Dynamic Tilt, Dynamic Lift & System
    {id: "relv1",  p: 2, name: "Release V1",   u: "°/s", c: "--gtxt",     ag: "spd",  kind: "step",  on: true,
     tip: "Tilt stage-1 release start speed (°/s). Drops automatically when Dynamic Lift or Auto-Slow slows the start of peel to protect the model.",
     get: (r, l) => l ? l.relV1 : r.relV1},
    {id: "relv2",  p: 2, name: "Release V2",   u: "°/s", c: "--cblue",    ag: "spd",  kind: "step",  on: false,
     tip: "Planned stage-2 speed. The layer details show the motor command when the peel log includes it.",
     get: (r, l) => l ? l.relV2 : r.relV2},
    {id: "retv1",  p: 2, name: "Return V1",    u: "°/s", c: "--blue",     ag: "spd",  kind: "step",  on: false,
     tip: "Tilt return (retract) stage-1 speed (°/s).",
     get: (r, l) => l ? l.retV1 : r.retV1},
    {id: "spstop", p: 2, name: "Stop Angle",   u: "°",   c: "--ambertxt", ag: "deg",  kind: "step",  on: true,
     tip: "Dynamic Tilt actual release stop angle (°). Lower than 140° means travel was shortened and print time was saved.",
     get: (r, l) => l ? l.stopDeg : NaN},
    {id: "spsep",  p: 2, name: "Peel Angle",   u: "°",   c: "--orange",   ag: "deg",  kind: "step",  on: true,
     tip: "Tilt angle (°) where the force sensor confirmed FEP separation (sep_deg).",
     get: (r, l) => l ? l.sepDeg : r.sepDeg},
    {id: "spgate", p: 2, name: "Geom Gate",    u: "°",   c: "--pu",       ag: "deg",  kind: "step",  on: false,
     tip: "Minimum safe release angle (°) enforced by Back-plate guard to protect rear-hinge and multi-part prints.",
     get: (r, l) => l ? l.gateDeg : NaN},
    {id: "fepstr", p: 2, name: "FEP Stretch",  u: "°",   c: "--cgreen",   ag: "deg",  kind: "step",  on: false,
     tip: "Tilt degrees between peel force peak and confirmed FEP separation (sep_deg − peak_deg). Tracks FEP compliance and tension aging over time.",
     get: (r, l) => l ? l.fepStretch : NaN},
    {id: "spmarg", p: 2, name: "Peel Margin",  u: "°",   c: "--blue",     ag: "deg",  kind: "step",  on: false,
     tip: "Safety margin between confirmed FEP separation and Dynamic Tilt stop angle (stop_deg − sep_deg). Tiny values mean aggressive shortening; large values mean Back-plate guard or margin floor is holding travel open.",
     get: (r, l) => l ? l.peelMargin : NaN},
    {id: "dlf",    p: 2, name: "Dynamic Lift Factor", u: "", c: "--green", ag: "fac", kind: "step", on: false,
     tip: "Dynamic Lift adaptive speed factor (dl_f). Values below 1.0 indicate the algorithm is actively slowing release to stay under the peel force ceiling.",
     get: (r, l) => l ? l.dlF : r.dlF},
    {id: "visc",   p: 2, name: "Viscosity",    u: "×",   c: "--cyellow",  ag: "visc", kind: "step",  on: false,
     tip: "Squish Viscosity Index (visc_idx) from retract drainage tail (<0.80× thin, 0.80–1.30× normal, >1.30× viscous). Visualizes resin thinning as the vat warms up during a print.",
     get: (r, l) => l ? l.viscIdx : NaN},
    {id: "asds",   p: 2, name: "Start Speed (AS)", u: "°/s", c: "--st1",  ag: "spd",  kind: "step",  on: false,
     tip: "Initial release speed chosen by Auto-Slow / Dynamic Lift at the start of the layer (start_ds from .peel.csv).",
     get: (r, l) => l ? l.startDs : NaN},
    {id: "tank",   p: 2, name: "Vat Temp",     u: "°C",  c: "--bad",      ag: "temp", kind: "line",  on: false,
     tip: "Measured vat temperature at the selected sample. In Live mode, move off the chart and unpin the layer to see the current reading. Click to toggle the trace.",
     get: r => r.tankC},
    {id: "heater",  p: 2, name: "Vat Heater", u: "",   c: "--warn",     ag: "heater",  kind: "line",  on: false,
     tip: "ON when the vat heater is actively heating, OFF between heating cycles. The heater can be enabled while its output is OFF.",
     get: r => r.heatOn},
    {id: "cpu",    p: 2, name: "CPU Load",     u: "%",   c: "--axis2",    ag: "pct",  kind: "line",  on: false,
     tip: "Printer SoC (SSD202D) CPU utilization (%).",
     get: r => r.cpu}
  ];

  const PRESETS = {
    all:   ["force", "lht", "area", "dwait", "ltime", "relv1", "spstop", "spsep", "tank"],
    peel:  ["force", "ppeak", "stress", "squish", "area", "cavity", "zones", "spstop", "spsep", "spgate", "fepstr", "relv1", "dlf"],
    wait:  ["force", "squish", "dwait", "ltime", "cure", "relv1", "visc", "tank", "heater", "cpu"],
    speed: ["force", "ppeak", "relv1", "relv2", "retv1", "dlf", "asds"],
    geom:  ["force", "area", "maxisl", "cavity", "islcnt", "zones", "chord", "lht", "spstop", "spgate", "spsep", "spmarg", "asds"]
  };

  const cssVar = name => getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  const num = v => { if (v === "" || v === undefined || v === null) return NaN; const n = +v; return Number.isFinite(n) ? n : NaN; };
  const fmtS = s => {
    if (!Number.isFinite(s) || s < 0) return "–";
    const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), sc = Math.floor(s % 60);
    return h ? `${h}h ${String(m).padStart(2, "0")}m` : `${m}m ${String(sc).padStart(2, "0")}s`;
  };
  const fmtClk = s => {
    if (!Number.isFinite(s) || s < 0) return "–";
    const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), sc = Math.floor(s % 60);
    return `${String(h).padStart(2, "0")}:${String(m).padStart(2, "0")}:${String(sc).padStart(2, "0")}`;
  };
  const fmtVal = (s, v) => {
    if (!Number.isFinite(v)) return "–";
    if (s.id === "heater") return v ? "ON" : "OFF";
    const d = (s.u === "#" || s.u === "g/cm²") ? 0 : (s.u === "" || s.u === "×") ? 2 : 1;
    return v.toFixed(d) + (s.u ? s.u : "");
  };

  // ---------- CSV Parsers ----------
  function splitCsvLine(line) {
    const out = [];
    let cur = "", q = false;
    for (let i = 0; i < line.length; i++) {
      const ch = line[i];
      if (ch === '"') { q = !q; continue; }
      if (ch === "," && !q) { out.push(cur); cur = ""; } else cur += ch;
    }
    out.push(cur);
    return out;
  }

  function parsePeelCsv(text) {
    const map = new Map();
    if (!text) return map;
    const lines = text.split(/\r?\n/);
    if (lines.length < 2) return map;
    const hdr = splitCsvLine(lines[0]).map(s => s.trim());
    const idx = name => {
      // Merged logs can contain both sep_deg (session) and peel_sep_deg (detector).
      const i = hdr.indexOf("peel_" + name);
      return i >= 0 ? i : hdr.indexOf(name);
    };
    // New merged exports keep the detector's 1-based layer in its own column.
    // Older merged exports stored detector layer N on session row N.
    const peelLayer = hdr.indexOf("peel_layer");
    const motion = ["s2_cmd_ds", "s2_deg", "snap_fired", "snap_cmd_ds", "snap_deg", "brake_deg", "repull_g", "pull_guard"].map(idx);
    const iL = peelLayer >= 0 ? peelLayer : hdr.indexOf("layer");
    if (iL < 0) return map;
    const iReason = idx("tilt_reason"), iAct = idx("active"), iSh = idx("shortened"), iK = idx("kind"),
          iPg = idx("peak_g"), iPd = idx("peak_deg"), iReb = idx("reb_end"),
          iSep = idx("sep_deg"), iGeo = idx("geom_deg"), iGate = idx("gate_deg"),
          iStop = idx("stop_deg"), iSav = idx("saved_deg"), iCm2 = idx("cm2"),
          iYm = idx("ymax"), iZn = idx("zones"), iCh = idx("chord_mm"),
          iMo = idx("mono"), iSds = idx("start_ds"), iPmin = idx("cfg_pmin"), iTms = idx("t_ms"),
          iMi = idx("max_isl_cm2"), iIc = idx("isl_cnt"), iMim = idx("max_isl_ymax"),
          iMc = idx("max_cav_cm2"), iCc = idx("cav_cnt"), iMcm = idx("max_cav_ymax"),
          iSuc = idx("suction"), iSq = idx("squish_g"), iDst = idx("det_st"),
          iWk = idx("work_gdeg"), iSr = idx("shape_r"), iCht = idx("chatter_g"),
          iWpk = idx("wait_peaks"), iCfl = idx("curve_flags"), iCbn = idx("curve_bins"), iWbn = idx("wait_bins"), iPrn = idx("printer"),
          iVidx = idx("visc_idx"), iVtail = idx("visc_tail_ms");
    if (iPg < 0 && iPd < 0 && iStop < 0 && iCm2 < 0) return map;
    const isMerged = hdr.includes("t_s") && hdr.includes("g_min");
    for (let i = 1; i < lines.length; i++) {
      const ln = lines[i].trim();
      if (!ln) continue;
      const c = splitCsvLine(ln);
      const layer = parseInt(c[iL], 10);
      if (!Number.isFinite(layer) || layer <= 0) continue;
      if (isMerged && map.has(layer)) continue;
      const pg = iPg >= 0 ? num(c[iPg]) : NaN;
      const pd = iPd >= 0 ? num(c[iPd]) : NaN;
      const st = iStop >= 0 ? num(c[iStop]) : NaN;
      const cm2 = iCm2 >= 0 ? num(c[iCm2]) : NaN;
      if (isMerged && !Number.isFinite(pg) && !Number.isFinite(pd) && !Number.isFinite(st) && !Number.isFinite(cm2)) continue;
      // Older observer logs store a simulated trigger angle even on a full stroke.
      const fullStroke = iSh >= 0 && c[iSh] === "0" && Number.isFinite(st);
      map.set(layer, {
        motion: motion[0] >= 0 ? motion.map(j => j >= 0 ? num(c[j]) : NaN) : null,
        tiltReason: iReason >= 0 ? c[iReason] : "",
        layer, active: iAct >= 0 ? +c[iAct] : 0, shortened: iSh >= 0 ? +c[iSh] : 0,
        kind: iK >= 0 ? c[iK] : "", peakG: pg,
        peakDeg: pd, rebEnd: iReb >= 0 ? num(c[iReb]) : NaN,
        sepDeg: iSep >= 0 ? num(c[iSep]) : NaN, geomDeg: iGeo >= 0 ? num(c[iGeo]) : NaN,
        gateDeg: iGate >= 0 ? num(c[iGate]) : NaN, stopDeg: fullStroke ? 140 : st,
        savedDeg: fullStroke ? 0 : iSav >= 0 ? num(c[iSav]) : NaN, cm2,
        ymax: iYm >= 0 ? num(c[iYm]) : NaN, zones: iZn >= 0 ? num(c[iZn]) : NaN,
        chord: iCh >= 0 ? num(c[iCh]) : NaN, mono: iMo >= 0 ? num(c[iMo]) : NaN,
        startDs: iSds >= 0 ? num(c[iSds]) : NaN, peakMin: iPmin >= 0 ? num(c[iPmin]) : NaN,
        tMs: iTms >= 0 ? num(c[iTms]) : NaN,
        maxIsl: iMi >= 0 ? num(c[iMi]) : NaN,
        islCnt: iIc >= 0 ? num(c[iIc]) : NaN,
        maxIslYm: iMim >= 0 ? num(c[iMim]) : NaN,
        maxCav: iMc >= 0 ? num(c[iMc]) : NaN,
        cavCnt: iCc >= 0 ? num(c[iCc]) : NaN,
        maxCavYm: iMcm >= 0 ? num(c[iMcm]) : NaN,
        suction: iSuc >= 0 ? num(c[iSuc]) : NaN,
        squishG: iSq >= 0 ? num(c[iSq]) : NaN,
        detSt: iDst >= 0 ? num(c[iDst]) : NaN,
        workGdeg: iWk >= 0 ? num(c[iWk]) : NaN,
        shapeR: iSr >= 0 ? num(c[iSr]) : NaN,
        chatterG: iCht >= 0 ? num(c[iCht]) : NaN,
        waitPeaks: iWpk >= 0 ? num(c[iWpk]) : NaN,
        curveFlags: iCfl >= 0 ? num(c[iCfl]) : NaN,
        curveBins: (iCbn >= 0 && c[iCbn]) ? c[iCbn].split(":").map(v => +v).filter(Number.isFinite) : null,
        waitBins: (iWbn >= 0 && c[iWbn]) ? c[iWbn].split(":").map(v => +v).filter(Number.isFinite) : null,
        printer: (iPrn >= 0 && c[iPrn]) ? c[iPrn].trim() : "",
        viscIdx: (iVidx >= 0 && num(c[iVidx]) > 0) ? num(c[iVidx]) : NaN,
        viscTailMs: iVtail >= 0 ? num(c[iVtail]) : NaN
      });
    }
    return map;
  }

  function parseSessionCsv(text, peelMap, trimTail = false) {
    const lines = text.split(/\r?\n/);
    const rows = [];
    if (lines.length < 2) return {rows, layers: [], layerMap: new Map()};
    const hdr = splitCsvLine(lines[0]).map(s => s.trim());
    const idx = name => hdr.indexOf(name);
    const iUtc = idx("time_utc"), iT = idx("t_s"), iL = idx("layer"), iPh = idx("phase"),
          iG = idx("g"), iGmn = idx("g_min"), iGmx = idx("g_max"), iTc = idx("tank_c"),
          iWs = idx("wait_s"), iWe = idx("wait_end"), iCpu = idx("cpu"),
          iRv1 = idx("rel_v1"), iRv2 = idx("rel_v2"), iSep = idx("sep_deg"), iSk = idx("sep_kind"),
          iTv1 = idx("ret_v1"), iTv2 = idx("ret_v2"), iDlp = idx("dl_peak_g"), iDlf = idx("dl_f"),
          iEf = idx("expo_file"), iEs = idx("expo_set"), iEu = idx("expo_used"),
          iZr = idx("z_ret_mm"), iZs = idx("z_step_um"), iHo = idx("heat_on");
    if (iT < 0 || iG < 0) return {rows, layers: [], layerMap: new Map()};

    let hasHeat = false, hasHeatOn = false, hasZ = false, printer = "";
    if (lines.length >= 2) {
      const pm = lines[1].match(/\[([^\];]+);/);
      if (pm) printer = pm[1].trim();
    }
    if (!printer && peelMap && peelMap.size) {
      for (const p of peelMap.values()) { if (p && p.printer) { printer = p.printer; break; } }
    }
    const dlPeaks = new Map();
    for (let i = 1; i < lines.length; i++) {
      const ln = lines[i];
      if (!ln) continue;
      const c = splitCsvLine(ln);
      const t = num(c[iT]);
      if (!Number.isFinite(t)) continue; // skips line 2 description row automatically
      const g = num(c[iG]), gmin = iGmn >= 0 ? num(c[iGmn]) : g, gmax = iGmx >= 0 ? num(c[iGmx]) : g;
      const layer = sessionLayerNumber(c[iL]);
      const ph = iPh >= 0 ? c[iPh] : "";
      const dlPeak = num(c[iDlp]);
      if (layer >= 0 && Number.isFinite(dlPeak)) {
        // The release result can reach the logger after the next layer's wait starts.
        const fromPrevious = ph === "wait" || ph === "layer" || ph === "exposure" || ph === "rest";
        dlPeaks.set(fromPrevious ? layer - 1 : layer, dlPeak);
      }
      const tankC = iTc >= 0 ? num(c[iTc]) : NaN;
      // heat_w only flags heating during a completed wait. Heaterless models log heat_on=0.
      const output = num(c[iHo]);
      const heatOn = output === 1 || (output === 0 && Number.isFinite(tankC)) ? output : NaN;
      const zRet = iZr >= 0 ? num(c[iZr]) : NaN;
      if (Number.isFinite(tankC)) hasHeat = true;
      if (Number.isFinite(heatOn)) hasHeatOn = true;
      if (Number.isFinite(zRet)) hasZ = true;
      rows.push({
        utc: iUtc >= 0 ? c[iUtc] : "", t, layer: Number.isFinite(layer) ? layer : -1,
        ph,
        g, gmin: Number.isFinite(gmin) ? gmin : g, gmax: Number.isFinite(gmax) ? gmax : g,
        liftMin: ph === "lift" && iGmn >= 0 ? gmin : NaN,
        tankC, waitS: iWs >= 0 ? num(c[iWs]) : NaN, waitEnd: iWe >= 0 ? c[iWe] : "",
        heatOn, cpu: iCpu >= 0 ? num(c[iCpu]) : NaN,
        relV1: iRv1 >= 0 ? num(c[iRv1]) : NaN, relV2: iRv2 >= 0 ? num(c[iRv2]) : NaN,
        sepDeg: iSep >= 0 ? num(c[iSep]) : NaN, sepKind: iSk >= 0 ? c[iSk] : "",
        retV1: iTv1 >= 0 ? num(c[iTv1]) : NaN, retV2: iTv2 >= 0 ? num(c[iTv2]) : NaN,
        dlPeak, dlF: iDlf >= 0 ? num(c[iDlf]) : NaN,
        expoFile: iEf >= 0 ? num(c[iEf]) : NaN, expoSet: iEs >= 0 ? num(c[iEs]) : NaN,
        expoUsed: iEu >= 0 ? num(c[iEu]) : NaN, zRet, zStep: iZs >= 0 ? num(c[iZs]) : NaN
      });
    }

    // Trim post-print empty tail on completed (replay) logs: chitu can stay in "settle" on the
    // final layer for minutes/hours until "print complete" / touchscreen confirmation.
    if (trimTail && rows.length > 2) {
      let lastL = -1;
      for (let i = rows.length - 1; i >= 0; i--) {
        if (rows[i].layer >= 0) { lastL = rows[i].layer; break; }
      }
      if (lastL > 0) {
        let cut = rows.length;
        for (let i = rows.length - 1; i >= 0 && rows[i].layer === lastL; i--) {
          if (rows[i].ph !== "settle") { cut = i + 1; break; }
          cut = i;
        }
        if (cut > 0 && cut < rows.length && rows[cut - 1].layer === lastL && (rows[rows.length - 1].t - rows[cut - 1].t) > 10) {
          rows.length = cut;
        }
      }
    }

    // Aggregate per-layer summaries + join peelMap
    const layerMap = new Map();
    for (let i = 0; i < rows.length; i++) {
      const r = rows[i];
      if (r.layer < 0) continue;
      let l = layerMap.get(r.layer);
      if (!l) {
        l = {
          layer: r.layer, t0: r.t, t1: r.t, i0: i, i1: i,
          gMin: Infinity, gMax: -Infinity, gMaxT: NaN, liftMin: Infinity, liftMinT: NaN,
          liftDone: false, peakG: NaN, peakT: NaN, peakDeg: NaN, rebEnd: NaN,
          stress: NaN, fepStretch: NaN, peelMargin: NaN,
          waitS: NaN, waitEnd: "", heatOn: NaN,
          relV1: NaN, relV2: NaN, retV1: NaN, retV2: NaN,
          sepDeg: NaN, sepKind: "", geomDeg: NaN, gateDeg: NaN, stopDeg: NaN, savedDeg: NaN, peakMin: NaN,
          cm2: NaN, ymax: NaN, zones: NaN, chord: NaN, mono: NaN, maxIsl: NaN, islCnt: NaN, maxIslYm: NaN,
          maxCav: NaN, cavCnt: NaN, maxCavYm: NaN, suction: NaN, squishG: NaN, squishStress: NaN, viscIdx: NaN, viscTailMs: NaN, startDs: NaN, shortened: 0,
          dlPeak: dlPeaks.get(r.layer) ?? NaN, dlF: NaN, dlState: "", expoFile: NaN, expoSet: NaN, expoUsed: NaN,
          zRet: NaN, zStep: NaN, zMm: NaN, cycS: NaN, tMs: NaN, tankC: NaN, cpu: NaN, flags: []
        };
        layerMap.set(r.layer, l);
      }
      l.t1 = r.t; l.i1 = i;
      if (Number.isFinite(r.gmin) && r.gmin < l.gMin) l.gMin = r.gmin;
      if (Number.isFinite(r.gmax) && r.gmax > l.gMax) { l.gMax = r.gmax; l.gMaxT = r.t; }
      if (r.liftMin < l.liftMin) { l.liftMin = r.liftMin; l.liftMinT = r.t; }
      if (r.ph === "drop" || r.ph === "settle") l.liftDone = true;
      if (Number.isFinite(r.waitS)) { l.waitS = r.waitS; if (r.waitEnd) l.waitEnd = r.waitEnd; }
      if (Number.isFinite(r.heatOn)) l.heatOn = r.heatOn;
      if (Number.isFinite(r.relV1)) l.relV1 = r.relV1;
      if (Number.isFinite(r.relV2)) l.relV2 = r.relV2;
      if (Number.isFinite(r.retV1)) l.retV1 = r.retV1;
      if (Number.isFinite(r.retV2)) l.retV2 = r.retV2;
      if (Number.isFinite(r.sepDeg)) l.sepDeg = r.sepDeg;
      if (r.sepKind) l.sepKind = r.sepKind;
      if (Number.isFinite(r.dlF)) l.dlF = r.dlF;
      if (Number.isFinite(r.expoFile)) l.expoFile = r.expoFile;
      if (Number.isFinite(r.expoSet)) l.expoSet = r.expoSet;
      if (Number.isFinite(r.expoUsed)) l.expoUsed = r.expoUsed;
      if (Number.isFinite(r.zRet)) l.zRet = r.zRet;
      if (Number.isFinite(r.zStep)) l.zStep = r.zStep;
      if (Number.isFinite(r.tankC)) l.tankC = r.tankC;
      if (Number.isFinite(r.cpu)) l.cpu = r.cpu;
    }

    const layers = Array.from(layerMap.values()).sort((a, b) => a.layer - b.layer);
    let cumZ = 0, stepDef = 50;
    for (const l of layers) if (Number.isFinite(l.zStep) && l.zStep > 5 && l.zStep < 500) { stepDef = l.zStep; break; }
    for (let i = 0; i < layers.length; i++) {
      const l = layers[i];
      if (!Number.isFinite(l.gMin)) l.gMin = NaN;
      if (!Number.isFinite(l.gMax)) l.gMax = NaN;
      cumZ += (Number.isFinite(l.zStep) && l.zStep > 0 ? l.zStep : stepDef) / 1000;
      l.zMm = cumZ;
      // Session indices were converted at import. Detector layers already start at 1.
      const p = peelMap ? peelMap.get(l.layer) : null;
      if (p) {
        if (Number.isFinite(p.peakG)) l.peakG = p.peakG;
        l.peakDeg = p.peakDeg; l.rebEnd = p.rebEnd;
        if (Number.isFinite(p.sepDeg)) l.sepDeg = p.sepDeg;
        if (p.kind) l.sepKind = p.kind;
        l.geomDeg = p.geomDeg; l.gateDeg = p.gateDeg; l.stopDeg = p.stopDeg; l.savedDeg = p.savedDeg; l.peakMin = p.peakMin;
        l.cm2 = p.cm2; l.ymax = p.ymax; l.zones = p.zones; l.chord = p.chord; l.mono = p.mono;
        l.maxIsl = p.maxIsl; l.islCnt = p.islCnt; l.maxIslYm = p.maxIslYm;
        l.maxCav = p.maxCav; l.cavCnt = p.cavCnt; l.maxCavYm = p.maxCavYm;
        l.suction = p.suction; l.squishG = p.squishG;
        l.viscIdx = p.viscIdx; l.viscTailMs = p.viscTailMs;
        l.workGdeg = p.workGdeg; l.shapeR = p.shapeR; l.chatterG = p.chatterG;
        l.waitPeaks = p.waitPeaks; l.curveFlags = p.curveFlags; l.curveBins = p.curveBins; l.waitBins = p.waitBins;
        l.startDs = p.startDs; l.shortened = p.shortened; l.tiltReason = p.tiltReason;
        l.motion = p.motion;
        if (Number.isFinite(p.tMs)) l.tMs = p.tMs;
      }
      if (!Number.isFinite(l.peakG) && Number.isFinite(l.dlPeak)) l.peakG = l.dlPeak;
      if (!Number.isFinite(l.peakG) && (l.liftDone || i + 1 < layers.length) && l.liftMin < 0) {
        l.peakG = -l.liftMin;
      }
      // The session CSV can locate the lift window, but not the exact instant of the detector peak.
      if (Number.isFinite(l.peakG)) l.peakT = Number.isFinite(l.liftMinT) ? l.liftMinT : l.t1;
      l.stress = (Number.isFinite(l.peakG) && Number.isFinite(l.cm2) && l.cm2 >= 0.2) ? l.peakG / l.cm2 : NaN;
      const sqArea = (Number.isFinite(l.maxIsl) && l.maxIsl >= 0.2) ? l.maxIsl : (Number.isFinite(l.cm2) && l.cm2 >= 0.2 ? l.cm2 : NaN);
      l.squishStress = (Number.isFinite(l.squishG) && l.squishG > 0 && Number.isFinite(sqArea)) ? l.squishG / sqArea : NaN;
      l.fepStretch = (Number.isFinite(l.sepDeg) && Number.isFinite(l.peakDeg) && l.sepDeg >= l.peakDeg) ? (l.sepDeg - l.peakDeg) : NaN;
      l.peelMargin = (Number.isFinite(l.stopDeg) && Number.isFinite(l.sepDeg)) ? (l.stopDeg - l.sepDeg) : NaN;
    }
    // Prefer 1 ms hardware tilt-start timestamps from .peel.csv (t_ms); fall back to 0.5 s session CSV deltas
    for (let i = 0; i < layers.length; i++) {
      const l = layers[i], nxt = i + 1 < layers.length ? layers[i + 1] : null;
      if (nxt && Number.isFinite(l.tMs) && Number.isFinite(nxt.tMs) && nxt.tMs >= l.tMs) {
        l.cycS = (nxt.tMs - l.tMs) / 1000;
      } else {
        l.cycS = nxt ? Math.max(0, nxt.t0 - l.t0) : Math.max(0, l.t1 - l.t0);
      }
    }

    // Dynamic Lift / Auto-Slow 4-state speed classification + anomaly tagging
    const expos = layers.map(l => Number.isFinite(l.expoUsed) ? l.expoUsed : l.expoFile).filter(v => Number.isFinite(v) && v > 0).sort((a, b) => a - b);
    const medExpo = expos.length ? expos[Math.floor(expos.length * 0.5)] : NaN;
    for (const l of layers) {
      const exp = Number.isFinite(l.expoUsed) ? l.expoUsed : l.expoFile;
      l.isBase = (Number.isFinite(l.gateDeg) && l.gateDeg >= 139) ||
                 (Number.isFinite(medExpo) && Number.isFinite(exp) && exp > medExpo * 1.5);
    }
    const medV1 = (() => {
      const vs = layers.map(l => l.relV1).filter(Number.isFinite).sort((a, b) => a - b);
      return vs.length ? vs[Math.floor(vs.length * 0.5)] : NaN;
    })();
    let prevF = null, prevV1 = null;
    for (const l of layers) {
      if (Number.isFinite(l.dlF)) {
        const df = prevF !== null ? l.dlF - prevF : 0;
        const dv = (prevV1 !== null && Number.isFinite(l.relV1)) ? l.relV1 - prevV1 : 0;
        if (prevF !== null && (df < -0.005 || (Math.abs(df) <= 0.005 && dv < -0.3))) l.dlState = "slowing";
        else if (l.dlF >= 0.98) l.dlState = "full";
        else if (prevF !== null && (df > 0.005 || (Math.abs(df) <= 0.005 && dv > 0.3))) l.dlState = "ramping";
        else l.dlState = "holding";
        prevF = l.dlF;
      } else if (Number.isFinite(l.relV1)) {
        if (prevV1 !== null && l.relV1 < prevV1 - 1.0) l.dlState = "slowing";
        else if (prevV1 !== null && l.relV1 > prevV1 + 1.0) l.dlState = "ramping";
        else if (Number.isFinite(medV1) && l.relV1 < medV1 * 0.85) l.dlState = "holding";
        else l.dlState = "full";
      }
      if (Number.isFinite(l.relV1)) prevV1 = l.relV1;

      if (l.waitEnd === "max") l.flags.push("max_wait");
      // Only flag No-Peel as an anomaly on real solid layers (small tips & dense support forests are normal "Light Peel")
      if (l.sepKind === "nopeel" && isSolidLayer(l)) l.flags.push("nopeel");
      // Only flag actual speed reductions (algorithm actively braking/cutting), not recovery ramps or deadband holds
      if (l.dlState === "slowing") l.flags.push("slowing");
      if (l.suction === 2 || (!Number.isFinite(l.suction) && !l.isBase && Number.isFinite(l.maxCav) && l.maxCav >= 0.5 && Number.isFinite(l.stress) && l.stress >= 500)) {
        l.flags.push("suction");
      }
    }

    return {rows, layers, layerMap, hasHeat, hasHeatOn, hasZ, printer};
  }

  function isSolidLayer(l) {
    if (!Number.isFinite(l.cm2) || l.cm2 < 1.5) return false;
    const hasMaxIsl = Number.isFinite(l.maxIsl) && l.maxIsl > 0;
    return hasMaxIsl ? (l.maxIsl >= 1.2 || l.cm2 >= 6.0) : true;
  }

  function detectDetachment(ls) {
    let earlyReb = null, early = null, lowStress = null, nopeel3 = null, zeroDrop = null;
    const win = [0, 0, 0, 0, 0, 0];
    let wi = 0, rebRun = 0, loRun = 0, npRun = 0, zeroRun = 0;
    let emaPeak = 0, emaPeakN = 0;
    const badSet = new Set();
    const reasonMap = new Map();
    const addReason = (layer, msg) => {
      badSet.add(layer);
      let arr = reasonMap.get(layer);
      if (!arr) { arr = []; reasonMap.set(layer, arr); }
      arr.push(msg);
    };
    for (const l of ls) {
      let earlyHit = 0;
      if (l.tiltReason === "SENSOR_LOST" || l.tiltReason === "NO_SAMPLES") {
        rebRun = loRun = npRun = zeroRun = wi = 0;
        win.fill(0);
        continue;
      }
      const cm2Ok = Number.isFinite(l.cm2) && l.cm2 >= 0.20;
      if (l.layer > 20 && cm2Ok && Number.isFinite(l.peakG) && l.peakG >= 60) {
        emaPeak = emaPeakN === 0 ? l.peakG : (0.85 * emaPeak + 0.15 * l.peakG);
        emaPeakN++;
      }
      const sqVal = Number.isFinite(l.squishG) ? l.squishG : 0;
      if (l.layer > 20 && cm2Ok && emaPeakN >= 10 && emaPeak >= 60 &&
          Number.isFinite(l.peakG) && l.peakG < 15 && l.peakG < emaPeak * 0.10 && sqVal < 25) {
        zeroRun++;
        if (zeroRun >= 3) addReason(l.layer, `Peel force collapsed to zero (${l.peakG.toFixed(1)} g vs ${Math.round(emaPeak)} g baseline on ${l.cm2.toFixed(2)} cm²)`);
      } else {
        zeroRun = 0;
      }
      if (zeroRun === 3 && !zeroDrop) {
        zeroDrop = {kind: "zeroDrop", layer: l.layer, detail: `Peel force collapsed to near zero from L${l.layer} (${l.peakG.toFixed(1)} g vs ${Math.round(emaPeak)} g baseline on ${l.cm2.toFixed(2)} cm²)`};
      }
      if (isSolidLayer(l)) {
        const st = Number.isFinite(l.stress) ? l.stress : (Number.isFinite(l.peakG) ? l.peakG / l.cm2 : NaN);
        const isBaseFull = Number.isFinite(l.gateDeg) && l.gateDeg >= 139;
        // Real bare-plate detachment pulls near the submerged buoyancy floor (< 1.85 * peakMin),
        // never 1500-6800 g like a healthy flat bridge or solid monolith peeling cleanly at 18-20 deg.
        const bareForce = Number.isFinite(l.peakG) &&
          ((Number.isFinite(l.peakMin) && l.peakMin > 0) ? (l.peakG < l.peakMin * 1.85) : (l.peakG < 900));
        const noSuction = l.suction !== 2;
        if (!isBaseFull && noSuction && l.sepKind === "sep" && Number.isFinite(l.geomDeg) && l.geomDeg >= 40 &&
            Number.isFinite(l.sepDeg) && (l.geomDeg - l.sepDeg) >= 18 &&
            Number.isFinite(l.rebEnd) && l.rebEnd >= 65 &&
            bareForce && Number.isFinite(st) && st < 190) {
          rebRun++;
          if (rebRun >= 4) addReason(l.layer, `Early bare-plate (${l.sepDeg.toFixed(1)}° vs ${l.geomDeg.toFixed(1)}° geom, rebound ${l.rebEnd.toFixed(0)}%, ${Math.round(st)} g/cm²)`);
        } else {
          rebRun = 0;
        }
        if (rebRun === 4 && !earlyReb) {
          earlyReb = {kind: "earlyReb", layer: l.layer, detail: `Early bare-plate signature at L${l.layer} (${l.sepDeg.toFixed(1)}° vs ${l.geomDeg.toFixed(1)}° geom, rebound ${l.rebEnd.toFixed(0)}%, ${Math.round(st)} g/cm²)`};
        }
        if (!isBaseFull && noSuction && l.sepKind === "sep" && Number.isFinite(l.geomDeg) && l.geomDeg >= 40 &&
            Number.isFinite(l.sepDeg) && l.sepDeg < 22 && l.sepDeg < l.geomDeg * 0.45 &&
            bareForce && Number.isFinite(st) && st < 190) {
          earlyHit = 1;
        }
        const dlThrottle = Number.isFinite(l.dlF) && l.dlF < 0.90;
        if (l.layer > 20 && Number.isFinite(st) && st < 75 && !dlThrottle && Number.isFinite(l.peakG) && l.peakG < 2200) {
          loRun++;
          if (loRun >= 5) addReason(l.layer, `Low peel stress (${Math.round(st)} g/cm² < 75 g/cm², ${Math.round(l.peakG)} g / ${l.cm2.toFixed(2)} cm²)`);
        } else {
          loRun = 0;
        }
        if (loRun === 5 && !lowStress) lowStress = {kind: "lowStress", layer: l.layer, detail: `Low peel stress (<75 g/cm²) from L${l.layer} (${Math.round(l.peakG)} g / ${l.cm2.toFixed(2)} cm²)`};
        if (l.sepKind === "nopeel") {
          npRun++;
          if (npRun >= 3) addReason(l.layer, `No-Peel (${Math.round(l.peakG)} g on ${l.cm2.toFixed(2)} cm², run #${npRun})`);
        } else {
          npRun = 0;
        }
        if (npRun === 3 && !nopeel3) nopeel3 = {kind: "nopeel3", layer: l.layer, detail: `3× consecutive No-Peel from L${l.layer} (${l.cm2.toFixed(2)} cm²)`};
      } else {
        rebRun = 0;
        loRun = 0;
        npRun = 0;
      }
      win[wi % 6] = earlyHit; wi++;
      let sum = 0; for (let k = 0; k < 6; k++) sum += win[k];
      if (sum >= 4) {
        if (earlyHit) {
          const st = Number.isFinite(l.stress) ? Math.round(l.stress) : Math.round(l.peakG / l.cm2);
          addReason(l.layer, `Early angle + stress collapse (${l.sepDeg.toFixed(1)}° vs ${l.geomDeg.toFixed(1)}° geom, ${st} g/cm²)`);
        }
        if (!early) {
          const st = Number.isFinite(l.stress) ? Math.round(l.stress) : Math.round(l.peakG / l.cm2);
          early = {kind: "early", layer: l.layer, detail: `Early peel angle collapse at L${l.layer} (${l.sepDeg.toFixed(1)}° vs ${l.geomDeg.toFixed(1)}° geom, ${st} g/cm²)`};
        }
      }
    }
    const hits = [earlyReb, early, lowStress, nopeel3, zeroDrop].filter(Boolean).sort((a, b) => a.layer - b.layer);
    if (!hits.length) return {detected: false, first: null, originLayer: null, hits: [], layers: [], reasonMap};
    const layers = Array.from(badSet).sort((a, b) => a - b);
    // Trace backwards from first confirmation to estimate where peel angle / adhesion first started slipping
    let originLayer = hits[0].layer;
    const idxFirst = ls.findIndex(x => x.layer === hits[0].layer);
    if (idxFirst > 0) {
      for (let i = idxFirst - 1; i >= 0; i--) {
        const pl = ls[i];
        const plBase = Number.isFinite(pl.gateDeg) && pl.gateDeg >= 139;
        const pst = Number.isFinite(pl.stress) ? pl.stress : (Number.isFinite(pl.peakG) && Number.isFinite(pl.cm2) && pl.cm2 > 0 ? pl.peakG / pl.cm2 : NaN);
        const plBare = Number.isFinite(pl.peakG) &&
          ((Number.isFinite(pl.peakMin) && pl.peakMin > 0) ? (pl.peakG < pl.peakMin * 1.85) : (pl.peakG < 900));
        const abnormal = hits[0].kind === "zeroDrop"
          ? (Number.isFinite(pl.peakG) && pl.peakG < 15 && Number.isFinite(pl.cm2) && pl.cm2 >= 0.20)
          : (!plBase && (pl.sepKind === "none" || pl.sepKind === "nopeel" ||
            (plBare && Number.isFinite(pl.geomDeg) && Number.isFinite(pl.sepDeg) && pl.geomDeg >= 40 && (pl.geomDeg - pl.sepDeg) >= 14 && (!Number.isFinite(pst) || pst < 190))));
        if (abnormal) originLayer = pl.layer;
        else break;
      }
    }
    return {detected: true, first: hits[0], originLayer, hits, layers, reasonMap};
  }

  function showDetachPopup(det, jobCsv, requested, failed = false) {
    const dlg = $("detachdlg");
    if (!dlg || !det || !det.detected) return;
    const isAutoPaused = (requested || failed) && detPauseConfirmed(L.job);
    const stLv = requested || failed ? 2 : 1;
    const state = isAutoPaused ? "paused" : failed ? "failed" : requested ? "requested" : "warning";
    if (TEL.detachDismissedJob === jobCsv && TEL.detachDismissedSt >= stLv) return;
    if (dlg.open && dlg.dataset.job === jobCsv && dlg.dataset.state === state &&
        TEL.detachLastLayer === det.first.layer) return;
    dlg.dataset.job = jobCsv;
    dlg.dataset.state = state;
    dlg.dataset.st = String(stLv);
    TEL.detachLastLayer = det.first.layer;
    const orig = (det.originLayer !== null && det.originLayer < det.first.layer)
      ? ` (first signs at Layer ${det.originLayer})` : "";
    const details = det.hits.map(h => `<li>${esc(h.detail)}</li>`).join("");
    const metricsHtml = det.metrics && det.metrics.length
      ? `<div class="sub" style="margin:6px 0 8px"><b>Why this alert appeared:</b> ${det.metrics.map(m => esc(m)).join(" · ")}</div>`
      : "";
    const titleEl = $("detachtitle"), icoEl = $("detachico");
    if (titleEl) titleEl.textContent = isAutoPaused ? "Print Paused" :
      failed ? "Auto-Pause Could Not Be Confirmed" : requested ? "Auto-Pause Requested" : "Possible Print Detachment";
    if (typeof window.sgSetDlgTone === "function") {
      window.sgSetDlgTone(icoEl, titleEl, isAutoPaused || requested ? "warn" : "bad", isAutoPaused ? "pause" : requested ? "info" : "bad");
    }
    $("detachbody").innerHTML =
      `<p><b>${isAutoPaused
        ? `The printer is paused. Detachment alert at Layer ${det.first.layer}${orig}.`
        : failed ? `Pause delivery failed for Layer ${det.first.layer}. Check the printer now.`
        : requested ? `Pause requested at Layer ${det.first.layer}. The printer has not confirmed a paused state.`
        : `Possible print detachment detected at Layer ${det.first.layer}${orig}.`}</b></p>` +
      `<ul style="margin:6px 0 8px 18px;padding:0">${details}</ul>` +
      metricsHtml +
      `<p class="sub">${isAutoPaused
        ? "Inspect the build plate and FEP film. Click Resume if the model is still firmly attached, or Stop the job from Overview or the touchscreen."
        : "Pause the print to check the build plate and FEP film before wasting resin or risking film damage."}</p>`;
    const pb = $("detachpause");
    if (pb) {
      pb.disabled = false;
      pb.dataset.act = isAutoPaused ? "resume" : "pause";
      pb.textContent = isAutoPaused ? "Resume Print" : "Pause Print";
      pb.className = isAutoPaused ? "btn primary" : "btn danger";
    }
    const ib = $("detachignore");
    if (ib) ib.textContent = requested || failed ? "Close" : "Ignore for this print";
    if (!dlg.open) dlg.showModal();
  }

  async function checkLiveDetach() {
    const activeCsv = L && L.job && L.job.active && L.job.csv ? L.job.csv : "";
    const openDlg = $("detachdlg");
    if (openDlg && openDlg.open && openDlg.dataset.job !== activeCsv) openDlg.close();
    if (!activeCsv) { TEL.detachCheckedLayer = -1; return; }
    // Prefer on-printer C Detachment Guard state from live.json (zero extra HTTP fetches, works even after late browser open)
    if (L && L.det && L.det.ok) {
      const D = L.det;
      if (D.mode <= 0 || D.st === 0 || D.st === 3 || document.hidden) return;
      const requested = D.st === 2 || !!D.requested || !!D.paused;
      const ly = Math.max(1, ((requested || D.failed) && D.pl ? D.pl : D.l) || 1);
      const pk = Math.round(D.pk || 0), area = (D.cm2 || 0).toFixed(2), st = Math.round(D.st_g || 0);
      const emaSt = Math.round(D.ema_st || 0), emaPk = Math.round(D.ema_pk || 0), pmin = Math.round(D.pmin || 0);
      const rDesc = {
        nopeel: `No peel resistance detected on solid layers (${pk} g across ${area} cm²) — the cured layer likely stayed on the FEP film.`,
        zeroDrop: `Peel force collapsed to near zero (${pk} g across ${area} cm²) — the model has likely detached completely from the supports or plate.`,
        lowStress: `Peel force dropped far below normal for this layer size (${st} g/cm² — ${pk} g across ${area} cm²).`,
        earlyReb: `Peel released unusually early with very low force (${pk} g across ${area} cm²), suggesting the build plate is pulling bare.`,
        early: `Peel released too early with collapsed force (${pk} g across ${area} cm²), suggesting the part detached from the plate.`
      };
      const metrics = [];
      if (D.rule === "nopeel" && pmin > 0) metrics.push(`Peak ${pk} g < ${pmin} g buoyancy floor`);
      else if (D.rule === "zeroDrop" && emaPk > 0) metrics.push(`Peak ${pk} g vs ${emaPk} g print baseline`);
      else if (D.rule === "lowStress") metrics.push(`Stress ${st} g/cm² < 75 g/cm²` + (emaSt > 0 ? ` (print avg ${emaSt} g/cm²)` : ""));
      else if ((D.rule === "early" || D.rule === "earlyReb") && D.geom > 0) metrics.push(`Release ${Number(D.sep || 0).toFixed(1)}° vs ${Number(D.geom).toFixed(1)}° expected (rebound ${Math.round(D.reb || 0)}%)`);
      if (requested && D.l > 0 && D.pl > D.l) metrics.push(`Warning at Layer ${D.l} → pause requested at Layer ${D.pl}`);
      const detail = rDesc[D.rule] || `Abnormal drop in peel force (${pk} g across ${area} cm²).`;
      const det = {
        detected: true,
        first: {kind: D.rule || "det", layer: ly, detail},
        originLayer: D.l > 0 ? D.l : ly,
        hits: [{kind: D.rule || "det", layer: ly, detail}],
        metrics
      };
      showDetachPopup(det, activeCsv, requested, !!D.failed);
      return;
    }
    if (!(L && L.vat && L.vat.ok && typeof L.vat.det === "number" ? !!L.vat.det : TEL.detachAlertOn) || document.hidden || TEL.detachBusy) return;
    if (TEL.detachDismissedJob === activeCsv) return;
    const curL = typeof L.job.layer === "number" ? L.job.layer : -1;
    if (curL < 5 || curL === TEL.detachCheckedLayer) return;
    const dlg = $("detachdlg");
    if (dlg && dlg.open) return;
    TEL.detachCheckedLayer = curL;
    TEL.detachBusy = true;
    try {
      const pr = await fetch(SGLOG + "peel_log.csv", {cache: "no-store"});
      if (!pr.ok) return;
      const pMap = parsePeelCsv(await pr.text());
      if (!pMap.size) return;
      const pLayers = Array.from(pMap.values())
        .sort((a, b) => a.layer - b.layer)
        .map(p => ({
          layer: p.layer, tiltReason: p.tiltReason, suction: p.suction, squishG: p.squishG,
          sepKind: p.kind,
          peakG: p.peakG,
          peakMin: p.peakMin,
          rebEnd: p.rebEnd,
          sepDeg: p.sepDeg,
          geomDeg: p.geomDeg,
          gateDeg: p.gateDeg,
          cm2: p.cm2,
          maxIsl: p.maxIsl,
          islCnt: p.islCnt,
          stress: (Number.isFinite(p.peakG) && Number.isFinite(p.cm2) && p.cm2 >= 0.2) ? p.peakG / p.cm2 : NaN
        }));
      const det = detectDetachment(pLayers);
      if (det.detected) showDetachPopup(det, activeCsv, false);
    } catch (e) { /* ignore transient fetch error */ }
    finally { TEL.detachBusy = false; }
  }

  // ---------- Dataset Activation & KPIs ----------
  function applyDataset(csvText, peelText, label) {
    TEL.rawCsvText = csvText;
    TEL.rawPeelText = peelText || "";
    TEL.peelMap = parsePeelCsv(TEL.rawPeelText);
    TEL.hasPeel = TEL.peelMap.size > 0;
    TEL.hasIslands = false;
    TEL.hasCavities = false;
    TEL.hasSquish = false;
    TEL.hasVisc = false;
    for (const p of TEL.peelMap.values()) {
      if (Number.isFinite(p.maxIsl) || Number.isFinite(p.islCnt)) TEL.hasIslands = true;
      if (Number.isFinite(p.maxCav) && p.maxCav > 0) TEL.hasCavities = true;
      if (Number.isFinite(p.squishG) && p.squishG > 0) TEL.hasSquish = true;
      if (Number.isFinite(p.viscIdx) && p.viscIdx > 0) TEL.hasVisc = true;
    }
    const parsed = parseSessionCsv(csvText, TEL.peelMap, TEL.mode !== "live");
    TEL.rows = parsed.rows;
    TEL.layers = parsed.layers;
    TEL.layerMap = parsed.layerMap;
    const current = isCurrentJob();
    if (current && L && L.limg && L.limg.isl > 0) TEL.hasIslands = true;
    if (current && L && L.limg && L.limg.cav > 0) TEL.hasCavities = true;
    TEL.hasHeat = parsed.hasHeat || (current && Number.isFinite(vatTemperature()));
    TEL.hasHeatOn = parsed.hasHeatOn || (current && hasHeater(L.heat) && L.heat.on != null);
    TEL.hasZ = parsed.hasZ;
    TEL.printer = parsed.printer || "";
    TEL.lastReadRow = -1;

    if (!TEL.rows.length) {
      $("telst").textContent = "Empty or unrecognized CSV";
      $("telmsub").textContent = label || "";
      return;
    }

    const prevFull = TEL.full, prevView = TEL.view;
    const wasFull = prevView[0] <= prevFull[0] + 0.001 && prevView[1] >= prevFull[1] - 0.001;
    computeBounds();
    if (TEL.mode === "live" && $("telfollow").checked && !wasFull) {
      const span = prevView[1] - prevView[0];
      TEL.view = [Math.max(TEL.full[0], TEL.full[1] - span), TEL.full[1]];
    } else if (wasFull || TEL.mode === "replay") {
      TEL.view = [TEL.full[0], TEL.full[1]];
    }

    computeKpisAndAnoms(label);
    buildLegends();
    renderLayerTable();
    updateInspector();
    $("telrst").disabled = false;
    $("telpng").disabled = false;
    drawAll();
  }

  function computeBounds() {
    if (TEL.xmode === "layer" && TEL.layers.length) {
      let l0 = TEL.layers[0].layer, l1 = Math.max(l0 + 1, TEL.layers[TEL.layers.length - 1].layer);
      if (TEL.cmp && TEL.cmp.layers.length) {
        l0 = Math.min(l0, TEL.cmp.layers[0].layer);
        l1 = Math.max(l1, TEL.cmp.layers[TEL.cmp.layers.length - 1].layer);
      }
      TEL.full = [l0, TEL.mode === "live" && l1 - l0 >= 10 ? Math.ceil((l1 + 1) / 5) * 5 : l1];
    } else if (TEL.rows.length) {
      const t0 = TEL.rows[0].t, t1 = Math.max(t0 + 1, TEL.rows[TEL.rows.length - 1].t);
      if (TEL.mode === "live") {
        // Quantize live right edge so historical peaks stay locked on exact pixels (no 4Hz rescaling flicker)
        const dur = t1 - t0;
        const step = dur < 120 ? 15 : dur < 600 ? 30 : dur < 2400 ? 60 : 120;
        TEL.full = [t0, t0 + Math.ceil((dur + 1) / step) * step];
      } else {
        TEL.full = [t0, t1];
      }
    } else {
      TEL.full = [0, 1];
    }
  }

  function printDurationInfo(rs, ls) {
    if (!rs.length) return {print: NaN, total: 0};
    const total = Math.max(0, rs[rs.length - 1].t - rs[0].t);
    if (!ls.length) return {print: NaN, total};
    const t0 = ls[0].t0;
    let t1 = rs[rs.length - 1].t;
    const lastL = ls[ls.length - 1].layer;
    for (let i = rs.length - 1; i >= 0 && rs[i].layer === lastL; i--) {
      if (rs[i].ph !== "settle") { t1 = rs[i].t; break; }
    }
    return {print: Math.max(0, t1 - t0), total};
  }

  function setKpiTip(cardId, title, baseDesc, detail) {
    if (typeof window.sgSetTip !== "function") return;
    window.sgSetTip(cardId, title, detail ? `${baseDesc}<br><br><span style="color:var(--ink)">${esc(detail).replace(/\n/g, "<br>")}</span>` : baseDesc);
  }

  function updateDurKpi(rs, ls) {
    const d = printDurationInfo(rs, ls);
    $("tk-dur").textContent = Number.isFinite(d.print) ? fmtS(d.print) : "–";
    const det = Number.isFinite(d.print)
      ? `Print time from layer 0 (excludes pre-print calibration/leveling and post-print park)\nTotal session: ${fmtS(d.total)}`
      : (d.total > 0 ? `Waiting for layer 0 (pre-print session: ${fmtS(d.total)})` : "");
    setKpiTip("tk-dur-card", "Print Duration", "Total print time from layer 0 (excludes pre-print calibration/leveling and post-print park). Shows the zoomed viewport span when zoomed in.", det);
  }

  function renderKpiSubset(ls, rs, isZoomed) {
    let maxL = null, dwCount = 0, dwMax = 0, dwSum = 0, spCount = 0, spSavedSum = 0, spSavedS = 0, spShort = 0;
    let dlCut = 0, dlHold = 0, dlRamp = 0;
    let cycSum = 0, cycN = 0;
    let maxStress = -Infinity, maxStressL = -1, stressSum = 0, stressN = 0;
    let cureSum = 0, waitSplitSum = 0, tiltSum = 0;
    for (const l of ls) {
      if (Number.isFinite(l.peakG) && (!maxL || l.peakG > maxL.peakG)) maxL = l;
      if (Number.isFinite(l.peakG) && Number.isFinite(l.cm2) && l.cm2 >= 0.2) {
        const st = l.peakG / l.cm2;
        stressSum += st; stressN++;
        if (st > maxStress) { maxStress = st; maxStressL = l.layer; }
      }
      if (Number.isFinite(l.waitS)) { dwCount++; dwSum += l.waitS; if (l.waitEnd === "max") dwMax++; }
      if (Number.isFinite(l.savedDeg)) {
        spCount++; spSavedSum += l.savedDeg;
        if (l.shortened) spShort++;
        if (l.savedDeg > 0) {
          const vRel = (Number.isFinite(l.relV2) && l.relV2 > 1) ? l.relV2 : (Number.isFinite(l.relV1) && l.relV1 > 1 ? l.relV1 : 60);
          const vRet = (Number.isFinite(l.retV1) && l.retV1 > 1) ? l.retV1 : (Number.isFinite(l.retV2) && l.retV2 > 1 ? l.retV2 : vRel);
          spSavedS += l.savedDeg / vRel + l.savedDeg / vRet;
        }
      }
      if (l.dlState === "slowing") dlCut++;
      else if (l.dlState === "holding") dlHold++;
      else if (l.dlState === "ramping") dlRamp++;
      if (l.cycS > 0 && l.cycS < 600) {
        cycSum += l.cycS; cycN++;
        const c = (Number.isFinite(l.expoUsed) && l.expoUsed >= 0) ? Math.min(l.expoUsed, l.cycS) : 0;
        const w = (Number.isFinite(l.waitS) && l.waitS >= 0) ? Math.min(l.waitS, Math.max(0, l.cycS - c)) : 0;
        cureSum += c;
        waitSplitSum += w;
        tiltSum += Math.max(0, l.cycS - c - w);
      }
    }
    const avgCyc = cycN ? cycSum / cycN : NaN;
    const avgWait = dwCount ? dwSum / dwCount : NaN;
    const avgSaved = spCount ? spSavedSum / spCount : NaN;
    const avgStress = stressN ? stressSum / stressN : NaN;

    const vb = $("telvbadge");
    if (vb) {
      vb.hidden = !isZoomed;
      if (isZoomed && ls.length) vb.textContent = `VIEW · L${ls[0].layer}–L${ls[ls.length - 1].layer}`;
      else vb.textContent = "VIEW";
    }

    $("tk-layers").textContent = ls.length ? String(ls.length) : "–";
    if ($("tk-range")) $("tk-range").textContent = ls.length ? `L${ls[0].layer}–L${ls[ls.length - 1].layer}` : "";
    setKpiTip("tk-layers-card", "Print Layers", "Total number of layers included in this log (or inside the currently zoomed viewport range).",
      ls.length ? `${isZoomed ? "Zoomed" : "Shown"}: L${ls[0].layer}–L${ls[ls.length - 1].layer} (${ls.length} layers)` : "");
    if (isZoomed) {
      const spanS = TEL.xmode === "time"
        ? Math.max(0, TEL.view[1] - TEL.view[0])
        : (ls.length ? Math.max(0, ls[ls.length - 1].t1 - ls[0].t0) : 0);
      $("tk-dur").textContent = spanS > 0 ? fmtS(spanS) : "–";
      setKpiTip("tk-dur-card", "Print Duration", "Total print time from layer 0 (excludes pre-print calibration/leveling and post-print park). Shows the zoomed viewport span when zoomed in.",
        ls.length ? `Zoomed window: ${ls.length} layers (L${ls[0].layer}–L${ls[ls.length - 1].layer})` : "");
    } else {
      updateDurKpi(rs, ls);
    }
    $("tk-cyc").textContent = Number.isFinite(avgCyc) ? avgCyc.toFixed(2) + " s" : "–";
    setKpiTip("tk-cyc-card", "Average Layer Time", "Mean full cycle duration per layer (UV exposure + wait + tilt peel/return).",
      Number.isFinite(avgCyc) ? `Averaged across ${cycN} layer${cycN === 1 ? "" : "s"}` : "");
    $("tk-peak").textContent = maxL ? `${maxL.peakG.toFixed(0)} g (L${maxL.layer})` : "–";
    setKpiTip("tk-peak-card", "Max Peel Force", "Highest peak force sensor pull recorded during release across the shown layers.",
      maxL ? `Peak: ${maxL.peakG.toFixed(1)} g on L${maxL.layer}` : "");
    $("tk-dw").textContent = dwCount ? `avg ${avgWait.toFixed(1)} s · ${dwMax} max` : "–";
    setKpiTip("tk-dw-card", "Dynamic Wait Summary", "Average settling wait per layer and how many layers reached the max wait ceiling.",
      dwCount ? `Total Dynamic Wait: ${fmtS(dwSum)} across ${dwCount} layers (${dwMax} hit max ceiling)` : "");
    if ($("tk-dwtot")) $("tk-dwtot").textContent = dwCount ? fmtS(dwSum) : "–";
    $("tk-sp").textContent = spCount
      ? (spSavedS >= 1 ? `avg ${avgSaved.toFixed(0)}° · ~${fmtS(spSavedS)}` : `avg ${avgSaved.toFixed(0)}°`)
      : "–";
    setKpiTip("tk-sp-card", "Dynamic Tilt Time Saved", "Average release angle shortened from 140° and estimated release + return tilt travel time saved across the print.",
      spCount ? `Shortened ${spShort}/${spCount} layers · avg ${avgSaved.toFixed(1)}° saved` + (spSavedS >= 1 ? ` (~${fmtS(spSavedS)} est. release + return travel saved)` : "") : "");
    if ($("tk-short")) $("tk-short").textContent = spCount ? `${spShort} / ${spCount} (${Math.round((spShort / spCount) * 100)}%)` : "–";
    $("tk-dl").textContent = !ls.length ? "–"
      : (dlCut || dlRamp) ? `${dlCut} cut · ${dlRamp} ramp`
      : dlHold ? `${dlHold} holding`
      : "Full speed";
    setKpiTip("tk-dl-card", "Dynamic Lift / Auto-Slow", "Counts how many layers actively reduced release speed (cut), ramped back up, or held a reduced speed.",
      ls.length ? `${dlCut} slowing · ${dlHold} holding · ${dlRamp} ramping` : "");
    $("tk-stress").textContent = stressN ? `${Math.round(maxStress)} g/cm² (L${maxStressL})` : "–";
    setKpiTip("tk-stress-card", "Specific Peel Stress (g/cm²)", "Peak peel force divided by exposed cross-section area (for layers ≥ 0.2 cm²). Normalizes out part size so suction cups, worn FEP, or viscous resin stand out immediately.",
      stressN ? `Max: ${Math.round(maxStress)} g/cm² on L${maxStressL} · avg ${Math.round(avgStress)} g/cm² across ${stressN} layers` : "Requires paired .peel.csv cross-section area data");
    if ($("tk-avgstress")) $("tk-avgstress").textContent = stressN ? `${Math.round(avgStress)} g/cm²` : "–";
    const anomEl = $("tk-anom");
    if (anomEl) {
      let nAlert = 0, nCrit = 0;
      for (const l of ls) {
        const hasSuc = l.suction === 2;
        const hasNoPeel = l.sepKind === "nopeel" && isSolidLayer(l);
        const hasWave = Number.isFinite(l.curveFlags) && (l.curveFlags & (2 | 4 | 8 | 16));
        if (hasSuc || hasNoPeel || (Number.isFinite(l.curveFlags) && (l.curveFlags & (2 | 4)))) { nAlert++; nCrit++; }
        else if (hasWave || l.waitEnd === "max") nAlert++;
      }
      if (!ls.length) { anomEl.textContent = "–"; anomEl.className = ""; }
      else if (nAlert === 0) { anomEl.textContent = "All clear"; anomEl.className = "ok"; }
      else { anomEl.textContent = `${nAlert} layer${nAlert === 1 ? "" : "s"}`; anomEl.className = nCrit ? "bad" : "warn"; }
    }

    const tsBox = $("teltsplit");
    const totSplit = cureSum + waitSplitSum + tiltSum;
    if (tsBox) {
      if (totSplit > 0.5) {
        const pC = (cureSum / totSplit) * 100, pW = (waitSplitSum / totSplit) * 100, pT = Math.max(0, 100 - pC - pW);
        const segs = [
          {cls: "ts-cure", pct: pC, s: cureSum, name: "Cure",
           tipT: `UV Cure — ${Math.round(pC)}% (${fmtS(cureSum)})`,
           tipD: "Total UV LED exposure time across these layers (bottom burn-in + normal layers, including any Manual Exposure or Resin Profile override)."},
          {cls: "ts-wait", pct: pW, s: waitSplitSum, name: "Dynamic Wait",
           tipT: `Dynamic Wait — ${Math.round(pW)}% (${fmtS(waitSplitSum)})`,
           tipD: "Time spent waiting after retract for resin squeeze-out and force sensor settling before UV exposure starts."},
          {cls: "ts-tilt", pct: pT, s: tiltSum, name: "Tilt & Peel",
           tipT: `Tilt & Peel Motion — ${Math.round(pT)}% (${fmtS(tiltSum)})`,
           tipD: "Mechanical vat release, FEP peel, Z-axis lift, and return travel time. Shortened by Dynamic Tilt and slowed when Dynamic Lift or Auto-Slow brakes."}
        ];
        tsBox.hidden = false;
        $("teltsbar").innerHTML = segs
          .filter(g => g.pct > 0)
          .map(g => `<span class="${g.cls}" style="width:${g.pct.toFixed(1)}%" data-tip-t="${esc(g.tipT)}" data-tip-d="${esc(g.tipD)}"></span>`)
          .join("");
        $("teltsleg").innerHTML = segs
          .map(g => `<span data-tip-t="${esc(g.tipT)}" data-tip-d="${esc(g.tipD)}"><i class="tel-tsdot ${g.cls}"></i>${g.name} <b>${Math.round(g.pct)}%</b> (${fmtS(g.s)})</span>`)
          .join("");
      } else {
        tsBox.hidden = true;
      }
    }
    return {avgCyc, maxPeak: maxL ? maxL.peakG : NaN, avgStress, durS: printDurationInfo(rs, ls).dur};
  }

  function updateViewportKpis() {
    if (!TEL.layers.length) return;
    const isZoomed = TEL.view[0] > TEL.full[0] + 0.01 || TEL.view[1] < TEL.full[1] - 0.01;
    if (!isZoomed) {
      renderKpiSubset(TEL.layers, TEL.rows, false);
      return;
    }
    const [vx0, vx1] = TEL.view;
    const sub = TEL.layers.filter(l => TEL.xmode === "layer"
      ? (l.layer + 1 >= vx0 && l.layer <= vx1)
      : (l.t1 >= vx0 && l.t0 <= vx1));
    renderKpiSubset(sub, TEL.rows, true);
  }

  function computeKpisAndAnoms(label) {
    const ls = TEL.layers, rs = TEL.rows;
    const peelMatched = ls.filter(l => TEL.peelMap.has(l.layer)).length;
    $("telst").textContent = label || (TEL.mode === "live" ? "Live Print Telemetry" : TEL.job);
    $("telmsub").textContent = (TEL.printer ? `${TEL.printer} · ` : "") + `${ls.length} layers · ${fmtNum(rs.length)} samples` +
      (peelMatched ? ` · ${peelMatched} peel_log layers paired` : TEL.hasPeel && !ls.length ? " · waiting for first layer…" : " · session CSV only (no .peel.csv)");
    const badge = $("telbadge");
    badge.hidden = false;
    badge.textContent = TEL.mode === "live" ? "LIVE" : TEL.hasPeel ? "FULL + PEEL" : "SESSION CSV";
    badge.className = "dlpill " + (TEL.mode === "live" ? "on" : "");

    TEL.kpis = renderKpiSubset(ls, rs, false);
    const scatPane = $("telscatpane");
    if (scatPane) {
      const hasScat = ls.some(l => Number.isFinite(l.cm2) && Number.isFinite(l.peakG));
      scatPane.hidden = !hasScat;
      if (!hasScat) {
        TEL.scatOn = false;
        scatPane.open = false;
      } else if (!scatPane.open && $("telscatsub")) {
        $("telscatsub").textContent = "Click to expand scatter plot";
      }
    }
    if (TEL.cmp) renderCompareBar();

    const det = detectDetachment(ls);
    TEL.detLayers = det.layers || [];
    TEL.detLayerSet = new Set(TEL.detLayers);
    TEL.detReasonMap = det.reasonMap || new Map();
    if (!det.detected) { TEL.detHlOn = false; TEL.detIdx = -1; }
    else if (TEL.detIdx >= TEL.detLayers.length) TEL.detIdx = 0;
    const detBox = $("teldetach");
    if (detBox) {
      if (det.detected) {
        const orig = (det.originLayer !== null && det.originLayer < det.first.layer)
          ? `, decline from ~L${det.originLayer}` : "";
        const summary = det.hits.map(h => esc(h.detail)).join(" · ");
        const curL = TEL.detIdx >= 0 ? TEL.detLayers[TEL.detIdx] : undefined;
        const posTxt = curL !== undefined
          ? `L${curL} (${TEL.detIdx + 1}/${TEL.detLayers.length})`
          : `${TEL.detLayers.length} layers`;
        const whyList = curL !== undefined ? (TEL.detReasonMap.get(curL) || []) : [];
        detBox.innerHTML =
          `<span><b>Possible Print Failure (confirmed L${det.first.layer}${orig}):</b> ${summary}</span>` +
          `<span class="tel-det-btns">` +
            `<button type="button" class="btn sm${TEL.detHlOn ? " danger" : ""}" data-det="hl" data-tip-t="Highlight Problem Layers" data-tip-d="Highlights all ${TEL.detLayers.length} flagged detachment layers in red across both charts and the minimap. While active, ← / → keys step through flagged layers.">Highlight (${TEL.detLayers.length})</button>` +
            `<button type="button" class="btn sm" data-det="prev" data-tip-t="Previous Flagged Layer" data-tip-d="Step to previous flagged layer (← while highlighted)">◀</button>` +
            `<span class="tel-det-pos" id="teldetpos">${posTxt}</span>` +
            `<button type="button" class="btn sm" data-det="next" data-tip-t="Next Flagged Layer" data-tip-d="Step to next flagged layer (→ while highlighted)">▶</button>` +
          `</span>` +
          `<div class="tel-det-why" id="teldetwhy"${whyList.length ? "" : " hidden"}>${whyList.length ? `<b>L${curL}:</b> ${esc(whyList.join(" · "))}` : ""}</div>`;
        detBox.classList.toggle("on", TEL.detHlOn);
        detBox.hidden = false;
      } else {
        detBox.classList.remove("on");
        detBox.hidden = true;
        detBox.innerHTML = "";
      }
    }

    // Build clickable anomaly pills
    const anoms = [];
    if (det.detected) {
      const fl = TEL.layerMap.get(det.first.layer);
      anoms.push({kind: "bad", label: `Failed Print Alert (L${det.first.layer})`, layer: det.first.layer, t: fl ? fl.t0 : 0, tip: det.first.detail});
    }
    const modelPeaks = ls.filter(l => !l.isBase && Number.isFinite(l.peakG));
    const peakPool = modelPeaks.length ? modelPeaks : ls.filter(l => Number.isFinite(l.peakG));
    const topPeaks = peakPool.sort((a, b) => b.peakG - a.peakG).slice(0, 3);
    for (const l of topPeaks) anoms.push({kind: "bad", label: `Peak L${l.layer}: ${l.peakG.toFixed(0)} g`, layer: l.layer, t: l.t0, tip: "Highest normal-layer peel force peak (excluding burn-in base layers) — click to zoom directly to this layer"});
    const maxWs = ls.filter(l => l.waitEnd === "max");
    if (maxWs.length) anoms.push({kind: "warn", label: `Max Wait ×${maxWs.length} (L${maxWs[0].layer})`, list: maxWs, idx: 0, layer: maxWs[0].layer, t: maxWs[0].t0, tip: "Layers where Dynamic Wait hit the maximum wait ceiling — click repeatedly to cycle through them"});
    const noPs = ls.filter(l => l.flags.includes("nopeel"));
    if (noPs.length) anoms.push({kind: "pu", label: `No-Peel Alert ×${noPs.length} (L${noPs[0].layer})`, list: noPs, idx: 0, layer: noPs[0].layer, t: noPs[0].t0, tip: "Solid cross-section (>= 1.5 cm² and max island >= 1.2 cm²) with no peel force above floor — check plate adhesion or supports"});
    const sucs = ls.filter(l => l.flags.includes("suction"));
    if (sucs.length) anoms.push({kind: "bad", label: `Suction Cup ×${sucs.length} (L${sucs[0].layer})`, list: sucs, idx: 0, layer: sucs[0].layer, t: sucs[0].t0, tip: "Enclosed cavity confirmed by elevated peel stress or hydraulic squish — check drain holes or enable Suction Cup Protection"});
    const slows = ls.filter(l => l.flags.includes("slowing"));
    if (slows.length) anoms.push({kind: "lo", label: `Slowing ↓ ×${slows.length} (L${slows[0].layer})`, list: slows, idx: 0, layer: slows[0].layer, t: slows[0].t0, tip: "Layers where Dynamic Lift or Auto-Slow actively reduced vat release speed — click repeatedly to cycle"});
    TEL.anoms = anoms;

    const abox = $("telanoms");
    if (!anoms.length) { abox.hidden = true; return; }
    abox.hidden = false;
    abox.innerHTML = `<span class="label">Jump to event:</span>` + anoms.map((a, i) =>
      `<button type="button" class="tel-apill ${a.kind}" data-ai="${i}" data-tip-t="${esc(a.label)}" data-tip-d="${esc(a.tip)}">${esc(a.label)}</button>`
    ).join("");
  }

  // ---------- Series Availability & Legends ----------
  function seriesHasData(s) {
    if (s.id === "tank") return TEL.hasHeat;
    if (s.id === "heater") return TEL.hasHeatOn;
    if (s.id === "maxisl" || s.id === "islcnt") return TEL.hasIslands;
    if (s.id === "cavity") return TEL.hasCavities;
    if (s.id === "squish") return TEL.hasSquish;
    if (s.id === "visc") return !!TEL.hasVisc;
    if (s.id === "area" || s.id === "zones" || s.id === "chord" || s.id === "stress" ||
        s.id === "spstop" || s.id === "spgate" || s.id === "fepstr" || s.id === "spmarg" || s.id === "asds") return TEL.hasPeel;
    return true;
  }

  function buildLegends() {
    const LV_W = {g: "9ch", stress: "11ch", spd: "8.5ch", cm2: "7.5ch", mm: "7ch", s: "6ch", deg: "6ch", temp: "6ch", heater: "6ch", pct: "6ch", fac: "5ch", visc: "6ch", cnt: "4ch"};
    for (const p of [1, 2]) {
      const host = $(p === 1 ? "telleg1" : "telleg2");
      let html = `<span class="tel-leg-t" id="tellegt${p}">Time: –</span>`;
      for (const s of SERIES) {
        if (s.p !== p) continue;
        const na = !seriesHasData(s);
        const w = LV_W[s.ag] || "6ch";
        html += `<button type="button" class="tel-lbtn${s.on ? "" : " off"}${na ? " na" : ""}" data-sid="${s.id}" data-tip-t="${esc(s.name)}" data-tip-d="${esc(s.tip)}" style="color:var(${s.c})">` +
                `<span class="tel-sw"></span><span>${esc(s.name)}:</span><span class="tel-lv" id="telv-${s.id}" style="width:${w}">–</span></button>`;
      }
      host.innerHTML = html;
    }
  }

  function isCurrentJob() {
    return !!(TEL.mode === "live" && L && L.job && L.job.active && L.job.csv === TEL.job);
  }

  function updateLegendReadout() {
    const hovered = TEL.hoverRow >= 0 && TEL.hoverRow < TEL.rows.length ? TEL.rows[TEL.hoverRow] : null;
    if (hovered) TEL.lastReadRow = TEL.hoverRow;
    const pinnedL = TEL.pinLayer !== null ? TEL.layerMap.get(TEL.pinLayer) : null;
    const fallback = !hovered && !pinnedL && TEL.rows.length
      ? (TEL.mode === "live"
          ? TEL.rows[TEL.rows.length - 1]
          : TEL.rows[Math.min(TEL.rows.length - 1, TEL.lastReadRow >= 0 ? TEL.lastReadRow : TEL.rows.length - 1)])
      : null;
    const r = hovered || fallback;
    // A layer refresh can replace the live tail with an older CSV sample.
    const current = !hovered && !pinnedL && isCurrentJob();
    const liveTemp = current ? vatTemperature() : NaN;
    const l = r && r.layer >= 0 ? TEL.layerMap.get(r.layer) : (pinnedL || (TEL.layers.length ? TEL.layers[TEL.layers.length - 1] : null));
    const tStr = r ? `Time: ${fmtClk(r.t)} · L${r.layer >= 0 ? r.layer : "–"}` : (l ? `Layer ${l.layer} · ${fmtClk(l.t0)}` : "Time: –");
    if ($("tellegt1")) $("tellegt1").textContent = tStr;
    if ($("tellegt2")) $("tellegt2").textContent = r ? `Phase: ${r.ph || "–"}` : (l ? `Cycle: ${l.cycS.toFixed(1)} s` : "Phase: –");
    for (const s of SERIES) {
      const el = $("telv-" + s.id);
      if (!el) continue;
      let v = r ? s.get(r, l) : (l ? s.get({t: l.t0, g: l.peakG, dlPeak: l.dlPeak, waitS: l.waitS, expoUsed: l.expoUsed, zRet: l.zRet, relV1: l.relV1, relV2: l.relV2, retV1: l.retV1, sepDeg: l.sepDeg, dlF: l.dlF, tankC: l.tankC, heatOn: l.heatOn, cpu: l.cpu}, l) : NaN);
      if (s.id === "tank" && Number.isFinite(liveTemp)) v = liveTemp;
      if (current && s.id === "heater" && hasHeater(L.heat) && L.heat.on != null) v = num(L.heat.on);
      // Carry forward last known value for per-layer step metrics so in-progress/brief layers never blank to "–"
      // (skip gap-sensitive derived metrics like stress/squish/ppeak so NaN layers never display stale raft values)
      const noHoldStep = s.id === "ppeak" || s.id === "stress" || s.id === "squish" || s.id === "fepstr" || s.id === "spmarg";
      if (!Number.isFinite(v) && s.kind === "step" && !noHoldStep && TEL.layers.length) {
        const refL = l ? l.layer : (r && r.layer >= 0 ? r.layer : TEL.layers[TEL.layers.length - 1].layer);
        for (let k = TEL.layers.length - 1; k >= 0; k--) {
          const pl = TEL.layers[k];
          if (pl.layer > refL) continue;
          const pv = s.get(TEL.rows[pl.i0] || {}, pl);
          if (Number.isFinite(pv)) { v = pv; break; }
        }
      }
      if (!Number.isFinite(v) && (s.id === "stress" || s.id === "squish") && l && Number.isFinite(l.cm2) && l.cm2 < 0.2) {
        el.textContent = "<0.2cm²";
      } else {
        el.textContent = fmtVal(s, v);
      }
    }
  }

  // ---------- Canvas Drawing Engine ----------
  function setupCanvas(cv) {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const r = cv.getBoundingClientRect();
    const w = Math.max(200, Math.round(r.width)), h = Math.max(40, Math.round(r.height));
    if (cv.width !== Math.round(w * dpr) || cv.height !== Math.round(h * dpr)) {
      cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr);
    }
    const ctx = cv.getContext("2d");
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    return {ctx, w, h};
  }

  function rowX(r) {
    if (TEL.xmode === "layer") {
      if (r.layer < 0) return TEL.full[0];
      const l = TEL.layerMap.get(r.layer);
      if (!l || l.t1 <= l.t0) return r.layer;
      return r.layer + Math.max(0, Math.min(0.99, (r.t - l.t0) / (l.t1 - l.t0)));
    }
    return r.t;
  }

  function findRowRange(x0, x1) {
    const rs = TEL.rows;
    if (!rs.length) return [0, -1];
    let lo = 0, hi = rs.length - 1;
    while (lo < hi) { const m = (lo + hi) >> 1; if (rowX(rs[m]) < x0) lo = m + 1; else hi = m; }
    const i0 = Math.max(0, lo - 1);
    lo = i0; hi = rs.length - 1;
    while (lo < hi) { const m = (lo + hi + 1) >> 1; if (rowX(rs[m]) > x1) hi = m - 1; else lo = m; }
    const i1 = Math.min(rs.length - 1, hi + 1);
    return [i0, i1];
  }

  function drawPane(paneNum, opts) {
    const cv = opts ? opts.cv : $(paneNum === 1 ? "telc1" : "telc2");
    if (!cv || (!opts && cv.offsetParent === null)) return;
    let ctx, w, h;
    if (opts) {
      const dpr = opts.dpr || 2;
      w = opts.w; h = opts.h;
      cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr);
      ctx = cv.getContext("2d");
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    } else {
      ({ctx, w, h} = setupCanvas(cv));
    }
    const bg = cssVar("--canvas-bg"), gridC = cssVar("--grid"), axisC = cssVar("--axis"),
          axis2C = cssVar("--axis2"), inkC = cssVar("--ink"), mutedC = cssVar("--muted"),
          amberC = cssVar("--ambertxt"), areaTint = cssVar("--area-tint"), warnTint = cssVar("--warn-tint");

    ctx.fillStyle = bg;
    ctx.fillRect(0, 0, w, h);

    if (!TEL.rows.length) {
      ctx.fillStyle = mutedC;
      ctx.font = "13px " + cssVar("--font-sans");
      ctx.textAlign = "center";
      ctx.fillText("Load a print log or switch to Live mode to inspect full telemetry", w / 2, h / 2);
      return;
    }

    const active = SERIES.filter(s => s.p === paneNum && s.on && seriesHasData(s));
    // Group active series into distinct Y-axes (up to 2 left + 2 right)
    const groups = [];
    const gMap = new Map();
    for (const s of active) {
      let g = gMap.get(s.ag);
      if (!g) {
        g = {ag: s.ag, u: s.u, color: cssVar(s.c), series: [], mn: Infinity, mx: -Infinity};
        gMap.set(s.ag, g);
        groups.push(g);
      }
      g.series.push(s);
    }

    const narrow = w < 480;
    const axW = narrow ? 38 : 48;
    const maxAxes = narrow ? 2 : 4;
    const hlAxisAg = !opts && TEL.hoverAxis && TEL.hoverAxis.pane === paneNum ? TEL.hoverAxis.ag : null;
    const hlSeries = !opts && TEL.hoverSeries ? active.find(s => s.id === TEL.hoverSeries) : null;
    const visGroups = groups.slice(0, maxAxes);
    if (narrow && (hlSeries || hlAxisAg) && groups.length > 2) {
      const targetAg = hlSeries ? hlSeries.ag : hlAxisAg;
      const hi = groups.findIndex(g => g.ag === targetAg);
      if (hi >= 2) visGroups[1] = groups[hi];
    }
    const leftN = Math.min(narrow ? 1 : 2, visGroups.length > 0 ? Math.ceil(visGroups.length / 2) : 1);
    const rightN = Math.min(narrow ? 1 : 2, Math.max(0, visGroups.length - leftN));
    const padL = (narrow ? 4 : 10) + leftN * axW, padR = (narrow ? (rightN ? 4 : 10) : 10) + rightN * axW, padT = 24, padB = 26;
    const pw = Math.max(60, w - padL - padR), ph = Math.max(40, h - padT - padB);
    const [vx0, vx1] = TEL.view, vSpan = Math.max(1e-6, vx1 - vx0);
    const x2px = x => padL + ((x - vx0) / vSpan) * pw;

    const [i0, i1] = findRowRange(vx0, vx1);
    const rs = TEL.rows;
    const sansFont = cssVar("--font-sans"), cardC = cssVar("--card"),
          cGreen = cssVar("--cgreen"), cBlue = cssVar("--cblue"),
          cOrange = cssVar("--orange"), cWarn = cssVar("--warn"), cYline = cssVar("--yline");

    // Optional high-res (~40 Hz) RAM samples from shared live.json readings[] for recent <=6 min in Live Time mode
    let hrSamples = null, hrStartT = Infinity;
    if (TEL.mode === "live" && TEL.xmode === "time" && TEL.liveT0 > 0 &&
        vSpan <= 360 && L && L.ref && typeof L.ref.raw === "number" && readings.length > 1) {
      const refRaw = L.ref.raw, kVal = L.k || 100;
      const pts = [];
      for (let i = 0; i < readings.length; i++) {
        const x = readings[i];
        if (x[5] !== TEL.job) continue;
        const t = x[1] - TEL.liveT0;
        if (t < vx0 - 2 || t > vx1 + 2) continue;
        const gv = (x[2] - refRaw) / kVal;
        if (!Number.isFinite(gv)) continue;
        pts.push({
          t, g: gv,
          ph: x[3] || "",
          layer: sessionLayerNumber(x[4])
        });
      }
      if (pts.length >= 2) { hrSamples = pts; hrStartT = pts[0].t; }
    }

    const plotR = {x: padL, y: padT, w: pw, h: ph};
    // 1. Optional stage background shading + dotted transitions + stage labels (shared SGChartFx)
    if ($("telstg").checked && (i1 - i0) < 3200) {
      const segs = []; // [stIdx, x0, x1]
      let prevX = null;
      const pushStage = (ph, px) => {
        const st = SGChartFx.STAGE_OF[ph] ?? -1;
        const xa = prevX !== null ? (prevX + px) / 2 : px;
        const last = segs.length ? segs[segs.length - 1] : null;
        if (last && last[0] === st) last[2] = px;
        else { if (last) last[2] = xa; segs.push([st, xa, px]); }
        prevX = px;
      };
      for (let i = i0; i <= i1; i++) {
        const r = rs[i];
        if (hrSamples && r.t >= hrStartT) break;
        pushStage(r.ph, x2px(rowX(r)));
      }
      if (hrSamples) {
        for (let i = 0; i < hrSamples.length; i++) pushStage(hrSamples[i].ph, x2px(hrSamples[i].t));
      }
      SGChartFx.drawStages(ctx, plotR, segs, SGChartFx.STAGES.map(s => cssVar("--" + s[1])), cYline, sansFont, bg);
    }

    // 2. Subtle dashed horizontal grid lines
    ctx.save();
    ctx.strokeStyle = gridC;
    ctx.lineWidth = 1;
    ctx.setLineDash([2, 4]);
    for (let k = 0; k <= 4; k++) {
      const y = Math.round(padT + (ph * k) / 4) + 0.5;
      ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + pw, y); ctx.stroke();
    }
    ctx.restore();

    // 3. Compute Y min/max per axis group inside visible window
    const envOn = $("telenv").checked;
    const showMarkers = paneNum === 1 && $("telmm").checked && active.some(s => s.kind === "force");
    const peelMarkers = [];
    if (showMarkers) {
      for (const l of TEL.layers) {
        const x = TEL.xmode === "layer" ? l.layer : l.peakT;
        if (Number.isFinite(l.peakG) && x >= vx0 && x <= vx1) peelMarkers.push({x, g: -l.peakG});
      }
    }
    const dlLim = paneNum === 1 && TEL.mode === "live" && (typeof CDL_ON === "undefined" || CDL_ON) &&
                  L && L.dl && L.dl.lim > 0 ? L.dl.lim : 0;
    let showDlLine = false;
    for (const g of groups) {
      let normMn = Infinity, normMx = -Infinity;
      for (const s of g.series) {
        if (s.kind === "force") {
          for (let i = i0; i <= i1; i++) {
            const r = rs[i];
            if (hrSamples && r.t >= hrStartT) break;
            const lo = envOn ? r.gmin : r.g, hi = envOn ? r.gmax : r.g;
            if (Number.isFinite(lo) && lo < g.mn) g.mn = lo;
            if (Number.isFinite(hi) && hi > g.mx) g.mx = hi;
          }
          if (hrSamples) {
            for (let k = 0; k < hrSamples.length; k++) {
              const gv = hrSamples[k].g;
              if (gv < g.mn) g.mn = gv;
              if (gv > g.mx) g.mx = gv;
            }
          }
        } else if (s.kind === "step") {
          // For Peel/Squish Stress, auto-scale to normal layers (L > 20, non-base) when present so
          // near-bed raft/support squeeze spikes (e.g. 30,000 g/cm² at L15) don't crush the entire chart.
          for (const l of TEL.layers) {
            const lx = TEL.xmode === "layer" ? l.layer : l.t0;
            const lx1 = TEL.xmode === "layer" ? l.layer + 1 : l.t1;
            if (lx1 < vx0 || lx > vx1) continue;
            const v = s.get(rs[l.i0] || {}, l);
            if (!Number.isFinite(v)) continue;
            if (v < g.mn) g.mn = v;
            if (v > g.mx) g.mx = v;
            if (g.ag === "stress" && l.layer > 20 && !l.isBase) {
              if (v < normMn) normMn = v;
              if (v > normMx) normMx = v;
            }
          }
          if (TEL.cmp && TEL.xmode === "layer") {
            for (const l of TEL.cmp.layers) {
              if (l.layer + 1 < vx0 || l.layer > vx1) continue;
              const v = s.get(TEL.cmp.rows[l.i0] || {}, l);
              if (!Number.isFinite(v)) continue;
              if (v < g.mn) g.mn = v;
              if (v > g.mx) g.mx = v;
              if (g.ag === "stress" && l.layer > 20 && !l.isBase) {
                if (v < normMn) normMn = v;
                if (v > normMx) normMx = v;
              }
            }
          }
        } else {
          for (let i = i0; i <= i1; i++) {
            const r = rs[i], l = r.layer >= 0 ? TEL.layerMap.get(r.layer) : null;
            const v = s.get(r, l);
            if (Number.isFinite(v)) { if (v < g.mn) g.mn = v; if (v > g.mx) g.mx = v; }
          }
        }
      }
      if (g.ag === "stress" && Number.isFinite(normMx) && normMx > 0) {
        g.mn = Math.min(0, normMn);
        g.mx = normMx;
      }
      if (g.ag === "g") {
        for (const peak of peelMarkers) {
          g.mn = Math.min(g.mn, peak.g);
          g.mx = Math.max(g.mx, peak.g);
        }
      }
      if (!Number.isFinite(g.mn) || !Number.isFinite(g.mx)) { g.empty = true; g.mn = 0; g.mx = 1; }
      else {
        g.empty = false;
        if (g.ag === "heater") { g.mn = -0.1; g.mx = 1.1; continue; }
        if (g.ag === "g" && dlLim > 0 && (-g.mn >= dlLim * 0.25 || g.mx >= dlLim * 0.4)) {
          showDlLine = true;
          if (g.mn > -dlLim * 1.08) g.mn = -dlLim * 1.08;
        }
        if (g.ag !== "g" && g.ag !== "temp" && g.mn > 0) g.mn = 0;
        const pad = (g.mx - g.mn) * 0.08 || Math.abs(g.mx) * 0.1 || 1;
        g.mx += pad;
        if (g.ag === "g" || g.ag === "temp") g.mn -= pad;
      }
    }

    // 4. Draw series inside clipped plot area
    ctx.save();
    ctx.beginPath(); ctx.rect(padL, padT, pw, ph); ctx.clip();

    const y2px = (g, v) => padT + ph - ((v - g.mn) / Math.max(1e-9, g.mx - g.mn)) * ph;

    // Zero line for grams if visible
    const gGrp = gMap.get("g");
    if (gGrp && gGrp.mn < 0 && gGrp.mx > 0) {
      const y0 = Math.round(y2px(gGrp, 0)) + 0.5;
      ctx.strokeStyle = axisC;
      ctx.setLineDash([4, 4]);
      ctx.beginPath(); ctx.moveTo(padL, y0); ctx.lineTo(padL + pw, y0); ctx.stroke();
      ctx.setLineDash([]);
    }

    // Dynamic Lift limit + 75-100% steady deadband (shared SGChartFx)
    if (showDlLine && gGrp && !gGrp.empty) {
      SGChartFx.drawDlLimit(ctx, plotR, y2px(gGrp, -dlLim), y2px(gGrp, -dlLim * 0.75), dlLim, cWarn, cssVar("--font-mono"), bg);
    }

    const ordered = hlSeries ? [...active.filter(s => s !== hlSeries), hlSeries] : active;
    for (const s of ordered) {
      const g = gMap.get(s.ag);
      const col = cssVar(s.c);
      const isHl = hlSeries ? hlSeries === s : (hlAxisAg && s.ag === hlAxisAg);
      const dim = !!(hlSeries ? !isHl : (hlAxisAg && !isHl));
      ctx.save();
      if (dim) ctx.globalAlpha = 0.25;
      else if (isHl) { ctx.shadowColor = col; ctx.shadowBlur = 10; }
      if (s.kind === "force") {
        // Determine CSV end (before hrStartT when high-res RAM samples active)
        let csvEnd = i1;
        if (hrSamples) {
          for (let i = i0; i <= i1; i++) {
            if (rs[i].t >= hrStartT) { csvEnd = i - 1; break; }
          }
        }
        // When zoomed in, replace coarse 0.5 s lift & wait rows with paired high-res waveforms from .peel.csv
        let waveSkip = null, waveByStart = null;
        if (csvEnd >= i0 && (csvEnd - i0) <= pw && TEL.layerMap && TEL.layerMap.size) {
          for (let i = i0; i <= csvEnd; i++) {
            const r = rs[i];
            if (!Number.isFinite(r.layer)) continue;
            if (r.ph === "lift") {
              const prevR = i > 0 ? rs[i - 1] : null;
              const gBase = (prevR && Number.isFinite(prevR.g) && prevR.ph !== "lift") ? prevR.g : 0;
              let j1 = i;
              while (j1 + 1 <= csvEnd && rs[j1 + 1].ph === "lift" && rs[j1 + 1].layer === r.layer &&
                     (!Number.isFinite(rs[j1 + 1].g) || rs[j1 + 1].g <= gBase + 50)) j1++;
              const l = TEL.layerMap.get(r.layer);
              const bins = l && l.curveBins && l.curveBins.length >= 4 ? l.curveBins : null;
              if (bins) {
                const usePrev = prevR && (r.t - prevR.t) <= 1.2;
                const nextR = j1 + 1 < rs.length ? rs[j1 + 1] : null;
                const useNext = nextR && (nextR.t - rs[j1].t) <= 1.2;
                const xA = usePrev ? rowX(prevR) : rowX(r);
                const xB = useNext ? rowX(nextR) : rowX(rs[j1]);
                const tA = usePrev ? prevR.t : r.t;
                const tB = useNext ? nextR.t : rs[j1].t;
                if (x2px(xB) - x2px(xA) >= 14) {
                  if (!waveSkip) { waveSkip = new Uint8Array(csvEnd - i0 + 1); waveByStart = new Map(); }
                  for (let j = i; j <= j1; j++) waveSkip[j - i0] = 1;
                  waveByStart.set(i, {j1, xA, xB, tA, tB, gBase, bins, sign: -1});
                }
              }
              i = j1;
            } else if (r.ph === "wait") {
              let j1 = i;
              while (j1 + 1 <= csvEnd && rs[j1 + 1].ph === "wait" && rs[j1 + 1].layer === r.layer) j1++;
              const l = TEL.layerMap.get(r.layer);
              const wbins = l && l.waitBins && l.waitBins.length >= 3 ? l.waitBins : null;
              if (wbins) {
                const prevR = i > 0 ? rs[i - 1] : null;
                const nextR = j1 + 1 < rs.length ? rs[j1 + 1] : null;
                const usePrev = prevR && (r.t - prevR.t) <= 1.2 && prevR.ph !== "lift";
                const useNext = nextR && (nextR.t - rs[j1].t) <= 1.2;
                const gBase = (nextR && (nextR.ph === "exposure" || nextR.ph === "rest") && Number.isFinite(nextR.g))
                  ? nextR.g : (Number.isFinite(rs[j1].g) ? rs[j1].g : 0);
                const tA = usePrev ? prevR.t : Math.max(0, r.t - 0.25);
                const xA = usePrev ? rowX(prevR) : (TEL.xmode === "time" ? tA : rowX(r));
                const wDur = wbins.length * 0.1;
                const tEndAll = useNext ? nextR.t : rs[j1].t;
                let jEnd = j1, tB = tEndAll, xB = useNext ? rowX(nextR) : rowX(rs[j1]);
                if ((tEndAll - tA) > wDur + 0.45) {
                  tB = tA + wDur;
                  jEnd = i;
                  while (jEnd + 1 <= j1 && rs[jEnd + 1].t <= tB + 0.08) jEnd++;
                  const tailR = jEnd + 1 <= j1 ? rs[jEnd + 1] : nextR;
                  if (tailR && tB > tailR.t - 0.02) tB = Math.max(tA + 0.1, tailR.t - 0.02);
                  xB = TEL.xmode === "layer"
                    ? (l && l.t1 > l.t0 ? r.layer + Math.max(0, Math.min(0.99, (tB - l.t0) / (l.t1 - l.t0))) : rowX(rs[jEnd]))
                    : tB;
                }
                let bins = wbins;
                if (usePrev && Number.isFinite(prevR.g) && prevR.g > gBase + 40) {
                  let k0 = 0;
                  while (k0 < 2 && k0 + 2 < wbins.length && (gBase + wbins[k0]) < prevR.g && wbins[k0 + 1] > wbins[k0]) k0++;
                  if (k0 > 0) bins = wbins.slice(k0);
                }
                if (x2px(xB) - x2px(xA) >= 10) {
                  if (!waveSkip) { waveSkip = new Uint8Array(csvEnd - i0 + 1); waveByStart = new Map(); }
                  for (let j = i; j <= jEnd; j++) waveSkip[j - i0] = 1;
                  waveByStart.set(i, {j1: jEnd, xA, xB, tA, tB, gBase, bins, sign: 1});
                }
              }
              i = j1;
            }
          }
        }
        // Bucket per pixel column (mean + true 40Hz min/max) for CSV history
        const nB = Math.ceil(pw);
        const bMin = new Float64Array(nB), bMax = new Float64Array(nB), bSum = new Float64Array(nB);
        const bCnt = new Uint32Array(nB), bGCnt = new Uint32Array(nB);
        bMin.fill(Infinity); bMax.fill(-Infinity);
        for (let i = i0; i <= csvEnd; i++) {
          if (waveSkip && waveSkip[i - i0]) continue;
          const r = rs[i];
          const px = Math.floor(((rowX(r) - vx0) / vSpan) * pw);
          if (px < 0 || px >= nB) continue;
          const lo = envOn ? r.gmin : r.g, hi = envOn ? r.gmax : r.g;
          if (Number.isFinite(lo) && lo < bMin[px]) bMin[px] = lo;
          if (Number.isFinite(hi) && hi > bMax[px]) bMax[px] = hi;
          if (Number.isFinite(r.g)) { bSum[px] += r.g; bGCnt[px]++; }
          bCnt[px]++;
        }
        // Min-max vertical bars (uniform 40Hz envelope for 0.5s CSV region)
        if (envOn && csvEnd >= i0) {
          ctx.save();
          ctx.strokeStyle = col;
          ctx.shadowBlur = 0;
          ctx.globalAlpha = dim ? 0.16 : isHl ? 0.9 : 0.72;
          ctx.lineWidth = isHl ? 1.5 : 1;
          ctx.beginPath();
          for (let b = 0; b < nB; b++) {
            if (!bCnt[b]) continue;
            const x = padL + b + 0.5;
            const yHi = y2px(g, bMax[b]), yLo = y2px(g, bMin[b]);
            ctx.moveTo(x, yHi); ctx.lineTo(x, Math.max(yHi + 1, yLo));
          }
          ctx.stroke();
          ctx.restore();
        }
        // Build continuous runs (splitting on >3s gaps in time mode) for dual-color gradient fill + crisp 2px curve
        const runs = [[]];
        let prevT = null;
        const pushPt = (x, y, tVal) => {
          if (TEL.xmode === "time" && prevT !== null && tVal !== null && (tVal - prevT) > 3) runs.push([]);
          runs[runs.length - 1].push([x, y]);
          prevT = tVal;
        };
        if (csvEnd >= i0) {
          if ((csvEnd - i0) <= pw) {
            for (let i = i0; i <= csvEnd; i++) {
              const ws = waveByStart ? waveByStart.get(i) : null;
              if (ws) {
                const bn = ws.bins.length;
                for (let k = 0; k < bn; k++) {
                  const frac = (k + 0.5) / bn;
                  const gx = ws.xA + frac * (ws.xB - ws.xA);
                  const gt = ws.tA + frac * (ws.tB - ws.tA);
                  pushPt(x2px(gx), y2px(g, ws.gBase + (ws.sign || -1) * ws.bins[k]), gt);
                }
                i = ws.j1;
                continue;
              }
              const r = rs[i];
              if (!Number.isFinite(r.g)) continue;
              pushPt(x2px(rowX(r)), y2px(g, r.g), r.t);
            }
          } else {
            for (let b = 0; b < nB; b++) {
              if (!bGCnt[b]) continue;
              pushPt(padL + b + 0.5, y2px(g, bSum[b] / bGCnt[b]), null);
            }
          }
        }
        if (hrSamples) {
          const hrN = hrSamples.length;
          const step = hrN > pw * 2.5 ? Math.max(1, Math.floor(hrN / (pw * 2))) : 1;
          for (let k = 0; k < hrN; k += step) {
            const p = hrSamples[k];
            pushPt(x2px(p.t), y2px(g, p.g), p.t);
          }
        }
        // Dual-color gradient fill + crisp 2px force curve (shared SGChartFx)
        SGChartFx.drawForceCurve(ctx, plotR, runs, y2px(g, 0), {
          posCol: cGreen, negCol: cBlue, strokeCol: col, lineWidth: isHl ? 2.8 : 2,
          fill: typeof CFILL_ON === "undefined" || CFILL_ON
        });
      } else if (s.kind === "step") {
        const breakOnNaN = s.id === "ppeak" || s.id === "stress" || s.id === "squish" || s.id === "fepstr" || s.id === "spmarg";
        const clippedSegs = [];
        ctx.strokeStyle = col;
        ctx.lineWidth = isHl ? 2.8 : 1.6;
        ctx.beginPath();
        let started = false, holdVal = NaN;
        const endT = rs.length ? rs[rs.length - 1].t : 0;
        for (let li = 0; li < TEL.layers.length; li++) {
          const l = TEL.layers[li];
          const rawV = s.get(rs[l.i0] || {}, l);
          if (Number.isFinite(rawV)) holdVal = rawV;
          else if (breakOnNaN) { started = false; holdVal = NaN; continue; }
          if (!Number.isFinite(holdVal)) continue;
          const lx0 = TEL.xmode === "layer" ? l.layer : l.t0;
          const nextL = li + 1 < TEL.layers.length ? TEL.layers[li + 1] : null;
          const lx1 = TEL.xmode === "layer" ? l.layer + 1 : (nextL ? nextL.t0 : Math.max(l.t1, endT));
          if (lx1 < vx0 || lx0 > vx1) continue;
          const xA = x2px(lx0), xB = x2px(lx1), y = y2px(g, holdVal);
          if (holdVal > g.mx) clippedSegs.push([Math.max(padL, xA), Math.min(padL + pw, xB)]);
          if (!started) { ctx.moveTo(xA, y); started = true; } else ctx.lineTo(xA, y);
          ctx.lineTo(xB, y);
        }
        ctx.stroke();
        if (clippedSegs.length) {
          ctx.save();
          ctx.strokeStyle = col;
          ctx.globalAlpha = dim ? 0.18 : 0.72;
          ctx.lineWidth = 2;
          ctx.setLineDash([4, 3]);
          ctx.beginPath();
          const yTop = Math.round(padT) + 2.5;
          for (const [xa, xb] of clippedSegs) {
            if (xb > xa) { ctx.moveTo(xa, yTop); ctx.lineTo(xb, yTop); }
          }
          ctx.stroke();
          ctx.restore();
        }
        if (TEL.cmp && TEL.xmode === "layer" && TEL.cmp.layers.length) {
          ctx.save();
          ctx.strokeStyle = col;
          ctx.globalAlpha = dim ? 0.12 : 0.55;
          ctx.lineWidth = isHl ? 2.2 : 1.4;
          ctx.setLineDash([5, 4]);
          ctx.beginPath();
          let cStarted = false, cHold = NaN;
          for (let li = 0; li < TEL.cmp.layers.length; li++) {
            const cl = TEL.cmp.layers[li];
            const rawV = s.get(TEL.cmp.rows[cl.i0] || {}, cl);
            if (Number.isFinite(rawV)) cHold = rawV;
            else if (breakOnNaN) { cStarted = false; cHold = NaN; continue; }
            if (!Number.isFinite(cHold)) continue;
            if (cl.layer + 1 < vx0 || cl.layer > vx1) continue;
            const xA = x2px(cl.layer), xB = x2px(cl.layer + 1), y = y2px(g, cHold);
            if (!cStarted) { ctx.moveTo(xA, y); cStarted = true; } else ctx.lineTo(xA, y);
            ctx.lineTo(xB, y);
          }
          ctx.stroke();
          ctx.restore();
        }
      } else {
        ctx.strokeStyle = col;
        ctx.lineWidth = isHl ? 2.8 : 1.5;
        ctx.beginPath();
        const binary = s.id === "heater";
        const step = binary ? 1 : Math.max(1, Math.floor((i1 - i0) / pw));
        let started = false, prevY;
        for (let i = i0; i <= i1; i += step) {
          const r = rs[i], l = r.layer >= 0 ? TEL.layerMap.get(r.layer) : null;
          const v = s.get(r, l);
          if (!Number.isFinite(v)) { if (binary) started = false; continue; }
          const x = x2px(rowX(r)), y = y2px(g, v);
          if (!started) { ctx.moveTo(x, y); started = true; }
          else {
            if (binary && prevY === y && i < i1 && rs[i + 1].heatOn === v) continue;
            if (binary) ctx.lineTo(x, prevY);
            ctx.lineTo(x, y);
          }
          prevY = y;
        }
        ctx.stroke();
      }
      ctx.restore();
    }

    // 4b. Layer boundary rounded pills (L1, L2, ...) near bottom of plot area in Time mode (shared SGChartFx)
    if (TEL.xmode === "time" && TEL.layers.length) {
      const bounds = [];
      for (let li = 0; li < TEL.layers.length; li++) {
        const l = TEL.layers[li];
        if (l.t0 >= vx0 && l.t0 <= vx1) bounds.push([x2px(l.t0), l.layer]);
      }
      SGChartFx.drawLayerBounds(ctx, plotR, bounds, axis2C, mutedC, cssVar("--font-mono"), bg);
    }

    // 4c. Per-layer peel peaks are independent of the displayed force samples.
    if (showMarkers && !gGrp.empty) {
      const items = peelMarkers.map(p => ({xMn: x2px(p.x), yMn: y2px(gGrp, p.g)}));
      if (TEL.xmode === "time") {
        const visibleLayers = TEL.layers.filter(l => l.t1 >= vx0 && l.t0 <= vx1);
        if (visibleLayers.length <= 40) {
          for (const l of visibleLayers) {
            if (Number.isFinite(l.gMax) && l.gMaxT >= vx0 && l.gMaxT <= vx1 &&
                l.gMax >= gGrp.mn && l.gMax <= gGrp.mx && l.gMax - l.gMin >= 2) {
              items.push({xMx: x2px(l.gMaxT), yMx: y2px(gGrp, l.gMax)});
            }
          }
        }
      }
      SGChartFx.drawExtrema(ctx, plotR, items, cOrange, cBlue, bg);
    }
    if (showMarkers && !gGrp.empty && TEL.xmode === "time" && (i1 - i0) < 3200) {
      const dots = [];
      let prevPh = "";
      const checkSettle = (t, gv, ph, layer) => {
        if ((prevPh === "wait" || prevPh === "layer") && (ph === "exposure" || ph === "expose") && Number.isFinite(gv)) {
          const lRec = layer >= 0 ? TEL.layerMap.get(layer) : null;
          dots.push([x2px(t), y2px(gGrp, gv), lRec && Number.isFinite(lRec.waitS) ? lRec.waitS : NaN]);
        }
        if (ph) prevPh = ph;
      };
      for (let i = i0; i <= i1; i++) {
        const r = rs[i];
        if (hrSamples && r.t >= hrStartT) break;
        checkSettle(r.t, r.g, r.ph, r.layer);
      }
      if (hrSamples) {
        for (let i = 0; i < hrSamples.length; i++) {
          const p = hrSamples[i];
          checkSettle(p.t, p.g, p.ph, p.layer);
        }
      }
      SGChartFx.drawSettleDots(ctx, plotR, dots, cGreen, bg, vSpan <= 45, cssVar("--font-mono"));

    }

    // 5. Anomaly top ticks (distinct color per type: Purple=No-Peel, Amber=Max Wait, Blue=Slowing ↓)
    const anomColor = flags =>
      flags.includes("nopeel") ? cssVar("--pu")
      : flags.includes("max_wait") ? cssVar("--warn")
      : cssVar("--cblue");
    if ($("telanomon").checked) {
      for (const l of TEL.layers) {
        if (!l.flags.length) continue;
        const lx = TEL.xmode === "layer" ? l.layer : l.t0;
        if (lx < vx0 || lx > vx1) continue;
        const px = x2px(lx);
        ctx.fillStyle = anomColor(l.flags);
        ctx.fillRect(px - 1.5, padT, 3, 6);
      }
    }

    // 5b. Red highlight bands for flagged detachment layers (when Highlight toggle is active)
    if (TEL.detHlOn && TEL.detLayerSet.size) {
      const badCol = cssVar("--bad");
      ctx.save();
      for (const l of TEL.layers) {
        if (!TEL.detLayerSet.has(l.layer)) continue;
        const lx0 = TEL.xmode === "layer" ? l.layer : l.t0;
        const lx1 = TEL.xmode === "layer" ? l.layer + 1 : l.t1;
        if (lx1 < vx0 || lx0 > vx1) continue;
        const px0 = x2px(lx0), px1 = Math.max(px0 + 1.5, x2px(lx1));
        ctx.fillStyle = badCol;
        ctx.globalAlpha = 0.16;
        ctx.fillRect(px0, padT, px1 - px0, ph);
        ctx.globalAlpha = 0.85;
        ctx.fillRect(px0, padT, px1 - px0, 3);
      }
      ctx.restore();
    }

    // 6. Pinned layer highlight
    if (TEL.pinLayer !== null) {
      const pl = TEL.layerMap.get(TEL.pinLayer);
      if (pl) {
        const px0 = x2px(TEL.xmode === "layer" ? pl.layer : pl.t0);
        const px1 = Math.max(px0 + 2, x2px(TEL.xmode === "layer" ? pl.layer + 1 : pl.t1));
        ctx.fillStyle = warnTint;
        ctx.fillRect(px0, padT, px1 - px0, ph);
      }
    }

    // 7. Drag-to-zoom selection overlay
    if (TEL.drag && !TEL.drag.pan && Math.abs(TEL.drag.x1 - TEL.drag.x0) > 4) {
      const sx0 = Math.min(TEL.drag.x0, TEL.drag.x1), sx1 = Math.max(TEL.drag.x0, TEL.drag.x1);
      ctx.fillStyle = areaTint;
      ctx.fillRect(sx0, padT, sx1 - sx0, ph);
      ctx.strokeStyle = cssVar("--cblue");
      ctx.lineWidth = 1;
      ctx.strokeRect(sx0 + 0.5, padT + 0.5, sx1 - sx0, ph - 1);
    }

    // 8. Synchronized crosshair + glowing intersection dots + rounded anomaly & detachment popups
    const fontMono = cssVar("--font-mono");
    const fAx = SGChartFx.fontPx(-0.5);
    if (!opts && TEL.hoverX !== null && TEL.hoverX >= vx0 && TEL.hoverX <= vx1) {
      const cx = Math.round(x2px(TEL.hoverX)) + 0.5;
      ctx.strokeStyle = SGChartFx.rgba(axis2C, 0.62);
      ctx.setLineDash([3, 3]);
      ctx.lineWidth = 1;
      ctx.beginPath(); ctx.moveTo(cx, padT); ctx.lineTo(cx, padT + ph); ctx.stroke();
      ctx.setLineDash([]);

      // Glowing intersection dots on every visible series on this pane
      if (TEL.hoverRow >= 0 && rs[TEL.hoverRow]) {
        const hr = rs[TEL.hoverRow];
        const hlRec = hr.layer >= 0 ? TEL.layerMap.get(hr.layer) : null;
        let hrPt = null;
        if (hrSamples && TEL.hoverX >= hrStartT) {
          let bestD = Infinity;
          for (let k = 0; k < hrSamples.length; k++) {
            const d = Math.abs(hrSamples[k].t - TEL.hoverX);
            if (d < bestD) { bestD = d; hrPt = hrSamples[k]; }
          }
        }
        for (const s of active) {
          const g = gMap.get(s.ag);
          if (!g || g.empty) continue;
          const v = (s.kind === "force" && hrPt) ? hrPt.g : s.get(hr, hlRec);
          if (!Number.isFinite(v)) continue;
          const py = y2px(g, v);
          if (py >= padT - 4 && py <= padT + ph + 4) {
            SGChartFx.glowDot(ctx, cx, py, cssVar(s.c), 3.7, bg);
          }
        }
      }

      if (paneNum === 1 && $("telanomon").checked && TEL.hoverRow >= 0 && rs[TEL.hoverRow]) {
        const hl = TEL.layerMap.get(rs[TEL.hoverRow].layer);
        if (hl && hl.flags.length) {
          const names = {max_wait: "Max Wait", nopeel: "No-Peel (Check Adhesion)", slowing: "Slowing ↓ (DL / Auto-Slow)"};
          const lbl = `L${hl.layer} · ` + hl.flags.map(f => names[f] || f).join(" · ");
          const tagCol = anomColor(hl.flags);
          const estW = lbl.length * 6.5 + 16;
          const align = cx + 8 + estW > padL + pw - 4 ? "right" : "left";
          const tx = align === "right" ? Math.max(padL + 4 + estW, cx - 8) : Math.min(padL + pw - 4 - estW, cx + 8);
          SGChartFx.pill(ctx, tx, padT + 18, lbl, tagCol, SGChartFx.rgba(bg, 0.92), SGChartFx.rgba(tagCol, 0.55), align, sansFont, fAx);
        }
      }
      // Floating rounded glass popup for flagged detachment layers (shows exact detected signal(s))
      if (paneNum === TEL.hoverPane && TEL.hoverRow >= 0 && rs[TEL.hoverRow]) {
        const hlLayer = rs[TEL.hoverRow].layer;
        const detReasons = TEL.detReasonMap.get(hlLayer);
        if (detReasons && detReasons.length) {
          const hdr = `⚠ L${hlLayer} · Detachment signal`;
          const lines = detReasons;
          ctx.font = `600 ${fAx}px ${sansFont}`;
          let maxW = ctx.measureText(hdr).width;
          ctx.font = `400 ${fAx}px ${sansFont}`;
          for (const ln of lines) maxW = Math.max(maxW, ctx.measureText(ln).width);
          const boxW = Math.min(pw - 12, Math.ceil(maxW) + 20);
          const lineH = Math.round(fAx + 5), boxH = 26 + lines.length * lineH;
          let bx = cx + 14;
          if (bx + boxW > padL + pw - 4) bx = Math.max(padL + 4, cx - boxW - 14);
          const rawY = Number.isFinite(TEL.hoverY) ? TEL.hoverY - boxH / 2 : padT + 32;
          const by = Math.max(padT + 30, Math.min(padT + ph - boxH - 4, rawY));
          ctx.save();
          SGChartFx.rrect(ctx, bx, by, boxW, boxH, 9);
          ctx.fillStyle = SGChartFx.rgba(bg, 0.94);
          ctx.fill();
          ctx.strokeStyle = cssVar("--bad");
          ctx.lineWidth = 1.25;
          ctx.stroke();
          ctx.fillStyle = cssVar("--errtxt");
          ctx.font = `600 ${fAx}px ${sansFont}`;
          ctx.textAlign = "left";
          ctx.fillText(hdr, bx + 10, by + 16);
          ctx.fillStyle = inkC;
          ctx.font = `400 ${fAx}px ${sansFont}`;
          for (let k = 0; k < lines.length; k++) {
            ctx.fillText(lines[k], bx + 10, by + 33 + k * lineH);
          }
          ctx.restore();
        }
      }
    }
    ctx.restore();

    // 9. Draw Y axes (up to 2 left + 2 right, or 1+1 on narrow mobile; skip axes with no data yet)
    const axisBoxes = [];
    const axFont = narrow ? Math.max(9.5, fAx - 1) : fAx;
    const fmtAxVal = v => {
      if (narrow && Math.abs(v) >= 1000) return (v / 1000).toFixed(Math.abs(v) >= 10000 ? 0 : 1) + "k";
      return Math.abs(v) >= 100 ? v.toFixed(0) : Math.abs(v) >= 10 ? v.toFixed(1) : v.toFixed(2);
    };
    for (let gi = 0; gi < visGroups.length; gi++) {
      const g = visGroups[gi];
      if (g.empty) continue;
      const isRight = gi >= leftN;
      const slot = isRight ? gi - leftN : gi;
      const axX = isRight ? padL + pw + slot * axW : padL - slot * axW;
      const axHl = !!(hlSeries ? g.ag === hlSeries.ag : (hlAxisAg && g.ag === hlAxisAg));
      const axDim = !!(hlSeries ? !axHl : (hlAxisAg && !axHl));
      ctx.save();
      ctx.font = (axHl ? `bold ${axFont}px ` : `${axFont}px `) + fontMono;
      ctx.fillStyle = axHl && hlSeries ? cssVar(hlSeries.c) : g.color;
      if (axDim) ctx.globalAlpha = 0.35;
      ctx.textAlign = isRight ? "left" : "right";
      ctx.fillText(g.u || g.ag, isRight ? axX + 4 : axX - 4, padT - 10);
      if (g.ag === "heater") {
        for (const v of [0, 1]) ctx.fillText(v ? "ON" : "OFF", isRight ? axX + 4 : axX - 4, y2px(g, v) + 3);
      } else for (let k = 0; k <= 4; k++) {
        const val = g.mx - ((g.mx - g.mn) * k) / 4;
        const y = padT + (ph * k) / 4 + 3;
        ctx.fillText(fmtAxVal(val), isRight ? axX + 4 : axX - 4, y);
      }
      ctx.restore();
      axisBoxes.push({
        x0: isRight ? axX : axX - axW,
        x1: isRight ? axX + axW : axX,
        y0: padT - 20,
        y1: padT + ph + 8,
        ag: g.ag, u: g.u, mn: g.mn, mx: g.mx, series: g.series
      });
    }
    ctx.font = `${axFont}px ${fontMono}`;

    // 10. Draw X axis ticks + floating crosshair X pill on Pane 1
    ctx.fillStyle = mutedC;
    const xTicks = Math.max(narrow ? 2 : 3, Math.min(10, Math.floor(pw / (narrow ? 68 : 95))));
    const shortClk = narrow && vx1 < 3600;
    for (let k = 0; k <= xTicks; k++) {
      const xv = vx0 + (vSpan * k) / xTicks;
      const px = padL + (pw * k) / xTicks;
      let lbl = TEL.xmode === "layer" ? "L" + Math.round(xv) : fmtClk(xv);
      if (shortClk && TEL.xmode !== "layer" && lbl.startsWith("00:")) lbl = lbl.slice(3);
      ctx.textAlign = k === 0 ? "left" : (k === xTicks ? "right" : "center");
      ctx.fillText(lbl, px, h - 8);
    }
    ctx.textAlign = "center";
    if (!opts && paneNum === 1 && TEL.hoverX !== null && TEL.hoverX >= vx0 && TEL.hoverX <= vx1 && TEL.hoverRow >= 0 && rs[TEL.hoverRow]) {
      const hr = rs[TEL.hoverRow];
      const cx = Math.max(padL + 44, Math.min(padL + pw - 44, x2px(TEL.hoverX)));
      const xTxt = TEL.xmode === "layer" ? `Layer ${hr.layer >= 0 ? hr.layer : Math.round(TEL.hoverX)}` : (hr.layer >= 0 ? `L${hr.layer} · ${fmtClk(TEL.hoverX)}` : fmtClk(TEL.hoverX));
      SGChartFx.pill(ctx, cx, h - 11, xTxt, inkC, cardC, SGChartFx.rgba(axis2C, 0.55), "center", fontMono, fAx - 0.5);
    }

    cv._plot = {padL, padR, padT, padB, pw, ph};
    if (!opts) cv._axes = axisBoxes;
  }

  function drawMini() {
    const cv = $("telmini");
    if (!cv || cv.offsetParent === null) return;
    const {ctx, w, h} = setupCanvas(cv);
    ctx.fillStyle = cssVar("--canvas-bg");
    ctx.fillRect(0, 0, w, h);
    const rs = TEL.rows;
    if (!rs.length) return;
    const [fx0, fx1] = TEL.full, fSpan = Math.max(1e-6, fx1 - fx0);
    let mn = Infinity, mx = -Infinity;
    for (let i = 0; i < rs.length; i++) {
      if (Number.isFinite(rs[i].gmin) && rs[i].gmin < mn) mn = rs[i].gmin;
      if (Number.isFinite(rs[i].gmax) && rs[i].gmax > mx) mx = rs[i].gmax;
    }
    if (!Number.isFinite(mn) || !Number.isFinite(mx)) return;
    const gSpan = Math.max(1, mx - mn);
    const nB = Math.ceil(w);
    const bMin = new Float64Array(nB), bMax = new Float64Array(nB), bCnt = new Uint32Array(nB);
    bMin.fill(Infinity); bMax.fill(-Infinity);
    for (let i = 0; i < rs.length; i++) {
      const b = Math.floor(((rowX(rs[i]) - fx0) / fSpan) * w);
      if (b < 0 || b >= nB) continue;
      if (rs[i].gmin < bMin[b]) bMin[b] = rs[i].gmin;
      if (rs[i].gmax > bMax[b]) bMax[b] = rs[i].gmax;
      bCnt[b]++;
    }
    ctx.strokeStyle = cssVar("--cforce") || cssVar("--cgreen");
    ctx.globalAlpha = 0.7;
    ctx.beginPath();
    for (let b = 0; b < nB; b++) {
      if (!bCnt[b]) continue;
      const yHi = 4 + (1 - (bMax[b] - mn) / gSpan) * (h - 8);
      const yLo = 4 + (1 - (bMin[b] - mn) / gSpan) * (h - 8);
      ctx.moveTo(b + 0.5, yHi); ctx.lineTo(b + 0.5, Math.max(yHi + 1, yLo));
    }
    ctx.stroke();
    ctx.globalAlpha = 1;

    // Flagged detachment layers red overlay on minimap
    if (TEL.detHlOn && TEL.detLayerSet.size) {
      ctx.save();
      ctx.fillStyle = cssVar("--bad");
      ctx.globalAlpha = 0.28;
      for (const l of TEL.layers) {
        if (!TEL.detLayerSet.has(l.layer)) continue;
        const x0 = (((TEL.xmode === "layer" ? l.layer : l.t0) - fx0) / fSpan) * w;
        const x1 = (((TEL.xmode === "layer" ? l.layer + 1 : l.t1) - fx0) / fSpan) * w;
        ctx.fillRect(x0, 0, Math.max(1.5, x1 - x0), h);
      }
      ctx.restore();
    }

    // Pinned layer vertical marker on minimap
    if (TEL.pinLayer !== null) {
      const pl = TEL.layerMap.get(TEL.pinLayer);
      if (pl) {
        const px = Math.round((((TEL.xmode === "layer" ? pl.layer : pl.t0) - fx0) / fSpan) * w) + 0.5;
        ctx.strokeStyle = cssVar("--warn");
        ctx.lineWidth = 2;
        ctx.beginPath(); ctx.moveTo(px, 0); ctx.lineTo(px, h); ctx.stroke();
      }
    }

    // Viewport window box with dimmed exterior + rounded pill grip handles
    const vx0 = ((TEL.view[0] - fx0) / fSpan) * w, vx1 = ((TEL.view[1] - fx0) / fSpan) * w;
    const vw = Math.max(10, vx1 - vx0);
    const dimCol = SGChartFx.rgba(cssVar("--bg"), 0.58);
    ctx.fillStyle = dimCol;
    if (vx0 > 0) ctx.fillRect(0, 0, vx0, h);
    if (vx0 + vw < w) ctx.fillRect(vx0 + vw, 0, w - (vx0 + vw), h);

    SGChartFx.rrect(ctx, vx0 + 0.5, 2, vw - 1, h - 4, 5);
    ctx.fillStyle = SGChartFx.rgba(cssVar("--cblue"), 0.09);
    ctx.fill();
    ctx.strokeStyle = SGChartFx.rgba(cssVar("--cblue"), 0.78);
    ctx.lineWidth = 1.4;
    ctx.stroke();

    const gh = Math.round(h * 0.48), gy = Math.round((h - gh) / 2);
    const handleBg = cssVar("--cblue"), gripInk = cssVar("--canvas-bg");
    for (const hx of [Math.max(4, vx0), Math.min(w - 4, vx0 + vw)]) {
      SGChartFx.rrect(ctx, hx - 3.5, gy, 7, gh, 3.5);
      ctx.fillStyle = handleBg; ctx.fill();
      ctx.fillStyle = gripInk;
      ctx.fillRect(hx - 0.8, gy + 5, 1.6, Math.max(4, gh - 10));
    }
    cv._box = {vx0, vx1: vx0 + vw, w};
  }

  function drawScatter() {
    const pane = $("telscatpane"), cv = $("telscat");
    if (!pane || !cv || !TEL.scatOn || pane.hidden) return;
    const {ctx, w, h} = setupCanvas(cv);
    const bg = cssVar("--canvas-bg"), gridC = cssVar("--grid"), mutedC = cssVar("--muted"),
          inkC = cssVar("--ink"), cBlue = cssVar("--cblue"), cBad = cssVar("--bad"),
          cPu = cssVar("--pu"), cWarn = cssVar("--warn"), cGtxt = cssVar("--gtxt"),
          fontMono = cssVar("--font-mono"), fontSans = cssVar("--font-sans");
    ctx.fillStyle = bg;
    ctx.fillRect(0, 0, w, h);

    const pts = [];
    let maxA = 0, maxG = 0, sumA = 0, sumG = 0;
    for (const l of TEL.layers) {
      if (!Number.isFinite(l.cm2) || !Number.isFinite(l.peakG) || l.cm2 < 0 || l.peakG < 0) continue;
      pts.push(l);
      if (l.cm2 > maxA) maxA = l.cm2;
      if (l.peakG > maxG) maxG = l.peakG;
      if (l.cm2 >= 0.2) { sumA += l.cm2; sumG += l.peakG; }
    }
    TEL.scatPts = [];
    if (!pts.length || maxA <= 0 || maxG <= 0) {
      ctx.fillStyle = mutedC; ctx.font = "13px " + fontSans; ctx.textAlign = "center";
      ctx.fillText("No paired peel_log area & force data for scatter plot", w / 2, h / 2);
      return;
    }

    const padL = 58, padR = 20, padT = 20, padB = 30;
    const pw = Math.max(80, w - padL - padR), ph = Math.max(60, h - padT - padB);
    const xMax = maxA * 1.08, yMax = maxG * 1.1;
    const x2p = a => padL + (a / xMax) * pw;
    const y2p = g => padT + ph - (g / yMax) * ph;

    // Grid & axes (dashed subtle grid)
    const fSc = SGChartFx.fontPx(-0.5);
    ctx.save();
    ctx.strokeStyle = gridC; ctx.lineWidth = 1; ctx.setLineDash([2, 4]);
    ctx.font = `${fSc}px ${fontMono}`; ctx.fillStyle = mutedC;
    for (let k = 0; k <= 4; k++) {
      const y = Math.round(padT + (ph * k) / 4) + 0.5;
      ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + pw, y); ctx.stroke();
      const gv = yMax * (1 - k / 4);
      ctx.textAlign = "right";
      ctx.fillText(Math.round(gv) + "g", padL - 6, y + 3);
    }
    for (let k = 0; k <= 5; k++) {
      const x = Math.round(padL + (pw * k) / 5) + 0.5;
      ctx.beginPath(); ctx.moveTo(x, padT); ctx.lineTo(x, padT + ph); ctx.stroke();
      const av = (xMax * k) / 5;
      ctx.textAlign = "center";
      ctx.fillText(av.toFixed(1) + "cm²", x, h - 8);
    }
    ctx.restore();

    // Average stress trendline + 1.5x suction outlier line with frosted pills
    const avgStress = sumA > 0 ? sumG / sumA : 0;
    if (avgStress > 0) {
      ctx.save();
      ctx.beginPath(); ctx.rect(padL, padT, pw, ph); ctx.clip();
      const drawTrend = (slope, col, dash, lbl, yOff) => {
        const aEnd = Math.min(xMax, yMax / slope);
        const x1 = x2p(aEnd), y1 = y2p(aEnd * slope);
        ctx.strokeStyle = col; ctx.lineWidth = 1.3; ctx.setLineDash(dash);
        ctx.beginPath(); ctx.moveTo(x2p(0), y2p(0)); ctx.lineTo(x1, y1); ctx.stroke();
        ctx.setLineDash([]);
        SGChartFx.pill(ctx, Math.max(padL + 84, x1 - 6), Math.max(padT + 14, y1 + yOff), lbl, col, SGChartFx.rgba(bg, 0.9), SGChartFx.rgba(col, 0.45), "right", fontMono, fSc - 0.5);
      };
      drawTrend(avgStress, cGtxt, [4, 4], `avg ${Math.round(avgStress)} g/cm²`, 12);
      drawTrend(avgStress * 1.5, cBad, [2, 3], `1.5× (${Math.round(avgStress * 1.5)} g/cm²)`, 12);
      ctx.restore();
    }

    // Dots with subtle halo on outliers & pinned layer
    let outN = 0;
    for (const l of pts) {
      const px = x2p(l.cm2), py = y2p(l.peakG);
      const isNoPeel = l.flags.includes("nopeel");
      const isHigh = !isNoPeel && avgStress > 0 && Number.isFinite(l.stress) && l.stress > avgStress * 1.5;
      if (isHigh) outN++;
      const col = isNoPeel ? cPu : isHigh ? cBad : cBlue;
      if (isHigh || isNoPeel) {
        ctx.fillStyle = SGChartFx.rgba(col, 0.22);
        ctx.beginPath(); ctx.arc(px, py, 7.5, 0, Math.PI * 2); ctx.fill();
      }
      ctx.fillStyle = col;
      ctx.globalAlpha = (TEL.pinLayer === l.layer || (TEL.scatHover && TEL.scatHover.layer === l.layer)) ? 1 : 0.82;
      ctx.beginPath(); ctx.arc(px, py, isHigh || isNoPeel ? 4.2 : 3.4, 0, Math.PI * 2); ctx.fill();
      if (TEL.pinLayer === l.layer) {
        ctx.globalAlpha = 1;
        ctx.strokeStyle = cWarn; ctx.lineWidth = 2;
        ctx.beginPath(); ctx.arc(px, py, 7, 0, Math.PI * 2); ctx.stroke();
      }
      TEL.scatPts.push({x: px, y: py, l});
    }
    ctx.globalAlpha = 1;

    if ($("telscatsub")) {
      $("telscatsub").textContent = `${pts.length} layers · avg ${Math.round(avgStress)} g/cm² · ${outN} high-stress outliers (>1.5×) · Click dot to pin & zoom`;
    }

    // Rounded frosted hover tooltip
    if (TEL.scatHover) {
      const hl = TEL.scatHover;
      const hx = x2p(hl.cm2), hy = y2p(hl.peakG);
      SGChartFx.glowDot(ctx, hx, hy, inkC, 4.5, bg);
      const stTxt = Number.isFinite(hl.stress) ? ` · ${Math.round(hl.stress)} g/cm²` : "";
      const txt = `L${hl.layer} · ${hl.cm2.toFixed(2)} cm² · ${Math.round(hl.peakG)} g${stTxt}`;
      const estW = txt.length * 6.5 + 16;
      const align = hx + 12 + estW > padL + pw - 4 ? "right" : "left";
      const tx = align === "right" ? hx - 12 : hx + 12;
      SGChartFx.pill(ctx, tx, Math.max(padT + 14, hy - 14), txt, inkC, SGChartFx.rgba(bg, 0.94), SGChartFx.rgba(cBlue, 0.7), align, fontMono, fSc);
    }
  }

  function drawAll() {
    drawPane(1);
    drawPane(2);
    drawMini();
    if (TEL.scatOn) drawScatter();
    updateViewportKpis();
    const isZoomed = TEL.view[0] > TEL.full[0] + 0.01 || TEL.view[1] < TEL.full[1] - 0.01;
    const wl = $("telwinlbl");
    if (wl) {
      if (!TEL.rows.length) {
        wl.textContent = "No log loaded";
        wl.className = "dlpill";
      } else if (isZoomed) {
        wl.textContent = TEL.xmode === "layer"
          ? `L${Math.floor(TEL.view[0])}–L${Math.ceil(TEL.view[1])} · ${Math.max(1, Math.ceil(TEL.view[1]) - Math.floor(TEL.view[0]) + 1)}L`
          : `${fmtClk(TEL.view[0])}–${fmtClk(TEL.view[1])} (${fmtS(TEL.view[1] - TEL.view[0])})`;
        wl.className = "dlpill lo";
      } else {
        wl.textContent = TEL.layers.length ? `All ${TEL.layers.length} layers` : `${fmtS(TEL.full[1] - TEL.full[0])}`;
        wl.className = "dlpill";
      }
    }
    const p2s = $("telp2sub"), spTxt = $("tk-sp") ? $("tk-sp").textContent : "";
    if (p2s) {
      if (spTxt && spTxt !== "–") { p2s.textContent = `Dynamic Tilt · ${spTxt}`; p2s.className = "dlpill on"; }
      else { p2s.textContent = "Synchronized crosshair"; p2s.className = "dlpill"; }
    }
    updateLegendReadout();
  }

  // ---------- Algorithm Inspector & Layer Table ----------
  function updateInspector() {
    let defL = null;
    if (TEL.layers.length) {
      const last = TEL.layers[TEL.layers.length - 1];
      const inProg = TEL.mode === "live" && TEL.layers.length >= 2 && !Number.isFinite(last.stopDeg) && !Number.isFinite(last.cm2);
      defL = inProg ? TEL.layers[TEL.layers.length - 2].layer : last.layer;
    }
    const hovL = (TEL.hoverRow >= 0 && TEL.rows[TEL.hoverRow]) ? TEL.rows[TEL.hoverRow].layer : null;
    const targetL = TEL.pinLayer !== null ? TEL.pinLayer : (hovL !== null && TEL.layerMap.has(hovL) ? hovL : (TEL.lastInspLayer && TEL.layerMap.has(TEL.lastInspLayer.layer) ? TEL.lastInspLayer.layer : defL));
    const l = targetL !== null ? TEL.layerMap.get(targetL) : null;
    $("telunpin").hidden = TEL.pinLayer === null;
    $("telprev").disabled = !l || !TEL.layers.length;
    $("telnext").disabled = !l || !TEL.layers.length;
    $("telzooml").disabled = !l;
    if ($("teljump")) {
      $("teljump").disabled = !TEL.layers.length;
      if (TEL.layers.length) {
        $("teljump").min = String(TEL.layers[0].layer);
        $("teljump").max = String(TEL.layers[TEL.layers.length - 1].layer);
        if (document.activeElement !== $("teljump")) $("teljump").value = l ? String(l.layer) : "";
      } else {
        $("teljump").value = "";
      }
    }

    if (!l) {
      $("telinsp-title").textContent = "Hover or click a layer on the chart";
      $("telinsp-grid").innerHTML = "";
      updateWavePip(null);
      return;
    }
    TEL.lastInspLayer = l;
    const pinTag = TEL.pinLayer === l.layer ? " · PINNED" : "";
    $("telinsp-title").textContent = `Layer ${l.layer} (${fmtClk(l.t0)} · cycle ${l.cycS.toFixed(Number.isFinite(l.tMs) ? 2 : 1)} s · Z ${l.zMm.toFixed(2)} mm)${pinTag}`;

    const f1 = (v, u = "") => Number.isFinite(v) ? v.toFixed(1) + u : "–";
    const f2 = (v, u = "") => Number.isFinite(v) ? v.toFixed(2) + u : "–";
    const isLightPeel = l.sepKind === "nopeel" && !isSolidLayer(l);
    const spBadge = l.sepKind === "sep"
      ? `<span class="dlpill on">SEP</span>`
      : l.sepKind === "nopeel"
        ? (isLightPeel
            ? `<span class="dlpill" data-tip-t="Light Peel" data-tip-d="Small cross-section (&lt; 1.5 cm²) or distributed support islands (max island &lt; 1.2 cm²) — peel force stayed below detection floor. Normal for thin tips or supports.">LIGHT PEEL</span>`
            : `<span class="dlpill red" data-tip-t="No-Peel Alert" data-tip-d="Solid cross-section (≥ 1.5 cm² and max island ≥ 1.2 cm²) with no peel force above floor — check plate adhesion or supports.">NO-PEEL</span>`)
        : l.sepKind ? `<span class="dlpill">${esc(l.sepKind.toUpperCase())}</span>` : "";
    const dwBadge = l.waitEnd ? `<span class="dlpill ${l.waitEnd === "settled" ? "on" : l.waitEnd === "max" ? "red" : ""}">${esc(l.waitEnd)}</span>` : "";
    const curV1 = Number.isFinite(l.startDs) ? l.startDs : l.relV1;
    const prevL = TEL.layerMap.get(l.layer - 1);
    const sucHolding = (l.suction === 2 || (prevL && prevL.suction === 2)) && Number.isFinite(curV1) && curV1 <= 20.5;
    let dlReason = "–";
    if (l.isBase && Number.isFinite(curV1) && curV1 <= 25) {
      dlReason = "Base layers";
    } else if (sucHolding && (l.dlState === "holding" || l.dlState === "slowing")) {
      dlReason = "Suction cap (≤ 20 °/s)";
    } else if (l.dlState === "slowing") {
      const prevCav = prevL && Number.isFinite(prevL.maxCav) ? prevL.maxCav : 0;
      const prevIsl = prevL && Number.isFinite(prevL.maxIsl) ? prevL.maxIsl : (prevL && Number.isFinite(prevL.cm2) ? prevL.cm2 : 0);
      const curIsl = Number.isFinite(l.maxIsl) ? l.maxIsl : (Number.isFinite(l.cm2) ? l.cm2 : 0);
      if (Number.isFinite(l.maxCav) && l.maxCav >= 1.5 && prevCav < 0.5)
        dlReason = "Auto-Slow (cavity probe)";
      else if (prevIsl > 0 && curIsl - prevIsl >= 4.0 && curIsl > prevIsl * 1.6)
        dlReason = "Auto-Slow (area jump)";
      else
        dlReason = "Force limit";
    } else if (l.dlState === "holding") {
      if (l.sepKind === "nopeel" && Number.isFinite(l.dlF) && l.dlF >= 0.30 && l.dlF <= 0.38)
        dlReason = "No-Peel cap (35%)";
      else if (Number.isFinite(curV1) && curV1 <= 10.5)
        dlReason = "Min speed floor (10 °/s)";
      else
        dlReason = "Force deadband (75–100%)";
    } else if (l.dlState === "ramping") {
      dlReason = "Ramping (+6%/layer)";
    } else if (l.dlState === "full") {
      dlReason = "Full speed (no limit)";
    }
    const shortTiltReason = {
      MIN_ANGLE: "Minimum angle", MULTI_GATE: "Multi-part gate",
      AUTO_SLOW_GATE: "Auto-Slow gate", SUCTION_GATE: "Suction gate", NO_GEOMETRY: "No geometry",
      FOLLOW: "Follow-through", LIGHT_FOLLOW: "Light follow-through",
      AUTO_ANGLE: "Part size", LARGE_PART: "Large part, full stroke",
      RAFT: "Raft protection", BASE: "Base protection",
      SENSOR_LOST: "Sensor lost", NO_SAMPLES: "No samples",
      OBSERVE: "Observe only", STOP_NOT_APPLIED: "Full stroke",
      REBOUND_LOST: "Rebound lost", SECOND_PULL: "Secondary pull",
      NO_RELEASE: "Unconfirmed peel", STOP_MARGIN: "Braking margin",
      LATE_TRIGGER: "Late trigger"
    };
    const dlBadge = sucHolding && l.dlState === "holding"
      ? `<span class="dlpill red" data-tip-t="Suction Cup Cap" data-tip-d="Suction Cup Protection is holding release start speed at ≤ 20 °/s while the unvented cavity persists.">SUCTION CAP</span>`
      : l.dlState === "slowing"
        ? `<span class="dlpill bad" data-tip-t="Slowing Down" data-tip-d="${esc(dlReason)}">SLOWING ↓</span>`
        : l.dlState === "holding"
          ? `<span class="dlpill red" data-tip-t="Holding Speed" data-tip-d="${esc(dlReason)}">HOLDING</span>`
          : l.dlState === "ramping"
            ? `<span class="dlpill lo" data-tip-t="Ramping Up" data-tip-d="Vat is accelerating back toward full set speed (+6%/layer) — peel force is below the target band and no braking is needed.">RAMPING ↑</span>`
            : l.dlState === "full"
              ? `<span class="dlpill on" data-tip-t="Full Speed" data-tip-d="Vat is running at full configured release speed (no speed reduction active).">FULL SPEED</span>`
              : "";

    const fmtDeltaG = (cur, prev) => {
      if (!Number.isFinite(cur) || !Number.isFinite(prev)) return "";
      const d = cur - prev;
      if (Math.abs(d) < 5) return "";
      const cls = d > 0 ? "up" : "dn";
      return `<span class="tel-d ${cls}">(${d > 0 ? "+" : ""}${d.toFixed(0)} g)</span>`;
    };
    const fmtDeltaPct = (cur, prev) => {
      if (!Number.isFinite(cur) || !Number.isFinite(prev) || prev < 0.05) return "";
      const pct = ((cur - prev) / prev) * 100;
      if (Math.abs(pct) < 5) return "";
      const cls = pct > 0 ? "up" : "dn";
      return `<span class="tel-d ${cls}">(${pct > 0 ? "+" : ""}${pct.toFixed(0)}%)</span>`;
    };
    const retTxt = Number.isFinite(l.retV2) ? `${f1(l.retV1)} → ${f1(l.retV2, " °/s")}` : f1(l.retV1, " °/s");
    const [s2, s2Deg, snapped, snapSpeed, snapDeg, brake, repull, held] = l.motion || [];
    const command = (speed, angle) => speed > 0 ? `${f1(speed)} °/s at ${f1(angle)}°` : "Skipped";
    const cS = Number.isFinite(l.expoUsed) ? Math.min(l.expoUsed, l.cycS || l.expoUsed) : NaN;
    const wS = Number.isFinite(l.waitS) ? Math.min(l.waitS, Math.max(0, (l.cycS || 0) - (Number.isFinite(cS) ? cS : 0))) : NaN;
    const tS = Number.isFinite(l.cycS) ? Math.max(0, l.cycS - (Number.isFinite(cS) ? cS : 0) - (Number.isFinite(wS) ? wS : 0)) : NaN;
    const splitTxt = Number.isFinite(l.cycS) && l.cycS > 0
      ? `${f1(cS, "s")} · ${f1(wS, "s")} · ${f1(tS, "s")}`
      : "–";
    const ymaxTxt = Number.isFinite(l.ymax) ? `${Math.round(l.ymax * 100)}%` : "–";
    const sysRow = TEL.hasHeat
      ? `<div class="tel-irow"><span>Vat temp / CPU</span><b>${f1(l.tankC, " °C")} / ${f1(l.cpu, " %")}</b></div>`
      : `<div class="tel-irow"><span>CPU load</span><b>${f1(l.cpu, " %")}</b></div>`;

    const detReasons = TEL.detReasonMap.get(l.layer) || [];
    const fpBadge = detReasons.length
      ? `<span class="dlpill bad" data-tip-t="Detachment Signal" data-tip-d="${esc(detReasons.join(" · "))}">DETACH</span>`
      : spBadge;
    const tiltReasonTxt = tiltReasons.has(l.tiltReason) ? (shortTiltReason[l.tiltReason] || tiltReasons.get(l.tiltReason)) : "–";
    const tiltReasonTip = tiltReasons.has(l.tiltReason) ? ` data-tip-t="Tilt Stop Reason" data-tip-d="${esc(tiltReasons.get(l.tiltReason) + " (" + l.tiltReason + ")")}"` : "";
    const anyCurve = TEL.layers.some(x => x.curveBins && x.curveBins.length >= 2) && typeof window.sgBuildWaveSvg === "function";
    const waitTailMs = bins => {
      if (!bins || bins.length < 4) return null;
      let pi = 0, pk = 0;
      for (let i = 0; i < bins.length; i++) if (bins[i] > pk) { pk = bins[i]; pi = i; }
      if (pk < 40 || bins.length - pi < 4) return null;
      if (bins[pi + 3] >= 40) {
        const v0 = bins[pi + 3], half = v0 * 0.5;
        for (let i = 4; i < bins.length - pi; i++) {
          if (bins[pi + i] <= half) {
            const pv = bins[pi + i - 1], cv = bins[pi + i];
            const f = pv > cv ? Math.max(0, Math.min(1, (pv - half) / (pv - cv))) : 0;
            return ((i - 4) + f) * 100;
          }
        }
        return (bins.length - pi - 4) * 100;
      }
      return pk >= 250 ? 0 : null;
    };
    const tailMs = waitTailMs(l.waitBins);
    const tailTxt = tailMs !== null ? ` · tail ${Math.round(tailMs)} ms` : "";
    const squishTxt = Number.isFinite(l.squishG) && l.squishG > 0
      ? `${Math.round(l.squishG)} g${Number.isFinite(l.squishStress) ? ` (${Math.round(l.squishStress)} g/cm²)` : ""}${tailTxt}${Number.isFinite(l.waitPeaks) && l.waitPeaks >= 2 ? ` · ${l.waitPeaks}-stage` : ""}`
      : "–";
    const hf = f => (typeof window.sgHumanCurveFlag === "function" ? window.sgHumanCurveFlag(f) : f);
    const buildCurveBadge = (layerObj) => {
      const cfl = Number.isFinite(layerObj.curveFlags) ? layerObj.curveFlags : 0;
      const fls = typeof window.sgCurveFlagLabels === "function" ? window.sgCurveFlagLabels(cfl) : [];
      if (fls.length) return `<span class="dlpill ${(cfl & (2 | 4)) ? "bad" : "red"}">${esc(hf(fls[0]))}</span>`;
      const hasR = Number.isFinite(layerObj.shapeR) && layerObj.shapeR > 0;
      return `<span class="dlpill on">${hasR ? `Steady · ${Math.round(layerObj.shapeR)}%` : "Light layer"}</span>`;
    };

    $("telinsp-grid").innerHTML = `
      <div class="tel-icard">
        <div class="tel-icard-h"><span class="label">Force &amp; Peel</span>${fpBadge}</div>
        <div class="tel-irows">
          <div class="tel-irow"><span>Peak force</span><b>${f1(l.peakG, " g")}${fmtDeltaG(l.peakG, prevL && prevL.peakG)}</b></div>
          <div class="tel-irow" data-tip-t="Specific Peel Stress" data-tip-d="Peak peel force divided by exposed area (for layers ≥ 0.2 cm²). Highlights suction cups, worn FEP, or cold resin independently of part size."><span>Peel stress</span><b>${Number.isFinite(l.stress) ? Math.round(l.stress) + " g/cm²" : (Number.isFinite(l.cm2) && l.cm2 < 0.2 ? "n/a (<0.2 cm²)" : "–")}</b></div>
          <div class="tel-irow"><span>Layer range</span><b>${f1(l.gMin)} .. ${f1(l.gMax, " g")}</b></div>
          <div class="tel-irow" data-tip-t="Peak Angle &amp; Rebound %" data-tip-d="Tilt angle where peak peel force occurred, and percentage force drop (rebound) measured at the end of release (≥ 30% confirms clean FEP snap)."><span>Peak ° / Rebound</span><b>${f1(l.peakDeg, "°")} / ${f1(l.rebEnd, "%")}</b></div>
          <div class="tel-irow"${tiltReasonTip}><span>Tilt reason</span><b>${esc(tiltReasonTxt)}</b></div>
          <div class="tel-irow"><span>Sep / Stop angle</span><b>${f1(l.sepDeg, "°")} / ${f1(l.stopDeg, "°")}</b></div>
          <div class="tel-irow" data-tip-t="FEP Stretch &amp; Peel Margin" data-tip-d="FEP Stretch = sep_deg − peak_deg (degrees the FEP stretched before releasing). Margin = stop_deg − sep_deg (extra safety travel after confirmed separation)."><span>FEP stretch / Margin</span><b>${f1(l.fepStretch, "°")} / ${f1(l.peelMargin, "°")}</b></div>
          <div class="tel-irow"><span>Saved travel</span><b>${f1(l.savedDeg, "°")}</b></div>
        </div>
      </div>
      <div class="tel-icard">
        <div class="tel-icard-h"><span class="label">Geometry &amp; Gate</span></div>
        <div class="tel-irows">
          <div class="tel-irow"><span>Exposed area</span><b>${f2(l.cm2, " cm²")}${fmtDeltaPct(l.cm2, prevL && prevL.cm2)}</b></div>
          <div class="tel-irow" data-tip-t="Max Island &amp; Count" data-tip-d="Largest single connected island area (cm²), total island count, and rear reach (Ymax) of the largest island (0% = front lip, 100% = rear hinge)."><span>Max island / count</span><b>${f2(l.maxIsl, " cm²")} / ${Number.isFinite(l.islCnt) ? l.islCnt : "–"}${Number.isFinite(l.maxIslYm) && l.maxIsl > 0 ? ` (${Math.round(l.maxIslYm * 100)}%)` : ""}</b></div>
          <div class="tel-irow" data-tip-t="Closed Cavity &amp; Suction State" data-tip-d="Largest enclosed unlit cavity not touching LCD borders, cavity count, and gauge-verified state (Vented = normal peel stress; Suction Cup = confirmed vacuum pull)."><span>Closed cavity</span><b>${Number.isFinite(l.maxCav) && l.maxCav > 0 ? `${l.maxCav.toFixed(2)} cm² / ${Number.isFinite(l.cavCnt) ? l.cavCnt : 1}${Number.isFinite(l.maxCavYm) ? ` (${Math.round(l.maxCavYm * 100)}%)` : ""}${l.suction === 2 ? " · Suction Cup" : l.suction === 1 ? " · Vented" : ""}` : "None"}</b></div>
          <div class="tel-irow"><span>Y-bands (zones)</span><b>${Number.isFinite(l.zones) ? l.zones : "–"}</b></div>
          <div class="tel-irow" data-tip-t="Peel Chord &amp; Rear Reach (Ymax)" data-tip-d="Effective horizontal peel chord across the LCD X-axis (mm) and Ymax position across the LCD (0% = front lip, 100% = rear hinge)."><span>Peel chord / Ymax</span><b>${f1(l.chord, " mm")} / ${ymaxTxt}</b></div>
          <div class="tel-irow" data-tip-t="Area Monotonicity" data-tip-d="Measures how smoothly the layer cross-section grows along the peel direction (0.00 = complex/disjoint islands, 1.00 = single smooth shape). Used by Auto-Slow and Geometry Gate."><span>Monotonicity</span><b>${f2(l.mono)}</b></div>
          <div class="tel-irow" data-tip-t="Geometry Angle vs Active Gate" data-tip-d="Geom = theoretical minimum release angle for this layer's Ymax. Active Gate = enforced minimum stop angle protecting rear-hinge and multi-part prints."><span>Geom / Active Gate</span><b>${f1(l.geomDeg, "°")} / ${f1(l.gateDeg, "°")}</b></div>
        </div>
      </div>
      <div class="tel-icard">
        <div class="tel-icard-h"><span class="label">Tilt &amp; Speed</span>${dlBadge}</div>
        <div class="tel-irows">
          <div class="tel-irow"><span>Release V1 → planned V2</span><b>${f1(l.relV1)} → ${f1(l.relV2, " °/s")}</b></div>
          ${Number.isFinite(s2) ? `
          <div class="tel-irow" data-tip-t="Stage 2 command" data-tip-d="Speed limit sent by Dynamic Lift and the angle at that command. The motor may not reach this speed."><span>S2 command</span><b>${command(s2, s2Deg)}</b></div>
          <div class="tel-irow" data-tip-t="Snap-off" data-tip-d="The final boost can also be the first stage 2 command."><span>Snap-off</span><b>${snapped ? command(snapSpeed, snapDeg) : "Skipped"}</b></div>
          <div class="tel-irow" data-tip-t="Brake command" data-tip-d="Angle when the controller requested a stop. The motor travels further while slowing down."><span>Brake command</span><b>${brake > 0 ? f1(brake, "°") : "None"}</b></div>
          <div class="tel-irow" data-tip-t="Renewed tension" data-tip-d="Largest rise after peel detection and before acceleration. Full Auto can keep the full stroke if tension rises again."><span>Renewed tension</span><b>${f1(repull, " g")}${held ? " · Full stroke" : ""}</b></div>` : ""}
          <div class="tel-irow"><span>Return speed</span><b>${retTxt}</b></div>
          <div class="tel-irow" data-tip-t="Start Speed (Auto-Slow)" data-tip-d="Initial stage-1 release speed chosen at the start of the layer by Dynamic Lift and Auto-Slow area-jump protection."><span>Start speed</span><b>${f1(l.startDs, " °/s")}</b></div>
          <div class="tel-irow" data-tip-t="Active Speed Governor" data-tip-d="Explains which rule is currently holding, slowing, or ramping the stage-1 release speed on this layer (e.g. Suction Cup cap, Force deadband, Auto-Slow jump, No-Peel cap)."><span>Speed governor</span><b>${esc(dlReason)}</b></div>
          <div class="tel-irow" data-tip-t="Dynamic Lift Peak &amp; Factor" data-tip-d="Peak peel force seen by Dynamic Lift and its adaptive speed multiplier (1.00 = full speed; &lt; 1.00 = actively slowing release to stay under force limit)."><span>DL peak / factor</span><b>${f1(l.dlPeak, " g")} / ${f2(l.dlF)}</b></div>
        </div>
      </div>
      <div class="tel-icard">
        <div class="tel-icard-h"><span class="label">Wait &amp; Exposure</span>${dwBadge}</div>
        <div class="tel-irows">
          <div class="tel-irow"><span>Wait used</span><b>${f1(l.waitS, " s")} (${esc(l.waitEnd || "–")})</b></div>
          <div class="tel-irow" data-tip-t="Squish Force &amp; Viscosity Stress" data-tip-d="Peak positive hydraulic retract force (squish_g) measured at wait start and its specific stress per cm² of largest island (viscosity / cold-resin indicator)."><span>Squish force</span><b>${squishTxt}</b></div>
          ${Number.isFinite(l.viscIdx) && l.viscIdx > 0 ? `<div class="tel-irow" data-tip-t="Squish Viscosity Index" data-tip-d="Per-layer EMA viscosity index (visc_idx) and drainage tail half-life (visc_tail_ms) recorded by libsgtap."><span>Viscosity index</span><b>${l.viscIdx.toFixed(2)}×${Number.isFinite(l.viscTailMs) && l.viscTailMs > 0 ? ` · tail ${Math.round(l.viscTailMs)} ms` : ""}</b></div>` : ""}
          <div class="tel-irow"><span>Exposure (used / file)</span><b>${f2(l.expoUsed, " s")} / ${f2(l.expoFile, " s")}</b></div>
          <div class="tel-irow" data-tip-t="Layer Cycle Breakdown" data-tip-d="Time spent on this layer split into Cure · Dynamic Wait · Tilt &amp; Peel motion."><span>Cycle (C · W · T)</span><b>${splitTxt}</b></div>
          <div class="tel-irow"><span>Layer thickness</span><b>${f1(l.zStep, " µm")}</b></div>
          ${sysRow}
        </div>
      </div>` + (anyCurve ? (() => {
        if (!l.curveBins || l.curveBins.length < 2) {
          return `
      <div class="tel-icard tel-wave-card">
        <div class="tel-icard-h"><span class="label">Peel Curve</span><span class="dlpill">No data</span></div>
        <div class="tel-wave-empty">No peel curve recorded for layer ${l.layer}</div>
      </div>`;
        }
        const cfl = Number.isFinite(l.curveFlags) ? l.curveFlags : 0;
        const fls = typeof window.sgCurveFlagLabels === "function" ? window.sgCurveFlagLabels(cfl) : [];
        const cBadge = buildCurveBadge(l);
        const svg = window.sgBuildWaveSvg(l.curveBins, prevL && prevL.curveBins, { sepDeg: l.sepDeg, stopDeg: l.stopDeg, nb: 40, tile: true, gid: "sgwgrad-tel" });
        const avgP = typeof window.sgFmtAvgPull === "function" ? window.sgFmtAvgPull(l.workGdeg, l.stopDeg) : "–";
        const tipLines = [
          "Peel force profile as the vat tilts away from the FEP.",
          "• Cyan — this layer",
          prevL && prevL.curveBins ? `• Dashed — previous layer (L${prevL.layer})` : "",
          "• Green — separation angle",
          "• Purple — vat stop angle",
          fls.length ? `Active flags: ${fls.map(hf).join(", ")}` : ""
        ].filter(Boolean).join("\n");
        return `
      <div class="tel-icard tel-wave-card" data-tip-t="Peel Curve — Layer ${l.layer}" data-tip-d="${esc(tipLines)}">
        <div class="tel-icard-h"><span class="label">Peel Curve${prevL && prevL.curveBins ? ` · vs L${prevL.layer}` : ""}</span>${cBadge}</div>
        <svg class="curve-svg" viewBox="0 0 260 62" role="img" aria-label="Per-layer release force curve">${svg}</svg>
        <div class="curve-meta">
          <span>Avg pull <b>${avgP}</b></span>
          <span>Vibration <b>${f1(l.chatterG, " g")}</b></span>
          <span>Sep <b>${f1(l.sepDeg, "°")}</b></span>
          <span>Stop <b>${f1(l.stopDeg, "°")}</b></span>
        </div>
      </div>`;
      })() : "");
    updateWavePip(l);
  }

  function updateWavePip(l) {
    const pip = $("telwavepip"), tog = $("telwavetog");
    const hasCurve = TEL.layers.some(x => x.curveBins && x.curveBins.length >= 2);
    if (tog) {
      tog.hidden = !hasCurve;
      tog.setAttribute("aria-pressed", String(TEL.wavePipOn));
    }
    if (!pip) return;
    if (!hasCurve || !TEL.wavePipOn || !l || !l.curveBins || l.curveBins.length < 2 || typeof window.sgBuildWaveSvg !== "function") {
      pip.hidden = true;
      return;
    }
    const prevL = TEL.layerMap.get(l.layer - 1);
    const cfl = Number.isFinite(l.curveFlags) ? l.curveFlags : 0;
    const fls = typeof window.sgCurveFlagLabels === "function" ? window.sgCurveFlagLabels(cfl) : [];
    const hf = f => (typeof window.sgHumanCurveFlag === "function" ? window.sgHumanCurveFlag(f) : f);
    const hasR = Number.isFinite(l.shapeR) && l.shapeR > 0;
    const cBadge = fls.length
      ? `<span class="dlpill ${(cfl & (2 | 4)) ? "bad" : "red"}">${esc(hf(fls[0]))}</span>`
      : `<span class="dlpill on">${hasR ? `Steady · ${Math.round(l.shapeR)}%` : "Light layer"}</span>`;
    const svg = window.sgBuildWaveSvg(l.curveBins, prevL && prevL.curveBins, { sepDeg: l.sepDeg, stopDeg: l.stopDeg, nb: 40, tile: true, gid: "sgwgrad-pip" });
    const avgP = typeof window.sgFmtAvgPull === "function" ? window.sgFmtAvgPull(l.workGdeg, l.stopDeg) : "–";
    const f1 = (v, u = "") => Number.isFinite(v) ? v.toFixed(1) + u : "–";
    pip.innerHTML = `<div class="tel-wave-pip-h"><span class="label">Peel Curve · L${l.layer}${prevL && prevL.curveBins ? ` vs L${prevL.layer}` : ""}</span>${cBadge}</div>` +
      `<svg class="curve-svg" viewBox="0 0 260 62" role="img" aria-label="Corner peel force curve">${svg}</svg>` +
      `<div class="curve-meta"><span>Avg pull <b>${avgP}</b></span><span>Sep <b>${f1(l.sepDeg, "°")}</b></span><span>Stop <b>${f1(l.stopDeg, "°")}</b></span></div>`;
    pip.hidden = false;
  }

  function renderLayerTable() {
    const f = TEL.tblFilt;
    const rows = TEL.layers.filter(l => {
      if (f === "anom") return l.flags.length > 0;
      if (f === "maxw") return l.waitEnd === "max";
      if (f === "nopeel") return l.flags.includes("nopeel") || (Number.isFinite(l.stopDeg) && l.stopDeg >= 139);
      if (f === "slow") return l.flags.includes("slowing");
      return true;
    });
    $("teltblcnt").textContent = `${rows.length} / ${TEL.layers.length} layers`;
    const body = $("teltblbody");
    const limit = 600;
    const f1 = v => Number.isFinite(v) ? v.toFixed(1) : "–";
    const f0 = v => Number.isFinite(v) ? v.toFixed(0) : "–";
    let html = "";
    for (let i = 0; i < Math.min(rows.length, limit); i++) {
      const l = rows[i];
      html += `<tr data-l="${l.layer}" class="${TEL.pinLayer === l.layer ? "pin" : ""}">` +
        `<td>${l.layer}</td><td>${fmtClk(l.t0)}</td><td>${Number.isFinite(l.cycS) ? l.cycS.toFixed(Number.isFinite(l.tMs) ? 2 : 1) : "–"}s</td><td>${f0(l.peakG)}</td>` +
        `<td>${f0(l.gMin)}..${f0(l.gMax)}</td><td>${f1(l.waitS)}</td><td>${esc(l.waitEnd || "–")}</td>` +
        `<td>${f1(l.cm2)}</td><td>${Number.isFinite(l.zones) ? l.zones : "–"}</td>` +
        `<td>${f1(l.sepDeg)} / ${f1(l.stopDeg)}</td><td>${f0(l.savedDeg)}</td>` +
        `<td>${f0(l.relV1)}→${f0(l.relV2)}</td><td>${Number.isFinite(l.dlF) ? l.dlF.toFixed(2) : "–"}</td>` +
        `<td>${Number.isFinite(l.expoUsed) ? l.expoUsed.toFixed(2) : "–"}</td><td>${esc(l.flags.join(", "))}</td></tr>`;
    }
    if (rows.length > limit) html += `<tr><td colspan="15" class="sub">Showing first ${limit} of ${rows.length} layers — use filter or chart zoom to narrow down.</td></tr>`;
    body.innerHTML = html;
  }

  function zoomToLayer(layerNum, padLayers = 6) {
    const l = TEL.layerMap.get(layerNum);
    if (!l) return;
    TEL.pinLayer = layerNum;
    if (TEL.xmode === "layer") {
      TEL.view = [Math.max(TEL.full[0], layerNum - padLayers), Math.min(TEL.full[1], layerNum + padLayers + 1)];
    } else {
      const padT = Math.max(30, (l.cycS || 15) * padLayers);
      TEL.view = [Math.max(TEL.full[0], l.t0 - padT), Math.min(TEL.full[1], l.t1 + padT)];
    }
    updateInspector();
    renderLayerTable();
    drawAll();
  }

  // ---------- Pointer Interactions (Drag-to-Zoom, Shift-Pan, Wheel, Click-Pin) ----------
  function bindChartEvents(paneNum) {
    const cv = $(paneNum === 1 ? "telc1" : "telc2");
    const pxToX = clientX => {
      const rect = cv.getBoundingClientRect(), p = cv._plot;
      if (!p) return TEL.view[0];
      const rel = Math.max(0, Math.min(1, (clientX - rect.left - p.padL) / p.pw));
      return TEL.view[0] + rel * (TEL.view[1] - TEL.view[0]);
    };
    const nearestRow = x => {
      const rs = TEL.rows;
      if (!rs.length) return -1;
      let lo = 0, hi = rs.length - 1;
      while (lo < hi) { const m = (lo + hi) >> 1; if (rowX(rs[m]) < x) lo = m + 1; else hi = m; }
      return lo;
    };

    const AXIS_NAMES = {
      g: "Force Scale", mm: "Distance / Height Scale", cm2: "Area Scale",
      cnt: "Region Count Scale", s: "Time / Duration Scale", spd: "Tilt Speed Scale",
      deg: "Tilt Angle Scale", fac: "Speed Factor Scale", temp: "Temperature Scale",
      pct: "CPU Load Scale"
    };
    const fmtAx = v => Math.abs(v) >= 100 ? v.toFixed(0) : Math.abs(v) >= 10 ? v.toFixed(1) : v.toFixed(2);
    const findAxis = (lx, ly) => {
      const list = cv._axes;
      if (!list) return null;
      for (const a of list) {
        if (lx >= a.x0 && lx <= a.x1 && ly >= a.y0 && ly <= a.y1) return a;
      }
      return null;
    };
    const clearAxisTip = () => {
      if (TEL.hoverAxis && TEL.hoverAxis.pane === paneNum) {
        TEL.hoverAxis = null;
        if (window.sgHideTip) window.sgHideTip();
      }
      if (cv.style.cursor === "help") cv.style.cursor = "";
    };

    cv.addEventListener("pointerdown", e => {
      if (!TEL.rows.length || (e.button !== 0 && e.button !== 1)) return;
      clearAxisTip();
      cv.setPointerCapture(e.pointerId);
      const rect = cv.getBoundingClientRect();
      TEL.drag = {
        pane: paneNum, x0: e.clientX - rect.left, x1: e.clientX - rect.left,
        pan: e.shiftKey || e.button === 1,
        v0: TEL.view[0], v1: TEL.view[1], startX: e.clientX
      };
    });
    cv.addEventListener("pointermove", e => {
      if (!TEL.rows.length) return;
      const rect = cv.getBoundingClientRect();
      const lx = e.clientX - rect.left, ly = e.clientY - rect.top;
      if (!TEL.drag) {
        const ax = findAxis(lx, ly);
        if (ax) {
          TEL.hoverAxis = {pane: paneNum, ag: ax.ag};
          TEL.hoverX = null; TEL.hoverRow = -1;
          cv.style.cursor = "help";
          if (window.sgShowTip) {
            const title = esc((AXIS_NAMES[ax.ag] || ax.ag) + (ax.u ? ` (${ax.u})` : ""));
            const names = ax.series.map(s => `<span style="color:var(${s.c});font-weight:600">${esc(s.name)}</span>`).join(", ");
            const rng = `${fmtAx(ax.mn)} – ${fmtAx(ax.mx)}${ax.u ? " " + esc(ax.u) : ""}`;
            window.sgShowTip(title, `${names}<br>Range: ${rng}`, e.clientX, e.clientY);
          }
          drawAll();
          return;
        }
        clearAxisTip();
      }
      TEL.hoverX = pxToX(e.clientX);
      TEL.hoverY = ly;
      TEL.hoverPane = paneNum;
      TEL.hoverRow = nearestRow(TEL.hoverX);
      if (TEL.drag && TEL.drag.pane === paneNum) {
        const p = cv._plot;
        if (TEL.drag.pan && p) {
          const dx = (e.clientX - TEL.drag.startX) / p.pw * (TEL.drag.v1 - TEL.drag.v0);
          const span = TEL.drag.v1 - TEL.drag.v0;
          let n0 = TEL.drag.v0 - dx, n1 = TEL.drag.v1 - dx;
          if (n0 < TEL.full[0]) { n0 = TEL.full[0]; n1 = n0 + span; }
          if (n1 > TEL.full[1]) { n1 = TEL.full[1]; n0 = Math.max(TEL.full[0], n1 - span); }
          TEL.view = [n0, n1];
        } else {
          TEL.drag.x1 = e.clientX - rect.left;
        }
      }
      drawAll();
      if (TEL.pinLayer === null) updateInspector();
    });
    cv.addEventListener("pointerup", e => {
      if (!TEL.drag || TEL.drag.pane !== paneNum) return;
      const d = TEL.drag;
      TEL.drag = null;
      const p = cv._plot;
      if (!d.pan && p && Math.abs(d.x1 - d.x0) > 8) {
        const a = Math.max(0, Math.min(1, (Math.min(d.x0, d.x1) - p.padL) / p.pw));
        const b = Math.max(0, Math.min(1, (Math.max(d.x0, d.x1) - p.padL) / p.pw));
        if (b - a > 0.004) {
          const span = TEL.view[1] - TEL.view[0];
          TEL.view = [TEL.view[0] + a * span, TEL.view[0] + b * span];
        }
      } else if (Math.abs(d.x1 - d.x0) <= 6) {
        // Click pins/unpins layer
        const r = TEL.hoverRow >= 0 ? TEL.rows[TEL.hoverRow] : null;
        if (r && r.layer >= 0) {
          TEL.pinLayer = TEL.pinLayer === r.layer ? null : r.layer;
          updateInspector();
          renderLayerTable();
        }
      }
      drawAll();
    });
    cv.addEventListener("pointerleave", () => {
      clearAxisTip();
      if (!TEL.drag) { TEL.hoverX = null; TEL.hoverY = null; TEL.hoverPane = 0; TEL.hoverRow = -1; drawAll(); }
    });
    cv.addEventListener("dblclick", () => {
      if (!TEL.rows.length) return;
      TEL.view = [TEL.full[0], TEL.full[1]];
      drawAll();
    });
    cv.addEventListener("wheel", e => {
      if (!TEL.rows.length) return;
      e.preventDefault();
      const cx = pxToX(e.clientX);
      const factor = e.deltaY > 0 ? 1.25 : 0.8;
      const span = Math.max((TEL.full[1] - TEL.full[0]) * 0.002, Math.min(TEL.full[1] - TEL.full[0], (TEL.view[1] - TEL.view[0]) * factor));
      const frac = (cx - TEL.view[0]) / Math.max(1e-6, TEL.view[1] - TEL.view[0]);
      let n0 = cx - frac * span, n1 = n0 + span;
      if (n0 < TEL.full[0]) { n0 = TEL.full[0]; n1 = Math.min(TEL.full[1], n0 + span); }
      if (n1 > TEL.full[1]) { n1 = TEL.full[1]; n0 = Math.max(TEL.full[0], n1 - span); }
      TEL.view = [n0, n1];
      drawAll();
    }, {passive: false});
  }

  // Minimap drag to pan or resize zoom edges
  (function bindMini() {
    const cv = $("telmini");
    const edgeMode = clientX => {
      const b = cv._box;
      if (!b) return "pan";
      const r = cv.getBoundingClientRect();
      const mx = clientX - r.left;
      if (Math.abs(mx - b.vx0) <= 8) return "left";
      if (Math.abs(mx - b.vx1) <= 8) return "right";
      return "pan";
    };
    const applyDrag = clientX => {
      const r = cv.getBoundingClientRect();
      const frac = Math.max(0, Math.min(1, (clientX - r.left) / r.width));
      const fSpan = Math.max(1e-6, TEL.full[1] - TEL.full[0]);
      const val = TEL.full[0] + frac * fSpan;
      const minSpan = Math.max(TEL.xmode === "layer" ? 2 : 5, fSpan * 0.01);
      if (TEL.miniDrag === "left") {
        TEL.view = [Math.max(TEL.full[0], Math.min(TEL.view[1] - minSpan, val)), TEL.view[1]];
      } else if (TEL.miniDrag === "right") {
        TEL.view = [TEL.view[0], Math.min(TEL.full[1], Math.max(TEL.view[0] + minSpan, val))];
      } else {
        const span = TEL.view[1] - TEL.view[0];
        let n0 = val - span / 2, n1 = val + span / 2;
        if (n0 < TEL.full[0]) { n0 = TEL.full[0]; n1 = n0 + span; }
        if (n1 > TEL.full[1]) { n1 = TEL.full[1]; n0 = Math.max(TEL.full[0], n1 - span); }
        TEL.view = [n0, n1];
      }
      drawAll();
    };
    cv.addEventListener("pointerdown", e => {
      if (!TEL.rows.length) return;
      cv.setPointerCapture(e.pointerId);
      TEL.miniDrag = edgeMode(e.clientX);
      applyDrag(e.clientX);
    });
    cv.addEventListener("pointermove", e => {
      if (TEL.miniDrag) { applyDrag(e.clientX); return; }
      const m = edgeMode(e.clientX);
      cv.style.cursor = m === "pan" ? "grab" : "ew-resize";
    });
    cv.addEventListener("pointerup", () => { TEL.miniDrag = false; });
  })();

  // ---------- Data Loading (Server Jobs, Live Range Poll, Local CSV Drop) ----------
  async function respToText(r, isGz) {
    if (isGz && typeof DecompressionStream === "function" && r.body) {
      return await new Response(r.body.pipeThrough(new DecompressionStream("gzip"))).text();
    }
    return await r.text();
  }

  async function fetchTextT(url, opts, ms = 8000) {
    const isGz = /\.gz($|\?)/i.test(url);
    if (typeof AbortController === "undefined") {
      const r = await fetch(url, opts);
      return {ok: r.ok, status: r.status, text: r.ok || r.status === 206 ? await respToText(r, isGz) : ""};
    }
    const ac = new AbortController();
    const tid = setTimeout(() => ac.abort(), ms);
    try {
      const r = await fetch(url, Object.assign({}, opts, {signal: ac.signal}));
      const text = r.ok || r.status === 206 ? await respToText(r, isGz) : "";
      return {ok: r.ok, status: r.status, text};
    } finally {
      clearTimeout(tid);
    }
  }

  async function fetchPeelText(name, ms = 10000) {
    const base = name.replace(/\.csv(\.gz)?$/i, "");
    const cands = name.endsWith(".gz")
      ? [base + ".peel.csv.gz", base + ".peel.csv"]
      : [base + ".peel.csv", base + ".peel.csv.gz"];
    for (const fn of cands) {
      try {
        const pr = await fetchTextT(SGLOG + encodeURIComponent(fn), {cache: "no-store"}, ms);
        if (pr.ok && pr.text) return pr.text;
      } catch (e) { /* try next */ }
    }
    return "";
  }

  async function loadJobByName(name, isLive = false) {
    if (!name || TEL.loading) return;
    TEL.loading = true;
    TEL.job = name;
    TEL.local = false;
    $("telst").textContent = "Loading " + name + "…";
    try {
      const resp = await fetchTextT(SGLOG + encodeURIComponent(name), {cache: "no-store"}, 15000);
      if (!resp.ok) throw new Error("HTTP " + resp.status);
      const csvText = resp.text;
      TEL.liveOff = new TextEncoder().encode(csvText).length;
      let peelText = TEL.liveActiveJob === name ? TEL.rawPeelText : "";
      const gotPeel = await fetchPeelText(name, 10000);
      if (gotPeel) peelText = gotPeel;
      applyDataset(csvText, peelText, (isLive ? "LIVE · " : "") + name.replace(/\.csv(\.gz)?$/i, ""));
      TEL.liveActiveJob = isLive ? name : "";
      if (isLive) {
        const nowS = readings.length ? readings[readings.length - 1][1] : (L && typeof L.now === "number" ? L.now : Date.now() / 1000);
        const lastT = TEL.rows.length ? TEL.rows[TEL.rows.length - 1].t : 0;
        TEL.liveT0 = nowS - lastT;
        TEL.liveSeq = typeof lastSeq === "number" ? lastSeq : 0;
        TEL.livePeelLayer = L && L.job ? L.job.layer : -1;
        TEL.liveTickLayer = TEL.livePeelLayer;
        TEL.liveTickReleased = false;
      }
    } catch (e) {
      $("telst").textContent = "Failed to load log";
      $("telmsub").textContent = e.message;
    } finally {
      TEL.loading = false;
      syncDelBtn();
    }
  }

  async function pollLive(forcePeel = false) {
    if (TEL.mode !== "live" || curTab !== "telemetry" || document.hidden || TEL.loading || TEL.livePolling) return;
    const activeCsv = L && L.job && L.job.active && L.job.csv ? L.job.csv : "";
    if (!activeCsv) {
      if (TEL.liveActiveJob && TEL.job === TEL.liveActiveJob) {
        await loadJobByName(TEL.liveActiveJob);
      } else if (!TEL.rows.length) {
        if (HIST.rows.length) loadJobByName(HIST.rows[0].name, false);
        else {
          $("telst").textContent = "Waiting for active print…";
          $("telmsub").textContent = (L && L.job && L.job.log === 0)
            ? "Job Logging is disabled (enable it in System → Features to stream live telemetry)."
            : "No print is currently running. Start a print to stream live telemetry, or switch to Job Replay.";
          buildLegends();
          drawAll();
        }
      }
      return;
    }
    if (TEL.job !== activeCsv) {
      await loadJobByName(activeCsv, true);
      return;
    }
    TEL.livePolling = true;
    try {
      let csvChanged = false, peelChanged = false;
      const resp = await fetchTextT(SGLOG + encodeURIComponent(activeCsv), {
        headers: {Range: `bytes=${TEL.liveOff}-`}, cache: "no-store"
      }, 8000);
      if (resp.status === 206) {
        const chunk = resp.text;
        if (TEL.mode !== "live" || TEL.job !== activeCsv) return;
        if (chunk.length) {
          TEL.liveOff += new TextEncoder().encode(chunk).length;
          TEL.rawCsvText += chunk;
          csvChanged = true;
        }
      }
      const curL = L?.job?.layer;
      let peelText = TEL.rawPeelText;
      if (forcePeel || curL !== TEL.livePeelLayer || TEL.peelMap.size < TEL.layers.length) {
        TEL.livePeelLayer = curL;
        try {
          const pr = await fetchTextT(SGLOG + encodeURIComponent(activeCsv.replace(/\.csv$/, ".peel.csv")), {cache: "no-store"}, 8000);
          if (pr.ok) {
            const pt = pr.text;
            if (pt && pt !== TEL.rawPeelText) { peelText = pt; peelChanged = true; }
          }
        } catch (e) {}
      }
      if (TEL.mode !== "live" || TEL.job !== activeCsv) return;
      if (csvChanged || peelChanged) {
        const wasFull = TEL.view[0] <= TEL.full[0] + 1e-3 && TEL.view[1] >= TEL.full[1] - 1e-3;
        const prevSpan = TEL.view[1] - TEL.view[0];
        if (peelChanged) {
          applyDataset(TEL.rawCsvText, peelText, "LIVE · " + activeCsv.replace(/\.csv$/, ""));
          if (!wasFull && $("telfollow").checked) {
            TEL.view = [Math.max(TEL.full[0], TEL.full[1] - prevSpan), TEL.full[1]];
            drawAll();
          }
        } else {
          const p = parseSessionCsv(TEL.rawCsvText, TEL.peelMap);
          TEL.rows = p.rows; TEL.layers = p.layers; TEL.layerMap = p.layerMap;
          computeBounds();
          if ($("telfollow").checked) {
            if (wasFull) TEL.view = [TEL.full[0], TEL.full[1]];
            else TEL.view = [Math.max(TEL.full[0], TEL.full[1] - prevSpan), TEL.full[1]];
          }
          computeKpisAndAnoms("LIVE · " + activeCsv.replace(/\.csv$/, ""));
          updateInspector();
          drawAll();
        }
        const nowS = readings.length ? readings[readings.length - 1][1] : (L && typeof L.now === "number" ? L.now : Date.now() / 1000);
        const lastT = TEL.rows.length ? TEL.rows[TEL.rows.length - 1].t : 0;
        TEL.liveT0 = nowS - lastT;
        TEL.liveSeq = typeof lastSeq === "number" ? lastSeq : 0;
      }
    } catch (e) { /* transient */ }
    finally { TEL.livePolling = false; }
  }

  // 4 Hz (250 ms) live stream piggybacking on Overview's /tmp/sgweb/live.json (0 extra printer requests)
  function onLiveTick() {
    checkLiveDetach();
    if (TEL.mode !== "live" || curTab !== "telemetry" || document.hidden || TEL.loading) return;
    const activeCsv = L && L.job && L.job.active && L.job.csv ? L.job.csv : "";
    if (!activeCsv) return;
    if (TEL.job !== activeCsv) { loadJobByName(activeCsv, true); return; }
    if (!L || !L.ref || typeof L.ref.raw !== "number") return;

    // Refresh on layer advance and at the end of release, when the detector publishes its peak.
    const released = L.job.phase === "drop" || L.job.phase === "settle";
    if (!TEL.livePolling && (L.job.layer !== TEL.liveTickLayer || (released && !TEL.liveTickReleased))) {
      TEL.liveTickLayer = L.job.layer;
      TEL.liveTickReleased = released;
      pollLive(true);
    }

    // Collect new 40 Hz samples from shared readings[] since TEL.liveSeq
    const refRaw = L.ref.raw, kVal = L.k || 100;
    let gMin = Infinity, gMax = -Infinity, gLast = NaN, tsLast = NaN, phLast = "", lyLast = -1, cnt = 0;
    for (let i = readings.length - 1; i >= 0; i--) {
      const x = readings[i];
      if (x[0] <= TEL.liveSeq) break;
      const g = (x[2] - refRaw) / kVal;
      if (!Number.isFinite(g)) continue;
      if (g < gMin) gMin = g;
      if (g > gMax) gMax = g;
      if (cnt === 0) {
        gLast = g; tsLast = x[1];
        phLast = x[3] || (L.job.phase || "");
        lyLast = sessionLayerNumber(x[4] !== "" && x[4] !== undefined ? x[4] : L.job.layer);
      }
      cnt++;
    }
    if (!cnt) return;
    TEL.liveSeq = readings[readings.length - 1][0];
    // If many samples were skipped (tab was backgrounded or another dashboard tab was active), pull full CSV tail immediately
    if (cnt > 40 && !TEL.livePolling) { pollLive(true); return; }

    const prevT = TEL.rows.length ? TEL.rows[TEL.rows.length - 1].t : -0.25;
    const t = Math.max(prevT + 0.05, Number.isFinite(tsLast) && TEL.liveT0 ? tsLast - TEL.liveT0 : prevT + 0.25);
    const tankC = vatTemperature();
    const heatOn = hasHeater(L.heat) ? num(L.heat.on) : NaN;
    const cpu = L.sys && L.sys.cpu != null ? L.sys.cpu : NaN;
    if ((!TEL.hasHeat && Number.isFinite(tankC)) || (!TEL.hasHeatOn && Number.isFinite(heatOn))) {
      TEL.hasHeat ||= Number.isFinite(tankC);
      TEL.hasHeatOn ||= Number.isFinite(heatOn);
      buildLegends();
    }

    const wasFull = !TEL.rows.length || (TEL.view[0] <= TEL.full[0] + 1e-3 && TEL.view[1] >= TEL.full[1] - 1e-3);
    const prevSpan = Math.max(1, TEL.view[1] - TEL.view[0]);

    const row = {
      utc: "", t, layer: lyLast, ph: phLast,
      g: gLast, gmin: gMin, gmax: gMax,
      tankC, waitS: NaN, waitEnd: "", heatOn, cpu,
      relV1: NaN, relV2: NaN, sepDeg: NaN, sepKind: "",
      retV1: NaN, retV2: NaN, dlPeak: NaN, dlF: NaN,
      expoFile: NaN, expoSet: NaN, expoUsed: NaN, zRet: NaN, zStep: NaN
    };
    const rowIdx = TEL.rows.length;
    TEL.rows.push(row);

    if (lyLast >= 0) {
      let l = TEL.layerMap.get(lyLast);
      if (!l) {
        const prevL = TEL.layers.length ? TEL.layers[TEL.layers.length - 1] : null;
        if (prevL) prevL.cycS = Math.max(0, t - prevL.t0);
        const stepDef = prevL && Number.isFinite(prevL.zStep) && prevL.zStep > 0 ? prevL.zStep : 50;
        l = {
          layer: lyLast, t0: t, t1: t, i0: rowIdx, i1: rowIdx,
          gMin, gMax, gMaxT: t, peakG: NaN, peakT: NaN, peakDeg: NaN, rebEnd: NaN,
          waitS: NaN, waitEnd: "", heatOn,
          relV1: NaN, relV2: NaN, retV1: NaN, retV2: NaN,
          sepDeg: NaN, sepKind: "", geomDeg: NaN, gateDeg: NaN, stopDeg: NaN, savedDeg: NaN, peakMin: NaN,
          cm2: L.limg && L.limg.seq > 0 && L.limg.cm2 > 0 ? L.limg.cm2 : NaN,
          ymax: NaN, zones: NaN, chord: NaN, mono: NaN,
          maxIsl: L.limg && L.limg.seq > 0 && L.limg.max_isl > 0 ? L.limg.max_isl : NaN,
          islCnt: L.limg && L.limg.seq > 0 && L.limg.isl > 0 ? L.limg.isl : NaN,
          maxIslYm: L.limg && L.limg.seq > 0 && L.limg.max_isl > 0 ? L.limg.max_isl_ym : NaN,
          maxCav: L.limg && L.limg.seq > 0 && L.limg.cav > 0 ? L.limg.cav : NaN,
          cavCnt: L.limg && L.limg.seq > 0 && L.limg.cav_n > 0 ? L.limg.cav_n : NaN,
          maxCavYm: L.limg && L.limg.seq > 0 && L.limg.cav > 0 ? L.limg.cav_ym : NaN,
          suction: (L.peel && typeof L.peel.suc === "number") ? L.peel.suc : NaN,
          squishG: NaN, squishStress: NaN,
          startDs: NaN, shortened: 0,
          dlPeak: NaN, dlF: NaN, dlState: "", expoFile: NaN, expoSet: NaN, expoUsed: NaN,
          zRet: NaN, zStep: stepDef, zMm: (prevL && Number.isFinite(prevL.zMm) ? prevL.zMm : 0) + stepDef / 1000,
          cycS: 0, tankC, cpu, flags: []
        };
        TEL.layerMap.set(lyLast, l);
        TEL.layers.push(l);
      } else {
        l.t1 = t; l.i1 = rowIdx;
        if (gMin < l.gMin) l.gMin = gMin;
        if (gMax > l.gMax) { l.gMax = gMax; l.gMaxT = t; }
        l.cycS = Math.max(0, t - l.t0);
        if (Number.isFinite(tankC)) l.tankC = tankC;
        l.heatOn = heatOn;
        if (Number.isFinite(cpu)) l.cpu = cpu;
      }
    }

    computeBounds();
    if ($("telfollow").checked) {
      if (wasFull) TEL.view = [TEL.full[0], TEL.full[1]];
      else TEL.view = [Math.max(TEL.full[0], TEL.full[1] - prevSpan), TEL.full[1]];
    }
    updateDurKpi(TEL.rows, TEL.layers);
    $("tk-layers").textContent = TEL.layers.length ? String(TEL.layers.length) : "–";
    drawAll();
  }

  function refreshCmpDropdown() {
    const sel = $("telcmpsel");
    if (!sel) return;
    const prev = TEL.cmpJob || sel.value;
    sel.innerHTML = `<option value="">Select comparison job…</option>` + HIST.rows.map(r => {
      const d = r.date ? hDate(r.date) + " · " : "";
      const tag = r.peel ? " [+peel]" : "";
      return `<option value="${esc(r.name)}">${esc(d + r.stem + " (" + fmtSize(r.size) + ")" + tag)}</option>`;
    }).join("");
    if (prev && HIST.rows.some(r => r.name === prev)) sel.value = prev;
  }

  function renderCompareBar() {
    const bar = $("telcmpbar");
    if (!bar) return;
    if (!TEL.cmp || !TEL.kpis) { bar.hidden = true; return; }
    const a = TEL.kpis, b = TEL.cmp.kpis;
    const fmtDelta = (va, vb, unit, lowerGood = true, fmtFn = null) => {
      if (!Number.isFinite(va) || !Number.isFinite(vb) || vb === 0) return "";
      const d = va - vb, pct = (d / Math.abs(vb)) * 100;
      const cls = Math.abs(pct) < 1 ? "" : ((d < 0) === lowerGood ? "good" : "bad");
      const sign = d > 0 ? "+" : d < 0 ? "−" : "";
      const valTxt = fmtFn ? fmtFn(Math.abs(d)) : `${Math.abs(d).toFixed(unit === "s" ? 1 : 0)}${unit}`;
      return `<b class="${cls}">${sign}${valTxt} (${d > 0 ? "+" : ""}${pct.toFixed(0)}%)</b>`;
    };
    const parts = [
      `<span>Compare vs <b>${esc(TEL.cmp.label)}</b> (dashed on Layer axis):</span>`
    ];
    const dDur = fmtDelta(a.durS, b.durS, "", true, fmtS);
    if (dDur) parts.push(`<span>Duration ${dDur}</span>`);
    const dCyc = fmtDelta(a.avgCyc, b.avgCyc, "s", true);
    if (dCyc) parts.push(`<span>Avg Layer ${dCyc}</span>`);
    const dPk = fmtDelta(a.maxPeak, b.maxPeak, " g", true);
    if (dPk) parts.push(`<span>Max Peak ${dPk}</span>`);
    const dSt = fmtDelta(a.avgStress, b.avgStress, " g/cm²", true);
    if (dSt) parts.push(`<span>Avg Stress ${dSt}</span>`);
    bar.innerHTML = parts.join(" · ");
    bar.hidden = false;
  }

  function clearCompare() {
    TEL.cmpOn = false;
    TEL.cmpJob = "";
    TEL.cmp = null;
    if ($("telcmpbtn")) $("telcmpbtn").classList.remove("primary");
    if ($("telcmpsel")) { $("telcmpsel").hidden = true; $("telcmpsel").value = ""; }
    if ($("telcmpbar")) $("telcmpbar").hidden = true;
    computeBounds();
    TEL.view = [TEL.full[0], TEL.full[1]];
    drawAll();
  }

  async function loadCompareJob(name) {
    if (!name) { TEL.cmpJob = ""; TEL.cmp = null; if ($("telcmpbar")) $("telcmpbar").hidden = true; computeBounds(); drawAll(); return; }
    TEL.cmpJob = name;
    try {
      const resp = await fetchTextT(SGLOG + encodeURIComponent(name), {cache: "no-store"}, 15000);
      if (!resp.ok) throw new Error("HTTP " + resp.status);
      const csvText = resp.text;
      const peelText = await fetchPeelText(name, 10000);
      const pMap = parsePeelCsv(peelText);
      const parsed = parseSessionCsv(csvText, pMap, true);
      let maxPeak = -Infinity, cycSum = 0, cycN = 0, stressSum = 0, stressN = 0;
      for (const l of parsed.layers) {
        if (Number.isFinite(l.peakG) && l.peakG > maxPeak) maxPeak = l.peakG;
        if (l.cycS > 0 && l.cycS < 600) { cycSum += l.cycS; cycN++; }
        if (Number.isFinite(l.stress)) { stressSum += l.stress; stressN++; }
      }
      TEL.cmp = {
        name, label: name.replace(/\.csv(\.gz)?$/i, ""),
        rows: parsed.rows, layers: parsed.layers, layerMap: parsed.layerMap,
        kpis: {
          durS: printDurationInfo(parsed.rows, parsed.layers).dur,
          avgCyc: cycN ? cycSum / cycN : NaN,
          maxPeak: Number.isFinite(maxPeak) ? maxPeak : NaN,
          avgStress: stressN ? stressSum / stressN : NaN
        }
      };
      if (TEL.xmode !== "layer") {
        TEL.xmode = "layer";
        for (const x of $("telxmode").querySelectorAll("button")) x.classList.toggle("on", x.dataset.x === "layer");
      }
      computeBounds();
      TEL.view = [TEL.full[0], TEL.full[1]];
      renderCompareBar();
      drawAll();
    } catch (e) {
      toast("Compare load failed: " + e.message, true);
    }
  }

  function refreshJobDropdown() {
    const sel = $("teljob");
    if (!sel) return;
    const prev = sel.value || TEL.job;
    sel.innerHTML = HIST.rows.length
      ? HIST.rows.map(r => {
          const d = r.date ? hDate(r.date) + " · " : "";
          const tag = r.peel ? " [+peel]" : "";
          return `<option value="${esc(r.name)}">${esc(d + r.stem + " (" + fmtSize(r.size) + ")" + tag)}</option>`;
        }).join("")
      : `<option value="">No job logs found</option>`;
    if (prev && HIST.rows.some(r => r.name === prev)) sel.value = prev;
    refreshCmpDropdown();
    syncDelBtn();
  }

  function syncDelBtn() {
    const b = $("teldel");
    const name = TEL.job || ($("teljob") ? $("teljob").value : "");
    const row = HIST.rows.find(r => r.name === name);
    if (b) b.disabled = TEL.mode === "live" || TEL.local || !name || !row || hRun(row);
    if ($("teldlcsv")) $("teldlcsv").disabled = !TEL.rawCsvText;
    if ($("teldlall")) $("teldlall").disabled = !HIST.rows.length || !!TEL.exportingAll;
  }

  function clearTelemetryView() {
    TEL.job = "";
    TEL.local = false;
    TEL.rawCsvText = "";
    TEL.rawPeelText = "";
    TEL.rows = [];
    TEL.layers = [];
    TEL.layerMap = new Map();
    TEL.peelMap = new Map();
    TEL.hasPeel = false;
    TEL.hasIslands = false;
    TEL.hasHeat = false;
    TEL.hasHeatOn = false;
    TEL.hasZ = false;
    TEL.printer = "";
    TEL.pinLayer = null;
    TEL.anoms = [];
    TEL.full = [0, 1];
    TEL.view = [0, 1];
    $("telst").textContent = "No log loaded";
    $("telmsub").textContent = "Select Live or a completed print job, or drop a .csv (+ optional .peel.csv) file here.";
    $("telbadge").hidden = true;
    if ($("telvbadge")) $("telvbadge").hidden = true;
    if ($("teltsplit")) $("teltsplit").hidden = true;
    if ($("telscatpane")) { $("telscatpane").open = false; $("telscatpane").hidden = true; }
    TEL.scatOn = false;
    TEL.scatHover = null;
    for (const id of ["tk-layers", "tk-dur", "tk-cyc", "tk-peak", "tk-dw", "tk-sp", "tk-dl", "tk-stress", "tk-avgstress", "tk-short", "tk-dwtot", "tk-anom"]) {
      if ($(id)) { $(id).textContent = "–"; $(id).className = ""; }
    }
    if ($("tk-range")) $("tk-range").textContent = "";
    $("telanoms").hidden = true;
    $("telanoms").innerHTML = "";
    TEL.detHlOn = false;
    TEL.detLayers = [];
    TEL.detLayerSet = new Set();
    TEL.detReasonMap = new Map();
    TEL.detIdx = -1;
    if ($("teldetach")) { $("teldetach").classList.remove("on"); $("teldetach").hidden = true; $("teldetach").innerHTML = ""; }
    $("telrst").disabled = true;
    $("telpng").disabled = true;
    renderLayerTable();
    updateInspector();
    buildLegends();
    drawAll();
    syncDelBtn();
  }

  async function handleLocalFiles(fileList) {
    const files = Array.from(fileList || []).filter(f => /\.csv(\.gz)?$/i.test(f.name));
    if (!files.length) return;
    let sessTxt = "", peelTxt = "", sessName = "";
    for (const f of files) {
      const txt = (/\.gz$/i.test(f.name) && typeof DecompressionStream === "function" && f.stream)
        ? await new Response(f.stream().pipeThrough(new DecompressionStream("gzip"))).text()
        : await f.text();
      const first = (txt.split(/\r?\n/, 1)[0] || "");
      if (first.includes("t_s") && first.includes("g_min")) {
        sessTxt = txt; sessName = f.name;
        if (!peelTxt && first.includes("peel_peak_deg") && first.includes("peel_stop_deg")) peelTxt = txt;
      } else if (first.includes("peak_deg") && first.includes("stop_deg")) {
        peelTxt = txt;
      }
    }
    if (!sessTxt && peelTxt) { toast("Drop the main session .csv together with .peel.csv", true); return; }
    if (!sessTxt) { toast("Unrecognized CSV format", true); return; }
    TEL.mode = "replay";
    TEL.local = true;
    syncModeUi();
    applyDataset(sessTxt, peelTxt, "Local · " + sessName);
  }

  function mergeJobCsv(sessTxt, peelTxt) {
    if (!sessTxt) return "";
    if (!peelTxt) return sessTxt;
    const sLines = sessTxt.split(/\r?\n/);
    const pLines = peelTxt.split(/\r?\n/);
    if (sLines.length < 2 || pLines.length < 2) return sessTxt;
    const sHdr = splitCsvLine(sLines[0]).map(s => s.trim());
    if (sHdr.includes("peel_peak_deg") && sHdr.includes("peel_stop_deg")) return sessTxt; // already merged
    const iSL = sHdr.indexOf("layer"), iST = sHdr.indexOf("t_s");
    const pHdr = splitCsvLine(pLines[0]).map(s => s.trim());
    const iPL = pHdr.indexOf("layer");
    if (iSL < 0 || iPL < 0) return sessTxt;
    const pCols = [];
    for (let j = 0; j < pHdr.length; j++) if (pHdr[j]) pCols.push({j, name: "peel_" + pHdr[j]});
    if (!pCols.length) return sessTxt;
    const pMap = new Map();
    for (let i = 1; i < pLines.length; i++) {
      const ln = pLines[i].trim();
      if (!ln) continue;
      const c = splitCsvLine(ln);
      const l = parseInt(c[iPL], 10);
      if (Number.isFinite(l) && l > 0) pMap.set(l, pCols.map(pc => c[pc.j] != null ? c[pc.j] : "").join(","));
    }
    if (!pMap.size) return sessTxt;
    const emptyTail = ",".repeat(pCols.length);
    const out = [sLines[0] + "," + pCols.map(pc => pc.name).join(",")];
    for (let i = 1; i < sLines.length; i++) {
      const ln = sLines[i];
      if (!ln) continue;
      const c = splitCsvLine(ln);
      const t = iST >= 0 ? num(c[iST]) : NaN;
      if (!Number.isFinite(t)) { out.push(ln + emptyTail); continue; } // description row
      const l = parseInt(c[iSL], 10) + 1;
      const pRow = pMap.has(l) ? "," + pMap.get(l) : emptyTail;
      out.push(ln + pRow);
    }
    return out.join("\n") + "\n";
  }

  function crc32Bytes(u8) {
    if (!crc32Bytes.tbl) {
      const t = new Uint32Array(256);
      for (let i = 0; i < 256; i++) {
        let c = i;
        for (let k = 0; k < 8; k++) c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
        t[i] = c >>> 0;
      }
      crc32Bytes.tbl = t;
    }
    const tbl = crc32Bytes.tbl;
    let c = 0xffffffff;
    for (let i = 0; i < u8.length; i++) c = tbl[(c ^ u8[i]) & 0xff] ^ (c >>> 8);
    return (c ^ 0xffffffff) >>> 0;
  }

  function buildZipBlob(entries) {
    const enc = new TextEncoder(), parts = [], cds = [];
    let off = 0;
    const now = new Date();
    const dosTime = ((now.getHours() & 31) << 11) | ((now.getMinutes() & 63) << 5) | ((now.getSeconds() >> 1) & 31);
    const dosDate = (((Math.max(1980, now.getFullYear()) - 1980) & 127) << 9) | (((now.getMonth() + 1) & 15) << 5) | (now.getDate() & 31);
    for (const e of entries) {
      const nameB = enc.encode(e.name);
      const dataB = typeof e.data === "string" ? enc.encode(e.data) : e.data;
      const crc = crc32Bytes(dataB);
      const lh = new Uint8Array(30 + nameB.length), lv = new DataView(lh.buffer);
      lv.setUint32(0, 0x04034b50, true); lv.setUint16(4, 20, true);
      lv.setUint16(10, dosTime, true); lv.setUint16(12, dosDate, true);
      lv.setUint32(14, crc, true); lv.setUint32(18, dataB.length, true); lv.setUint32(22, dataB.length, true);
      lv.setUint16(26, nameB.length, true); lh.set(nameB, 30);
      parts.push(lh, dataB);
      const ch = new Uint8Array(46 + nameB.length), cv = new DataView(ch.buffer);
      cv.setUint32(0, 0x02014b50, true); cv.setUint16(4, 20, true); cv.setUint16(6, 20, true);
      cv.setUint16(12, dosTime, true); cv.setUint16(14, dosDate, true);
      cv.setUint32(16, crc, true); cv.setUint32(20, dataB.length, true); cv.setUint32(24, dataB.length, true);
      cv.setUint16(28, nameB.length, true); cv.setUint32(42, off, true); ch.set(nameB, 46);
      cds.push(ch);
      off += lh.length + dataB.length;
    }
    const cdSize = cds.reduce((a, b) => a + b.length, 0);
    const eocd = new Uint8Array(22), ev = new DataView(eocd.buffer);
    ev.setUint32(0, 0x06054b50, true);
    ev.setUint16(8, entries.length, true); ev.setUint16(10, entries.length, true);
    ev.setUint32(12, cdSize, true); ev.setUint32(16, off, true);
    return new Blob([...parts, ...cds, eocd], {type: "application/zip"});
  }

  function downloadBlob(blob, filename) {
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = filename;
    a.click();
    setTimeout(() => URL.revokeObjectURL(url), 4000);
  }

  function exportCurrentCsv() {
    if (!TEL.rawCsvText) return;
    const merged = mergeJobCsv(TEL.rawCsvText, TEL.rawPeelText);
    const base = (TEL.job || "telemetry_log").replace(/\.csv(\.gz)?$/i, "").replace(/[^a-zA-Z0-9._-]+/g, "_");
    downloadBlob(new Blob([merged], {type: "text/csv;charset=utf-8"}), base + ".csv");
    toast(TEL.rawPeelText ? `Downloaded merged CSV (${base}.csv)` : `Downloaded ${base}.csv`);
  }

  async function exportAllLogsZip() {
    if (TEL.exportingAll || !HIST.rows.length) return;
    const btn = $("teldlall");
    TEL.exportingAll = true;
    syncDelBtn();
    const orig = btn ? btn.textContent : "Export All";
    const entries = [];
    let failed = 0;
    try {
      for (let i = 0; i < HIST.rows.length; i++) {
        const r = HIST.rows[i];
        if (btn) btn.textContent = `Exporting ${i + 1}/${HIST.rows.length}…`;
        try {
          const resp = await fetchTextT(SGLOG + encodeURIComponent(r.name), {cache: "no-store"}, 15000);
          if (!resp.ok) { failed++; continue; }
          const sessTxt = resp.text;
          const peelTxt = r.peel ? await fetchPeelText(r.name, 10000) : "";
          entries.push({name: r.name.replace(/\.gz$/i, ""), data: mergeJobCsv(sessTxt, peelTxt)});
        } catch (e) { failed++; }
      }
      if (!entries.length) { toast("No logs could be exported", true); return; }
      const d = new Date(), p2 = n => String(n).padStart(2, "0");
      const stamp = `${d.getFullYear()}${p2(d.getMonth() + 1)}${p2(d.getDate())}_${p2(d.getHours())}${p2(d.getMinutes())}${p2(d.getSeconds())}`;
      const zipName = `telemetry_logs_${stamp}.zip`;
      downloadBlob(buildZipBlob(entries), zipName);
      toast(`Exported ${entries.length} merged log${entries.length === 1 ? "" : "s"} to ${zipName}` + (failed ? ` (${failed} skipped)` : ""));
    } finally {
      TEL.exportingAll = false;
      if (btn) btn.textContent = orig;
      syncDelBtn();
    }
  }

  function exportPng() {
    if (!TEL.rows.length) return;
    const dpr = 2; // 3840px-wide (4K UHD) crisp lossless PNG
    const chartW = 1920, h1 = 520, h2 = 380;
    const pad = 28, cardPad = 18, paneHdrH = 30, legPadT = 14, legRowH = 24, gap = 16;
    const fontSans = cssVar("--font-sans");
    const fontMono = cssVar("--font-mono");

    // Read live GUI theme tokens dynamically (adapts to all 6 Dark/Light themes + Auto)
    const bg = cssVar("--bg"),
          bgMesh = cssVar("--bg-mesh"),
          cardFill = cssVar("--glass-card") || cssVar("--card"),
          card2Fill = cssVar("--glass-card2") || cssVar("--card2"),
          pillFill = cssVar("--glass-pill") || cssVar("--fill1"),
          rim = cssVar("--glass-rim") || cssVar("--line"),
          line = cssVar("--line"),
          input2 = cssVar("--input2") || cssVar("--fill1"),
          ink = cssVar("--ink"),
          ink2 = cssVar("--ink2"),
          muted = cssVar("--muted"),
          knob = cssVar("--knob") || ink,
          accent = cssVar("--accent-bar") || cssVar("--gfill");
    const curThemeName = document.documentElement.dataset.theme || "dark";
    const isLightTheme = curThemeName === "light" || curThemeName === "silver" || curThemeName === "glass-light";

    // Read live GUI KPIs, Time Split, titles & badges dynamically from DOM
    const kpiTiles = Array.from(document.querySelectorAll("#telkpis .tel-krow[data-png-kpi]"))
      .filter(el => !el.hidden)
      .map(el => {
        const valEl = el.querySelector("b");
        return {
          label: (el.getAttribute("data-png-kpi") || "").trim().toUpperCase(),
          value: (valEl ? valEl.textContent : "–").trim(),
          color: valEl ? getComputedStyle(valEl).color : ink
        };
      });

    const tsEl = $("teltsplit");
    const hasTs = !!(tsEl && !tsEl.hidden && $("teltsbar") && $("teltsbar").children.length);
    const tsLabel = ($("teltslbl") ? $("teltslbl").textContent : "Time Split").trim().toUpperCase();
    const tsSegs = hasTs ? Array.from($("teltsbar").children).map(sp => ({
      pct: parseFloat(sp.style.width) || 0,
      color: getComputedStyle(sp).backgroundColor || accent
    })).filter(s => s.pct > 0) : [];
    const tsLeg = hasTs && $("teltsleg") ? Array.from($("teltsleg").children).map(sp => {
      const dot = sp.querySelector("i");
      return {
        color: dot ? getComputedStyle(dot).backgroundColor : accent,
        text: sp.textContent.trim()
      };
    }) : [];

    const readPill = el => {
      if (!el || el.hidden || !el.textContent.trim()) return null;
      const cs = getComputedStyle(el);
      return {text: el.textContent.trim(), bg: cs.backgroundColor, bd: cs.borderColor, fg: cs.color};
    };
    const badgePill = readPill($("telbadge"));
    const winPill = readPill($("telwinlbl"));
    const p2Pill = readPill($("telp2sub"));
    const printerTitle = [$("name") && $("name").textContent.trim(), $("build") && $("build").textContent.trim()].filter(Boolean).join(" · ");
    const kickerEl = $("telstudio") && $("telstudio").querySelector(".cal-head .label");
    const kickerTxt = ((kickerEl ? kickerEl.textContent : "Telemetry & Algorithm Inspector").trim().toUpperCase()) +
      (printerTitle ? "   ·   " + printerTitle : "");
    const p1Title = (($("telp1") && $("telp1").querySelector(".tel-pane-head .label") && $("telp1").querySelector(".tel-pane-head .label").textContent) || "Force Sensor, Geometry & Layer Timing").trim();
    const p2Title = (($("telp2") && $("telp2").querySelector(".tel-pane-head .label") && $("telp2").querySelector(".tel-pane-head .label").textContent) || "Algorithms — Tilt Speeds, Dynamic Tilt, Dynamic Lift & System").trim();

    const active1 = SERIES.filter(s => s.p === 1 && s.on && seriesHasData(s));
    const active2 = SERIES.filter(s => s.p === 2 && s.on && seriesHasData(s));
    const shortTip = tip => {
      const i = tip.indexOf(". ");
      return i > 0 ? tip.slice(0, i) : tip.replace(/\.$/, "");
    };
    const legCols = 2;
    const legH1 = active1.length ? legPadT + Math.ceil(active1.length / legCols) * legRowH + 8 : 8;
    const legH2 = active2.length ? legPadT + Math.ceil(active2.length / legCols) * legRowH + 8 : 8;
    const showAnom = $("telanomon").checked;
    const showStg = $("telstg").checked;
    const footH = (showAnom || showStg) ? 42 : 0;

    const kpiH = kpiTiles.length ? 64 : 0;
    const tsH = hasTs ? 44 : 0;
    const hdrInnerH = 74 + (kpiH ? 14 + kpiH : 0) + (tsH ? 12 + tsH : 0);
    const hdrCardH = cardPad + hdrInnerH + cardPad;
    const card1H = cardPad + paneHdrH + h1 + legH1 + cardPad;
    const card2H = cardPad + paneHdrH + h2 + legH2 + cardPad;
    const totalW = chartW + cardPad * 2 + pad * 2;
    const totalH = pad + hdrCardH + gap + card1H + gap + card2H + (footH ? gap + footH : 0) + pad;

    // Render both charts at 4K HiDPI onto clean offscreen canvases
    const oc1 = document.createElement("canvas");
    const oc2 = document.createElement("canvas");
    drawPane(1, {cv: oc1, w: chartW, h: h1, dpr});
    drawPane(2, {cv: oc2, w: chartW, h: h2, dpr});

    const out = document.createElement("canvas");
    out.width = Math.round(totalW * dpr);
    out.height = Math.round(totalH * dpr);
    const ctx = out.getContext("2d");
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);

    const rrectPath = (x, y, w, h, r) => {
      ctx.beginPath();
      if (ctx.roundRect) ctx.roundRect(x, y, w, h, r);
      else ctx.rect(x, y, w, h);
    };
    const fillRoundRect = (x, y, w, h, r, fill, stroke) => {
      rrectPath(x, y, w, h, r);
      if (fill) { ctx.fillStyle = fill; ctx.fill(); }
      if (stroke) { ctx.strokeStyle = stroke; ctx.lineWidth = 1; ctx.stroke(); }
    };
    const drawGlassCard = (x, y, w, h, r, fill, border, elevate = true) => {
      if (elevate) {
        ctx.save();
        ctx.shadowColor = SGChartFx.rgba(ink, isLightTheme ? 0.09 : 0.36);
        ctx.shadowBlur = isLightTheme ? 18 : 24;
        ctx.shadowOffsetY = isLightTheme ? 6 : 10;
        fillRoundRect(x, y, w, h, r, fill, null);
        ctx.restore();
        fillRoundRect(x, y, w, h, r, null, border);
      } else {
        fillRoundRect(x, y, w, h, r, fill, border);
      }
      // Subtle top specular highlight matching --glass-spec-soft
      ctx.save();
      rrectPath(x + 1, y + 1, w - 2, h - 2, Math.max(0, r - 1));
      ctx.clip();
      const sg = ctx.createLinearGradient(x, y, x, y + 26);
      sg.addColorStop(0, SGChartFx.rgba(knob, isLightTheme ? 0.55 : 0.08));
      sg.addColorStop(1, SGChartFx.rgba(knob, 0));
      ctx.fillStyle = sg;
      ctx.fillRect(x, y, w, 26);
      ctx.restore();
    };
    const fitText = (txt, maxW) => {
      if (ctx.measureText(txt).width <= maxW) return txt;
      let lo = 0, hi = txt.length;
      while (lo < hi) {
        const m = (lo + hi + 1) >> 1;
        if (ctx.measureText(txt.slice(0, m) + "…").width <= maxW) lo = m; else hi = m - 1;
      }
      return txt.slice(0, Math.max(0, lo)) + "…";
    };
    const drawPill = (rightX, yCenter, text, fill, stroke, fg, fnt) => {
      ctx.font = fnt || ("600 12px " + fontSans);
      const tw = ctx.measureText(text).width;
      const pw = Math.ceil(tw) + 20, ph = 24;
      const x = rightX - pw, y = yCenter - ph / 2;
      fillRoundRect(x, y, pw, ph, ph / 2, fill || pillFill, stroke || line);
      ctx.fillStyle = fg || ink2;
      ctx.textAlign = "center";
      ctx.fillText(text, x + pw / 2, yCenter + 4.2);
      return x;
    };

    // Paint exact active theme backdrop directly from CSS --bg-mesh (linear + radial layers)
    ctx.fillStyle = bg;
    ctx.fillRect(0, 0, totalW, totalH);
    const linM = bgMesh && bgMesh.match(/linear-gradient\(([^)]+)\)/);
    if (linM) {
      const stops = linM[1].match(/(?:#[0-9a-fA-F]{3,8}|rgba?\([^)]+\))(?:\s+[\d.]+%)?/g);
      if (stops && stops.length >= 2) {
        const lg = ctx.createLinearGradient(0, 0, totalW * 0.28, totalH);
        stops.forEach((st, idx) => {
          const pm = st.match(/([\d.]+)%/);
          const col = st.replace(/\s+[\d.]+%$/, "").trim();
          const pos = pm ? Math.max(0, Math.min(1, parseFloat(pm[1]) / 100)) : idx / (stops.length - 1);
          try { lg.addColorStop(pos, col); } catch (e) {}
        });
        ctx.fillStyle = lg;
        ctx.fillRect(0, 0, totalW, totalH);
      }
    }
    if (bgMesh) {
      const radRe = /radial-gradient\(\s*([\d.]+)%\s+([\d.]+)%\s+at\s+([\d.]+)%\s+([\d.]+)%\s*,\s*(rgba?\([^)]+\)|#[0-9a-fA-F]{3,8})/g;
      let rm;
      while ((rm = radRe.exec(bgMesh)) !== null) {
        const rx = totalW * parseFloat(rm[1]) / 100, ry = totalH * parseFloat(rm[2]) / 100;
        const cx = totalW * parseFloat(rm[3]) / 100, cy = totalH * parseFloat(rm[4]) / 100;
        const rMax = Math.max(rx, ry);
        const rg = ctx.createRadialGradient(cx, cy, 0, cx, cy, rMax);
        try {
          rg.addColorStop(0, rm[5]);
          rg.addColorStop(0.62, SGChartFx.rgba(rm[5], 0));
          rg.addColorStop(1, SGChartFx.rgba(rm[5], 0));
          ctx.fillStyle = rg;
          ctx.fillRect(0, 0, totalW, totalH);
        } catch (e) {}
      }
    }

    // 1. Frosted Header + Live KPI Tiles + Time Split Card
    const cardX = pad, cardW = chartW + cardPad * 2;
    let curY = pad;
    drawGlassCard(cardX, curY, cardW, hdrCardH, 14, cardFill, rim);

    const hx = cardX + cardPad, hRight = cardX + cardW - cardPad;
    let hy = curY + cardPad;

    // Header kicker + right pills (badge + range)
    ctx.fillStyle = ink2;
    ctx.font = "600 11.5px " + fontSans;
    ctx.textAlign = "left";
    ctx.fillText(kickerTxt, hx, hy + 12);

    const rangeStr = TEL.xmode === "layer"
      ? `Range: L${Math.floor(TEL.view[0])} – L${Math.ceil(TEL.view[1])}`
      : `Range: ${fmtClk(TEL.view[0])} – ${fmtClk(TEL.view[1])}`;
    let pxR = hRight;
    pxR = drawPill(pxR, hy + 16, rangeStr, pillFill, line, ink2, "600 12px " + fontMono) - 8;
    if (winPill && winPill.text !== "No log loaded") {
      pxR = drawPill(pxR, hy + 16, winPill.text, winPill.bg, winPill.bd, winPill.fg) - 8;
    }
    if (badgePill) {
      pxR = drawPill(pxR, hy + 16, badgePill.text, badgePill.bg, badgePill.bd, badgePill.fg) - 8;
    }

    // Job title & subtitle
    ctx.fillStyle = ink;
    ctx.font = "700 22px " + fontSans;
    ctx.textAlign = "left";
    ctx.fillText(fitText($("telst").textContent || "Print Telemetry", Math.max(240, pxR - hx - 12)), hx, hy + 40);

    ctx.fillStyle = muted;
    ctx.font = "400 13px " + fontSans;
    ctx.fillText(fitText($("telmsub").textContent || "", chartW), hx, hy + 62);
    hy += 74;

    // Live KPI Tiles (dynamic 1:1 from #telkpis .stat)
    if (kpiTiles.length) {
      hy += 14;
      const kGap = 10;
      const tileW = (chartW - kGap * (kpiTiles.length - 1)) / kpiTiles.length;
      for (let i = 0; i < kpiTiles.length; i++) {
        const k = kpiTiles[i], tx = hx + i * (tileW + kGap);
        drawGlassCard(tx, hy, tileW, kpiH, 9, card2Fill, line, false);
        ctx.fillStyle = muted;
        ctx.font = "600 10.5px " + fontSans;
        ctx.textAlign = "left";
        ctx.fillText(fitText(k.label, tileW - 22), tx + 12, hy + 22);
        ctx.fillStyle = k.color || ink;
        ctx.font = "600 15.5px " + fontSans;
        ctx.fillText(fitText(k.value, tileW - 22), tx + 12, hy + 46);
      }
      hy += kpiH;
    }

    // Live Time Split Bar (dynamic 1:1 from #teltsplit)
    if (hasTs) {
      hy += 12;
      drawGlassCard(hx, hy, chartW, tsH, 9, card2Fill, line, false);
      ctx.fillStyle = muted;
      ctx.font = "600 11px " + fontSans;
      ctx.textAlign = "left";
      ctx.fillText(tsLabel, hx + 14, hy + 26);

      // Measure legend width on the right so bar fills the middle cleanly
      ctx.font = "500 12.5px " + fontSans;
      let legW = 0;
      for (const it of tsLeg) legW += 16 + ctx.measureText(it.text).width + 18;
      const barX = hx + 96, barW = Math.max(240, chartW - 96 - legW - 24), barY = hy + 16, barH = 12;
      fillRoundRect(barX, barY, barW, barH, barH / 2, input2, line);

      // Segmented glossy pills inside bar
      const innerW = barW - 4 - Math.max(0, tsSegs.length - 1) * 3;
      let sx = barX + 2;
      const sumPct = tsSegs.reduce((a, s) => a + s.pct, 0) || 100;
      for (const seg of tsSegs) {
        const sw = Math.max(6, (innerW * seg.pct) / sumPct);
        fillRoundRect(sx, barY + 2, sw, barH - 4, (barH - 4) / 2, seg.color, null);
        sx += sw + 3;
      }

      // Legend items on right
      let lx = barX + barW + 18;
      for (const it of tsLeg) {
        ctx.beginPath();
        ctx.arc(lx + 4, hy + 22, 4.5, 0, Math.PI * 2);
        ctx.fillStyle = it.color;
        ctx.fill();
        ctx.fillStyle = ink2;
        ctx.font = "500 12.5px " + fontSans;
        ctx.textAlign = "left";
        ctx.fillText(it.text, lx + 14, hy + 26);
        lx += 16 + ctx.measureText(it.text).width + 18;
      }
    }

    // 2. Helper to draw a Frosted Glass Chart Card + modern legend pills underneath
    const drawCard = (yTop, title, rightPill, subRight, chartCanvas, chH, seriesList) => {
      const legH = seriesList.length ? legPadT + Math.ceil(seriesList.length / legCols) * legRowH + 8 : 8;
      const cardH = cardPad + paneHdrH + chH + legH + cardPad;
      drawGlassCard(cardX, yTop, cardW, cardH, 14, cardFill, rim);

      // Pane header
      ctx.fillStyle = ink2;
      ctx.font = "600 12px " + fontSans;
      ctx.textAlign = "left";
      ctx.fillText(title.toUpperCase(), cardX + cardPad, yTop + cardPad + 14);
      if (rightPill) {
        drawPill(cardX + cardW - cardPad, yTop + cardPad + 10, rightPill.text, rightPill.bg, rightPill.bd, rightPill.fg);
      } else if (subRight) {
        ctx.fillStyle = muted;
        ctx.font = "500 12px " + fontSans;
        ctx.textAlign = "right";
        ctx.fillText(subRight, cardX + cardW - cardPad, yTop + cardPad + 14);
      }

      // High-res chart canvas with rounded corners (--r-md)
      const cx = cardX + cardPad, cy = yTop + cardPad + paneHdrH;
      ctx.save();
      rrectPath(cx, cy, chartW, chH, 10);
      ctx.clip();
      ctx.drawImage(chartCanvas, 0, 0, chartCanvas.width, chartCanvas.height, cx, cy, chartW, chH);
      ctx.restore();
      rrectPath(cx + 0.5, cy + 0.5, chartW - 1, chH - 1, 10);
      ctx.strokeStyle = line;
      ctx.lineWidth = 1;
      ctx.stroke();

      // Legend & descriptions underneath
      const colW = (chartW - 24) / legCols;
      const ly0 = cy + chH + legPadT;
      for (let i = 0; i < seriesList.length; i++) {
        const s = seriesList[i];
        const col = i % legCols, row = Math.floor(i / legCols);
        const lx = cx + col * (colW + 24);
        const ly = ly0 + row * legRowH + 14;
        const scol = cssVar(s.c);

        // Glowing swatch dot matching .tel-sw
        ctx.beginPath();
        ctx.arc(lx + 5, ly - 4, 4.5, 0, Math.PI * 2);
        ctx.fillStyle = scol;
        ctx.fill();

        // Series name + unit
        const nameTxt = s.name + (s.u ? ` (${s.u})` : "");
        ctx.font = "700 12.5px " + fontSans;
        ctx.fillStyle = scol;
        ctx.textAlign = "left";
        ctx.fillText(nameTxt, lx + 16, ly);
        const nameW = ctx.measureText(nameTxt).width;

        // Description
        const descX = lx + 16 + nameW + 8;
        const maxDescW = lx + colW - descX;
        if (maxDescW > 40) {
          ctx.font = "400 12px " + fontSans;
          ctx.fillStyle = ink2;
          ctx.fillText(fitText("— " + shortTip(s.tip), maxDescW), descX, ly);
        }
      }
      return yTop + cardH;
    };

    const optFlags = [
      $("telenv").checked ? "40Hz Min/Max envelope" : "",
      showStg ? "Stage shading" : "",
      showAnom ? "Anomaly ticks" : ""
    ].filter(Boolean).join(" · ");

    curY += hdrCardH + gap;
    curY = drawCard(curY, p1Title, null, optFlags, oc1, h1, active1);
    curY += gap;
    curY = drawCard(curY, p2Title, p2Pill, "Synchronized timeline", oc2, h2, active2);

    // 3. Frosted Footer key for Anomalies & Stage Shading
    if (footH) {
      curY += gap;
      drawGlassCard(cardX, curY, cardW, footH, 10, cardFill, rim);
      let fx = cardX + cardPad;
      const fy = curY + 25;
      const drawKey = (label, items) => {
        ctx.font = "600 11.5px " + fontSans;
        ctx.fillStyle = muted;
        ctx.textAlign = "left";
        ctx.fillText(label, fx, fy);
        fx += ctx.measureText(label).width + 10;
        for (const [colVar, text] of items) {
          fillRoundRect(fx, fy - 9, 10, 10, 3, cssVar(colVar), null);
          fx += 14;
          ctx.font = "500 12px " + fontSans;
          ctx.fillStyle = ink2;
          ctx.fillText(text, fx, fy);
          fx += ctx.measureText(text).width + 16;
        }
        fx += 14;
      };
      if (showAnom) {
        drawKey("ANOMALIES:", [
          ["--cblue", "Slowing ↓ (DL / Auto-Slow)"],
          ["--warn", "Max Wait"],
          ["--pu", "No-Peel Alert"]
        ]);
      }
      if (showStg) {
        drawKey("STAGES:", [
          ["--st0", "Lift / Release"],
          ["--st1", "Drop / Retract"],
          ["--st2", "Wait"],
          ["--st3", "Exposure"],
          ["--st4", "Rest"]
        ]);
      }
    }

    const fname = (TEL.job || "telemetry").replace(/\.csv(\.gz)?$/i, "") + "_telemetry.png";
    if (out.toBlob) {
      out.toBlob(blob => {
        if (!blob) return;
        const url = URL.createObjectURL(blob);
        const a = document.createElement("a");
        a.href = url;
        a.download = fname;
        a.click();
        setTimeout(() => URL.revokeObjectURL(url), 5000);
      }, "image/png");
    } else {
      const a = document.createElement("a");
      a.href = out.toDataURL("image/png");
      a.download = fname;
      a.click();
    }
  }

  function syncModeUi() {
    $("telmlive").classList.toggle("on", TEL.mode === "live");
    $("telmrep").classList.toggle("on", TEL.mode === "replay");
    $("telfollowwrap").hidden = TEL.mode !== "live";
    $("teljob").disabled = TEL.mode === "live";
    syncDelBtn();
    if (TEL.liveTimer) { clearInterval(TEL.liveTimer); TEL.liveTimer = 0; }
    if (TEL.mode === "live") {
      pollLive();
      TEL.liveTimer = setInterval(pollLive, 15000);
    }
  }

  // ---------- Wire UI Controls ----------
  bindChartEvents(1);
  bindChartEvents(2);

  $("telsrc").addEventListener("click", e => {
    const b = e.target.closest("button[data-m]");
    if (!b || b.dataset.m === TEL.mode) return;
    TEL.mode = b.dataset.m;
    syncModeUi();
    if (TEL.mode === "replay" && $("teljob").value) loadJobByName($("teljob").value, false);
  });

  $("teljob").addEventListener("change", () => {
    if ($("teljob").value) { TEL.mode = "replay"; syncModeUi(); loadJobByName($("teljob").value, false); }
  });
  $("telrel").addEventListener("click", async () => {
    await loadHistory();
    refreshJobDropdown();
    if (TEL.mode === "live") pollLive();
    else if ($("teljob").value) loadJobByName($("teljob").value, false);
  });
  $("telfile").addEventListener("change", e => { handleLocalFiles(e.target.files); e.target.value = ""; });
  $("teldel").addEventListener("click", async () => {
    const name = TEL.job || ($("teljob") ? $("teljob").value : "");
    const row = HIST.rows.find(r => r.name === name);
    if (!name || TEL.local || TEL.mode === "live" || !row) return;
    if (hRun(row)) { toast("Cannot delete the currently running print log", true); return; }
    const freed = fmtSize(row.size + (row.tl || 0));
    if (!await ask({
      title: "Delete job log?",
      body: `<b>${esc(row.stem)}</b>${row.tl ? " and its time-lapse" : ""} will be deleted from the printer (${freed} freed). This cannot be undone. The print file is not touched.`,
      ok: "Delete",
      danger: true
    })) return;
    try {
      const r = await helper("/api/logdel", name);
      HIST.sel.delete(name);
      toast(`Deleted ${r.deleted} job log${r.deleted === 1 ? "" : "s"}` + (r.skipped ? `, ${r.skipped} skipped` : ""));
      await loadHistory();
      refreshJobDropdown();
      if (HIST.rows.length) {
        const next = HIST.rows[0].name;
        $("teljob").value = next;
        await loadJobByName(next, false);
      } else {
        clearTelemetryView();
      }
    } catch (e) { toast("Delete failed: " + e.message, true); }
  });

  const studio = $("telstudio");
  studio.addEventListener("dragover", e => { if (e.dataTransfer && e.dataTransfer.types.includes("Files")) { e.preventDefault(); studio.classList.add("tel-drop"); } });
  studio.addEventListener("dragleave", () => studio.classList.remove("tel-drop"));
  studio.addEventListener("drop", e => {
    studio.classList.remove("tel-drop");
    if (e.dataTransfer && e.dataTransfer.files && e.dataTransfer.files.length) { e.preventDefault(); handleLocalFiles(e.dataTransfer.files); }
  });

  $("telxmode").addEventListener("click", e => {
    const b = e.target.closest("button[data-x]");
    if (!b || b.dataset.x === TEL.xmode) return;
    TEL.xmode = b.dataset.x;
    for (const x of $("telxmode").querySelectorAll("button")) x.classList.toggle("on", x === b);
    computeBounds();
    TEL.view = [TEL.full[0], TEL.full[1]];
    drawAll();
  });

  $("telpre").addEventListener("click", e => {
    const b = e.target.closest("button[data-p]");
    if (!b) return;
    TEL.preset = b.dataset.p;
    for (const x of $("telpre").querySelectorAll("button")) x.classList.toggle("on", x === b);
    const onSet = new Set(PRESETS[TEL.preset] || PRESETS.all);
    for (const s of SERIES) s.on = onSet.has(s.id);
    buildLegends();
    drawAll();
  });

  const ovIds = ["telstg", "telfill", "telmm", "teldl", "telenv", "telanomon"];
  const syncOvCount = () => {
    const cnt = $("telovcnt");
    if (!cnt) return;
    let n = 0;
    for (const id of ovIds) if ($(id) && $(id).checked) n++;
    cnt.textContent = String(n);
  };
  for (const [id, key, defOn, redraw] of [
    ["telstg",    "sgTelStages",  true,  true],
    ["telenv",    "sgTelEnv",     true,  true],
    ["telanomon", "sgTelAnom",    true,  true],
    ["telfollow", "sgTelFollow",  true,  false],
    ["telmm",     "sgTelMarkers", true,  true]
  ]) {
    const el = $(id);
    if (!el) continue;
    try {
      const saved = localStorage.getItem(key);
      el.checked = saved === null ? defOn : saved === "1";
    } catch (e) { el.checked = defOn; }
    el.addEventListener("change", () => {
      try { localStorage.setItem(key, el.checked ? "1" : "0"); } catch (e) {}
      syncOvCount();
      if (redraw) drawAll();
    });
  }
  if ($("teldl")) {
    $("teldl").checked = typeof CDL_ON !== "undefined" ? CDL_ON : true;
    $("teldl").addEventListener("change", () => { setDlLimitOn($("teldl").checked); syncOvCount(); });
  }
  if ($("telfill")) {
    $("telfill").checked = typeof CFILL_ON !== "undefined" ? CFILL_ON : true;
    $("telfill").addEventListener("change", () => { setForceFillOn($("telfill").checked); syncOvCount(); });
  }
  syncOvCount();

  // Popovers for Overlays & Export
  const telPops = [["telovbtn", "telovpop"], ["telexpbtn", "telexppop"]];
  const closeTelPops = exceptPop => {
    for (const [bid, pid] of telPops) {
      const b = $(bid), p = $(pid);
      if (p && p !== exceptPop) { p.hidden = true; if (b) b.setAttribute("aria-expanded", "false"); }
    }
  };
  for (const [bid, pid] of telPops) {
    const b = $(bid), p = $(pid);
    if (!b || !p) continue;
    b.addEventListener("click", e => {
      e.stopPropagation();
      const open = p.hidden;
      closeTelPops(p);
      p.hidden = !open;
      b.setAttribute("aria-expanded", open ? "true" : "false");
    });
  }
  document.addEventListener("click", e => {
    if (!e.target.closest(".tel-popwrap")) closeTelPops(null);
  });
  document.addEventListener("keydown", e => { if (e.key === "Escape") closeTelPops(null); });
  for (const id of ["teldlcsv", "teldlall", "telpng"]) {
    if ($(id)) $(id).addEventListener("click", () => closeTelPops(null));
  }
  window._telRedraw = () => { syncOvCount(); drawAll(); };
  $("telrst").addEventListener("click", () => { TEL.view = [TEL.full[0], TEL.full[1]]; drawAll(); });
  if ($("teldlcsv")) $("teldlcsv").addEventListener("click", exportCurrentCsv);
  if ($("teldlall")) $("teldlall").addEventListener("click", exportAllLogsZip);
  $("telpng").addEventListener("click", exportPng);

  if ($("telscatpane")) {
    $("telscatpane").addEventListener("toggle", () => {
      TEL.scatOn = $("telscatpane").open;
      if (TEL.scatOn) drawScatter();
      else if ($("telscatsub")) $("telscatsub").textContent = "Click to expand scatter plot";
    });
  }
  if ($("telscat")) {
    const scv = $("telscat");
    const findHit = e => {
      const r = scv.getBoundingClientRect();
      const mx = e.clientX - r.left, my = e.clientY - r.top;
      let best = null, bestD = 144; // 12px radius
      for (const p of TEL.scatPts) {
        const d = (p.x - mx) * (p.x - mx) + (p.y - my) * (p.y - my);
        if (d < bestD) { bestD = d; best = p.l; }
      }
      return best;
    };
    scv.addEventListener("pointermove", e => {
      const hit = findHit(e);
      if (hit !== TEL.scatHover) { TEL.scatHover = hit; drawScatter(); }
    });
    scv.addEventListener("pointerleave", () => {
      if (TEL.scatHover) { TEL.scatHover = null; drawScatter(); }
    });
    scv.addEventListener("click", e => {
      const hit = findHit(e);
      if (hit) zoomToLayer(hit.layer, 4);
    });
  }

  if ($("telcmpbtn")) {
    $("telcmpbtn").addEventListener("click", () => {
      if (TEL.cmpOn) { clearCompare(); return; }
      TEL.cmpOn = true;
      $("telcmpbtn").classList.add("primary");
      refreshCmpDropdown();
      $("telcmpsel").hidden = false;
    });
  }
  if ($("telcmpsel")) {
    $("telcmpsel").addEventListener("change", () => loadCompareJob($("telcmpsel").value));
  }

  window.addEventListener("keydown", e => {
    if (curTab !== "telemetry" || !TEL.layers.length) return;
    const tag = (e.target && e.target.tagName) || "";
    if (tag === "INPUT" || tag === "SELECT" || tag === "TEXTAREA" || document.querySelector("dialog[open]")) return;
    if (e.key === "ArrowLeft") {
      e.preventDefault();
      if (TEL.detHlOn && TEL.detLayers.length) stepDetachLayer(-1);
      else $("telprev").click();
    } else if (e.key === "ArrowRight") {
      e.preventDefault();
      if (TEL.detHlOn && TEL.detLayers.length) stepDetachLayer(1);
      else $("telnext").click();
    } else if (e.key === "Escape" || e.key === "0") {
      const isZoomed = TEL.view[0] > TEL.full[0] + 0.01 || TEL.view[1] < TEL.full[1] - 0.01;
      if (isZoomed) { TEL.view = [TEL.full[0], TEL.full[1]]; drawAll(); }
      else if (TEL.pinLayer !== null) { TEL.pinLayer = null; updateInspector(); renderLayerTable(); drawAll(); }
    } else if ((e.key === "t" || e.key === "T") && TEL.xmode !== "time") {
      $("telxtime").click();
    } else if ((e.key === "l" || e.key === "L") && TEL.xmode !== "layer") {
      $("telxlayer").click();
    } else if (e.key === "+" || e.key === "=" || e.key === "-") {
      const f = e.key === "-" ? 1.4 : 0.7;
      const [v0, v1] = TEL.view, [f0, f1] = TEL.full;
      const mid = (v0 + v1) / 2;
      const span = Math.max(TEL.xmode === "layer" ? 2 : 5, Math.min(f1 - f0, (v1 - v0) * f));
      let n0 = mid - span / 2, n1 = mid + span / 2;
      if (n0 < f0) { n0 = f0; n1 = Math.min(f1, n0 + span); }
      if (n1 > f1) { n1 = f1; n0 = Math.max(f0, n1 - span); }
      TEL.view = [n0, n1];
      drawAll();
    }
  });

  for (const lid of ["telleg1", "telleg2"]) {
    const legEl = $(lid);
    legEl.addEventListener("click", e => {
      const b = e.target.closest("button[data-sid]");
      if (!b) return;
      const s = SERIES.find(x => x.id === b.dataset.sid);
      if (!s) return;
      s.on = !s.on;
      b.classList.toggle("off", !s.on);
      if (!s.on && TEL.hoverSeries === s.id) TEL.hoverSeries = null;
      drawAll();
    });
    legEl.addEventListener("mouseover", e => {
      const b = e.target.closest("button[data-sid]");
      const next = b && !b.classList.contains("off") && !b.classList.contains("na") ? b.dataset.sid : null;
      if (next !== TEL.hoverSeries) { TEL.hoverSeries = next; drawAll(); }
    });
    legEl.addEventListener("mouseleave", () => {
      if (TEL.hoverSeries !== null) { TEL.hoverSeries = null; drawAll(); }
    });
  }

  $("telanoms").addEventListener("click", e => {
    const b = e.target.closest("button[data-ai]");
    if (!b) return;
    const a = TEL.anoms[+b.dataset.ai];
    if (!a) return;
    let targetL = a.layer;
    if (a.list && a.list.length > 1) {
      targetL = a.list[a.idx % a.list.length].layer;
      a.idx = (a.idx + 1) % a.list.length;
      b.textContent = b.textContent.replace(/\(L\d+\)/, `(L${a.list[a.idx].layer})`);
    }
    zoomToLayer(targetL, 5);
  });

  function stepDetachLayer(dir) {
    if (!TEL.detLayers.length) return;
    if (!TEL.detHlOn) {
      TEL.detHlOn = true;
      const box = $("teldetach");
      if (box) box.classList.add("on");
      const hlb = box && box.querySelector('button[data-det="hl"]');
      if (hlb) hlb.classList.add("danger");
    }
    if (TEL.detIdx < 0) TEL.detIdx = dir < 0 ? TEL.detLayers.length - 1 : 0;
    else TEL.detIdx = (TEL.detIdx + (dir > 0 ? 1 : -1) + TEL.detLayers.length) % TEL.detLayers.length;
    const targetL = TEL.detLayers[TEL.detIdx];
    if ($("teldetpos")) $("teldetpos").textContent = `L${targetL} (${TEL.detIdx + 1}/${TEL.detLayers.length})`;
    const why = $("teldetwhy");
    if (why) {
      const reasons = TEL.detReasonMap.get(targetL) || [];
      why.innerHTML = reasons.length ? `<b>L${targetL} detected:</b> ${esc(reasons.join(" · "))}` : "";
      why.hidden = !reasons.length;
    }
    zoomToLayer(targetL, 5);
  }

  if ($("teldetach")) {
    $("teldetach").addEventListener("click", e => {
      if (!TEL.detLayers.length) return;
      const b = e.target.closest("button[data-det]");
      const act = b ? b.dataset.det : "hl";
      if (act === "prev" || act === "next") {
        stepDetachLayer(act === "next" ? 1 : -1);
      } else {
        TEL.detHlOn = !TEL.detHlOn;
        const box = $("teldetach");
        box.classList.toggle("on", TEL.detHlOn);
        const hlb = box.querySelector('button[data-det="hl"]');
        if (hlb) hlb.classList.toggle("danger", TEL.detHlOn);
        if (!TEL.detHlOn && $("teldetwhy")) $("teldetwhy").hidden = true;
        drawAll();
      }
    });
  }

  if ($("teljump")) {
    const doJump = () => {
      const v = parseInt($("teljump").value, 10);
      if (!Number.isFinite(v) || !TEL.layers.length) return;
      const clamped = Math.max(TEL.layers[0].layer, Math.min(TEL.layers[TEL.layers.length - 1].layer, v));
      zoomToLayer(clamped, 4);
    };
    $("teljump").addEventListener("keydown", e => { if (e.key === "Enter") { e.preventDefault(); doJump(); $("teljump").blur(); } });
    $("teljump").addEventListener("change", doJump);
  }

  $("telprev").addEventListener("click", () => {
    if (!TEL.layers.length) return;
    const cur = TEL.pinLayer !== null ? TEL.pinLayer : TEL.layers[TEL.layers.length - 1].layer;
    const i = TEL.layers.findIndex(l => l.layer === cur);
    const next = TEL.layers[Math.max(0, (i < 0 ? 0 : i - 1))];
    if (next) zoomToLayer(next.layer, 4);
  });
  $("telnext").addEventListener("click", () => {
    if (!TEL.layers.length) return;
    const cur = TEL.pinLayer !== null ? TEL.pinLayer : TEL.layers[0].layer;
    const i = TEL.layers.findIndex(l => l.layer === cur);
    const next = TEL.layers[Math.min(TEL.layers.length - 1, (i < 0 ? 0 : i + 1))];
    if (next) zoomToLayer(next.layer, 4);
  });
  $("telzooml").addEventListener("click", () => {
    if (TEL.pinLayer !== null) zoomToLayer(TEL.pinLayer, 1);
    else if (TEL.layers.length) zoomToLayer(TEL.layers[TEL.layers.length - 1].layer, 1);
  });
  $("telunpin").addEventListener("click", () => { TEL.pinLayer = null; updateInspector(); renderLayerTable(); drawAll(); });

  $("teltblfilt").addEventListener("click", e => {
    const b = e.target.closest("button[data-f]");
    if (!b) return;
    TEL.tblFilt = b.dataset.f;
    for (const x of $("teltblfilt").querySelectorAll("button")) x.classList.toggle("on", x === b);
    renderLayerTable();
  });
  $("teltblbody").addEventListener("click", e => {
    const tr = e.target.closest("tr[data-l]");
    if (!tr) return;
    zoomToLayer(+tr.dataset.l, 3);
    $("telp1").scrollIntoView({behavior: "smooth", block: "nearest"});
  });

  // ---------- Full-screen Top Telemetry Chart (native Fullscreen API + iOS/PWA viewport fallback) ----------
  const TEL_FS = {parent: null, next: null};
  function telFsIsOn() {
    const st = $("telstage");
    const fse = document.fullscreenElement || document.webkitFullscreenElement;
    return !!st && (fse === st || st.classList.contains("tel-fs"));
  }
  function telFsRedraw() {
    requestAnimationFrame(() => { drawAll(); setTimeout(drawAll, 140); });
  }
  function telFsSync() {
    const on = telFsIsOn();
    for (const id of ["telfs", "telp1fs"]) {
      const b = $(id);
      if (b) b.setAttribute("aria-pressed", String(on));
    }
    if (on && $("telfsrst") && $("telrst")) $("telfsrst").disabled = $("telrst").disabled;
    telFsRedraw();
  }
  function telFsCss(on) {
    const st = $("telstage");
    if (!st) return;
    if (on && !st.classList.contains("tel-fs")) {
      TEL_FS.parent = st.parentNode; TEL_FS.next = st.nextSibling;
      document.body.appendChild(st);
      st.classList.add("tel-fs");
      document.body.style.overflow = "hidden";
    } else if (!on && st.classList.contains("tel-fs")) {
      st.classList.remove("tel-fs");
      if (TEL_FS.parent) TEL_FS.parent.insertBefore(st, TEL_FS.next);
      TEL_FS.parent = TEL_FS.next = null;
      document.body.style.overflow = "";
    }
    telFsSync();
  }
  function telFsExit() {
    const st = $("telstage");
    const fse = document.fullscreenElement || document.webkitFullscreenElement;
    if (st && fse === st) {
      if (document.exitFullscreen) document.exitFullscreen().catch(() => {});
      else if (document.webkitExitFullscreen) document.webkitExitFullscreen();
    }
    if (st && st.classList.contains("tel-fs")) telFsCss(false);
  }
  function telFsEnter() {
    const st = $("telstage");
    if (!st) return;
    if (typeof st.requestFullscreen === "function") st.requestFullscreen().catch(() => telFsCss(true));
    else if (typeof st.webkitRequestFullscreen === "function") { try { st.webkitRequestFullscreen(); } catch (e) { telFsCss(true); } }
    else telFsCss(true);
  }
  function telFsToggle() { if (telFsIsOn()) telFsExit(); else telFsEnter(); }
  for (const id of ["telfs", "telp1fs"]) { if ($(id)) $(id).addEventListener("click", telFsToggle); }
  if ($("telwavetog")) $("telwavetog").addEventListener("click", () => {
    TEL.wavePipOn = !TEL.wavePipOn;
    try { localStorage.setItem("sgTelWavePip", TEL.wavePipOn ? "1" : "0"); } catch (e) {}
    updateWavePip(TEL.lastInspLayer);
  });
  if ($("telfsexit")) $("telfsexit").addEventListener("click", telFsExit);
  if ($("telfsrst")) $("telfsrst").addEventListener("click", () => { if ($("telrst")) $("telrst").click(); });
  document.addEventListener("fullscreenchange", () => { if ($("telstage")) telFsSync(); });
  document.addEventListener("webkitfullscreenchange", () => { if ($("telstage")) telFsSync(); });
  document.addEventListener("keydown", e => { if (e.key === "Escape" && $("telstage") && $("telstage").classList.contains("tel-fs")) telFsCss(false); });

  window.addEventListener("resize", () => { if (curTab === "telemetry" || telFsIsOn()) drawAll(); });
  document.addEventListener("visibilitychange", () => {
    if (document.visibilityState === "visible" && TEL.mode === "live" && curTab === "telemetry") pollLive(true);
  });
  // Re-render charts immediately when user switches theme
  new MutationObserver(() => { if (curTab === "telemetry") drawAll(); }).observe(document.documentElement, {attributes: true, attributeFilter: ["data-theme"]});

  if ($("detachignore")) {
    $("detachignore").addEventListener("click", () => {
      const activeCsv = L && L.job && L.job.active && L.job.csv ? L.job.csv : TEL.job;
      const wasRequested = !!(L && L.det && (L.det.st === 2 || L.det.paused || L.det.failed));
      if (activeCsv) { TEL.detachDismissedJob = activeCsv; TEL.detachDismissedSt = 2; }
      if (!wasRequested && L && L.det && L.det.ok && typeof cmd === "function" && typeof AUTH !== "undefined" && AUTH.in) {
        cmd("vatguard det ignore").catch(() => {});
      }
      if ($("detachdlg") && $("detachdlg").open) $("detachdlg").close();
    });
  }
  if ($("detachinsp")) {
    $("detachinsp").addEventListener("click", () => {
      const activeCsv = L && L.job && L.job.active && L.job.csv ? L.job.csv : TEL.job;
      if (activeCsv) { TEL.detachDismissedJob = activeCsv; TEL.detachDismissedSt = 2; }
      if ($("detachdlg") && $("detachdlg").open) $("detachdlg").close();
      tabSet("telemetry");
      TEL.mode = "live";
      syncModeUi();
      if (TEL.detachLastLayer !== null) setTimeout(() => zoomToLayer(TEL.detachLastLayer, 6), 300);
    });
  }
  if ($("detachpause")) {
    $("detachpause").addEventListener("click", async () => {
      const b = $("detachpause");
      const isResume = b.dataset.act === "resume";
      if (!L || !L.job || !L.job.active || L.job.csv !== $("detachdlg").dataset.job ||
          (isResume && !detPauseConfirmed(L.job))) {
        $("detachdlg").close();
        toast("Printer status changed. Check the current job before continuing.", true);
        return;
      }
      b.disabled = true; b.textContent = isResume ? "Resuming…" : "Pausing…";
      try {
        await sdcpAck(isResume ? 131 : 129);
        const activeCsv = L && L.job && L.job.active && L.job.csv ? L.job.csv : TEL.job;
        if (activeCsv) { TEL.detachDismissedJob = activeCsv; TEL.detachDismissedSt = 2; }
        toast(isResume ? "Resuming print…" : "Pausing print to check plate adhesion…");
        if ($("detachdlg") && $("detachdlg").open) $("detachdlg").close();
      } catch (e) {
        toast((isResume ? "Resume" : "Pause") + " failed: " + e.message, true);
        b.disabled = false; b.textContent = isResume ? "Resume Print" : "Pause Print";
      }
    });
  }

  window.telDetachAlertOn = () => TEL.detachAlertOn;
  window.telSetDetachAlert = v => {
    TEL.detachAlertOn = !!v;
    try { localStorage.setItem("sgDetachAlert", TEL.detachAlertOn ? "1" : "0"); } catch (e) {}
  };
  window.telRefreshJobs = refreshJobDropdown;
  window.telOnLiveTick = onLiveTick;
  window.telOpenJob = name => {
    tabSet("telemetry");
    TEL.mode = "replay";
    syncModeUi();
    refreshJobDropdown();
    if ($("teljob")) $("teljob").value = name;
    loadJobByName(name, false);
  };
  window.telOnTabOpen = async () => {
    if (!HIST.rows.length) await loadHistory();
    refreshJobDropdown();
    if (!TEL.loadedOnce) {
      TEL.loadedOnce = true;
      if (L && L.job && L.job.active && L.job.csv) {
        TEL.mode = "live";
        syncModeUi();
      } else if (HIST.rows.length) {
        TEL.mode = "replay";
        syncModeUi();
        loadJobByName(HIST.rows[0].name, false);
      } else {
        buildLegends();
        drawAll();
      }
    } else {
      drawAll();
    }
  };
  if (curTab === "telemetry" && L) requestAnimationFrame(() => window.telOnTabOpen());
})();
