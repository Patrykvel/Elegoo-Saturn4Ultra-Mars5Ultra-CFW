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
    hasHeat: false,
    hasZ: false,
    view: [0, 1],        // visible [xMin, xMax] in current xmode units
    full: [0, 1],        // full [xMin, xMax]
    hoverX: null,        // current crosshair X in xmode units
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
    liveSeq: 0,          // last readings[] seq appended at 4 Hz from live.json
    liveT0: 0,           // Unix epoch (s) corresponding to CSV t_s = 0
    loading: false,
    loadedOnce: false,
    rawCsvText: "",
    rawPeelText: "",
    kpis: null
  };

  // Series definitions: id, pane (1|2), label, unit, colorVar, axisGroup, kind, tip, get(row, layerRec)
  const SERIES = [
    // Pane 1: Force, Geometry & Layer Timing
    {id: "force",  p: 1, name: "Force",        u: "g",   c: "--cgreen",   ag: "g",    kind: "force", on: true,
     tip: "Full strain gauge reading in grams. Shaded band shows true 40 Hz (or 5 Hz on 16K) min–max extremes inside each 0.5 s log window so no peel spike is lost.",
     get: r => r.g},
    {id: "ppeak",  p: 1, name: "Peel Peak",    u: "g",   c: "--orange",   ag: "g",    kind: "step",  on: false,
     tip: "Peak peel force recorded during release for each layer (from peel_log or Dynamic Lift).",
     get: (r, l) => l ? l.peakG : r.dlPeak},
    {id: "lht",    p: 1, name: "Layer Height", u: "mm",  c: "--warn",     ag: "mm",   kind: "line",  on: true,
     tip: "Cumulative Z height in millimeters derived from Z-monitor step size (or nominal 0.05 mm when Z-monitor is absent).",
     get: (r, l) => l ? l.zMm : NaN},
    {id: "area",   p: 1, name: "Solid Area",   u: "cm²", c: "--cblue",    ag: "cm2",  kind: "step",  on: true,
     tip: "Decoded exposed cross-section area of the layer in cm² (from sglayer / .peel.csv). Compare against Force to separate normal large-area suction from FEP or support issues.",
     get: (r, l) => l ? l.cm2 : NaN},
    {id: "zones",  p: 1, name: "Zones",        u: "#",   c: "--ambertxt", ag: "cnt",  kind: "step",  on: false,
     tip: "Number of separate exposed regions (islands / parts) detected on the layer image.",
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

    // Pane 2: Algorithms — Tilt Speeds, Smart Peel, Dynamic Lift & System
    {id: "relv1",  p: 2, name: "Release V1",   u: "°/s", c: "--gtxt",     ag: "spd",  kind: "step",  on: true,
     tip: "Tilt stage-1 release start speed (°/s). Drops automatically when Dynamic Lift or Auto-Slow slows the start of peel to protect the model.",
     get: (r, l) => l ? l.relV1 : r.relV1},
    {id: "relv2",  p: 2, name: "Release V2",   u: "°/s", c: "--cblue",    ag: "spd",  kind: "step",  on: false,
     tip: "Tilt stage-2 fast release speed (°/s) after separation or transition angle.",
     get: (r, l) => l ? l.relV2 : r.relV2},
    {id: "retv1",  p: 2, name: "Return V1",    u: "°/s", c: "--blue",     ag: "spd",  kind: "step",  on: false,
     tip: "Tilt return (retract) stage-1 speed (°/s).",
     get: (r, l) => l ? l.retV1 : r.retV1},
    {id: "spstop", p: 2, name: "Stop Angle",   u: "°",   c: "--ambertxt", ag: "deg",  kind: "step",  on: true,
     tip: "Smart Peel (Dynamic Tilt) actual release stop angle (°). Lower than 140° means travel was shortened and print time was saved.",
     get: (r, l) => l ? l.stopDeg : NaN},
    {id: "spsep",  p: 2, name: "Peel Angle",   u: "°",   c: "--orange",   ag: "deg",  kind: "step",  on: true,
     tip: "Tilt angle (°) where the strain gauge confirmed FEP separation (sep_deg).",
     get: (r, l) => l ? l.sepDeg : r.sepDeg},
    {id: "spgate", p: 2, name: "Geom Gate",    u: "°",   c: "--pu",       ag: "deg",  kind: "step",  on: false,
     tip: "Minimum safe release angle (°) enforced by Geometry Gate to protect rear-hinge and multi-part prints.",
     get: (r, l) => l ? l.gateDeg : NaN},
    {id: "dlf",    p: 2, name: "DL Factor",    u: "",    c: "--green",    ag: "fac",  kind: "step",  on: false,
     tip: "Dynamic Lift adaptive speed factor (dl_f). Values below 1.0 indicate the algorithm is actively slowing release to stay under the peel force ceiling.",
     get: (r, l) => l ? l.dlF : r.dlF},
    {id: "asds",   p: 2, name: "Start Speed (AS)", u: "°/s", c: "--st1",  ag: "spd",  kind: "step",  on: false,
     tip: "Initial release speed chosen by Auto-Slow / Dynamic Lift at the start of the layer (start_ds from .peel.csv).",
     get: (r, l) => l ? l.startDs : NaN},
    {id: "tank",   p: 2, name: "Vat Temp",     u: "°C",  c: "--bad",      ag: "temp", kind: "line",  on: false,
     tip: "Vat resin temperature (°C) on printers with a built-in vat heater (Saturn 4 Ultra 16K).",
     get: r => r.tankC},
    {id: "cpu",    p: 2, name: "CPU Load",     u: "%",   c: "--axis2",    ag: "pct",  kind: "line",  on: false,
     tip: "Printer SoC (SSD202D) CPU utilization (%).",
     get: r => r.cpu}
  ];

  const PRESETS = {
    all:   ["force", "lht", "area", "dwait", "ltime", "relv1", "spstop", "spsep", "tank"],
    peel:  ["force", "ppeak", "area", "zones", "spstop", "spsep", "spgate", "relv1", "dlf"],
    wait:  ["force", "dwait", "ltime", "cure", "relv1", "tank", "cpu"],
    speed: ["force", "ppeak", "relv1", "relv2", "retv1", "dlf", "asds"],
    geom:  ["force", "area", "zones", "chord", "lht", "spstop", "spgate", "spsep", "asds"]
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
    const d = s.u === "g" ? 1 : s.u === "#" ? 0 : s.u === "" ? 2 : s.u === "cm²" ? 1 : 1;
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
    const idx = name => hdr.indexOf(name);
    const iL = idx("layer");
    if (iL < 0) return map;
    const iAct = idx("active"), iSh = idx("shortened"), iK = idx("kind"),
          iPg = idx("peak_g"), iPd = idx("peak_deg"), iReb = idx("reb_end"),
          iSep = idx("sep_deg"), iGeo = idx("geom_deg"), iGate = idx("gate_deg"),
          iStop = idx("stop_deg"), iSav = idx("saved_deg"), iCm2 = idx("cm2"),
          iYm = idx("ymax"), iZn = idx("zones"), iCh = idx("chord_mm"),
          iMo = idx("mono"), iSds = idx("start_ds"), iPmin = idx("cfg_pmin"), iTms = idx("t_ms");
    for (let i = 1; i < lines.length; i++) {
      const ln = lines[i].trim();
      if (!ln) continue;
      const c = splitCsvLine(ln);
      const layer = parseInt(c[iL], 10);
      if (!Number.isFinite(layer) || layer <= 0) continue;
      map.set(layer, {
        layer, active: iAct >= 0 ? +c[iAct] : 0, shortened: iSh >= 0 ? +c[iSh] : 0,
        kind: iK >= 0 ? c[iK] : "", peakG: iPg >= 0 ? num(c[iPg]) : NaN,
        peakDeg: iPd >= 0 ? num(c[iPd]) : NaN, rebEnd: iReb >= 0 ? num(c[iReb]) : NaN,
        sepDeg: iSep >= 0 ? num(c[iSep]) : NaN, geomDeg: iGeo >= 0 ? num(c[iGeo]) : NaN,
        gateDeg: iGate >= 0 ? num(c[iGate]) : NaN, stopDeg: iStop >= 0 ? num(c[iStop]) : NaN,
        savedDeg: iSav >= 0 ? num(c[iSav]) : NaN, cm2: iCm2 >= 0 ? num(c[iCm2]) : NaN,
        ymax: iYm >= 0 ? num(c[iYm]) : NaN, zones: iZn >= 0 ? num(c[iZn]) : NaN,
        chord: iCh >= 0 ? num(c[iCh]) : NaN, mono: iMo >= 0 ? num(c[iMo]) : NaN,
        startDs: iSds >= 0 ? num(c[iSds]) : NaN, peakMin: iPmin >= 0 ? num(c[iPmin]) : NaN,
        tMs: iTms >= 0 ? num(c[iTms]) : NaN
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
          iWs = idx("wait_s"), iWe = idx("wait_end"), iHw = idx("heat_w"), iCpu = idx("cpu"),
          iRv1 = idx("rel_v1"), iRv2 = idx("rel_v2"), iSep = idx("sep_deg"), iSk = idx("sep_kind"),
          iTv1 = idx("ret_v1"), iTv2 = idx("ret_v2"), iDlp = idx("dl_peak_g"), iDlf = idx("dl_f"),
          iEf = idx("expo_file"), iEs = idx("expo_set"), iEu = idx("expo_used"),
          iZr = idx("z_ret_mm"), iZs = idx("z_step_um"), iHo = idx("heat_on");
    if (iT < 0 || iG < 0) return {rows, layers: [], layerMap: new Map()};

    let hasHeat = false, hasZ = false;
    for (let i = 1; i < lines.length; i++) {
      const ln = lines[i];
      if (!ln) continue;
      const c = splitCsvLine(ln);
      const t = num(c[iT]);
      if (!Number.isFinite(t)) continue; // skips line 2 description row automatically
      const g = num(c[iG]), gmin = iGmn >= 0 ? num(c[iGmn]) : g, gmax = iGmx >= 0 ? num(c[iGmx]) : g;
      const layer = iL >= 0 && c[iL] !== "" ? parseInt(c[iL], 10) : -1;
      const tankC = iTc >= 0 ? num(c[iTc]) : NaN;
      const zRet = iZr >= 0 ? num(c[iZr]) : NaN;
      if (Number.isFinite(tankC)) hasHeat = true;
      if (Number.isFinite(zRet)) hasZ = true;
      rows.push({
        utc: iUtc >= 0 ? c[iUtc] : "", t, layer: Number.isFinite(layer) ? layer : -1,
        ph: iPh >= 0 ? c[iPh] : "",
        g, gmin: Number.isFinite(gmin) ? gmin : g, gmax: Number.isFinite(gmax) ? gmax : g,
        tankC, waitS: iWs >= 0 ? num(c[iWs]) : NaN, waitEnd: iWe >= 0 ? c[iWe] : "",
        heatW: iHw >= 0 ? num(c[iHw]) : NaN, cpu: iCpu >= 0 ? num(c[iCpu]) : NaN,
        relV1: iRv1 >= 0 ? num(c[iRv1]) : NaN, relV2: iRv2 >= 0 ? num(c[iRv2]) : NaN,
        sepDeg: iSep >= 0 ? num(c[iSep]) : NaN, sepKind: iSk >= 0 ? c[iSk] : "",
        retV1: iTv1 >= 0 ? num(c[iTv1]) : NaN, retV2: iTv2 >= 0 ? num(c[iTv2]) : NaN,
        dlPeak: iDlp >= 0 ? num(c[iDlp]) : NaN, dlF: iDlf >= 0 ? num(c[iDlf]) : NaN,
        expoFile: iEf >= 0 ? num(c[iEf]) : NaN, expoSet: iEs >= 0 ? num(c[iEs]) : NaN,
        expoUsed: iEu >= 0 ? num(c[iEu]) : NaN, zRet, zStep: iZs >= 0 ? num(c[iZs]) : NaN,
        heatOn: iHo >= 0 ? +c[iHo] : 0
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
          gMin: Infinity, gMax: -Infinity, peakG: NaN, peakDeg: NaN, rebEnd: NaN,
          waitS: NaN, waitEnd: "", heatW: NaN,
          relV1: NaN, relV2: NaN, retV1: NaN, retV2: NaN,
          sepDeg: NaN, sepKind: "", geomDeg: NaN, gateDeg: NaN, stopDeg: NaN, savedDeg: NaN,
          cm2: NaN, ymax: NaN, zones: NaN, chord: NaN, mono: NaN, startDs: NaN, shortened: 0,
          dlPeak: NaN, dlF: NaN, dlState: "", expoFile: NaN, expoSet: NaN, expoUsed: NaN,
          zRet: NaN, zStep: NaN, zMm: NaN, cycS: NaN, tMs: NaN, tankC: NaN, cpu: NaN, flags: []
        };
        layerMap.set(r.layer, l);
      }
      l.t1 = r.t; l.i1 = i;
      if (Number.isFinite(r.gmin) && r.gmin < l.gMin) l.gMin = r.gmin;
      if (Number.isFinite(r.gmax) && r.gmax > l.gMax) l.gMax = r.gmax;
      if (Number.isFinite(r.waitS)) { l.waitS = r.waitS; if (r.waitEnd) l.waitEnd = r.waitEnd; }
      if (Number.isFinite(r.heatW)) l.heatW = r.heatW;
      if (Number.isFinite(r.relV1)) l.relV1 = r.relV1;
      if (Number.isFinite(r.relV2)) l.relV2 = r.relV2;
      if (Number.isFinite(r.retV1)) l.retV1 = r.retV1;
      if (Number.isFinite(r.retV2)) l.retV2 = r.retV2;
      if (Number.isFinite(r.sepDeg)) l.sepDeg = r.sepDeg;
      if (r.sepKind) l.sepKind = r.sepKind;
      if (Number.isFinite(r.dlPeak)) l.dlPeak = r.dlPeak;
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
      // session CSV layer is 0-based (0,1,2...), while peel_log.csv layer is 1-based (1,2,3...)
      const p = peelMap ? peelMap.get(l.layer + 1) : null;
      if (p) {
        if (Number.isFinite(p.peakG)) l.peakG = p.peakG;
        l.peakDeg = p.peakDeg; l.rebEnd = p.rebEnd;
        if (Number.isFinite(p.sepDeg)) l.sepDeg = p.sepDeg;
        if (p.kind) l.sepKind = p.kind;
        l.geomDeg = p.geomDeg; l.gateDeg = p.gateDeg; l.stopDeg = p.stopDeg; l.savedDeg = p.savedDeg;
        l.cm2 = p.cm2; l.ymax = p.ymax; l.zones = p.zones; l.chord = p.chord; l.mono = p.mono;
        l.startDs = p.startDs; l.shortened = p.shortened;
        if (Number.isFinite(p.tMs)) l.tMs = p.tMs;
      }
      if (!Number.isFinite(l.peakG)) l.peakG = Number.isFinite(l.dlPeak) ? l.dlPeak : l.gMax;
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
    const peaks = layers.map(l => l.peakG).filter(Number.isFinite).sort((a, b) => a - b);
    const p90 = peaks.length ? peaks[Math.floor(peaks.length * 0.9)] : Infinity;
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
      // Only flag No-Peel as an anomaly when exposed area >= 1.5 cm² (small tips/supports below floor are normal "Light Peel")
      if (l.sepKind === "nopeel" && Number.isFinite(l.cm2) && l.cm2 >= 1.5) l.flags.push("nopeel");
      if (Number.isFinite(l.peakG) && l.peakG >= p90 && peaks.length >= 10) l.flags.push("hi_force");
      // Only flag actual speed reductions (algorithm actively braking/cutting), not recovery ramps or deadband holds
      if (l.dlState === "slowing") l.flags.push("slowing");
    }

    return {rows, layers, layerMap, hasHeat, hasZ, p90};
  }

  // ---------- Dataset Activation & KPIs ----------
  function applyDataset(csvText, peelText, label) {
    TEL.rawCsvText = csvText;
    TEL.rawPeelText = peelText || "";
    TEL.peelMap = parsePeelCsv(TEL.rawPeelText);
    TEL.hasPeel = TEL.peelMap.size > 0;
    const parsed = parseSessionCsv(csvText, TEL.peelMap, TEL.mode !== "live");
    TEL.rows = parsed.rows;
    TEL.layers = parsed.layers;
    TEL.layerMap = parsed.layerMap;
    TEL.hasHeat = parsed.hasHeat;
    TEL.hasZ = parsed.hasZ;
    TEL.p90 = parsed.p90;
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
      const l0 = TEL.layers[0].layer, l1 = Math.max(l0 + 1, TEL.layers[TEL.layers.length - 1].layer);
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

  function updateDurKpi(rs, ls) {
    const d = printDurationInfo(rs, ls);
    $("tk-dur").textContent = Number.isFinite(d.print) ? fmtS(d.print) : "–";
    $("tk-dur").title = Number.isFinite(d.print)
      ? `Print time from layer 0 (excludes pre-print calibration/leveling and post-print park)\nTotal session: ${fmtS(d.total)}`
      : (d.total > 0 ? `Waiting for layer 0 (pre-print session: ${fmtS(d.total)})` : "");
  }

  function computeKpisAndAnoms(label) {
    const ls = TEL.layers, rs = TEL.rows;
    let maxL = null, dwCount = 0, dwMax = 0, dwSum = 0, spCount = 0, spSavedSum = 0, spShort = 0, nopeel = 0;
    let dlCut = 0, dlHold = 0, dlRamp = 0;
    let cycSum = 0, cycN = 0;
    for (const l of ls) {
      if (Number.isFinite(l.peakG) && (!maxL || l.peakG > maxL.peakG)) maxL = l;
      if (Number.isFinite(l.waitS)) { dwCount++; dwSum += l.waitS; if (l.waitEnd === "max") dwMax++; }
      if (Number.isFinite(l.savedDeg)) { spCount++; spSavedSum += l.savedDeg; if (l.shortened) spShort++; }
      if (l.sepKind === "nopeel") nopeel++;
      if (l.dlState === "slowing") dlCut++;
      else if (l.dlState === "holding") dlHold++;
      else if (l.dlState === "ramping") dlRamp++;
      if (l.cycS > 0 && l.cycS < 600) { cycSum += l.cycS; cycN++; }
    }
    const avgCyc = cycN ? cycSum / cycN : NaN;
    const avgWait = dwCount ? dwSum / dwCount : NaN;
    const avgSaved = spCount ? spSavedSum / spCount : NaN;

    const peelMatched = ls.filter(l => TEL.peelMap.has(l.layer + 1)).length;
    $("telst").textContent = label || (TEL.mode === "live" ? "Live Print Telemetry" : TEL.job);
    $("telmsub").textContent = `${ls.length} layers · ${rs.length.toLocaleString()} samples` +
      (peelMatched ? ` · ${peelMatched} peel_log layers paired` : TEL.hasPeel && !ls.length ? " · waiting for first layer…" : " · session CSV only (no .peel.csv)");
    const badge = $("telbadge");
    badge.hidden = false;
    badge.textContent = TEL.mode === "live" ? "LIVE" : TEL.hasPeel ? "FULL + PEEL" : "SESSION CSV";
    badge.className = "dlpill " + (TEL.mode === "live" ? "on" : "");

    $("tk-layers").textContent = ls.length ? String(ls.length) : "–";
    updateDurKpi(rs, ls);
    $("tk-cyc").textContent = Number.isFinite(avgCyc) ? avgCyc.toFixed(2) + " s" : "–";
    $("tk-peak").textContent = maxL ? `${maxL.peakG.toFixed(0)} g (L${maxL.layer})` : "–";
    $("tk-dw").textContent = dwCount ? `avg ${avgWait.toFixed(1)} s · ${dwMax} max` : "–";
    $("tk-sp").textContent = spCount ? `avg ${avgSaved.toFixed(0)}° (${spShort}/${spCount})` : "–";
    $("tk-dl").textContent = !ls.length ? "–"
      : (dlCut || dlRamp) ? `${dlCut} cut · ${dlRamp} ramp`
      : dlHold ? `${dlHold} holding`
      : "Full speed";
    $("tk-samp").textContent = `${rs.length.toLocaleString()} / ${TEL.hasPeel ? "peel ✓" : "no peel"}`;

    // Build clickable anomaly pills
    const anoms = [];
    const topPeaks = ls.filter(l => Number.isFinite(l.peakG)).sort((a, b) => b.peakG - a.peakG).slice(0, 3);
    for (const l of topPeaks) anoms.push({kind: "bad", label: `Peak L${l.layer}: ${l.peakG.toFixed(0)} g`, layer: l.layer, t: l.t0, tip: "Highest peel force peak — click to zoom directly to this layer"});
    const maxWs = ls.filter(l => l.waitEnd === "max");
    if (maxWs.length) anoms.push({kind: "warn", label: `Max Wait ×${maxWs.length} (L${maxWs[0].layer})`, list: maxWs, idx: 0, layer: maxWs[0].layer, t: maxWs[0].t0, tip: "Layers where Dynamic Wait hit the maximum wait ceiling — click repeatedly to cycle through them"});
    const noPs = ls.filter(l => l.flags.includes("nopeel"));
    if (noPs.length) anoms.push({kind: "pu", label: `No-Peel Alert ×${noPs.length} (L${noPs[0].layer})`, list: noPs, idx: 0, layer: noPs[0].layer, t: noPs[0].t0, tip: "Large cross-section (>= 1.5 cm²) with no peel force above floor — check plate adhesion or supports"});
    const slows = ls.filter(l => l.flags.includes("slowing"));
    if (slows.length) anoms.push({kind: "lo", label: `Slowing ↓ ×${slows.length} (L${slows[0].layer})`, list: slows, idx: 0, layer: slows[0].layer, t: slows[0].t0, tip: "Layers where Dynamic Lift or Auto-Slow actively reduced vat release speed — click repeatedly to cycle"});
    TEL.anoms = anoms;

    const abox = $("telanoms");
    if (!anoms.length) { abox.hidden = true; return; }
    abox.hidden = false;
    abox.innerHTML = `<span class="label">Jump to event:</span>` + anoms.map((a, i) =>
      `<button type="button" class="tel-apill ${a.kind}" data-ai="${i}" title="${esc(a.tip)}">${esc(a.label)}</button>`
    ).join("");
  }

  // ---------- Series Availability & Legends ----------
  function seriesHasData(s) {
    if (s.id === "tank") return TEL.hasHeat;
    if (s.id === "area" || s.id === "zones" || s.id === "chord" || s.id === "spstop" || s.id === "spgate" || s.id === "asds") return TEL.hasPeel;
    return true;
  }

  function buildLegends() {
    const LV_W = {g: "9ch", spd: "8.5ch", cm2: "7.5ch", mm: "7ch", s: "6ch", deg: "6ch", temp: "6ch", pct: "6ch", fac: "5ch", cnt: "4ch"};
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
    const l = r && r.layer >= 0 ? TEL.layerMap.get(r.layer) : (pinnedL || (TEL.layers.length ? TEL.layers[TEL.layers.length - 1] : null));
    const tStr = r ? `Time: ${fmtClk(r.t)} · L${r.layer >= 0 ? r.layer : "–"}` : (l ? `Layer ${l.layer} · ${fmtClk(l.t0)}` : "Time: –");
    if ($("tellegt1")) $("tellegt1").textContent = tStr;
    if ($("tellegt2")) $("tellegt2").textContent = r ? `Phase: ${r.ph || "–"}` : (l ? `Cycle: ${l.cycS.toFixed(1)} s` : "Phase: –");
    for (const s of SERIES) {
      const el = $("telv-" + s.id);
      if (!el) continue;
      let v = r ? s.get(r, l) : (l ? s.get({t: l.t0, g: l.peakG, dlPeak: l.dlPeak, waitS: l.waitS, expoUsed: l.expoUsed, zRet: l.zRet, relV1: l.relV1, relV2: l.relV2, retV1: l.retV1, sepDeg: l.sepDeg, dlF: l.dlF, tankC: l.tankC, cpu: l.cpu}, l) : NaN);
      // Carry forward last known value for per-layer step metrics so in-progress/brief layers never blank to "–"
      if (!Number.isFinite(v) && s.kind === "step" && TEL.layers.length) {
        const refL = l ? l.layer : (r && r.layer >= 0 ? r.layer : TEL.layers[TEL.layers.length - 1].layer);
        for (let k = TEL.layers.length - 1; k >= 0; k--) {
          const pl = TEL.layers[k];
          if (pl.layer > refL) continue;
          const pv = s.get(TEL.rows[pl.i0] || {}, pl);
          if (Number.isFinite(pv)) { v = pv; break; }
        }
      }
      el.textContent = fmtVal(s, v);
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

    const leftN = Math.min(2, groups.length > 0 ? Math.ceil(Math.min(4, groups.length) / 2) : 1);
    const rightN = Math.min(2, Math.max(0, Math.min(4, groups.length) - leftN));
    const padL = 10 + leftN * 48, padR = 10 + rightN * 48, padT = 24, padB = 26;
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
          layer: x[4] !== "" && x[4] !== undefined ? +x[4] : -1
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
      SGChartFx.drawStages(ctx, plotR, segs, SGChartFx.STAGES.map(s => cssVar("--" + s[1])), cYline, sansFont);
    }

    // 2. Horizontal grid lines
    ctx.strokeStyle = gridC;
    ctx.lineWidth = 1;
    for (let k = 0; k <= 4; k++) {
      const y = Math.round(padT + (ph * k) / 4) + 0.5;
      ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + pw, y); ctx.stroke();
    }

    // 3. Compute Y min/max per axis group inside visible window
    const envOn = $("telenv").checked;
    const dlLim = paneNum === 1 && TEL.mode === "live" && (typeof CDL_ON === "undefined" || CDL_ON) &&
                  L && L.dl && L.dl.lim > 0 ? L.dl.lim : 0;
    let showDlLine = false;
    for (const g of groups) {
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
          for (const l of TEL.layers) {
            const lx = TEL.xmode === "layer" ? l.layer : l.t0;
            const lx1 = TEL.xmode === "layer" ? l.layer + 1 : l.t1;
            if (lx1 < vx0 || lx > vx1) continue;
            const v = s.get(rs[l.i0] || {}, l);
            if (Number.isFinite(v)) { if (v < g.mn) g.mn = v; if (v > g.mx) g.mx = v; }
          }
        } else {
          for (let i = i0; i <= i1; i++) {
            const r = rs[i], l = r.layer >= 0 ? TEL.layerMap.get(r.layer) : null;
            const v = s.get(r, l);
            if (Number.isFinite(v)) { if (v < g.mn) g.mn = v; if (v > g.mx) g.mx = v; }
          }
        }
      }
      if (!Number.isFinite(g.mn) || !Number.isFinite(g.mx)) { g.empty = true; g.mn = 0; g.mx = 1; }
      else {
        g.empty = false;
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
      SGChartFx.drawDlLimit(ctx, plotR, y2px(gGrp, -dlLim), y2px(gGrp, -dlLim * 0.75), dlLim, cWarn, sansFont);
    }

    const hlAxisAg = !opts && TEL.hoverAxis && TEL.hoverAxis.pane === paneNum ? TEL.hoverAxis.ag : null;
    const hlSeries = !opts && TEL.hoverSeries ? active.find(s => s.id === TEL.hoverSeries) : null;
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
        // Bucket per pixel column (mean + true 40Hz min/max) for CSV history (before hrStartT when high-res RAM samples active)
        const nB = Math.ceil(pw);
        const bMin = new Float64Array(nB), bMax = new Float64Array(nB), bSum = new Float64Array(nB);
        const bCnt = new Uint32Array(nB), bGCnt = new Uint32Array(nB);
        bMin.fill(Infinity); bMax.fill(-Infinity);
        let csvEnd = i1;
        for (let i = i0; i <= i1; i++) {
          const r = rs[i];
          if (hrSamples && r.t >= hrStartT) { csvEnd = i - 1; break; }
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
        ctx.strokeStyle = col;
        ctx.lineWidth = isHl ? 2.8 : 1.6;
        ctx.beginPath();
        let started = false, holdVal = NaN;
        const endT = rs.length ? rs[rs.length - 1].t : 0;
        for (let li = 0; li < TEL.layers.length; li++) {
          const l = TEL.layers[li];
          const rawV = s.get(rs[l.i0] || {}, l);
          if (Number.isFinite(rawV)) holdVal = rawV;
          if (!Number.isFinite(holdVal)) continue;
          const lx0 = TEL.xmode === "layer" ? l.layer : l.t0;
          const nextL = li + 1 < TEL.layers.length ? TEL.layers[li + 1] : null;
          const lx1 = TEL.xmode === "layer" ? l.layer + 1 : (nextL ? nextL.t0 : Math.max(l.t1, endT));
          if (lx1 < vx0 || lx0 > vx1) continue;
          const xA = x2px(lx0), xB = x2px(lx1), y = y2px(g, holdVal);
          if (!started) { ctx.moveTo(xA, y); started = true; } else ctx.lineTo(xA, y);
          ctx.lineTo(xB, y);
        }
        ctx.stroke();
      } else {
        ctx.strokeStyle = col;
        ctx.lineWidth = isHl ? 2.8 : 1.5;
        ctx.beginPath();
        const step = Math.max(1, Math.floor((i1 - i0) / pw));
        let started = false;
        for (let i = i0; i <= i1; i += step) {
          const r = rs[i], l = r.layer >= 0 ? TEL.layerMap.get(r.layer) : null;
          const v = s.get(r, l);
          if (!Number.isFinite(v)) continue;
          const x = x2px(rowX(r)), y = y2px(g, v);
          if (!started) { ctx.moveTo(x, y); started = true; } else ctx.lineTo(x, y);
        }
        ctx.stroke();
      }
      ctx.restore();
    }

    // 4b. Layer boundary labels (L0, L1, ...) near bottom of plot area in Time mode (shared SGChartFx)
    if (TEL.xmode === "time" && TEL.layers.length) {
      const bounds = [];
      for (let li = 0; li < TEL.layers.length; li++) {
        const l = TEL.layers[li];
        if (l.t0 >= vx0 && l.t0 <= vx1) bounds.push([x2px(l.t0), l.layer]);
      }
      SGChartFx.drawLayerBounds(ctx, plotR, bounds, axis2C, mutedC, sansFont);
    }

    // 4c. Optional Telemetry-only curve markers: DW settled (●) + per-layer Max (▼) / Min (▲) triangles (off by default)
    const forceOn = paneNum === 1 && gGrp && !gGrp.empty && active.some(s => s.kind === "force");
    if (forceOn && TEL.xmode === "time" && (i1 - i0) < 3200 && $("telmm") && $("telmm").checked) {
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
      SGChartFx.drawSettleDots(ctx, plotR, dots, cGreen, cardC, vSpan <= 45, sansFont);

      let visLayers = 0;
      for (let li = 0; li < TEL.layers.length; li++) {
        const l = TEL.layers[li];
        if (l.t1 >= vx0 && l.t0 <= vx1) visLayers++;
      }
      if (visLayers > 0 && visLayers <= 40) {
        const ext = new Map(); // layer -> {mxT, mxG, mnT, mnG}
        const updExt = (layer, t, gLo, gHi) => {
          if (layer < 0 || !Number.isFinite(gLo) || !Number.isFinite(gHi)) return;
          let e = ext.get(layer);
          if (!e) { e = {mxT: t, mxG: gHi, mnT: t, mnG: gLo}; ext.set(layer, e); return; }
          if (gHi > e.mxG) { e.mxG = gHi; e.mxT = t; }
          if (gLo < e.mnG) { e.mnG = gLo; e.mnT = t; }
        };
        for (let i = i0; i <= i1; i++) {
          const r = rs[i];
          if (hrSamples && r.t >= hrStartT) break;
          updExt(r.layer, r.t, envOn ? r.gmin : r.g, envOn ? r.gmax : r.g);
        }
        if (hrSamples) {
          for (let i = 0; i < hrSamples.length; i++) {
            const p = hrSamples[i];
            updExt(p.layer, p.t, p.g, p.g);
          }
        }
        const items = [];
        for (const e of ext.values()) {
          if (e.mxG - e.mnG < 2) continue;
          items.push({xMx: x2px(e.mxT), yMx: y2px(gGrp, e.mxG), xMn: x2px(e.mnT), yMn: y2px(gGrp, e.mnG)});
        }
        SGChartFx.drawExtrema(ctx, plotR, items, cOrange, cBlue, cardC);
      }
    }

    // 5. Anomaly top ticks (distinct color per type: Purple=No-Peel, Amber=Max Wait, Red=High Force >P90, Blue=Slowing ↓)
    const anomColor = flags =>
      flags.includes("nopeel") ? cssVar("--pu")
      : flags.includes("max_wait") ? cssVar("--warn")
      : flags.includes("hi_force") ? cssVar("--bad")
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

    // 8. Synchronized crosshair + hovered anomaly tag
    if (!opts && TEL.hoverX !== null && TEL.hoverX >= vx0 && TEL.hoverX <= vx1) {
      const cx = Math.round(x2px(TEL.hoverX)) + 0.5;
      ctx.strokeStyle = axis2C;
      ctx.setLineDash([3, 3]);
      ctx.lineWidth = 1;
      ctx.beginPath(); ctx.moveTo(cx, padT); ctx.lineTo(cx, padT + ph); ctx.stroke();
      ctx.setLineDash([]);
      if (paneNum === 1 && $("telanomon").checked && TEL.hoverRow >= 0 && rs[TEL.hoverRow]) {
        const hl = TEL.layerMap.get(rs[TEL.hoverRow].layer);
        if (hl && hl.flags.length) {
          const names = {hi_force: "High Force (>P90)", max_wait: "Max Wait", nopeel: "No-Peel (Check Adhesion)", slowing: "Slowing ↓ (DL / Auto-Slow)"};
          const lbl = `L${hl.layer} · ` + hl.flags.map(f => names[f] || f).join(" · ");
          const tagCol = anomColor(hl.flags);
          ctx.font = "600 11px " + cssVar("--font-sans");
          const tw = ctx.measureText(lbl).width + 12;
          const tx = Math.min(padL + pw - tw - 4, Math.max(padL + 4, cx + 6));
          const ty = padT + 9;
          ctx.fillStyle = bg;
          ctx.globalAlpha = 0.92;
          ctx.fillRect(tx, ty, tw, 18);
          ctx.globalAlpha = 1;
          ctx.strokeStyle = tagCol;
          ctx.lineWidth = 1;
          ctx.strokeRect(tx + 0.5, ty + 0.5, tw - 1, 17);
          ctx.fillStyle = tagCol;
          ctx.textAlign = "left";
          ctx.fillText(lbl, tx + 6, ty + 13);
        }
      }
    }
    ctx.restore();

    // 9. Draw Y axes (up to 2 left + 2 right; skip axes with no data yet)
    const axisBoxes = [];
    for (let gi = 0; gi < Math.min(4, groups.length); gi++) {
      const g = groups[gi];
      if (g.empty) continue;
      const isRight = gi >= leftN;
      const slot = isRight ? gi - leftN : gi;
      const axX = isRight ? padL + pw + slot * 48 : padL - slot * 48;
      const axHl = !!(hlSeries ? g.ag === hlSeries.ag : (hlAxisAg && g.ag === hlAxisAg));
      const axDim = !!(hlSeries ? !axHl : (hlAxisAg && !axHl));
      ctx.save();
      ctx.font = (axHl ? "bold 11px " : "11px ") + cssVar("--font-mono");
      ctx.fillStyle = axHl && hlSeries ? cssVar(hlSeries.c) : g.color;
      if (axDim) ctx.globalAlpha = 0.35;
      ctx.textAlign = isRight ? "left" : "right";
      ctx.fillText(g.u || g.ag, isRight ? axX + 4 : axX - 4, padT - 10);
      for (let k = 0; k <= 4; k++) {
        const val = g.mx - ((g.mx - g.mn) * k) / 4;
        const y = padT + (ph * k) / 4 + 3;
        const txt = Math.abs(val) >= 100 ? val.toFixed(0) : Math.abs(val) >= 10 ? val.toFixed(1) : val.toFixed(2);
        ctx.fillText(txt, isRight ? axX + 4 : axX - 4, y);
      }
      ctx.restore();
      axisBoxes.push({
        x0: isRight ? axX : axX - 48,
        x1: isRight ? axX + 48 : axX,
        y0: padT - 20,
        y1: padT + ph + 8,
        ag: g.ag, u: g.u, mn: g.mn, mx: g.mx, series: g.series
      });
    }
    ctx.font = "11px " + cssVar("--font-mono");

    // 10. Draw X axis ticks
    ctx.fillStyle = mutedC;
    ctx.textAlign = "center";
    const xTicks = Math.max(3, Math.min(10, Math.floor(pw / 95)));
    for (let k = 0; k <= xTicks; k++) {
      const xv = vx0 + (vSpan * k) / xTicks;
      const px = padL + (pw * k) / xTicks;
      const lbl = TEL.xmode === "layer" ? "L" + Math.round(xv) : fmtClk(xv);
      ctx.fillText(lbl, px, h - 8);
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
    ctx.strokeStyle = cssVar("--cgreen");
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

    // Viewport window box
    const vx0 = ((TEL.view[0] - fx0) / fSpan) * w, vx1 = ((TEL.view[1] - fx0) / fSpan) * w;
    ctx.fillStyle = cssVar("--area-tint");
    ctx.fillRect(vx0, 0, Math.max(6, vx1 - vx0), h);
    ctx.strokeStyle = cssVar("--cblue");
    ctx.lineWidth = 1.5;
    ctx.strokeRect(vx0 + 0.5, 0.5, Math.max(6, vx1 - vx0) - 1, h - 1);
  }

  function drawAll() {
    drawPane(1);
    drawPane(2);
    drawMini();
    const isZoomed = TEL.view[0] > TEL.full[0] + 0.01 || TEL.view[1] < TEL.full[1] - 0.01;
    $("telwinlbl").textContent = isZoomed
      ? (TEL.xmode === "layer"
          ? `Zoomed: L${Math.floor(TEL.view[0])} – L${Math.ceil(TEL.view[1])} (double-click to reset)`
          : `Zoomed: ${fmtClk(TEL.view[0])} – ${fmtClk(TEL.view[1])} (${fmtS(TEL.view[1] - TEL.view[0])}) · double-click to reset`)
      : "Drag on chart to zoom · Shift+drag to pan · Click to pin layer";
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
    const targetL = TEL.pinLayer !== null ? TEL.pinLayer : (TEL.hoverRow >= 0 && TEL.rows[TEL.hoverRow] ? TEL.rows[TEL.hoverRow].layer : defL);
    const l = targetL !== null ? TEL.layerMap.get(targetL) : null;
    $("telunpin").hidden = TEL.pinLayer === null;
    $("telprev").disabled = !l || !TEL.layers.length;
    $("telnext").disabled = !l || !TEL.layers.length;
    $("telzooml").disabled = !l;

    if (!l) {
      $("telinsp-title").textContent = "Hover or click a layer on the chart";
      $("telinsp-grid").innerHTML = "";
      return;
    }
    const pinTag = TEL.pinLayer === l.layer ? " · PINNED" : "";
    $("telinsp-title").textContent = `Layer ${l.layer} (${fmtClk(l.t0)} · cycle ${l.cycS.toFixed(Number.isFinite(l.tMs) ? 2 : 1)} s · Z ${l.zMm.toFixed(2)} mm)${pinTag}`;

    const f1 = (v, u = "") => Number.isFinite(v) ? v.toFixed(1) + u : "–";
    const f2 = (v, u = "") => Number.isFinite(v) ? v.toFixed(2) + u : "–";
    const isLightPeel = l.sepKind === "nopeel" && (!Number.isFinite(l.cm2) || l.cm2 < 1.5);
    const spBadge = l.sepKind === "sep"
      ? `<span class="dlpill on">SEP</span>`
      : l.sepKind === "nopeel"
        ? (isLightPeel
            ? `<span class="dlpill" data-tip-t="Light Peel" data-tip-d="Small cross-section (&lt; 1.5 cm²) — peel force stayed below detection floor. Normal for thin tips, text, or supports.">LIGHT PEEL</span>`
            : `<span class="dlpill red" data-tip-t="No-Peel Alert" data-tip-d="Large cross-section (≥ 1.5 cm²) with no peel force above floor — check plate adhesion or supports.">NO-PEEL</span>`)
        : l.sepKind ? `<span class="dlpill">${esc(l.sepKind.toUpperCase())}</span>` : "";
    const dwBadge = l.waitEnd ? `<span class="dlpill ${l.waitEnd === "settled" ? "on" : l.waitEnd === "max" ? "red" : ""}">${esc(l.waitEnd)}</span>` : "";
    const dlBadge = l.dlState === "slowing"
      ? `<span class="dlpill bad" data-tip-t="Slowing Down" data-tip-d="Algorithm actively reduced vat release speed on this layer (peel force exceeded limit or Auto-Slow / area-jump cut).">SLOWING ↓</span>`
      : l.dlState === "holding"
        ? `<span class="dlpill red" data-tip-t="Holding Speed" data-tip-d="Vat is holding a steady reduced speed (peel force inside the 75–100% target deadband, no-peel cap, or Slow Layers).">HOLDING</span>`
        : l.dlState === "ramping"
          ? `<span class="dlpill lo" data-tip-t="Ramping Up" data-tip-d="Vat is accelerating back toward full set speed (+6%/layer) — peel force is below the target band and no braking is needed.">RAMPING ↑</span>`
          : l.dlState === "full"
            ? `<span class="dlpill on" data-tip-t="Full Speed" data-tip-d="Vat is running at full configured release speed (no speed reduction active).">FULL SPEED</span>`
            : "";

    $("telinsp-grid").innerHTML = `
      <div class="tel-icard">
        <div class="tel-icard-h"><span class="label">Force &amp; Peel</span>${spBadge}</div>
        <div class="tel-irows">
          <div class="tel-irow"><span>Peak peel force</span><b>${f1(l.peakG, " g")}</b></div>
          <div class="tel-irow"><span>Layer min .. max</span><b>${f1(l.gMin)} .. ${f1(l.gMax, " g")}</b></div>
          <div class="tel-irow"><span>Peak / Rebound angle</span><b>${f1(l.peakDeg, "°")} / ${f1(l.rebEnd, "°")}</b></div>
          <div class="tel-irow"><span>Peel / Stop angle</span><b>${f1(l.sepDeg, "°")} / ${f1(l.stopDeg, "°")}</b></div>
          <div class="tel-irow"><span>Saved tilt travel</span><b>${f1(l.savedDeg, "°")}</b></div>
        </div>
      </div>
      <div class="tel-icard">
        <div class="tel-icard-h"><span class="label">Geometry &amp; Gate</span></div>
        <div class="tel-irows">
          <div class="tel-irow"><span>Exposed area</span><b>${f2(l.cm2, " cm²")}</b></div>
          <div class="tel-irow"><span>Islands / zones</span><b>${Number.isFinite(l.zones) ? l.zones : "–"}</b></div>
          <div class="tel-irow"><span>Peel chord / Ymax</span><b>${f1(l.chord, " mm")} / ${f2(l.ymax)}</b></div>
          <div class="tel-irow"><span>Monotonicity</span><b>${f2(l.mono)}</b></div>
          <div class="tel-irow"><span>Geom / Active Gate</span><b>${f1(l.geomDeg, "°")} / ${f1(l.gateDeg, "°")}</b></div>
        </div>
      </div>
      <div class="tel-icard">
        <div class="tel-icard-h"><span class="label">Tilt, DL &amp; Auto-Slow</span>${dlBadge}</div>
        <div class="tel-irows">
          <div class="tel-irow"><span>Release V1 → V2</span><b>${f1(l.relV1)} → ${f1(l.relV2, " °/s")}</b></div>
          <div class="tel-irow"><span>Return V1 → V2</span><b>${f1(l.retV1)} → ${f1(l.retV2, " °/s")}</b></div>
          <div class="tel-irow"><span>Auto-Slow start_ds</span><b>${f1(l.startDs, " °/s")}</b></div>
          <div class="tel-irow"><span>DL peak / factor</span><b>${f1(l.dlPeak, " g")} / ${f2(l.dlF)}</b></div>
        </div>
      </div>
      <div class="tel-icard">
        <div class="tel-icard-h"><span class="label">Dynamic Wait, Expo &amp; Z</span>${dwBadge}</div>
        <div class="tel-irows">
          <div class="tel-irow"><span>Wait used</span><b>${f1(l.waitS, " s")} (${esc(l.waitEnd || "–")})</b></div>
          <div class="tel-irow"><span>Exposure used / file</span><b>${f2(l.expoUsed, " s")} / ${f2(l.expoFile, " s")}</b></div>
          <div class="tel-irow"><span>Z retract / step</span><b>${f2(l.zRet, " mm")} / ${f1(l.zStep, " µm")}</b></div>
          <div class="tel-irow"><span>Vat temp / CPU</span><b>${f1(l.tankC, " °C")} / ${f1(l.cpu, " %")}</b></div>
        </div>
      </div>`;
  }

  function renderLayerTable() {
    const f = TEL.tblFilt;
    const rows = TEL.layers.filter(l => {
      if (f === "anom") return l.flags.length > 0;
      if (f === "maxw") return l.waitEnd === "max";
      if (f === "nopeel") return l.flags.includes("nopeel") || (Number.isFinite(l.stopDeg) && l.stopDeg >= 139);
      if (f === "hi") return l.flags.includes("hi_force");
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
      if (!TEL.drag) { TEL.hoverX = null; TEL.hoverRow = -1; drawAll(); }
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

  // Minimap drag to pan
  (function bindMini() {
    const cv = $("telmini");
    const moveTo = clientX => {
      const r = cv.getBoundingClientRect();
      const frac = Math.max(0, Math.min(1, (clientX - r.left) / r.width));
      const span = TEL.view[1] - TEL.view[0];
      const mid = TEL.full[0] + frac * (TEL.full[1] - TEL.full[0]);
      let n0 = mid - span / 2, n1 = mid + span / 2;
      if (n0 < TEL.full[0]) { n0 = TEL.full[0]; n1 = n0 + span; }
      if (n1 > TEL.full[1]) { n1 = TEL.full[1]; n0 = Math.max(TEL.full[0], n1 - span); }
      TEL.view = [n0, n1];
      drawAll();
    };
    cv.addEventListener("pointerdown", e => { if (!TEL.rows.length) return; cv.setPointerCapture(e.pointerId); TEL.miniDrag = true; moveTo(e.clientX); });
    cv.addEventListener("pointermove", e => { if (TEL.miniDrag) moveTo(e.clientX); });
    cv.addEventListener("pointerup", () => { TEL.miniDrag = false; });
  })();

  // ---------- Data Loading (Server Jobs, Live Range Poll, Local CSV Drop) ----------
  async function loadJobByName(name, isLive = false) {
    if (!name || TEL.loading) return;
    TEL.loading = true;
    TEL.job = name;
    TEL.local = false;
    $("telst").textContent = "Loading " + name + "…";
    try {
      const resp = await fetch(SGLOG + encodeURIComponent(name), {cache: "no-store"});
      if (!resp.ok) throw new Error("HTTP " + resp.status);
      const csvText = await resp.text();
      TEL.liveOff = new TextEncoder().encode(csvText).length;
      let peelText = "";
      const peelUrl = isLive ? (SGLOG + "peel_log.csv") : (SGLOG + encodeURIComponent(name.replace(/\.csv$/, ".peel.csv")));
      try {
        const pr = await fetch(peelUrl, {cache: "no-store"});
        if (pr.ok) peelText = await pr.text();
      } catch (e) { /* optional */ }
      applyDataset(csvText, peelText, (isLive ? "LIVE · " : "") + name.replace(/\.csv$/, ""));
      if (isLive) {
        const nowS = readings.length ? readings[readings.length - 1][1] : (L && typeof L.now === "number" ? L.now : Date.now() / 1000);
        const lastT = TEL.rows.length ? TEL.rows[TEL.rows.length - 1].t : 0;
        TEL.liveT0 = nowS - lastT;
        TEL.liveSeq = typeof lastSeq === "number" ? lastSeq : 0;
        TEL.livePeelLayer = L && L.job ? L.job.layer : -1;
        TEL.liveTickLayer = TEL.livePeelLayer;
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
    if (TEL.mode !== "live" || curTab !== "telemetry" || document.hidden) return;
    const activeCsv = L && L.job && L.job.active && L.job.csv ? L.job.csv : "";
    if (!activeCsv) {
      if (!TEL.rows.length) {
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
    try {
      let csvChanged = false, peelChanged = false;
      const resp = await fetch(SGLOG + encodeURIComponent(activeCsv), {
        headers: {Range: `bytes=${TEL.liveOff}-`}, cache: "no-store"
      });
      if (resp.status === 206) {
        const chunk = await resp.text();
        if (chunk.length) {
          TEL.liveOff += new TextEncoder().encode(chunk).length;
          TEL.rawCsvText += chunk;
          csvChanged = true;
        }
      }
      const curL = L.job.layer;
      let peelText = TEL.rawPeelText;
      if (forcePeel || curL !== TEL.livePeelLayer || TEL.peelMap.size < TEL.layers.length) {
        TEL.livePeelLayer = curL;
        try {
          const pr = await fetch(SGLOG + "peel_log.csv", {cache: "no-store"});
          if (pr.ok) {
            const pt = await pr.text();
            if (pt && pt !== TEL.rawPeelText) { peelText = pt; peelChanged = true; }
          }
        } catch (e) {}
      }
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
  }

  // 4 Hz (250 ms) live stream piggybacking on Overview's /tmp/sgweb/live.json (0 extra printer requests)
  function onLiveTick() {
    if (TEL.mode !== "live" || curTab !== "telemetry" || document.hidden || TEL.loading) return;
    const activeCsv = L && L.job && L.job.active && L.job.csv ? L.job.csv : "";
    if (!activeCsv) return;
    if (TEL.job !== activeCsv) { loadJobByName(activeCsv, true); return; }
    if (!L || !L.ref || typeof L.ref.raw !== "number") return;

    // Trigger full CSV + peel_log reconciliation when layer advances
    if (L.job.layer !== TEL.liveTickLayer) {
      TEL.liveTickLayer = L.job.layer;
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
        lyLast = x[4] !== "" && x[4] !== undefined ? +x[4] : (L.job.layer >= 0 ? L.job.layer : -1);
      }
      cnt++;
    }
    if (!cnt) return;
    TEL.liveSeq = readings[readings.length - 1][0];

    const prevT = TEL.rows.length ? TEL.rows[TEL.rows.length - 1].t : -0.25;
    const t = Math.max(prevT + 0.05, Number.isFinite(tsLast) && TEL.liveT0 ? tsLast - TEL.liveT0 : prevT + 0.25);
    const tankC = L.heat && L.heat.t != null ? L.heat.t : NaN;
    const cpu = L.sys && L.sys.cpu != null ? L.sys.cpu : NaN;
    if (Number.isFinite(tankC)) TEL.hasHeat = true;

    const wasFull = !TEL.rows.length || (TEL.view[0] <= TEL.full[0] + 1e-3 && TEL.view[1] >= TEL.full[1] - 1e-3);
    const prevSpan = Math.max(1, TEL.view[1] - TEL.view[0]);

    const row = {
      utc: "", t, layer: lyLast, ph: phLast,
      g: gLast, gmin: gMin, gmax: gMax,
      tankC, waitS: NaN, waitEnd: "", heatW: NaN, cpu,
      relV1: NaN, relV2: NaN, sepDeg: NaN, sepKind: "",
      retV1: NaN, retV2: NaN, dlPeak: NaN, dlF: NaN,
      expoFile: NaN, expoSet: NaN, expoUsed: NaN, zRet: NaN, zStep: NaN, heatOn: 0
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
          gMin, gMax, peakG: gMax, peakDeg: NaN, rebEnd: NaN,
          waitS: NaN, waitEnd: "", heatW: NaN,
          relV1: NaN, relV2: NaN, retV1: NaN, retV2: NaN,
          sepDeg: NaN, sepKind: "", geomDeg: NaN, gateDeg: NaN, stopDeg: NaN, savedDeg: NaN,
          cm2: L.limg && L.limg.seq > 0 && L.limg.cm2 > 0 ? L.limg.cm2 : NaN,
          ymax: NaN, zones: NaN, chord: NaN, mono: NaN, startDs: NaN, shortened: 0,
          dlPeak: NaN, dlF: NaN, dlState: "", expoFile: NaN, expoSet: NaN, expoUsed: NaN,
          zRet: NaN, zStep: stepDef, zMm: (prevL && Number.isFinite(prevL.zMm) ? prevL.zMm : 0) + stepDef / 1000,
          cycS: 0, tankC, cpu, flags: []
        };
        TEL.layerMap.set(lyLast, l);
        TEL.layers.push(l);
      } else {
        l.t1 = t; l.i1 = rowIdx;
        if (gMin < l.gMin) l.gMin = gMin;
        if (gMax > l.gMax) l.gMax = gMax;
        if (!Number.isFinite(l.peakG) || gMax > l.peakG) l.peakG = gMax;
        l.cycS = Math.max(0, t - l.t0);
        if (Number.isFinite(tankC)) l.tankC = tankC;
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
    $("tk-samp").textContent = `${TEL.rows.length.toLocaleString()} / ${TEL.hasPeel ? "peel ✓" : "no peel"}`;
    drawAll();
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
    syncDelBtn();
  }

  function syncDelBtn() {
    const b = $("teldel");
    if (!b) return;
    const name = TEL.job || ($("teljob") ? $("teljob").value : "");
    const row = HIST.rows.find(r => r.name === name);
    b.disabled = TEL.mode === "live" || TEL.local || !name || !row || hRun(row);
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
    TEL.pinLayer = null;
    TEL.anoms = [];
    TEL.full = [0, 1];
    TEL.view = [0, 1];
    $("telst").textContent = "No log loaded";
    $("telmsub").textContent = "Select Live or a completed print job, or drop a .csv (+ optional .peel.csv) file here.";
    $("telbadge").hidden = true;
    for (const id of ["tk-layers", "tk-dur", "tk-cyc", "tk-peak", "tk-dw", "tk-sp", "tk-dl", "tk-samp"]) {
      if ($(id)) $(id).textContent = "–";
    }
    $("telanoms").hidden = true;
    $("telanoms").innerHTML = "";
    $("telrst").disabled = true;
    $("telpng").disabled = true;
    renderLayerTable();
    updateInspector();
    buildLegends();
    drawAll();
    syncDelBtn();
  }

  async function handleLocalFiles(fileList) {
    const files = Array.from(fileList || []).filter(f => /\.csv$/i.test(f.name));
    if (!files.length) return;
    let sessTxt = "", peelTxt = "", sessName = "";
    for (const f of files) {
      const txt = await f.text();
      const first = (txt.split(/\r?\n/, 1)[0] || "");
      if (first.includes("peak_deg") && first.includes("stop_deg")) peelTxt = txt;
      else if (first.includes("t_s") && first.includes("g_min")) { sessTxt = txt; sessName = f.name; }
    }
    if (!sessTxt && peelTxt) { toast("Drop the main session .csv together with .peel.csv", true); return; }
    if (!sessTxt) { toast("Unrecognized CSV format", true); return; }
    TEL.mode = "replay";
    TEL.local = true;
    syncModeUi();
    applyDataset(sessTxt, peelTxt, "Local · " + sessName);
  }

  function exportPng() {
    if (!TEL.rows.length) return;
    const dpr = 2; // 3840px-wide (4K UHD) crisp lossless PNG
    const chartW = 1920, h1 = 520, h2 = 380;
    const pad = 24, cardPad = 16, paneHdrH = 26, legPadT = 12, legRowH = 22, gap = 18;
    const fontSans = cssVar("--font-sans");
    const fontMono = cssVar("--font-mono");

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
    const footH = (showAnom || showStg) ? 38 : 0;
    const hdrH = 62;

    const card1H = cardPad + paneHdrH + h1 + legH1 + cardPad;
    const card2H = cardPad + paneHdrH + h2 + legH2 + cardPad;
    const totalW = chartW + cardPad * 2 + pad * 2;
    const totalH = pad + hdrH + card1H + gap + card2H + (footH ? gap + footH : 0) + pad;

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

    const bg = cssVar("--bg"), card = cssVar("--card"), line = cssVar("--line"),
          ink = cssVar("--ink"), ink2 = cssVar("--ink2"), muted = cssVar("--muted");

    const fillRoundRect = (x, y, w, h, r, fill, stroke) => {
      ctx.beginPath();
      if (ctx.roundRect) ctx.roundRect(x, y, w, h, r);
      else ctx.rect(x, y, w, h);
      if (fill) { ctx.fillStyle = fill; ctx.fill(); }
      if (stroke) { ctx.strokeStyle = stroke; ctx.lineWidth = 1; ctx.stroke(); }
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

    // Background
    ctx.fillStyle = bg;
    ctx.fillRect(0, 0, totalW, totalH);

    // Top Header (title, subtitle, range & KPI strip)
    ctx.fillStyle = ink;
    ctx.font = "700 20px " + fontSans;
    ctx.textAlign = "left";
    ctx.fillText($("telst").textContent || "Print Telemetry", pad, pad + 20);

    const rangeStr = TEL.xmode === "layer"
      ? `Range: L${Math.floor(TEL.view[0])} – L${Math.ceil(TEL.view[1])}`
      : `Range: ${fmtClk(TEL.view[0])} – ${fmtClk(TEL.view[1])}`;
    ctx.fillStyle = ink2;
    ctx.font = "600 13px " + fontMono;
    ctx.textAlign = "right";
    ctx.fillText(rangeStr, totalW - pad, pad + 20);

    const kpiStr = [
      $("telmsub").textContent,
      `Peak: ${$("tk-peak").textContent}`,
      `Avg Layer: ${$("tk-cyc").textContent}`,
      `DW: ${$("tk-dw").textContent}`,
      `Smart Peel: ${$("tk-sp").textContent}`,
      `DL: ${$("tk-dl").textContent}`
    ].filter(s => s && !s.endsWith(": –")).join("   ·   ");
    ctx.fillStyle = muted;
    ctx.font = "400 12.5px " + fontSans;
    ctx.textAlign = "left";
    ctx.fillText(fitText(kpiStr, totalW - pad * 2), pad, pad + 44);

    // Helper to draw a chart card + its color-coded legend with descriptions underneath
    const drawCard = (yTop, title, subRight, chartCanvas, chH, seriesList) => {
      const cardX = pad, cardW = chartW + cardPad * 2;
      const legH = seriesList.length ? legPadT + Math.ceil(seriesList.length / legCols) * legRowH + 8 : 8;
      const cardH = cardPad + paneHdrH + chH + legH + cardPad;
      fillRoundRect(cardX, yTop, cardW, cardH, 12, card, line);

      // Pane header
      ctx.fillStyle = ink2;
      ctx.font = "600 12px " + fontSans;
      ctx.textAlign = "left";
      ctx.fillText(title.toUpperCase(), cardX + cardPad, yTop + cardPad + 12);
      if (subRight) {
        ctx.fillStyle = muted;
        ctx.font = "400 12px " + fontSans;
        ctx.textAlign = "right";
        ctx.fillText(subRight, cardX + cardW - cardPad, yTop + cardPad + 12);
      }

      // High-res chart canvas
      const cx = cardX + cardPad, cy = yTop + cardPad + paneHdrH;
      ctx.drawImage(chartCanvas, 0, 0, chartCanvas.width, chartCanvas.height, cx, cy, chartW, chH);
      ctx.strokeStyle = line;
      ctx.lineWidth = 1;
      ctx.strokeRect(cx + 0.5, cy + 0.5, chartW - 1, chH - 1);

      // Legend & descriptions underneath
      const colW = (chartW - 24) / legCols;
      const ly0 = cy + chH + legPadT;
      for (let i = 0; i < seriesList.length; i++) {
        const s = seriesList[i];
        const col = i % legCols, row = Math.floor(i / legCols);
        const lx = cx + col * (colW + 24);
        const ly = ly0 + row * legRowH + 13;
        const scol = cssVar(s.c);

        // Colored swatch bar
        fillRoundRect(lx, ly - 5.5, 18, 4, 2, scol, null);

        // Series name + unit
        const nameTxt = s.name + (s.u ? ` (${s.u})` : "");
        ctx.font = "700 12.5px " + fontSans;
        ctx.fillStyle = scol;
        ctx.textAlign = "left";
        ctx.fillText(nameTxt, lx + 24, ly);
        const nameW = ctx.measureText(nameTxt).width;

        // Description
        const descX = lx + 24 + nameW + 8;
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

    let curY = pad + hdrH;
    curY = drawCard(curY, "Strain Gauge Force, Geometry & Layer Timing", optFlags, oc1, h1, active1);
    curY += gap;
    curY = drawCard(curY, "Algorithms — Tilt Speeds, Smart Peel, Dynamic Lift & System", "Synchronized timeline", oc2, h2, active2);

    // Footer key for Anomalies & Stage Shading
    if (footH) {
      curY += gap;
      fillRoundRect(pad, curY, chartW + cardPad * 2, footH, 10, card, line);
      let fx = pad + cardPad;
      const fy = curY + 23;
      const drawKey = (label, items) => {
        ctx.font = "600 11.5px " + fontSans;
        ctx.fillStyle = muted;
        ctx.textAlign = "left";
        ctx.fillText(label, fx, fy);
        fx += ctx.measureText(label).width + 10;
        for (const [colVar, text] of items) {
          fillRoundRect(fx, fy - 9, 10, 10, 2, cssVar(colVar), null);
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
          ["--bad", "High Force (>P90)"],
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

    const fname = (TEL.job || "telemetry").replace(/\.csv$/, "") + "_telemetry.png";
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

  for (const [id, key, defOn, redraw] of [
    ["telstg",    "sgTelStages",  true,  true],
    ["telenv",    "sgTelEnv",     true,  true],
    ["telanomon", "sgTelAnom",    true,  true],
    ["telfollow", "sgTelFollow",  true,  false],
    ["telmm",     "sgTelMarkers", false, true]
  ]) {
    const el = $(id);
    if (!el) continue;
    try {
      const saved = localStorage.getItem(key);
      el.checked = saved === null ? defOn : saved === "1";
    } catch (e) { el.checked = defOn; }
    el.addEventListener("change", () => {
      try { localStorage.setItem(key, el.checked ? "1" : "0"); } catch (e) {}
      if (redraw) drawAll();
    });
  }
  if ($("teldl")) {
    $("teldl").checked = typeof CDL_ON !== "undefined" ? CDL_ON : true;
    $("teldl").addEventListener("change", () => setDlLimitOn($("teldl").checked));
  }
  if ($("telfill")) {
    $("telfill").checked = typeof CFILL_ON !== "undefined" ? CFILL_ON : true;
    $("telfill").addEventListener("change", () => setForceFillOn($("telfill").checked));
  }
  window._telRedraw = drawAll;
  $("telrst").addEventListener("click", () => { TEL.view = [TEL.full[0], TEL.full[1]]; drawAll(); });
  $("telpng").addEventListener("click", exportPng);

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

  window.addEventListener("resize", () => { if (curTab === "telemetry") drawAll(); });
  // Re-render charts immediately when user switches theme
  new MutationObserver(() => { if (curTab === "telemetry") drawAll(); }).observe(document.documentElement, {attributes: true, attributeFilter: ["data-theme"]});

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
