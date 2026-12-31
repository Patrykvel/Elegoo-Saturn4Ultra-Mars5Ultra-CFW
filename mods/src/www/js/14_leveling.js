// ---------- Calibration Hub Sub-tabs & Inline Bed Leveling Wizard ----------
(function () {
  const CAL_SUBS = {
    exposure: "calstudio",
    efc:      "efccard",
    aw:       "awcard",
    leveling: "lvlcard",
    sensor:   "calforcehub"
  };
  let curCalSub = (() => {
    try { const s = localStorage.getItem("sgCalSub"); return CAL_SUBS[s] ? s : "exposure"; }
    catch (_) { return "exposure"; }
  })();

  function calSubApply() {
    if (typeof curTab !== "undefined" && curTab !== "calibration") return;
    const seg = $("calhubseg");
    if (seg) {
      for (const b of seg.querySelectorAll("button[data-csub]")) {
        const on = b.dataset.csub === curCalSub;
        b.classList.toggle("on", on);
        b.setAttribute("aria-selected", on ? "true" : "false");
      }
    }
    for (const [k, cid] of Object.entries(CAL_SUBS)) {
      const el = $(cid);
      if (el) el.hidden = k !== curCalSub;
    }
    if (curCalSub === "aw") awRender();
    if (curCalSub === "leveling") {
      if (typeof calClose === "function") calClose();
      if (typeof efcOpen === "function") efcOpen(false, true);
      lvlRender();
    } else if (curCalSub === "sensor") {
      lvlStopBlinkIfOn();
      if (typeof efcOpen === "function") efcOpen(false, true);
      if (typeof calOpen === "function" && !(typeof window.calIsOpen === "function" && window.calIsOpen())) calOpen(true);
      else if (typeof calRender === "function") calRender();
    } else if (curCalSub === "efc") {
      lvlStopBlinkIfOn();
      if (typeof calClose === "function") calClose();
      if (typeof efcOpen === "function" && !(typeof EFC !== "undefined" && EFC.open)) efcOpen(true, true);
      else if (typeof efcRender === "function") efcRender();
    } else {
      lvlStopBlinkIfOn();
      if (typeof calClose === "function") calClose();
      if (typeof efcOpen === "function") efcOpen(false, true);
    }
  }
  window.calSubApply = calSubApply;

  function calSubSet(k) {
    if (!CAL_SUBS[k]) return;
    curCalSub = k;
    try { localStorage.setItem("sgCalSub", k); } catch (_) {}
    calSubApply();
  }
  window.calSubSet = calSubSet;

  const hubSeg = $("calhubseg");
  if (hubSeg) {
    hubSeg.addEventListener("click", e => {
      const b = e.target.closest("button[data-csub]");
      if (b) calSubSet(b.dataset.csub);
    });
  }

  // ---------- Bed Leveling Wizard State ----------
  const LVL_STEPS = [
    {id: "prep",   short: "Prepare",     title: "Remove vat, clean LCD and mount dry build plate",             spot: -1, cmd: null},
    {id: "center", short: "Center",      title: "Place puck on blinking Center target (arrow → Front)",        spot: 0,  cmd: "center",   btn: "Measure Center"},
    {id: "fl",     short: "Front-Left",  title: "Move puck to Front-Left (FL) with arrow → Front",             spot: 1,  cmd: "corner 0", btn: "Measure Front-Left"},
    {id: "fr",     short: "Front-Right", title: "Move puck to Front-Right (FR) with arrow → Front",            spot: 2,  cmd: "corner 1", btn: "Measure Front-Right"},
    {id: "bl",     short: "Back-Left",   title: "Move puck to Back-Left (BL) with arrow → Front",              spot: 3,  cmd: "corner 2", btn: "Measure Back-Left"},
    {id: "br",     short: "Back-Right",  title: "Move puck to Back-Right (BR) with arrow → Front",             spot: 4,  cmd: "corner 3", btn: "Measure Back-Right"},
    {id: "adjust", short: "Adjust",      title: "Turn the 2.5 mm Allen screws to match each angle & arrow",    spot: -1, cmd: null}
  ];

  // Plate height between two points; the "Lift to 100 mm" button in Step 1 is separate and does not change
  const LVL_LIFTS = [40, 60, 100];
  // Coarse-thread pitch (mm per turn) of the four leveling screws; the thread differs between build plates
  const LVL_SCREWS = {"0.5": "M3", "0.7": "M4"};
  const lvlPick = (key, list, def) => {
    try { const v = +localStorage.getItem(key); return list.includes(v) ? v : def; }
    catch (_) { return def; }
  };

  const LV = {
    mode: "wizard",     // "wizard" | "paper"
    step: 0,            // 0..6
    fg: 150,            // 150 g trigger -> ~220-260 g repeatable peak at 0.10 mm/s
    lift: lvlPick("sgLvlLift", LVL_LIFTS, 100), // mm, saved in this browser
    pfg: 150,           // 4-paper check stop force
    pitch: lvlPick("sgLvlPitch", [0.5, 0.7], 0.5), // mm/rev, saved in this browser
    refIdx: -1,         // -1 = 4-corner average, 0..3 = specific corner (FL,FR,BL,BR)
    prevBusy: false,
    prevMode: "",
    puckBusy: false,
    singleReprobe: false,
    lastSvgKey: "",
    lastRailKey: "",
    lastInfoStep: -1
  };

  function lvlData() { return (L && L.lvl && L.lvl.ok) ? L.lvl : null; }

  function stepMeasured(step, d) {
    if (step === 0) return true;
    if (!d) return false;
    if (step === 1) return !!d.hc;
    if (step >= 2 && step <= 5) return !!d.hk[step - 2];
    return false;
  }

  function lvlStopBlinkIfOn() {
    const d = lvlData();
    if (d && d.blink) cmd("lvlblink 0").catch(() => {});
  }

  function lvlSyncBlink(autoStart) {
    const d = lvlData();
    if (!d || (L && L.s && L.s.active)) return;
    const spot = LVL_STEPS[LV.step].spot;
    if (spot >= 0) {
      if (autoStart || d.blink) cmd(`lvlblink 1 ${spot}`).catch(() => {});
    } else if (d.blink) {
      cmd("lvlblink 0").catch(() => {});
    }
  }

  // ---------- SVG Generators (telemetry-studio style on var(--canvas-bg)) ----------
  const lvlAnim = !matchMedia("(prefers-reduced-motion: reduce)").matches;
  const svgPulseOp = (dur, hi, lo) => lvlAnim
    ? `<animate attributeName="opacity" values="${hi};${lo};${hi}" dur="${dur}" repeatCount="indefinite"/>`
    : "";

  function svgPrepare() {
    const dotA = svgPulseOp("1.2s", "1", "0.18");
    return `<svg viewBox="0 0 620 228" fill="none" xmlns="http://www.w3.org/2000/svg">
      <defs>
        <linearGradient id="lv-bad" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--bad)" stop-opacity=".30"/><stop offset="100%" stop-color="var(--bad)" stop-opacity=".08"/></linearGradient>
        <linearGradient id="lv-g" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--gfill)" stop-opacity=".30"/><stop offset="100%" stop-color="var(--gfill)" stop-opacity=".08"/></linearGradient>
        <linearGradient id="lv-a" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--warn)" stop-opacity=".32"/><stop offset="100%" stop-color="var(--warn)" stop-opacity=".10"/></linearGradient>
        <linearGradient id="lv-s" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stop-color="var(--fill1)" stop-opacity=".85"/><stop offset="100%" stop-color="var(--card2)" stop-opacity=".40"/></linearGradient>
      </defs>

      <!-- Subtle column dividers -->
      <line x1="206" y1="18" x2="206" y2="210" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 4" opacity=".7"/>
      <line x1="414" y1="18" x2="414" y2="210" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 4" opacity=".7"/>

      <!-- Col 1: Remove Vat -->
      <g transform="translate(0, 8)">
        <path d="M52 108 L62 76 H144 L154 108 Z" fill="url(#lv-bad)" stroke="var(--bad)" stroke-width="1.6" stroke-dasharray="5 3" stroke-linejoin="round"/>
        <line x1="103" y1="68" x2="103" y2="34" stroke="var(--bad)" stroke-width="2.2" stroke-linecap="round"/>
        <path d="M96 41 L103 32 L110 41" stroke="var(--bad)" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"/>
        <rect x="44" y="122" width="118" height="10" rx="3" fill="url(#lv-s)" stroke="var(--bd3)" stroke-width="1.2"/>
        <text x="103" y="162" text-anchor="middle" fill="var(--errtxt)" font-size="12" font-weight="700" font-family="var(--font-sans)">1. Remove Resin Vat</text>
        <text x="103" y="180" text-anchor="middle" fill="var(--muted)" font-size="11" font-family="var(--font-sans)">Wipe LCD glass dry &amp; clean</text>
        <text x="103" y="196" text-anchor="middle" fill="var(--muted)" font-size="11" font-family="var(--font-sans)">(no resin drops)</text>
      </g>

      <!-- Col 2: Dry Build Plate -->
      <g transform="translate(206, 8)">
        <rect x="26" y="124" width="156" height="12" rx="4" fill="url(#lv-s)" stroke="var(--bd3)" stroke-width="1.3"/>
        <rect x="42" y="119" width="124" height="6" rx="2" fill="var(--fill1)" stroke="var(--cblue)" stroke-width="1.2"/>
        <circle cx="62" cy="122" r="2.3" fill="var(--cblue)">${dotA}</circle>
        <circle cx="104" cy="122" r="2.7" fill="var(--ambertxt)">${dotA}</circle>
        <circle cx="146" cy="122" r="2.3" fill="var(--cblue)">${dotA}</circle>
        <rect x="96" y="20" width="16" height="99" rx="3" fill="var(--btnbg)" stroke="var(--bd3)" stroke-width="1.3"/>
        <rect x="86" y="36" width="36" height="16" rx="3" fill="var(--card2)" stroke="var(--gfill)" stroke-width="1.5"/>
        <line x1="122" y1="44" x2="144" y2="44" stroke="var(--gtxt)" stroke-width="2.4" stroke-linecap="round"/>
        <circle cx="145" cy="44" r="2.6" fill="var(--gtxt)"/>
        <path d="M48 70 L55 56 H153 L160 70 Z" fill="url(#lv-g)" stroke="var(--gfill)" stroke-width="1.6" stroke-linejoin="round"/>
        <text x="104" y="162" text-anchor="middle" fill="var(--gtxt)" font-size="12" font-weight="700" font-family="var(--font-sans)">2. Dry Build Plate</text>
        <text x="104" y="180" text-anchor="middle" fill="var(--muted)" font-size="11" font-family="var(--font-sans)">Mounted, clean &amp; lever locked</text>
        <text x="104" y="196" text-anchor="middle" fill="var(--muted)" font-size="11" font-family="var(--font-sans)">(UV stays completely off)</text>
      </g>

      <!-- Col 3: Domed Puck -->
      <g transform="translate(414, 8)">
        <path d="M62 76 V92 A41 12 0 0 0 144 92 V76" fill="url(#lv-a)" stroke="var(--ambertxt)" stroke-width="1.6"/>
        <ellipse cx="103" cy="76" rx="41" ry="12" fill="var(--canvas-bg)" stroke="var(--ambertxt)" stroke-width="1.5"/>
        <path d="M78 75 C78 48, 128 48, 128 75" fill="url(#lv-a)" stroke="var(--ambertxt)" stroke-width="1.8"/>
        <ellipse cx="103" cy="75" rx="25" ry="7" fill="none" stroke="var(--amberbd)" stroke-width="1.1" stroke-dasharray="3 2"/>
        <path d="M98 88 L103 83 L108 88" stroke="var(--ambertxt)" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"/>
        <line x1="152" y1="54" x2="152" y2="92" stroke="var(--ambertxt)" stroke-width="1.3"/>
        <text x="157" y="76" fill="var(--ambertxt)" font-size="10.5" font-weight="700" font-family="var(--font-mono)">5.5mm</text>
        <text x="103" y="162" text-anchor="middle" fill="var(--ambertxt)" font-size="12" font-weight="700" font-family="var(--font-sans)">3. Domed Puck</text>
        <text x="103" y="180" text-anchor="middle" fill="var(--muted)" font-size="11" font-family="var(--font-sans)">Dome top + front notch</text>
        <text x="103" y="196" text-anchor="middle" fill="var(--muted)" font-size="11" font-family="var(--font-sans)">eliminates tilt error</text>
      </g>
    </svg>`;
  }

  function svgSpot(spotIdx, d) {
    // Centered full-width top-down LCD map — instructions live in the left dock (no duplicated text box!)
    // spotIdx: 0=Center, 1=FL, 2=FR, 3=BL, 4=BR
    const pts = [
      {x: 310, y: 126, lbl: "Center", tag: "C",  done: d && d.hc,    val: d && d.hc ? d.zc : null},
      {x: 162, y: 180, lbl: "FL",     tag: "FL", done: d && d.hk[0], val: d && d.hk[0] ? d.zk[0] : null},
      {x: 458, y: 180, lbl: "FR",     tag: "FR", done: d && d.hk[1], val: d && d.hk[1] ? d.zk[1] : null},
      {x: 162, y: 72,  lbl: "BL",     tag: "BL", done: d && d.hk[2], val: d && d.hk[2] ? d.zk[2] : null},
      {x: 458, y: 72,  lbl: "BR",     tag: "BR", done: d && d.hk[3], val: d && d.hk[3] ? d.zk[3] : null}
    ];
    let dots = "";
    for (let i = 0; i < 5; i++) {
      const p = pts[i];
      const pillY = p.y < 100 ? p.y + 28 : p.y - 30;
      if (i === spotIdx) {
        const sonar = lvlAnim
          ? `<circle cx="${p.x}" cy="${p.y}" r="22" fill="none" stroke="var(--ambertxt)" stroke-width="2">` +
            `<animate attributeName="r" values="20;36" dur="1.3s" repeatCount="indefinite"/>` +
            `<animate attributeName="opacity" values="0.85;0" dur="1.3s" repeatCount="indefinite"/>` +
            `</circle>`
          : "";
        dots +=
          sonar +
          `<circle cx="${p.x}" cy="${p.y}" r="24" fill="var(--amberbg)" stroke="var(--ambertxt)" stroke-width="2" stroke-dasharray="4 3">${svgPulseOp("1.3s", "1", "0.42")}</circle>` +
          `<circle cx="${p.x}" cy="${p.y}" r="14" fill="var(--canvas-bg)" stroke="var(--ambertxt)" stroke-width="2"/>` +
          `<path d="M${p.x} ${p.y - 6} V${p.y + 6} M${p.x - 4} ${p.y + 2} L${p.x} ${p.y + 7} L${p.x + 4} ${p.y + 2}" stroke="var(--ambertxt)" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/>`;
        const curTxt = p.done && p.val != null ? `${p.tag} · ${p.val.toFixed(2)} mm ✓` : `Place puck on ${p.lbl}`;
        const pw = p.done ? 124 : 138;
        dots +=
          `<rect x="${p.x - pw / 2}" y="${pillY - 10}" width="${pw}" height="20" rx="10" fill="var(--canvas-bg)" fill-opacity=".92" stroke="${p.done ? "var(--gfill)" : "var(--ambertxt)"}" stroke-width="1.2"/>` +
          `<text x="${p.x}" y="${pillY + 4}" text-anchor="middle" fill="${p.done ? "var(--gtxt)" : "var(--ambertxt)"}" font-size="10.5" font-weight="700" font-family="var(--font-mono)">${curTxt}</text>`;
      } else if (p.done) {
        dots +=
          `<circle cx="${p.x}" cy="${p.y}" r="18" fill="var(--gfill)" opacity=".14"/>` +
          `<circle cx="${p.x}" cy="${p.y}" r="13" fill="var(--onbg)" stroke="var(--gfill)" stroke-width="1.7"/>` +
          `<text x="${p.x}" y="${p.y + 4}" text-anchor="middle" fill="var(--gtxt)" font-size="11" font-weight="700" font-family="var(--font-mono)">✓</text>`;
        if (p.val != null) {
          dots +=
            `<rect x="${p.x - 46}" y="${pillY - 9}" width="92" height="18" rx="9" fill="var(--canvas-bg)" fill-opacity=".86" stroke="var(--gbd)" stroke-width="1"/>` +
            `<text x="${p.x}" y="${pillY + 3.5}" text-anchor="middle" fill="var(--gtxt)" font-size="10" font-weight="600" font-family="var(--font-mono)">${p.tag} ${p.val.toFixed(2)}</text>`;
        }
      } else {
        dots +=
          `<circle cx="${p.x}" cy="${p.y}" r="14" fill="var(--bluebg)" fill-opacity=".55" stroke="var(--cblue)" stroke-width="1.3" stroke-dasharray="3 2" opacity=".75"/>` +
          `<text x="${p.x}" y="${p.y + 4}" text-anchor="middle" fill="var(--cblue)" font-size="10" font-weight="700" font-family="var(--font-mono)">${p.tag}</text>`;
      }
    }
    return `<svg viewBox="0 0 620 264" fill="none" xmlns="http://www.w3.org/2000/svg">
      <text x="310" y="18" text-anchor="middle" fill="var(--muted)" font-size="10.5" font-weight="700" letter-spacing="1.1" font-family="var(--font-sans)">BACK OF PLATE (Z COLUMN)</text>
      <rect x="86" y="28" width="448" height="202" rx="13" fill="var(--card2)" fill-opacity=".42" stroke="var(--bd3)" stroke-width="1.6"/>
      <rect x="102" y="40" width="416" height="178" rx="7" fill="none" stroke="var(--line)" stroke-width="1"/>
      <line x1="310" y1="40" x2="310" y2="218" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 4" opacity=".6"/>
      <line x1="102" y1="126" x2="518" y2="126" stroke="var(--line)" stroke-width="1" stroke-dasharray="3 4" opacity=".6"/>
      ${dots}
      <text x="310" y="252" text-anchor="middle" fill="var(--ink2)" font-size="10.5" font-weight="700" letter-spacing="1.1" font-family="var(--font-sans)">▲ FRONT OF PRINTER (TOUCHSCREEN) · NOTCH POINTS HERE ▲</text>
    </svg>`;
  }

  // Tolerance: 0.015 mm (~11 deg on M3, ~8 deg on M4); corners within it show OK, the others show the exact angle.
  const LVL_TOL_MM = 0.015;

  // Pick reference corner minimizing how many screws must be turned (preferring CW tighten-only
  // over CCW loosen on ties, e.g. when one side hangs low we only tighten the low side).
  function pickAutoRef(zk) {
    let bestIdx = 0, bestNeed = 99, bestLoosen = 99, bestSum = 1e9;
    for (let i = 0; i < 4; i++) {
      const ref = zk[i];
      let need = 0, loosen = 0, sum = 0;
      for (let j = 0; j < 4; j++) {
        const dz = zk[j] - ref;
        const adz = Math.abs(dz);
        sum += adz;
        if (adz > LVL_TOL_MM) {
          need++;
          if (dz < 0) loosen++;
        }
      }
      if (need < bestNeed ||
          (need === bestNeed && loosen < bestLoosen) ||
          (need === bestNeed && loosen === bestLoosen && sum < bestSum)) {
        bestIdx = i; bestNeed = need; bestLoosen = loosen; bestSum = sum;
      }
    }
    return bestIdx;
  }

  function svgAdjust(d) {
    const have4 = d && d.hk[0] && d.hk[1] && d.hk[2] && d.hk[3];
    const zk = have4 ? d.zk : (d && d.sok ? d.sk : null);
    const zc = have4 && d.hc ? d.zc : (d && d.sok ? d.sc : null);
    if (!zk) {
      return `<svg viewBox="0 0 640 160" fill="none" xmlns="http://www.w3.org/2000/svg">
        <rect x="20" y="20" width="600" height="120" rx="10" fill="var(--card)" stroke="var(--line)"/>
        <text x="320" y="75" text-anchor="middle" fill="var(--ink)" font-size="13" font-weight="700" font-family="var(--font-sans)">Measure all 4 corners (Steps 3–6) to see the screw adjustment map</text>
        <text x="320" y="98" text-anchor="middle" fill="var(--muted)" font-size="11.5" font-family="var(--font-sans)">Use the step rail above to measure FL, FR, BL and BR.</text>
      </svg>`;
    }

    const avg = (zk[0] + zk[1] + zk[2] + zk[3]) * 0.25;
    const effRefIdx = (LV.refIdx >= 0 && LV.refIdx <= 3) ? LV.refIdx : pickAutoRef(zk);
    const refVal = zk[effRefIdx];
    const spread = Math.max(...zk) - Math.min(...zk);
    const flatDelta = zc != null ? (zc - avg) : null;

    // Corner layout matching top-down view (BACK at top, FRONT at bottom)
    // zk indices: 0=FL, 1=FR, 2=BL, 3=BR
    const corners = [
      {idx: 2, id: "BL", name: "Back-Left (BL)",   cx: 155, cy: 122, dz: zk[2] - refVal},
      {idx: 3, id: "BR", name: "Back-Right (BR)",  cx: 485, cy: 122, dz: zk[3] - refVal},
      {idx: 0, id: "FL", name: "Front-Left (FL)",  cx: 155, cy: 304, dz: zk[0] - refVal},
      {idx: 1, id: "FR", name: "Front-Right (FR)", cx: 485, cy: 304, dz: zk[1] - refVal}
    ];
    const pt = (cx, cy, r, deg) => {
      const rad = (deg - 90) * Math.PI / 180;
      return [cx + r * Math.cos(rad), cy + r * Math.sin(rad)];
    };

    let body = `<text x="320" y="19" text-anchor="middle" fill="var(--muted)" font-size="11.5" font-weight="700" letter-spacing="1.2" font-family="var(--font-sans)">BACK OF PLATE (Z COLUMN)</text>`
      + `<text x="320" y="421" text-anchor="middle" fill="var(--ink2)" font-size="11.5" font-weight="700" letter-spacing="1.2" font-family="var(--font-sans)">▲ FRONT OF PLATE (FACING YOU) ▲</text>`
      + `<rect x="42" y="30" width="556" height="368" rx="16" fill="var(--card2)" fill-opacity=".42" stroke="var(--bd3)" stroke-width="1.6"/>`
      + `<rect x="56" y="44" width="528" height="340" rx="10" fill="none" stroke="var(--line)" stroke-width="1"/>`
      + `<rect x="256" y="160" width="128" height="106" rx="10" fill="var(--canvas-bg)" fill-opacity=".85" stroke="var(--bd3)" stroke-width="1.4"/>`
      + `<text x="320" y="196" text-anchor="middle" fill="var(--muted)" font-size="10" font-weight="700" letter-spacing=".8" font-family="var(--font-sans)">Z CARRIAGE</text>`
      + `<text x="320" y="218" text-anchor="middle" fill="${spread <= 0.03 ? "var(--gtxt)" : "var(--ambertxt)"}" font-size="12" font-weight="700" font-family="var(--font-mono)">Spread ${spread.toFixed(2)} mm</text>`
      + (flatDelta != null ? `<text x="320" y="238" text-anchor="middle" fill="var(--ink2)" font-size="11" font-family="var(--font-mono)">Center ${flatDelta >= 0 ? "+" : ""}${flatDelta.toFixed(2)}</text>` : "");

    for (const c of corners) {
      const ok = Math.abs(c.dz) <= LVL_TOL_MM;
      const degAbs = Math.round(Math.abs(c.dz) / LV.pitch * 360);
      const cw = c.dz > 0; // Z_hit larger => corner hangs lower => CW (tighten/raise)
      const dir = cw ? 1 : -1;
      const col = ok ? "var(--gtxt)" : (cw ? "var(--ambertxt)" : "var(--cblue)");
      const fillBg = ok ? "var(--onbg)" : (cw ? "var(--amberbg)" : "var(--bluebg)");
      const isRef = LV.refIdx === c.idx;

      body += `<g class="lvl-screw-hit" data-ref="${c.idx}">`;
      body += `<circle cx="${c.cx}" cy="${c.cy}" r="54" fill="var(--card)" stroke="${isRef ? "var(--amberbd)" : "var(--line)"}" stroke-width="${isRef ? "1.8" : "1.1"}"/>`;

      if (!ok) {
        const R_ray = 48, R_arc = 35;
        const [sx, sy] = pt(c.cx, c.cy, R_ray, 0);
        if (degAbs < 360) {
          const [ex, ey] = pt(c.cx, c.cy, R_ray, dir * degAbs);
          const largeArc = degAbs > 180 ? 1 : 0;
          const sweep = cw ? 1 : 0;
          const sectorD = `M ${c.cx} ${c.cy} L ${sx.toFixed(1)} ${sy.toFixed(1)} A ${R_ray} ${R_ray} 0 ${largeArc} ${sweep} ${ex.toFixed(1)} ${ey.toFixed(1)} Z`;
          body += `<path d="${sectorD}" fill="${fillBg}" opacity="0.85"/>`;
          // Line 1: vertical UP (0 deg)
          body += `<line x1="${c.cx}" y1="${c.cy}" x2="${sx.toFixed(1)}" y2="${sy.toFixed(1)}" stroke="var(--ink3)" stroke-width="2" stroke-dasharray="4 3" stroke-linecap="round"/>`;
          // Line 2: exact turn angle on turn side
          body += `<line x1="${c.cx}" y1="${c.cy}" x2="${ex.toFixed(1)}" y2="${ey.toFixed(1)}" stroke="${col}" stroke-width="2.6" stroke-linecap="round"/>`;
          body += `<circle cx="${ex.toFixed(1)}" cy="${ey.toFixed(1)}" r="3.2" fill="${col}"/>`;
          // Curved arrow around screw
          const [asx, asy] = pt(c.cx, c.cy, R_arc, dir * 4);
          const [aex, aey] = pt(c.cx, c.cy, R_arc, dir * Math.min(degAbs, Math.max(12, degAbs - 6)));
          const arcD = `M ${asx.toFixed(1)} ${asy.toFixed(1)} A ${R_arc} ${R_arc} 0 ${largeArc} ${sweep} ${aex.toFixed(1)} ${aey.toFixed(1)}`;
          body += `<path d="${arcD}" stroke="${col}" stroke-width="2.8" stroke-linecap="round" fill="none"/>`;
          const tipDeg = dir * degAbs;
          const [tx, ty] = pt(c.cx, c.cy, R_arc, tipDeg);
          const [b1x, b1y] = pt(c.cx, c.cy, R_arc - 6, tipDeg - dir * 13);
          const [b2x, b2y] = pt(c.cx, c.cy, R_arc + 6, tipDeg - dir * 13);
          body += `<polygon points="${tx.toFixed(1)},${ty.toFixed(1)} ${b1x.toFixed(1)},${b1y.toFixed(1)} ${b2x.toFixed(1)},${b2y.toFixed(1)}" fill="${col}"/>`;
        } else {
          // Multi-turn (>= 360°): subtle full-turn tint + highlighted remainder sector + spiral arrow ending at exact stop ray
          const remDeg = degAbs % 360;
          const visTurns = Math.min(Math.floor(degAbs / 360), 2);
          const totalVisDeg = visTurns * 360 + remDeg;
          body += `<circle cx="${c.cx}" cy="${c.cy}" r="${R_ray}" fill="${fillBg}" opacity="0.28"/>`;
          if (remDeg > 0) {
            const [ex, ey] = pt(c.cx, c.cy, R_ray, dir * remDeg);
            const largeArc = remDeg > 180 ? 1 : 0;
            const sweep = cw ? 1 : 0;
            const sectorD = `M ${c.cx} ${c.cy} L ${sx.toFixed(1)} ${sy.toFixed(1)} A ${R_ray} ${R_ray} 0 ${largeArc} ${sweep} ${ex.toFixed(1)} ${ey.toFixed(1)} Z`;
            body += `<path d="${sectorD}" fill="${fillBg}" opacity="0.85"/>`;
          }
          // Line 1: vertical UP (0 deg)
          body += `<line x1="${c.cx}" y1="${c.cy}" x2="${sx.toFixed(1)}" y2="${sy.toFixed(1)}" stroke="var(--ink3)" stroke-width="2" stroke-dasharray="4 3" stroke-linecap="round"/>`;
          // Line 2: exact final stop angle (remDeg, or 0 deg for exact full turns)
          const [ex, ey] = pt(c.cx, c.cy, R_ray, dir * remDeg);
          body += `<line x1="${c.cx}" y1="${c.cy}" x2="${ex.toFixed(1)}" y2="${ey.toFixed(1)}" stroke="${col}" stroke-width="2.6" stroke-linecap="round"/>`;
          body += `<circle cx="${ex.toFixed(1)}" cy="${ey.toFixed(1)}" r="3.4" fill="${col}"/>`;
          // Smooth spiral from r=22 at 0° to r=40 at totalVisDeg
          const rStart = 22, rEnd = 40;
          const stopDeg = totalVisDeg - 6;
          const steps = Math.max(48, Math.round(stopDeg / 6));
          const pts = [];
          for (let i = 0; i <= steps; i++) {
            const t = i / steps;
            const a = dir * (4 + t * (stopDeg - 4));
            const r = rStart + t * (rEnd - rStart);
            const [px, py] = pt(c.cx, c.cy, r, a);
            pts.push(`${i === 0 ? "M" : "L"} ${px.toFixed(1)} ${py.toFixed(1)}`);
          }
          body += `<path d="${pts.join(" ")}" stroke="${col}" stroke-width="2.4" stroke-linecap="round" fill="none"/>`;
          const tipDeg = dir * totalVisDeg;
          const [tx, ty] = pt(c.cx, c.cy, rEnd, tipDeg);
          const [b1x, b1y] = pt(c.cx, c.cy, rEnd - 5.5, tipDeg - dir * 13);
          const [b2x, b2y] = pt(c.cx, c.cy, rEnd + 5.5, tipDeg - dir * 13);
          body += `<polygon points="${tx.toFixed(1)},${ty.toFixed(1)} ${b1x.toFixed(1)},${b1y.toFixed(1)} ${b2x.toFixed(1)},${b2y.toFixed(1)}" fill="${col}"/>`;
        }
      } else {
        body += `<circle cx="${c.cx}" cy="${c.cy}" r="42" fill="var(--onbg)" stroke="var(--gfill)" stroke-width="1.6" stroke-dasharray="4 3"/>`;
      }

      // Hex screw head
      const hexPts = [];
      for (let i = 0; i < 6; i++) {
        const a = (i * 60 - 30) * Math.PI / 180;
        hexPts.push(`${(c.cx + 6.5 * Math.cos(a)).toFixed(1)},${(c.cy + 6.5 * Math.sin(a)).toFixed(1)}`);
      }
      body += `<circle cx="${c.cx}" cy="${c.cy}" r="14" fill="var(--btnbg)" stroke="${ok ? "var(--gfill)" : "var(--bd3)"}" stroke-width="1.8"/>`;
      body += `<polygon points="${hexPts.join(" ")}" fill="var(--input)" stroke="var(--muted)" stroke-width="1.1"/>`;

      const isTop = c.cy < 200;
      const lblY = isTop ? 58 : 374;
      const badgeY = isTop ? 194 : 232;
      const dzStr = `${c.dz >= 0 ? "+" : ""}${c.dz.toFixed(2)} mm`;
      body += `<text x="${c.cx}" y="${lblY}" text-anchor="middle" fill="var(--ink2)" font-size="11.5" font-weight="700" font-family="var(--font-sans)">${c.name} · ${dzStr}${isRef ? " [REF]" : ""}</text>`;

      let badgeTxt;
      if (ok) {
        badgeTxt = isRef ? "★ REF (0°)" : "✓ OK (level)";
      } else {
        // Klipper-style clock notation: 1 full turn = 60 min, 1 min = 6 deg (HH:MM = turns:minutes)
        const tm = Math.round(degAbs / 6), kt = Math.floor(tm / 60), km = tm % 60;
        const klip = `${String(kt).padStart(2, "0")}:${String(km).padStart(2, "0")}`;
        badgeTxt = `${cw ? "↻" : "↺"} ${degAbs}° · ${klip} ${cw ? "CW" : "CCW"}`;
      }
      const bw = ok ? 132 : 178;
      body += `<rect x="${c.cx - bw / 2}" y="${badgeY - 12}" width="${bw}" height="22" rx="11" fill="${fillBg}" stroke="${col}" stroke-width="1.2"/>`;
      body += `<text x="${c.cx}" y="${badgeY + 3}" text-anchor="middle" fill="${col}" font-size="11.5" font-weight="700" font-family="var(--font-mono)">${badgeTxt}</text>`;
      body += `</g>`;
    }
    return `<svg viewBox="0 0 640 430" fill="none" xmlns="http://www.w3.org/2000/svg">${body}</svg>`;
  }

  function stepCopy(idx) {
    if (idx === 0) return `<ol class="cal-wiz-list">
      <li><span>Remove the resin vat and wipe the LCD clean so no resin drops remain.</span></li>
      <li><span>Mount a clean, dry build plate, lock the lever, and click <b>Home Z</b> below if unhomed.</span></li>
      <li><span>Grab one rigid domed puck (Ø24×5.5 mm from the generator below, or any rigid 2–15 mm spacer), then click <b>Start Leveling →</b>.</span></li>
    </ol>`;
    if (idx === 1) return `Place the puck on the blinking <b>Center</b> ring with its rim notch pointing toward the <b>Front</b> of the printer, then click <b>Measure Center</b>.`;
    if (idx >= 2 && idx <= 5) return `Slide the <b>same puck</b> to the highlighted corner ring (keeping its rim notch pointing toward the <b>Front</b>), hands off, and click <b>${LVL_STEPS[idx].btn}</b>.`;
    return `Turn each <b>2.5 mm Allen screw</b> from the vertical dashed line to the solid colored line: <b>amber CW</b> tightens (raises that corner), <b>blue CCW</b> loosens (lowers it). Clock format <b>HH:MM</b> means full turns + minutes (e.g. 00:15 = quarter turn = 90°). Click any corner on the map to use it as the 0° reference.`;
  }

  function renderRail(d) {
    const rail = $("lvlrail");
    if (!rail) return;
    const key = `${LV.step}|${d ? `${d.hc},${d.hk.join("")}` : "0"}`;
    if (key === LV.lastRailKey) return;
    LV.lastRailKey = key;
    let html = "";
    for (let i = 0; i < LVL_STEPS.length; i++) {
      const cur = i === LV.step;
      const done = !cur && (
        (i === 0 && LV.step > 0) ||
        (i === 1 && !!(d && d.hc)) ||
        (i >= 2 && i <= 5 && !!(d && d.hk[i - 2]))
      );
      const cls = "lvl-step" + (cur ? " cur" : (done ? " done" : ""));
      html += `<div class="${cls}"${cur ? ' aria-current="step"' : ""}><span class="lvl-step-n">${done ? "✓" : i + 1}</span><span class="lvl-step-l">${LVL_STEPS[i].short}</span></div>`;
    }
    rail.innerHTML = html;
  }

  function renderLastSaved(d) {
    const pill = $("lvllastpill"), meta = $("lvllastmeta");
    if (!pill) return;
    if (!d || !d.sok) {
      pill.hidden = true;
      if (meta) meta.textContent = "";
      return;
    }
    const avg = (d.sk[0] + d.sk[1] + d.sk[2] + d.sk[3]) * 0.25;
    const spread = Math.max(...d.sk) - Math.min(...d.sk);
    const flat = d.sc - avg;
    pill.hidden = false;
    pill.textContent = `Last: Δ ${spread.toFixed(2)} mm` + (spread <= 0.05 ? " ✓" : "");
    pill.classList.toggle("on", spread <= 0.05);
    const dt = d.sts > 1000000000 ? new Date(d.sts * 1000).toLocaleDateString() : "";
    if (meta) meta.textContent = `Last saved: Δ ${spread.toFixed(2)} mm · Center ${flat >= 0 ? "+" : ""}${flat.toFixed(2)} mm · ${d.sfg} g${dt ? " · " + dt : ""}`;
  }

  function lvlRender() {
    if (!$("lvlcard")) return;
    const d = lvlData();
    const busy = !!(d && d.busy);
    const printing = !!(L && L.s && L.s.active);

    // Detect probe completion -> toast & auto-advance wizard step
    if (LV.prevBusy && !busy && d) {
      if (d.err) {
        toast(d.err, true);
      } else if (LV.mode === "wizard" && LV.prevMode && LV.prevMode !== "paper") {
        toast(d.msg || "Measurement recorded");
        const modeToStep = {center: 1, fl: 2, fr: 3, bl: 4, br: 5};
        const finishedStep = modeToStep[LV.prevMode];
        if (finishedStep === LV.step && LV.step < 6) {
          if (LV.singleReprobe) {
            LV.singleReprobe = false;
            LV.step = 6;
          } else {
            LV.step++;
          }
          lvlSyncBlink(false);
        }
      } else if (LV.mode === "paper" && d.msg) {
        toast(d.msg);
      }
    }
    LV.prevBusy = busy;
    LV.prevMode = d ? d.mode : "";

    // Top status pill
    const pill = $("lvlpill");
    if (pill) {
      pill.textContent = !d ? "Unavailable" : (busy ? `Probing (${d.mode})…` : (d.blink ? "LCD 2 Hz ON" : "Ready"));
      pill.classList.toggle("on", !!(d && (busy || d.blink)));
    }

    // Mode visibility
    $("lvlwiz").hidden = LV.mode !== "wizard";
    $("lvlpaper").hidden = LV.mode !== "paper";

    // Wizard step UI (show ONLY what belongs to the current step, memoized to prevent hover flicker)
    const st = LVL_STEPS[LV.step];
    renderRail(d);
    $("lvlkicker").textContent = `Step ${LV.step + 1} of ${LVL_STEPS.length} · ${st.short}`;
    const vb = $("lvlvbadge");
    if (vb) {
      if (LV.step === 6) vb.textContent = `${LVL_SCREWS[LV.pitch]} · ${LV.pitch} mm/rev`;
      else if (d && d.blink) vb.textContent = "LCD 2 Hz · UV OFF";
      else vb.textContent = "UV: OFF";
    }
    $("lvltitle").textContent = st.title;
    if (LV.lastInfoStep !== LV.step) {
      LV.lastInfoStep = LV.step;
      $("lvlinfo").innerHTML = stepCopy(LV.step);
    }
    $("lvlpuckbox").hidden = LV.step !== 0;
    $("lvllive").hidden = LV.step < 1 || LV.step > 5;
    $("lvlpitchbox").hidden = LV.step !== 6;
    if (LV.step === 6) {
      const have4 = d && d.hk[0] && d.hk[1] && d.hk[2] && d.hk[3];
      const zk = have4 ? d.zk : (d && d.sok ? d.sk : null);
      const zc = have4 && d.hc ? d.zc : (d && d.sok ? d.sc : null);
      if (zk) {
        const avg = (zk[0] + zk[1] + zk[2] + zk[3]) * 0.25;
        const spread = Math.max(...zk) - Math.min(...zk);
        $("lvlspread").textContent = `${spread.toFixed(2)} mm` + (spread <= 0.03 ? " ✓" : "");
        $("lvlflat").textContent = zc != null ? `${(zc - avg) >= 0 ? "+" : ""}${(zc - avg).toFixed(2)} mm` : "–";
      } else {
        $("lvlspread").textContent = "–";
        $("lvlflat").textContent = "–";
      }
    }

    // SVG (rebuild only when key changes so blink animation stays smooth)
    const svgKey = `${LV.step}|${LV.pitch}|${LV.refIdx}|${LV.fg}|${d ? `${d.hc},${d.zc.toFixed(3)},${d.hk.join("")},${d.zk.map(x => x.toFixed(3)).join(",")},${d.sok}` : "none"}`;
    if (svgKey !== LV.lastSvgKey) {
      LV.lastSvgKey = svgKey;
      const box = $("lvlsvg");
      if (box) {
        if (LV.step === 0) box.innerHTML = svgPrepare();
        else if (LV.step >= 1 && LV.step <= 5) box.innerHTML = svgSpot(st.spot, d);
        else box.innerHTML = svgAdjust(d);
      }
    }

    // Live telemetry strip
    const liveG = L && typeof L.g === "number" ? L.g : (d ? d.g : null);
    const liveZ = L && L.heat && typeof L.heat.z === "number" ? L.heat.z : (d ? d.z : null);
    $("lvlst").textContent = d ? (d.err || d.msg || (busy ? "Probing…" : "Idle")) : "Not available";
    $("lvlg").textContent = liveG != null ? `${liveG.toFixed(0)} g` : "–";
    $("lvlz").textContent = liveZ != null ? `${liveZ.toFixed(2)} mm` : "–";

    // LCD blink button
    const bb = $("lvlblinkbtn");
    if (bb) {
      const bon = !!(d && d.blink);
      bb.textContent = bon ? "LCD Targets: ON (2 Hz)" : "LCD Targets: Off";
      bb.classList.toggle("primary", bon);
      bb.disabled = !d || printing;
    }

    for (const b of $("lvllift").querySelectorAll("button[data-lift]")) {
      const on = +b.dataset.lift === LV.lift;
      b.classList.toggle("on", on);
      b.setAttribute("aria-pressed", on ? "true" : "false");
      b.disabled = !d || busy || printing;
    }

    for (const b of $("lvlpitch").querySelectorAll("button[data-pitch]")) {
      const on = +b.dataset.pitch === LV.pitch;
      b.classList.toggle("on", on);
      b.setAttribute("aria-pressed", on ? "true" : "false");
    }

    // Wizard action buttons
    $("lvlback").hidden = LV.step === 0;
    $("lvlback").disabled = LV.step === 0 || busy;
    $("lvlnext").hidden = LV.step === 6;
    $("lvlnext").textContent = LV.step === 0 ? "Start Leveling →" : "Next →";
    $("lvlnext").disabled = busy || !stepMeasured(LV.step, d);
    $("lvlnext").classList.toggle("primary", LV.step === 0);
    if ($("lvlhome")) $("lvlhome").disabled = !d || busy || printing;
    if ($("lvllift40")) $("lvllift40").disabled = !d || busy || printing;
    const pb = $("lvlprobe");
    pb.hidden = !st.cmd;
    if (st.cmd) {
      pb.textContent = busy ? "Probing…" : `${st.btn} (${LV.fg} g)`;
      pb.disabled = !d || busy || printing;
    }
    $("lvlstop").hidden = !busy;
    const have4 = !!(d && d.hk[0] && d.hk[1] && d.hk[2] && d.hk[3]);
    $("lvlreprobe").hidden = LV.step !== 6;
    $("lvlreprobe").disabled = !d || busy || printing;
    if ($("lvlre1row")) {
      for (const b of $("lvlre1row").querySelectorAll("button[data-re1]")) {
        b.disabled = !d || !d.hc || busy || printing;
      }
    }
    $("lvlsave").hidden = LV.step !== 6 || !have4;
    $("lvlsave").disabled = !d || busy;
    $("lvlclear").disabled = !d || busy;

    // Sidebar reference label & last saved card
    const refNames = ["Front-Left (FL)", "Front-Right (FR)", "Back-Left (BL)", "Back-Right (BR)"];
    $("lvlreflbl").textContent = LV.refIdx >= 0
      ? `Reference corner: ${refNames[LV.refIdx]} (click it again for Auto, or click another corner)`
      : "Reference corner: Auto (fewest turns · click any corner on the map to change)";
    renderLastSaved(d);

    // Mode 2: Low-Force 4-Paper Check
    $("lvlpg").textContent = liveG != null ? `${liveG.toFixed(0)} g` : "–";
    $("lvlpz").textContent = liveZ != null ? `${liveZ.toFixed(2)} mm` : "–";
    $("lvlptouch").textContent = busy && d.mode === "paper" ? "Probing…" : `Touch Down (${LV.pfg} g)`;
    const pvb = $("lvlpvbadge");
    if (pvb) pvb.textContent = `Stops @ ${LV.pfg} g · No Spring Flex`;
    $("lvlptouch").disabled = !d || busy || printing;
    $("lvlplift").disabled = !d || busy || printing;
    $("lvlpstop").disabled = !d || printing;
    for (const jb of $("lvlpaper").querySelectorAll("button[data-jog]")) jb.disabled = !d || busy || printing;
    if (d && (d.mode === "paper" || d.err)) {
      $("lvlpmsg").textContent = d.err || d.msg || "Idle";
    }
  }
  window.lvlRender = lvlRender;

  // ---------- Event Wiring ----------
  $("lvlmode").addEventListener("click", e => {
    const b = e.target.closest("button[data-lm]");
    if (!b) return;
    LV.mode = b.dataset.lm;
    if (LV.mode !== "wizard") lvlStopBlinkIfOn();
    for (const x of $("lvlmode").querySelectorAll("button[data-lm]")) {
      const on = x === b;
      x.classList.toggle("on", on);
      x.setAttribute("aria-selected", on ? "true" : "false");
    }
    lvlRender();
  });

  $("lvlback").addEventListener("click", () => {
    if (LV.step > 0) {
      LV.step--;
      lvlSyncBlink(false);
      lvlRender();
    }
  });
  $("lvlnext").addEventListener("click", () => {
    const d = lvlData();
    if (LV.step < LVL_STEPS.length - 1 && stepMeasured(LV.step, d)) {
      const fromPrep = LV.step === 0;
      LV.step++;
      lvlSyncBlink(fromPrep);
      lvlRender();
    }
  });

  if ($("lvlhome")) {
    $("lvlhome").addEventListener("click", async () => {
      try { await cmd("zhome"); toast("Homing Z axis…"); }
      catch (e) { toast(e.message, true); }
    });
  }
  if ($("lvllift40")) {
    $("lvllift40").addEventListener("click", async () => {
      try { await cmd("zmove 100"); toast("Lifting plate to Z=100 mm…"); }
      catch (e) { toast(e.message, true); }
    });
  }

  $("lvlblinkbtn").addEventListener("click", async () => {
    const d = lvlData();
    const bon = !!(d && d.blink);
    const spot = LVL_STEPS[LV.step].spot >= 0 ? LVL_STEPS[LV.step].spot : 0;
    try {
      await cmd(bon ? "lvlblink 0" : `lvlblink 1 ${spot}`);
      toast(bon ? "LCD targets off" : "LCD 2 Hz targets on (UV OFF)");
    } catch (e) { toast(e.message, true); }
  });

  // Click any corner on Step 7 diagram to toggle it as 0° reference
  $("lvlsvg").addEventListener("click", e => {
    const g = e.target.closest(".lvl-screw-hit");
    if (!g) return;
    const idx = +g.dataset.ref;
    LV.refIdx = LV.refIdx === idx ? -1 : idx;
    lvlRender();
  });

  $("lvllift").addEventListener("click", e => {
    const b = e.target.closest("button[data-lift]");
    if (!b || b.disabled) return;
    LV.lift = +b.dataset.lift;
    try { localStorage.setItem("sgLvlLift", String(LV.lift)); } catch (_) {}
    lvlRender();
  });

  $("lvlpitch").addEventListener("click", e => {
    const b = e.target.closest("button[data-pitch]");
    if (!b) return;
    LV.pitch = +b.dataset.pitch;
    try { localStorage.setItem("sgLvlPitch", String(LV.pitch)); } catch (_) {}
    lvlRender();
  });

  $("lvlprobe").addEventListener("click", async () => {
    const st = LVL_STEPS[LV.step];
    if (!st.cmd) return;
    try {
      await cmd(`lvlprobe ${st.cmd} ${LV.fg} ${LV.lift}`);
    } catch (e) { toast(e.message, true); }
  });

  $("lvlstop").addEventListener("click", async () => {
    try { await cmd("lvlprobe stop"); toast("Leveling probe stopped"); }
    catch (e) { toast(e.message, true); }
  });

  $("lvlreprobe").addEventListener("click", () => {
    LV.singleReprobe = false;
    LV.step = 2; // Jump straight to Front-Left (Center puck height already learned)
    lvlSyncBlink(true);
    lvlRender();
  });

  if ($("lvlre1row")) {
    $("lvlre1row").addEventListener("click", e => {
      const b = e.target.closest("button[data-re1]");
      if (!b || b.disabled) return;
      const idx = +b.dataset.re1; // 0=FL, 1=FR, 2=BL, 3=BR
      LV.singleReprobe = true;
      LV.step = 2 + idx;
      lvlSyncBlink(true);
      lvlRender();
    });
  }

  $("lvlsave").addEventListener("click", async () => {
    try { await cmd("lvlprobe save"); toast("Bed leveling result saved"); }
    catch (e) { toast(e.message, true); }
  });

  $("lvlclear").addEventListener("click", async () => {
    try {
      lvlStopBlinkIfOn();
      await cmd("lvlprobe clear");
      LV.step = 0;
      LV.refIdx = -1;
      LV.singleReprobe = false;
      toast("Leveling readings reset");
      lvlRender();
    } catch (e) { toast(e.message, true); }
  });

  // Low-Force 4-Paper Check actions
  $("lvlptouch").addEventListener("click", async () => {
    try { await cmd(`lvlprobe paper ${LV.pfg}`); }
    catch (e) { toast(e.message, true); }
  });
  $("lvlplift").addEventListener("click", async () => {
    try { await cmd("zmove +15"); toast("Lifting plate +15 mm"); }
    catch (e) { toast(e.message, true); }
  });
  $("lvlpstop").addEventListener("click", async () => {
    try { await cmd("lvlprobe stop"); await cmd("zstop"); toast("Stopped"); }
    catch (e) { toast(e.message, true); }
  });
  $("lvlpaper").addEventListener("click", async e => {
    const b = e.target.closest("button[data-jog]");
    if (!b || b.disabled) return;
    try { await cmd(`lvlprobe jog ${b.dataset.jog}`); }
    catch (err) { toast(err.message, true); }
  });

  // Calibration Puck .goo Generator
  async function runPuckGen(doUpload) {
    if (LV.puckBusy || typeof window.lvlGenPuckGOO !== "function") return;
    const msg = $("lvlpuckmsg");
    const withSpacers = !!($("lvlpucksp") && $("lvlpucksp").checked);
    if (doUpload) {
      const ok = await ask({
        title: withSpacers ? "Upload & Print Puck + 6× 3mm Spacers?" : "Upload & Print Domed Calibration Puck?",
        body: withSpacers
          ? "Generates <code>_cfw_level_puck_5mm.goo</code> (Ø24 × 5.5 mm domed puck + 6× Ø8.0/6.25 × 3.0 mm M3 leveling spacers, 4 + 2 spares, 0 min extra) using your active Resin Profile, uploads it to the printer, and starts printing immediately."
          : "Generates <code>_cfw_level_puck_5mm.goo</code> (Ø24 × 5.5 mm flat base with centered spherical dome &amp; front rim notch) using your active Resin Profile, uploads it to the printer, and starts printing immediately.",
        ok: "Upload & Print"
      });
      if (!ok) return;
    }
    LV.puckBusy = true;
    $("lvlpuckdl").disabled = true;
    $("lvlpuckpr").disabled = true;
    if ($("lvlpucksp")) $("lvlpucksp").disabled = true;
    try {
      const fname = await window.lvlGenPuckGOO(doUpload, (_p, txt) => { if (msg) msg.textContent = txt; }, {spacers: withSpacers});
      if (doUpload) {
        let started = false, lastErr = null;
        for (let attempt = 0; attempt < 6; attempt++) {
          await new Promise(r => setTimeout(r, attempt === 0 ? 2000 : 1500));
          if (msg) msg.textContent = attempt === 0 ? `Starting ${fname}…` : `Waiting for printer ready (${attempt + 1}/6)…`;
          try {
            await sdcpAck(128, {Filename: "/local/" + fname, StartLayer: 0});
            started = true;
            break;
          } catch (e1) { lastErr = e1; }
        }
        if (!started) throw lastErr || new Error("the printer refused to start");
        if (msg) msg.textContent = `Print started: ${fname}`;
        toast(`Calibration puck print started (${fname})`);
      } else {
        if (msg) msg.textContent = `Downloaded ${fname}`;
        toast(`Downloaded ${fname}`);
      }
    } catch (e) {
      if (msg) msg.textContent = `Error: ${e.message}`;
      toast(e.message, true);
    } finally {
      LV.puckBusy = false;
      $("lvlpuckdl").disabled = false;
      $("lvlpuckpr").disabled = false;
      if ($("lvlpucksp")) $("lvlpucksp").disabled = false;
    }
  }
  $("lvlpuckdl").addEventListener("click", () => runPuckGen(false));
  $("lvlpuckpr").addEventListener("click", () => runPuckGen(true));
  if ($("lvlspstl")) {
    $("lvlspstl").addEventListener("click", () => {
      if (typeof window.lvlDownloadSpacerSTL !== "function") return;
      const fn = window.lvlDownloadSpacerSTL();
      toast(`Downloaded ${fn} (print 4–6× in PETG/ABS)`);
    });
  }

  // Initial sync
  calSubApply();
})();
