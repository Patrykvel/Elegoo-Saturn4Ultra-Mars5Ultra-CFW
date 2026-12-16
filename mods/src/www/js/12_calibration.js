// ---------- Calibration Studio: 6-Zone LCD Test, STL Slicer, .goo Tiler & Smart Bottom-Label Engine ----------
(function () {
  const CAL_FILE = "_cfw_calibration.goo";
  const LAYOUTS = {
    1: {cols: 1, rows: 1},
    2: {cols: 2, rows: 1},
    3: {cols: 3, rows: 1},
    4: {cols: 2, rows: 2},
    6: {cols: 3, rows: 2}
  };

  const CAL = {
    n: 6,
    times: [1.6, 1.8, 2.0, 2.2, 2.4, 2.6],
    custom: false,
    mod: null,          // {kind:'stl'|'goo', name, wMm, dMm, hMm, stl?, goo?, l0?:{w,h,buf,rot90}, spot?}
    rot90: false,
    busy: false,
    profListSig: ""
  };

  function fmtExpo(t) {
    return (+t.toFixed(2)).toString();
  }

  function calTarget() {
    return window.SG_TARGET || {tid: "s4u12k_revB", name: "Saturn 4 Ultra 12K", lcdW: 11520, lcdH: 5120, zMax: 220, mmW: 218.88, mmH: 122.88, mirx: 1, miry: 1};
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
    if (run) {
      st.textContent = `Running 6-zone fade-out (step ${step}/${sq.n || 6}, UV ${lcd.uv || 0}%)…`;
    } else if (sq && sq.n === 6 && sq.got && sq.got.length === 6 && sq.got[0] > 0) {
      st.textContent = `Last run UV-on: ${sq.got.map(v => v.toFixed(2) + "s").join(" · ")}`;
    }
    const boxes = $("t6grid").querySelectorAll(".t6z");
    for (let i = 0; i < boxes.length; i++) boxes[i].classList.toggle("lit", run ? (i >= step - 1) : true);
    calSyncProfiles();
  };

  $("t6run").addEventListener("click", async () => {
    if (!confirm("Remove the resin vat before running the 6-zone UV screen test!\n\nContinue? (6 fields 1–6 will light up at 40% UV and fade out every 500 ms)")) return;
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
      const goos = items.filter(f => f.size > 0 && /\.goo$/i.test(f.name) && f.name !== CAL_FILE).sort((a, b) => a.name.localeCompare(b.name));
      sel.innerHTML = '<option value="">— or pick .goo from printer —</option>' +
        goos.map(f => `<option value="${esc(f.name)}">${esc(f.name)} (${(f.size / 1048576).toFixed(1)} MB)</option>`).join("");
      if (goos.some(f => f.name === prev)) sel.value = prev;
    } catch (e) {}
  }

  function calSyncProfiles() {
    const sel = $("calprof");
    if (!sel || typeof RP === "undefined") return;
    const sig = RP.list.map(p => p.name + ":" + p.rows.map(r => r.t).join(",")).join("|");
    if (sig === CAL.profListSig) return;
    CAL.profListSig = sig;
    const prev = sel.value;
    sel.innerHTML = '<option value="">Manual / Custom parameters</option>' +
      RP.list.map(p => `<option value="${esc(p.name)}">${esc(p.name)} (${p.rows.map(r => Math.round(+r.t * 1000) + "µm").join(", ")})</option>`).join("");
    if (RP.list.some(p => p.name === prev)) sel.value = prev;
  }

  function calApplyProfile(fromLhChange) {
    const sel = $("calprof"), warn = $("calprofwarn");
    const pname = sel.value;
    warn.hidden = true;
    if (!pname || typeof RP === "undefined") return;
    const p = RP.list.find(x => x.name === pname);
    if (!p || !p.rows.length) return;
    const lhUm = Math.round(parseDec($("callh").value) || 50);
    const locked = CAL.mod && CAL.mod.kind === "goo";
    let row = p.rows.find(r => Math.round(+r.t * 1000) === lhUm);
    if (!row) {
      const avail = p.rows.map(r => Math.round(+r.t * 1000) + " µm").join(", ");
      if (locked) {
        warn.textContent = `Profile "${p.name}" has no ${lhUm} µm entry (available: ${avail}). Using closest row — verify parameters manually.`;
        warn.hidden = false;
        row = p.rows.reduce((a, b) => Math.abs(+b.t * 1000 - lhUm) < Math.abs(+a.t * 1000 - lhUm) ? b : a);
      } else if (!fromLhChange) {
        row = p.rows[0];
        $("callh").value = Math.round(+row.t * 1000);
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
    tbl.innerHTML = CAL.times.map((t, i) =>
      `<div class="sg-cap calcell${i === mid ? " anchor" : ""}">` +
      `<span class="sg-cap-name">#${i + 1}${i === mid ? " <em>BASE</em>" : ""}</span>` +
      `<div class="sg-step">` +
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
    const szStep = $("callblszwrap") && $("callblszwrap").querySelector(".sg-step");
    if (szStep) szStep.classList.toggle("dis", !on);
    const mmStep = $("callbl") && $("callbl").closest(".sg-step");
    if (mmStep) mmStep.classList.toggle("dis", !on);
  }

  function calUpdateBanner() {
    const lh = Math.round(parseDec($("callh").value) || 50);
    const tabMm = calTabMm();
    const totalL = CAL.mod ? (CAL.mod.kind === "stl" ? Math.max(1, Math.ceil(CAL.mod.hMm / (lh / 1000))) : CAL.mod.goo.layers.length) : 0;
    $("calban").textContent = (totalL ? `${totalL} layers · ` : "") +
      (tabMm > 0 ? `side nameplate tab ${tabMm} mm (+0.80 mm raised text)` : "nameplate tab OFF") +
      ` · ✓ ${CAL.n} zone${CAL.n > 1 ? "s" : ""} active`;
  }

  // ---------- Fit Check (2 mm margin to every zone edge, including side nameplate tab) ----------
  function calTabDims(mw, md, tabMm) {
    if (tabMm <= 0) return {twMm: mw, tdMm: md, side: "none"};
    return mw >= md ? {twMm: mw, tdMm: md + tabMm, side: "bottom"} : {twMm: mw + tabMm, tdMm: md, side: "right"};
  }

  function calCheckFit() {
    const tgt = calTarget();
    $("calplateinfo").textContent = `${tgt.mmW.toFixed(1)}×${tgt.mmH.toFixed(1)} mm (${tgt.lcdW}×${tgt.lcdH})`;
    const warn = $("calfitwarn");
    const btns = $("calcnt").querySelectorAll("button[data-n]");
    if (!CAL.mod) {
      for (const b of btns) b.disabled = false;
      warn.hidden = true;
      $("calprint").disabled = $("calup").disabled = true;
      return;
    }
    const tabMm = calTabMm();
    const d0 = calTabDims(CAL.mod.wMm, CAL.mod.dMm, tabMm);
    const d90 = calTabDims(CAL.mod.dMm, CAL.mod.wMm, tabMm);
    const fits = {};
    let maxFit = 0;
    for (const n of [1, 2, 3, 4, 6]) {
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
      b.title = fits[n] ? `${n} tiles (fits with ≥2 mm margin)` : `Model + tab (${d0.twMm.toFixed(1)}×${d0.tdMm.toFixed(1)} mm) is too large for ${n} zones with 2 mm margin`;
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
    if (maxFit < 6) {
      warn.textContent = `Model + tab fits up to ${maxFit} tile${maxFit > 1 ? "s" : ""} (2 mm zone margin). Larger layouts disabled.`;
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
    }
    return {nTri, tris, zMin, zMax, wMm: maxX - minX, dMm: maxY - minY, hMm: maxZ - minZ};
  }

  // Exact scanline even-odd STL slicer for 1 tile at zMm -> Uint8Array(tw*th) of 0/1
  function sliceSTLLayer(stl, zMm, tw, th, pxX, pxY, rot90, out) {
    out.fill(0);
    const halfW = tw * pxX * 0.5, halfH = th * pxY * 0.5;
    const rows = new Array(th);
    const {nTri, tris, zMin, zMax} = stl;
    const segs = [];
    for (let t = 0; t < nTri; t++) {
      if (zMm < zMin[t] || zMm >= zMax[t]) continue;
      const b = t * 9;
      const pts = [];
      for (let e = 0; e < 3; e++) {
        const i0 = b + e * 3, i1 = b + ((e + 1) % 3) * 3;
        const za = tris[i0 + 2], zb = tris[i1 + 2];
        if ((za <= zMm && zb > zMm) || (zb <= zMm && za > zMm)) {
          const f = (zMm - za) / (zb - za);
          const x = tris[i0] + f * (tris[i1] - tris[i0]);
          const y = tris[i0 + 1] + f * (tris[i1 + 1] - tris[i0 + 1]);
          pts.push(rot90 ? -y : x, rot90 ? x : y);
        }
      }
      if (pts.length === 4) segs.push(pts[0], pts[1], pts[2], pts[3]);
    }
    for (let s = 0; s < segs.length; s += 4) {
      let x0 = (segs[s] + halfW) / pxX - 0.5, y0 = (segs[s + 1] + halfH) / pxY - 0.5;
      let x1 = (segs[s + 2] + halfW) / pxX - 0.5, y1 = (segs[s + 3] + halfH) / pxY - 0.5;
      if (y0 === y1) continue;
      if (y0 > y1) { let t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
      const py0 = Math.max(0, Math.ceil(y0)), py1 = Math.min(th - 1, Math.floor(y1));
      const inv = (x1 - x0) / (y1 - y0);
      for (let py = py0; py <= py1; py++) {
        if (!rows[py]) rows[py] = [];
        rows[py].push(x0 + (py - y0) * inv);
      }
    }
    for (let py = 0; py < th; py++) {
      const xs = rows[py];
      if (!xs || xs.length < 2) continue;
      xs.sort((a, b) => a - b);
      const ro = py * tw;
      for (let i = 0; i + 1 < xs.length; i += 2) {
        const a = Math.max(0, Math.ceil(xs[i])), b = Math.min(tw - 1, Math.floor(xs[i + 1]));
        for (let x = a; x <= b; x++) out[ro + x] = 1;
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
    gooWalkRuns(goo.u8, L.off + 1, L.off + L.len - 1, (px, run, val) => {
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
    });
  }

  // ---------- Side Nameplate Tab Engine (raised text printed on normal layers above bottom/transition) ----------
  const LBL_FONT_STACK = '"SF Pro Rounded", "Arial Rounded MT Bold", "Nunito", "Varela Round", ui-rounded, system-ui, -apple-system, sans-serif';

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
    const scalePct = Math.max(60, Math.min(140, parseDec($("callblsz") && $("callblsz").value) || 100)) / 100;
    const textW = vertical ? tabHMm : tabWMm;
    const textH = vertical ? tabWMm : tabHMm;
    ctx.save();
    if (!vertical) {
      ctx.scale(tabW / textW, tabH / textH);
    } else {
      ctx.translate(tabW, 0);
      ctx.rotate(Math.PI / 2);
      ctx.scale(tabH / textW, tabW / textH);
    }
    const fontH = textH * 0.37 * scalePct;
    ctx.font = `700 ${fontH.toFixed(3)}px ${LBL_FONT_STACK}`;
    ctx.fillStyle = "#fff";
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    const maxW = textW * 0.90;
    ctx.fillText(line1, textW * 0.5, textH * 0.30, maxW);
    const fontH2 = textH * 0.28 * scalePct;
    ctx.font = `600 ${fontH2.toFixed(3)}px ${LBL_FONT_STACK}`;
    ctx.fillText(line2, textW * 0.5, textH * 0.72, maxW);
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
    const tabPxX = td.side === "right" ? Math.round(tabMm / pxX) : 0;
    const tabPxY = td.side === "bottom" ? Math.round(tabMm / pxY) : 0;
    const ovlX = Math.max(1, Math.round(0.1 / pxX)), ovlY = Math.max(1, Math.round(0.1 / pxY));
    // Find exact contacting flat edge span [seam0..seam1] and true Layer 0 outer edgeMax
    let seam0 = 0, seam1 = (td.side === "bottom" ? tw : th) - 1;
    let edgeMax = (td.side === "bottom" ? th : tw) - 1;
    if (tabMm > 0 && td.side !== "none") {
      let lo = Infinity, hi = -1;
      if (td.side === "bottom") {
        let em = -1;
        for (let y = th - 1; y >= 0 && em < 0; y--) {
          const ro = y * tw;
          for (let x = 0; x < tw; x++) if (buf[ro + x]) { em = y; break; }
        }
        if (em >= 0) {
          edgeMax = em;
          for (let x = 0; x < tw; x++) {
            for (let y = Math.max(0, em - 2); y <= em; y++) if (buf[y * tw + x]) { if (x < lo) lo = x; hi = x; break; }
          }
          const ins = Math.round(0.4 / pxX);
          if (hi - lo > ins * 2 + 20) { lo += ins; hi -= ins; }
        }
      } else {
        let em = -1;
        for (let x = tw - 1; x >= 0 && em < 0; x--) {
          for (let y = 0; y < th; y++) if (buf[y * tw + x]) { em = x; break; }
        }
        if (em >= 0) {
          edgeMax = em;
          for (let y = 0; y < th; y++) {
            for (let x = Math.max(0, em - 2); x <= em; x++) if (buf[y * tw + x]) { if (y < lo) lo = y; hi = y; break; }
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
        } else {
          const x0 = Math.max(0, tw - ovlX);
          for (let y = seam0; y <= seam1; y++) { const ro = y * tw; for (let x = x0; x < tw; x++) { lit += b[ro + x]; tot++; } }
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
    CAL.mod.l0 = {tw, th, buf, rot90: CAL.rot90, side: td.side, tabMm, tabPxX, tabPxY, ovlX, ovlY, edgeMax, seam0, seam1, seamLen, edgeMm};
  }

  // Test if (lx, ly) inside the tab base (including overlap) is inside the rounded-outer-corner tab silhouette (R = 2.0 mm)
  function tabInRounded(lx, ly, tw, th, side, tabPxX, tabPxY, seam0, seam1, rX, rY) {
    if (side === "bottom") {
      if (lx < seam0 || lx > seam1) return false;
      const yMax = th + tabPxY - 1;
      if (ly > yMax) return false;
      const dy = ly - (yMax - rY);
      if (dy > 0) {
        const dxL = (seam0 + rX) - lx, dxR = lx - (seam1 - rX);
        const dx = dxL > 0 ? dxL : (dxR > 0 ? dxR : 0);
        if (dx > 0 && (dx * dx) / (rX * rX) + (dy * dy) / (rY * rY) > 1.0) return false;
      }
      return true;
    } else {
      if (ly < seam0 || ly > seam1) return false;
      const xMax = tw + tabPxX - 1;
      if (lx > xMax) return false;
      const dx = lx - (xMax - rX);
      if (dx > 0) {
        const dyT = (seam0 + rY) - ly, dyB = ly - (seam1 - rY);
        const dy = dyT > 0 ? dyT : (dyB > 0 ? dyB : 0);
        if (dy > 0 && (dx * dx) / (rX * rX) + (dy * dy) / (rY * rY) > 1.0) return false;
      }
      return true;
    }
  }

  function calDrawPreviews() {
    const cv = $("calcv"), ctx = cv.getContext("2d");
    const W = cv.width, H = cv.height;
    const tgt = calTarget(), lo = LAYOUTS[CAL.n];
    ctx.fillStyle = "#090c12"; ctx.fillRect(0, 0, W, H);
    const pad = 18, pw = W - pad * 2, ph = H - pad * 2;
    ctx.strokeStyle = "rgba(148,163,184,.24)"; ctx.lineWidth = 1.5;
    ctx.setLineDash([5, 4]); ctx.strokeRect(pad, pad, pw, ph); ctx.setLineDash([]);

    const zw = pw / lo.cols, zh = ph / lo.rows;
    const mid = Math.floor((CAL.n - 1) / 2);

    // Pre-build a miniature Layer 0 silhouette canvas if a model is loaded
    let silNorm = null, silBase = null;
    if (CAL.mod && CAL.mod.l0) {
      const {tw, th, buf} = CAL.mod.l0;
      const mw = CAL.rot90 ? CAL.mod.dMm : CAL.mod.wMm;
      const md = CAL.rot90 ? CAL.mod.wMm : CAL.mod.dMm;
      const sw = Math.max(24, Math.round((mw / tgt.mmW) * pw));
      const sh = Math.max(24, Math.round((md / tgt.mmH) * ph));
      const mkSil = (r, g, b) => {
        const c = document.createElement("canvas"); c.width = sw; c.height = sh;
        const cx = c.getContext("2d"), im = cx.createImageData(sw, sh);
        for (let y = 0; y < sh; y++) {
          const sy = Math.min(th - 1, Math.floor(y * th / sh)) * tw;
          for (let x = 0; x < sw; x++) {
            const sx = Math.min(tw - 1, Math.floor(x * tw / sw));
            if (buf[sy + sx]) {
              const k = (y * sw + x) * 4;
              im.data[k] = r; im.data[k + 1] = g; im.data[k + 2] = b; im.data[k + 3] = 210;
            }
          }
        }
        cx.putImageData(im, 0, 0);
        return c;
      };
      silNorm = mkSil(56, 84, 118);
      silBase = mkSil(180, 125, 36);
    }

    for (let i = 0; i < CAL.n; i++) {
      const col = i % lo.cols, row = Math.floor(i / lo.cols);
      const x = pad + col * zw, y = pad + row * zh;
      ctx.strokeStyle = "rgba(148,163,184,.16)"; ctx.setLineDash([4, 4]);
      ctx.strokeRect(x, y, zw, zh); ctx.setLineDash([]);

      const isBase = i === mid;
      const mw = CAL.mod ? (CAL.rot90 ? CAL.mod.dMm : CAL.mod.wMm) : tgt.mmW / lo.cols * 0.64;
      const md = CAL.mod ? (CAL.rot90 ? CAL.mod.wMm : CAL.mod.dMm) : tgt.mmH / lo.rows * 0.64;
      const rw = Math.max(28, (mw / tgt.mmW) * pw), rh = Math.max(28, (md / tgt.mmH) * ph);
      const rx = x + (zw - rw) * 0.5, ry = y + (zh - rh) * 0.5;

      if (isBase) {
        ctx.save();
        ctx.shadowColor = "rgba(245,158,11,.45)"; ctx.shadowBlur = 16;
        ctx.strokeStyle = "rgba(245,158,11,.9)"; ctx.lineWidth = 2;
        ctx.strokeRect(rx - 2, ry - 2, rw + 4, rh + 4);
        ctx.restore();
      }
      if (silNorm) {
        ctx.drawImage(isBase ? silBase : silNorm, rx, ry, rw, rh);
        ctx.strokeStyle = isBase ? "rgba(245,158,11,.85)" : "rgba(148,163,184,.35)";
        ctx.lineWidth = 1;
        ctx.strokeRect(rx, ry, rw, rh);
      } else {
        ctx.fillStyle = isBase ? "rgba(245,158,11,.18)" : "rgba(56,189,248,.12)";
        ctx.strokeStyle = isBase ? "rgba(245,158,11,.85)" : "rgba(148,163,184,.35)";
        ctx.lineWidth = 1.5;
        ctx.fillRect(rx, ry, rw, rh); ctx.strokeRect(rx, ry, rw, rh);
      }

      // High-contrast badge centered on each tile: small #N on top, big bold exposure time as hero
      const bw = 96, bh = 54, bx = x + (zw - bw) * 0.5, by = y + (zh - bh) * 0.5;
      ctx.fillStyle = "rgba(9,12,18,.90)";
      ctx.strokeStyle = isBase ? "rgba(245,158,11,.85)" : "rgba(148,163,184,.42)";
      ctx.lineWidth = 1.5;
      ctx.beginPath(); ctx.roundRect(bx, by, bw, bh, 8); ctx.fill(); ctx.stroke();

      ctx.fillStyle = isBase ? "#fbbf24" : "#94a3b8";
      ctx.font = "700 13px system-ui, sans-serif"; ctx.textAlign = "center"; ctx.textBaseline = "middle";
      ctx.fillText(isBase ? `#${i + 1} · BASE` : `#${i + 1}`, x + zw * 0.5, by + 14);
      ctx.fillStyle = isBase ? "#fde68a" : "#ffffff";
      ctx.font = "700 21px system-ui, sans-serif";
      ctx.fillText(`${(CAL.times[i] || 2).toFixed(2)} s`, x + zw * 0.5, by + 36);
    }

    // Side Nameplate Tab top-down preview canvas (shows model + attached tab + raised text)
    const lcv = $("callblcv"), lctx = lcv.getContext("2d");
    const LW = lcv.width, LH = lcv.height;
    lctx.fillStyle = "#090c12"; lctx.fillRect(0, 0, LW, LH);
    if (!CAL.mod || !CAL.mod.l0) {
      const tabOn = !$("callblon") || $("callblon").checked;
      lctx.fillStyle = "#64748b"; lctx.font = "13px system-ui, sans-serif"; lctx.textAlign = "center"; lctx.textBaseline = "middle";
      lctx.fillText(tabOn ? "Load an .stl or .goo calibration model to preview the attached Side Nameplate Tab" : "Side Nameplate Tab generation is OFF", LW / 2, LH / 2);
      $("callblinfo").textContent = tabOn ? "No model" : "OFF";
      return;
    }
    const {tw, th, buf, side, tabMm, tabPxX, tabPxY} = CAL.mod.l0;
    const pxX = tgt.mmW / tgt.lcdW, pxY = tgt.mmH / tgt.lcdH;
    const fullW = tw + tabPxX, fullH = th + tabPxY;
    const scale = Math.min((LW - 32) / fullW, (LH - 28) / fullH);
    const dw = Math.max(1, Math.round(fullW * scale)), dh = Math.max(1, Math.round(fullH * scale));
    const ox = (LW - dw) >> 1, oy = (LH - dh) >> 1;

    // Draw model Layer 0 top-down (Y-flipped to match physical top-down view of finished print)
    const mwPx = Math.max(1, Math.round(tw * scale)), mhPx = Math.max(1, Math.round(th * scale));
    const modOy = side === "bottom" ? oy + (dh - mhPx) : oy;
    const img = lctx.createImageData(mwPx, mhPx);
    for (let y = 0; y < mhPx; y++) {
      const sy = (th - 1 - Math.min(th - 1, Math.floor(y / scale))) * tw;
      for (let x = 0; x < mwPx; x++) {
        const sx = Math.min(tw - 1, Math.floor(x / scale));
        const lit = buf[sy + sx];
        const k = (y * mwPx + x) * 4;
        img.data[k] = lit ? 165 : 13; img.data[k + 1] = lit ? 178 : 17; img.data[k + 2] = lit ? 196 : 25; img.data[k + 3] = 255;
      }
    }
    lctx.putImageData(img, ox, modOy);

    if (tabMm > 0 && side !== "none") {
      const {seam0, seam1, seamLen} = CAL.mod.l0;
      const rPx = Math.max(4, Math.round(2.0 / pxX * scale));
      let rx, ry, rw, rh, rad;
      if (side === "right") {
        rx = ox + mwPx - 1;
        ry = oy + Math.round((th - 1 - seam1) * scale);
        rw = Math.max(12, dw - mwPx + 1);
        rh = Math.max(12, Math.round(seamLen * scale));
        rad = [0, rPx, rPx, 0];
      } else {
        rx = ox + Math.round(seam0 * scale);
        ry = oy;
        rw = Math.max(12, Math.round(seamLen * scale));
        rh = Math.max(12, dh - mhPx + 1);
        rad = [rPx, rPx, 0, 0];
      }
      lctx.fillStyle = "#334155";
      lctx.strokeStyle = "rgba(245,158,11,.85)"; lctx.lineWidth = 1.25;
      lctx.beginPath(); lctx.roundRect(rx, ry, rw, rh, rad); lctx.fill(); lctx.stroke();

      // Draw crisp top-down preview of the raised embossed text (Y-flipped back to physical top-down view)
      const {l1, l2} = calTabInfo(0);
      const tabW = side === "right" ? tabPxX : seamLen, tabH = side === "bottom" ? tabPxY : seamLen;
      const mask = makeTabTextMask(tabW, tabH, tabW * pxX, tabH * pxY, side === "right", l1, l2);
      const tImg = lctx.createImageData(rw, rh);
      for (let y = 0; y < rh; y++) {
        const sy = (tabH - 1 - Math.min(tabH - 1, Math.floor(y * tabH / rh))) * tabW;
        for (let x = 0; x < rw; x++) {
          const sx = Math.min(tabW - 1, Math.floor(x * tabW / rw));
          const k = (y * rw + x) * 4;
          if (mask[sy + sx]) { tImg.data[k] = 252; tImg.data[k + 1] = 211; tImg.data[k + 2] = 77; tImg.data[k + 3] = 255; }
        }
      }
      lctx.putImageData(tImg, rx, ry);
      const em = CAL.mod.l0.edgeMm || 0.75;
      $("callblinfo").textContent = `${tabMm} mm ${side} tab · wall ${em.toFixed(2)} mm + 0.80 mm text`;
    } else {
      $("callblinfo").textContent = "Side nameplate tab OFF (0 mm)";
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

  async function buildCalibrationGOO(onProg) {
    const tgt = calTarget();
    const {lcdW, lcdH, mmW, mmH, zMax} = tgt;
    const pxX = mmW / lcdW, pxY = mmH / lcdH;
    const lhUm = Math.round(parseDec($("callh").value) || 50), lhMm = lhUm / 1000;
    const botExpo = parseDec($("calbot").value) || 25;
    const botN = Math.max(1, Math.round(parseDec($("calbotn").value) || 4));
    const transN = Math.max(0, Math.round(parseDec($("caltrn").value) || 6));
    const waitS = Math.max(0, parseDec($("calwait").value) || 2.0);
    const uvPct = Math.max(30, Math.min(100, Math.round(parseDec($("caluv").value) || 100)));
    const pwm = Math.round(uvPct * 255 / 100);
    const maxExpo = Math.max(...CAL.times);
    const {tw, th, side, tabMm, tabPxX, tabPxY, ovlX, ovlY, edgeMax, seam0, seam1, seamLen, edgeMm} = CAL.mod.l0;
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
    const tabW = side === "right" ? tabPxX : seamLen, tabH = side === "bottom" ? tabPxY : seamLen;
    for (let i = 0; i < CAL.n; i++) {
      const col = i % lo.cols, row = Math.floor(i / lo.cols);
      const ox = col * zwPx + ((zwPx - fullW) >> 1);
      const oy = row * zhPx + ((zhPx - fullH) >> 1);
      const {l1, l2} = calTabInfo(i);
      const tmask = (tabMm > 0 && side !== "none") ? makeTabTextMask(tabW, tabH, tabW * pxX, tabH * pxY, side === "right", l1, l2) : null;
      tiles.push({i, col, row, ox, oy, tmask});
    }

    // Build V3.0 file header (0x2FB95 bytes)
    const HDR_SZ = 0x2fb95;
    const hdr = new Uint8Array(HDR_SZ), hdv = new DataView(hdr.buffer);
    writeStr(hdr, 0, 5, "V3.0");
    hdr.set([0x07, 0x00, 0x00, 0x00, 0x44, 0x4c, 0x50, 0x00], 4);
    writeStr(hdr, 0x0c, 32, "CFW Calibration Studio");
    writeStr(hdr, 0x2c, 24, "1.36");
    writeStr(hdr, 0x44, 24, new Date().toISOString().slice(0, 23));
    const gooMachine = /^m5u_/i.test(tgt.tid) ? "Elegoo Mars 5 Ultra" : /^s4u16k_/i.test(tgt.tid) ? "Elegoo Saturn 4 Ultra 16K" : "Elegoo Saturn 4 Ultra";
    writeStr(hdr, 0x5c, 32, gooMachine);
    writeStr(hdr, 0x7c, 32, gooMachine);
    writeStr(hdr, 0x9c, 32, $("calprof").value || "Calibration");
    hdv.setUint16(0xbc, 0, false); hdv.setUint16(0xbe, 0, false); hdv.setUint16(0xc0, 0, false);
    hdr.set(makeRGB565Thumb($("calcv"), 116, 116), 0xc2);
    hdr[0x69e2] = 0x0d; hdr[0x69e3] = 0x0a;
    hdr.set(makeRGB565Thumb($("calcv"), 290, 290), 0x69e4);
    hdr[0x2faec] = 0x0d; hdr[0x2faed] = 0x0a;
    hdv.setUint32(0x2faee, totalLayers, false);
    hdv.setUint16(0x2faf2, lcdW, false); hdv.setUint16(0x2faf4, lcdH, false);
    hdr[0x2faf6] = 0; hdr[0x2faf7] = 1;
    hdv.setFloat32(0x2faf8, mmW, false); hdv.setFloat32(0x2fafc, mmH, false); hdv.setFloat32(0x2fb00, zMax, false);
    hdv.setFloat32(0x2fb04, lhMm, false);
    hdv.setFloat32(0x2fb08, maxExpo, false);
    hdr[0x2fb0c] = 1;
    hdv.setFloat32(0x2fb19, waitS, false); // bottom_after_retract
    hdv.setFloat32(0x2fb25, waitS, false); // after_retract
    hdv.setFloat32(0x2fb29, botExpo, false);
    hdv.setUint32(0x2fb2d, botN, false);
    hdv.setUint16(0x2fb71, pwm, false); hdv.setUint16(0x2fb73, pwm, false);
    hdv.setUint32(0x2fb76, Math.round(totalLayers * (maxExpo + waitS + 4)), false);
    writeStr(hdr, 0x2fb86, 8, "USD");
    hdv.setUint32(0x2fb8e, HDR_SZ, false);
    hdr[0x2fb92] = 1;
    hdv.setUint16(0x2fb93, transN, false);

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
          if (ly < th) {
            const sOff = ly * tw;
            const x0 = Math.max(0, ti.ox), x1 = Math.min(lcdW, ti.ox + tw);
            for (let x = x0; x < x1; x++) if (baseTile[sOff + (x - ti.ox)]) rowPix[x] = 1;
          }
          // 2) Side nameplate tab (rounded outer corners R=2mm, 0.1mm fusion into Layer 0 edgeMax)
          if (tabMode === 1) {
            if (side === "bottom" && ly >= edgeMax - ovlY && ly < fullH) {
              const x0 = Math.max(0, ti.ox + seam0), x1 = Math.min(lcdW, ti.ox + seam1 + 1);
              for (let x = x0; x < x1; x++) if (tabInRounded(x - ti.ox, ly, tw, th, side, tabPxX, tabPxY, seam0, seam1, rX, rY)) rowPix[x] = 1;
            } else if (side === "right" && ly >= seam0 && ly <= seam1) {
              const x0 = Math.max(0, ti.ox + edgeMax - ovlX), x1 = Math.min(lcdW, ti.ox + fullW);
              for (let x = x0; x < x1; x++) if (tabInRounded(x - ti.ox, ly, tw, th, side, tabPxX, tabPxY, seam0, seam1, rX, rY)) rowPix[x] = 1;
            }
          } else if (tabMode === 2 && ti.tmask) {
            if (side === "bottom" && ly >= th && ly < fullH) {
              const mOff = (ly - th) * tabW;
              const x0 = Math.max(0, ti.ox + seam0), x1 = Math.min(lcdW, ti.ox + seam1 + 1);
              for (let x = x0; x < x1; x++) if (ti.tmask[mOff + (x - ti.ox - seam0)]) rowPix[x] = 1;
            } else if (side === "right" && ly >= seam0 && ly <= seam1) {
              const mOff = (ly - seam0) * tabW;
              const x0 = Math.max(0, ti.ox + tw), x1 = Math.min(lcdW, ti.ox + fullW);
              for (let x = x0; x < x1; x++) if (ti.tmask[mOff + (x - ti.ox - tw)]) rowPix[x] = 1;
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

      let sum = 0;
      for (let i = 0; i < rle.length; i++) sum = (sum + rle[i]) & 0xff;
      const chk = (~sum) & 0xff;
      const dataSize = 1 + rle.length + 1;
      const rec = new Uint8Array(70 + dataSize + 2), rdv = new DataView(rec.buffer);
      rdv.setFloat32(6, (L + 1) * lhMm, false);
      let lexpo = maxExpo;
      if (L < botN) lexpo = botExpo;
      else if (transN > 0 && L < botN + transN) lexpo = botExpo - (botExpo - maxExpo) * ((L - botN + 1) / (transN + 1));
      rdv.setFloat32(10, lexpo, false);
      rdv.setFloat32(26, waitS, false);
      rdv.setUint16(62, pwm, false);
      rec[64] = 0x0d; rec[65] = 0x0a;
      rdv.setUint32(66, dataSize, false);
      rec[70] = 0x55;
      rec.set(rle, 71);
      rec[71 + rle.length] = chk;
      rec[72 + rle.length] = 0x0d; rec[73 + rle.length] = 0x0a;
      parts.push(rec);
    }
    // End-of-file trailer (Elegoo .goo V3.0 exact 11-byte magic)
    parts.push(new Uint8Array([0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x44, 0x4c, 0x50, 0x00]));
    return new Blob(parts, {type: "application/octet-stream"});
  }

  // ---------- Upload & Arm ----------
  async function calUploadBlob(blob, onProg) {
    const file = new File([blob], CAL_FILE, {type: "application/octet-stream"});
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
      fd.append("File", sl, CAL_FILE);
      const r = await fetch("/uploadFile/upload", {method: "POST", body: fd});
      if (!r.ok) throw new Error(`Upload failed (HTTP ${r.status})`);
      onProg(Math.min(0.92, (off + sl.size) / file.size * 0.92), `Uploading ${CAL_FILE} (${Math.round(Math.min(100, (off + sl.size) / file.size * 100))}%)…`);
    }
    for (let i = 0; i < 20; i++) {
      if ((await listDir(LOCAL.dir)).some(f => f.name === CAL_FILE && f.size === file.size)) break;
      await new Promise(r => setTimeout(r, 300));
    }
  }

  async function calRun(andPrint) {
    if (!CAL.mod || CAL.busy) return;
    if (!AUTH.tok) { loginAsk(); return toast("Log in first to configure Multi Exposure", true); }
    if (andPrint && curStatus() !== 0) return toast("Printer is not idle", true);
    CAL.busy = true;
    $("calprint").disabled = $("calup").disabled = true;
    $("calprog").hidden = false;
    $("calpill").textContent = "Working…";
    const setP = (f, txt) => { $("calprogtxt").textContent = txt; $("calprogbar").style.width = Math.round(f * 100) + "%"; };
    try {
      calComputeL0();
      const blob = await buildCalibrationGOO(setP);
      await calUploadBlob(blob, setP);
      setP(0.95, "Arming Multi Exposure zones on printer…");
      const tgt = calTarget();
      await cmd("expo off");
      if (CAL.n === 1) {
        await cmd("mx off");
      } else if (CAL.n === 2 || CAL.n === 4) {
        const t = CAL.n === 2 ? [CAL.times[0], CAL.times[1], CAL.times[0], CAL.times[1]] : CAL.times.slice(0, 4);
        await cmd(`mx set ${t.map(v => v.toFixed(3)).join(" ")} ${tgt.mirx} ${tgt.miry}`);
        await cmd("mx from 1");
        await cmd("mx on");
      } else {
        const t = CAL.n === 3 ? [CAL.times[0], CAL.times[1], CAL.times[2], CAL.times[0], CAL.times[1], CAL.times[2]] : CAL.times.slice(0, 6);
        await cmd(`mx set6 ${t.map(v => v.toFixed(3)).join(" ")} ${tgt.mirx} ${tgt.miry}`);
        await cmd("mx from 1");
        await cmd("mx on");
      }
      if (andPrint) {
        setP(0.97, "Waiting for printer to finish transfer…");
        let started = false, lastErr = null;
        for (let attempt = 0; attempt < 6; attempt++) {
          await new Promise(r => setTimeout(r, attempt === 0 ? 2000 : 1500));
          setP(0.98, attempt === 0 ? "Starting calibration print…" : `Waiting for printer ready (${attempt + 1}/6)…`);
          try {
            await sdcpAck(128, {Filename: "/local/" + CAL_FILE, StartLayer: 0});
            started = true;
            break;
          } catch (e1) {
            lastErr = e1;
          }
        }
        if (!started) throw lastErr || new Error("the printer refused to start");
        toast(`Calibration print started (${CAL.n} tiles)!`);
      } else {
        toast(`Uploaded ${CAL_FILE} & armed ${CAL.n}-zone Multi Exposure`);
      }
      setP(1, andPrint ? "Print started!" : `Ready: ${CAL_FILE} uploaded & zones armed.`);
      $("calpill").textContent = andPrint ? "Printing" : "Armed";
    } catch (e) {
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
      } else if (/\.goo$/i.test(name)) {
        const goo = parseGOO(buf);
        CAL.mod = {kind: "goo", name, wMm: goo.wMm, dMm: goo.dMm, hMm: goo.hMm, goo};
        $("callh").value = Math.round(goo.layerH * 1000);
        $("callh").disabled = true;
        $("callhlock").hidden = false;
        if (goo.botExpo > 0) $("calbot").value = goo.botExpo.toFixed(1);
        if (goo.botLayers > 0) $("calbotn").value = goo.botLayers;
        if (goo.transLayers >= 0) $("caltrn").value = goo.transLayers;
        $("calmodname").textContent = name;
        $("calmodinfo").textContent = `${goo.wMm.toFixed(1)} × ${goo.dMm.toFixed(1)} × ${goo.hMm.toFixed(1)} mm · ${goo.layers.length} layers @ ${Math.round(goo.layerH * 1000)} µm`;
      } else {
        throw new Error("Unsupported file type (use .stl or .goo)");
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
      const r = await fetch(`${HELPER}/api/pfile?name=${encodeURIComponent(name)}`, {cache: "no-store"});
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      await calLoadBuffer(name, await r.arrayBuffer());
    } catch (err) {
      $("calpill").textContent = "Error";
      toast("Fetch printer .goo: " + err.message, true);
    }
  });

  $("calpref").addEventListener("click", calLoadPrinterFiles);
  $("calprof").addEventListener("change", () => calApplyProfile(false));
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
  $("callblsz").addEventListener("input", () => { calUpdateBanner(); calDrawPreviews(); });
  for (const id of ["calwait", "caluv"]) $(id).addEventListener("input", () => { calDrawPreviews(); });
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
    g.style.gridTemplateColumns = `repeat(${lo.cols}, 1fr)`;
    let html = "";
    for (let i = 0; i < CAL.n; i++) {
      const on = (scMask >> i) & 1;
      html += `<button type="button" class="calscz${on ? " on" : ""}" data-zi="${i}">Zone #${i + 1}</button>`;
    }
    g.innerHTML = html;
    $("calscrun").disabled = scMask === 0;
  }
  $("calscopen").addEventListener("click", () => {
    const b = $("calscbox");
    b.hidden = !b.hidden;
    if (!b.hidden) scRenderGrid();
  });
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
    if (!confirm(`Spot-clean zone(s) ${sel.join(", ")} at 100% UV for ${secs} s?\n\nTip: place a scrap support in a corner of each selected zone to peel easily.`)) return;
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

  // Initial render
  calRecalcTimes();
  setTimeout(calLoadPrinterFiles, 1200);
})();
