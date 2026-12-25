// ---------- Universal persistent Hide/Show + Drag-and-Drop card reordering ----------
(function () {
  const K_FOLD = "sgFolded", K_CLOSED = "sgClosed", K_ORDER = "sgOrder", K_COL = "sgCols";
  const loadObj = k => { try { const v = JSON.parse(localStorage.getItem(k) || "{}"); return v && typeof v === "object" ? v : {}; } catch (e) { return {}; } };
  const saveObj = (k, v) => { try { localStorage.setItem(k, JSON.stringify(v)); } catch (e) {} };

  const folded = loadObj(K_FOLD);
  const closed = loadObj(K_CLOSED);
  const orderMap = loadObj(K_ORDER);
  const colMap = loadObj(K_COL);

  window.cardClosedMap = () => closed;

  function syncMasonry(card) {
    if (WIDE && WIDE.active && card) {
      requestAnimationFrame(() => {
        WIDE.masSpan(card);
        if (card.id === "forcecard" && !card.classList.contains("folded")) drawChart();
      });
    } else if (card && card.id === "forcecard" && !card.classList.contains("folded")) {
      requestAnimationFrame(drawChart);
    }
  }

  // 1. Settings card (#setcard) has its own #setopen / #setbody toggle — persist it in sgFolded
  if ($("setopen") && $("setbody")) {
    const applySet = open => {
      $("setbody").hidden = !open;
      $("setopen").setAttribute("aria-expanded", open ? "true" : "false");
      $("setopen").textContent = open ? "Hide" : "Show";
      syncMasonry($("setcard"));
    };
    // Default: open unless user explicitly folded it
    applySet(folded.setcard !== true);
    $("setopen").addEventListener("click", () => {
      const open = $("setbody").hidden;
      folded.setcard = !open;
      saveObj(K_FOLD, folded);
      applySet(open);
    });
  }

  // 2. Universal Hide/Show button + Drag handle on EVERY card with a header
  const cards = Array.from(document.querySelectorAll("section.card[id]"));
  for (const card of cards) {
    const id = card.id;
    const head = card.querySelector(":scope > .cal-head, :scope > .files-head");
    if (!head) continue;

    // Add persistent Hide/Show button to all cards except #setcard (handled above)
    if (id !== "setcard") {
      let host = head.querySelector(":scope > .hbtns, :scope > .fbtns") || head.querySelector(".hbtns, .fbtns");
      if (!host) {
        host = document.createElement("span");
        host.className = "hbtns";
        // Gather any right-side header controls (pills, ?, ×) into .hbtns so they stay grouped on the far right
        const extras = Array.from(head.children).slice(1);
        head.appendChild(host);
        for (const el of extras) host.appendChild(el);
      } else if (host.parentNode === head) {
        // Move any stray direct-child × or ? buttons next to .hbtns into .hbtns
        for (const el of Array.from(head.children).slice(1)) {
          if (el !== host && el.matches("button.x, button.qbtn, .dlpill")) host.appendChild(el);
        }
      }
      const b = document.createElement("button");
      b.type = "button";
      b.className = "foldbtn";
      b.setAttribute("aria-controls", id);
      const setFold = isFolded => {
        card.classList.toggle("folded", isFolded);
        b.textContent = isFolded ? "Show" : "Hide";
        b.setAttribute("aria-expanded", isFolded ? "false" : "true");
        syncMasonry(card);
      };
      setFold(!!folded[id]);
      b.addEventListener("click", () => {
        const next = !card.classList.contains("folded");
        if (next) folded[id] = 1; else delete folded[id];
        saveObj(K_FOLD, folded);
        setFold(next);
      });
      // Always place: [status pills] [Hide] [?] [×] (× strictly last on the far right!)
      const xInHost = host.querySelector("button.x");
      const qInHost = host.querySelector("button.qbtn");
      if (qInHost) host.insertBefore(b, qInHost);
      else if (xInHost) host.insertBefore(b, xInHost);
      else host.appendChild(b);
      if (xInHost) host.appendChild(xInHost);
    }

    // Track explicit '×' close buttons so auto-open tabs respect user dismissal
    const xbtn = head.querySelector("button.x");
    if (xbtn) {
      xbtn.addEventListener("click", () => {
        closed[id] = 1;
        saveObj(K_CLOSED, closed);
      });
    }

    // Add 6-dot drag handle (⋮⋮) at the left of the card header
    const handle = document.createElement("span");
    handle.className = "dragh";
    handle.textContent = "⋮⋮";
    handle.dataset.tipT = "Drag to Reorder Card";
    handle.setAttribute("aria-hidden", "true");
    const firstChild = head.firstElementChild;
    if (firstChild) {
      const wrap = document.createElement("div");
      wrap.className = "cal-head-l";
      head.insertBefore(wrap, firstChild);
      wrap.append(handle, firstChild);
    } else {
      head.prepend(handle);
    }

    // Enable drag only when initiated from the handle so inputs/buttons/text stay normal
    handle.addEventListener("pointerdown", () => { card.draggable = true; });
    const disarm = () => { card.draggable = false; };
    handle.addEventListener("pointerup", disarm);
    handle.addEventListener("pointercancel", disarm);
    card.addEventListener("dragend", () => {
      card.draggable = false;
      card.classList.remove("dragging");
      document.body.classList.remove("card-dragging");
      for (const c of cards) c.classList.remove("drag-over");
      if (WIDE && WIDE.za) WIDE.za.classList.remove("drag-over-col");
      if (WIDE && WIDE.work) WIDE.work.classList.remove("drag-over-col");
      dragId = null;
    });
  }

  // Clear closed flag if user explicitly clicks a feature row to open its card
  document.addEventListener("click", e => {
    const b = e.target.closest("[data-open], #xmopen, #zmopen, #fxopen");
    if (!b) return;
    const key = b.dataset.open || b.id;
    const cid = typeof FEAT_CARD === "object" && FEAT_CARD[key];
    if (cid && closed[cid]) {
      delete closed[cid];
      saveObj(K_CLOSED, closed);
    }
    if (cid && folded[cid]) {
      delete folded[cid];
      saveObj(K_FOLD, folded);
      const c = $(cid);
      if (c) {
        c.classList.remove("folded");
        const fb = c.querySelector(".foldbtn");
        if (fb) { fb.textContent = "Hide"; fb.setAttribute("aria-expanded", "true"); }
      }
    }
  }, true);

  // 3. Drag-and-Drop reordering within each container (and across left/right columns in Files & Exposure) & per-tab persistence
  let dragId = null;

  const isFilesZone = z => !!(WIDE && WIDE.active && document.body.dataset.tab === "files" && (z === WIDE.za || z === WIDE.work));
  const canDropBetween = (src, targetParent) => {
    if (!src || !targetParent) return false;
    if (src.parentNode === targetParent) return true;
    return isFilesZone(src.parentNode) && isFilesZone(targetParent);
  };

  function applySavedOrder(tab) {
    if (WIDE && WIDE.active && tab === "files" && typeof TAB_CARDS === "object" && Array.isArray(TAB_CARDS.files)) {
      for (const id of TAB_CARDS.files) {
        const el = $(id);
        if (!el) continue;
        const want = colMap[id] === "za" ? WIDE.za : colMap[id] === "work" ? WIDE.work : null;
        if (want && el.parentNode !== want) {
          el.style.gridRowEnd = "";
          want.appendChild(el);
        }
      }
    }
    const list = orderMap[tab];
    for (const c of cards) {
      if (!c.classList.contains("tab-off")) {
        if (Array.isArray(list)) {
          const idx = list.indexOf(c.id);
          c.style.order = idx >= 0 ? String((idx + 1) * 10) : "";
        } else {
          c.style.order = "";
        }
      }
    }
    if (WIDE && WIDE.active) {
      WIDE.syncCols();
      requestAnimationFrame(() => { for (const el of WIDE.work.children) WIDE.masSpan(el); });
    }
  }

  function saveContainerOrder(container, apply = true) {
    const tab = document.body.dataset.tab || "overview";
    // Collect visible cards in visual order (sorted by current computed order, then DOM index)
    const vis = Array.from(container.children).filter(el => el.classList && el.classList.contains("card") && !el.classList.contains("tab-off"));
    vis.sort((a, b) => (parseInt(getComputedStyle(a).order, 10) || 0) - (parseInt(getComputedStyle(b).order, 10) || 0));
    const existing = Array.isArray(orderMap[tab]) ? orderMap[tab].filter(id => !vis.some(v => v.id === id)) : [];
    const merged = [...vis.map(v => v.id), ...existing];
    orderMap[tab] = merged;
    saveObj(K_ORDER, orderMap);
    if (apply) applySavedOrder(tab);
  }

  for (const card of cards) {
    card.addEventListener("dragstart", e => {
      if (!card.draggable) { e.preventDefault(); return; }
      dragId = card.id;
      card.classList.add("dragging");
      document.body.classList.add("card-dragging");
      e.dataTransfer.effectAllowed = "move";
      try { e.dataTransfer.setData("text/plain", card.id); } catch (err) {}
    });
    card.addEventListener("dragover", e => {
      if (!dragId || dragId === card.id) return;
      const src = $(dragId);
      if (!canDropBetween(src, card.parentNode)) return;
      e.preventDefault();
      e.stopPropagation();
      e.dataTransfer.dropEffect = "move";
      if (WIDE && WIDE.za) WIDE.za.classList.remove("drag-over-col");
      if (WIDE && WIDE.work) WIDE.work.classList.remove("drag-over-col");
      card.classList.add("drag-over");
    });
    card.addEventListener("dragleave", () => card.classList.remove("drag-over"));
    card.addEventListener("drop", e => {
      card.classList.remove("drag-over");
      if (WIDE && WIDE.za) WIDE.za.classList.remove("drag-over-col");
      if (WIDE && WIDE.work) WIDE.work.classList.remove("drag-over-col");
      if (!dragId || dragId === card.id) return;
      const src = $(dragId);
      if (!canDropBetween(src, card.parentNode)) return;
      e.preventDefault();
      e.stopPropagation();
      const oldParent = src.parentNode;
      const parent = card.parentNode;
      const cross = oldParent !== parent;
      if (cross) {
        src.style.gridRowEnd = "";
        parent.appendChild(src);
        colMap[src.id] = parent === WIDE.za ? "za" : "work";
        saveObj(K_COL, colMap);
      }
      const vis = Array.from(parent.children).filter(el => el.classList && el.classList.contains("card") && !el.classList.contains("tab-off") && el !== src);
      vis.sort((a, b) => (parseInt(getComputedStyle(a).order, 10) || 0) - (parseInt(getComputedStyle(b).order, 10) || 0));
      const toIdx = vis.indexOf(card);
      if (toIdx < 0) return;
      const rect = card.getBoundingClientRect();
      const after = e.clientY > rect.top + rect.height / 2;
      vis.splice(toIdx + (after ? 1 : 0), 0, src);
      vis.forEach((el, i) => { el.style.order = String((i + 1) * 10); });
      if (cross) saveContainerOrder(oldParent, false);
      saveContainerOrder(parent);
      if (typeof drawChart === "function") requestAnimationFrame(drawChart);
    });
  }

  // Allow dropping into empty space / an empty column on Files & Exposure
  for (const zone of [WIDE && WIDE.za, WIDE && WIDE.work]) {
    if (!zone) continue;
    zone.addEventListener("dragover", e => {
      if (!dragId) return;
      const src = $(dragId);
      if (!src || !isFilesZone(zone) || !isFilesZone(src.parentNode)) return;
      e.preventDefault();
      e.dataTransfer.dropEffect = "move";
      zone.classList.add("drag-over-col");
    });
    zone.addEventListener("dragleave", e => {
      if (!zone.contains(e.relatedTarget)) zone.classList.remove("drag-over-col");
    });
    zone.addEventListener("drop", e => {
      zone.classList.remove("drag-over-col");
      if (!dragId) return;
      const src = $(dragId);
      if (!src || !isFilesZone(zone) || !isFilesZone(src.parentNode)) return;
      e.preventDefault();
      const oldParent = src.parentNode;
      const cross = oldParent !== zone;
      if (cross) {
        src.style.gridRowEnd = "";
        zone.appendChild(src);
        colMap[src.id] = zone === WIDE.za ? "za" : "work";
        saveObj(K_COL, colMap);
      }
      const vis = Array.from(zone.children).filter(el => el.classList && el.classList.contains("card") && !el.classList.contains("tab-off") && el !== src);
      vis.sort((a, b) => (parseInt(getComputedStyle(a).order, 10) || 0) - (parseInt(getComputedStyle(b).order, 10) || 0));
      vis.push(src);
      vis.forEach((el, i) => { el.style.order = String((i + 1) * 10); });
      if (cross) saveContainerOrder(oldParent, false);
      saveContainerOrder(zone);
    });
  }

  window.cardApplyOrder = applySavedOrder;
  applySavedOrder(document.body.dataset.tab || "overview");

  // Add a subtle "Reset card layout" button inside #setfoot_r (or #setbody fallback) so users can reset order & hidden cards anytime
  const setfootR = $("setfoot_r"), setbody = $("setbody");
  if (setfootR || setbody) {
    const rbtn = document.createElement("button");
    rbtn.type = "button";
    rbtn.className = "btn";
    rbtn.textContent = "Reset card layout";
    rbtn.dataset.tipT = "Reset Layout"; rbtn.dataset.tipD = "Restore default card order and unhide all collapsed cards";
    rbtn.addEventListener("click", () => {
      try { localStorage.removeItem(K_FOLD); localStorage.removeItem(K_CLOSED); localStorage.removeItem(K_ORDER); localStorage.removeItem(K_COL); } catch (e) {}
      for (const k of Object.keys(folded)) delete folded[k];
      for (const k of Object.keys(closed)) delete closed[k];
      for (const k of Object.keys(orderMap)) delete orderMap[k];
      for (const k of Object.keys(colMap)) delete colMap[k];
      if (WIDE && WIDE.active && typeof TAB_CARDS === "object" && Array.isArray(TAB_CARDS.files)) {
        for (const id of TAB_CARDS.files) {
          const el = $(id);
          if (!el) continue;
          const defZone = WIDE.zoneOf(id) === "w" ? WIDE.work : WIDE.za;
          if (el.parentNode !== defZone) { el.style.gridRowEnd = ""; defZone.appendChild(el); }
        }
      }
      for (const c of cards) {
        c.classList.remove("folded");
        c.style.order = "";
        const fb = c.querySelector(".foldbtn");
        if (fb) { fb.textContent = "Hide"; fb.setAttribute("aria-expanded", "true"); }
      }
      if ($("setbody") && $("setopen")) { $("setbody").hidden = false; $("setopen").textContent = "Hide"; }
      if (typeof tabAutoOpen === "function") tabAutoOpen(document.body.dataset.tab || "overview");
      if (WIDE && WIDE.active) { WIDE.syncCols(); requestAnimationFrame(() => { for (const el of WIDE.work.children) WIDE.masSpan(el); }); }
      toast("Card layout reset to defaults");
    });
    if (setfootR) {
      setfootR.insertBefore(rbtn, $("setdef") || null);
    } else {
      const row = document.createElement("div");
      row.className = "setbtns";
      row.appendChild(rbtn);
      setbody.appendChild(row);
    }
  }

  // ---------- Rich hover tooltips for toggleable features ----------
  const FEATURE_TIPS = {
    tcstate: ["Custom Tilt Speeds", "Replaces the printer's stock tilt speeds with your custom two-stage release/return profiles for early layers (1–N) and normal layers (after N)."],
    tN:      ["Layer Switch (N)", "Shared boundary layer shared by Tilt Speed and Dynamic Tilt: layers 1..N use the slow profile and a full 140° stroke; layers after N use the fast profile and Dynamic Tilt."],
    tcon:    ["Custom Tilt Speeds", "Switches between your custom speed dials and the printer's stock tilt speeds."],
    tstock:  ["Stock Values", "Fills the speed dials with the factory stock values so you can compare or revert. Press Apply speeds to save."],
    treload: ["Reload Speeds", "Discards unsaved dial edits and reloads the currently active tilt speeds from the printer."],
    tapply:  ["Apply Speeds", "Saves your tilt speed dials on the printer and applies them starting from the next wait after retract (or immediately when idle)."],
    xmqsw:   ["Quiet Tilt PWM", "Switches the tilt stepper driver to quieter stealth/PWM tuning to reduce motor whine during release and return moves."],
    pchome:  ["Home (Z + Tilt)", "Runs the printer's homing sequence on the Z plate and tilt vat to unlock controls after an interrupted print or homing cancel. Pulses green whenever the printer is idle with an unhomed axis."],
    zlon:    ["Z Single Rise", "Merges the stock two-step Z lift into a single smooth rise at your chosen speed on normal layers (> 0.05 mm) to save time and reduce Z-axis wear."],
    zlspd:   ["Z Single Rise Speed", "Constant vertical lift speed (mm/s) used when Z Single Rise is enabled on layers thicker than 0.05 mm."],
    dlstate: ["Dynamic Lift", "Starts each release gently (down to 10 °/s) and automatically jumps to fast stage-2 speed as soon as the force sensor confirms FEP separation, adapting start speed to stay under your peel force limit."],
    dlas:    ["Auto-Slow on Area Jump", "Detects sudden cross-section jumps (e.g. thin supports transitioning into a flat model base) and pre-slows only the peel start. If the force sensor measures a light peel, it exits early with zero wasted time."],
    "dl-lim":["Max Peel Force (g)", "Target peak peel force limit for Dynamic Lift. It holds start speed steady in the 75–100% band, slows down when exceeded, and gently ramps back up below 75%."],
    dlreset: ["Reset Start Speed", "Resets Dynamic Lift's adaptive start speed back to the lowest safe speed (10 °/s)."],
    dlapply: ["Apply Dynamic Lift", "Saves your Max Peel Force limit and Auto-Slow setting on the printer."],
    spstate: ["Dynamic Tilt (Short Stroke)", "Stops the tilt release early once separation + follow-through angle is confirmed, skipping unnecessary empty travel up to 140° to dramatically cut print time."],
    spvis:   ["Geometry Gate (Hinge Protection)", "Uses the live decoded layer image to protect rear-hinge and multi-part prints so an early front peel never accelerates or stops before rear parts detach. Scales down automatically for pure support islands."],
    spsnap:  ["Snap-off Finish (12° Burst)", "Runs the final 12° before Dynamic Tilt stops at full fast stage-2 speed to cleanly break tiny hanging details free without inflating Dynamic Lift peel metrics."],
    spmin:   ["Min Release Angle (°)", "Lowest motor angle at which Dynamic Tilt is allowed to stop after peel is confirmed (40–130°). Base layers 1..N always run the full 140° stroke."],
    spwin:   ["Follow-through Angle (°)", "Extra release angle (0–40°) traveled after separation is detected before stopping, giving large or flexible parts clean clearance from the FEP."],
    spgrad:  ["Peel Rebound (%)", "Shared separation detector threshold for Dynamic Lift and Dynamic Tilt: peel is confirmed once force drops at least this % below its peak above the buoyancy floor."],
    spsave:  ["Apply Dynamic Tilt", "Saves your Dynamic Tilt angles and unified peel rebound threshold on the printer."],
    dwstate: ["Dynamic Wait (Closed-Loop)", "Monitors the force sensor after retract and starts UV exposure the moment resin squish settles below your threshold, instead of waiting a fixed slicer delay."],
    dwpresets:["Dynamic Wait Presets", "Fills in tuned starting values for Fast (low-viscosity), Balanced (general), or Thick resin. Review the fields and press Apply to save."],
    dwg:     ["Force Threshold (g)", "Maximum allowed force variation over the Settle window before UV starts. Effective sensitivity in g/s is shown beside the label."],
    dww:     ["Settle Window (s)", "Time span used for linear drift and 3-subwindow curvature checks. Longer windows filter out sensor noise better."],
    dwm:     ["Minimum Wait (s)", "Guaranteed floor before exposure can trigger. Automatically relaxes on thin support islands and extends briefly on large cross-section jumps."],
    dwmaxw:  ["Max Wait Ceiling (s)", "Safety cap for normal layers so exposure always starts even if resin viscosity or sensor drift prevents full settling."],
    dwen:    ["Early Layers Override (1..N)", "Separate threshold, min wait, and max wait cap for the first N layers (raft/base) so wide initial layers do not hit the main ceiling. Set 0 to disable."],
    dwdb:    ["Dynamic Wait on Bottom Layers", "Applies closed-loop Dynamic Wait to bottom burn-in layers too. Turn off to keep the slicer's fixed wait time on bottom layers."],
    fanstate:["Smart UV Fan Control", "Drives the UV cooling fan with ultrasonic 25 kHz PWM (silent) and scales fan speed dynamically instead of running full blast at all times."],
    fanen:   ["Manual Fan Speed", "Overrides automatic cooling fan control with your chosen fixed PWM percentage while enabled."],
    vatgo:   ["Run Test", "Runs a gentle 0.6 mm/s descent that stops at ~0.9 kg, compares detected Z against your saved baseline, and lifts back up."],
    vatstop: ["Stop Test", "Immediately halts the Z axis and aborts the active Vat Debris Test."],
    calstart:["Start Calibration", "Opens Step 1 of 5 after verifying that your 3 reference weights are filled in, different, and the printer is idle."],
    calgo:   ["Capture Step", "Waits until the force sensor settles, averages 25 readings, rejects spikes, and advances automatically to the next step."],
    calback: ["Previous Step", "Moves back one step so you can re-measure without restarting the entire calibration."],
    calwedit:["Edit Weights", "Return to the setup screen to fix a reference weight. Measurements taken before that weight are kept."],
    calskip: ["Skip Calibration", "Closes the first-time prompt for now. You can run the wizard anytime via Calibrate Force Sensor on the Force Sensor card."],
    calapply:["Apply on Printer", "Saves the measured scale factor k, build plate weight, and peel buoyancy floor on the printer."],
    calredo: ["Start Over", "Clears all 5 measurements and returns to Step 1."],
    exstate: ["Manual Exposure Override", "Overrides the print file's bottom and/or normal exposure times on the fly without re-slicing. Resets automatically when the job finishes."],
    telmlive:["Live Telemetry Mode", "Streams the currently running print using incremental log fetches and reads peel peaks from that job’s log as the layers complete."],
    telmrep: ["Job Replay Mode", "Inspect any completed print stored on the printer (with paired .peel.csv geometry & Smart Peel data) or drop local CSV files from your PC."],
    teljob:  ["Print Job Selector", "Choose a recorded print session from sglog/. Entries tagged [+peel] include archived per-layer Smart Peel, Geometry Gate, and cross-section area data."],
    telrel:  ["Refresh Job Logs", "Reloads the list of print logs from the printer and refreshes the currently displayed telemetry session."],
    teldel:  ["Delete Job Log", "Permanently deletes the currently selected print log (session .csv, .txt, .peel.csv, and any linked timelapse). The currently running print log cannot be deleted."],
    telopenlbl:["Open Local CSV", "Load a merged single-file .csv (or a pair of session .csv + .peel.csv) from your computer. You can also drag and drop files directly onto the Telemetry card."],
    teldlcsv:["Download Merged CSV", "Exports the full log of the currently loaded print as a single self-contained .csv file combining the 0.5 s session telemetry with all paired peel, geometry, and algorithm metrics (re-importable via Open CSV)."],
    teldlall:["Export All Print Logs (.zip)", "Downloads a single .zip archive containing one merged .csv file (session + peel metrics combined) for every recorded print job stored on the printer."],
    telxtime:["Time X-Axis", "Plot the entire print against elapsed print time (HH:MM:SS) so you can see true settling curves, exposure durations, and real-time peel spikes."],
    telxlayer:["Layer X-Axis", "Plot the entire print indexed by layer number so each layer occupies equal horizontal width regardless of bottom burn-in or long Dynamic Wait pauses."],
    telpall: ["Overview Preset", "Balanced view showing full force sensor curve, layer height, solid area, Dynamic Wait, layer time, release speed, and Smart Peel stop/separation angles."],
    telppeel:["Peel & Force Preset", "Focuses on separation mechanics: force waveform, per-layer peel peaks, peel stress (g/cm²), cross-section area, zones, Smart Peel stop/sep/gate angles, FEP stretch, release V1, and Dynamic Lift factor."],
    telpwait:["Wait & Settle Preset", "Focuses on resin settling and cycle time: force waveform, Dynamic Wait duration, layer cycle time, cure time, release V1, vat temperature & heater ON/OFF state (16K), and CPU load."],
    telpspeed:["Speeds & Tilt Preset", "Focuses on motion control: force waveform, peel peaks, Release V1/V2, Return V1, Dynamic Lift factor, and Auto-Slow start speed."],
    telpgeom:["Geometry Preset", "Focuses on layer geometry & hinge protection: force waveform, exposed area (cm²), island zones, peel chord (mm), layer height, Smart Peel stop/gate/sep/margin, and Auto-Slow start speed."],
    telstg:  ["Stage Shading", "Shades print phases (exposure, release, retract, wait) behind the curves when zoomed in so you can align every force spike with its exact mechanical stage."],
    telfill: ["Force Gradient Fill", "Shades a dual-color gradient (+g green, −g cyan) under the force curve. Turn off to inspect the clean bare force line (synced with Overview)."],
    telmm:   ["Curve Markers (▲▼ / ●)", "Blue triangles show each layer’s measured peel peak as negative force, even with the min/max envelope off. Time placement uses the recorded lift window. Orange triangles show maximum force when zoomed in, and green dots mark the end of Dynamic Wait."],
    teldl:   ["Peel Force Limit", "Overlays your Dynamic Lift max peel force limit and 75–100% steady deadband on the live force chart (synced with Overview)."],
    telenv:  ["40 Hz Min/Max Envelope", "Draws the true min–max force range captured at full 40 Hz (or 5 Hz on 16K) inside every 0.5 s log row so narrow peel spikes are never hidden by downsampling."],
    telanomon:["Anomaly Markers", "Shows color-coded event ticks along the top edge of both charts (hover any tick to see its exact label): Blue = Speed Cut (DL / Auto-Slow slowing down), Amber = Max Wait, Purple = No-Peel Alert (area ≥ 1.5 cm² with no peel force; tiny tips stay unflagged as Light Peel)."],
    telfollow:["Auto-Follow (Live)", "Keeps your zoomed viewport anchored to the newest incoming samples during a live print. Turn off to inspect earlier layers without the chart scrolling away."],
    telrst:  ["Reset Zoom", "Zoom both synchronized charts back out to 100% of the print (same as double-clicking on either chart or pressing Esc / 0)."],
    telscatbtn:["Peel vs Area Scatter", "Toggles a correlation scatter plot of Peel Peak (g) vs Solid Area (cm²) with an average stress trendline to spot suction cups (above line) and delamination/no-peel (below line)."],
    telcmpbtn:["Compare Two Jobs (A/B)", "Overlay a second print job on the Layer axis as dashed comparison curves with KPI deltas (duration, avg layer, max peak, peel stress) to evaluate resin, FEP, or algorithm changes."],
    telcmpsel:["Comparison Job Selector", "Pick a second print log from sglog/ to overlay against the current print on the Layer axis."],
    teltslbl:["Print Time Breakdown", "Shows what share of print time was spent on UV Cure, Dynamic Wait settling, and Tilt & Peel motion (updates live when zoomed). Hover any colored segment for details."],
    telvbadge:["Zoomed Window Active", "KPI tiles and the Time Split bar currently summarize only the zoomed viewport range. Double-click or press Reset Zoom to return to full-print stats."],
    teldetach:["Failed Print Detector", "Watches every large layer (≥ 1.5 cm²) with 4 independent checks — click this banner to highlight flagged layers:<br><br><b>1. Bare-Plate Snap (early layers):</b> Separation finishes ≥ 18° earlier than the part's geometry requires with a sharp ≥ 65% force drop (4 layers) — typical of an empty plate lifting off resin instead of peeling a part.<br><b>2. Peel Angle &amp; Stress Collapse:</b> Release happens abnormally early (&lt; 22° and &lt; 45% of expected geometry angle) with weak peel stress (&lt; 240 g/cm²) on at least 4 of 6 layers — part tore off supports or detached.<br><b>3. Sustained Low Peel Stress:</b> Force per unit area stays below 75 g/cm² for 5 consecutive layers, meaning the layer is no longer pulling cleanly against the FEP.<br><b>4. Consecutive No-Peel:</b> 3 layers in a row register zero peel force despite a ≥ 1.5 cm² cross-section — cured resin is stuck on the FEP film."],
    telpng:  ["Export PNG Snapshot", "Combines both synchronized charts and the job header into a single PNG image for sharing or archiving."],
    telprev: ["Previous Layer", "Step the Algorithm Inspector and chart zoom back by one layer (keyboard: ←)."],
    telnext: ["Next Layer", "Step the Algorithm Inspector and chart zoom forward by one layer (keyboard: →)."],
    teljump: ["Jump to Layer", "Type a layer number and press Enter to pin and zoom directly to that layer."],
    telzooml:["Zoom Selected Layer", "Zoom both charts tightly around the currently inspected layer (±1 layer) to examine its raw settling and peel waveform."],
    "tk-layers-card":["Print Layers", "Total number of layers included in this log (or inside the currently zoomed viewport range)."],
    "tk-dur-card":   ["Print Duration", "Total print time from layer 0 (excludes pre-print calibration/leveling and post-print park). Shows the zoomed viewport span when zoomed in."],
    "tk-cyc-card":   ["Average Layer Time", "Mean full cycle duration per layer (UV exposure + wait + tilt peel/return)."],
    "tk-peak-card":  ["Max Peel Force", "Highest peak force sensor pull recorded during release across the shown layers."],
    "tk-dw-card":    ["Dynamic Wait Summary", "Average settling wait per layer and how many layers reached the max wait ceiling."],
    "tk-sp-card":    ["Smart Peel Time Saved", "Average release angle shortened from 140° and estimated release + return tilt travel time saved across the print."],
    "tk-dl-card":    ["Dynamic Lift / Auto-Slow", "Counts how many layers actively reduced release speed (cut), ramped back up, or held a reduced speed."],
    "tk-stress-card":["Specific Peel Stress (g/cm²)", "Peak peel force divided by exposed cross-section area (for layers ≥ 0.2 cm²). Normalizes out part size so suction cups, worn FEP, or viscous resin stand out immediately."],
    rpstate: ["Resin Profiles", "Automatically matches each layer's exact thickness (including variable layer heights) to your saved exposure time, max wait ceiling, and UV Power % PWM."],
    rpsw:    ["Use Selected Resin Profile", "Activates the chosen Resin Profile for exposure, wait ceiling, and UV LED PWM %. Turn off to use the print file's original settings."],
    fxstate: ["Flex Plate (+3 mm Compensation)", "Adjusts Z-axis leveling, foreign-matter detection, and resin-level limits to safely accommodate a magnetic Flex Plate without mechanical spacers."],
    fxsw:    ["Flex Plate Compensation", "Applies or reverts the +3.0 mm Flex Plate machine parameter offsets (creates an automatic backup first)."],
    hstate:  ["Vat Heater & Resin Mixing", "Pre-heats the resin vat before printing (16K built-in heater) or cycles the build plate through the vat to stir settled pigments (all models)."],
    hpre:    ["Pre-heat Vat", "Warms the resin vat to your target temperature before starting a print job (16K heater models)."],
    hhp:     ["Heating During Print", "Maintains vat temperature throughout the print job by pulsing the built-in heater when needed."],
    hwait:   ["Wait & Heat", "Pulses the vat heater specifically during the wait-after-retract pause and switches it off cleanly before UV exposure begins."],
    auto:    ["Auto-Tare When Idle", "Automatically zeroes the live force sensor readout while the printer is idle so drift never skews your readings."],
    stg:     ["Show Layer Stages", "Shades the background of the live force chart by print phase (wait, exposure, release, return) for easier troubleshooting."],
    cfill:   ["Force Gradient Fill", "Shades a dual-color gradient (+g green, −g cyan) under the force curve. Turn off to inspect the clean bare force line (synced with Telemetry)."],
    cdl:     ["Peel Force Limit", "Overlays your Dynamic Lift max peel force limit and 75–100% steady deadband directly on the force chart (synced with Telemetry)."],
    camsw:   ["Live Camera Stream", "Starts the local RTSP-to-MP4 camera relay (:8091). Idle with zero CPU load when switched off."],
    tlsw:    ["Layer Timelapse", "Captures one camera frame per layer for upcoming print jobs and saves timelapses locally on the printer."],
    jlsw:    ["Job Datalogging (CSV)", "Records per-print force sensor, tilt, wait, and exposure telemetry to /media/mmcblk0p2/sglog/ for post-print analysis."],
    telsw:   ["Telnet Access (Port 23)", "Enables or disables local LAN root telnet access on port 23 (protected by your dashboard password). Keep off when not needed."],
    cloudsw: ["Elegoo Cloud (Matrix App)", "Unblocks Elegoo/Chitu cloud servers so the Elegoo Matrix mobile app and account binding work. Blocked by default to prevent official OTA updates from overwriting CFW."],
    callbl:  ["Side Nameplate Tab Width (mm)", "Width of the rounded nameplate tab attached to each calibration tile (0 = off). Printed with +0.80 mm raised exposure-time text on top above bottom layers."],
    callblon:["Side Nameplate Tab", "Attaches a rounded nameplate tab with raised +0.80 mm exposure-time text to the side of each calibration tile for easy post-cure identification."],
    callblside:["Nameplate Tab Side", "Choose which edge of each calibration tile gets the nameplate tab (Auto picks the longest flat edge)."],
    callblrot:["Rotate Nameplate Text", "Flips the raised nameplate text between 0° and 180° to match how you read the finished print."],
    callblsz:["Nameplate Text Size (%)", "Scales the raised exposure-time text on the Side Nameplate Tab (60–140%)."],
    mlive:   ["Apply to Running Printer Now", "Applies supported machine-parameter edits immediately in RAM without rebooting; when off, only machine_param_ref.bin on flash is updated."],
    mslevinp:["Levelling Force (I205 E)", "Target force sensor reading (app units = raw/100) where pre-print auto-levelling stops stepping down. Lower reduces press force on the LCD/FEP, but too low can stop early in cold/thick resin. The ≈ kg readout uses your current calibration factor k."],
    msforinp:["Foreign Matter Limit (I206 C)", "Safety limit (app units = raw/100) monitored while Z moves downward after calibration to stop the print if cured debris blocks the plate. Normally kept above Levelling Force (I205 E)."],
    msqsave: ["Apply Thresholds", "Saves I205 E / I206 C to machine_param_ref.bin with an automatic backup and CRC, and applies them live in RAM when 'Apply to the running printer now' is on."],
    msqreset:["Revert Thresholds", "Discards unsaved edits in the Levelling & Foreign Matter fields and reloads the printer's current values."],
    updbadge:["CFW Update Available", "A newer custom firmware release was found on GitHub. Click to view release notes, open the GitHub release page, or automatically download and install the verified bundle for this printer."],
    cfwchk:  ["Check for CFW Updates", "Queries GitHub from your browser to check whether a newer CFW release is available for this printer target."],
    cfwautosw:["Auto-Check CFW Updates", "Automatically checks GitHub from your browser when opening or refreshing the dashboard (5-minute cache). The printer itself does not need internet access."],
    gpill:   ["Force Sensor Sample Rate", "Live reading rate over the last 2 s:<br><br><b style=\"color:var(--gtxt)\">Green</b> — steady ~40 Hz mode (best for Smart Peel &amp; Dynamic Wait)<br><b style=\"color:var(--ink)\">Neutral</b> — stock 5 Hz mode (16K)<br><b style=\"color:var(--warn)\">Amber</b> — low/unstable rate or stock driver active"],
    gdiagpill:["Force Sensor Diagnostics", "Live driver mode, sample rate, interval, noise level, and rejected glitches:<br><br><b style=\"color:var(--gtxt)\">Green</b> — steady ~40 Hz with clean readings<br><b style=\"color:var(--warn)\">Amber</b> — stock driver, drifting rate, or sensor dropouts"],
    gmodesw: ["Force Sensor 40 Hz Mode (16K)", "Switches the 16K force sensor board between stock ~5 Hz and patched ~40 Hz sampling.<br><br>• Version bumps automatically so you can switch back anytime.<br>• Requires a full physical power cycle.<br>• Switch back to <b>5 Hz</b> before restoring stock Elegoo firmware."],
    gmodepill:["Force Sensor Firmware Mode", "Shows the staged force sensor firmware mode and version on disk, or warns if a physical power cycle is still required to flash it."],
    bldumpbtn:["Dump STM32 Bootloader", "16K only (requires dump-bl gauge firmware). Reads 16 KB from 0x08000000–0x08003FFF over /dev/ttyS1 with CRC-16 verification and saves stm32_bl.bin."],
    bldlbtn: ["Download stm32_bl.bin", "Downloads the verified 16 KB STM32G0 bootloader dump saved at /media/mmcblk0p2/sglog/stm32_bl.bin."],
    diagdl:  ["Diagnostic Logs Bundle", "Downloads app logs, system logs, and print telemetry for bug reports. The export masks recognized Wi-Fi credentials, cloud user IDs, Agora records, and other identifiers. Review the archive for remaining personal data before posting it publicly."],
    themebtn:["Color theme", "Opens the color theme picker (Midnight, Carbon, Graphite, Warm Paper, Warm Sand)."],
    efcsw:   ["Enable Elephant Foot Compensation", "Compensates bottom and transition layers automatically on every print (works with any slicer: Chitubox, Lychee, USB, or Wi-Fi). Disable slicer bottom-tolerance compensation when using this."],
    efcmode: ["Compensation Mode", "Choose between 2-Stage Core+Edge (recommended: linear UV dose, keeps thin supports), Erosion (1-stage physical shrink), or Edge Dim (1-stage grayscale border)."],
    efcinset:["Inset Width (mm)", "Outer contour border width compensated in millimeters (isotropic across non-square pixels on 16K/12K). Start with half your measured elephant foot width (typically 0.12–0.20 mm)."],
    efcedge: ["Edge Exposure Time (%)", "Controls how long the outer border is exposed in Stage 2 (after the inner core has cured in Stage 1), as a % of your normal layer time (100% = exact normal layer time; UV power stays unchanged)."],
    efcdim:  ["Edge Brightness (%)", "7-bit LCD grayscale brightness applied to the outer border in Edge Dimming mode. Test 30–60% to account for mono LCD UV gamma."],
    efctaper:["Transition Layer Taper", "Controls how 1-stage Erosion / Edge Dimming fades across transition layers: Auto follows the exposure drop from bottom to normal time, Linear fades evenly, Flat keeps full inset."],
    efclaymode:["Compensated Layers", "Auto covers all bottom + transition layers from the active Resin Profile (or the print file when blank). Custom N lets you override the exact number of compensated layers (1–30)."],
    efccalsw:["6-Zone Calibration Print", "Applies 6 different inset widths across the 3×2 plate zones in a single short test print so you can pick the exact inset with calipers. Auto-disables after the job."],
    calbotn: ["Bottom Layers", "Number of bottom layers baked into the generated calibration .goo file (1–20). Auto-filled from the selected Resin Profile; when blank in the profile, uses the loaded .goo/.ctb file's value (or 4 for .stl)."],
    caltrn:  ["Transition Layers", "Number of linear transition layers baked into the generated calibration .goo file (0–30). Auto-filled from the selected Resin Profile; when blank in the profile, uses the loaded .goo/.ctb file's value (or 6 for .stl)."],
    mxbadge: ["Multi Exposure Active", "Per-zone calibration exposure is currently active for normal layers and will turn off automatically when the print ends."],
    zchkfix: ["Reset Sensor Zero", "Saves the current free build-plate reading as the new zero point so a bad startup reading won't falsely abort your next print. Make sure nothing is pressing on the build plate first."],
    zchkdis: ["Hide Notice", "Hides this confirmation message. No further action is required."],
    calcnt8: ["8-Zone Calibration Layout (Saturn only)", "Tiles 8 independent exposure zones in a 4×2 grid on 10-inch Saturn build plates (hidden on Mars printers whose build plate is too small for 8 tiles)."],
    efccalbot:["Calibration Bottom Layers", "Number of bottom layers baked into _cfw_efc_cal_10mm.goo (1–20). Auto-filled from the active Resin Profile (or 4 if blank)."],
    efccaltrans:["Calibration Transition Layers", "Number of linear transition layers baked into _cfw_efc_cal_10mm.goo (0–30). Auto-filled from the active Resin Profile (or 6 if blank)."],
    efcgencal:["Generate & Print 10mm Cubes", "Auto-generates _cfw_efc_cal_10mm.goo with six labeled 10×10×5 mm cubes centered in the 3×2 zones (using your active Resin Profile), arms 6-zone EFC calibration, uploads it to the printer, and immediately starts printing."],
    efcdlcal:["Download Calibration .goo", "Generates and downloads _cfw_efc_cal_10mm.goo locally so you can inspect it or copy it to a USB drive."],
    efcsaverp:["Save EFC to Active Resin Profile", "Links and saves the current EFC Mode, Inset width, and Edge time / Brightness / Taper directly into the active Resin Profile so they auto-apply whenever this resin is selected."],
    rpefcsw: ["Save EFC in Resin Profile", "When on, this Resin Profile stores its own Elephant Foot Compensation settings (mode, inset, edge time/brightness/taper) — edit them directly in Calibration → Elephant Foot. When off, uses the printer's global EFC settings."],
    rpxysw:  ["XY Shrinkage Compensation", "Applies on-printer X/Y scaling to every layer in the RLE stream around the build plate center, saved per Resin Profile. Leave XY shrinkage off in your slicer when enabled."],
    rpxyx:   ["X Scale (%)", "Horizontal scale factor (95.00% – 105.00%, default 100.00%). Use > 100% (e.g. 100.25%) to compensate for resin shrinkage along X."],
    rpxyy:   ["Y Scale (%)", "Depth scale factor (95.00% – 105.00%, default 100.00%). Use > 100% (e.g. 100.25%) to compensate for resin shrinkage along Y."],
    lvlhome: ["Home Z Axis", "Homes the Z axis to the optical endstop so Z coordinates are referenced cleanly before probing."],
    lvllift40:["Lift Plate to 100 mm", "Raises the build plate to Z = 100 mm to give plenty of hand clearance to remove the vat, clean the LCD, and place or move the calibration puck."],
    lvlblinkbtn:["2 Hz No-UV LCD Targets", "Blinks 5 puck placement rings on the LCD at 2 Hz with UV LEDs completely OFF (0%) and fan off, so you can position the calibration puck accurately without guesswork."],
    lvlprobe:["Measure Active Target", "Tares the force sensor in air, approaches at 5 mm/s -> 2.5 mm/s (final cm) -> 0.10 mm/s, stops via SG_Z_STOP at 150 g (~250 g peak, below spring preload), records Z, and lifts to Z = 100 mm."],
    lvlstop: ["Emergency Stop Probe", "Immediately sends SG_Z_STOP to halt the Z axis and abort the active bed leveling probe."],
    lvlreprobe:["Re-Probe 4 Corners", "Jumps back to Front-Left (keeping the learned Center puck height) so you can quickly re-measure all 4 corners after screw adjustments."],
    lvlre1row:["Re-Probe Single Corner", "Jumps straight to FL, FR, BL or BR with its 2 Hz LCD ring enabled, lets you place the puck and measure just that one corner, then automatically returns to Step 7 (Adjust) with the updated screw map."],
    lvlsave: ["Save Leveling Result", "Saves the current 5-point bed leveling measurement to LEVEL_CAL.txt on the printer so the Last Saved summary persists across reboots."],
    lvlclear:["Reset Session", "Clears the current 5-point measurement session and returns to Step 1 (saved history is kept)."],
    lvlpuckspwrap:["6× 3 mm Leveling Spacers (4 + 2 spares)", "Adds six Ø8.0 mm OD / Ø6.25 mm ID × 3.0 mm cylindrical spacers (4 to install + 2 spares) around the puck in the same .goo file (0 min extra print time). Install 4 on the leveling posts, tighten gently to light stop, then back each screw out 3 turns (1.5 mm) for balanced up/down leveling travel."],
    lvlspstl:["Download 3 mm Spacer .stl (FDM)", "Downloads a ready-to-print binary STL (cfw_level_spacer_3mm.stl, Ø8.0 mm OD / Ø6.25 mm ID × 3.0 mm, upright on Z) so you can print 4–6 spacers on an FDM printer in PETG, ABS or ASA."],
    lvlpuckdl:["Download Domed Calibration Puck .goo", "Generates and downloads _cfw_level_puck_5mm.goo (Ø24 × 3.5 mm flat base with front rim notch + centered Ø14 × 2.0 mm spherical dome, 5.5 mm total) using your active Resin Profile."],
    lvlpuckpr:["Upload & Print Domed Calibration Puck", "Generates _cfw_level_puck_5mm.goo (domed top to eliminate plate-tilt contact error), uploads it to the printer's local storage, and starts printing immediately."],
    lvlptouch:["Low-Force Touch Down", "Tares in air, approaches at 5 -> 2.5 -> 0.10 mm/s, stops at first contact (150 g trigger, ~250 g peak) without flexing the springs, and stays at contact so you can check equal paper drag on all 4 corners."],
    lvlplift:["Lift Plate +15 mm", "Raises the build plate by 15 mm after checking the 4 paper strips."],
    lvlpstop:["Stop Z Motion", "Immediately stops Z motion and aborts any active touch-down probe."],
    rpxyaa:  ["Edge Resampling Mode", "Area AA uses box-filter area resampling on scaled run edges to keep sub-pixel precision and preserve slicer AA gradients. Nearest snaps edges to whole pixels without adding gray levels."],
    popdismiss:["Dismiss Printer Dialog", "Sends a virtual tap to the green Confirm button on the printer touchscreen so you can clear a stopped/completed print dialog remotely before starting the next job."],
    alertdismiss:["Dismiss Printer Dialog", "Sends a virtual tap to the green Confirm button on the printer touchscreen so you can clear this dialog remotely without walking over to the printer."],
    cfgbackup:["Full Config Backup (.tar.gz)", "Downloads a verified archive of all printer settings, force calibration (k/plate), Configuration Profiles, Resin Profiles (with per-resin EFC), global EFC, Z-Lift, Tilt/Wait/Fan tuning, Machine Settings & Flex Plate, system flags, and any future CFW config files (never includes passwords or print logs)."],
    cfgrestore:["Restore Full Backup", "Uploads and MD5-verifies a CFW backup archive (.tar.gz), lets you choose which sections to restore, creates an automatic safety backup first, and guards Machine Settings against cross-model restores."]
  };

  const tipEl = document.createElement("div");
  tipEl.id = "sgtip";
  tipEl.setAttribute("role", "tooltip");
  tipEl.hidden = true;
  document.documentElement.appendChild(tipEl);

  let tipTimer = 0, tipHideTimer = 0, tipTarget = null, tipOver = false, tipX = 0, tipY = 0;

  function tipHtml(t, d) {
    return d ? `<div class="sgt-t">${t}</div><div class="sgt-d">${d}</div>` : `<div class="sgt-t" style="margin:0">${t}</div>`;
  }
  window.sgSetTip = function (id, title, desc) {
    FEATURE_TIPS[id] = [title, desc];
    if (tipTarget && tipTarget.dataset.sgtip === id && !tipEl.hidden) {
      tipEl.innerHTML = tipHtml(title, desc);
    }
  };
  window.sgShowTip = function (title, desc, x, y) {
    clearTimeout(tipTimer); tipTimer = 0;
    clearTimeout(tipHideTimer); tipHideTimer = 0;
    tipTarget = null;
    tipEl.innerHTML = tipHtml(title, desc);
    tipPlace(x, y);
  };
  window.sgHideTip = tipHideNow;
  if (typeof themeSet === "function" && typeof curTheme === "function") themeSet(curTheme(), false);
  function tipHideNow() {
    clearTimeout(tipTimer); clearTimeout(tipHideTimer);
    tipTimer = 0; tipHideTimer = 0;
    tipTarget = null; tipOver = false;
    tipEl.classList.remove("vis");
    tipEl.hidden = true;
  }
  function tipScheduleHide() {
    clearTimeout(tipTimer); tipTimer = 0;
    clearTimeout(tipHideTimer);
    tipHideTimer = setTimeout(() => { if (!tipOver && !tipTarget) tipHideNow(); }, 140);
  }
  function tipPlace(x, y) {
    tipEl.hidden = false;
    const tw = tipEl.offsetWidth, th = tipEl.offsetHeight, pad = 10, off = 10;
    let left = x + off;
    if (left + tw > window.innerWidth - pad) left = x - tw - off;
    if (left < pad) left = pad;
    let top = y + off;
    if (top + th > window.innerHeight - pad) top = y - th - off;
    if (top < pad) top = pad;
    tipEl.style.left = Math.round(left) + "px";
    tipEl.style.top = Math.round(top) + "px";
    requestAnimationFrame(() => tipEl.classList.add("vis"));
  }
  function tipShow(info, x, y) {
    clearTimeout(tipHideTimer); tipHideTimer = 0;
    tipEl.innerHTML = tipHtml(info[0], info[1] || "");
    tipPlace(x, y);
  }

  tipEl.addEventListener("mouseenter", () => { tipOver = true; clearTimeout(tipHideTimer); tipHideTimer = 0; });
  tipEl.addEventListener("mouseleave", () => { tipOver = false; tipScheduleHide(); });

  const bindTip = (host, id, info, focusEl) => {
    host.dataset.sgtip = id;
    if (host.hasAttribute("title")) host.removeAttribute("title");
    host.addEventListener("mouseenter", e => {
      clearTimeout(tipTimer); clearTimeout(tipHideTimer);
      tipTarget = host; tipX = e.clientX; tipY = e.clientY;
      tipTimer = setTimeout(() => { if (tipTarget === host) tipShow(FEATURE_TIPS[id] || info, tipX, tipY); }, 180);
    });
    host.addEventListener("mousemove", e => {
      if (tipTarget === host && tipEl.hidden) { tipX = e.clientX; tipY = e.clientY; }
    });
    host.addEventListener("mouseleave", () => {
      if (tipTarget === host) tipTarget = null;
      tipScheduleHide();
    });
    host.addEventListener("mousedown", tipHideNow);
    if (focusEl) {
      focusEl.addEventListener("focus", () => {
        const r = host.getBoundingClientRect();
        tipTarget = host; tipShow(info, r.left + r.width / 2, r.bottom);
      });
      focusEl.addEventListener("blur", () => { if (tipTarget === host) tipTarget = null; tipScheduleHide(); });
    }
  };
  for (const [id, info] of Object.entries(FEATURE_TIPS)) {
    const el = $(id);
    if (!el) continue;
    const host = el.closest("label") || el;
    bindTip(host, id, info, el);
    const lbl = document.querySelector(`label[for="${id}"]`);
    if (lbl && lbl !== host) bindTip(lbl, id, info, null);
  }
  window.addEventListener("scroll", tipHideNow, {passive: true, capture: true});

  // Universal guard: never allow native browser title-attribute tooltips anywhere in the WebGUI
  const adoptNativeTitle = el => {
    if (!el || !el.hasAttribute || !el.hasAttribute("title")) return;
    const raw = (el.getAttribute("title") || "").trim();
    el.removeAttribute("title");
    if (!raw || el.dataset.sgtip || el.dataset.tipT || el.closest("[data-sgtip]")) return;
    el.dataset.tipT = raw;
  };
  document.querySelectorAll("[title]").forEach(adoptNativeTitle);
  document.addEventListener("mouseover", e => {
    const nt = e.target && e.target.closest ? e.target.closest("[title]") : null;
    if (nt) adoptNativeTitle(nt);
  }, true);

  // Delegated #sgtip support for dynamically rendered elements with data-tip-t / data-tip-d (e.g. Telemetry legend buttons)
  document.addEventListener("mouseover", e => {
    const h = e.target.closest("[data-tip-t]");
    if (!h || h === tipTarget) return;
    clearTimeout(tipTimer); clearTimeout(tipHideTimer);
    tipTarget = h; tipX = e.clientX; tipY = e.clientY;
    tipTimer = setTimeout(() => { if (tipTarget === h) tipShow([h.dataset.tipT, h.dataset.tipD || ""], tipX, tipY); }, 200);
  });
  document.addEventListener("mousemove", e => {
    if (tipTarget && tipTarget.dataset && tipTarget.dataset.tipT && tipEl.hidden) { tipX = e.clientX; tipY = e.clientY; }
  });
  document.addEventListener("mouseout", e => {
    const h = e.target.closest("[data-tip-t]");
    if (h && tipTarget === h && !h.contains(e.relatedTarget)) { tipTarget = null; tipScheduleHide(); }
  });

  /* Generic delegated +/- handler for Design System .sg-step capsules */
  document.addEventListener("click", e => {
    const btn = e.target.closest("[data-sgstep]");
    if (!btn) return;
    const box = btn.closest(".sg-step");
    const inp = box && box.querySelector("input");
    if (!inp || inp.disabled || inp.readOnly) return;
    const dir = parseFloat(btn.dataset.sgstep) || 0;
    const stepStr = inp.dataset.step || (inp.step && inp.step !== "any" ? inp.step : "1");
    const step = parseFloat(stepStr) || 1;
    const dec = (stepStr.split(".")[1] || "").length;
    const raw = (inp.value || "").trim().replace(",", ".");
    const cur = raw === "" && inp.dataset.def !== undefined ? parseFloat(inp.dataset.def) : parseFloat(raw);
    let next = (Number.isFinite(cur) ? cur : 0) + (raw === "" && inp.dataset.def !== undefined ? 0 : dir * step);
    const minStr = inp.dataset.min !== undefined ? inp.dataset.min : inp.min;
    const maxStr = inp.dataset.max !== undefined ? inp.dataset.max : inp.max;
    if (minStr !== "") next = Math.max(parseFloat(minStr), next);
    if (maxStr !== "") next = Math.min(parseFloat(maxStr), next);
    inp.value = dec > 0 ? next.toFixed(dec) : String(Math.round(next));
    inp.dispatchEvent(new Event("input", {bubbles: true}));
    inp.dispatchEvent(new Event("change", {bubbles: true}));
  });
})();
