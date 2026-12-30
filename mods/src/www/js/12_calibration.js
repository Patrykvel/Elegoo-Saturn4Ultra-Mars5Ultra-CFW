// ---------- Calibration Studio: 6-Zone LCD Test, STL Slicer, .goo Tiler & Smart Bottom-Label Engine ----------
(function () {
  const LAYOUTS = {
    1: {cols: 1, rows: 1},
    2: {cols: 2, rows: 1},
    3: {cols: 3, rows: 1},
    4: {cols: 2, rows: 2},
    6: {cols: 3, rows: 2},
    8: {cols: 4, rows: 2}
  };

  const CAL = {
    n: 6,
    times: [1.6, 1.8, 2.0, 2.2, 2.4, 2.6],
    custom: false,
    mod: null,          // {kind:'stl'|'goo', name, wMm, dMm, hMm, stl?, goo?, l0?:{w,h,buf,rot90}, spot?}
    rot90: false,
    tabSide: "auto",
    tabRot: 0,
    busy: false,
    profListSig: "",
    profUserPicked: false,
    lastTid: ""
  };

  function fmtExpo(t) {
    return (+t.toFixed(2)).toString();
  }

  function calTarget() {
    return window.SG_TARGET || {tid: "s4u12k_revB", name: "Saturn 4 Ultra 12K", lcdW: 11520, lcdH: 5120, zMax: 220, mmW: 218.88, mmH: 122.88, mirx: 1, miry: 1};
  }

  function calSupports8x() {
    return calTarget().mmW >= 200;
  }

  function calAllowedCounts() {
    return calSupports8x() ? [1, 2, 3, 4, 6, 8] : [1, 2, 3, 4, 6];
  }

  function calSanitizeToken(s, maxLen) {
    return String(s || "").replace(/[^A-Za-z0-9._-]+/g, "_").replace(/^_+|_+$/g, "").replace(/_+/g, "_").slice(0, maxLen || 16);
  }

  function calBuildFilename(existingSet) {
    const lhUm = Math.round(parseDec($("callh").value) || 50);
    const uvPct = Math.max(30, Math.min(100, Math.round(parseDec($("caluv").value) || 100)));
    const ts = CAL.times.slice(0, CAL.n);
    const minT = ts.length ? Math.min(...ts) : 2.0;
    const maxT = ts.length ? Math.max(...ts) : 2.0;
    const expoStr = Math.abs(maxT - minT) < 0.005 ? `${fmtExpo(minT)}s` : `${fmtExpo(minT)}-${fmtExpo(maxT)}s`;
    const profRaw = $("calprof") ? $("calprof").value : "";
    const profSlug = calSanitizeToken(profRaw, 16);
    const base = `CAL_${CAL.n}X_${expoStr}_${lhUm}um_UV${uvPct}` + (profSlug ? `_${profSlug}` : "");
    let name = base + ".goo";
    if (existingSet && existingSet.size) {
      let idx = 2;
      while (existingSet.has(name.toLowerCase()) && idx < 1000) {
        name = `${base}_${idx}.goo`;
        idx++;
      }
    }
    return name;
  }

  // ---------- 6-Zone LCD Screen Test ----------
  window.t6Render = function t6Render() {
    const lcd = L && L.lcd, sq = lcd && lcd.seq;
    const run = !!(sq && sq.run && lcd.name && lcd.name.startsWith("test6"));
    const anyRun = !!(lcd && (lcd.on || (sq && sq.run)));
    const busy = !!(L && L.job && L.job.active);
    const pill = $("t6pill"), btn = $("t6run"), stop = $("t6stop"), st = $("t6st");
    if (!pill) return;
    btn.disabled = busy || anyRun;
    stop.hidden = !anyRun;
    const step = run ? (sq.step || 1) : 0;
    pill.textContent = run ? `Step ${step} / ${sq.n || 6}` : (anyRun ? "LCD busy" : "Idle");
    pill.className = "dlpill" + (run ? " lo" : (anyRun ? " red" : ""));
    if (run) {
      st.textContent = `Running 6-zone fade-out (step ${step}/${sq.n || 6}, UV ${lcd.uv || 0}%)…`;
    } else if (sq && sq.n === 6 && sq.got && sq.got.length === 6 && sq.got[0] > 0) {
      st.textContent = `Last run UV-on: ${sq.got.map(v => v.toFixed(2) + "s").join(" · ")}`;
    }
    const boxes = $("t6grid").querySelectorAll(".t6z");
    for (let i = 0; i < boxes.length; i++) boxes[i].classList.toggle("lit", run && i >= step - 1);
    calSyncProfiles();
    const curTid = calTarget().tid || "";
    if (curTid !== CAL.lastTid) {
      CAL.lastTid = curTid;
      calCheckFit();
      calRecalcTimes();
    }
  };

  $("t6run").addEventListener("click", async () => {
    if (!await ask({
      title: "Run 6-Zone UV Screen Test?",
      body: "Remove the resin vat before running the 6-zone UV screen test.<br>6 fields (1–6) will light up at 40% UV and fade out every 500 ms.",
      ok: "Start UV Test",
      danger: true,
    })) return;
    $("t6st").textContent = "Starting 6-zone LCD test…";
    try { await cmd("lcdtest6 40 500"); toast("6-zone LCD test started"); }
    catch (e) { $("t6st").textContent = e.message; toast("6-zone test: " + e.message, true); }
  });
  $("t6stop").addEventListener("click", async () => {
    try { await cmd("lcdoff"); toast("LCD test stopped"); }
    catch (e) { toast("Stop LCD: " + e.message, true); }
  });

  // ---------- Printer .goo file list & Resin Profiles sync ----------
  async function calLoadPrinterFiles() {
    const sel = $("calpfile");
    if (!sel) return;
    const prev = sel.value;
    try {
      const items = await listDir(LOCAL.dir);
      const goos = items.filter(f => f.size > 0 && /\.(goo|ctb)$/i.test(f.name) && !/^(_cfw_calibration\.goo|CAL_\d+X_.*\.goo)$/i.test(f.name)).sort((a, b) => a.name.localeCompare(b.name));
      sel.innerHTML = '<option value="">— or pick .goo / .ctb from printer —</option>' +
        goos.map(f => `<option value="${esc(f.name)}">${esc(f.name)} (${(f.size / 1048576).toFixed(1)} MB)</option>`).join("");
      if (goos.some(f => f.name === prev)) sel.value = prev;
    } catch (e) {}
  }

  function calSyncProfiles() {
    const sel = $("calprof");
    if (!sel || typeof RP === "undefined") return;
    const act = (L && L.expo && L.expo.rp && L.expo.rp.name) || "";
    const sig = RP.list.map(p => p.name + ":" + p.rows.map(r => `${r.um}/${r.b}/${r.n}/${r.wb}/${r.wn}/${r.uv}/${r.bl}/${r.tl}`).join(",")).join("|") + "#" + act;
    if (sig === CAL.profListSig) return;
    CAL.profListSig = sig;
    const prev = sel.value;
    sel.innerHTML = '<option value="">Manual / Custom parameters</option>' +
      RP.list.map(p => `<option value="${esc(p.name)}">${esc(p.name)} (${p.rows.map(r => Math.round(+r.um) + "µm").join(", ")})</option>`).join("");
    if (prev && RP.list.some(p => p.name === prev)) {
      sel.value = prev;
    } else if (!CAL.profUserPicked && act && RP.list.some(p => p.name === act)) {
      sel.value = act;
    }
    if (sel.value) calApplyProfile(sel.value === prev);
  }
  window.calOnResinUpdate = () => { CAL.profListSig = ""; calSyncProfiles(); };

  function calApplyProfile(fromLhChange) {
    const sel = $("calprof"), warn = $("calprofwarn");
    const pname = sel.value;
    warn.hidden = true;
    if (!pname || typeof RP === "undefined") return;
    const p = RP.list.find(x => x.name === pname);
    if (!p || !p.rows.length) return;
    const lhUm = Math.round(parseDec($("callh").value) || 50);
    const locked = CAL.mod && CAL.mod.kind === "goo";
    let row = p.rows.find(r => Math.round(+r.um) === lhUm);
    if (!row) {
      const avail = p.rows.map(r => Math.round(+r.um) + " µm").join(", ");
      if (locked) {
        warn.textContent = `Profile "${p.name}" has no ${lhUm} µm entry (available: ${avail}). Using closest row — verify parameters manually.`;
        warn.hidden = false;
        row = p.rows.reduce((a, b) => Math.abs(+b.um - lhUm) < Math.abs(+a.um - lhUm) ? b : a);
      } else if (!fromLhChange) {
        row = p.rows[0];
        $("callh").value = Math.round(+row.um);
      } else {
        warn.textContent = `Profile "${p.name}" has no ${lhUm} µm row (available: ${avail}). Parameters kept as-is.`;
        warn.hidden = false;
        return;
      }
    }
    if (+row.n > 0) $("calbase").value = (+row.n).toFixed(2);
    if (+row.b > 0) $("calbot").value = (+row.b).toFixed(1);
    if (+row.wn > 0) $("calwait").value = (+row.wn).toFixed(1);
    if (+row.uv >= 30 && +row.uv <= 100) $("caluv").value = Math.round(+row.uv);
    const hasBl = row.bl !== "" && row.bl != null && +row.bl >= 1 && +row.bl <= 20;
    const hasTl = row.tl !== "" && row.tl != null && +row.tl >= 0 && +row.tl <= 30;
    if (hasBl) {
      $("calbotn").value = Math.round(+row.bl);
    } else if (locked && CAL.mod.goo && CAL.mod.goo.botLayers > 0) {
      $("calbotn").value = CAL.mod.goo.botLayers;
    } else if (!locked) {
      $("calbotn").value = 4;
    }
    if (hasTl) {
      $("caltrn").value = Math.round(+row.tl);
    } else if (locked && CAL.mod.goo && CAL.mod.goo.transLayers >= 0) {
      $("caltrn").value = CAL.mod.goo.transLayers;
    } else if (!locked) {
      $("caltrn").value = 6;
    }
    CAL.custom = false;
    calRecalcTimes();
  }

  // ---------- Exposure Table (middle-anchored: N=4 -> tile 2 of 4 = base; N=6 -> tile 3 of 6 = base) ----------
  function calRecalcTimes() {
    const base = Math.max(0.2, parseDec($("calbase").value) || 2.0);
    const step = Math.max(0.05, parseDec($("calstep").value) || 0.2);
    const n = CAL.n;
    const mid = Math.floor((n - 1) / 2);
    if (!CAL.custom || CAL.times.length !== n) {
      CAL.times = [];
      for (let i = 0; i < n; i++) CAL.times.push(Math.max(0.2, Math.round((base + (i - mid) * step) * 100) / 100));
    }
    const tbl = $("caltbl");
    tbl.classList.toggle("cols-2", n === 2 || n === 4);
    tbl.classList.toggle("cols-3", n === 3 || n === 6);
    tbl.classList.toggle("cols-4", n === 8);
    tbl.innerHTML = CAL.times.map((t, i) =>
      `<div class="sg-cap calcell${i === mid ? " anchor" : ""}">` +
      `<span class="sg-cap-name">#${i + 1}${i === mid ? " <em>BASE</em>" : ""}</span>` +
      `<div class="sg-step compact">` +
      `<button type="button" class="sg-step-btn" data-sgstep="-1" aria-label="Decrease tile ${i + 1}">−</button>` +
      `<span class="sg-step-val"><input type="number" step="0.05" min="0.2" max="60" data-ti="${i}" value="${t.toFixed(2)}"><em>s</em></span>` +
      `<button type="button" class="sg-step-btn" data-sgstep="1" aria-label="Increase tile ${i + 1}">+</button>` +
      `</div></div>`
    ).join("");
    calUpdateBanner();
    calDrawPreviews();
  }

  function calTabMm() {
    if ($("callblon") && !$("callblon").checked) return 0;
    return Math.max(0, Math.min(18, parseDec($("callbl").value) || 0));
  }
  function calSyncTabUi() {
    const on = !$("callblon") || $("callblon").checked;
    if ($("callblszwrap")) {
      for (const st of $("callblszwrap").querySelectorAll(".sg-step")) st.classList.toggle("dis", !on);
    }
    if ($("callblside")) $("callblside").disabled = !on;
    if ($("callblrot")) $("callblrot").disabled = !on;
    const mmStep = $("callbl") && $("callbl").closest(".sg-step");
    if (mmStep) mmStep.classList.toggle("dis", !on);
  }

  function calUpdateBanner() {
    const lh = Math.round(parseDec($("callh").value) || 50);
    const tabMm = calTabMm();
    const totalL = CAL.mod ? (CAL.mod.kind === "stl" ? Math.max(1, Math.ceil(CAL.mod.hMm / (lh / 1000))) : CAL.mod.goo.layers.length) : 0;
    const fname = calBuildFilename();
    const meta = (totalL ? `${totalL} layers · ` : "") +
      (tabMm > 0 ? `tab ${tabMm} mm` : "tab OFF") +
      ` · ${CAL.n}X`;
    const ban = $("calban");
    ban.textContent = "";
    const sp = document.createElement("span");
    sp.textContent = meta;
    const cd = document.createElement("code");
    cd.textContent = fname;
    ban.append(sp, cd);
  }

  // ---------- Fit Check (2 mm margin to every zone edge, including side nameplate tab) ----------
  function calTabDims(mw, md, tabMm) {
    if (tabMm <= 0) return {twMm: mw, tdMm: md, side: "none"};
    let side = CAL.tabSide || "auto";
    if (side === "auto") side = mw >= md ? "bottom" : "right";
    if (side === "top" || side === "bottom") return {twMm: mw, tdMm: md + tabMm, side};
    return {twMm: mw + tabMm, tdMm: md, side};
  }

  function calCheckFit() {
    const tgt = calTarget();
    const has8 = calSupports8x();
    const counts = calAllowedCounts();
    const maxAvail = counts[counts.length - 1];
    const btn8 = $("calcnt8");
    if (btn8) btn8.hidden = !has8;
    if (!has8 && CAL.n > 6) {
      CAL.n = 6;
      CAL.custom = false;
    }
    $("calplateinfo").textContent = `${tgt.mmW.toFixed(1)}×${tgt.mmH.toFixed(1)} mm (${tgt.lcdW}×${tgt.lcdH})`;
    const warn = $("calfitwarn");
    const btns = $("calcnt").querySelectorAll("button[data-n]");
    if (!CAL.mod) {
      for (const b of btns) {
        const n = +b.dataset.n;
        b.disabled = !has8 && n === 8;
        b.classList.toggle("on", n === CAL.n);
      }
      warn.hidden = true;
      $("calprint").disabled = $("calup").disabled = true;
      return;
    }
    const tabMm = calTabMm();
    const d0 = calTabDims(CAL.mod.wMm, CAL.mod.dMm, tabMm);
    const d90 = calTabDims(CAL.mod.dMm, CAL.mod.wMm, tabMm);
    const fits = {};
    let maxFit = 0;
    for (const n of counts) {
      const lo = LAYOUTS[n];
      const zw = tgt.mmW / lo.cols - 4.0, zh = tgt.mmH / lo.rows - 4.0;
      const f0 = d0.twMm <= zw && d0.tdMm <= zh;
      const f90 = d90.twMm <= zw && d90.tdMm <= zh;
      fits[n] = f0 ? 1 : (f90 ? 2 : 0);
      if (fits[n]) maxFit = n;
    }
    for (const b of btns) {
      const n = +b.dataset.n;
      b.disabled = !fits[n];
      b.dataset.tipT = `${n}X Tiles`; b.dataset.tipD = fits[n] ? `Fits with ≥2 mm margin` : `Model + tab (${d0.twMm.toFixed(1)}×${d0.tdMm.toFixed(1)} mm) is too large for ${n} zones with 2 mm margin`;
    }
    if (!maxFit) {
      warn.textContent = `Model + tab (${d0.twMm.toFixed(1)}×${d0.tdMm.toFixed(1)} mm) exceeds the build plate with 2 mm margin.`;
      warn.hidden = false;
      $("calfitpill").textContent = "✗ Too large for plate";
      $("calprint").disabled = $("calup").disabled = true;
      return;
    }
    if (!fits[CAL.n]) {
      CAL.n = maxFit;
      CAL.custom = false;
    }
    CAL.rot90 = fits[CAL.n] === 2;
    for (const b of btns) b.classList.toggle("on", +b.dataset.n === CAL.n);
    $("calfitpill").textContent = `✓ 2 mm margin OK${CAL.rot90 ? " (90°)" : ""}`;
    if (maxFit < maxAvail) {
      warn.textContent = `Model + tab fits up to ${maxFit}X tile${maxFit > 1 ? "s" : ""} (2 mm zone margin). Larger layouts disabled.`;
      warn.hidden = false;
    } else {
      warn.hidden = true;
    }
    $("calprint").disabled = $("calup").disabled = CAL.busy;
  }

  // ---------- STL Parser (Binary & ASCII) ----------
  function parseSTL(buf) {
    const dv = new DataView(buf);
    let nTri = 0, tris = null;
    const isBin = buf.byteLength >= 84 && (84 + dv.getUint32(80, true) * 50 === buf.byteLength);
    if (isBin) {
      nTri = dv.getUint32(80, true);
      tris = new Float32Array(nTri * 9);
      let off = 84, k = 0;
      for (let i = 0; i < nTri; i++) {
        off += 12; // normal
        for (let v = 0; v < 9; v++) { tris[k++] = dv.getFloat32(off, true); off += 4; }
        off += 2; // attr
      }
    } else {
      const txt = new TextDecoder().decode(buf);
      const re = /vertex\s+([-+]?\d*\.?\d+(?:[eE][-+]?\d+)?)\s+([-+]?\d*\.?\d+(?:[eE][-+]?\d+)?)\s+([-+]?\d*\.?\d+(?:[eE][-+]?\d+)?)/g;
      const pts = [];
      let m;
      while ((m = re.exec(txt))) pts.push(+m[1], +m[2], +m[3]);
      nTri = Math.floor(pts.length / 9);
      tris = new Float32Array(pts.slice(0, nTri * 9));
    }
    if (!nTri) throw new Error("STL contains 0 triangles");
    let minX = Infinity, maxX = -Infinity, minY = Infinity, maxY = -Infinity, minZ = Infinity, maxZ = -Infinity;
    for (let i = 0; i < tris.length; i += 3) {
      const x = tris[i], y = tris[i + 1], z = tris[i + 2];
      if (x < minX) minX = x; if (x > maxX) maxX = x;
      if (y < minY) minY = y; if (y > maxY) maxY = y;
      if (z < minZ) minZ = z; if (z > maxZ) maxZ = z;
    }
    const cx = (minX + maxX) * 0.5, cy = (minY + maxY) * 0.5;
    const zMin = new Float32Array(nTri), zMax = new Float32Array(nTri);
    let vol6 = 0;
    for (let t = 0; t < nTri; t++) {
      const b = t * 9;
      let lo = Infinity, hi = -Infinity;
      for (let v = 0; v < 3; v++) {
        tris[b + v * 3] -= cx;
        tris[b + v * 3 + 1] -= cy;
        const z = tris[b + v * 3 + 2] - minZ;
        tris[b + v * 3 + 2] = z;
        if (z < lo) lo = z; if (z > hi) hi = z;
      }
      zMin[t] = lo; zMax[t] = hi;
      const ax = tris[b], ay = tris[b + 1], az = tris[b + 2];
      const bx = tris[b + 3], by = tris[b + 4], bz = tris[b + 5];
      const cx0 = tris[b + 6], cy0 = tris[b + 7], cz0 = tris[b + 8];
      vol6 += ax * (by * cz0 - bz * cy0) + ay * (bz * cx0 - bx * cz0) + az * (bx * cy0 - by * cx0);
    }
    if (vol6 < 0) {
      for (let t = 0; t < nTri; t++) {
        const b = t * 9;
        for (let k = 0; k < 3; k++) {
          const tmp = tris[b + 3 + k];
          tris[b + 3 + k] = tris[b + 6 + k];
          tris[b + 6 + k] = tmp;
        }
      }
    }
    return {nTri, tris, zMin, zMax, wMm: maxX - minX, dMm: maxY - minY, hMm: maxZ - minZ};
  }

  // Exact scanline positive-winding (non-zero boolean union) STL slicer for 1 tile at zMm -> Uint8Array(tw*th) of 0/1
  function sliceSTLLayer(stl, zMm, tw, th, pxX, pxY, rot90, out) {
    out.fill(0);
    const halfW = tw * pxX * 0.5, halfH = th * pxY * 0.5;
    const rows = new Array(th);
    const {nTri, tris, zMin, zMax} = stl;
    for (let t = 0; t < nTri; t++) {
      if (zMm < zMin[t] || zMm >= zMax[t]) continue;
      const b = t * 9;
      let hasUp = false, hasDn = false;
      let ux = 0, uy = 0, dx = 0, dy = 0;
      for (let e = 0; e < 3; e++) {
        const i0 = b + e * 3, i1 = b + ((e + 1) % 3) * 3;
        const za = tris[i0 + 2], zb = tris[i1 + 2];
        if (za <= zMm && zb > zMm) {
          const f = (zMm - za) / (zb - za);
          const x = tris[i0] + f * (tris[i1] - tris[i0]);
          const y = tris[i0 + 1] + f * (tris[i1 + 1] - tris[i0 + 1]);
          ux = rot90 ? -y : x; uy = rot90 ? x : y;
          hasUp = true;
        } else if (za > zMm && zb <= zMm) {
          const f = (zMm - za) / (zb - za);
          const x = tris[i0] + f * (tris[i1] - tris[i0]);
          const y = tris[i0 + 1] + f * (tris[i1 + 1] - tris[i0 + 1]);
          dx = rot90 ? -y : x; dy = rot90 ? x : y;
          hasDn = true;
        }
      }
      if (!hasUp || !hasDn) continue;
      let x0 = (dx + halfW) / pxX - 0.5, y0 = (dy + halfH) / pxY - 0.5;
      let x1 = (ux + halfW) / pxX - 0.5, y1 = (uy + halfH) / pxY - 0.5;
      if (y0 === y1) continue;
      // P_down -> P_up: dy > 0 => outward normal Nx > 0 (exit, bit=1); dy < 0 => enter (bit=0)
      let exitBit = 1;
      if (y0 > y1) {
        let tmp = x0; x0 = x1; x1 = tmp;
        tmp = y0; y0 = y1; y1 = tmp;
        exitBit = 0;
      }
      const py0 = Math.max(0, Math.ceil(y0));
      const py1 = Math.min(th - 1, Math.ceil(y1) - 1);
      if (py0 > py1) continue;
      const inv = (x1 - x0) / (y1 - y0);
      for (let py = py0; py <= py1; py++) {
        let r = rows[py];
        if (!r) rows[py] = r = [];
        const xi = Math.round((x0 + (py - y0) * inv) * 1024);
        r.push((xi << 1) | exitBit);
      }
    }
    for (let py = 0; py < th; py++) {
      const xs = rows[py];
      if (!xs || xs.length < 2) continue;
      xs.sort((a, b) => a - b);
      const ro = py * tw;
      let winding = 0, xStart = 0;
      for (let i = 0; i < xs.length; i++) {
        const code = xs[i];
        const prev = winding;
        winding += (code & 1) ? -1 : 1;
        if (prev <= 0 && winding > 0) {
          xStart = code >> 1;
        } else if (prev > 0 && winding <= 0) {
          const a = Math.max(0, (xStart + 1023) >> 10);
          const b = Math.min(tw - 1, (code >> 1) >> 10);
          for (let x = a; x <= b; x++) out[ro + x] = 1;
        }
      }
    }
  }

  // ---------- Elegoo .goo V3.0 Parser ----------
  function parseGOO(buf) {
    const dv = new DataView(buf), u8 = new Uint8Array(buf);
    if (buf.byteLength < 0x2fb95 || u8[0] !== 0x56 || u8[1] !== 0x33) throw new Error("Not a valid Elegoo .goo V3.0 file");
    const totalLayers = dv.getUint32(0x2faee, false);
    const xRes = dv.getUint16(0x2faf2, false), yRes = dv.getUint16(0x2faf4, false);
    const xSize = dv.getFloat32(0x2faf8, false), ySize = dv.getFloat32(0x2fafc, false);
    const layerH = dv.getFloat32(0x2fb04, false);
    const expo = dv.getFloat32(0x2fb08, false);
    const botExpo = dv.getFloat32(0x2fb29, false);
    const botLayers = dv.getUint32(0x2fb2d, false);
    const layerOff = dv.getUint32(0x2fb8e, false);
    const transLayers = dv.getUint16(0x2fb93, false);
    const layers = [];
    let pos = layerOff;
    for (let i = 0; i < totalLayers && pos + 70 <= buf.byteLength; i++) {
      const dataSize = dv.getUint32(pos + 66, false);
      layers.push({off: pos + 70, len: dataSize});
      pos += 70 + dataSize + 2;
    }
    if (!layers.length) throw new Error(".goo contains 0 layers");
    // Find bounding box across layer 0 + 4 sampled layers
    let minX = xRes, maxX = -1, minY = yRes, maxY = -1;
    const sample = [0, Math.floor(layers.length * 0.25), Math.floor(layers.length * 0.5), Math.floor(layers.length * 0.75), layers.length - 1];
    for (const li of new Set(sample)) {
      const L = layers[li];
      gooWalkRuns(u8, L.off + 1, L.off + L.len - 1, (px, run, val) => {
        if (!val) return;
        const y0 = Math.floor(px / xRes), y1 = Math.floor((px + run - 1) / xRes);
        if (y0 < minY) minY = y0; if (y1 > maxY) maxY = y1;
        if (y0 === y1) {
          const x0 = px - y0 * xRes, x1 = x0 + run - 1;
          if (x0 < minX) minX = x0; if (x1 > maxX) maxX = x1;
        } else { minX = 0; maxX = xRes - 1; }
      });
    }
    if (maxX < minX) throw new Error(".goo has no lit pixels");
    const pxX = xSize / xRes, pxY = ySize / yRes;
    return {
      u8, xRes, yRes, xSize, ySize, layerH, expo, botExpo, botLayers, transLayers, layers,
      minX, maxX, minY, maxY,
      cropW: maxX - minX + 1, cropH: maxY - minY + 1,
      wMm: (maxX - minX + 1) * pxX, dMm: (maxY - minY + 1) * pxY, hMm: layers.length * layerH
    };
  }

  function gooWalkRuns(u8, start, end, fn) {
    let i = start, px = 0, prev = 0;
    while (i < end) {
      const cmd = u8[i++];
      const type = (cmd >> 6) & 3, mode = (cmd >> 4) & 3;
      let val = 0, run = 0;
      if (type === 0) val = 0;
      else if (type === 3) val = 255;
      else if (type === 1) val = u8[i++];
      else {
        const diff = (cmd & 0x0f);
        val = (cmd & 0x10) ? Math.max(0, prev - diff) : Math.min(255, prev + diff);
        fn(px, 1, val); px++; prev = val; continue;
      }
      if (mode === 0) run = cmd & 0x0f;
      else if (mode === 1) run = (u8[i++] << 4) | (cmd & 0x0f);
      else if (mode === 2) run = (((u8[i++] << 8) | u8[i++]) << 4) | (cmd & 0x0f);
      else run = (((u8[i++] << 16) | (u8[i++] << 8) | u8[i++]) << 4) | (cmd & 0x0f);
      if (run > 0) { fn(px, run, val); px += run; }
      prev = val;
    }
  }

  function decodeGOOCrop(goo, layerIdx, tw, th, rot90, out) {
    out.fill(0);
    const L = goo.layers[layerIdx];
    const {xRes, minX, maxX, minY, maxY, cropW, cropH} = goo;
    const emit = (px, run, val) => {
      if (val < 128) return;
      let p = px, rem = run;
      while (rem > 0) {
        const y = Math.floor(p / xRes);
        if (y > maxY) return;
        const x = p - y * xRes;
        const step = Math.min(rem, xRes - x);
        if (y >= minY && x + step > minX && x <= maxX) {
          const a = Math.max(x, minX) - minX, b = Math.min(x + step - 1, maxX) - minX, cy = y - minY;
          if (!rot90) {
            const ro = cy * tw;
            for (let cx = a; cx <= b; cx++) if (cx < tw && cy < th) out[ro + cx] = 1;
          } else {
            for (let cx = a; cx <= b; cx++) {
              const rx = cropH - 1 - cy, ry = cx;
              if (rx >= 0 && rx < tw && ry >= 0 && ry < th) out[ry * tw + rx] = 1;
            }
          }
        }
        p += step; rem -= step;
      }
    };
    if (goo.fmt === "ctb") ctbWalkRuns(goo, layerIdx, emit);
    else gooWalkRuns(goo.u8, L.off + 1, L.off + L.len - 1, emit);
  }

  // ---------- Chitubox .ctb (v3/v4) Parser ----------
  function ctbXorLayer(u8, off, len, key, layerIdx) {
    const out = new Uint8Array(len);
    out.set(u8.subarray(off, off + len));
    if (!key) return out;
    const c = (Math.imul(key, 0x2d83cdac) + 0xd8a83423) >>> 0;
    let x = Math.imul((Math.imul(layerIdx, 0x1e1530cd) + 0xec3d47cd) >>> 0, c) >>> 0;
    const n4 = len & ~3;
    for (let i = 0; i < n4; i += 4) {
      out[i] ^= x & 0xff; out[i + 1] ^= (x >>> 8) & 0xff;
      out[i + 2] ^= (x >>> 16) & 0xff; out[i + 3] ^= (x >>> 24) & 0xff;
      x = (x + c) >>> 0;
    }
    for (let i = n4, sh = 0; i < len; i++, sh += 8) out[i] ^= (x >>> sh) & 0xff;
    return out;
  }

  function ctbWalkRuns(goo, layerIdx, fn) {
    const L = goo.layers[layerIdx];
    const data = ctbXorLayer(goo.u8, L.off, L.len, goo.encKey || 0, layerIdx);
    let p = 0, px = 0;
    while (p < data.length) {
      const b = data[p++];
      const val = (b & 0x7f) >= 32 ? 255 : 0;
      let run = 1;
      if (b & 0x80) {
        if (p >= data.length) break;
        const c = data[p++];
        if ((c & 0x80) === 0) run = c;
        else if ((c & 0xc0) === 0x80) { if (p >= data.length) break; run = ((c & 0x3f) << 8) | data[p++]; }
        else if ((c & 0xe0) === 0xc0) { if (p + 1 >= data.length) break; run = ((c & 0x1f) << 16) | (data[p++] << 8) | data[p++]; }
        else if ((c & 0xf0) === 0xe0) { if (p + 2 >= data.length) break; run = ((c & 0x0f) << 24) | (data[p++] << 16) | (data[p++] << 8) | data[p++]; }
        else run = 1;
      }
      if (run > 0) { fn(px, run, val); px += run; }
    }
  }

  function parseCTB(buf) {
    if (buf.byteLength < 0x68) throw new Error("File too small to be a .ctb");
    const u8 = new Uint8Array(buf), dv = new DataView(buf);
    const magic = dv.getUint32(0, true);
    if (magic !== 0x12fd0086 && magic !== 0x12fd0106 && magic !== 0x12fd0107) {
      throw new Error(`Unsupported .ctb magic (0x${magic.toString(16)})`);
    }
    const bedX = dv.getFloat32(0x08, true), bedY = dv.getFloat32(0x0c, true);
    const layerH = dv.getFloat32(0x20, true);
    const botExpo = dv.getFloat32(0x28, true);
    const botLayers = dv.getUint32(0x30, true);
    const xRes = dv.getUint32(0x34, true), yRes = dv.getUint32(0x38, true);
    const tblOff = dv.getUint32(0x40, true), nLayers = dv.getUint32(0x44, true);
    const encKey = dv.getUint32(0x64, true);
    if (!xRes || !yRes || !nLayers || tblOff + nLayers * 36 > buf.byteLength) throw new Error("Invalid .ctb header");
    const layers = [];
    for (let i = 0; i < nLayers; i++) {
      const o = tblOff + i * 36;
      const off = dv.getUint32(o + 12, true), len = dv.getUint32(o + 16, true);
      if (off + len > buf.byteLength) throw new Error(`Layer ${i} out of bounds`);
      layers.push({off, len});
    }
    const goo = {fmt: "ctb", u8, xRes, yRes, pxX: bedX / xRes, pxY: bedY / yRes, layerH, botExpo, botLayers, transLayers: 0, encKey, layers};
    let minX = xRes, maxX = -1, minY = yRes, maxY = -1;
    const scanIdx = [...new Set([0, Math.min(1, layers.length - 1), layers.length >> 1, layers.length - 1])];
    const scanFn = (px, run, val) => {
      if (val < 128) return;
      const y0 = Math.floor(px / xRes), y1 = Math.floor((px + run - 1) / xRes);
      if (y0 < minY) minY = y0;
      if (y1 > maxY) maxY = y1;
      if (y0 === y1) {
        const x0 = px - y0 * xRes, x1 = x0 + run - 1;
        if (x0 < minX) minX = x0;
        if (x1 > maxX) maxX = x1;
      } else {
        minX = 0; maxX = xRes - 1;
      }
    };
    for (const idx of scanIdx) ctbWalkRuns(goo, idx, scanFn);
    if (maxX < minX) throw new Error("No lit pixels found in .ctb");
    const pad = 2;
    minX = Math.max(0, minX - pad); maxX = Math.min(xRes - 1, maxX + pad);
    minY = Math.max(0, minY - pad); maxY = Math.min(yRes - 1, maxY + pad);
    goo.minX = minX; goo.maxX = maxX; goo.minY = minY; goo.maxY = maxY;
    goo.cropW = maxX - minX + 1; goo.cropH = maxY - minY + 1;
    goo.wMm = goo.cropW * goo.pxX; goo.dMm = goo.cropH * goo.pxY;
    goo.hMm = layers.length * layerH;
    return goo;
  }

  // ---------- Side Nameplate Tab Engine (raised text printed on normal layers above bottom/transition) ----------
  const LBL_FONT_STACK = '"SF Pro Rounded", "Arial Rounded MT Bold", "Nunito", "Varela Round", ui-rounded, system-ui, -apple-system, sans-serif';

  // CFWMX headers and live commands use the same raster order as the raised labels.
  // Single-row layouts span both halves of the two-row LCD mask.
  function calMxTimes(n, times) {
    const row = times.slice(0, n);
    return n === 2 || n === 3 ? row.concat(row) : row;
  }

  function calTabInfo(idx) {
    const lhUm = Math.round(parseDec($("callh").value) || 50);
    const uvPct = Math.max(30, Math.min(100, Math.round(parseDec($("caluv").value) || 100)));
    const t = CAL.times[idx] || 2.0;
    const l1 = `#${idx + 1}  ${fmtExpo(t)}s`;
    const l2 = `${lhUm}um · UV${uvPct}%`;
    return {l1, l2};
  }

  // Rasterize crisp raised text mask (Uint8Array 0/1) for a side tab of pixel size (tabW x tabH)
  let _tabCanvas = null;
  function makeTabTextMask(tabW, tabH, tabWMm, tabHMm, vertical, line1, line2) {
    if (!_tabCanvas) _tabCanvas = document.createElement("canvas");
    const c = _tabCanvas;
    c.width = tabW; c.height = tabH;
    const ctx = c.getContext("2d");
    ctx.clearRect(0, 0, tabW, tabH);
    const totalDeg = ((vertical ? 90 : 0) + (CAL.tabRot || 0)) % 360;
    const swap = totalDeg === 90 || totalDeg === 270;
    const textW = swap ? tabHMm : tabWMm;
    const textH = swap ? tabWMm : tabHMm;
    const fitW = swap ? tabH : tabW;
    const fitH = swap ? tabW : tabH;
    ctx.save();
    ctx.translate(tabW * 0.5, tabH * 0.5);
    ctx.rotate(totalDeg * Math.PI / 180);
    ctx.scale(fitW / textW, fitH / textH);
    ctx.translate(-textW * 0.5, -textH * 0.5);
    ctx.fillStyle = "#fff";
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    // Auto-fit both lines to maximum safe height & width without squashing or overlap
    const maxW = textW * 0.92;
    let fontH = textH * 0.48;
    ctx.font = `700 ${fontH.toFixed(3)}px ${LBL_FONT_STACK}`;
    const w1 = ctx.measureText(line1).width;
    if (w1 > maxW && w1 > 0) { fontH *= maxW / w1; ctx.font = `700 ${fontH.toFixed(3)}px ${LBL_FONT_STACK}`; }
    ctx.fillText(line1, textW * 0.5, textH * 0.30, maxW);
    let fontH2 = textH * 0.36;
    ctx.font = `600 ${fontH2.toFixed(3)}px ${LBL_FONT_STACK}`;
    const w2 = ctx.measureText(line2).width;
    if (w2 > maxW && w2 > 0) { fontH2 *= maxW / w2; ctx.font = `600 ${fontH2.toFixed(3)}px ${LBL_FONT_STACK}`; }
    ctx.fillText(line2, textW * 0.5, textH * 0.74, maxW);
    ctx.restore();
    const d = ctx.getImageData(0, 0, tabW, tabH).data;
    // Flip Y to match .goo (y_mirror=1) coordinate handedness so raised text reads normally on TOP of finished print
    const mask = new Uint8Array(tabW * tabH);
    for (let y = 0; y < tabH; y++) {
      const dstRow = (tabH - 1 - y) * tabW, srcRow = y * tabW;
      for (let x = 0; x < tabW; x++) if (d[(srcRow + x) * 4 + 3] >= 120) mask[dstRow + x] = 1;
    }
    return mask;
  }

  // ---------- Layer 0 & Plate Previews ----------
  function calComputeL0() {
    if (!CAL.mod) return;
    const tgt = calTarget();
    const pxX = tgt.mmW / tgt.lcdW, pxY = tgt.mmH / tgt.lcdH;
    const lhMm = (parseDec($("callh").value) || 50) / 1000;
    let tw, th, buf;
    if (CAL.mod.kind === "stl") {
      const wMm = CAL.rot90 ? CAL.mod.dMm : CAL.mod.wMm;
      const dMm = CAL.rot90 ? CAL.mod.wMm : CAL.mod.dMm;
      tw = Math.max(16, Math.ceil(wMm / pxX) + 2);
      th = Math.max(16, Math.ceil(dMm / pxY) + 2);
      buf = new Uint8Array(tw * th);
      sliceSTLLayer(CAL.mod.stl, lhMm * 0.5, tw, th, pxX, pxY, CAL.rot90, buf);
    } else {
      tw = CAL.rot90 ? CAL.mod.goo.cropH : CAL.mod.goo.cropW;
      th = CAL.rot90 ? CAL.mod.goo.cropW : CAL.mod.goo.cropH;
      buf = new Uint8Array(tw * th);
      decodeGOOCrop(CAL.mod.goo, 0, tw, th, CAL.rot90, buf);
    }
    const tabMm = calTabMm();
    const td = calTabDims(tw * pxX, th * pxY, tabMm);
    const tabPxX = (td.side === "right" || td.side === "left") ? Math.round(tabMm / pxX) : 0;
    const tabPxY = (td.side === "bottom" || td.side === "top") ? Math.round(tabMm / pxY) : 0;
    const modOx = td.side === "left" ? tabPxX : 0;
    const modOy = td.side === "top" ? tabPxY : 0;
    const ovlX = Math.max(1, Math.round(0.1 / pxX)), ovlY = Math.max(1, Math.round(0.1 / pxY));
    // Find exact contacting flat edge span [seam0..seam1] and true Layer 0 outer edgeMax (in model-local coords)
    let seam0 = 0, seam1 = (td.side === "bottom" || td.side === "top" ? tw : th) - 1;
    let edgeMax = td.side === "bottom" ? th - 1 : td.side === "right" ? tw - 1 : 0;
    if (tabMm > 0 && td.side !== "none") {
      let lo = Infinity, hi = -1;
      if (td.side === "bottom" || td.side === "top") {
        let em = -1;
        if (td.side === "bottom") {
          for (let y = th - 1; y >= 0 && em < 0; y--) {
            const ro = y * tw;
            for (let x = 0; x < tw; x++) if (buf[ro + x]) { em = y; break; }
          }
        } else {
          for (let y = 0; y < th && em < 0; y++) {
            const ro = y * tw;
            for (let x = 0; x < tw; x++) if (buf[ro + x]) { em = y; break; }
          }
        }
        if (em >= 0) {
          edgeMax = em;
          const yA = td.side === "bottom" ? Math.max(0, em - 2) : em;
          const yB = td.side === "bottom" ? em : Math.min(th - 1, em + 2);
          for (let x = 0; x < tw; x++) {
            for (let y = yA; y <= yB; y++) if (buf[y * tw + x]) { if (x < lo) lo = x; hi = x; break; }
          }
          const ins = Math.round(0.4 / pxX);
          if (hi - lo > ins * 2 + 20) { lo += ins; hi -= ins; }
        }
      } else {
        let em = -1;
        if (td.side === "right") {
          for (let x = tw - 1; x >= 0 && em < 0; x--) {
            for (let y = 0; y < th; y++) if (buf[y * tw + x]) { em = x; break; }
          }
        } else {
          for (let x = 0; x < tw && em < 0; x++) {
            for (let y = 0; y < th; y++) if (buf[y * tw + x]) { em = x; break; }
          }
        }
        if (em >= 0) {
          edgeMax = em;
          const xA = td.side === "right" ? Math.max(0, em - 2) : em;
          const xB = td.side === "right" ? em : Math.min(tw - 1, em + 2);
          for (let y = 0; y < th; y++) {
            for (let x = xA; x <= xB; x++) if (buf[y * tw + x]) { if (y < lo) lo = y; hi = y; break; }
          }
          const ins = Math.round(0.4 / pxY);
          if (hi - lo > ins * 2 + 20) { lo += ins; hi -= ins; }
        }
      }
      if (hi > lo + 16) { seam0 = lo; seam1 = hi; }
    }
    const seamLen = seam1 - seam0 + 1;
    // Measure exact vertical wall height of the model along the contacting seam (up to 4.0 mm)
    let edgeMm = 0.75;
    if (tabMm > 0 && td.side !== "none") {
      const totalL = CAL.mod.kind === "stl" ? Math.max(1, Math.ceil(CAL.mod.hMm / lhMm)) : CAL.mod.goo.layers.length;
      const maxL = Math.min(totalL, Math.ceil(4.0 / lhMm));
      const stepL = Math.max(1, Math.floor(0.15 / lhMm));
      const tmp = new Uint8Array(tw * th);
      const seamOk = b => {
        let lit = 0, tot = 0;
        if (td.side === "bottom") {
          const y0 = Math.max(0, th - ovlY);
          for (let y = y0; y < th; y++) { const ro = y * tw; for (let x = seam0; x <= seam1; x++) { lit += b[ro + x]; tot++; } }
        } else if (td.side === "top") {
          const y1 = Math.min(th, ovlY);
          for (let y = 0; y < y1; y++) { const ro = y * tw; for (let x = seam0; x <= seam1; x++) { lit += b[ro + x]; tot++; } }
        } else if (td.side === "right") {
          const x0 = Math.max(0, tw - ovlX);
          for (let y = seam0; y <= seam1; y++) { const ro = y * tw; for (let x = x0; x < tw; x++) { lit += b[ro + x]; tot++; } }
        } else {
          const x1 = Math.min(tw, ovlX);
          for (let y = seam0; y <= seam1; y++) { const ro = y * tw; for (let x = 0; x < x1; x++) { lit += b[ro + x]; tot++; } }
        }
        return tot > 0 && (lit / tot) >= 0.25;
      };
      if (seamOk(buf)) edgeMm = lhMm;
      for (let li = stepL; li < maxL; li += stepL) {
        if (CAL.mod.kind === "stl") sliceSTLLayer(CAL.mod.stl, (li + 0.5) * lhMm, tw, th, pxX, pxY, CAL.rot90, tmp);
        else decodeGOOCrop(CAL.mod.goo, li, tw, th, CAL.rot90, tmp);
        if (seamOk(tmp)) edgeMm = (li + 1) * lhMm;
        else break;
      }
      edgeMm = Math.max(0.75, Math.min(4.0, edgeMm));
    }
    CAL.mod.l0 = {tw, th, buf, rot90: CAL.rot90, side: td.side, tabMm, tabPxX, tabPxY, modOx, modOy, ovlX, ovlY, edgeMax, seam0, seam1, seamLen, edgeMm};
  }

  // Test if (lx, ly) inside the tab base (in tile-local coords) is inside the rounded-outer-corner tab silhouette (R = 2.0 mm)
  function tabInRounded(lx, ly, tw, th, side, tabPxX, tabPxY, modOx, modOy, seam0, seam1, rX, rY) {
    if (side === "bottom" || side === "top") {
      const s0 = modOx + seam0, s1 = modOx + seam1;
      if (lx < s0 || lx > s1) return false;
      const dy = side === "bottom" ? ly - (modOy + th + tabPxY - 1 - rY) : rY - ly;
      if (dy > 0) {
        const dxL = (s0 + rX) - lx, dxR = lx - (s1 - rX);
        const dx = dxL > 0 ? dxL : (dxR > 0 ? dxR : 0);
        if (dx > 0 && (dx * dx) / (rX * rX) + (dy * dy) / (rY * rY) > 1.0) return false;
      }
      return true;
    } else {
      const s0 = modOy + seam0, s1 = modOy + seam1;
      if (ly < s0 || ly > s1) return false;
      const dx = side === "right" ? lx - (modOx + tw + tabPxX - 1 - rX) : rX - lx;
      if (dx > 0) {
        const dyT = (s0 + rY) - ly, dyB = ly - (s1 - rY);
        const dy = dyT > 0 ? dyT : (dyB > 0 ? dyB : 0);
        if (dy > 0 && (dx * dx) / (rX * rX) + (dy * dy) / (rY * rY) > 1.0) return false;
      }
      return true;
    }
  }

  const CAL_FONT = "-apple-system, BlinkMacSystemFont, 'SF Pro Display', 'SF Pro Text', system-ui, sans-serif";

  function calStudioPalette() {
    const dt = document.documentElement.getAttribute("data-theme") || "";
    if (dt === "light") {
      return {
        isLight: true,
        stageTop: "#fbf8f2", stageBot: "#f0e8da",
        plateTop: "#ebe2d2", plateBot: "#ded3be",
        plateBd: "rgba(42,34,21,.12)", plateSpec: "rgba(255,253,247,.90)", plateShadow: "rgba(38,30,18,.11)",
        tileBg: "rgba(255,253,248,.66)", tileBd: "rgba(42,34,21,.09)", tileSpec: "rgba(255,253,247,.84)",
        baseBg: "rgba(158,83,8,.085)", baseBd: "rgba(158,83,8,.52)", baseSpec: "rgba(255,253,247,.86)",
        baseTxt: "#8c4704", baseAccent: "#9e5308",
        silNorm: [134, 124, 108, 82], silBase: [164, 114, 58, 98],
        tabNorm: "rgba(30,24,16,.20)", tabBase: "rgba(158,83,8,.70)",
        pillBg: "rgba(255,253,248,.94)", pillBd: "rgba(42,34,21,.10)", pillBaseBd: "rgba(158,83,8,.42)", pillShadow: "rgba(38,30,18,.10)",
        ink: "#1e1810", ink2: "rgba(30,24,16,.66)", muted: "rgba(30,24,16,.48)",
        barTrack: "rgba(42,34,21,.09)", barNorm: "rgba(30,24,16,.36)",
        dotGrid: "rgba(42,34,21,.075)",
        emptyBg: "rgba(255,253,248,.58)", emptyBd: "rgba(42,34,21,.13)",
        npTop: "#e3d9c6", npBot: "#d5c8b2", npBd: "rgba(42,34,21,.16)", npSpec: "rgba(255,253,247,.82)", npSeam: "rgba(42,34,21,.20)",
        npTxtRgb: [30, 24, 16], npTxtShadow: "rgba(255,253,247,.60)",
        reliefRgb: [138, 128, 112],
        dimCol: "rgba(30,24,16,.50)", dimAccent: "#8c4704"
      };
    }
    if (dt === "silver") {
      return {
        isLight: true,
        stageTop: "#fafbfc", stageBot: "#edeff3",
        plateTop: "#e6e8ed", plateBot: "#d9dde4",
        plateBd: "rgba(22,25,31,.11)", plateSpec: "rgba(255,255,255,.92)", plateShadow: "rgba(22,25,31,.11)",
        tileBg: "rgba(255,255,255,.68)", tileBd: "rgba(22,25,31,.085)", tileSpec: "rgba(255,255,255,.86)",
        baseBg: "rgba(36,93,156,.08)", baseBd: "rgba(36,93,156,.52)", baseSpec: "rgba(255,255,255,.88)",
        baseTxt: "#1e5087", baseAccent: "#245d9c",
        silNorm: [120, 126, 136, 80], silBase: [74, 116, 164, 96],
        tabNorm: "rgba(22,25,31,.20)", tabBase: "rgba(36,93,156,.68)",
        pillBg: "rgba(255,255,255,.94)", pillBd: "rgba(22,25,31,.09)", pillBaseBd: "rgba(36,93,156,.42)", pillShadow: "rgba(22,25,31,.10)",
        ink: "#16191f", ink2: "rgba(22,25,31,.64)", muted: "rgba(22,25,31,.46)",
        barTrack: "rgba(22,25,31,.08)", barNorm: "rgba(22,25,31,.36)",
        dotGrid: "rgba(22,25,31,.075)",
        emptyBg: "rgba(255,255,255,.60)", emptyBd: "rgba(22,25,31,.12)",
        npTop: "#dfe2e8", npBot: "#d1d5de", npBd: "rgba(22,25,31,.16)", npSpec: "rgba(255,255,255,.84)", npSeam: "rgba(22,25,31,.20)",
        npTxtRgb: [22, 25, 31], npTxtShadow: "rgba(255,255,255,.60)",
        reliefRgb: [126, 132, 142],
        dimCol: "rgba(22,25,31,.50)", dimAccent: "#1e5087"
      };
    }
    if (dt === "glass-light") {
      return {
        isLight: true,
        stageTop: "#f8fafe", stageBot: "#ebf1f9",
        plateTop: "#e5ecf6", plateBot: "#d8e2f0",
        plateBd: "rgba(15,23,42,.11)", plateSpec: "rgba(255,255,255,.94)", plateShadow: "rgba(15,23,42,.11)",
        tileBg: "rgba(255,255,255,.70)", tileBd: "rgba(15,23,42,.085)", tileSpec: "rgba(255,255,255,.88)",
        baseBg: "rgba(0,110,230,.08)", baseBd: "rgba(0,110,230,.52)", baseSpec: "rgba(255,255,255,.90)",
        baseTxt: "#005ec4", baseAccent: "#006ee6",
        silNorm: [118, 128, 146, 80], silBase: [78, 124, 180, 96],
        tabNorm: "rgba(17,22,34,.20)", tabBase: "rgba(0,110,230,.68)",
        pillBg: "rgba(255,255,255,.95)", pillBd: "rgba(15,23,42,.09)", pillBaseBd: "rgba(0,110,230,.42)", pillShadow: "rgba(15,23,42,.10)",
        ink: "#111622", ink2: "rgba(17,22,34,.64)", muted: "rgba(17,22,34,.46)",
        barTrack: "rgba(15,23,42,.08)", barNorm: "rgba(17,22,34,.36)",
        dotGrid: "rgba(15,23,42,.075)",
        emptyBg: "rgba(255,255,255,.62)", emptyBd: "rgba(15,23,42,.12)",
        npTop: "#dce4f0", npBot: "#ced8e8", npBd: "rgba(15,23,42,.16)", npSpec: "rgba(255,255,255,.86)", npSeam: "rgba(15,23,42,.20)",
        npTxtRgb: [17, 22, 34], npTxtShadow: "rgba(255,255,255,.62)",
        reliefRgb: [124, 134, 150],
        dimCol: "rgba(17,22,34,.50)", dimAccent: "#005ec4"
      };
    }
    return {
      isLight: false,
      stageTop: "#0e1015", stageBot: "#090b0f",
      plateTop: "#1f222a", plateBot: "#16181f",
      plateBd: "rgba(255,255,255,.14)", plateSpec: "rgba(255,255,255,.18)", plateShadow: "rgba(0,0,0,.52)",
      tileBg: "rgba(255,255,255,.034)", tileBd: "rgba(255,255,255,.085)", tileSpec: "rgba(255,255,255,.06)",
      baseBg: "rgba(10,132,255,.09)", baseBd: "rgba(64,156,255,.60)", baseSpec: "rgba(150,206,255,.26)",
      baseTxt: "#5cb2ff", baseAccent: "#0a84ff",
      silNorm: [176, 184, 198, 86], silBase: [212, 224, 242, 108],
      tabNorm: "rgba(255,255,255,.24)", tabBase: "rgba(92,178,255,.74)",
      pillBg: "rgba(13,15,20,.88)", pillBd: "rgba(255,255,255,.13)", pillBaseBd: "rgba(64,156,255,.48)", pillShadow: "rgba(0,0,0,.40)",
      ink: "#f5f5f7", ink2: "rgba(235,235,245,.62)", muted: "rgba(235,235,245,.42)",
      barTrack: "rgba(255,255,255,.09)", barNorm: "rgba(235,235,245,.44)",
      dotGrid: "rgba(255,255,255,.07)",
      emptyBg: "rgba(255,255,255,.03)", emptyBd: "rgba(255,255,255,.12)",
      npTop: "#2a2e38", npBot: "#1e212a", npBd: "rgba(255,255,255,.20)", npSpec: "rgba(255,255,255,.22)", npSeam: "rgba(255,255,255,.24)",
      npTxtRgb: [242, 244, 248], npTxtShadow: "rgba(0,0,0,.62)",
      reliefRgb: [164, 170, 180],
      dimCol: "rgba(235,235,245,.48)", dimAccent: "#5cb2ff"
    };
  }

  function calBuildModelRelief(pal) {
    if (!CAL.mod || !CAL.mod.l0) return null;
    const isLight = !!(pal && pal.isLight);
    const tgt = calTarget();
    const pxX = tgt.mmW / tgt.lcdW, pxY = tgt.mmH / tgt.lcdH;
    const {tw, th, buf} = CAL.mod.l0;
    let rel = CAL.mod._relief;
    if (!rel || rel.rot90 !== CAL.rot90 || rel.tw !== tw || rel.th !== th) {
      const wMm = tw * pxX, hMm = th * pxY;
      const maxDim = 280;
      const rw = Math.max(24, Math.round(maxDim * (wMm >= hMm ? 1 : wMm / Math.max(0.1, hMm))));
      const rh = Math.max(24, Math.round(maxDim * (hMm > wMm ? 1 : hMm / Math.max(0.1, wMm))));
      const N = 16;
      const hmap = new Uint8Array(rw * rh);
      // Level 1: Layer 0 base (Y-flipped to physical top-down view)
      for (let y = 0; y < rh; y++) {
        const sy = (th - 1 - Math.min(th - 1, Math.floor(y * th / rh))) * tw;
        const dy = y * rw;
        for (let x = 0; x < rw; x++) {
          const sx = Math.min(tw - 1, Math.floor(x * tw / rw));
          if (buf[sy + sx]) hmap[dy + x] = 1;
        }
      }
      // Levels 2..N: sample upper slices for real 3D top-down relief
      if (CAL.mod.kind === "stl" && CAL.mod.hMm > 0) {
        const tmp = new Uint8Array(rw * rh);
        const rPxX = wMm / rw, rPxY = hMm / rh;
        for (let s = 1; s < N; s++) {
          const z = CAL.mod.hMm * (s / N);
          tmp.fill(0);
          sliceSTLLayer(CAL.mod.stl, z, rw, rh, rPxX, rPxY, CAL.rot90, tmp);
          for (let y = 0; y < rh; y++) {
            const srcRow = (rh - 1 - y) * rw, dstRow = y * rw;
            for (let x = 0; x < rw; x++) if (tmp[srcRow + x]) hmap[dstRow + x] = s + 1;
          }
        }
      } else if (CAL.mod.kind === "goo" && CAL.mod.goo.layers.length > 1) {
        const totalL = CAL.mod.goo.layers.length;
        const tmp = new Uint8Array(tw * th);
        let prevLi = 0;
        for (let s = 1; s < N; s++) {
          const li = Math.min(totalL - 1, Math.round((totalL - 1) * (s / (N - 1))));
          if (li === prevLi) continue;
          prevLi = li;
          decodeGOOCrop(CAL.mod.goo, li, tw, th, CAL.rot90, tmp);
          for (let y = 0; y < rh; y++) {
            const sy = (th - 1 - Math.min(th - 1, Math.floor(y * th / rh))) * tw;
            const dy = y * rw;
            for (let x = 0; x < rw; x++) {
              const sx = Math.min(tw - 1, Math.floor(x * tw / rw));
              if (tmp[sy + sx]) hmap[dy + x] = s + 1;
            }
          }
        }
      }
      rel = {rot90: CAL.rot90, tw, th, rw, rh, hmap, maxH: N, cacheKey: null, canvas: null};
      CAL.mod._relief = rel;
    }
    const [br, bg, bb] = (pal && pal.reliefRgb) || (isLight ? [128, 134, 144] : [164, 170, 180]);
    const cacheKey = `${isLight ? 1 : 0}:${br},${bg},${bb}`;
    if (rel.canvas && rel.cacheKey === cacheKey) return rel.canvas;

    const {rw, rh, hmap, maxH} = rel;
    const c = rel.canvas || document.createElement("canvas");
    c.width = rw; c.height = rh;
    const cx = c.getContext("2d");
    const im = cx.createImageData(rw, rh);
    const d = im.data;
    for (let y = 0; y < rh; y++) {
      const row = y * rw;
      for (let x = 0; x < rw; x++) {
        const h = hmap[row + x];
        if (!h) continue;
        const hL = x > 0 ? hmap[row + x - 1] : 0;
        const hR = x < rw - 1 ? hmap[row + x + 1] : 0;
        const hU = y > 0 ? hmap[row - rw + x] : 0;
        const hD = y < rh - 1 ? hmap[row + rw + x] : 0;
        const isEdge = !hL || !hR || !hU || !hD;
        const hn = h / maxH;
        // Directional top-left studio lighting + gentle elevation lift
        const slope = ((hL - hR) * 0.65 + (hU - hD) * 0.75) / maxH;
        let shade = 0.80 + hn * 0.30 + Math.max(-0.34, Math.min(0.42, slope * 1.45));
        if (isEdge) shade *= isLight ? 0.78 : 0.85;
        const k = (row + x) * 4;
        d[k]     = Math.max(0, Math.min(255, Math.round(br * shade)));
        d[k + 1] = Math.max(0, Math.min(255, Math.round(bg * shade)));
        d[k + 2] = Math.max(0, Math.min(255, Math.round(bb * shade)));
        d[k + 3] = 255;
      }
    }
    cx.putImageData(im, 0, 0);
    rel.canvas = c;
    rel.cacheKey = cacheKey;
    return c;
  }

  let _tabPrevCanvas = null;
  function calDrawDim(ctx, x1, y1, x2, y2, label, color, side) {
    ctx.save();
    ctx.strokeStyle = color;
    ctx.fillStyle = color;
    ctx.lineWidth = 1;
    const horiz = Math.abs(y2 - y1) < 0.5;
    const tk = 3.5;
    ctx.beginPath();
    ctx.moveTo(x1, y1); ctx.lineTo(x2, y2);
    if (horiz) {
      ctx.moveTo(x1, y1 - tk); ctx.lineTo(x1, y1 + tk);
      ctx.moveTo(x2, y2 - tk); ctx.lineTo(x2, y2 + tk);
    } else {
      ctx.moveTo(x1 - tk, y1); ctx.lineTo(x1 + tk, y1);
      ctx.moveTo(x2 - tk, y2); ctx.lineTo(x2 + tk, y2);
    }
    ctx.stroke();
    ctx.font = `600 10.5px ${CAL_FONT}`;
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    if (horiz) {
      ctx.fillText(label, (x1 + x2) * 0.5, y1 + (side === "top" ? -8 : 9));
    } else {
      ctx.textAlign = side === "left" ? "right" : "left";
      ctx.fillText(label, x1 + (side === "left" ? -6 : 6), (y1 + y2) * 0.5);
    }
    ctx.restore();
  }

  function calBuildSilhouettes(sw, sh, pal) {
    if (!CAL.mod || !CAL.mod.l0) return null;
    const {tw, th: lth, buf} = CAL.mod.l0;
    const mkSil = (r, g, b, a) => {
      const c = document.createElement("canvas"); c.width = sw; c.height = sh;
      const cx = c.getContext("2d"), im = cx.createImageData(sw, sh);
      for (let y = 0; y < sh; y++) {
        const sy = Math.min(lth - 1, Math.floor(y * lth / sh)) * tw;
        for (let x = 0; x < sw; x++) {
          const sx = Math.min(tw - 1, Math.floor(x * tw / sw));
          if (buf[sy + sx]) {
            const k = (y * sw + x) * 4;
            im.data[k] = r; im.data[k + 1] = g; im.data[k + 2] = b; im.data[k + 3] = a;
          }
        }
      }
      cx.putImageData(im, 0, 0);
      return c;
    };
    if (!pal) return {norm: mkSil(72, 118, 168, 190), base: mkSil(217, 152, 42, 205)};
    return {norm: mkSil(...pal.silNorm), base: mkSil(...pal.silBase)};
  }

  function calDrawPlateGrid(ctx, px, py, pw, ph, opts) {
    const tgt = calTarget(), lo = LAYOUTS[CAL.n];
    const compact = !!(opts && opts.compact);
    const pal = compact ? null : (opts && opts.pal ? opts.pal : calStudioPalette());
    const mid = Math.floor((CAL.n - 1) / 2);

    // Machined anodized build-plate frame
    if (compact) {
      const pg = ctx.createLinearGradient(px, py, px, py + ph);
      pg.addColorStop(0, "#121926");
      pg.addColorStop(1, "#0d121c");
      ctx.fillStyle = pg;
      ctx.strokeStyle = "rgba(148,163,184,.34)";
      ctx.lineWidth = 1.25;
      ctx.beginPath(); ctx.roundRect(px, py, pw, ph, 6); ctx.fill(); ctx.stroke();
    } else {
      ctx.save();
      ctx.shadowColor = pal.plateShadow;
      ctx.shadowBlur = 22;
      ctx.shadowOffsetY = 8;
      const pg = ctx.createLinearGradient(px, py, px, py + ph);
      pg.addColorStop(0, pal.plateTop);
      pg.addColorStop(1, pal.plateBot);
      ctx.fillStyle = pg;
      ctx.beginPath(); ctx.roundRect(px, py, pw, ph, 14); ctx.fill();
      ctx.restore();
      ctx.strokeStyle = pal.plateBd;
      ctx.lineWidth = 1.2;
      ctx.beginPath(); ctx.roundRect(px, py, pw, ph, 14); ctx.stroke();
      // Crisp top specular hairline
      ctx.strokeStyle = pal.plateSpec;
      ctx.lineWidth = 1;
      ctx.beginPath(); ctx.moveTo(px + 16, py + 1); ctx.lineTo(px + pw - 16, py + 1); ctx.stroke();
    }

    const pad = compact ? 4 : 11;
    const gap = compact ? 3 : 8;
    const innerW = pw - pad * 2, innerH = ph - pad * 2;
    const cw = (innerW - gap * (lo.cols - 1)) / lo.cols;
    const ch = (innerH - gap * (lo.rows - 1)) / lo.rows;

    // Pre-build scaled Layer 0 silhouettes preserving true plate scale (2x backing on live preview)
    let sil = null;
    const mw = CAL.mod ? (CAL.rot90 ? CAL.mod.dMm : CAL.mod.wMm) : tgt.mmW / lo.cols * 0.62;
    const md = CAL.mod ? (CAL.rot90 ? CAL.mod.wMm : CAL.mod.dMm) : tgt.mmH / lo.rows * 0.62;
    const scaleX = innerW / tgt.mmW, scaleY = innerH / tgt.mmH;
    const rw = Math.min(cw - (compact ? 4 : 14), Math.max(compact ? 10 : 26, mw * scaleX));
    const rh = Math.min(ch - (compact ? 4 : 14), Math.max(compact ? 10 : 26, md * scaleY));
    if (CAL.mod && CAL.mod.l0) {
      const sMul = compact ? 1 : 2;
      sil = calBuildSilhouettes(Math.max(12, Math.round(rw * sMul)), Math.max(12, Math.round(rh * sMul)), pal);
    }
    const tabMm = calTabMm();
    const tabSide = CAL.mod && CAL.mod.l0 ? CAL.mod.l0.side : calTabDims(mw, md, tabMm).side;

    const ts = CAL.times.slice(0, CAL.n);
    const maxT = Math.max(0.2, ...ts);

    for (let i = 0; i < CAL.n; i++) {
      const col = i % lo.cols, row = Math.floor(i / lo.cols);
      const zx = px + pad + col * (cw + gap);
      const zy = py + pad + row * (ch + gap);
      const isBase = i === mid;

      const zBg = compact ? (isBase ? "rgba(245,158,11,.13)" : "rgba(30,41,59,.55)")
        : (isBase ? pal.baseBg : pal.tileBg);
      const zBd = compact ? (isBase ? "rgba(245,158,11,.85)" : "rgba(148,163,184,.22)")
        : (isBase ? pal.baseBd : pal.tileBd);
      const zAcc = compact ? (isBase ? "#fbbf24" : "#94a3b8")
        : (isBase ? pal.baseTxt : pal.muted);

      // Clean architectural zone tile (zero neon bloom)
      ctx.fillStyle = zBg;
      ctx.beginPath(); ctx.roundRect(zx, zy, cw, ch, compact ? 4 : 10); ctx.fill();
      ctx.strokeStyle = zBd;
      ctx.lineWidth = isBase ? (compact ? 1.5 : 1.35) : 1;
      ctx.beginPath(); ctx.roundRect(zx, zy, cw, ch, compact ? 4 : 10); ctx.stroke();

      // Subtle inner top specular hairline on non-compact tiles
      if (!compact) {
        ctx.strokeStyle = isBase ? pal.baseSpec : pal.tileSpec;
        ctx.lineWidth = 1;
        ctx.beginPath(); ctx.moveTo(zx + 11, zy + 1); ctx.lineTo(zx + cw - 11, zy + 1); ctx.stroke();
      }

      // Model silhouette (or dimensional placeholder) centered in zone
      const rx = zx + (cw - rw) * 0.5, ry = zy + (ch - rh) * 0.5;
      if (sil) {
        ctx.save();
        ctx.imageSmoothingEnabled = true;
        ctx.imageSmoothingQuality = "high";
        ctx.drawImage(isBase ? sil.base : sil.norm, rx, ry, rw, rh);
        ctx.restore();
      } else {
        if (compact) {
          ctx.fillStyle = isBase ? "rgba(245,158,11,.16)" : "rgba(56,189,248,.10)";
          ctx.strokeStyle = isBase ? "rgba(245,158,11,.45)" : "rgba(148,163,184,.20)";
        } else {
          ctx.fillStyle = pal.tileBg;
          ctx.strokeStyle = isBase ? pal.baseBd : pal.tileBd;
        }
        ctx.lineWidth = 1;
        ctx.beginPath(); ctx.roundRect(rx, ry, rw, rh, compact ? 2 : 7); ctx.fill(); ctx.stroke();
      }

      // Subtle nameplate tab bar indicator on non-compact preview
      if (!compact && tabMm > 0 && tabSide !== "none") {
        const tPx = Math.max(5, Math.min(9, tabMm * scaleY));
        ctx.fillStyle = isBase ? pal.tabBase : pal.tabNorm;
        if (tabSide === "bottom") {
          ctx.beginPath(); ctx.roundRect(rx + rw * 0.14, Math.min(zy + ch - tPx - 8, ry + rh + 1), rw * 0.72, tPx * 0.62, [0, 0, 3, 3]); ctx.fill();
        } else if (tabSide === "top") {
          ctx.beginPath(); ctx.roundRect(rx + rw * 0.14, Math.max(zy + 2, ry - tPx * 0.62 - 1), rw * 0.72, tPx * 0.62, [3, 3, 0, 0]); ctx.fill();
        } else if (tabSide === "right") {
          ctx.beginPath(); ctx.roundRect(Math.min(zx + cw - tPx - 2, rx + rw + 1), ry + rh * 0.14, tPx * 0.62, rh * 0.72, [0, 3, 3, 0]); ctx.fill();
        } else if (tabSide === "left") {
          ctx.beginPath(); ctx.roundRect(Math.max(zx + 2, rx - tPx * 0.62 - 1), ry + rh * 0.14, tPx * 0.62, rh * 0.72, [3, 0, 0, 3]); ctx.fill();
        }
      }

      // Centered elevated frosted exposure readout pill
      const tCur = CAL.times[i] || 2;
      const tVal = fmtExpo(tCur);
      if (compact) {
        const fNum = lo.cols >= 4 ? 8.5 : 10;
        const fExp = lo.cols >= 4 ? 12.5 : (lo.cols === 3 ? 14.5 : 16.5);
        const bw = Math.min(cw - 4, lo.cols >= 4 ? 54 : 68);
        const bh = Math.min(ch - 4, lo.cols >= 4 ? 32 : 38);
        const bx = zx + (cw - bw) * 0.5, by = zy + (ch - bh) * 0.5;
        ctx.fillStyle = "rgba(9,12,18,.84)";
        ctx.beginPath(); ctx.roundRect(bx, by, bw, bh, 4); ctx.fill();
        ctx.textAlign = "center"; ctx.textBaseline = "middle";
        ctx.fillStyle = isBase ? "#fbbf24" : "#94a3b8";
        ctx.font = `700 ${fNum}px system-ui, sans-serif`;
        ctx.fillText(isBase ? `#${i + 1} BASE` : `#${i + 1}`, zx + cw * 0.5, by + bh * 0.28);
        ctx.fillStyle = isBase ? "#fde68a" : "#ffffff";
        ctx.font = `700 ${fExp}px system-ui, sans-serif`;
        ctx.fillText(`${tVal}s`, zx + cw * 0.5, by + bh * 0.71);
      } else {
        const narrow = lo.cols >= 4;
        const bw = Math.min(cw - 12, narrow ? 82 : 96);
        const bh = Math.min(ch - 14, narrow ? 44 : 48);
        const bx = zx + (cw - bw) * 0.5, by = zy + (ch - bh) * 0.5 - 2;
        ctx.save();
        ctx.shadowColor = pal.pillShadow;
        ctx.shadowBlur = 10;
        ctx.shadowOffsetY = 3;
        ctx.fillStyle = pal.pillBg;
        ctx.beginPath(); ctx.roundRect(bx, by, bw, bh, 10); ctx.fill();
        ctx.restore();
        ctx.strokeStyle = isBase ? pal.pillBaseBd : pal.pillBd;
        ctx.lineWidth = isBase ? 1.25 : 1;
        ctx.beginPath(); ctx.roundRect(bx, by, bw, bh, 10); ctx.stroke();
        ctx.textAlign = "center"; ctx.textBaseline = "middle";
        ctx.fillStyle = zAcc;
        ctx.font = `600 ${narrow ? 10 : 10.5}px ${CAL_FONT}`;
        ctx.fillText(isBase ? `#${i + 1} · BASE` : `#${i + 1}`, zx + cw * 0.5, by + bh * 0.30);
        ctx.fillStyle = pal.ink;
        ctx.font = `600 ${narrow ? 15 : 16.5}px ${CAL_FONT}`;
        ctx.fillText(`${tCur.toFixed(2)} s`, zx + cw * 0.5, by + bh * 0.70);

        // Minimalist proportional exposure hairline bar at bottom of zone tile
        const barW = Math.max(16, cw - 22);
        const barX = zx + (cw - barW) * 0.5;
        const barY = zy + ch - 7;
        const frac = Math.max(0.12, Math.min(1, tCur / maxT));
        ctx.fillStyle = pal.barTrack;
        ctx.beginPath(); ctx.roundRect(barX, barY, barW, 2.5, 1.25); ctx.fill();
        ctx.fillStyle = isBase ? pal.baseAccent : pal.barNorm;
        ctx.beginPath(); ctx.roundRect(barX, barY, barW * frac, 2.5, 1.25); ctx.fill();
      }
    }
  }

  // Dedicated square high-clarity .goo thumbnail (290x290 & 116x116) — zero aspect distortion
  function renderCalibrationThumb(size) {
    const c = document.createElement("canvas");
    c.width = size; c.height = size;
    const ctx = c.getContext("2d");
    const tgt = calTarget();
    const lhUm = Math.round(parseDec($("callh").value) || 50);
    const uvPct = Math.max(30, Math.min(100, Math.round(parseDec($("caluv").value) || 100)));
    const botExpo = parseDec($("calbot").value) || 25;
    const step = Math.max(0.05, parseDec($("calstep").value) || 0.2);
    const ts = CAL.times.slice(0, CAL.n);
    const minT = ts.length ? Math.min(...ts) : 2.0;
    const maxT = ts.length ? Math.max(...ts) : 2.0;
    const prof = ($("calprof") && $("calprof").value) || "";

    // Render full detail at 290x290, then smoothly downscale if size < 290
    if (size < 290) {
      const hi = renderCalibrationThumb(290);
      ctx.imageSmoothingEnabled = true;
      ctx.imageSmoothingQuality = "high";
      ctx.drawImage(hi, 0, 0, size, size);
      return c;
    }

    const bg = ctx.createLinearGradient(0, 0, 0, 290);
    bg.addColorStop(0, "#0b0f17");
    bg.addColorStop(1, "#111827");
    ctx.fillStyle = bg;
    ctx.fillRect(0, 0, 290, 290);

    // Top header strip
    ctx.fillStyle = "#161f2e";
    ctx.fillRect(0, 0, 290, 44);
    ctx.fillStyle = "rgba(148,163,184,.18)";
    ctx.fillRect(0, 43, 290, 1);

    // Amber pill: e.g. "8X CAL"
    ctx.fillStyle = "#33240f";
    ctx.strokeStyle = "#b47418";
    ctx.lineWidth = 1.25;
    ctx.beginPath(); ctx.roundRect(10, 9, 68, 26, 6); ctx.fill(); ctx.stroke();
    ctx.fillStyle = "#fbbf24";
    ctx.font = "700 13px system-ui, sans-serif";
    ctx.textAlign = "center"; ctx.textBaseline = "middle";
    ctx.fillText(`${CAL.n}X CAL`, 44, 22.5);

    // Top-right specs: layer height, UV%, optional resin profile
    ctx.textAlign = "right";
    if (prof) {
      ctx.fillStyle = "#f1f5f9";
      ctx.font = "700 12.5px system-ui, sans-serif";
      ctx.fillText(prof.slice(0, 22), 280, 16);
      ctx.fillStyle = "#94a3b8";
      ctx.font = "600 11.5px system-ui, sans-serif";
      ctx.fillText(`${lhUm} µm · UV ${uvPct}%`, 280, 32);
    } else {
      ctx.fillStyle = "#f1f5f9";
      ctx.font = "700 13.5px system-ui, sans-serif";
      ctx.fillText(`${lhUm} µm · UV ${uvPct}%`, 280, 22.5);
    }

    // Center: true-aspect-ratio build plate (never squashed!)
    const availW = 270, availH = 192;
    const aspect = tgt.mmW / Math.max(1, tgt.mmH);
    let pw = availW, ph = pw / aspect;
    if (ph > availH) { ph = availH; pw = ph * aspect; }
    const px = Math.round((290 - pw) * 0.5);
    const py = Math.round(44 + (208 - ph) * 0.5);
    calDrawPlateGrid(ctx, px, py, Math.round(pw), Math.round(ph), {compact: true});

    // Bottom footer strip
    ctx.fillStyle = "#161f2e";
    ctx.fillRect(0, 252, 290, 38);
    ctx.fillStyle = "rgba(148,163,184,.18)";
    ctx.fillRect(0, 252, 290, 1);
    ctx.textAlign = "center"; ctx.textBaseline = "middle";
    const rangeStr = Math.abs(maxT - minT) < 0.005
      ? `${fmtExpo(minT)} s`
      : `${fmtExpo(minT)}–${fmtExpo(maxT)} s (Δ${fmtExpo(step)}s)`;
    ctx.fillStyle = "#e2e8f0";
    ctx.font = "600 12.5px system-ui, sans-serif";
    ctx.fillText(`${rangeStr} · Bot ${fmtExpo(botExpo)}s`, 145, 271.5);
    return c;
  }

  function calDrawPreviews() {
    const cv = $("calcv"), ctx = cv.getContext("2d");
    const W = 660, H = 370, DPR = 2;
    if (cv.width !== W * DPR || cv.height !== H * DPR) {
      cv.width = W * DPR; cv.height = H * DPR;
    }
    ctx.setTransform(DPR, 0, 0, DPR, 0, 0);
    const tgt = calTarget(), pal = calStudioPalette();
    ctx.clearRect(0, 0, W, H);
    const sbg = ctx.createLinearGradient(0, 0, 0, H);
    sbg.addColorStop(0, pal.stageTop);
    sbg.addColorStop(1, pal.stageBot);
    ctx.fillStyle = sbg; ctx.fillRect(0, 0, W, H);

    // Top orientation caption
    ctx.textAlign = "center"; ctx.textBaseline = "middle";
    ctx.fillStyle = pal.muted;
    ctx.font = `600 10px ${CAL_FONT}`;
    ctx.fillText("BACK OF PLATE (Z COLUMN)", W * 0.5, 13);

    // True build-plate aspect ratio centered inside canvas
    const topPad = 24, botPad = 30, sidePad = 18;
    const availW = W - sidePad * 2, availH = H - topPad - botPad;
    const aspect = tgt.mmW / Math.max(1, tgt.mmH);
    let pw = availW, ph = pw / aspect;
    if (ph > availH) { ph = availH; pw = ph * aspect; }
    const px = Math.round((W - pw) * 0.5), py = Math.round(topPad + (availH - ph) * 0.5);
    calDrawPlateGrid(ctx, px, py, Math.round(pw), Math.round(ph), {compact: false, pal});

    // Bottom orientation caption
    const legY = H - 14;
    ctx.textAlign = "center"; ctx.textBaseline = "middle";
    ctx.fillStyle = pal.ink2;
    ctx.font = `600 10px ${CAL_FONT}`;
    ctx.fillText("▲ FRONT OF PRINTER (TOUCHSCREEN) ▲", W * 0.5, legY);

    // Side Nameplate Tab top-down preview canvas (HiDPI 2x, studio CAD aesthetic)
    const lcv = $("callblcv"), lctx = lcv.getContext("2d");
    const LW = 660, LH = 210;
    if (lcv.width !== LW * DPR || lcv.height !== LH * DPR) {
      lcv.width = LW * DPR; lcv.height = LH * DPR;
    }
    lctx.setTransform(DPR, 0, 0, DPR, 0, 0);
    lctx.clearRect(0, 0, LW, LH);
    const lbg = lctx.createLinearGradient(0, 0, 0, LH);
    lbg.addColorStop(0, pal.stageTop);
    lbg.addColorStop(1, pal.stageBot);
    lctx.fillStyle = lbg; lctx.fillRect(0, 0, LW, LH);

    // Subtle technical dot-grid backdrop
    lctx.save();
    lctx.fillStyle = pal.dotGrid;
    for (let gy = 14; gy < LH; gy += 18) {
      for (let gx = 14; gx < LW; gx += 18) lctx.fillRect(gx, gy, 1.1, 1.1);
    }
    lctx.restore();

    if (!CAL.mod || !CAL.mod.l0) {
      const tabOn = !$("callblon") || $("callblon").checked;
      lctx.fillStyle = pal.emptyBg;
      lctx.strokeStyle = pal.emptyBd;
      lctx.setLineDash([5, 4]);
      lctx.lineWidth = 1.1;
      lctx.beginPath(); lctx.roundRect(20, 20, LW - 40, LH - 40, 12); lctx.fill(); lctx.stroke();
      lctx.setLineDash([]);
      lctx.fillStyle = pal.muted; lctx.font = `500 13px ${CAL_FONT}`; lctx.textAlign = "center"; lctx.textBaseline = "middle";
      lctx.fillText(tabOn ? "Load an .stl or .goo calibration model to preview the attached Side Nameplate Tab" : "Side Nameplate Tab generation is OFF", LW / 2, LH / 2);
      $("callblinfo").textContent = tabOn ? "No model" : "OFF";
      return;
    }

    const isLight = pal.isLight;
    const {tw, th, side, tabMm, tabPxX, tabPxY} = CAL.mod.l0;
    const pxX = tgt.mmW / tgt.lcdW, pxY = tgt.mmH / tgt.lcdH;
    const modWMm = tw * pxX, modHMm = th * pxY;
    const tabWMm = tabPxX * pxX, tabHMm = tabPxY * pxY;
    const fullWMm = modWMm + tabWMm, fullHMm = modHMm + tabHMm;

    // Leave clean margins for dimension callouts & corner caption
    const padX = 76, padTop = 26, padBot = 30;
    const scaleMm = Math.min((LW - padX * 2) / Math.max(1, fullWMm), (LH - padTop - padBot) / Math.max(1, fullHMm));
    const dw = Math.max(1, Math.round(fullWMm * scaleMm));
    const dh = Math.max(1, Math.round(fullHMm * scaleMm));
    const ox = Math.round((LW - dw) * 0.5);
    const oy = Math.round(padTop + ((LH - padTop - padBot) - dh) * 0.5);

    const mwPx = Math.max(1, Math.round(modWMm * scaleMm));
    const mhPx = Math.max(1, Math.round(modHMm * scaleMm));
    const modDrawX = side === "left" ? ox + (dw - mwPx) : ox;
    const modDrawY = side === "bottom" ? oy + (dh - mhPx) : oy;

    // Top-left subtle orientation tag
    lctx.save();
    lctx.fillStyle = pal.muted;
    lctx.font = `600 9.5px ${CAL_FONT}`;
    lctx.textAlign = "left"; lctx.textBaseline = "top";
    lctx.fillText("TOP-DOWN · ZONE #1", 12, 9);
    lctx.restore();

    // 1) Draw Side Nameplate Tab (machined resin plate, subtle specular top rim, crisp embossed text)
    let tabRect = null;
    if (tabMm > 0 && side !== "none") {
      const {seam0, seam1, seamLen} = CAL.mod.l0;
      const rPx = Math.max(4, Math.min(12, Math.round(2.0 * scaleMm)));
      let rx, ry, rw, rh, rad;
      if (side === "right") {
        rx = ox + mwPx - 1;
        ry = oy + Math.round((th - 1 - seam1) * pxY * scaleMm);
        rw = Math.max(14, dw - mwPx + 1);
        rh = Math.max(14, Math.round(seamLen * pxY * scaleMm));
        rad = [0, rPx, rPx, 0];
      } else if (side === "left") {
        rx = ox;
        ry = oy + Math.round((th - 1 - seam1) * pxY * scaleMm);
        rw = Math.max(14, dw - mwPx + 1);
        rh = Math.max(14, Math.round(seamLen * pxY * scaleMm));
        rad = [rPx, 0, 0, rPx];
      } else if (side === "top") {
        rx = ox + Math.round(seam0 * pxX * scaleMm);
        ry = oy + mhPx - 1;
        rw = Math.max(14, Math.round(seamLen * pxX * scaleMm));
        rh = Math.max(14, dh - mhPx + 1);
        rad = [0, 0, rPx, rPx];
      } else {
        rx = ox + Math.round(seam0 * pxX * scaleMm);
        ry = oy;
        rw = Math.max(14, Math.round(seamLen * pxX * scaleMm));
        rh = Math.max(14, dh - mhPx + 1);
        rad = [rPx, rPx, 0, 0];
      }
      tabRect = {rx, ry, rw, rh};

      // Soft studio shadow + solid machined aluminum/resin gradient
      lctx.save();
      lctx.shadowColor = isLight ? "rgba(15,23,42,.12)" : "rgba(0,0,0,.48)";
      lctx.shadowBlur = 12;
      lctx.shadowOffsetY = 3;
      const tg = lctx.createLinearGradient(rx, ry, rx, ry + rh);
      tg.addColorStop(0, pal.npTop);
      tg.addColorStop(1, pal.npBot);
      lctx.fillStyle = tg;
      lctx.beginPath(); lctx.roundRect(rx, ry, rw, rh, rad); lctx.fill();
      lctx.restore();

      // Composite raised embossed text via offscreen canvas clipped inside the rounded tab
      const {l1, l2} = calTabInfo(0);
      const isVert = side === "right" || side === "left";
      const tabW = isVert ? tabPxX : seamLen, tabH = isVert ? seamLen : tabPxY;
      const mask = makeTabTextMask(tabW, tabH, tabW * pxX, tabH * pxY, isVert, l1, l2);
      const txtRgb = pal.npTxtRgb;
      if (!_tabPrevCanvas) _tabPrevCanvas = document.createElement("canvas");
      const tc = _tabPrevCanvas;
      const tScale = Math.min(1, Math.max(rw * DPR / Math.max(1, tabW), rh * DPR / Math.max(1, tabH)) * 1.5);
      const tcw = Math.max(1, Math.round(tabW * tScale)), tch = Math.max(1, Math.round(tabH * tScale));
      tc.width = tcw; tc.height = tch;
      const tcx = tc.getContext("2d");
      const tImg = tcx.createImageData(tcw, tch);
      const td = tImg.data;
      for (let y = 0; y < tch; y++) {
        const sy = (tabH - 1 - Math.min(tabH - 1, Math.floor(y * tabH / tch))) * tabW;
        for (let x = 0; x < tcw; x++) {
          const sx = Math.min(tabW - 1, Math.floor(x * tabW / tcw));
          if (mask[sy + sx]) {
            const k = (y * tcw + x) * 4;
            td[k] = txtRgb[0]; td[k + 1] = txtRgb[1]; td[k + 2] = txtRgb[2]; td[k + 3] = 255;
          }
        }
      }
      tcx.putImageData(tImg, 0, 0);

      lctx.save();
      lctx.beginPath(); lctx.roundRect(rx, ry, rw, rh, rad); lctx.clip();
      // Subtle top inner specular bevel inside tab
      lctx.strokeStyle = pal.npSpec;
      lctx.lineWidth = 1;
      lctx.beginPath(); lctx.moveTo(rx + 4, ry + 0.8); lctx.lineTo(rx + rw - 4, ry + 0.8); lctx.stroke();
      lctx.imageSmoothingEnabled = true;
      lctx.imageSmoothingQuality = "high";
      // Delicate physical emboss shadow beneath raised +0.80mm text
      lctx.shadowColor = pal.npTxtShadow;
      lctx.shadowBlur = 1.2;
      lctx.shadowOffsetX = 0;
      lctx.shadowOffsetY = 0.8;
      lctx.drawImage(tc, rx, ry, rw, rh);
      lctx.restore();

      // Clean anodized hairline border + subtle fusion seam
      lctx.save();
      lctx.strokeStyle = pal.npBd;
      lctx.lineWidth = 1.1;
      lctx.beginPath(); lctx.roundRect(rx, ry, rw, rh, rad); lctx.stroke();
      lctx.strokeStyle = pal.npSeam;
      lctx.setLineDash([3, 3]);
      lctx.lineWidth = 1;
      lctx.beginPath();
      if (side === "bottom") { lctx.moveTo(rx + 2, ry + rh); lctx.lineTo(rx + rw - 2, ry + rh); }
      else if (side === "top") { lctx.moveTo(rx + 2, ry); lctx.lineTo(rx + rw - 2, ry); }
      else if (side === "right") { lctx.moveTo(rx, ry + 2); lctx.lineTo(rx, ry + rh - 2); }
      else { lctx.moveTo(rx + rw, ry + 2); lctx.lineTo(rx + rw, ry + rh - 2); }
      lctx.stroke();
      lctx.restore();

      const em = CAL.mod.l0.edgeMm || 0.75;
      $("callblinfo").textContent = `${tabMm} mm ${side} tab · wall ${em.toFixed(2)} mm + 0.80 mm text`;
    } else {
      $("callblinfo").textContent = "Side nameplate tab OFF (0 mm)";
    }

    // 2) Draw shaded 3D top-down model relief with transparent background & smooth anti-aliasing
    const relCanvas = calBuildModelRelief(pal);
    if (relCanvas) {
      lctx.save();
      lctx.shadowColor = isLight ? "rgba(15,23,42,.15)" : "rgba(0,0,0,.50)";
      lctx.shadowBlur = 12;
      lctx.shadowOffsetY = 3;
      lctx.imageSmoothingEnabled = true;
      lctx.imageSmoothingQuality = "high";
      lctx.drawImage(relCanvas, modDrawX, modDrawY, mwPx, mhPx);
      lctx.restore();
    }

    // 3) Clean CAD dimension callouts (model W × H + tab width)
    const dimCol = pal.dimCol;
    const dimGap = 10;
    if (side === "top") {
      calDrawDim(lctx, modDrawX, modDrawY - dimGap, modDrawX + mwPx, modDrawY - dimGap, `${modWMm.toFixed(1)} mm`, dimCol, "top");
    } else {
      calDrawDim(lctx, modDrawX, modDrawY + mhPx + dimGap, modDrawX + mwPx, modDrawY + mhPx + dimGap, `${modWMm.toFixed(1)} mm`, dimCol, "bottom");
    }
    if (side === "left") {
      calDrawDim(lctx, modDrawX + mwPx + dimGap, modDrawY, modDrawX + mwPx + dimGap, modDrawY + mhPx, `${modHMm.toFixed(1)} mm`, dimCol, "right");
    } else {
      calDrawDim(lctx, modDrawX - dimGap, modDrawY, modDrawX - dimGap, modDrawY + mhPx, `${modHMm.toFixed(1)} mm`, dimCol, "left");
    }
    if (tabRect) {
      const {rx, ry, rw, rh} = tabRect;
      if (side === "bottom" || side === "top") {
        calDrawDim(lctx, rx + rw + dimGap, ry, rx + rw + dimGap, ry + rh, `${tabMm} mm`, pal.dimAccent, "right");
      } else {
        calDrawDim(lctx, rx, ry - dimGap, rx + rw, ry - dimGap, `${tabMm} mm`, pal.dimAccent, "top");
      }
    }
  }

  // ---------- Elegoo .goo V3.0 RLE Encoder ----------
  function gooEmitRun(out, isWhite, len) {
    const tag = isWhite ? 0xc0 : 0x00;
    while (len > 0) {
      const n = Math.min(len, 0x0fffffff);
      if (n <= 15) {
        out.push(tag | n);
      } else if (n <= 4095) {
        out.push(tag | 0x10 | (n & 0x0f), (n >> 4) & 0xff);
      } else if (n <= 1048575) {
        out.push(tag | 0x20 | (n & 0x0f), (n >> 12) & 0xff, (n >> 4) & 0xff);
      } else {
        out.push(tag | 0x30 | (n & 0x0f), (n >> 20) & 0xff, (n >> 12) & 0xff, (n >> 4) & 0xff);
      }
      len -= n;
    }
  }

  function makeRGB565Thumb(srcCanvas, w, h) {
    const c = document.createElement("canvas"); c.width = w; c.height = h;
    const x = c.getContext("2d"); x.drawImage(srcCanvas, 0, 0, w, h);
    const d = x.getImageData(0, 0, w, h).data;
    const out = new Uint8Array(w * h * 2);
    for (let i = 0, j = 0; i < d.length; i += 4, j += 2) {
      const v = ((d[i] & 0xf8) << 8) | ((d[i + 1] & 0xfc) << 3) | (d[i + 2] >> 3);
      out[j] = (v >> 8) & 0xff; out[j + 1] = v & 0xff;
    }
    return out;
  }

  function writeStr(u8, off, maxLen, s) {
    for (let i = 0; i < Math.min(maxLen - 1, s.length); i++) u8[off + i] = s.charCodeAt(i) & 0x7f;
  }

  // Shared Elegoo .goo V3.0 builders (used by Exposure, EFC, Leveling Puck, Anti-Warp)
  const GOO_V3_HDR_SZ = 0x2fb95;
  const GOO_V3_EOF = new Uint8Array([0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x44, 0x4c, 0x50, 0x00]);

  function buildGooV3Header(o) {
    const hdr = new Uint8Array(GOO_V3_HDR_SZ), hdv = new DataView(hdr.buffer);
    writeStr(hdr, 0, 5, "V3.0");
    hdr.set([0x07, 0x00, 0x00, 0x00, 0x44, 0x4c, 0x50, 0x00], 4);
    writeStr(hdr, 0x0c, 32, o.software);
    writeStr(hdr, 0x2c, 24, o.version);
    writeStr(hdr, 0x44, 24, new Date().toISOString().slice(0, 23));
    const gooMachine = /^m5u_/i.test(o.tgt.tid) ? "Elegoo Mars 5 Ultra" : /^s4u16k_/i.test(o.tgt.tid) ? "Elegoo Saturn 4 Ultra 16K" : "Elegoo Saturn 4 Ultra";
    writeStr(hdr, 0x5c, 32, gooMachine);
    writeStr(hdr, 0x7c, 32, gooMachine);
    writeStr(hdr, 0x9c, 32, o.profile);
    hdv.setUint16(0xbc, 0, false); hdv.setUint16(0xbe, 0, false); hdv.setUint16(0xc0, 0, false);
    hdr.set(makeRGB565Thumb(o.thumb116, 116, 116), 0xc2);
    hdr[0x69e2] = 0x0d; hdr[0x69e3] = 0x0a;
    hdr.set(makeRGB565Thumb(o.thumb290 || o.thumb116, 290, 290), 0x69e4);
    hdr[0x2faec] = 0x0d; hdr[0x2faed] = 0x0a;
    hdv.setUint32(0x2faee, o.totalLayers, false);
    hdv.setUint16(0x2faf2, o.lcdW, false); hdv.setUint16(0x2faf4, o.lcdH, false);
    hdr[0x2faf6] = 0; hdr[0x2faf7] = 1;
    hdv.setFloat32(0x2faf8, o.mmW, false); hdv.setFloat32(0x2fafc, o.mmH, false); hdv.setFloat32(0x2fb00, o.zMax, false);
    hdv.setFloat32(0x2fb04, o.lhMm, false);
    hdv.setFloat32(0x2fb08, o.normExpo, false);
    hdr[0x2fb0c] = 1;
    hdv.setFloat32(0x2fb19, o.botWaitS, false);
    hdv.setFloat32(0x2fb25, o.waitS, false);
    hdv.setFloat32(0x2fb29, o.botExpo, false);
    hdv.setUint32(0x2fb2d, o.botN, false);
    hdv.setUint16(0x2fb71, o.botPwm ?? o.pwm, false); hdv.setUint16(0x2fb73, o.pwm, false);
    hdv.setUint32(0x2fb76, o.estSec, false);
    writeStr(hdr, 0x2fb86, 8, "USD");
    hdv.setUint32(0x2fb8e, GOO_V3_HDR_SZ, false);
    hdr[0x2fb92] = 1;
    hdv.setUint16(0x2fb93, o.transN, false);
    return hdr;
  }

  function gooFinalizeRle(rle) {
    let sum = 0;
    for (let i = 0; i < rle.length; i++) sum = (sum + rle[i]) & 0xff;
    return {rle: new Uint8Array(rle), chk: (~sum) & 0xff};
  }

  function gooLayerExpo(layerIdx, botN, transN, botExpo, normExpo) {
    if (layerIdx < botN) return botExpo;
    if (transN > 0 && layerIdx < botN + transN) return botExpo - (botExpo - normExpo) * ((layerIdx - botN + 1) / (transN + 1));
    return normExpo;
  }

  // Match rp_layer_uv: round the transition cap in percent before converting to 8-bit PWM.
  function gooLayerUV(layerIdx, botN, transN, bottom, normal) {
    const pct = Math.round(gooLayerExpo(layerIdx, botN, transN, bottom, normal));
    return Math.round(pct * 255 / 100);
  }

  function buildGooLayerRec(zMm, expoS, waitS, pwm, rleBytes, chk) {
    const dataSize = 1 + rleBytes.length + 1;
    const rec = new Uint8Array(70 + dataSize + 2), rdv = new DataView(rec.buffer);
    rdv.setFloat32(6, zMm, false);
    rdv.setFloat32(10, expoS, false);
    rdv.setFloat32(26, waitS, false);
    rdv.setUint16(62, pwm, false);
    rec[64] = 0x0d; rec[65] = 0x0a;
    rdv.setUint32(66, dataSize, false);
    rec[70] = 0x55;
    rec.set(rleBytes, 71);
    rec[71 + rleBytes.length] = chk;
    rec[72 + rleBytes.length] = 0x0d; rec[73 + rleBytes.length] = 0x0a;
    return rec;
  }

  async function buildCalibrationGOO(onProg) {
    const tgt = calTarget();
    const {lcdW, lcdH, mmW, mmH, zMax} = tgt;
    const pxX = mmW / lcdW, pxY = mmH / lcdH;
    const lhUm = Math.round(parseDec($("callh").value) || 50), lhMm = lhUm / 1000;
    const botExpo = parseDec($("calbot").value) || 25;
    const botRaw = parseDec($("calbotn").value);
    const trnRaw = parseDec($("caltrn").value);
    const botN = isFinite(botRaw) ? Math.max(1, Math.min(20, Math.round(botRaw))) : 4;
    const transN = isFinite(trnRaw) ? Math.max(0, Math.min(30, Math.round(trnRaw))) : 6;
    const waitS = Math.max(0, parseDec($("calwait").value) || 2.0);
    const uvPct = Math.max(30, Math.min(100, Math.round(parseDec($("caluv").value) || 100)));
    const pwm = Math.round(uvPct * 255 / 100);
    const maxExpo = Math.max(...CAL.times);
    const {tw, th, side, tabMm, tabPxX, tabPxY, modOx, modOy, ovlX, ovlY, edgeMax, seam0, seam1, seamLen, edgeMm} = CAL.mod.l0;
    const fullW = tw + tabPxX, fullH = th + tabPxY;
    const tabBaseN = tabMm > 0 ? Math.max(botN + transN, Math.ceil((edgeMm || 0.75) / lhMm)) : 0;
    const tabTextN = tabMm > 0 ? Math.max(2, Math.ceil(0.80 / lhMm)) : 0;
    const rX = Math.min(tabPxX || seamLen * 0.4, Math.max(2, Math.round(2.0 / pxX)));
    const rY = Math.min(tabPxY || seamLen * 0.4, Math.max(2, Math.round(2.0 / pxY)));
    const modelLayers = CAL.mod.kind === "stl" ? Math.max(1, Math.ceil(CAL.mod.hMm / lhMm)) : CAL.mod.goo.layers.length;
    const totalLayers = Math.max(modelLayers, tabBaseN + tabTextN);
    const lo = LAYOUTS[CAL.n];
    const zwPx = Math.floor(lcdW / lo.cols), zhPx = Math.floor(lcdH / lo.rows);

    // Tile placements on full LCD (centered including side nameplate tab)
    const tiles = [];
    const isVert = side === "right" || side === "left";
    const tabW = isVert ? tabPxX : seamLen, tabH = isVert ? seamLen : tabPxY;
    for (let i = 0; i < CAL.n; i++) {
      const col = i % lo.cols, row = Math.floor(i / lo.cols);
      const ox = col * zwPx + ((zwPx - fullW) >> 1);
      const oy = row * zhPx + ((zhPx - fullH) >> 1);
      const {l1, l2} = calTabInfo(i);
      const tmask = (tabMm > 0 && side !== "none") ? makeTabTextMask(tabW, tabH, tabW * pxX, tabH * pxY, isVert, l1, l2) : null;
      tiles.push({i, col, row, ox, oy, tmask});
    }

    // Build V3.0 file header (0x2FB95 bytes)
    let swInfo = "CFW Calibration Studio", swVer = "1.49";
    if (CAL.n > 1) {
      const fmtT = v => { const c = Math.max(0.1, Math.min(999.9, +v || 0.1)); return c >= 100 ? c.toFixed(1) : c.toFixed(2); };
      const ts = calMxTimes(CAL.n, CAL.times), nz = ts.length;
      swInfo = `CFWMX${nz} ${ts.slice(0, 4).map(fmtT).join(" ")}`;
      swVer = nz > 4 ? ts.slice(4, nz).map(fmtT).join(" ") : "1.49";
    }
    const hdr = buildGooV3Header({
      tgt, software: swInfo, version: swVer, profile: $("calprof").value || "Calibration",
      thumb116: renderCalibrationThumb(116), thumb290: renderCalibrationThumb(290),
      totalLayers, lcdW, lcdH, mmW, mmH, zMax, lhMm,
      normExpo: maxExpo, botExpo, botN, transN, botWaitS: waitS, waitS, pwm,
      estSec: Math.round(totalLayers * (maxExpo + waitS + 4))
    });

    const parts = [hdr];
    const baseTile = new Uint8Array(tw * th);
    const rowPix = new Uint8Array(lcdW);

    for (let L = 0; L < totalLayers; L++) {
      if (L % 4 === 0) {
        onProg(L / totalLayers, `Slicing & encoding layer ${L + 1} / ${totalLayers}…`);
        await new Promise(r => setTimeout(r, 0));
      }
      if (L < modelLayers) {
        if (CAL.mod.kind === "stl") sliceSTLLayer(CAL.mod.stl, (L + 0.5) * lhMm, tw, th, pxX, pxY, CAL.rot90, baseTile);
        else decodeGOOCrop(CAL.mod.goo, L, tw, th, CAL.rot90, baseTile);
      } else {
        baseTile.fill(0);
      }

      const tabMode = (tabMm > 0 && side !== "none") ? (L < tabBaseN ? 1 : (L < tabBaseN + tabTextN ? 2 : 0)) : 0;

      // Stream full LCD frame row-by-row into Elegoo .goo RLE
      const rle = [];
      let curCol = 0, curRun = 0;
      for (let y = 0; y < lcdH; y++) {
        let any = false;
        for (let t = 0; t < tiles.length; t++) if (y >= tiles[t].oy && y < tiles[t].oy + fullH) { any = true; break; }
        if (!any) {
          if (curCol === 0) curRun += lcdW;
          else { gooEmitRun(rle, true, curRun); curCol = 0; curRun = lcdW; }
          continue;
        }
        rowPix.fill(0);
        for (let t = 0; t < tiles.length; t++) {
          const ti = tiles[t];
          const ly = y - ti.oy;
          if (ly < 0 || ly >= fullH) continue;
          // 1) Model pixels
          if (ly >= modOy && ly < modOy + th) {
            const sOff = (ly - modOy) * tw;
            const x0 = Math.max(0, ti.ox + modOx), x1 = Math.min(lcdW, ti.ox + modOx + tw);
            for (let x = x0; x < x1; x++) if (baseTile[sOff + (x - ti.ox - modOx)]) rowPix[x] = 1;
          }
          // 2) Side nameplate tab (rounded outer corners R=2mm, 0.1mm fusion into Layer 0 edgeMax)
          if (tabMode === 1) {
            if (side === "bottom" && ly >= modOy + edgeMax - ovlY && ly < fullH) {
              const x0 = Math.max(0, ti.ox + modOx + seam0), x1 = Math.min(lcdW, ti.ox + modOx + seam1 + 1);
              for (let x = x0; x < x1; x++) if (tabInRounded(x - ti.ox, ly, tw, th, side, tabPxX, tabPxY, modOx, modOy, seam0, seam1, rX, rY)) rowPix[x] = 1;
            } else if (side === "top" && ly >= 0 && ly <= modOy + edgeMax + ovlY) {
              const x0 = Math.max(0, ti.ox + modOx + seam0), x1 = Math.min(lcdW, ti.ox + modOx + seam1 + 1);
              for (let x = x0; x < x1; x++) if (tabInRounded(x - ti.ox, ly, tw, th, side, tabPxX, tabPxY, modOx, modOy, seam0, seam1, rX, rY)) rowPix[x] = 1;
            } else if (side === "right" && ly >= modOy + seam0 && ly <= modOy + seam1) {
              const x0 = Math.max(0, ti.ox + modOx + edgeMax - ovlX), x1 = Math.min(lcdW, ti.ox + fullW);
              for (let x = x0; x < x1; x++) if (tabInRounded(x - ti.ox, ly, tw, th, side, tabPxX, tabPxY, modOx, modOy, seam0, seam1, rX, rY)) rowPix[x] = 1;
            } else if (side === "left" && ly >= modOy + seam0 && ly <= modOy + seam1) {
              const x0 = Math.max(0, ti.ox), x1 = Math.min(lcdW, ti.ox + modOx + edgeMax + ovlX + 1);
              for (let x = x0; x < x1; x++) if (tabInRounded(x - ti.ox, ly, tw, th, side, tabPxX, tabPxY, modOx, modOy, seam0, seam1, rX, rY)) rowPix[x] = 1;
            }
          } else if (tabMode === 2 && ti.tmask) {
            if (side === "bottom" && ly >= modOy + th && ly < fullH) {
              const mOff = (ly - (modOy + th)) * tabW;
              const x0 = Math.max(0, ti.ox + modOx + seam0), x1 = Math.min(lcdW, ti.ox + modOx + seam1 + 1);
              for (let x = x0; x < x1; x++) if (ti.tmask[mOff + (x - ti.ox - modOx - seam0)]) rowPix[x] = 1;
            } else if (side === "top" && ly >= 0 && ly < modOy) {
              const mOff = ly * tabW;
              const x0 = Math.max(0, ti.ox + modOx + seam0), x1 = Math.min(lcdW, ti.ox + modOx + seam1 + 1);
              for (let x = x0; x < x1; x++) if (ti.tmask[mOff + (x - ti.ox - modOx - seam0)]) rowPix[x] = 1;
            } else if (side === "right" && ly >= modOy + seam0 && ly <= modOy + seam1) {
              const mOff = (ly - (modOy + seam0)) * tabW;
              const x0 = Math.max(0, ti.ox + modOx + tw), x1 = Math.min(lcdW, ti.ox + fullW);
              for (let x = x0; x < x1; x++) if (ti.tmask[mOff + (x - ti.ox - modOx - tw)]) rowPix[x] = 1;
            } else if (side === "left" && ly >= modOy + seam0 && ly <= modOy + seam1) {
              const mOff = (ly - (modOy + seam0)) * tabW;
              const x0 = Math.max(0, ti.ox), x1 = Math.min(lcdW, ti.ox + modOx);
              for (let x = x0; x < x1; x++) if (ti.tmask[mOff + (x - ti.ox)]) rowPix[x] = 1;
            }
          }
        }
        for (let x = 0; x < lcdW; x++) {
          const v = rowPix[x];
          if (v === curCol) { curRun++; }
          else {
            if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun);
            curCol = v; curRun = 1;
          }
        }
      }
      if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun);

      const enc = gooFinalizeRle(rle);
      parts.push(buildGooLayerRec((L + 1) * lhMm, gooLayerExpo(L, botN, transN, botExpo, maxExpo), waitS, pwm, enc.rle, enc.chk));
    }
    // End-of-file trailer (Elegoo .goo V3.0 exact 11-byte magic)
    parts.push(GOO_V3_EOF);
    return new Blob(parts, {type: "application/octet-stream"});
  }

  // ---------- Upload & Arm ----------
  async function calUploadBlob(blob, fileName, onProg) {
    const file = new File([blob], fileName, {type: "application/octet-stream"});
    const CHUNK = 1024 * 1024;
    onProg(0.05, `Computing MD5 (${(file.size / 1048576).toFixed(2)} MB)…`);
    const m = MD5();
    for (let o = 0; o < file.size; o += CHUNK) {
      m.update(new Uint8Array(await file.slice(o, o + CHUNK).arrayBuffer()));
    }
    const hash = m.hex(), uid = hex32();
    for (let off = 0; off < file.size; off += CHUNK) {
      const sl = file.slice(off, off + CHUNK);
      const fd = new FormData();
      fd.append("S-File-MD5", hash); fd.append("Check", "1"); fd.append("Offset", String(off));
      fd.append("Uuid", uid); fd.append("TotalSize", String(file.size));
      fd.append("File", sl, fileName);
      const r = await fetch("/uploadFile/upload", {method: "POST", body: fd});
      if (!r.ok) throw new Error(`Upload failed (HTTP ${r.status})`);
      onProg(Math.min(0.92, (off + sl.size) / file.size * 0.92), `Uploading ${fileName} (${Math.round(Math.min(100, (off + sl.size) / file.size * 100))}%)…`);
    }
    for (let i = 0; i < 20; i++) {
      if ((await listDir(LOCAL.dir)).some(f => f.name === fileName && f.size === file.size)) break;
      await new Promise(r => setTimeout(r, 300));
    }
  }

  async function calRun(andPrint) {
    if (!CAL.mod || CAL.busy) return;
    if (andPrint && !AUTH.tok) { loginAsk(); return toast("Log in first to start Multi Exposure print", true); }
    if (andPrint && curStatus() !== 0) return toast("Printer is not idle", true);
    CAL.busy = true;
    $("calprint").disabled = $("calup").disabled = true;
    $("calprog").hidden = false;
    $("calpill").textContent = "Working…";
    const setP = (f, txt) => { $("calprogtxt").textContent = txt; $("calprogbar").style.width = Math.round(f * 100) + "%"; };
    let armedHere = false;
    try {
      let existing = new Set();
      try { existing = new Set((await listDir(LOCAL.dir)).map(f => f.name.toLowerCase())); } catch (_) {}
      const fileName = calBuildFilename(existing);
      calComputeL0();
      const blob = await buildCalibrationGOO(setP);
      await calUploadBlob(blob, fileName, setP);
      if (andPrint) {
        setP(0.95, "Arming Multi Exposure zones on printer…");
        await cmd("expo off");
        if (CAL.n === 1) {
          await cmd("mx off");
        } else {
          const t = calMxTimes(CAL.n, CAL.times);
          const op = t.length === 4 ? "set" : `set${t.length}`;
          await cmd(`mx ${op} ${t.map(v => v.toFixed(3)).join(" ")} 0 0`);
          await cmd("mx from 1");
          await cmd("mx on");
          armedHere = true;
        }
        setP(0.97, "Waiting for printer to finish transfer…");
        let started = false, lastErr = null;
        for (let attempt = 0; attempt < 6; attempt++) {
          await new Promise(r => setTimeout(r, attempt === 0 ? 2000 : 1500));
          setP(0.98, attempt === 0 ? "Starting calibration print…" : `Waiting for printer ready (${attempt + 1}/6)…`);
          try {
            await sdcpAck(128, {Filename: "/local/" + fileName, StartLayer: 0});
            started = true;
            break;
          } catch (e1) {
            lastErr = e1;
          }
        }
        if (!started) throw lastErr || new Error("the printer refused to start");
        toast(`Calibration print started: ${fileName}`);
      } else {
        toast(`Uploaded ${fileName}` + (CAL.n > 1 ? ` (${CAL.n}X zones embedded — auto-arms on print)` : ""));
      }
      setP(1, andPrint ? `Print started: ${fileName}` : `Saved: ${fileName}` + (CAL.n > 1 ? ` (${CAL.n}X zones auto-arm when printed).` : " uploaded."));
      $("calpill").textContent = andPrint ? "Printing" : "Ready";
    } catch (e) {
      if (armedHere) { try { await cmd("mx off"); } catch (_) {} }
      $("calprogtxt").textContent = "Error: " + e.message;
      $("calpill").textContent = "Error";
      toast("Calibration: " + e.message, true);
    } finally {
      CAL.busy = false;
      calCheckFit();
    }
  }

  // ---------- Load Model (.stl / .goo from disk or printer) ----------
  async function calLoadBuffer(name, buf) {
    $("calpill").textContent = "Parsing…";
    try {
      if (/\.stl$/i.test(name)) {
        const stl = parseSTL(buf);
        CAL.mod = {kind: "stl", name, wMm: stl.wMm, dMm: stl.dMm, hMm: stl.hMm, stl};
        $("callh").disabled = false;
        $("callhlock").hidden = true;
        $("calmodname").textContent = name;
        $("calmodinfo").textContent = `${stl.wMm.toFixed(1)} × ${stl.dMm.toFixed(1)} × ${stl.hMm.toFixed(1)} mm · ${stl.nTri.toLocaleString()} tris`;
      } else if (/\.(goo|ctb)$/i.test(name)) {
        const goo = /\.goo$/i.test(name) ? parseGOO(buf) : parseCTB(buf);
        CAL.mod = {kind: "goo", name, wMm: goo.wMm, dMm: goo.dMm, hMm: goo.hMm, goo};
        $("callh").value = Math.round(goo.layerH * 1000);
        $("callh").disabled = true;
        $("callhlock").textContent = `(.${(goo.fmt || "goo")})`;
        $("callhlock").hidden = false;
        if (goo.botExpo > 0) $("calbot").value = goo.botExpo.toFixed(1);
        if (goo.botLayers > 0) $("calbotn").value = goo.botLayers;
        if (goo.transLayers >= 0) $("caltrn").value = goo.transLayers;
        $("calmodname").textContent = name;
        $("calmodinfo").textContent = `${goo.wMm.toFixed(1)} × ${goo.dMm.toFixed(1)} × ${goo.hMm.toFixed(1)} mm · ${goo.layers.length} layers @ ${Math.round(goo.layerH * 1000)} µm`;
      } else {
        throw new Error("Unsupported file type (use .stl, .goo, or .ctb)");
      }
      calApplyProfile(true);
      calCheckFit();
      calComputeL0();
      calRecalcTimes();
      $("calpill").textContent = "Ready";
    } catch (e) {
      CAL.mod = null;
      $("calpill").textContent = "Error";
      toast("Load model: " + e.message, true);
      calCheckFit();
      calDrawPreviews();
    }
  }

  // ---------- Event Wiring ----------
  $("calfile").addEventListener("change", async e => {
    const f = e.target.files && e.target.files[0];
    if (!f) return;
    $("calpfile").value = "";
    await calLoadBuffer(f.name, await f.arrayBuffer());
    e.target.value = "";
  });

  $("calpfile").addEventListener("change", async e => {
    const name = e.target.value;
    if (!name) return;
    $("calpill").textContent = "Downloading…";
    try {
      const r = await helperGet(`/api/pfile?name=${encodeURIComponent(name)}`);
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      await calLoadBuffer(name, await r.arrayBuffer());
    } catch (err) {
      $("calpill").textContent = "Error";
      toast("Fetch printer .goo: " + err.message, true);
    }
  });

  $("calpref").addEventListener("click", calLoadPrinterFiles);
  $("calprof").addEventListener("change", () => {
    CAL.profUserPicked = true;
    if (!$("calprof").value && CAL.mod && CAL.mod.kind === "goo" && CAL.mod.goo) {
      if (CAL.mod.goo.botLayers > 0) $("calbotn").value = CAL.mod.goo.botLayers;
      if (CAL.mod.goo.transLayers >= 0) $("caltrn").value = CAL.mod.goo.transLayers;
    }
    calApplyProfile(false);
    calUpdateBanner();
    calDrawPreviews();
  });
  $("callh").addEventListener("change", () => { calApplyProfile(true); if (CAL.mod) calComputeL0(); calUpdateBanner(); calDrawPreviews(); });
  $("callblon").addEventListener("change", () => {
    if ($("callblon").checked && !(parseDec($("callbl").value) > 0)) $("callbl").value = "9";
    calSyncTabUi(); calCheckFit(); if (CAL.mod) calComputeL0(); calUpdateBanner(); calDrawPreviews();
  });
  $("callbl").addEventListener("input", () => {
    const v = parseDec($("callbl").value) || 0;
    if ($("callblon")) $("callblon").checked = v > 0;
    calSyncTabUi(); calCheckFit(); if (CAL.mod) calComputeL0(); calUpdateBanner(); calDrawPreviews();
  });
  if ($("callblside")) $("callblside").addEventListener("change", () => {
    CAL.tabSide = $("callblside").value || "auto";
    calCheckFit(); if (CAL.mod) calComputeL0(); calUpdateBanner(); calDrawPreviews();
  });
  if ($("callblrot")) $("callblrot").addEventListener("click", () => {
    CAL.tabRot = CAL.tabRot ? 0 : 180;
    $("callblrot").textContent = `↻ ${CAL.tabRot}°`;
    calDrawPreviews();
  });
  for (const id of ["calwait", "caluv"]) $(id).addEventListener("input", () => { calUpdateBanner(); calDrawPreviews(); });
  for (const id of ["calbase", "calstep"]) $(id).addEventListener("input", () => { CAL.custom = false; calRecalcTimes(); });

  $("calcnt").addEventListener("click", e => {
    const b = e.target.closest("button[data-n]");
    if (!b || b.disabled) return;
    CAL.n = +b.dataset.n;
    CAL.custom = false;
    calCheckFit();
    if (CAL.mod && CAL.mod.l0 && CAL.mod.l0.rot90 !== CAL.rot90) calComputeL0();
    calRecalcTimes();
  });

  $("caltbl").addEventListener("input", e => {
    const i = e.target.dataset && e.target.dataset.ti;
    if (i === undefined) return;
    const v = parseDec(e.target.value);
    if (v >= 0.2) { CAL.times[+i] = v; CAL.custom = true; calUpdateBanner(); calDrawPreviews(); }
  });

  $("calprint").addEventListener("click", () => calRun(true));
  $("calup").addEventListener("click", () => calRun(false));

  // ---------- Interactive Zone Spot Clean (uses lcdclean NZ MASK 100 SECS) ----------
  let scMask = 0;
  function scRenderGrid() {
    const g = $("calscgrid"), lo = LAYOUTS[CAL.n];
    if (!g) return;
    scMask &= (1 << CAL.n) - 1;
    g.style.gridTemplateColumns = `repeat(${lo.cols}, minmax(0, 1fr))`;
    let html = "";
    const sel = [];
    for (let i = 0; i < CAL.n; i++) {
      const on = (scMask >> i) & 1;
      if (on) sel.push(`#${i + 1}`);
      html += `<button type="button" class="calscz${on ? " on" : ""}" data-zi="${i}"><b>${i + 1}</b><small>${on ? "Selected" : "Zone"}</small></button>`;
    }
    g.innerHTML = html;
    $("calscrun").disabled = scMask === 0;
    if ($("calscst") && $("calscstop").hidden) {
      $("calscst").textContent = sel.length
        ? `${sel.length} zone${sel.length > 1 ? "s" : ""} selected (${sel.join(", ")}) — ready to clean.`
        : "Select one or more zones above to enable Spot Vat Clean.";
    }
  }
  if ($("calscopen")) {
    $("calscopen").addEventListener("click", () => {
      const b = $("calscbox");
      b.hidden = !b.hidden;
      if (!b.hidden) scRenderGrid();
    });
  }
  if ($("calviewbar")) {
    $("calviewbar").addEventListener("click", e => {
      const b = e.target.closest("button[data-cv]");
      if (!b) return;
      const v = b.dataset.cv === "tools" ? "tools" : "studio";
      if ($("calstudio_main")) $("calstudio_main").hidden = v !== "studio";
      if ($("caltools_view")) $("caltools_view").hidden = v !== "tools";
      for (const x of $("calviewbar").querySelectorAll("button[data-cv]")) {
        const on = x.dataset.cv === v;
        x.classList.toggle("on", on);
        x.setAttribute("aria-selected", on ? "true" : "false");
      }
      if (v === "tools") scRenderGrid();
      else calDrawPreviews();
    });
  }
  scRenderGrid();
  new MutationObserver(() => calDrawPreviews()).observe(document.documentElement, {attributes: true, attributeFilter: ["data-theme"]});
  $("calscgrid").addEventListener("click", e => {
    const btn = e.target.closest("button[data-zi]");
    if (!btn) return;
    scMask ^= 1 << (+btn.dataset.zi);
    scRenderGrid();
  });
  $("calscrun").addEventListener("click", async () => {
    if (!scMask) return;
    const secs = Math.max(5, Math.min(30, Math.round(parseDec($("calscsec").value) || 15)));
    const sel = [];
    for (let i = 0; i < CAL.n; i++) if ((scMask >> i) & 1) sel.push("#" + (i + 1));
    if (!await ask({
      title: `Spot-Clean Vat at 100% UV (${secs} s)?`,
      body: `Cure zone(s) <b>${esc(sel.join(", "))}</b> at <b>100% UV</b> for <b>${secs} s</b>.<br>Tip: place a scrap support in a corner of each selected zone to peel easily.`,
      ok: "Start Spot Clean",
      danger: true,
    })) return;
    $("calscst").textContent = `Curing zone(s) ${sel.join(", ")} for ${secs} s…`;
    $("calscstop").hidden = false;
    try {
      await cmd(`lcdclean ${CAL.n} ${scMask} 100 ${secs}`);
      toast(`Spot clean started (${sel.join(", ")}, ${secs} s)`);
    } catch (e) {
      $("calscst").textContent = e.message;
      $("calscstop").hidden = true;
      toast("Spot clean: " + e.message, true);
    }
  });
  $("calscstop").addEventListener("click", async () => {
    try { await cmd("lcdoff"); $("calscst").textContent = "Stopped"; $("calscstop").hidden = true; }
    catch (e) { toast(e.message, true); }
  });
  const _origRecalc = calRecalcTimes;
  calRecalcTimes = function () { _origRecalc(); if ($("calscbox") && !$("calscbox").hidden) scRenderGrid(); };

  // ---------- Auto-generated 6-Zone 10x10x5 mm EFC Calibration Cubes (.goo) ----------
  const EFC_CAL_FILE = "_cfw_efc_cal_10mm.goo";

  function efcResolveParams(opts) {
    let lhUm = 50, botExpo = 25, normExpo = 2.5, waitS = 2.0, botWaitS = 2.0, uvPct = 100, botUvPct = 100;
    let botN = 4, transN = 6;
    let rpName = "", fromProfile = false;
    try {
      rpName = (L && L.expo && L.expo.rp && L.expo.rp.name) || "";
      const prof = rpName && typeof RP !== "undefined" && Array.isArray(RP.list)
        ? RP.list.find(p => p.name === rpName) : null;
      if (prof && Array.isArray(prof.rows) && prof.rows.length) {
        const rowUm = r => Math.round(+r.um || 50);
        const row = prof.rows.slice().sort((a, b) => Math.abs(rowUm(a) - 50) - Math.abs(rowUm(b) - 50))[0];
        const um = rowUm(row);
        if (um > 0) lhUm = um;
        const b = +row.b, n = +row.n, wn = +row.wn, wb = +row.wb, uv = +row.uv;
        if (b > 0) botExpo = b;
        if (n > 0) normExpo = n;
        if (wn > 0) waitS = wn;
        if (wb > 0) botWaitS = wb;
        else if (wn > 0) botWaitS = wn;
        if (uv >= 30 && uv <= 100) uvPct = Math.round(uv);
        botUvPct = row.buv == null ? uvPct : (+row.buv >= 30 && +row.buv <= 100 ? Math.round(+row.buv) : 100);
        if (row.bl !== "" && row.bl != null && +row.bl >= 1 && +row.bl <= 20) botN = Math.round(+row.bl);
        if (row.tl !== "" && row.tl != null && +row.tl >= 0 && +row.tl <= 30) transN = Math.round(+row.tl);
        fromProfile = true;
      }
    } catch (_) {}
    if (opts && opts.botN != null && isFinite(+opts.botN)) botN = Math.max(1, Math.min(20, Math.round(+opts.botN)));
    if (opts && opts.transN != null && isFinite(+opts.transN)) transN = Math.max(0, Math.min(30, Math.round(+opts.transN)));
    return {lhUm, botExpo, normExpo, waitS, botWaitS, uvPct, botUvPct, botN, transN, rpName, fromProfile};
  }
  window.efcResolveCalParams = efcResolveParams;

  async function buildEfcCalibrationGOO(czUm, onProg, opts) {
    const tgt = calTarget();
    const {lcdW, lcdH, mmW, mmH, zMax} = tgt;
    const pxX = mmW / lcdW, pxY = mmH / lcdH;

    // Pull exposure/wait/UV from active Resin Profile (closest to 50 um) if available
    const {lhUm, botExpo, normExpo, waitS, botWaitS, uvPct, botUvPct, botN, transN} = efcResolveParams(opts);

    const lhMm = lhUm / 1000;
    const pwm = Math.round(uvPct * 255 / 100), botPwm = Math.round(botUvPct * 255 / 100);
    const cubeMm = 10.0, heightMm = 5.0, textMm = 0.60;
    const cw = Math.max(8, Math.round(cubeMm / pxX));
    const ch = Math.max(8, Math.round(cubeMm / pxY));
    const bodyLayers = Math.max(botN + transN + 10, Math.round((heightMm - textMm) / lhMm));
    const textLayers = Math.max(4, Math.round(textMm / lhMm));
    const totalLayers = bodyLayers + textLayers;

    const zwPx = Math.floor(lcdW / 3), zhPx = Math.floor(lcdH / 2);
    const tiles = [];
    for (let i = 0; i < 6; i++) {
      const col = i % 3, row = Math.floor(i / 3);
      const ox = col * zwPx + ((zwPx - cw) >> 1);
      const oy = row * zhPx + ((zhPx - ch) >> 1);
      const mmTxt = ((czUm[i] || 0) / 1000).toFixed(2);
      const tmask = makeTabTextMask(cw, ch, cubeMm, cubeMm, false, `#${i + 1}`, mmTxt);
      tiles.push({i, col, row, ox, oy, tmask});
    }

    // Render clean offscreen preview thumbnail (290x290)
    const prevCv = document.createElement("canvas");
    prevCv.width = 290; prevCv.height = 290;
    const pctx = prevCv.getContext("2d");
    pctx.fillStyle = "#0b0e14";
    pctx.fillRect(0, 0, 290, 290);
    pctx.strokeStyle = "#334155";
    pctx.strokeRect(10, 55, 270, 180);
    for (let i = 0; i < 6; i++) {
      const col = i % 3, row = Math.floor(i / 3);
      const cx = 10 + (col + 0.5) * 90, cy = 55 + (row + 0.5) * 90;
      pctx.fillStyle = "#4ade80";
      pctx.fillRect(cx - 18, cy - 18, 36, 36);
      pctx.fillStyle = "#0b0e14";
      pctx.font = "bold 11px sans-serif";
      pctx.textAlign = "center"; pctx.textBaseline = "middle";
      pctx.fillText(`#${i + 1}`, cx, cy - 5);
      pctx.fillText(((czUm[i] || 0) / 1000).toFixed(2), cx, cy + 7);
    }

    // Build Elegoo .goo V3.0 header (0x2FB95 bytes)
    const czClamped = [0, 1, 2, 3, 4, 5].map(i => Math.max(0, Math.min(1000, Math.round(+czUm[i] || 0))));
    const hdr = buildGooV3Header({
      tgt, software: `CFWEFC ${czClamped.slice(0, 4).join(" ")}`, version: `${czClamped[4]} ${czClamped[5]}`,
      profile: "EFC 10mm Cubes", thumb116: prevCv,
      totalLayers, lcdW, lcdH, mmW, mmH, zMax, lhMm,
      normExpo, botExpo, botN, transN, botWaitS, waitS, pwm, botPwm,
      estSec: Math.round(botN * (botExpo + botWaitS + 3.5) + Math.max(0, totalLayers - botN) * (normExpo + waitS + 3.5))
    });

    // Pre-encode the two unique layer RLE payloads: (1) solid 6 cubes, (2) embossed top text
    const encodePlane = (isText) => {
      const rle = [], rowPix = new Uint8Array(lcdW);
      let curCol = 0, curRun = 0;
      for (let y = 0; y < lcdH; y++) {
        let any = false;
        for (let t = 0; t < 6; t++) if (y >= tiles[t].oy && y < tiles[t].oy + ch) { any = true; break; }
        if (!any) {
          if (curCol === 0) curRun += lcdW;
          else { gooEmitRun(rle, true, curRun); curCol = 0; curRun = lcdW; }
          continue;
        }
        rowPix.fill(0);
        for (let t = 0; t < 6; t++) {
          const ti = tiles[t], ly = y - ti.oy;
          if (ly < 0 || ly >= ch) continue;
          const x0 = Math.max(0, ti.ox), x1 = Math.min(lcdW, ti.ox + cw);
          if (!isText) {
            rowPix.fill(1, x0, x1);
          } else if (ti.tmask) {
            const mOff = ly * cw;
            for (let x = x0; x < x1; x++) if (ti.tmask[mOff + (x - ti.ox)]) rowPix[x] = 1;
          }
        }
        for (let x = 0; x < lcdW; x++) {
          const v = rowPix[x];
          if (v === curCol) curRun++;
          else {
            if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun);
            curCol = v; curRun = 1;
          }
        }
      }
      if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun);
      return gooFinalizeRle(rle);
    };

    onProg(0.2, "Encoding 6× 10mm cubes…");
    await new Promise(r => setTimeout(r, 0));
    const bodyEnc = encodePlane(false);
    onProg(0.55, "Encoding embossed zone labels…");
    await new Promise(r => setTimeout(r, 0));
    const textEnc = encodePlane(true);

    const parts = [hdr];
    for (let layerIdx = 0; layerIdx < totalLayers; layerIdx++) {
      const enc = layerIdx < bodyLayers ? bodyEnc : textEnc;
      parts.push(buildGooLayerRec((layerIdx + 1) * lhMm, gooLayerExpo(layerIdx, botN, transN, botExpo, normExpo), waitS, gooLayerUV(layerIdx, botN, transN, botUvPct, uvPct), enc.rle, enc.chk));
    }
    parts.push(GOO_V3_EOF);
    return new Blob(parts, {type: "application/octet-stream"});
  }

  window.efcGenCalibrationGOO = async function (czUm, doUpload, onProg, opts) {
    const blob = await buildEfcCalibrationGOO(czUm, onProg || (() => {}), opts);
    if (!doUpload) {
      const a = document.createElement("a");
      a.href = URL.createObjectURL(blob);
      a.download = EFC_CAL_FILE;
      a.click();
      setTimeout(() => URL.revokeObjectURL(a.href), 5000);
      return EFC_CAL_FILE;
    }
    const file = new File([blob], EFC_CAL_FILE, {type: "application/octet-stream"});
    const CHUNK = 1024 * 1024;
    if (onProg) onProg(0.65, `Uploading ${EFC_CAL_FILE} (${(file.size / 1048576).toFixed(2)} MB)…`);
    const m = MD5();
    for (let o = 0; o < file.size; o += CHUNK)
      m.update(new Uint8Array(await file.slice(o, o + CHUNK).arrayBuffer()));
    const hash = m.hex(), uid = hex32();
    for (let off = 0; off < file.size; off += CHUNK) {
      const sl = file.slice(off, off + CHUNK);
      const fd = new FormData();
      fd.append("S-File-MD5", hash); fd.append("Check", "1"); fd.append("Offset", String(off));
      fd.append("Uuid", uid); fd.append("TotalSize", String(file.size));
      fd.append("File", sl, EFC_CAL_FILE);
      const r = await fetch("/uploadFile/upload", {method: "POST", body: fd});
      if (!r.ok) throw new Error(`Upload failed (HTTP ${r.status})`);
    }
    for (let i = 0; i < 20; i++) {
      if ((await listDir(LOCAL.dir)).some(f => f.name === EFC_CAL_FILE && f.size === file.size)) break;
      await new Promise(r => setTimeout(r, 300));
    }
    if (onProg) onProg(1, `Uploaded ${EFC_CAL_FILE} — starting print…`);
    return EFC_CAL_FILE;
  };

  // ---------- Auto-generated Ø24×5.5 mm Domed Bed Leveling Calibration Puck (.goo) ----------
  // Wide flat Ø24×3.5 mm base (safe pressure spread on LCD glass, front V-notch for orientation) +
  // centered Ø14×2.0 mm spherical dome (Rs = 13.25 mm) so plate tilt causes <0.001 mm cosine error.
  const LVL_PUCK_FILE = "_cfw_level_puck_5mm.goo";

  async function buildLevelPuckGOO(onProg, opts) {
    const tgt = calTarget();
    const {lcdW, lcdH, mmW, mmH, zMax} = tgt;
    const pxX = mmW / lcdW, pxY = mmH / lcdH;
    const {lhUm, botExpo, normExpo, waitS, botWaitS, uvPct, botUvPct, botN, transN} = efcResolveParams();
    const puckTransN = Math.max(transN, 8);
    const withSpacers = !!(opts && opts.spacers);

    const lhMm = lhUm / 1000;
    const pwm = Math.round(uvPct * 255 / 100), botPwm = Math.round(botUvPct * 255 / 100);
    const rBase = 12.0;          // Ø24 mm flat base on LCD (extra-safe pressure spread on glass)
    const baseMm = 3.5;          // base cylinder height
    const rDome = 7.0;           // Ø14 mm dome base diameter
    const domeMm = 2.0;          // spherical dome height (total = 5.5 mm)
    const rSphere = (rDome * rDome + domeMm * domeMm) / (2 * domeMm); // 13.25 mm
    const spOutR = 4.0;          // Ø8.00 mm outer diameter leveling spacer
    const spInR = 3.125;         // Ø6.25 mm inner bore (0.875 mm wall)
    const spOffX = 22.0;         // 2 columns × 3 rows (6 spacers: 4 + 2 spares) at cx ± 22 mm (6 mm gap from Ø24 puck)
    const spOffY = 14.0;         // rows at cy - 14, cy, cy + 14 mm (6 mm clear gap everywhere)
    const baseLayers = Math.max(botN + puckTransN + 8, Math.round(baseMm / lhMm));
    const spacerLayers = withSpacers ? Math.max(1, Math.min(baseLayers, Math.round(3.0 / lhMm))) : 0;
    const domeLayers = Math.max(10, Math.round(domeMm / lhMm));
    const totalLayers = baseLayers + domeLayers;
    const cxMm = mmW / 2, cyMm = mmH / 2;

    // Preview thumbnail (290x290): Ø24 base + front V-notch + centered spherical dome
    const prevCv = document.createElement("canvas");
    prevCv.width = 290; prevCv.height = 290;
    const pctx = prevCv.getContext("2d");
    pctx.fillStyle = "#0b0e14"; pctx.fillRect(0, 0, 290, 290);
    pctx.beginPath(); pctx.arc(145, 145, 92, 0, Math.PI * 2);
    pctx.fillStyle = "#92400e"; pctx.fill();
    pctx.strokeStyle = "#fbbf24"; pctx.lineWidth = 4; pctx.stroke();
    // Front V-notch at bottom (+Y)
    pctx.beginPath(); pctx.moveTo(131, 240); pctx.lineTo(145, 218); pctx.lineTo(159, 240); pctx.closePath();
    pctx.fillStyle = "#0b0e14"; pctx.fill();
    // Centered spherical dome highlight
    const dg = pctx.createRadialGradient(135, 132, 8, 145, 145, 56);
    dg.addColorStop(0, "#fef3c7"); dg.addColorStop(0.55, "#fbbf24"); dg.addColorStop(1, "#b45309");
    pctx.beginPath(); pctx.arc(145, 145, 54, 0, Math.PI * 2);
    pctx.fillStyle = dg; pctx.fill();
    if (withSpacers) {
      pctx.strokeStyle = "#fbbf24"; pctx.lineWidth = 5;
      for (const sx of [44, 246]) for (const sy of [72, 145, 218]) {
        pctx.beginPath(); pctx.arc(sx, sy, 16, 0, Math.PI * 2); pctx.stroke();
      }
    }
    // Build Elegoo .goo V3.0 header (0x2FB95 bytes)
    const hdr = buildGooV3Header({
      tgt, software: "CFW Bed Leveling Puck", version: "24x5.5mm Domed",
      profile: "Leveling Puck 5.5mm", thumb116: prevCv,
      totalLayers, lcdW, lcdH, mmW, mmH, zMax, lhMm,
      normExpo, botExpo, botN, transN: puckTransN, botWaitS, waitS, pwm, botPwm,
      estSec: Math.round(botN * (botExpo + botWaitS + 3.5) + Math.max(0, totalLayers - botN) * (normExpo + waitS + 3.5))
    });

    // Base plane: Ø24 mm disc with a clean front V-notch (+Y rim, outside the central dome),
    // optionally with 6× Ø8.0/6.25×3.0 mm leveling spacers (4 + 2 spares) at (cx ± 22, cy + {-14,0,+14}) mm.
    const encodeBaseWithNotch = (addSpacers) => {
      const rle = [];
      let curCol = 0, curRun = 0;
      const extX = addSpacers ? (spOffX + spOutR + 0.5) : (rBase + 0.5);
      const extY = addSpacers ? (spOffY + spOutR + 0.5) : (rBase + 0.5);
      const yMin = Math.max(0, Math.floor((cyMm - extY) / pxY));
      const yMax = Math.min(lcdH - 1, Math.ceil((cyMm + extY) / pxY));
      const xMin = Math.max(0, Math.floor((cxMm - extX) / pxX));
      const xMax = Math.min(lcdW - 1, Math.ceil((cxMm + extX) / pxX));
      const r2 = rBase * rBase;
      const so2 = spOutR * spOutR, si2 = spInR * spInR;
      for (let y = 0; y < lcdH; y++) {
        if (y < yMin || y > yMax) {
          if (curCol === 0) curRun += lcdW;
          else { if (curRun > 0) gooEmitRun(rle, true, curRun); curCol = 0; curRun = lcdW; }
          continue;
        }
        const dy = (y + 0.5) * pxY - cyMm;
        const dy2 = dy * dy;
        const inPuckY = dy2 < r2;
        const ady = Math.abs(dy);
        const sdy = addSpacers ? (ady < spOffY * 0.5 ? ady : ady - spOffY) : 1e9;
        const sdy2 = sdy * sdy;
        const inSpY = addSpacers && (sdy2 < so2);
        if (!inPuckY && !inSpY) {
          if (curCol === 0) curRun += lcdW;
          else { if (curRun > 0) gooEmitRun(rle, true, curRun); curCol = 0; curRun = lcdW; }
          continue;
        }
        if (xMin > 0) {
          if (curCol === 0) curRun += xMin;
          else { if (curRun > 0) gooEmitRun(rle, true, curRun); curCol = 0; curRun = xMin; }
        }
        for (let x = xMin; x <= xMax; x++) {
          const dx = (x + 0.5) * pxX - cxMm;
          let v = 0;
          if (inPuckY && dx * dx + dy2 <= r2) {
            v = 1;
            // Front V-notch: dy in [9.5 .. 12.0], tapers cleanly to a point at dy=9.5
            if (dy > 9.5 && Math.abs(dx) < (dy - 9.5) * 0.9) v = 0;
          } else if (inSpY) {
            const sdx = Math.abs(dx) - spOffX;
            const sd2 = sdx * sdx + sdy2;
            if (sd2 <= so2 && sd2 >= si2) v = 1;
          }
          if (v === curCol) curRun++;
          else {
            if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun);
            curCol = v; curRun = 1;
          }
        }
        const rem = lcdW - 1 - xMax;
        if (rem > 0) {
          if (curCol === 0) curRun += rem;
          else { if (curRun > 0) gooEmitRun(rle, true, curRun); curCol = 0; curRun = rem; }
        }
      }
      if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun);
      let sum = 0;
      for (let i = 0; i < rle.length; i++) sum = (sum + rle[i]) & 0xff;
      return {rle: new Uint8Array(rle), chk: (~sum) & 0xff};
    };

    // Fast O(H) scanline chord encoder for centered spherical dome layers
    const encodeCircle = (radMm) => {
      const rle = [];
      let curCol = 0, curRun = 0;
      const emit = (col, n) => {
        if (n <= 0) return;
        if (col === curCol) { curRun += n; return; }
        if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun);
        curCol = col; curRun = n;
      };
      const r2 = radMm * radMm;
      const yMin = Math.max(0, Math.floor((cyMm - radMm - 0.5) / pxY));
      const yMax = Math.min(lcdH - 1, Math.ceil((cyMm + radMm + 0.5) / pxY));
      if (yMin > 0) emit(0, yMin * lcdW);
      for (let y = yMin; y <= yMax; y++) {
        const dy = (y + 0.5) * pxY - cyMm;
        const rem2 = r2 - dy * dy;
        if (rem2 <= 0) { emit(0, lcdW); continue; }
        const span = Math.sqrt(rem2);
        const xL = Math.max(0, Math.ceil((cxMm - span) / pxX - 0.5));
        const xR = Math.min(lcdW - 1, Math.floor((cxMm + span) / pxX - 0.5));
        if (xR < xL) { emit(0, lcdW); continue; }
        emit(0, xL);
        emit(1, xR - xL + 1);
        emit(0, lcdW - 1 - xR);
      }
      if (yMax < lcdH - 1) emit(0, (lcdH - 1 - yMax) * lcdW);
      if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun);
      return gooFinalizeRle(rle);
    };

    onProg(0.2, withSpacers ? "Encoding puck base + 6× 3mm spacers…" : "Encoding Ø24×3.5 mm puck base…");
    await new Promise(r => setTimeout(r, 0));
    const baseEnc = encodeBaseWithNotch(false);
    const baseSpacersEnc = withSpacers ? encodeBaseWithNotch(true) : null;

    onProg(0.5, "Encoding spherical dome crown…");
    await new Promise(r => setTimeout(r, 0));
    const domeEncs = [];
    for (let i = 0; i < domeLayers; i++) {
      const u = ((i + 0.5) / domeLayers) * domeMm;
      const dz = rSphere - (domeMm - u);
      const rad = Math.max(1.2, Math.sqrt(Math.max(0, rSphere * rSphere - dz * dz)));
      domeEncs.push(encodeCircle(rad));
    }

    const parts = [hdr];
    for (let layerIdx = 0; layerIdx < totalLayers; layerIdx++) {
      const enc = (withSpacers && layerIdx < spacerLayers) ? baseSpacersEnc
        : layerIdx < baseLayers ? baseEnc : domeEncs[layerIdx - baseLayers];
      parts.push(buildGooLayerRec((layerIdx + 1) * lhMm, gooLayerExpo(layerIdx, botN, puckTransN, botExpo, normExpo), waitS, gooLayerUV(layerIdx, botN, puckTransN, botUvPct, uvPct), enc.rle, enc.chk));
    }
    parts.push(GOO_V3_EOF);
    return new Blob(parts, {type: "application/octet-stream"});
  }

  window.lvlDownloadSpacerSTL = function () {
    const N = 64, rOut = 4.0, rIn = 3.125, h = 3.0;
    const nTri = N * 8;
    const buf = new ArrayBuffer(84 + nTri * 50);
    const u8 = new Uint8Array(buf), dv = new DataView(buf);
    const hdrTxt = "CFW S4U/M5U Leveling Spacer OD8.0 ID6.25 H3.0mm (print 4-6x PETG/ABS)";
    for (let i = 0; i < hdrTxt.length && i < 80; i++) u8[i] = hdrTxt.charCodeAt(i);
    dv.setUint32(80, nTri, true);
    let off = 84;
    const tri = (nx, ny, nz, a, b, c) => {
      dv.setFloat32(off, nx, true); dv.setFloat32(off + 4, ny, true); dv.setFloat32(off + 8, nz, true);
      dv.setFloat32(off + 12, a[0], true); dv.setFloat32(off + 16, a[1], true); dv.setFloat32(off + 20, a[2], true);
      dv.setFloat32(off + 24, b[0], true); dv.setFloat32(off + 28, b[1], true); dv.setFloat32(off + 32, b[2], true);
      dv.setFloat32(off + 36, c[0], true); dv.setFloat32(off + 40, c[1], true); dv.setFloat32(off + 44, c[2], true);
      dv.setUint16(off + 48, 0, true);
      off += 50;
    };
    for (let i = 0; i < N; i++) {
      const a0 = (i / N) * Math.PI * 2, a1 = ((i + 1) / N) * Math.PI * 2;
      const am = 0.5 * (a0 + a1);
      const c0 = Math.cos(a0), s0 = Math.sin(a0), c1 = Math.cos(a1), s1 = Math.sin(a1);
      const cm = Math.cos(am), sm = Math.sin(am);
      const bo0 = [rOut * c0, rOut * s0, 0], bo1 = [rOut * c1, rOut * s1, 0];
      const to0 = [rOut * c0, rOut * s0, h], to1 = [rOut * c1, rOut * s1, h];
      const bi0 = [rIn * c0, rIn * s0, 0], bi1 = [rIn * c1, rIn * s1, 0];
      const ti0 = [rIn * c0, rIn * s0, h], ti1 = [rIn * c1, rIn * s1, h];
      tri(cm, sm, 0, bo0, bo1, to1); tri(cm, sm, 0, bo0, to1, to0);     // outer wall
      tri(-cm, -sm, 0, bi0, ti1, bi1); tri(-cm, -sm, 0, bi0, ti0, ti1); // inner bore
      tri(0, 0, 1, ti0, to0, to1); tri(0, 0, 1, ti0, to1, ti1);         // top ring
      tri(0, 0, -1, bi0, bo1, bo0); tri(0, 0, -1, bi0, bi1, bo1);       // bottom ring
    }
    const blob = new Blob([buf], {type: "application/octet-stream"});
    const a = document.createElement("a");
    a.href = URL.createObjectURL(blob);
    a.download = "cfw_level_spacer_3mm.stl";
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 5000);
    return "cfw_level_spacer_3mm.stl";
  };

  window.lvlGenPuckGOO = async function (doUpload, onProg, opts) {
    const blob = await buildLevelPuckGOO(onProg || (() => {}), opts);
    if (!doUpload) {
      const a = document.createElement("a");
      a.href = URL.createObjectURL(blob);
      a.download = LVL_PUCK_FILE;
      a.click();
      setTimeout(() => URL.revokeObjectURL(a.href), 5000);
      return LVL_PUCK_FILE;
    }
    const file = new File([blob], LVL_PUCK_FILE, {type: "application/octet-stream"});
    const CHUNK = 1024 * 1024;
    if (onProg) onProg(0.7, `Uploading ${LVL_PUCK_FILE} (${(file.size / 1048576).toFixed(2)} MB)…`);
    const m = MD5();
    for (let o = 0; o < file.size; o += CHUNK)
      m.update(new Uint8Array(await file.slice(o, o + CHUNK).arrayBuffer()));
    const hash = m.hex(), uid = hex32();
    for (let off = 0; off < file.size; off += CHUNK) {
      const sl = file.slice(off, off + CHUNK);
      const fd = new FormData();
      fd.append("S-File-MD5", hash); fd.append("Check", "1"); fd.append("Offset", String(off));
      fd.append("Uuid", uid); fd.append("TotalSize", String(file.size));
      fd.append("File", sl, LVL_PUCK_FILE);
      const r = await fetch("/uploadFile/upload", {method: "POST", body: fd});
      if (!r.ok) throw new Error(`Upload failed (HTTP ${r.status})`);
    }
    for (let i = 0; i < 20; i++) {
      if ((await listDir(LOCAL.dir)).some(f => f.name === LVL_PUCK_FILE && f.size === file.size)) break;
      await new Promise(r => setTimeout(r, 300));
    }
    if (onProg) onProg(1, `Uploaded ${LVL_PUCK_FILE} — starting print…`);
    return LVL_PUCK_FILE;
  };

  // ---------- Auto-generated Anti-Warp A/B Flatness Test Strips (.goo with breakaway supports) ----------
  function awFlatnessPlan(opts) {
    const p = efcResolveParams(opts);
    const lhMm = p.lhUm / 1000;
    const isB = !(opts && opts.run === "a");
    const stages = Math.max(2, Math.min(3, Math.round((opts && opts.stages) || 3)));
    const dwellS = Math.max(0, Math.min(5000, Math.round((opts && opts.dwell != null) ? opts.dwell : 1000))) / 1000;
    const raftH = Math.max(0.50, p.botN * lhMm + 0.15);
    const raftLayers = Math.max(p.botN + 2, Math.round(raftH / lhMm));
    const bevelLayers = Math.min(raftLayers - 1, Math.max(2, Math.round(0.30 / lhMm)));
    const liftZ = Math.max(3.50, (p.botN + p.transN) * lhMm + 2.50);
    const liftLayers = Math.max(raftLayers + 16, Math.round(liftZ / lhMm));
    const flareLayers = Math.max(2, Math.round(0.40 / lhMm));
    const coneLayers = Math.max(4, Math.round(0.80 / lhMm));
    const shaftEnd = Math.max(raftLayers + flareLayers, liftLayers - coneLayers);
    const engraveLayers = Math.max(3, Math.round(0.25 / lhMm));
    const stripSpecs = [
      {h: 2.0, lbl: "2.0mm"},
      {h: 1.5, lbl: "1.5mm"},
      {h: 1.0, lbl: "1.0mm"}
    ].map(s => ({...s, endL: liftLayers + Math.max(engraveLayers + 2, Math.round(s.h / lhMm))}));
    const totalLayers = stripSpecs[0].endL;
    const normStartL = p.botN + p.transN;
    const awLayers = isB ? Math.max(0, totalLayers - normStartL) : 0;
    const stdLayers = Math.max(0, totalLayers - p.botN - awLayers);
    const pct = (opts && opts.pct >= 50 && opts.pct <= 100) ? opts.pct : 100;
    const awCycleS = stages * Math.max(0.1, p.normExpo * (pct / 100)) + (stages - 1) * dwellS + p.waitS + 3.5;
    const estSec = Math.round(
      p.botN * (p.botExpo + p.botWaitS + 3.5) +
      stdLayers * (p.normExpo + p.waitS + 3.5) +
      awLayers * awCycleS
    );
    return {
      ...p, lhMm, isB, stages, dwellS,
      raftH: raftLayers * lhMm, raftLayers, bevelLayers,
      liftZ: liftLayers * lhMm, liftLayers, flareLayers, coneLayers, shaftEnd,
      engraveLayers, stripSpecs, totalLayers, estSec
    };
  }
  window.awCalcFlatnessStats = awFlatnessPlan;

  async function buildAwFlatnessGOO(opts, onProg) {
    const tgt = calTarget();
    const {lcdW, lcdH, mmW, mmH, zMax} = tgt;
    const pxX = mmW / lcdW, pxY = mmH / lcdH;
    const plan = awFlatnessPlan(opts);
    const {
      lhMm, botExpo, normExpo, waitS, botWaitS, uvPct, botUvPct, botN, transN, isB,
      raftLayers, bevelLayers, liftLayers, flareLayers, coneLayers, shaftEnd,
      engraveLayers, stripSpecs, totalLayers, estSec
    } = plan;
    const pwm = Math.round(uvPct * 255 / 100), botPwm = Math.round(botUvPct * 255 / 100);

    const stripW = 100.0, stripH = 15.0, rowPitch = 21.0;
    const totalY = stripSpecs.length * stripH + (stripSpecs.length - 1) * (rowPitch - stripH);
    const x0Mm = (mmW - stripW) * 0.5;
    const yStartMm = (mmH - totalY) * 0.5;
    const runTag = isB ? "AW" : "STD";

    // Precompute pixel bounding boxes and flush-engraved top text masks per strip
    const prevRot = CAL.tabRot;
    CAL.tabRot = 0;
    const lblWMm = 28.0, lblHMm = 11.0;
    const lwPx = Math.max(16, Math.round(lblWMm / pxX));
    const lhPx = Math.max(16, Math.round(lblHMm / pxY));
    const lxPx = Math.max(0, Math.round((x0Mm + 4.0) / pxX));
    const strips = stripSpecs.map((s, idx) => {
      const y0Mm = yStartMm + idx * rowPitch;
      const x0 = Math.max(0, Math.round(x0Mm / pxX));
      const x1 = Math.min(lcdW, Math.round((x0Mm + stripW) / pxX));
      const y0 = Math.max(0, Math.round(y0Mm / pxY));
      const y1 = Math.min(lcdH, Math.round((y0Mm + stripH) / pxY));
      const lyPx = Math.max(0, Math.round((y0Mm + (stripH - lblHMm) * 0.5) / pxY));
      const tmask = makeTabTextMask(lwPx, lhPx, lblWMm, lblHMm, false, s.lbl, runTag);
      return {...s, idx, y0Mm, x0, x1, y0, y1, lyPx, tmask};
    });
    CAL.tabRot = prevRot;

    // 20 columns × 3 rows of tapered breakaway pillars per strip
    const nCol = 20;
    const pillarXs = [];
    for (let c = 0; c < nCol; c++) pillarXs.push((x0Mm + 1.5 + c * ((stripW - 3.0) / (nCol - 1))) / pxX);
    const pillarYs = [];
    for (const s of strips) {
      for (const dy of [1.5, 7.5, 13.5]) pillarYs.push((s.y0Mm + dy) / pxY);
    }
    pillarYs.sort((a, b) => a - b);

    // Preview thumbnail (290x290)
    const prevCv = document.createElement("canvas");
    prevCv.width = 290; prevCv.height = 290;
    const pctx = prevCv.getContext("2d");
    pctx.fillStyle = "#0b0e14";
    pctx.fillRect(0, 0, 290, 290);
    pctx.strokeStyle = "#334155";
    pctx.lineWidth = 2;
    pctx.strokeRect(14, 52, 262, 186);
    const accent = isB ? "#4ade80" : "#38bdf8";
    strips.forEach((s, idx) => {
      const sy = 76 + idx * 54;
      pctx.fillStyle = accent;
      pctx.fillRect(46, sy, 198, 30);
      pctx.fillStyle = "#0b0e14";
      pctx.font = "bold 12px sans-serif";
      pctx.textAlign = "left"; pctx.textBaseline = "middle";
      pctx.fillText(`${s.lbl} · ${runTag}`, 56, sy + 15);
    });
    pctx.fillStyle = "#94a3b8";
    pctx.font = "bold 11px sans-serif";
    pctx.textAlign = "center";
    pctx.fillText(isB ? "ANTI-WARP TEST · RUN B (ON)" : "ANTI-WARP TEST · RUN A (STD)", 145, 32);
    pctx.fillText("100 × 15 mm · Supported", 145, 262);

    // Elegoo .goo V3.0 header (0x2FB95 bytes)
    const hdr = buildGooV3Header({
      tgt, software: isB ? "OrbitOS AW Flatness B" : "OrbitOS AW Flatness A", version: `100x15mm ${runTag}`,
      profile: isB ? "AW Flatness B (ON)" : "AW Flatness A (STD)", thumb116: prevCv,
      totalLayers, lcdW, lcdH, mmW, mmH, zMax, lhMm,
      normExpo, botExpo, botN, transN, botWaitS, waitS, pwm, botPwm, estSec
    });
    const finalizeRle = gooFinalizeRle;

    // Fast O(rects) raft encoder (3 chamfered pads, one under each strip)
    const encodeRaft = marginMm => {
      const mx = Math.round(marginMm / pxX), my = Math.round(marginMm / pxY);
      const pads = strips.map(s => ({
        x0: Math.max(0, s.x0 - mx), x1: Math.min(lcdW, s.x1 + mx),
        y0: Math.max(0, s.y0 - my), y1: Math.min(lcdH, s.y1 + my)
      }));
      const rle = [];
      let curCol = 0, curRun = 0;
      const emit = (col, len) => {
        if (len <= 0) return;
        if (col === curCol) curRun += len;
        else { if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun); curCol = col; curRun = len; }
      };
      for (let y = 0; y < lcdH; y++) {
        let hit = null;
        for (let i = 0; i < pads.length; i++) if (y >= pads[i].y0 && y < pads[i].y1) { hit = pads[i]; break; }
        if (!hit) { emit(0, lcdW); continue; }
        emit(0, hit.x0);
        emit(1, hit.x1 - hit.x0);
        emit(0, lcdW - hit.x1);
      }
      if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun);
      return finalizeRle(rle);
    };

    // Fast O(pillars) circular support layer encoder
    const encodePillars = radiusMm => {
      const rx = radiusMm / pxX, ry = radiusMm / pxY, ryCeil = Math.ceil(ry);
      const rle = [];
      let curCol = 0, curRun = 0;
      const emit = (col, len) => {
        if (len <= 0) return;
        if (col === curCol) curRun += len;
        else { if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun); curCol = col; curRun = len; }
      };
      let pyIdx = 0;
      for (let y = 0; y < lcdH; y++) {
        while (pyIdx < pillarYs.length && y > pillarYs[pyIdx] + ryCeil) pyIdx++;
        const cy = pyIdx < pillarYs.length ? pillarYs[pyIdx] : -1e9;
        const dy = y - cy;
        if (Math.abs(dy) > ry) { emit(0, lcdW); continue; }
        const u = dy / ry;
        const hw = Math.max(1, Math.round(rx * Math.sqrt(Math.max(0, 1 - u * u))));
        let prevX = 0;
        for (let c = 0; c < nCol; c++) {
          const cx = pillarXs[c];
          const xa = Math.max(prevX, Math.round(cx - hw));
          const xb = Math.min(lcdW, Math.round(cx + hw));
          if (xb > xa) {
            emit(0, xa - prevX);
            emit(1, xb - xa);
            prevX = xb;
          }
        }
        emit(0, lcdW - prevX);
      }
      if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun);
      return finalizeRle(rle);
    };

    // Cached strip layer encoder (0=done, 1=solid, 2=solid with flush debossed label)
    const rowPix = new Uint8Array(lcdW);
    const stripCache = new Map();
    const encodeStrips = states => {
      const key = states.join("");
      if (stripCache.has(key)) return stripCache.get(key);
      const rle = [];
      let curCol = 0, curRun = 0;
      const emit = (col, len) => {
        if (len <= 0) return;
        if (col === curCol) curRun += len;
        else { if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun); curCol = col; curRun = len; }
      };
      for (let y = 0; y < lcdH; y++) {
        let hit = null, st = 0;
        for (let i = 0; i < strips.length; i++) {
          if (states[i] > 0 && y >= strips[i].y0 && y < strips[i].y1) { hit = strips[i]; st = states[i]; break; }
        }
        if (!hit) { emit(0, lcdW); continue; }
        const ly = y - hit.lyPx;
        if (st !== 2 || ly < 0 || ly >= lhPx) {
          emit(0, hit.x0);
          emit(1, hit.x1 - hit.x0);
          emit(0, lcdW - hit.x1);
          continue;
        }
        rowPix.fill(0);
        rowPix.fill(1, hit.x0, hit.x1);
        const mOff = ly * lwPx;
        const ex0 = Math.max(hit.x0, lxPx), ex1 = Math.min(hit.x1, lxPx + lwPx);
        for (let x = ex0; x < ex1; x++) if (hit.tmask[mOff + (x - lxPx)]) rowPix[x] = 0;
        for (let x = 0; x < lcdW; x++) emit(rowPix[x], 1);
      }
      if (curRun > 0) gooEmitRun(rle, curCol === 1, curRun);
      const enc = finalizeRle(rle);
      stripCache.set(key, enc);
      return enc;
    };

    onProg(0.15, "Encoding chamfered rafts & breakaway supports…");
    await new Promise(r => setTimeout(r, 0));
    const raftFlatEnc = encodeRaft(1.0);
    const shaftEnc = encodePillars(0.65);

    const parts = [hdr];
    for (let layerIdx = 0; layerIdx < totalLayers; layerIdx++) {
      let enc;
      if (layerIdx < bevelLayers) {
        const f = bevelLayers > 1 ? layerIdx / (bevelLayers - 1) : 1;
        enc = encodeRaft(0.55 + 0.45 * f);
      } else if (layerIdx < raftLayers) {
        enc = raftFlatEnc;
      } else if (layerIdx < raftLayers + flareLayers) {
        const f = (layerIdx - raftLayers + 0.5) / flareLayers;
        enc = encodePillars(1.05 - 0.40 * f);
      } else if (layerIdx < shaftEnd) {
        enc = shaftEnc;
      } else if (layerIdx < liftLayers) {
        const f = (layerIdx - shaftEnd + 1) / Math.max(1, liftLayers - shaftEnd);
        enc = encodePillars(0.65 - 0.41 * f);
      } else {
        const states = strips.map(s => layerIdx >= s.endL ? 0 : layerIdx >= s.endL - engraveLayers ? 2 : 1);
        enc = encodeStrips(states);
      }

      parts.push(buildGooLayerRec((layerIdx + 1) * lhMm, gooLayerExpo(layerIdx, botN, transN, botExpo, normExpo), layerIdx < botN ? botWaitS : waitS, gooLayerUV(layerIdx, botN, transN, botUvPct, uvPct), enc.rle, enc.chk));

      if (layerIdx === liftLayers) {
        onProg(0.55, "Encoding 1.0 / 1.5 / 2.0 mm flatness strips…");
        await new Promise(r => setTimeout(r, 0));
      }
    }
    parts.push(new Uint8Array([0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x44, 0x4c, 0x50, 0x00]));
    return new Blob(parts, {type: "application/octet-stream"});
  }

  window.awGenFlatnessGOO = async function (opts, doUpload, onProg) {
    const isB = !(opts && opts.run === "a");
    const plan = awFlatnessPlan(opts);
    const fname = doUpload
      ? (isB ? "_cfw_aw_flatness_B.goo" : "_cfw_aw_flatness_A.goo")
      : `AW_Flatness_${isB ? "B_ON" : "A_STD"}_${plan.lhUm}um.goo`;
    const blob = await buildAwFlatnessGOO(opts, onProg || (() => {}));
    if (!doUpload) {
      const a = document.createElement("a");
      a.href = URL.createObjectURL(blob);
      a.download = fname;
      a.click();
      setTimeout(() => URL.revokeObjectURL(a.href), 5000);
      return fname;
    }
    const file = new File([blob], fname, {type: "application/octet-stream"});
    const CHUNK = 1024 * 1024;
    if (onProg) onProg(0.70, `Uploading ${fname} (${(file.size / 1048576).toFixed(2)} MB)…`);
    const m = MD5();
    for (let o = 0; o < file.size; o += CHUNK)
      m.update(new Uint8Array(await file.slice(o, o + CHUNK).arrayBuffer()));
    const hash = m.hex(), uid = hex32();
    for (let off = 0; off < file.size; off += CHUNK) {
      const sl = file.slice(off, off + CHUNK);
      const fd = new FormData();
      fd.append("S-File-MD5", hash); fd.append("Check", "1"); fd.append("Offset", String(off));
      fd.append("Uuid", uid); fd.append("TotalSize", String(file.size));
      fd.append("File", sl, fname);
      const r = await fetch("/uploadFile/upload", {method: "POST", body: fd});
      if (!r.ok) throw new Error(`Upload failed (HTTP ${r.status})`);
    }
    for (let i = 0; i < 20; i++) {
      if ((await listDir(LOCAL.dir)).some(f => f.name === fname && f.size === file.size)) break;
      await new Promise(r => setTimeout(r, 300));
    }
    if (onProg) onProg(1, `Uploaded ${fname} — starting print…`);
    return fname;
  };

  // Initial render
  calCheckFit();
  calRecalcTimes();
  setTimeout(calLoadPrinterFiles, 1200);
})();
