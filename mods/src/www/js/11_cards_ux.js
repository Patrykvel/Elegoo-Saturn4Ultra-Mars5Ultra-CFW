// ---------- Card header cleanup + closed-card tracking ----------
(function () {
  const K_CLOSED = "sgClosed";
  const loadObj = k => { try { const v = JSON.parse(localStorage.getItem(k) || "{}"); return v && typeof v === "object" ? v : {}; } catch (e) { return {}; } };
  const saveObj = (k, v) => { try { localStorage.setItem(k, JSON.stringify(v)); } catch (e) {} };
  try { localStorage.removeItem("sgFolded"); localStorage.removeItem("sgOrder"); localStorage.removeItem("sgCols"); } catch (e) {}

  const closed = loadObj(K_CLOSED);
  window.cardClosedMap = () => closed;

  if ($("setbody")) $("setbody").hidden = false;

  // Per-card online User Manual chapter shortcuts ("?" button in every card header; permanent semantic slugs)
  const CARD_MANUAL = {
    forcecard:   ["overview",           "Overview & Live Force Graph"],
    featcard:    ["overview",           "Overview & Quick Features"],
    camcard:     ["camera",             "Live Camera & Timelapse"],
    filescard:   ["files",              "Files & Wi-Fi Uploads"],
    histcard:    ["files",              "Print Job History"],
    rpcard:      ["resin-profiles",     "Resin Profiles & UV Power"],
    excard:      ["resin-profiles",     "Manual Exposure"],
    dwcard:      ["dynamic-wait",       "Dynamic Wait"],
    wtcard:      ["dynamic-wait",       "Wait Times Testing"],
    tiltcard:    ["tilt-speed",         "Tilt Speeds, Slow Start & Quiet Tilt"],
    xmcard:      ["tilt-speed",         "Tilt Move Test Tool"],
    dlcard:      ["dynamic-lift",       "Dynamic Lift & Suction Protection"],
    spcard:      ["dynamic-tilt",       "Dynamic Tilt"],
    cplcard:     ["dynamic-tilt",       "Custom Print Loop & Lookahead"],
    calstudio:   ["calibration-studio", "Exposure Calibration Studio"],
    awcard:      ["anti-warp",          "Anti-Warp"],
    efccard:     ["efc",                "Elephant's Foot Compensation"],
    lvlcard:     ["bed-leveling",       "Guided Bed Leveling"],
    calforcehub: ["force-sensor",       "Force Sensor Calibration"],
    heatcard:    ["heating",            "Vat Heating, Mixing & UV Fan"],
    telstudio:   ["telemetry",          "Telemetry Studio"],
    setcard:     ["system",             "Profiles & Full Backups"],
    fwcard:      ["ota-updates",        "OTA Updates & Stock Recovery"],
    machcard:    ["system",             "Machine Settings"],
    devcard:     ["system",             "Diagnostics & Services"],
    zmcard:      ["system",             "Z-Axis Monitor & Troubleshooting"]
  };
  const makeManualLink = (ch, topic) => {
    const a = document.createElement("a");
    a.className = "qbtn";
    a.href = `${MANUAL_URL}#${ch}`;
    a.target = "_blank";
    a.rel = "noopener noreferrer";
    a.textContent = "?";
    a.setAttribute("aria-label", `Open User Manual: ${topic}`);
    a.dataset.tipT = `User Manual · ${topic}`;
    a.dataset.tipD = "Opens the online guide for this section in a new tab.";
    return a;
  };

  // Group header right-side controls, inject User Manual "?" links, & track explicit '×' close buttons
  const cards = Array.from(document.querySelectorAll("section.card[id], .ttab-pane[id]"));
  for (const card of cards) {
    const id = card.id;
    const isCard = card.matches("section.card");
    if (isCard) {
      card.classList.remove("folded");
      card.style.order = "";
    }
    const head = card.querySelector(":scope > .cal-head, :scope > .files-head");
    if (!head) continue;

    let host = head.querySelector(":scope > .hbtns, :scope > .fbtns") || head.querySelector(".hbtns, .fbtns");
    const man = CARD_MANUAL[id];
    if (man) {
      if (!host) {
        host = document.createElement("span");
        host.className = "hbtns";
        head.appendChild(host);
      } else if (host.hidden) {
        host.hidden = false;
      }
    }

    if (id !== "setcard" && host && host.parentNode === head) {
      for (const el of Array.from(head.children).slice(1)) {
        if (el !== host && el.matches("button.x, .qbtn, .dlpill")) host.appendChild(el);
      }
    }
    if (man && host && !host.querySelector(".qbtn")) {
      const xInHost = host.querySelector("button.x");
      if (xInHost) host.insertBefore(makeManualLink(man[0], man[1]), xInHost);
      else host.appendChild(makeManualLink(man[0], man[1]));
    }
    if (host) {
      const xInHost = host.querySelector("button.x");
      if (xInHost) host.appendChild(xInHost);
    }

    const xbtn = isCard ? head.querySelector("button.x") : null;
    if (xbtn) {
      xbtn.addEventListener("click", () => {
        closed[id] = 1;
        saveObj(K_CLOSED, closed);
      });
    }
  }

  // Clear closed flag if user explicitly clicks a feature row to open its card
  document.addEventListener("click", e => {
    const b = e.target.closest("[data-open], #xmopen, #zmopen");
    if (!b) return;
    const key = b.dataset.open || b.id;
    const cid = typeof FEAT_CARD === "object" && FEAT_CARD[key];
    if (cid && closed[cid]) {
      delete closed[cid];
      saveObj(K_CLOSED, closed);
    }
  }, true);

  window.cardApplyOrder = () => {
    if (WIDE && WIDE.active) {
      WIDE.syncCols();
      requestAnimationFrame(() => { for (const el of WIDE.work.children) WIDE.masSpan(el); });
    }
  };

  // ---------- Rich hover tooltips for toggleable features ----------
  const FEATURE_TIPS = {
    fherobox: ["Live Force Sensor", "Real-time strain-gauge reading in grams, sensor sample rate, and load bar relative to the active Peel Limit."],
    fload:    ["Peak Layer Load", "Current layer peel peak as a percentage of the active Peel Limit, alongside estimated peel stress (g/cm²) when layer geometry is available."],
    awtab: ["Anti-Warp", "Split normal layers into complementary passes to cut resin shrinkage and run an A/B flatness test."],
    awsw: ["Enable Anti-Warp", "Turning on also applies pending settings. Can also be toggled mid-print after confirmation (takes effect cleanly from the next layer). This experimental mode stays enabled until switched off and adds time to each normal layer."],
    awtune: ["Anti-Warp Settings", "Choose the exposure pattern, grid pitch, dark interval, and layer options."],
    awcal: ["A/B Flatness Test (.goo)", "Auto-slice and print three supported 100 × 15 mm strips using your active Resin Profile."],
    awtwo: ["2-Pass Checkerboard", "Expose alternating squares first and the complementary squares second."],
    awthree: ["3-Pass Islands", "Expose isolated cores first, connect them with short bridges, then fill the remaining gaps."],
    awpitch: ["Grid pitch", "Pattern repeat spacing in micrometres. Finer grids break stress into smaller cells but increase LCD transfer time."],
    awpct: ["Pass exposure", "Scales each pass's UV time (50–100% of normal exposure) to compensate for optical UV bleed across cell borders on fine grids or translucent resins. Start at 100%; try 85–95% if small holes close up."],
    awdwell: ["Minimum dark interval", "Minimum pause between passes, including LCD image transfer. Zero adds no extra delay."],
    awfrom: ["Start layer", "0 = Auto after bottom and transition layers. A higher number delays Anti-Warp to that 1-based layer."],
    awphase: ["Shift pattern", "Offset the pattern by half a cell on alternate layers to stagger vertical seams."],
    awprev: ["Check previous layer", "Use the previous layer to defer newly appearing overhangs to the final pass."],
    awapply: ["Apply settings", "Save the current Anti-Warp parameters without changing the on/off switch."],
    awreset: ["Revert", "Discard unsaved edits and reload the printer's current Anti-Warp settings."],
    awruna: ["Print A · Standard (AW OFF)", "Baseline control run — automatically turns Anti-Warp OFF before printing and engraves STD on the strips."],
    awrunb: ["Print B · Anti-Warp (AW ON)", "Test run — applies your Anti-Warp settings, turns Anti-Warp ON before printing, and engraves AW on the strips."],
    awcalbot: ["Test Bottom Layers", "Number of bottom exposure layers for the strip rafts (synced from your active Resin Profile)."],
    awcaltrans: ["Test Transition Layers", "Number of transition layers below the breakaway supports (synced from your active Resin Profile)."],
    awgencal: ["Generate & Print Test (.goo)", "Slices three supported 100 × 15 mm strips with your active Resin Profile, sets Anti-Warp ON/OFF for the selected run, uploads the .goo, and starts printing."],
    awdlcal: ["Download .goo", "Generate and download the ready-to-print supported .goo file sliced with your active Resin Profile."],
    tcstate: ["Custom Tilt Speeds", "Replaces the factory tilt speeds with your own slower starting speeds (layers 1–N) and faster normal speeds (after layer N)."],
    tN:      ["Layer Switch (N)", "Sets how many starting layers use the slow, safe profile and full 140° tilt. After layer N, the printer switches to your faster normal speeds and Dynamic Tilt."],
    tcon:    ["Custom Tilt Speeds", "Switches between your custom tilt speeds and the factory defaults."],
    tstock:  ["Stock Values", "Fills the controls with the factory default speeds so you can compare or start fresh. Press Apply speeds to save."],
    treload: ["Reload Speeds", "Cancels your unsaved edits and loads the speeds currently saved on the printer."],
    tapply:  ["Apply Speeds", "Saves your tilt speeds on the printer and starts using them on the next layer."],
    xmqsw:   ["Quiet Tilt PWM", "Switches the tilt motor into a smoother, much quieter drive mode to cut down motor whine during peeling and returning."],
    pchome:  ["Home (Z + Tilt)", "Runs the printer's homing sequence on the Z plate and tilt vat to unlock controls after an interrupted print or homing cancel. Pulses green whenever the printer is idle with an unhomed axis."],
    zlon:    ["Z Single Rise", "Replaces the factory two-step Z lift with one smooth upward move at your chosen speed (on layers thicker than 0.05 mm) to save time and reduce wear."],
    zlspd:   ["Z Single Rise Speed", "How fast the build plate moves upward in mm/s when Z Single Rise is turned on."],
    dlstate: ["Dynamic Lift", "Automatically starts peeling gently when suction is high and jumps to fast speed as soon as the layer pulls free from the film."],
    dlas:    ["Auto-Slow on Area Jump", "Looks ahead at the next layer's size. When a print jumps from thin supports to a wide flat base, it slows down ahead of time so supports don't snap off."],
    dlsuc:   ["Suction Cup Protection", "Detects closed unlit cavities in the LCD stream and cross-checks them against live peel stress and retract squish. Vented hollow parts run at full speed; confirmed unvented suction cups automatically slow peel start, extend Geometry Gate, and hold Dynamic Wait settling. Turn off for observe-only telemetry."],
    "dl-lim":["Max Peel Force (g)", "The highest pull force you want during peeling. If a layer pulls harder than this, the printer slows down the next layer; if peeling is very light (below 75%), it gradually speeds back up."],
    dlreset: ["Reset Start Speed", "Resets the adaptive starting speed back to the slowest, safest speed (10 °/s)."],
    dlapply: ["Apply Dynamic Lift", "Saves your Max Peel Force limit and Auto-Slow setting on the printer."],
    spreason: ["Dynamic Tilt stop reason", "Shows what set the last layer’s stop angle or prevented an early stop. Monitoring only means the angle is a prediction. See Tilt reason in Telemetry for the logged code."],
    spstate: ["Dynamic Tilt", "Stops tilting early once the layer has already peeled off and passed your safety margin, skipping empty travel up to 140° to finish prints faster. Brake shows the estimated deceleration in °/s² used to time the stop."],
    spauto:  ["Auto Angle by Part Size", "Computes the physical resin reflow gap from island radius, hinge position, and printer vat depth (including next-layer lookahead when the next slice arrives over SPI during release). Scales smoothly up to full 140° with Minimum tilt as the lower limit; missing layer images use full 140°. Shared with Full Auto."],
    spvis:   ["Back-Plate Guard (Geometry Gate)", "Checks where your parts sit on the build plate so the vat doesn't stop early just because a front piece peeled while a back piece is still stuck."],
    spsnap:  ["Snap-off Finish", "Allows a brief speed increase in the last 12° of a shortened release. Full Auto can skip it when the load is high, tension returns or braking room is limited. The switch stays on when a layer skips the boost."],
    spmin:   ["Minimum Tilt (°)", "The smallest tilt angle allowed. Even if a layer peels very early, the vat always tilts at least this far before going back up. Your slow start layers always tilt the full 140°."],
    spwin:   ["Safety Margin (°)", "Extra safety tilt after the layer detaches so large or flexible parts pull completely clear of the film before the vat lifts back up."],
    spgrad:  ["Peel Detection Drop (%)", "Tells both Dynamic Lift and Dynamic Tilt when a layer has cleanly peeled. Higher values wait for a bigger drop in force (safer); lower values react sooner (faster)."],
    spsave:  ["Apply Dynamic Tilt", "Saves your Dynamic Tilt angles and peel detection setting on the printer."],
    dwstate: ["Dynamic Wait", "Watches the force sensor after the build plate lowers and turns on UV the exact moment the resin stops moving, instead of waiting a fixed slicer timer."],
    dwpresets:["Dynamic Wait Presets", "Fills in ready-to-use starting values for thin/fast resin, everyday resin, or thick resin. Review the numbers and press Apply to save."],
    dwg:     ["Settle Threshold (g)", "How still the resin must get before UV turns on. Lower numbers wait longer for sharper details; higher numbers start UV sooner."],
    dwm:     ["Minimum Wait (s)", "Minimum pause after the build plate lowers, even if pressure looks calm right away — gives squished resin a moment to start flowing out."],
    dwmaxw:  ["Maximum Wait (s)", "Safety cap so printing never stalls. Even with thick or cold resin, UV will always turn on once this many seconds pass."],
    dwen:    ["First Layers (Raft)", "Wide starting rafts squish lots of resin and take longer to settle. Set this above 0 to give the first wide base layers their own gentler wait rules without slowing down the rest of the print."],
    dweg:    ["Base Settle Threshold (g)", "More forgiving stability limit for the first raft layers so wide flat bases don't wait forever to settle."],
    dwem:    ["Base Minimum Wait (s)", "Shortest pause on the first raft layers so thick squished resin always gets a moment to escape."],
    dwemax:  ["Base Maximum Wait (s)", "Safety time cap for the first raft layers so wide bases never hold up the start of a print."],
    dwdb:    ["Wait on Bottom Layers Too", "Uses Dynamic Wait on the first bottom burn-in layers too. Turn this off if you want bottom layers to use the fixed wait time from your slicer."],
    dwrate:  ["Threshold Mode", "Switch between legacy grams-over-window (g) and physical settling rate (g/s). In Rate mode, changing hold time never silently changes how strict settling is."],
    dwarea:  ["Area-Scaled Threshold", "Gently relaxes the settling threshold on larger layers and wide rafts so big cross-sections settle cleanly without excessive waiting."],
    dwscenseg:["Curve Source", "Preview your settings on a simulated relaxation curve or replay the real wait curve from the latest printed layer."],
    traftmode:["Raft Detection Mode", "Fixed N uses the same manual starting-layer count for Dynamic Wait, Tilt Speed, and Dynamic Tilt. Auto-N detects when the raft ends automatically."],
    tramp:   ["Post-Raft Transition Ramp", "Gradually blends Return S2 speed across 0–10 layers after the raft ends to avoid a sudden squish jump."],
    tmanload:["Load Default Preset into Manual", "One-time copy of Delicate, Balanced (recommended default), or Fast Physics v2 settings into Manual Dynamic Wait, Tilt Speed, Dynamic Lift, and Dynamic Tilt. Stays 100% Manual afterward."],
    "tret-sq":["Max Return Squish (g)", "Optional closed-loop return guard in Manual mode: keeps your fast return speed, and slows landing only if the previous layer's retract squish exceeded this limit (0 = off)."],
    dlsmode: ["Force Limit Mode", "Fixed uses one constant gram limit for all layers. Stress Budget scales the peel limit dynamically with active peeling front (g/cm²) up to your Max Force Cap."],
    "dl-stress":["Stress Budget (g/cm²)", "Target peel stress allowed per cm² of active peeling front when Stress mode is selected (80–700 g/cm²)."],
    dlneck:  ["Support-Neck Guard", "Tracks the narrowest carrying cross-section after the raft and automatically lowers the peel force limit when wide sections print on thin supports."],
    dlaw:    ["Static-Peel Anti-Windup", "Stops Dynamic Lift from needlessly crawling down when adhesion stays high regardless of peel speed."],
    dlmin:   ["Min Peel Speed (°/s)", "Lowest Stage 1 peel start speed Dynamic Lift may drop to (10–40 °/s)."],
    dlramp:  ["Ramp-Up Speed (%)", "How quickly Dynamic Lift speeds back up after light layers below the target band (+4% to +15% per layer)."],
    spscenseg:["Peel Curve Source", "Preview Dynamic Tilt on a simulated curve or replay the real peel waveform captured from the latest printed layer."],
    rptiltsw:["Save Tilt & Wait Profile", "Stores either a Full Auto preset or a snapshot of your current Manual Tilt & Wait settings inside this Resin Profile, applied automatically when selected."],
    rptiltmode:["Resin Control Mode", "Choose whether selecting this resin activates a Full Auto preset (Delicate / Balanced / Fast) or restores your captured Manual snapshot."],
    rptiltpre:["Resin Auto Preset", "Full Auto strength preset automatically activated when this resin profile is selected."],
    rptiltst:["Resin Stress Override", "Optional custom stress budget (80–700 g/cm²) stored with this resin profile in Full Auto mode. Set to 0 to use the preset default."],
    rpmancap:["Capture Current Manual Settings", "Copies your current Dynamic Wait, Raft, Tilt Speed, Dynamic Lift, Dynamic Tilt, and Manual v2 settings into this Resin Profile (press Save profile to keep)."],
    fanstate:["Smart Auto UV Fan Control", "Drives the UV cooling fan with silent 25 kHz PWM on a smooth temperature curve (symmetric 25 s average), with a hard 40 °C thermal safety override to 100% and 60 s post-print cool-down."],
    fanen:   ["Auto Fan Minimum Speed", "Baseline PWM percentage used while the averaged UV LED temperature is at or below the ramp start temperature."],
    vatgo:   ["Run Test", "Runs a gentle 0.6 mm/s descent that stops at ~0.9 kg, compares detected Z against your saved baseline, and lifts back up."],
    vatstop: ["Stop Test", "Immediately halts the Z axis and aborts the active Vat Debris Test."],
    calstart:["Start Calibration", "Opens Step 1 of 5 after verifying that your 3 reference weights are filled in, different, and the printer is idle."],
    calgo:   ["Capture Step", "Waits until the force sensor settles, averages 25 readings, rejects spikes, and advances automatically to the next step."],
    calwedit:["Edit Weights", "Return to Setup to change your 3 reference weight values without losing Steps 1–2."],
    calskip: ["Skip First-Time Prompt", "Dismisses the first-time calibration prompt — you can still run Force Sensor calibration anytime from this tab."],
    calbackres:["Re-measure Step 5", "Go back to Step 5 to re-capture the third weight if its error looks higher than expected."],
    calredo: ["Start Over", "Clear all captured readings and restart the 5-step wizard from Setup."],
    calapply:["Apply Calibration", "Saves the fitted sensitivity (raw/g), build-plate weight, and peel detection floor to the printer immediately."],
    calback: ["Previous Step", "Moves back one step so you can re-measure without restarting the entire calibration."],
    calwedit:["Edit Weights", "Return to the setup screen to fix a reference weight. Measurements taken before that weight are kept."],
    calskip: ["Skip Calibration", "Closes the first-time prompt for now. You can run the wizard anytime via Calibrate Force Sensor on the Force Sensor card."],
    calapply:["Apply on Printer", "Saves the measured scale factor k, build plate weight, and peel buoyancy floor on the printer."],
    calredo: ["Start Over", "Clears all 5 measurements and returns to Step 1."],
    welcpwsave: ["Save Password & Log in", "Sets your initial printer password (used for WebGUI controls, OTA updates, and telnet) and logs you in immediately. No default password is required."],
    welccal: ["Calibrate Force Sensor", "Opens the guided 5-step Force Sensor calibration wizard so gram readouts, Dynamic Wait, Dynamic Lift, and peel detection match your hardware."],
    welcmanual: ["Open User Manual", "Opens the online OrbitOS User Manual in a new tab with explanations for every setting and calibration workflow."],
    welcskip: ["Skip for Now", "Closes the welcome checklist for now and stays on Overview. You can still set your password from the header and calibrate anytime in Calibration → Force Sensor."],
    welcreopen: ["First-Time Setup Checklist", "Reopens the OrbitOS welcome setup checklist (password status, Force Sensor calibration status, and User Manual link)."],
    sysmanual: ["Complete User Manual", "Opens the online OrbitOS User Manual in a new tab covering all features, tuning parameters, and calibration guides."],
    exstate: ["Manual Exposure Override", "Overrides the print file's bottom and/or normal exposure times on the fly without re-slicing. Resets automatically when the job finishes."],
    telmlive:["Live Telemetry Mode", "Streams the currently running print using incremental log fetches and reads peel peaks from that job’s log as the layers complete."],
    telmrep: ["Job Replay Mode", "Inspect any completed print stored on the printer (with paired .peel.csv geometry & Dynamic Tilt data) or drop local CSV files from your PC."],
    teljob:  ["Print Job Selector", "Choose a recorded print session from sglog/. Entries tagged [+peel] include archived per-layer Dynamic Tilt, Back-plate guard, and cross-section area data."],
    telrel:  ["Refresh Job Logs", "Reloads the list of print logs from the printer and refreshes the currently displayed telemetry session."],
    teldel:  ["Delete Job Log", "Permanently deletes the currently selected print log (session .csv, .txt, .peel.csv, and any linked timelapse). The currently running print log cannot be deleted."],
    telopenlbl:["Open Local CSV", "Load a merged single-file .csv (or a pair of session .csv + .peel.csv) from your computer. You can also drag and drop files directly onto the Telemetry card."],
    teldlcsv:["Download Merged CSV", "Exports the full log of the currently loaded print as a single self-contained .csv file combining the 0.5 s session telemetry with all paired peel, geometry, and algorithm metrics (re-importable via Open CSV)."],
    teldlall:["Export All Print Logs (.zip)", "Downloads a single .zip archive containing one merged .csv file (session + peel metrics combined) for every recorded print job stored on the printer."],
    telxtime:["Time X-Axis", "Plot the entire print against elapsed print time (HH:MM:SS) so you can see true settling curves, exposure durations, and real-time peel spikes."],
    telxlayer:["Layer X-Axis", "Plot the entire print indexed by layer number so each layer occupies equal horizontal width regardless of bottom burn-in or long Dynamic Wait pauses."],
    telpall: ["Overview Preset", "Balanced view showing full force sensor curve, layer height, solid area, Dynamic Wait, layer time, release speed, and Dynamic Tilt stop/separation angles."],
    telppeel:["Peel & Force Preset", "Focuses on separation mechanics: force waveform, per-layer peel peaks, peel stress (g/cm²), cross-section area, zones, Dynamic Tilt stop/sep/gate angles, FEP stretch, release V1, and Dynamic Lift factor."],
    telwaitwave: ["Wait / Squish Waveform", "Compression above the settled force, starting 0.25 s before Wait. Each point covers up to 100 ms. Gaps between sparse samples are interpolated. The dashed line shows the previous layer. The end of Wait can also mean a timeout."],
    telpwait:["Wait & Settle Preset", "Focuses on resin settling and cycle time: force waveform, Dynamic Wait duration, layer cycle time, cure time, release V1, vat temperature & heater ON/OFF state (16K), and CPU load."],
    telpspeed:["Speeds & Tilt Preset", "Focuses on motion control: force waveform, peel peaks, Release V1/V2, Return V1, Dynamic Lift factor, and Auto-Slow start speed."],
    telpgeom:["Geometry Preset", "Focuses on layer geometry & hinge protection: force waveform, exposed area (cm²), largest single island (cm²), island count, Y-band zones, peel chord (mm), layer height, Dynamic Tilt stop/gate/sep/margin, and Auto-Slow start speed."],
    telstg:  ["Stage Shading", "Shades print phases (exposure, release, retract, wait) behind the curves when zoomed in so you can align every force spike with its exact mechanical stage."],
    telfill: ["Force Gradient Fill", "Shades a dual-color gradient (+g green, −g cyan) under the force curve. Turn off to inspect the clean bare force line (synced with Overview)."],
    telmm:   ["Curve Markers (▲▼ / ●)", "Blue triangles show each layer’s measured peel peak as negative force, even with the min/max envelope off. Time placement uses the recorded lift window. Orange triangles show maximum force when zoomed in, and green dots mark the end of Dynamic Wait."],
    teldl:   ["Peel Force Limit", "Overlays your Dynamic Lift max peel force limit and 75–100% steady deadband on the live force chart (synced with Overview)."],
    telenv:  ["40 Hz Min/Max Envelope", "Draws the true min–max force range captured at full 40 Hz (or 5 Hz on 16K) inside every 0.5 s log row so narrow peel spikes are never hidden by downsampling."],
    telanomon:["Anomaly Markers", "Shows color-coded event ticks along the top edge of both charts (hover any tick to see its exact label): Blue = Speed Cut (DL / Auto-Slow slowing down), Amber = Max Wait, Purple = No-Peel Alert (solid layer ≥ 1.5 cm² with max island ≥ 1.2 cm² and no peel force; tiny tips and support forests stay unflagged as Light Peel)."],
    telfs:   ["Full Screen Chart", "Expands the main force, geometry, and timing chart to full screen for maximum readability."],
    telp1fs: ["Full Screen Chart", "Expands the main force, geometry, and timing chart to full screen."],
    telfollow:["Auto-Follow (Live)", "Keeps your zoomed viewport anchored to the newest incoming samples during a live print. Turn off to inspect earlier layers without the chart scrolling away."],
    telrst:  ["Reset Zoom", "Zoom both synchronized charts back out to 100% of the print (same as double-clicking on either chart or pressing Esc / 0)."],
    telscatbtn:["Peel vs Area Scatter", "Toggles a correlation scatter plot of Peel Peak (g) vs Solid Area (cm²) with an average stress trendline to spot suction cups (above line) and delamination/no-peel (below line)."],
    telcmpbtn:["Compare Two Jobs (A/B)", "Overlay a second print job on the Layer axis as dashed comparison curves with KPI deltas (duration, avg layer, max peak, peel stress) to evaluate resin, FEP, or algorithm changes."],
    telcmpsel:["Comparison Job Selector", "Pick a second print log from sglog/ to overlay against the current print on the Layer axis."],
    teltslbl:["Print Time Breakdown", "Shows what share of print time was spent on UV Cure, Dynamic Wait settling, and Tilt & Peel motion (updates live when zoomed). Hover any colored segment for details."],
    telvbadge:["Zoomed Window Active", "KPI tiles and the Time Split bar currently summarize only the zoomed viewport range. Double-click or press Reset Zoom to return to full-print stats."],
    teldetach:["Failed Print Guard", "Watches every layer directly on the printer and in Telemetry Studio — click this banner to highlight flagged layers:<br><br><b>1. Bare-Plate Snap:</b> Solid layer (≥ 1.5 cm², island ≥ 1.2 cm²) releases ≥ 18° earlier than geometry requires with ≥ 65% rebound, bare-plate force (&lt; 1.85× floor), and &lt; 190 g/cm² stress (4L warn / 5L auto-pause).<br><b>2. Peel Angle &amp; Stress Collapse:</b> Solid layer releases abnormally early (&lt; 22° and &lt; 45% of geometry angle) with bare-plate force and &lt; 190 g/cm² stress (4/6 warn / 5/6 auto-pause).<br><b>3. Sustained Low Peel Stress:</b> Specific peel force stays below 75 g/cm² while Dynamic Lift is not throttling and peak &lt; 2200 g (5L warn / 6L auto-pause).<br><b>4. Consecutive No-Peel:</b> Zero peel force above buoyancy floor on solid layers (3L warn / 5L auto-pause).<br><b>5. Dead-Zero Collapse (small/hollow parts ≥ 0.20 cm²):</b> Peel force collapses to &lt; 15 g and &lt; 10% of print baseline with no sustained squish (3L warn / 5L auto-pause).<br><br>Sustained hydraulic squish (+0.5 s hold ≥ 150 g &amp; ≥ 35 g/cm²) and active suction cups veto Auto-Pause."],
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
    "tk-sp-card":    ["Dynamic Tilt Time Saved", "Average release angle shortened from 140° and estimated release + return tilt travel time saved across the print."],
    "tk-dl-card":    ["Dynamic Lift / Auto-Slow", "Counts how many layers actively reduced release speed (cut), ramped back up, or held a reduced speed."],
    "tk-stress-card":["Specific Peel Stress (g/cm²)", "Peak peel force divided by exposed cross-section area (for layers ≥ 0.2 cm²). Normalizes out part size so suction cups, worn FEP, or viscous resin stand out immediately."],
    rpstate: ["Resin Profiles", "Automatically matches each layer's exact thickness (including variable layer heights) to your saved exposure time, max wait ceiling, and separate Bottom UV and Normal UV caps (30–100%). Power blends linearly across transition layers. Blank or 100% keeps the original power."],
    cplstate:["Custom Print Loop", "Opt-in RAM FSM hook that runs Dynamic Wait at 40 Hz, executes multi-pass exposure (EFC, Anti-Warp, Multi Exposure, .lumen) natively, and drives Tilt Peel directly."],
    "cpl-la":["Lookahead Pre-scanner", "Shows whether the 8-layer file pre-scanner (.goo / .lumen / .ctb) is active or falling back to live SPI layer decoding."],
    cplsw:   ["Enable Custom Print Loop", "Activates the deterministic custom print loop. Hooks automatically at the start of the next print; switching off restores stock cleanly at the layer boundary."],
    rpsw:    ["Use Selected Resin Profile", "Activates the chosen Resin Profile for exposure, wait ceiling, and UV LED PWM %. Turn off to use the print file's original settings."],
    fxstate: ["Flex Plate (+3 mm Compensation)", "Adjusts Z-axis leveling, foreign-matter detection, and resin-level limits to safely accommodate a magnetic Flex Plate without mechanical spacers."],
    fxsw:    ["Flex Plate Compensation", "Applies or reverts the +3.0 mm Flex Plate machine parameter offsets (creates an automatic backup first)."],
    hstate:  ["Vat Heater & Resin Mixing", "Pre-heats the resin vat before printing (16K built-in heater) or cycles the build plate through the vat to stir settled pigments (all models)."],
    hpill:   ["Heater Status", "Shows live heater state: HEATING when power is actively applied, ARMED when Auto-heat is enabled and waiting/holding target, or OFF."],
    htemp:   ["Target Temperature (20–45 °C)", "Single unified target temperature used for both idle pre-heating and printing. Raising it clears the 30 s thermal-inertia hold immediately."],
    hhp:     ["Auto-heat for Prints", "Warms the vat to target temperature before layer 1 starts, then keeps heating continuously between UV exposures (shuts off on UV, pause, or completion)."],
    hpre:    ["Pre-heat Now", "Starts warming the vat immediately while idle and automatically enables Auto-heat so any print waits until target temperature is reached."],
    hvboost: ["Viscosity Auto-Heat Boost", "Optional 16K closed-loop trim: if the Squish Viscosity Index confirms Viscous or Heavy resin for 5+ clean layers, automatically raises the active print heating target in +2 °C steps (max +6 °C above target, hard ceiling 40 °C, 10 min cooldown). Resets to your saved target when the print ends."],
    hvbump:  ["1-Click Temperature Boost (+3 °C)", "Raises the target vat temperature by +3 °C (capped at 40 °C) and enables Auto-heat for prints to help thin out viscous or cool resin."],
    auto:    ["Auto-Tare When Idle", "Automatically zeroes the live force sensor readout while the printer is idle so drift never skews your readings."],
    stg:     ["Show Layer Stages", "Shades the background of the live force chart by print phase (wait, exposure, release, return) for easier troubleshooting."],
    cfill:   ["Force Gradient Fill", "Shades a dual-color gradient (+g green, −g cyan) under the force curve. Turn off to inspect the clean bare force line (synced with Telemetry)."],
    cdl:     ["Peel Force Limit", "Overlays your Dynamic Lift max peel force limit and 75–100% steady deadband directly on the force chart (synced with Telemetry)."],
    fcoptbtn:["Chart Options", "Show or hide chart overlays (Stages, Force Fill, Peel Limit), Auto-tare, and Force Sensor calibration shortcuts."],
    camsw:   ["Live Camera Stream", "Starts the local RTSP-to-MP4 camera relay (:8091). Idle with zero CPU load when switched off."],
    drysw:   ["Dry-Run (UV Lamp OFF)", "Completely disables the UV LED lamp during printing so layers mask on the LCD without curing resin. Resets automatically after the job finishes."],
    camfs:   ["Camera Full Screen", "Expands the live camera feed to full screen (uses native fullscreen or a full-viewport fallback on iOS/PWA)."],
    navcam:  ["Camera Live View", "Opens a dedicated full-width camera preview tab on mobile and tablet screens. Starts the stream automatically and stops it when you switch away."],
    tlsw:    ["Layer Timelapse", "Captures one camera frame per layer for upcoming print jobs and saves timelapses locally on the printer."],
    jlsw:    ["Job Datalogging (CSV)", "Records per-print force sensor, tilt, wait, and exposure telemetry to /media/mmcblk0p2/sglog/ for post-print analysis."],
    telsw:   ["Telnet Access (Port 23)", "Enables or disables local LAN root telnet access on port 23 (protected by your dashboard password). Keep off when not needed."],
    sshsw:   ["SSH Access (Port 22)", "Enables or disables encrypted root access over your LAN. Only your own SSH public key can log in; there is no password login. Keep off when not needed."],
    cloudsw: ["Elegoo Cloud (Matrix App)", "Unblocks Elegoo/Chitu cloud servers so the Elegoo Matrix mobile app and account binding work. Blocked by default to prevent official OTA updates from overwriting CFW."],
    callbl:  ["Side Nameplate Tab Width (mm)", "Width of the rounded nameplate tab attached to each calibration tile (0 = off). Printed with +0.80 mm raised exposure-time text on top above bottom layers."],
    callblon:["Side Nameplate Tab", "Attaches a rounded nameplate tab with raised +0.80 mm exposure-time text to the side of each calibration tile for easy post-cure identification."],
    callblside:["Nameplate Tab Side", "Choose which edge of each calibration tile gets the nameplate tab (Auto picks the longest flat edge)."],
    callblrot:["Rotate Nameplate Text", "Flips the raised nameplate text between 0° and 180° to match how you read the finished print."],
    mlive:   ["Apply to Running Printer Now", "Applies supported machine-parameter edits immediately in RAM without rebooting; when off, only machine_param_ref.bin on flash is updated."],
    mslevinp:["Levelling Force (I205 E)", "Target force sensor reading (app units = raw/100) where pre-print auto-levelling stops stepping down. Lower reduces press force on the LCD/FEP, but too low can stop early in cold/thick resin. The ≈ kg readout uses your current calibration factor k."],
    msforinp:["Foreign Matter Limit (I206 C)", "Safety limit (app units = raw/100) monitored while Z moves downward after calibration to stop the print if cured debris blocks the plate. Normally kept above Levelling Force (I205 E)."],
    msqsave: ["Apply Thresholds", "Saves I205 E / I206 C to machine_param_ref.bin with an automatic backup and CRC, and applies them live in RAM when 'Apply to the running printer now' is on."],
    msqreset:["Revert Thresholds", "Discards unsaved edits in the Levelling & Foreign Matter fields and reloads the printer's current values."],
    mszlmode:["Post-Print Lift Mode", "Choose whether the build plate rises by a relative distance above the last layer (clamped at the top) or always raises all the way to the top of Z travel after every print."],
    mszlsp:  ["Post-Print & Manual Z Speed", "Z-axis speed (1–12 mm/s) for post-print lift, pause/stop lift, and manual Z moves (downward moves below 50 mm stay at safe 2.5 mm/s). Recommended: 8 mm/s. Smoothly decelerates via FPGA ramp before stopping."],
    mszldst: ["Post-Print Lift Height", "Relative upward travel after a completed print (10 mm up to full Z travel, e.g. 200 mm to add +10 cm over stock 100 mm for hanging the build plate). Automatically clamped at the top of Z travel."],
    mszhsp:  ["Z Homing Speed", "Fast upward Z homing speed (2–10 mm/s) used on printer startup, Home Z button, and initial top → 45 mm pre-print descent. The final precision touch stays at 1.0 mm/s. Recommended: 6–8 mm/s."],
    mszsave: ["Apply Z Motion", "Creates an automatic machine_param_ref.bin backup, applies the new Z lift & homing settings immediately in RAM, and saves them to flash so startup homing uses them after reboot."],
    mszreset:["Revert Z Motion", "Discards unsaved edits in the Z-Axis Lift & Homing fields and reloads the printer's current live values."],
    updbadge:["OrbitOS Update Available", "A newer OrbitOS firmware release was found on GitHub. Click to view release notes, open the GitHub release page, or automatically download and install the verified bundle for this printer."],
    cfwchk:  ["Check for OrbitOS Updates", "Queries GitHub from your browser to check whether a newer OrbitOS release is available for this printer target."],
    cfwautosw:["Auto-Check OrbitOS Updates", "Automatically checks GitHub from your browser when opening or refreshing the dashboard (5-minute cache). The printer itself does not need internet access."],
    numfmt:  ["Number Format", "Thousands and decimal separators for displayed numbers on this dashboard: 1,740.5 (default), 1 740.5, 1740.5, or European 1 740,5 (space thousands, comma decimal). Values you type, printer commands, logs and downloads are not affected."],
    stockrestore:["Return to Stock Firmware", "Reverts the printer to its cached original Elegoo firmware via U-Boot eMMC upgrade. Rewrites IPL and U-Boot (do not power off during flashing). Logs in sglog/, backups in mg/, and saved machine settings remain on separate partitions."],
    gpill:   ["Force Sensor Sample Rate", "Live reading rate over the last 2 s:<br><br><b style=\"color:var(--gtxt)\">Green</b> — steady ~40 Hz mode (best for Dynamic Tilt &amp; Dynamic Wait)<br><b style=\"color:var(--ink)\">Neutral</b> — stock 5 Hz mode (16K)<br><b style=\"color:var(--warn)\">Amber</b> — low/unstable rate or stock driver active"],
    gdiagpill:["Force Sensor Diagnostics", "Live driver mode, sample rate, interval, noise level, and rejected glitches:<br><br><b style=\"color:var(--gtxt)\">Green</b> — steady ~40 Hz with clean readings<br><b style=\"color:var(--warn)\">Amber</b> — stock driver, drifting rate, or sensor dropouts"],
    gmodesw: ["Force Sensor 40 Hz Mode (16K)", "Switches the Saturn 4 Ultra 16K force sensor board between stock ~5 Hz and patched ~40 Hz.<br><br>• <b>40 Hz is strongly recommended</b> — the new <b>Full Auto</b> Tilt Control mode is specifically tuned for 40 Hz.<br>• You can toggle <b>40 Hz ↔ Stock 5 Hz</b> anytime.<br>• Header version bumps monotonically on each switch (a future lower-numbered Elegoo gauge update may be skipped after returning to stock).<br>• Requires a full physical power cycle.<br>• Switch back to <b>5 Hz</b> before restoring stock Elegoo firmware."],
    gmodepill:["Force Sensor Firmware Mode", "Shows the staged force sensor firmware mode and version on disk, or warns if a physical power cycle is still required to flash it."],
    bldumpbtn:["Dump STM32 Bootloader", "16K only (requires dump-bl gauge firmware). Reads 16 KB from 0x08000000–0x08003FFF over /dev/ttyS1 with CRC-16 verification and saves stm32_bl.bin."],
    bldlbtn: ["Download stm32_bl.bin", "Downloads the verified 16 KB STM32G0 bootloader dump saved at /media/mmcblk0p2/sglog/stm32_bl.bin."],
    diagdl:  ["Diagnostic Logs Bundle", "Downloads app logs, system logs, and print telemetry for bug reports. The export masks recognized Wi-Fi credentials, cloud user IDs, Agora records, and other identifiers. Review the archive for remaining personal data before posting it publicly."],
    themebtn:["Color theme", "Opens the color theme picker: Auto (System) or 6 color themes (Midnight Glass, Carbon Amber, Space Graphite, Silver Frost, Titanium Mist, Sandstone Glass)."],
    liveact: ["Active Print — Live Activity", "Shows live print progress, remaining time, and peel force while browsing other tabs. Click to jump back to Overview."],
    reloadbtn:["Reload Dashboard", "Reloads the dashboard page in full-screen Home Screen (PWA) mode."],
    wakebtn: ["Keep Screen Awake", "Prevents your screen from dimming during Bed Leveling, Force Calibration, Live Camera, or when manually pinned on."],
    efcsw:   ["Enable Elephant Foot Compensation", "Compensates bottom and transition layers automatically on every print (works with any slicer: Chitubox, Lychee, USB, or Wi-Fi). Disable slicer bottom-tolerance compensation when using this."],
    efcmode: ["Mode", "Choose 2-Stage Core + Edge (recommended: crisp edges, keeps thin supports), Erosion (single-pass shrink), or Edge Dim (single-pass dimmed border)."],
    efcinset:["Inset width", "How far inward from the outer edge to compensate in millimeters. Start with half your measured flare width (typically 0.12–0.20 mm)."],
    efcedge: ["Edge exposure time", "How long Stage 2 flashes the full unmodified layer image (after the inner core cures in Stage 1), as a % of your normal layer time (100% = exact normal time). The core receives Stage 1 + Stage 2 (= full bottom time), while the outer border receives only Stage 2."],
    efcdim:  ["Edge brightness", "LCD brightness applied to the outer border in Edge Dimming mode. Start in the 30–60% range."],
    efctaper:["Transition fade", "How Erosion or Edge Dimming fades across transition layers: Auto follows the exposure drop from bottom to normal time, Linear fades evenly, Flat keeps full inset."],
    efclaymode:["Layers to compensate", "Auto covers all bottom + transition layers from your active Resin Profile (or the print file). Custom layer count lets you set an exact number of layers from the bottom (1–30)."],
    calbotn: ["Bottom Layers", "Number of bottom layers baked into the generated calibration .goo file (1–20). Auto-filled from the selected Resin Profile; when blank in the profile, uses the loaded .goo/.ctb file's value (or 4 for .stl)."],
    caltrn:  ["Transition Layers", "Number of linear transition layers baked into the generated calibration .goo file (0–30). Auto-filled from the selected Resin Profile; when blank in the profile, uses the loaded .goo/.ctb file's value (or 6 for .stl)."],
    mxbadge: ["Multi Exposure Active", "Per-zone calibration exposure is currently active for normal layers and will turn off automatically when the print ends."],
    drybadge:["Dry-Run Active (UV OFF)", "The UV lamp is completely disabled for the current job (no curing). Automatically resets to OFF when the job ends."],
    efccalstatus: ["6-Zone Elephant Foot Calibration Active", "6-zone Elephant Foot calibration is active for bottom & transition layers and turns off automatically when the print ends."],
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
    rpheatsw:["Save Vat Heating in Resin Profile", "When on, this Resin Profile stores its own Auto-heat for prints setting and target temperature (20–45 °C), applied automatically whenever this resin is selected on a 16K printer. When off, uses the printer's global heater setting."],
    rpheattemp:["Profile Target Temperature", "Vat target temperature (20–45 °C) applied to the heater automatically when this Resin Profile is selected."],
    rpheaton:["Profile Auto-heat for Prints", "Turns Auto-heat for prints On or Off automatically when this Resin Profile is selected. Pre-heat now stays manual."],
    lvlhome: ["Home Z Axis", "Homes the Z axis to the optical endstop so Z coordinates are referenced cleanly before probing."],
    lvllift40:["Lift Plate to 100 mm", "Raises the build plate to Z = 100 mm to give plenty of hand clearance to remove the vat, clean the LCD, and place or move the calibration puck."],
    lvlblinkbtn:["2 Hz No-UV LCD Targets", "Blinks 5 puck placement rings on the LCD at 2 Hz with UV LEDs completely OFF (0%) and fan off, so you can position the calibration puck accurately without guesswork."],
    lvlprobe:["Measure Active Target", "Tares the force sensor in air (0.5 s), approaches at 7 mm/s -> 3 mm/s -> 0.15 mm/s (tight +0.8 mm probe window on corners), stops via SG_Z_STOP at 150 g below spring preload, records Z, and lifts to the height chosen in Lift between points."],
    lvllift: ["Lift Between Points", "Plate height after each measured point, saved in this browser. 100 mm gives the most hand room; 40 mm shortens a full 5-point run by about 1.5 minutes with less room to move the puck. The lift always ends at least 30 mm above contact."],
    lvlstop: ["Emergency Stop Probe", "Immediately sends SG_Z_STOP to halt the Z axis and abort the active bed leveling probe."],
    lvlreprobe:["Re-Probe 4 Corners", "Jumps back to Front-Left (keeping the learned Center puck height) so you can quickly re-measure all 4 corners after screw adjustments."],
    lvlre1row:["Re-Probe Single Corner", "Jumps straight to FL, FR, BL or BR with its 2 Hz LCD ring enabled, lets you place the puck and measure just that one corner, then automatically returns to Step 7 (Adjust) with the updated screw map."],
    lvlsave: ["Save Leveling Result", "Saves the current 5-point bed leveling measurement to LEVEL_CAL.txt on the printer so the Last Saved summary persists across reboots."],
    lvlclear:["Reset Session", "Clears the current 5-point measurement session and returns to Step 1 (saved history is kept)."],
    lvlpuckspwrap:["6× 3 mm Leveling Spacers (4 + 2 spares)", "Adds six Ø8.0 mm OD / Ø6.25 mm ID × 3.0 mm cylindrical spacers (4 to install + 2 spares) around the puck in the same .goo file (0 min extra print time). Install 4 on the leveling posts, tighten gently to light stop, then back each screw out 2 turns (1.4 mm) for balanced up/down leveling travel."],
    lvlspstl:["Download 3 mm Spacer .stl (FDM)", "Downloads a ready-to-print binary STL (cfw_level_spacer_3mm.stl, Ø8.0 mm OD / Ø6.25 mm ID × 3.0 mm, upright on Z) so you can print 4–6 spacers on an FDM printer in PETG, ABS or ASA."],
    lvlpuckdl:["Download Domed Calibration Puck .goo", "Generates and downloads _cfw_level_puck_5mm.goo (Ø24 × 3.5 mm flat base with front rim notch + centered Ø14 × 2.0 mm spherical dome, 5.5 mm total) using your active Resin Profile."],
    lvlpuckpr:["Upload & Print Domed Calibration Puck", "Generates _cfw_level_puck_5mm.goo (domed top to eliminate plate-tilt contact error), uploads it to the printer's local storage, and starts printing immediately."],
    lvlptouch:["Low-Force Touch Down", "Tares in air (0.5 s), approaches at 7 -> 3 -> 0.15 mm/s, stops at first contact (150 g trigger) without flexing the springs, and stays at contact so you can check equal paper drag on all 4 corners."],
    lvlplift:["Lift Plate +15 mm", "Raises the build plate by 15 mm after checking the 4 paper strips."],
    lvlpstop:["Stop Z Motion", "Immediately stops Z motion and aborts any active touch-down probe."],
    rpxyaa:  ["Edge Resampling Mode", "Area AA uses box-filter area resampling on scaled run edges to keep sub-pixel precision and preserve slicer AA gradients. Nearest snaps edges to whole pixels without adding gray levels."],
    popdismiss:["Confirm / Cancel on Printer", "Sends a virtual tap to the green button on the printer touchscreen (Confirm on single-button prompts, or Cancel printing on 2-button warning dialogs)."],
    popcont:["Mandatory Printing (Continue Anyway)", "Sends a virtual tap to the right-hand Mandatory printing button on the printer touchscreen to bypass the resin/error warning and continue printing."],
    alertdismiss:["Confirm / Cancel on Printer", "Sends a virtual tap to the green button on the printer touchscreen (Confirm on single-button prompts, or Cancel printing on 2-button warning dialogs)."],
    alertcont:["Mandatory Printing (Continue Anyway)", "Sends a virtual tap to the right-hand Mandatory printing button on the printer touchscreen to bypass the warning and continue printing."],
    cfgbackup:["Full Config Backup (.json)", "Downloads a verified backup file (.json, wrapping an MD5-checked archive) of all printer settings, force calibration (k/plate), Configuration Profiles, Resin Profiles (with per-resin EFC), global EFC, Z-Lift, Tilt/Wait/Fan tuning, Machine Settings & Flex Plate, system flags, and any future CFW config files (never includes passwords or print logs)."],
    cfgrestore:["Restore Full Backup", "Uploads and MD5-verifies a CFW backup file (.json or legacy .tar.gz), lets you choose which sections to restore, creates an automatic safety backup first, and guards Machine Settings against cross-model restores."],
    tautostat:["Full Auto Live Status", "Shows peel area, force limit, raft state, FEP stretch and resin viscosity. Neck guard protects narrow supports. Static peel raises the speed floor when slowing barely reduces stress. After renewed tension, a shape change or a sharp drop in peel work, recovery holds back acceleration for four clean releases. Slow drainage near the plate can extend the settling window during learning."]
  };

  const tipEl = document.createElement("div");
  tipEl.id = "sgtip";
  tipEl.setAttribute("role", "tooltip");
  tipEl.hidden = true;
  document.documentElement.appendChild(tipEl);

  let tipTimer = 0, tipHideTimer = 0, tipTarget = null, tipOver = false, tipX = 0, tipY = 0, tipTouchUntil = 0, tipLastTap = null;
  const tipIsCoarse = () => Date.now() < tipTouchUntil || (window.matchMedia && window.matchMedia("(hover: none) and (pointer: coarse)").matches);
  const tipIsControl = el => !!(el && el.closest && el.closest("button, a, input, select, textarea, label, [role=\"button\"], [role=\"tab\"], [role=\"switch\"]"));

  document.addEventListener("touchstart", () => { tipTouchUntil = Date.now() + 1000; }, {passive: true, capture: true});
  document.addEventListener("pointerdown", e => {
    if (e.pointerType === "touch") tipTouchUntil = Date.now() + 1000;
    tipLastTap = (!tipEl.hidden && tipTarget) ? tipTarget : null;
    if (!tipEl.contains(e.target)) tipHideNow();
  }, true);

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
      if (tipIsCoarse()) return;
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
    host.addEventListener("click", tipHideNow);
    if (focusEl) {
      focusEl.addEventListener("focus", () => {
        if (tipIsCoarse()) return;
        try { if (!focusEl.matches(":focus-visible")) return; } catch (e) { return; }
        const r = host.getBoundingClientRect();
        tipTarget = host; tipShow(FEATURE_TIPS[id] || info, r.left + r.width / 2, r.bottom);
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
    if (tipIsCoarse()) return;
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
  document.addEventListener("click", e => {
    const h = e.target.closest("[data-tip-t], [data-sgtip]");
    if (!h) return;
    if (tipIsCoarse() && !tipIsControl(h)) {
      if (h === tipLastTap) { tipLastTap = null; return; }
      const r = h.getBoundingClientRect();
      const info = h.dataset.tipT ? [h.dataset.tipT, h.dataset.tipD || ""] : FEATURE_TIPS[h.dataset.sgtip];
      if (info) { tipTarget = h; tipShow(info, r.left + r.width / 2, r.bottom); }
      return;
    }
    tipHideNow();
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

// ---------- Frosted glass custom dropdown enhancer for all <select> elements ----------
(function () {
  const CH_SVG = '<svg class="sgsel-ch" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M4 6l4 4 4-4"/></svg>';
  const CHK_SVG = '<svg class="sgsel-chk" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="2.1" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M3.2 8.4l3.1 3.1 6.5-6.8"/></svg>';
  const selProto = HTMLSelectElement.prototype;
  const elProto = HTMLElement.prototype;
  const valDesc = Object.getOwnPropertyDescriptor(selProto, "value");
  const idxDesc = Object.getOwnPropertyDescriptor(selProto, "selectedIndex");
  const disDesc = Object.getOwnPropertyDescriptor(selProto, "disabled");
  const hidDesc = Object.getOwnPropertyDescriptor(elProto, "hidden");

  let active = null; // {sel, btn, pop}

  function closePop(refocus) {
    if (!active) return;
    const {btn, pop} = active;
    active = null;
    pop.remove();
    btn.setAttribute("aria-expanded", "false");
    if (refocus && btn.isConnected) btn.focus();
  }

  function positionPop(btn, pop) {
    if (!btn.isConnected) { closePop(false); return; }
    const r = btn.getBoundingClientRect();
    const vw = window.innerWidth, vh = window.innerHeight;
    const minW = Math.max(r.width, 168);
    const maxW = Math.min(Math.max(minW, 640), vw - 16);
    pop.style.minWidth = minW.toFixed(0) + "px";
    pop.style.maxWidth = maxW.toFixed(0) + "px";
    const below = vh - r.bottom - 10, above = r.top - 10;
    const flip = below < 180 && above > below;
    const avail = Math.max(110, Math.min(340, flip ? above : below));
    pop.style.maxHeight = avail.toFixed(0) + "px";
    const pw = Math.min(maxW, pop.offsetWidth || minW);
    const left = Math.max(8, Math.min(vw - pw - 8, r.left));
    pop.style.left = left.toFixed(0) + "px";
    if (flip) {
      const ph = Math.min(avail, pop.scrollHeight + 12);
      pop.style.top = Math.max(8, r.top - ph - 6).toFixed(0) + "px";
    } else {
      pop.style.top = (r.bottom + 6).toFixed(0) + "px";
    }
  }

  function openPop(sel, btn) {
    if (btn.disabled || !sel.options.length) return;
    if (active && active.sel === sel) { closePop(false); return; }
    closePop(false);
    const pop = document.createElement("div");
    pop.className = "sgsel-pop";
    pop.setAttribute("role", "listbox");
    const opts = Array.from(sel.options);
    const curIdx = sel.selectedIndex;
    pop.innerHTML = opts.map((o, i) =>
      `<button type="button" class="sgsel-opt${i === curIdx ? " on" : ""}" role="option" aria-selected="${i === curIdx ? "true" : "false"}" data-oi="${i}"${o.disabled ? " disabled" : ""}>` +
      `<span class="sgsel-olbl">${esc(o.textContent)}</span>${CHK_SVG}</button>`
    ).join("");
    const host = btn.closest("dialog") || document.body;
    host.appendChild(pop);
    btn.setAttribute("aria-expanded", "true");
    positionPop(btn, pop);
    const curBtn = pop.querySelector(".sgsel-opt.on");
    if (curBtn) curBtn.scrollIntoView({block: "nearest"});
    active = {sel, btn, pop};

    pop.addEventListener("click", e => {
      const ob = e.target.closest(".sgsel-opt[data-oi]");
      if (!ob || ob.disabled) return;
      const idx = +ob.dataset.oi;
      const changed = sel.selectedIndex !== idx;
      sel.selectedIndex = idx;
      closePop(true);
      if (changed) sel.dispatchEvent(new Event("change", {bubbles: true}));
    });
  }

  function enhanceSelect(sel) {
    if (!sel || sel.dataset.sgSel) return;
    sel.dataset.sgSel = "1";
    const btn = document.createElement("button");
    btn.type = "button";
    btn.className = "sgsel-btn " + sel.className;
    if (sel.style.width) btn.style.width = sel.style.width;
    if (sel.style.minWidth) btn.style.minWidth = sel.style.minWidth;
    if (sel.getAttribute("aria-label")) btn.setAttribute("aria-label", sel.getAttribute("aria-label"));
    if (sel.dataset.tipT) btn.dataset.tipT = sel.dataset.tipT;
    if (sel.dataset.tipD) btn.dataset.tipD = sel.dataset.tipD;
    btn.setAttribute("aria-haspopup", "listbox");
    btn.setAttribute("aria-expanded", "false");
    btn.innerHTML = `<span class="sgsel-txt"></span>${CH_SVG}`;
    const txtEl = btn.querySelector(".sgsel-txt");

    const sync = () => {
      const opt = sel.options[sel.selectedIndex] || sel.options[0];
      txtEl.textContent = opt ? opt.textContent : "–";
      btn.disabled = !!sel.disabled;
      btn.hidden = !!sel.hidden;
    };
    sel.classList.add("sgsel-native");
    sel.after(btn);
    sync();

    if (valDesc && valDesc.get && valDesc.set) {
      Object.defineProperty(sel, "value", {
        configurable: true,
        get() { return valDesc.get.call(this); },
        set(v) { valDesc.set.call(this, v); sync(); }
      });
    }
    if (idxDesc && idxDesc.get && idxDesc.set) {
      Object.defineProperty(sel, "selectedIndex", {
        configurable: true,
        get() { return idxDesc.get.call(this); },
        set(v) { idxDesc.set.call(this, v); sync(); }
      });
    }
    if (disDesc && disDesc.get && disDesc.set) {
      Object.defineProperty(sel, "disabled", {
        configurable: true,
        get() { return disDesc.get.call(this); },
        set(v) { disDesc.set.call(this, v); sync(); }
      });
    }
    if (hidDesc && hidDesc.get && hidDesc.set) {
      Object.defineProperty(sel, "hidden", {
        configurable: true,
        get() { return hidDesc.get.call(this); },
        set(v) { hidDesc.set.call(this, v); sync(); }
      });
    }
    sel.addEventListener("change", sync);
    new MutationObserver(sync).observe(sel, {childList: true, subtree: true, characterData: true, attributes: true, attributeFilter: ["disabled", "hidden"]});

    btn.addEventListener("click", e => { e.stopPropagation(); openPop(sel, btn); });
    btn.addEventListener("keydown", e => {
      if (e.key === "ArrowDown" || e.key === "ArrowUp" || e.key === " ") {
        e.preventDefault();
        openPop(sel, btn);
      }
    });
    sel._sgBtn = btn;
    sel._sgSync = sync;
  }

  function enhanceAll(root) {
    for (const s of (root || document).querySelectorAll("select:not([data-sg-sel])")) enhanceSelect(s);
  }
  window.sgEnhanceSelects = enhanceAll;
  enhanceAll(document);

  new MutationObserver(ms => {
    for (const m of ms) {
      for (const n of m.addedNodes) {
        if (n.nodeType !== 1) continue;
        if (n.tagName === "SELECT") enhanceSelect(n);
        else if (n.querySelectorAll) enhanceAll(n);
      }
    }
  }).observe(document.body, {childList: true, subtree: true});

  document.addEventListener("click", e => {
    const lbl = e.target.closest("label[for]");
    if (lbl) {
      const t = $(lbl.htmlFor);
      if (t && t.tagName === "SELECT" && t._sgBtn) {
        e.preventDefault();
        openPop(t, t._sgBtn);
        return;
      }
    }
    if (active && !active.pop.contains(e.target) && !active.btn.contains(e.target)) closePop(false);
  });
  document.addEventListener("keydown", e => {
    if (!active) return;
    const opts = Array.from(active.pop.querySelectorAll(".sgsel-opt:not(:disabled)"));
    if (e.key === "Escape") { e.preventDefault(); closePop(true); return; }
    if (!opts.length) return;
    if (e.key === "ArrowDown" || e.key === "ArrowUp") {
      e.preventDefault();
      const cur = opts.findIndex(o => o.classList.contains("hi"));
      const base = cur >= 0 ? cur : Math.max(0, opts.findIndex(o => o.classList.contains("on")));
      const next = (base + (e.key === "ArrowDown" ? 1 : -1) + opts.length) % opts.length;
      for (const o of opts) o.classList.remove("hi");
      opts[next].classList.add("hi");
      opts[next].scrollIntoView({block: "nearest"});
    } else if (e.key === "Enter") {
      e.preventDefault();
      const pick = active.pop.querySelector(".sgsel-opt.hi") || active.pop.querySelector(".sgsel-opt.on");
      if (pick) pick.click();
    }
  });
  addEventListener("resize", () => { if (active) positionPop(active.btn, active.pop); });
  addEventListener("scroll", e => {
    if (active && (!e.target || !active.pop.contains(e.target))) closePop(false);
  }, true);
})();
