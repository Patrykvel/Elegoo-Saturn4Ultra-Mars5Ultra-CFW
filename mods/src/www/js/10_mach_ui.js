// ---------- machine settings file ----------
const MS_FILE = "/media/mmcblk0p1/machine_param_ref.bin", MS_BAK = "/media/mmcblk0p2/sglog/machine_backups/";
// gcode line -> setting, saved (machine_param_ref.bin) and live (libsgtap sgmach.c). Names, ranges = sgmach.c, machlib.tcl
const MSET = [
  {g: "6", l: "A", key: "i_hold", name: "X hold current", code: "I6 A", lo: 0, hi: 31},
  {g: "6", l: "B", key: "i_run", name: "X run current", code: "I6 B", lo: 0, hi: 31},
  {g: "6", l: "P", key: "i_change_interval", name: "Current change step", code: "I6 P", lo: 1, hi: 31},
  {g: "6", l: "R", key: "i_change_time", name: "Current change interval (ms)", code: "I6 R", lo: 100, hi: 10000},
  {g: "6", l: "F", key: "z_i_hold", name: "Z hold current", code: "I6 F", lo: 0, hi: 31},
  {g: "6", l: "S", key: "z_i_run", name: "Z run current", code: "I6 S", lo: 0, hi: 31},
  {g: "205", l: "E", key: "sg_leveing_ths", name: "Levelling force", code: "I205 E", lo: 1000, hi: 40000},
  {g: "206", l: "C", key: "sg_foregin_triger_ths", name: "Foreign matter limit", code: "I206 C", lo: 1500, hi: 48000, note: "must stay above the level target"},
  {g: "212", l: "A", key: "before_n_layer_x_time_slow_mode", name: "X move time, slow, first N layers (ms)", code: "I212 A", lo: 0, hi: 60000},
  {g: "212", l: "B", key: "after_n_layer_x_time_slow_mode", name: "X move time, slow, after N layers (ms)", code: "I212 B", lo: 0, hi: 60000},
  {g: "212", l: "C", key: "before_n_layer_x_time_fast_mode", name: "X move time, fast, first N layers (ms)", code: "I212 C", lo: 0, hi: 60000},
  {g: "212", l: "D", key: "after_n_layer_x_time_fast_mode", name: "X move time, fast, after N layers (ms)", code: "I212 D", lo: 0, hi: 60000},
];
// Tilt card profile = I200 letters in the order of live.json tilt.prof, N = I201 E (applied through the Tilt card's command)
const MTILT = "ABCDEFSPRTXY";
const MTN = {A: "return speed 1", B: "return speed 2", C: "release speed 1", D: "release speed 2", E: "return stage angle", F: "release stage angle"};
const mtName = l => { const i = MTILT.indexOf(l); return `Tilt ${i < 6 ? "first N layers" : "after N layers"}: ${MTN["ABCDEF"[i % 6]]} (${"EFXY".includes(l) ? "°" : "°/s"})`; };
const mtValid = (l, v) => v === Math.round(v) && ("EFXY".includes(l) ? (v === 0 || (v >= 10 && v <= 120 && v % 2 === 0)) : (v >= 10 && v <= 144 && v % 2 === 0));
const MS = {file: "", parsed: null, rows: [], sel: new Set(), all: false, saved: null, busy: false, open: false, qdirty: false, qbusy: false, zdirty: false, zbusy: false, zmode: 1};
const msKg = v => {
  const k = Math.abs(L && L.k ? L.k : sgDefaultK());
  if (!Number.isFinite(v) || !k) return "";
  const cal = L && L.cal && L.cal.done;
  return `≈ ${(v / (10 * k)).toFixed(2)} kg${cal ? "" : " (uncal. k)"}`;
};
function msQuickSub(key, val, sv, lv) {
  const parts = [];
  if (lv && sv && lv[key] !== sv[key]) parts.push(`live ${lv[key]} · saved ${sv[key]}`);
  else if (lv) parts.push(`live ${lv[key]}`);
  else if (sv && sv[key] !== undefined) parts.push(`saved ${sv[key]}`);
  if (Number.isFinite(val)) parts.push(msKg(val));
  return parts.join(" · ") || "Unavailable";
}
function msForceBounds(key) {
  const lim = L && L.mach && L.mach.lim;
  if (key === "sg_leveing_ths" && lim && Array.isArray(lim.lev) && lim.lev.length === 2) return lim.lev;
  if (key === "sg_foregin_triger_ths" && lim && Array.isArray(lim.for) && lim.for.length === 2) return lim.for;
  const tgt = window.SG_TARGET;
  const is16k = tgt && typeof tgt.cs1237 === "number" ? !tgt.cs1237 : ((tgt && tgt.tid) || "").startsWith("s4u16k_");
  if (key === "sg_leveing_ths") return is16k ? [1000, 10000] : [4000, 40000];
  if (key === "sg_foregin_triger_ths") return is16k ? [1500, 12000] : [6000, 48000];
  return [0, 60000];
}
function msQuickRender() {
  if (!MS.open) return;
  const levEl = $("mslevinp"), forEl = $("msforinp");
  if (!levEl || !forEl) return;
  const [levLo, levHi] = msForceBounds("sg_leveing_ths");
  const [forLo, forHi] = msForceBounds("sg_foregin_triger_ths");
  levEl.min = String(levLo); levEl.max = String(levHi);
  forEl.min = String(forLo); forEl.max = String(forHi);
  const lv = msLive(), sv = MS.saved, idle = fxIdle();
  const baseLev = lv ? lv.sg_leveing_ths : sv ? sv.sg_leveing_ths : NaN;
  const baseFor = lv ? lv.sg_foregin_triger_ths : sv ? sv.sg_foregin_triger_ths : NaN;
  const hasBase = Number.isFinite(baseLev) && Number.isFinite(baseFor);
  if (!MS.qdirty && hasBase) {
    if (document.activeElement !== levEl) levEl.value = String(baseLev);
    if (document.activeElement !== forEl) forEl.value = String(baseFor);
  }
  const levV = levEl.value.trim() === "" ? NaN : +levEl.value;
  const forV = forEl.value.trim() === "" ? NaN : +forEl.value;
  const valid = Number.isInteger(levV) && levV >= levLo && levV <= levHi && Number.isInteger(forV) && forV >= forLo && forV <= forHi;
  const diff = hasBase && (levV !== baseLev || forV !== baseFor);
  const dis = !idle || MS.qbusy || !hasBase;
  levEl.disabled = forEl.disabled = dis;
  levEl.closest(".sg-step").classList.toggle("dis", dis);
  forEl.closest(".sg-step").classList.toggle("dis", dis);
  $("mslevsub").textContent = msQuickSub("sg_leveing_ths", Number.isFinite(levV) ? levV : baseLev, sv, lv);
  $("msforsub").textContent = msQuickSub("sg_foregin_triger_ths", Number.isFinite(forV) ? forV : baseFor, sv, lv);
  const pill = $("msqpill");
  if (!hasBase) { pill.textContent = "N/A"; pill.className = "dlpill"; }
  else if (MS.qdirty && diff) { pill.textContent = "EDITED"; pill.className = "dlpill red"; }
  else if (lv) { pill.textContent = "LIVE"; pill.className = "dlpill on"; }
  else { pill.textContent = "SAVED"; pill.className = "dlpill lo"; }
  const warns = [];
  if (!idle) warns.push("Locked while printing (or while a stopped-job dialog is still open on the printer).");
  if (!lv && hasBase) warns.push("Live settings unavailable: changes apply after a printer restart.");
  if (Number.isFinite(levV) && Number.isFinite(forV) && forV < levV) warns.push("Foreign matter limit (I206 C) is below the levelling force (I205 E). Usually I206 C should stay above I205 E.");
  if (Number.isFinite(levV) && levV > 0 && levV < levLo * 1.5) warns.push("Very low levelling force: thick or cold resin can stop levelling too early and cause poor plate adhesion.");
  if (!valid && hasBase && MS.qdirty) warns.push(`Enter whole numbers: I205 E ${levLo}–${levHi}, I206 C ${forLo}–${forHi}.`);
  $("msqwarn").hidden = !warns.length;
  $("msqwarn").textContent = warns.join(" ");
  $("msqreset").disabled = MS.qbusy || !MS.qdirty;
  $("msqsave").disabled = dis || !valid || !diff;
  msZRender();
}
const msLiveZ = () => L && L.mach && L.mach.ok && L.mach.z ? L.mach.z : null;
function msZRender() {
  if (!MS.open) return;
  const lsEl = $("mszlsp"), ldEl = $("mszldst"), hsEl = $("mszhsp"), modeEl = $("mszlmode");
  if (!lsEl || !ldEl || !hsEl || !modeEl) return;
  const lz = msLiveZ(), idle = fxIdle();
  const maxz = lz && Number.isFinite(lz.maxz) && lz.maxz >= 50 ? Math.round(lz.maxz) : 220;
  ldEl.max = String(maxz);
  const hasBase = !!lz;
  if (!MS.zdirty && hasBase) {
    MS.zmode = lz.lm ? 1 : 0;
    if (document.activeElement !== lsEl) lsEl.value = String(+lz.ls.toFixed(1));
    if (document.activeElement !== ldEl) ldEl.value = String(Math.min(maxz, Math.round(lz.ld)));
    if (document.activeElement !== hsEl) hsEl.value = String(+lz.hs.toFixed(1));
  }
  const lm = MS.zmode ? 1 : 0;
  const lsV = lsEl.value.trim() === "" ? NaN : +lsEl.value;
  const ldV = ldEl.value.trim() === "" ? NaN : +ldEl.value;
  const hsV = hsEl.value.trim() === "" ? NaN : +hsEl.value;
  const valid = Number.isFinite(lsV) && lsV >= 1 && lsV <= 12 &&
                Number.isFinite(ldV) && ldV >= 10 && ldV <= maxz &&
                Number.isFinite(hsV) && hsV >= 2 && hsV <= 10;
  const diff = hasBase && (Math.abs(lsV - lz.ls) > 0.04 || Math.abs(hsV - lz.hs) > 0.04 ||
                lm !== (lz.lm ? 1 : 0) || (lm === 1 && Math.abs(ldV - lz.ld) > 0.4));
  const dis = !idle || MS.zbusy || !hasBase;
  lsEl.disabled = hsEl.disabled = dis;
  ldEl.disabled = dis || lm === 0;
  lsEl.closest(".sg-step").classList.toggle("dis", dis);
  hsEl.closest(".sg-step").classList.toggle("dis", dis);
  ldEl.closest(".sg-step").classList.toggle("dis", dis || lm === 0);
  modeEl.querySelectorAll("button[data-zm]").forEach(b => {
    const on = +b.dataset.zm === lm;
    b.classList.toggle("on", on);
    b.setAttribute("aria-pressed", on ? "true" : "false");
    b.disabled = dis;
  });
  $("mszlspsub").textContent = hasBase ? `live ${(+lz.ls.toFixed(1))} mm/s · post-print, pause, stop & manual Z` : "Unavailable";
  $("mszldstsub").textContent = hasBase ? (lm === 0 ? `always raises smoothly to top (${maxz} mm)` : `live +${Math.round(lz.ld)} mm (clamped at ${maxz} mm)`) : "Unavailable";
  $("mszhspsub").textContent = hasBase ? `live ${(+lz.hs.toFixed(1))} mm/s · final touch stays 1.0 mm/s` : "Unavailable";
  $("mszlmsub").textContent = lm === 0 ? `Raises build plate all the way to ${maxz} mm after every print` : "Raises build plate by the set distance above the last layer (clamped to top)";
  const pill = $("mszpill");
  if (!hasBase) { pill.textContent = "N/A"; pill.className = "dlpill"; }
  else if (MS.zdirty && diff) { pill.textContent = "EDITED"; pill.className = "dlpill red"; }
  else { pill.textContent = "LIVE"; pill.className = "dlpill on"; }
  const warns = [];
  if (!idle) warns.push("Locked while printing (or while a stopped-job dialog is still open on the printer).");
  if (Number.isFinite(hsV) && hsV > 6) warns.push("Startup homing stops at the top optical endstop without pre-deceleration (position is unknown on cold boot). Also speeds up the initial top → 45 mm descent before resin probing.");
  if (Number.isFinite(lsV) && lsV > 10) warns.push("Above 10 mm/s in StealthChop, Z motor torque drops and heavy prints may skip steps or splash resin.");
  if (!valid && hasBase && MS.zdirty) warns.push(`Lift speed: 1–12 mm/s · Lift height: 10–${maxz} mm · Homing speed: 2–10 mm/s.`);
  $("mszwarn").hidden = !warns.length;
  $("mszwarn").textContent = warns.join(" ");
  $("mszreset").disabled = MS.zbusy || !MS.zdirty;
  $("mszsave").disabled = dis || !valid || !diff;
}
async function msLoadSaved() {
  try { MS.saved = await msSaved(); } catch (e) { MS.saved = null; }
  msQuickRender();
}

function msParse(text) {
  const o = {lines: 0, save: false, set: {}, tilt: {}, n: null, ignored: 0, errors: []};
  text.split(/\r?\n/).forEach((raw, i) => {
    const s = raw.replace(/;.*$/, "").trim();
    if (!s) return;
    if (/^M5999\s+I0$/.test(s)) { o.save = true; return; }
    const m = s.match(/^M5000\s+I(\d+)\s+(?:A(\d+)\s+)?([A-Z])\s*(-?\d+(?:\.\d+)?)$/);
    if (!m) return;
    o.lines++;
    const [, g, ax, l, vs] = m, v = +vs, d = MSET.find(x => x.g === g && x.l === l && ax === undefined);
    if (d) {
      const [lo, hi] = (d.key === "sg_leveing_ths" || d.key === "sg_foregin_triger_ths") ? msForceBounds(d.key) : [d.lo, d.hi];
      if (v !== Math.round(v) || v < lo || v > hi) o.errors.push(`line ${i + 1}: ${d.code} ${vs} is outside ${lo}–${hi} (nothing is written)`);
      else o.set[d.key] = v;
    } else if (g === "200" && ax === undefined && MTILT.includes(l)) o.tilt[l] = v;
    else if (g === "201" && l === "E" && ax === undefined) o.n = v;
    else o.ignored++;
  });
  return o;
}

async function msSaved() {
  const buf = new Uint8Array(await (await fetch(MS_FILE, {cache: "no-store"})).arrayBuffer());
  const a = buf.indexOf(0x7b);                                   // the header (00 01 ..) has no '{': its length is 22 or 23 bytes (the app changes it), so find the JSON
  if (a < 10 || a > 40) throw new Error("unexpected header in the machine settings file");
  let s = ""; for (let i = a; i < buf.length - 5; i++) s += String.fromCharCode(buf[i]);
  return JSON.parse(s);
}
const msLive = () => L && L.mach && L.mach.ok ? L.mach.v : null;

// rows = supported settings in the file with their state; changed = differs from the running or the saved value
function msRows() {
  const P = MS.parsed, sv = MS.saved, lv = msLive(), rows = [];
  if (!P || !sv) return rows;
  for (const d of MSET) if (d.key in P.set) {
    const now = lv ? lv[d.key] : sv[d.key], v = P.set[d.key];
    rows.push({id: d.key, kind: "set", d, name: d.name, code: d.code, note: d.note, now, saved: sv[d.key], v,
      changed: v !== now || v !== sv[d.key], tag: lv ? "now" : "restart"});
  }
  const tl = L && L.tilt && L.tilt.prof && L.tilt.inst ? L.tilt : null;
  for (const l of MTILT) if (l in P.tilt) {
    const now = tl ? tl.prof[MTILT.indexOf(l)] : null, v = P.tilt[l], ok = mtValid(l, v);
    rows.push({id: "t:" + l, kind: "tilt", name: mtName(l), code: "I200 " + l, now, v, changed: tl ? v !== now : false, bad: !ok,
      note: ok ? "" : "outside the Tilt card's range", tag: "now"});
  }
  if (P.n !== null) {
    const now = L && L.tilt ? L.tilt.n : null, ok = P.n === Math.round(P.n) && P.n >= 0 && P.n <= 999;
    rows.push({id: "t:N", kind: "tilt", name: "Tilt: N (layers with the first-N values)", code: "I201 E", now, v: P.n, changed: now !== null && P.n !== now, bad: !ok,
      note: ok ? "" : "outside 0–999", tag: "now"});
  }
  return rows;
}

function msRender() {
  const P = MS.parsed;
  $("mtblwrap").hidden = !P || !MS.saved;
  if (!P) { $("mchk").innerHTML = ""; return; }
  const rows = MS.rows = msRows(), ch = rows.filter(r => r.changed), supported = rows.length;
  const chk = [];
  if (P.errors.length) chk.push(...P.errors.map(e => `<div class="er">${esc(e)}</div>`));
  else chk.push(`<div class="ok">✓ ${P.lines} M5000 lines read${P.save ? ", M5999 I0 (save) found" : ", no M5999 I0 line"}, all values inside the allowed ranges</div>`);
  chk.push(`<div>${supported} lines match settings this page can write; ${P.ignored} other lines are not supported yet and are ignored.</div>`);
  if (!msLive()) chk.push(`<div class="er">The live settings of the running printer are not available (older logger or switched off): changes apply after a restart.</div>`);
  $("mchk").innerHTML = chk.join("");
  const show = MS.all ? rows : ch;
  $("mcount").textContent = `${ch.length} change${ch.length === 1 ? "" : "s"}`;
  $("mall").textContent = MS.all ? "Show only changes" : `Show ${supported - ch.length} unchanged line${supported - ch.length === 1 ? "" : "s"}`;
  $("mall").hidden = supported === ch.length && !MS.all;
  $("mtbl").innerHTML = `<div class="mrow head"><span></span><span>Setting</span><span class="nv">Now</span><span></span><span>File</span><span style="text-align: center">Applies</span></div>` +
    show.map(r => `<div class="mrow${r.bad ? " bad" : ""}">
      <input type="checkbox" data-m="${esc(r.id)}" ${MS.sel.has(r.id) ? "checked" : ""} ${r.bad || !r.changed || P.errors.length ? "disabled" : ""} aria-label="Apply ${esc(r.code)}">
      <div class="nm"><div style="font-weight: 500">${esc(r.name)}</div><div class="cd">${esc(r.code)}${r.note ? " · " + esc(r.note) : ""}</div></div>
      <div class="nv">${r.now === null || r.now === undefined ? "–" : r.now}${r.kind === "set" && r.saved !== r.now ? `<div class="cd">saved ${r.saved}</div>` : ""}</div>
      <div class="ar">→</div><div class="fv">${r.v}</div>
      <span class="mtag${r.tag === "now" ? "" : " rs"}">${r.tag}</span></div>`).join("");
  $("mtiltnote").hidden = !rows.some(r => r.kind === "tilt" && r.changed);
  const n = [...MS.sel].filter(id => rows.some(r => r.id === id && r.changed && !r.bad)).length;
  $("mapply").textContent = `Apply ${n} change${n === 1 ? "" : "s"}`;
  $("mapply").disabled = !n || P.errors.length > 0 || MS.busy;
}

async function msLoadFile(name, text) {
  MS.file = name; $("mname").textContent = name; MS.parsed = msParse(text); MS.all = false; $("mres").innerHTML = "";
  try { MS.saved = await msSaved(); } catch (e) { MS.saved = null; $("mchk").innerHTML = `<div class="er">Could not read the printer's saved settings: ${esc(e.message)}</div>`; return; }
  MS.sel = new Set(msRows().filter(r => r.changed && !r.bad).map(r => r.id));
  msRender();
}
$("mup").addEventListener("change", async () => {
  const f = $("mup").files[0]; $("mup").value = ""; if (!f) return;
  if (f.size > 64000) return toast("Machine settings: the file is too big", true);
  await msLoadFile(f.name, await f.text());
});
$("mtbl").addEventListener("change", e => {
  const c = e.target.closest("input[data-m]"); if (!c) return;
  c.checked ? MS.sel.add(c.dataset.m) : MS.sel.delete(c.dataset.m); msRender();
});
$("mall").addEventListener("click", () => { MS.all = !MS.all; msRender(); });
function msOpen(open) {
  MS.open = open;
  $("machcard").hidden = !open; $("machopen").setAttribute("aria-expanded", open);
  if (open) {
    $("msqmsg").innerHTML = "";
    if ($("mszmsg")) $("mszmsg").innerHTML = "";
    msQuickRender(); msLoadSaved(); loadMachBaks();
    $("machcard").scrollIntoView({behavior: "smooth", block: "nearest"});
  }
}
["mszlsp", "mszldst", "mszhsp"].forEach(id => {
  if (!$(id)) return;
  $(id).addEventListener("input", () => { MS.zdirty = true; $("mszmsg").innerHTML = ""; msZRender(); });
  $(id).addEventListener("change", () => { MS.zdirty = true; msZRender(); });
});
if ($("mszlmode")) $("mszlmode").addEventListener("click", e => {
  const b = e.target.closest("button[data-zm]");
  if (!b || b.disabled) return;
  MS.zmode = +b.dataset.zm; MS.zdirty = true; $("mszmsg").innerHTML = ""; msZRender();
});
if ($("mszreset")) $("mszreset").addEventListener("click", () => { MS.zdirty = false; $("mszmsg").innerHTML = ""; msZRender(); });
if ($("mszsave")) $("mszsave").addEventListener("click", async () => {
  const lz = msLiveZ();
  const maxz = lz && Number.isFinite(lz.maxz) && lz.maxz >= 50 ? Math.round(lz.maxz) : 220;
  const lsV = +$("mszlsp").value, ldV = +$("mszldst").value, hsV = +$("mszhsp").value, lm = MS.zmode ? 1 : 0;
  if (!Number.isFinite(lsV) || lsV < 1 || lsV > 12 || !Number.isFinite(ldV) || ldV < 10 || ldV > maxz || !Number.isFinite(hsV) || hsV < 2 || hsV > 10) return;
  if (!fxIdle() || MS.zbusy) return;
  MS.zbusy = true; $("mszmsg").innerHTML = ""; msZRender();
  try {
    const r = await helper("/api/zmotion", `${lsV.toFixed(1)} ${lm} ${Math.round(ldV)} ${hsV.toFixed(1)}`);
    await waitCmd(r.id);
    $("mszmsg").innerHTML = `<div class="ok">✓ Z motion applied &amp; saved (backup ${esc(r.backup)})</div>`;
    MS.zdirty = false;
  } catch (e) {
    $("mszmsg").innerHTML = `<div class="er">${esc(e.message)}</div>`;
  }
  MS.zbusy = false;
  await msLoadSaved();
  setTimeout(() => { msZRender(); loadMachBaks(); }, 800);
});
["mslevinp", "msforinp"].forEach(id => {
  $(id).addEventListener("input", () => { MS.qdirty = true; $("msqmsg").innerHTML = ""; msQuickRender(); });
  $(id).addEventListener("change", () => { MS.qdirty = true; msQuickRender(); });
});
$("msqreset").addEventListener("click", () => { MS.qdirty = false; $("msqmsg").innerHTML = ""; msQuickRender(); });
$("msqsave").addEventListener("click", async () => {
  const levV = +$("mslevinp").value, forV = +$("msforinp").value, lv = msLive(), sv = MS.saved;
  const [levLo, levHi] = msForceBounds("sg_leveing_ths");
  const [forLo, forHi] = msForceBounds("sg_foregin_triger_ths");
  if (!Number.isInteger(levV) || levV < levLo || levV > levHi || !Number.isInteger(forV) || forV < forLo || forV > forHi) return;
  if (!fxIdle() || MS.qbusy) return;
  if (forV < levV) {
    const ok = await ask({
      title: "Foreign-matter limit is below leveling force",
      body: `Your Foreign Matter limit (<b>${forV}</b>) is lower than the Leveling Force (<b>${levV}</b>). Because leveling presses harder than the foreign-matter threshold, the printer may stop with false debris errors during leveling. Apply anyway?`,
      ok: "Apply anyway",
      danger: true
    });
    if (!ok) return;
  }
  const edits = [];
  const curLev = lv ? lv.sg_leveing_ths : sv ? sv.sg_leveing_ths : NaN;
  const curFor = lv ? lv.sg_foregin_triger_ths : sv ? sv.sg_foregin_triger_ths : NaN;
  if (levV !== curLev) edits.push({id: "sg_leveing_ths", now: curLev, v: levV});
  if (forV !== curFor) edits.push({id: "sg_foregin_triger_ths", now: curFor, v: forV});
  if (!edits.length) return;
  MS.qbusy = true; $("msqmsg").innerHTML = ""; msQuickRender();
  const res = [], live = $("mlive").checked;
  try {
    const r = await helper("/api/machine", "thresholds\n" + edits.map(x => `${x.id} ${x.v}`).join("\n"));
    res.push(`${r.n} saved (backup ${r.backup})`);
    if (live && lv) {
      let ok = 0;
      for (const x of edits) if (lv[x.id] !== x.v) { await cmd(`mset ${x.id} ${lv[x.id]} ${x.v}`); ok++; }
      if (ok) res.push(`${ok} applied live`);
    } else if (!live) res.push("running printer not changed (switch off)");
    $("msqmsg").innerHTML = `<div class="ok">✓ ${esc(res.join(" · "))}</div>`;
    MS.qdirty = false;
  } catch (e) {
    $("msqmsg").innerHTML = `<div class="er">${esc(res.length ? res.join(" · ") + " — then: " : "")}${esc(e.message)}</div>`;
  }
  MS.qbusy = false;
  await msLoadSaved();
  setTimeout(() => { msQuickRender(); loadMachBaks(); }, 800);
});
$("machopen").addEventListener("click", () => msOpen($("machcard").hidden));
$("mclose").addEventListener("click", () => msOpen(false));
$("mcancel").addEventListener("click", () => { MS.parsed = null; MS.sel = new Set(); $("mname").textContent = "No file chosen"; msRender(); $("mchk").innerHTML = ""; });

// the current values as a machine .gcode (only the lines this page can write) for editing and re-uploading
$("mdl").addEventListener("click", async () => {
  try {
    const sv = await msSaved(), lv = msLive(), tl = L && L.tilt && L.tilt.prof ? L.tilt : null, out = [];
    for (const d of MSET) out.push(`M5000 I${d.g} ${d.l}${lv ? lv[d.key] : sv[d.key]}\t;${d.name}`);
    if (tl) { for (const l of MTILT) out.push(`M5000 I200 ${l}${tl.prof[MTILT.indexOf(l)].toFixed(6)}\t;${mtName(l)}`); out.push(`M5000 I201 E${tl.n}\t;Tilt N`); }
    out.push("M5999 I0\t;Save machine parameters");
    const a = document.createElement("a");
    a.href = URL.createObjectURL(new Blob([out.join("\n") + "\n"], {type: "text/plain"}));
    a.download = "machine_settings.gcode"; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 1000);
  } catch (e) { toast("Download failed: " + e.message, true); }
});

$("mapply").addEventListener("click", async () => {
  const rows = MS.rows.filter(r => MS.sel.has(r.id) && r.changed && !r.bad); if (!rows.length || MS.busy) return;
  MS.busy = true; msRender();
  const res = [], live = $("mlive").checked, setRows = rows.filter(r => r.kind === "set"), tiltRows = rows.filter(r => r.kind === "tilt");
  const label = MS.file.replace(/\.[^.]*$/, "").replace(/[^A-Za-z0-9_-]+/g, "_").slice(0, 30) || "manual";
  try {
    // 1. tilt profile through the Tilt card's command (live now, saved by the app itself)
    if (tiltRows.length) {
      const tl = L && L.tilt && L.tilt.inst ? L.tilt : null; if (!tl) throw new Error("the Tilt card is not available");
      const prof = tl.prof.slice(); let n = tl.n;
      for (const r of tiltRows) r.id === "t:N" ? n = r.v : prof[MTILT.indexOf(r.id.slice(2))] = r.v;
      await cmd(`tilt ${n} ${prof.join(" ")}`); res.push(`${tiltRows.length} tilt value${tiltRows.length === 1 ? "" : "s"} applied and saved`);
    }
    // 2. saved file (backup, patch, CRC, read back) after the tilt save, so that the app's save cannot undo it
    if (setRows.length) {
      const r = await helper("/api/machine", label + "\n" + setRows.map(x => `${x.id} ${x.v}`).join("\n"));
      res.push(`${r.n} setting${r.n === 1 ? "" : "s"} saved (backup ${r.backup})`);
      // 3. running printer
      if (live && msLive()) {
        let ok = 0;
        for (const x of setRows) if (x.now !== x.v) { await cmd(`mset ${x.id} ${x.now} ${x.v}`); ok++; }
        if (ok) res.push(`${ok} applied to the running printer`);
      } else if (!live) res.push("running printer not changed (switch off)");
    }
    $("mres").innerHTML = `<div class="mchk ok"><div class="ok">✓ ${esc(res.join(" · "))}</div></div>`;
  } catch (e) {
    $("mres").innerHTML = `<div class="mchk"><div class="er">${esc(res.length ? res.join(" · ") + " — then: " : "")}${esc(e.message)}</div></div>`;
  }
  MS.busy = false;
  try { MS.saved = await msSaved(); } catch (e) {}
  MS.sel = new Set(); setTimeout(() => { msRender(); loadMachBaks(); }, 1200);
});

async function loadMachBaks() {
  let list = [];
  try { list = (await listDir(MS_BAK)).filter(f => f.size >= 0 && /^\d{8}_\d{6}_.*\.bin$/.test(f.name)).sort((a, b) => b.name.localeCompare(a.name)); } catch (e) {}
  $("machinfo").textContent = `Printer's saved settings · ${list.length} backup${list.length === 1 ? "" : "s"}`;
  $("mbaks").innerHTML = list.length ? list.map(f => {
    const m = f.name.match(/^(\d{4})(\d{2})(\d{2})_(\d{2})(\d{2})(\d{2})_(.*)\.bin$/);
    return `<div class="mbak"><div style="min-width: 0"><div style="font-weight: 500">${hDate(Date.UTC(+m[1], +m[2] - 1, +m[3], +m[4], +m[5], +m[6]) / 1000)}</div>
      <div class="sub">${esc(m[7].replace(/_/g, " ") || "backup")}</div></div>
      <span style="display: flex; gap: 6px; flex: none"><button class="btn" data-restore="${esc(f.name)}">Restore</button><button class="btn danger" data-delbak="${esc(f.name)}" data-tip-t="Delete Backup">Delete</button></span></div>`;
  }).join("") : `<div class="sub">No backups yet. One is made before every change.</div>`;
}
$("mbaks").addEventListener("click", async e => {
  const d = e.target.closest("button[data-delbak]");
  if (d) {
    if (!await ask({title: "Delete this backup?", body: `The backup <b>${esc(d.dataset.delbak)}</b> is deleted. The printer's saved settings are not changed.`, ok: "Delete", danger: true})) return;
    try { await helper("/api/machine/delete", d.dataset.delbak); toast("Backup deleted"); loadMachBaks(); }
    catch (err) { toast("Delete failed: " + err.message, true); }
    return;
  }
  const b = e.target.closest("button[data-restore]"); if (!b) return;
  if (!await ask({title: "Restore these machine settings?", body: `The printer's saved settings become the copy <b>${esc(b.dataset.restore)}</b>. A copy of the current file is kept first. Settings this page can apply live are applied to the running printer; tilt values apply after a restart.`, ok: "Restore"})) return;
  try {
    const r = await helper("/api/machine/restore", b.dataset.restore), sv = await msSaved(), lv = msLive(); let n = 0;
    if (lv) for (const d of MSET) if (lv[d.key] !== sv[d.key]) { await cmd(`mset ${d.key} ${lv[d.key]} ${sv[d.key]}`); n++; }
    toast(`Restored ${b.dataset.restore}` + (n ? `, ${n} applied to the running printer` : "")); MS.saved = sv; MS.qdirty = false; MS.zdirty = false; msQuickRender(); loadMachBaks();
  } catch (err) { toast("Restore failed: " + err.message, true); }
});

sdcpConnect(); pollLive(); pingHelper(); loadFiles(); loadMachBaks(); telnetPoll(); sshPoll(); cloudPoll(); cfwLoadInfo(); gaugeModeLoad(); popupPoll();
setInterval(() => { telnetPoll(); sshPoll(); cloudPoll(); }, 10000);
setInterval(popupPoll, 3000);
if (location.hash === "#calibrate") setTimeout(calOpen, 1500);   // direct link to the wizard
// ---------- print alerts & touchscreen Confirm dialog sync ----------
// The printer stopped or refused a job: foreign matter, too much / too little resin, probe / level / calibration / homing failed, "print error".
// libsgtap reads these lines in the app log (live.json "alerts", only while a job session is open) and the page shows a pop-up for every alert it
// has not shown yet; the alerts shown are remembered in this browser (localStorage sgAlertSeen = unix time * 1000 + number of the newest one), so
// an alert that came while no page was open pops up at the next visit. First visit of a browser: older alerts are not shown.
// Fallback: the printer's own status stream (PrintInfo.ErrorNumber) changing to a new non-zero value while the page is open.
// Touchscreen modal sync: GET /api/popup checks /dev/fb0 for the stock green Confirm modal ("confirm") or the 2-button
// Cancel printing / Mandatory printing warning modal ("dual", e.g. low resin); POST /api/popup/dismiss injects a touch tap
// via /dev/input/event0 so either dialog can be answered remotely from the WebGUI.
const AL = {seen: +(lsGet("sgAlertSeen") || 0), shown: [], err: null, pstat: null, at: 0, title: document.title};
window.sgHasAlert = () => Array.isArray(AL.shown) && AL.shown.length > 0;
const POP = {open: false, kind: "", rfile: "", rlayer: -1, shown: false, busy: false, act: ""};
const alKey = a => a.t * 1000 + a.n % 1000;
const DLG_ICONS = {
  ok: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"><polyline points="20 6 9 17 4 12"/></svg>',
  warn: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><path d="M10.3 3.9 1.8 18a2 2 0 0 0 1.7 3h17a2 2 0 0 0 1.7-3L13.7 3.9a2 2 0 0 0-3.4 0Z"/><line x1="12" y1="9" x2="12" y2="13"/><line x1="12" y1="17" x2="12.01" y2="17"/></svg>',
  bad: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="10"/><line x1="12" y1="8" x2="12" y2="12"/><line x1="12" y1="16" x2="12.01" y2="16"/></svg>',
  info: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="10"/><line x1="12" y1="16" x2="12" y2="12"/><line x1="12" y1="8" x2="12.01" y2="8"/></svg>',
  pause: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"><line x1="10" y1="6" x2="10" y2="18"/><line x1="14" y1="6" x2="14" y2="18"/></svg>'
};
window.sgSetDlgTone = function (icoEl, titleEl, tone, iconKey) {
  const t = tone === "ok" || tone === "warn" || tone === "info" ? tone : "bad";
  if (icoEl) {
    icoEl.className = "dlg-ico " + t;
    icoEl.innerHTML = DLG_ICONS[iconKey || t] || DLG_ICONS.info;
  }
  if (titleEl) titleEl.className = "dlg-t-" + t;
};
function popupRecentAlert() {
  if (!L || !Array.isArray(L.alerts) || !L.alerts.length) return null;
  const minT = L.job && L.job.start ? (L.job.start - 10) : 0;
  for (let i = L.alerts.length - 1; i >= 0; i--) {
    const a = L.alerts[i];
    if (minT && a.t && a.t < minT) break;
    if (a.k === "resin_low" || a.k === "resin_high" || a.k === "probe" || a.k === "foreign" || a.k === "level" || a.k === "error") return a;
  }
  return null;
}
function popupInfo() {
  const p = status && status.PrintInfo, ps = p ? (p.Status || 0) : 0, fn = p && p.Filename ? p.Filename : "";
  const layer = p && p.CurrentLayer >= 0 ? p.CurrentLayer : -1;
  if (POP.kind === "dual_pl" || POP.kind === "dual_std") {
    if (POP.kind === "dual_pl" || (ps === 0 && POP.rfile)) {
      const ftxt = POP.rfile ? `${POP.rfile}${POP.rlayer >= 0 ? " at layer " + POP.rlayer : ""}` : "the interrupted print";
      return {
        tone: "warn", title: "Power-Loss Recovery",
        msg: `Printing was interrupted (${ftxt}). Continue printing or cancel?`,
        hint: "Choose Continue Printing to resume from the interrupted layer, or Cancel to discard the recovery job.",
        short: `⚡ Power-loss recovery on printer (${ftxt}) — Continue or Cancel.`,
        layer: POP.rlayer >= 0 ? POP.rlayer : -1,
        priLabel: "Continue Printing", secLabel: "Cancel", priAct: "confirm", secAct: "cancel"
      };
    }
    return {
      tone: "warn", title: "Confirm on Printer",
      msg: "A confirmation dialog with two choices is waiting on the printer touchscreen.",
      hint: "Choose Confirm (left green button) or Cancel (right button) on the printer.",
      short: "Confirmation dialog is open on the printer touchscreen — Confirm or Cancel.",
      layer,
      priLabel: "Confirm", secLabel: "Cancel", priAct: "confirm", secAct: "cancel"
    };
  }
  if (POP.kind === "dual") {
    const ra = popupRecentAlert(), rk = ra ? ra.k : "", rd = ra ? String(ra.d || "").trim() : "";
    const btns = {priLabel: "Cancel Printing", secLabel: "Mandatory Printing", priAct: "cancel", secAct: "continue"};
    if (rk === "resin_low") return {
      tone: "warn", title: "Low Resin Warning",
      msg: "Resin not reaching the minimum value / No resin detected.",
      hint: "Top up the vat and choose Cancel Printing, or choose Mandatory Printing to continue anyway.",
      tech: rd,
      short: `⚠ Low resin prompt on printer touchscreen${fn ? " (" + fn + ")" : ""} — Cancel or Mandatory Printing.`,
      layer, rk, ...btns
    };
    if (rk === "resin_high") return {
      tone: "warn", title: "Resin Level Too High",
      msg: "Too much resin detected in the vat (above the MAX line).",
      hint: "Remove excess resin and choose Cancel Printing, or choose Mandatory Printing to continue anyway.",
      tech: rd,
      short: `⚠ Resin too high prompt on printer touchscreen${fn ? " (" + fn + ")" : ""} — Cancel or Mandatory Printing.`,
      layer, rk, ...btns
    };
    if (rk === "foreign") return {
      tone: "bad", title: "Foreign Matter Detected",
      msg: "Foreign matter detected in the vat.",
      hint: "Inspect the vat and build plate before continuing. Cancel Printing is strongly recommended.",
      tech: rd,
      short: `Foreign matter prompt on printer touchscreen${fn ? " (" + fn + ")" : ""} — inspect vat before continuing.`,
      layer, rk, ...btns
    };
    if (rk === "probe") return {
      tone: "warn", title: "Resin Detection Warning",
      msg: "Could not detect the resin surface.",
      hint: "Check the resin level and build plate, then choose Cancel Printing or Mandatory Printing.",
      tech: rd,
      short: `⚠ Resin detection prompt on printer touchscreen${fn ? " (" + fn + ")" : ""} — Cancel or Mandatory Printing.`,
      layer, rk, ...btns
    };
    return {
      tone: "warn", title: "Printing Error Prompt",
      msg: "A printing warning dialog is waiting on the printer touchscreen.",
      hint: "Choose Cancel Printing (recommended) or Mandatory Printing to continue.",
      tech: rd || (p && p.ErrorNumber ? `Error code ${p.ErrorNumber}` : ""),
      short: `Printing warning prompt is open on the printer touchscreen${fn ? " (" + fn + ")" : ""}.`,
      layer, rk, ...btns
    };
  }
  const single = {priLabel: "Confirm & dismiss on printer", secLabel: "", priAct: "", secAct: ""};
  if (ps === 9) return {
    tone: "ok", title: "Print Complete",
    msg: fn ? `${fn} finished successfully!` : "Your print finished successfully!",
    hint: "Confirm on the printer touchscreen — or click below — before starting your next print.",
    short: `✓ Print complete${fn ? " (" + fn + ")" : ""} — confirm on the printer touchscreen before starting the next print.`,
    layer, ...single
  };
  if (ps === 8) return {
    tone: "warn", title: "Print Stopped",
    msg: fn ? `${fn} was stopped.` : "The print was stopped.",
    hint: "Confirm on the printer touchscreen — or click below — to clear the prompt before starting a new job.",
    short: `Print stopped${fn ? " (" + fn + ")" : ""} — confirmation prompt is open on the printer touchscreen.`,
    layer, ...single
  };
  if (p && p.ErrorNumber) return {
    tone: "bad", title: "Print Error",
    msg: fn ? `The printer stopped with a print error while printing ${fn}.` : "The printer stopped with a print error.",
    hint: "Check the printer touchscreen for the exact message, inspect the build plate and vat, and confirm on screen before retrying.",
    tech: `Error code ${p.ErrorNumber}`,
    short: `Print error (code ${p.ErrorNumber}) — check the printer touchscreen and confirm before retrying.`,
    layer, ...single
  };
  return {
    tone: "info", title: "Touchscreen Prompt Open",
    msg: "A confirmation prompt is waiting on the printer touchscreen.",
    hint: "Confirm it on the screen — or click below — before starting your next print.",
    short: "A confirmation prompt is waiting on the printer touchscreen.",
    layer, ...single
  };
}
function popupRender() {
  const bar = $("popbar"), btn = $("popdismiss"), cbtn = $("popcont"), dbtn = $("alertdismiss"), dcbtn = $("alertcont");
  const info = POP.open ? popupInfo() : null;
  const dual = !!(info && info.secAct);
  if (bar) {
    bar.hidden = !POP.open;
    if (POP.open) {
      bar.classList.toggle("ok", info.tone === "ok");
      $("popmsg").textContent = info.short;
    } else {
      bar.classList.remove("ok");
    }
  }
  const priLbl = POP.busy && POP.act === (info ? info.priAct : "") ? "Sending…" : (info ? info.priLabel : "Confirm & dismiss on printer");
  const secLbl = POP.busy && POP.act === (info ? info.secAct : "") ? "Sending…" : (info ? info.secLabel : "");
  if (btn) { btn.disabled = POP.busy; btn.textContent = priLbl; }
  if (cbtn) { cbtn.hidden = !dual; cbtn.disabled = POP.busy; cbtn.textContent = secLbl; }
  if (dbtn) { dbtn.hidden = !POP.open; dbtn.disabled = POP.busy; dbtn.textContent = priLbl; }
  if (dcbtn) { dcbtn.hidden = !dual; dcbtn.disabled = POP.busy; dcbtn.textContent = secLbl; }
}
async function popupPoll() {
  try {
    const r = await fetch(HELPER + "/api/popup", {cache: "no-store"});
    if (!r.ok) return;
    const j = await r.json(), open = !!j.open, kind = open ? (j.kind || "confirm") : "";
    const was = POP.open, prevKind = POP.kind;
    POP.open = open;
    POP.kind = kind;
    POP.rfile = j.resume_file || "";
    POP.rlayer = typeof j.resume_layer === "number" ? j.resume_layer : -1;
    if (open && (!POP.shown || prevKind !== kind)) {
      POP.shown = true;
      const info = popupInfo();
      const dupAlert = info.rk && $("alertdlg").open && AL.shown.some(x => x.k === info.rk);
      if (dupAlert) {
        popupRender();
      } else {
        AL.shown = AL.shown.filter(x => x.key !== -4);
        alertShow([{key: -4, k: "popup", tone: info.tone, t: null, m: info.msg, hint: info.hint, d: info.tech || "", layer: info.layer}], info.title, info.tone);
      }
    } else if (!open && was) {
      POP.shown = false;
      if ($("alertdlg").open && AL.shown.length && AL.shown.every(x => x.key === -4)) $("alertdlg").close();
    }
    popupRender();
  } catch (e) {}
}
async function popupDismiss(isSec) {
  if (POP.busy || !POP.open) return;
  const info = popupInfo();
  const reqAct = isSec ? info.secAct : info.priAct;
  const prevKind = POP.kind;
  POP.busy = true; POP.act = reqAct; popupRender();
  try {
    const r = await helper("/api/popup/dismiss", reqAct);
    POP.open = !!r.open;
    POP.kind = POP.open ? (r.kind || "") : "";
    POP.rfile = r.resume_file || "";
    POP.rlayer = typeof r.resume_layer === "number" ? r.resume_layer : -1;
    if (!POP.open) {
      POP.shown = false;
      if ($("alertdlg").open && AL.shown.every(x => x.key === -4 || x.key === -2 || x.k === "resin_low" || x.k === "resin_high" || x.k === "probe" || x.k === "foreign")) $("alertdlg").close();
      if (typeof sdcpSend === "function" && SD.ws && SD.ws.readyState === 1) sdcpSend(0);
      const msg = reqAct === "cancel" ? "Cancelled on printer" : reqAct === "continue" ? "Mandatory printing started" : (prevKind === "dual_pl" ? "Resuming print on printer" : prevKind === "dual_std" ? "Confirmed on printer" : "Touchscreen prompt dismissed");
      toast(msg);
    } else if (POP.kind !== prevKind) {
      // Transitioned to a follow-up dialog (e.g. Mandatory printing -> Confirm mandatory printing, or Cancel -> Confirm)
      POP.shown = true;
      const next = popupInfo();
      AL.shown = AL.shown.filter(x => x.key !== -4);
      alertShow([{key: -4, k: "popup", tone: next.tone, t: null, m: next.msg, hint: next.hint, d: next.tech || "", layer: next.layer}], next.title, next.tone);
    } else {
      toast("The prompt is still visible on the printer — please try again", true);
    }
  } catch (err) {
    toast("Could not dismiss touchscreen prompt: " + err.message, true);
  } finally {
    POP.busy = false; POP.act = ""; popupRender();
  }
}
if ($("popdismiss")) $("popdismiss").addEventListener("click", () => popupDismiss(false));
if ($("alertdismiss")) $("alertdismiss").addEventListener("click", () => popupDismiss(false));
if ($("popcont")) $("popcont").addEventListener("click", () => popupDismiss(true));
if ($("alertcont")) $("alertcont").addEventListener("click", () => popupDismiss(true));
function alertsCheck() {
  if (!L || !L.alerts) return;
  if (!AL.seen) { AL.seen = Math.max(1, ...L.alerts.map(alKey)); lsSet("sgAlertSeen", String(AL.seen)); return; }
  const fresh = L.alerts.filter(a => alKey(a) > AL.seen);
  if (!fresh.length) return;
  // While printing with live Detachment Guard active, #detachdlg handles "detach" alerts with Pause/Resume/Telemetry actions.
  // Suction cup events are handled automatically by peel protection and logged in Telemetry (no modal popup).
  const detLive = !!(L.job && L.job.active && L.det && L.det.ok);
  const show = fresh.filter(a => a.k !== "suction" && (!detLive || a.k !== "detach"));
  if (!show.length) {
    AL.seen = Math.max(AL.seen, ...fresh.map(alKey));
    lsSet("sgAlertSeen", String(AL.seen));
    return;
  }
  alertShow(show.map(a => ({key: alKey(a), k: a.k || "", t: a.t, m: a.m, d: a.d, layer: a.layer})));
  if (show.some(a => a.k === "resin_low" || a.k === "resin_high" || a.k === "probe" || a.k === "foreign")) setTimeout(popupPoll, 600);
}
function alertsStatus() {
  const p = status && status.PrintInfo; if (!p) return;
  const e = p.ErrorNumber || 0, ps = p.Status || 0;
  if (AL.pstat !== null && ((ps === 8 || ps === 9) && AL.pstat > 0 && AL.pstat < 8 || (ps === 6 && AL.pstat !== 6 && (p.CurrentLayer || 0) === 0))) {
    setTimeout(popupPoll, 600);
  }
  AL.pstat = ps;
  if (POP.open) {
    popupRender();
    const pitem = AL.shown.find(x => x.key === -4);
    if (pitem && $("alertdlg").open) {
      const info = popupInfo();
      if (pitem.m !== info.msg || pitem.layer !== info.layer || pitem.tone !== info.tone) {
        pitem.m = info.msg; pitem.hint = info.hint; pitem.d = info.tech || ""; pitem.tone = info.tone; pitem.layer = info.layer;
        alertShow([], info.title, info.tone);
      }
    }
  }
  if (AL.err === null) { AL.err = e; return; }
  if (e && e !== AL.err && Date.now() - AL.at > 60000)
    alertShow([{
      key: -1, k: "error", tone: "bad", t: null,
      m: `The printer reported a print error${p.Filename ? " for " + p.Filename : ""}.`,
      hint: "Check the printer touchscreen for the exact message, inspect the vat and build plate, and confirm on screen before retrying.",
      d: `Error code ${e}`,
      layer: p.CurrentLayer
    }], "Print Error", "bad");
  AL.err = e;
}
function alertExplain(i) {
  const k = i.k || "", raw = String(i.d || "").trim(), msg = String(i.m || "").trim();
  if (i.hint) return {lead: msg, hint: i.hint, tech: raw, tone: i.tone || "bad"};
  if (k === "foreign") return {
    lead: "Foreign matter detected in the vat",
    hint: "The build plate hit unexpected resistance while moving down, so the printer stopped to protect the LCD screen. Inspect the vat for cured debris or fallen supports and verify the build plate is clean and locked securely.",
    tech: raw, tone: "bad"
  };
  if (k === "debris") {
    if (/sg_foregin_triger_ths/i.test(raw)) return {
      lead: "Foreign-matter protection restored automatically",
      hint: "The printer's built-in foreign-matter force limit was disabled in memory at startup and has been restored to a safe default.",
      tech: raw, tone: "warn"
    };
    if (/mix_overload/i.test(raw)) return {
      lead: "Resin mixing stopped due to unexpected resistance",
      hint: "The build plate felt higher force than expected while stirring. Inspect the vat for cured debris before starting mixing again.",
      tech: raw, tone: "bad"
    };
    return {
      lead: msg || "Possible debris detected in the vat",
      hint: "The build plate hit resistance higher than your saved vat floor during downward approach, so motion stopped and lifted to protect the LCD. Inspect the vat or run Vat Clean before printing.",
      tech: raw, tone: "bad"
    };
  }
  if (k === "resin_high") return {
    lead: "Too much resin in the vat",
    hint: "The resin level is above the MAX line. Remove a small amount of resin so it cannot overflow when the build plate lowers.",
    tech: raw, tone: "warn"
  };
  if (k === "resin_low") return {
    lead: "Not enough resin in the vat",
    hint: "The resin level is below the MIN line for this print. Top up the vat with resin before starting again.",
    tech: raw, tone: "warn"
  };
  if (k === "probe") return {
    lead: "Could not detect the resin surface",
    hint: "Make sure there is enough resin in the vat, the build plate is clean and locked tightly, and no cured pieces are stuck to the plate or release film.",
    tech: raw, tone: "bad"
  };
  if (k === "level") return {
    lead: "Auto-leveling did not complete",
    hint: "Make sure the build plate is clean and locked firmly, the vat is seated flat with no cured debris inside, and try again.",
    tech: raw, tone: "bad"
  };
  if (k === "calibrate") {
    if (/auto-reset/i.test(msg)) return {
      lead: "Force sensor zero reading was reset",
      hint: "The force sensor drifted while the plate was at the top of Z. The safety guard was reset automatically and will re-calibrate on your next print.",
      tech: raw, tone: "warn"
    };
    return {
      lead: msg || "Force sensor calibration did not complete",
      hint: "Make sure nothing is touching the build plate or vat, check that the plate is locked firmly, and retry.",
      tech: raw, tone: "bad"
    };
  }
  if (k === "home") return {
    lead: "Build plate homing failed",
    hint: "The Z-axis could not reach its home position. Check that nothing is blocking the carriage or limit switch, then try homing again.",
    tech: raw, tone: "bad"
  };
  if (k === "sensor") return {
    lead: msg || "Force sensor signal was temporarily lost",
    hint: "Dynamic Tilt switched to a full safe tilt stroke and skipped detachment checks for this layer. If this repeats, power-cycle the printer.",
    tech: raw, tone: "warn"
  };
  if (k === "heat") {
    if (/runaway/i.test(raw)) return {
      lead: "Vat heater stopped for safety",
      hint: "The resin temperature did not rise as expected, so the heater was turned off automatically. Check the vat temperature sensor and heater connection.",
      tech: raw, tone: "bad"
    };
    if (/vboost/i.test(raw)) return {
      lead: msg || "Resin heater boosted temperature for thick resin",
      hint: "The force sensor detected thick resin, so the target temperature was raised automatically to help resin flow smoothly.",
      tech: raw, tone: "info"
    };
    return {
      lead: msg || "Resin heater notice",
      hint: "Check the vat temperature and heater settings in Print Tuning.",
      tech: raw, tone: "warn"
    };
  }
  if (k === "suction") return {
    lead: msg || "Suction cup detected",
    hint: "An enclosed hollow pocket in the model created vacuum suction on the release film. Peel protection is slowing the release automatically — consider adding drain holes in your slicer.",
    tech: raw, tone: "warn"
  };
  if (k === "detach") return {
    lead: msg || "Possible print detachment detected",
    hint: "Peel force dropped unexpectedly, which usually means part of the model detached from the build plate or supports. Pause and inspect the plate and release film.",
    tech: raw, tone: "bad"
  };
  if (k === "efc") return {
    lead: "Display compensation paused the print for safety",
    hint: "The Elephant Foot / XY frame update could not complete in time on this layer, so UV light was kept off and a pause was requested to prevent a bad exposure.",
    tech: raw, tone: "bad"
  };
  if (k === "mx") return {
    lead: "Multi-Exposure paused the print for safety",
    hint: "A Multi-Exposure frame update could not complete in time on this layer, so UV light was turned off and a pause was requested to protect the print.",
    tech: raw, tone: "bad"
  };
  if (k === "aw") return {
    lead: "Anti-Warp paused the print for safety",
    hint: "An Anti-Warp multi-pass step could not complete safely on this layer, so UV light was turned off and a pause was requested to protect the print.",
    tech: raw, tone: "bad"
  };
  if (k === "error") return {
    lead: msg || "The printer reported a print error",
    hint: "Check the printer touchscreen for details, inspect the vat and build plate, and confirm on screen before retrying.",
    tech: raw, tone: "bad"
  };
  return {lead: msg || "Printer notice", hint: "", tech: raw, tone: i.tone || "bad"};
}
function alertShow(items, title, forceTone) {
  for (const it of items) if (!AL.shown.some(x => x.key === it.key && x.m === it.m)) AL.shown.push(it);
  AL.at = Date.now();
  const file = status && status.PrintInfo && status.PrintInfo.Filename;
  const explained = AL.shown.map(i => ({i, ex: alertExplain(i)}));
  const rank = {ok: 0, info: 1, warn: 2, bad: 3};
  let tone = forceTone || "bad";
  if (!forceTone && explained.length) {
    tone = explained.reduce((acc, x) => rank[x.ex.tone] > rank[acc] ? x.ex.tone : acc, "ok");
  }
  const hasTel = AL.shown.some(i => i.k === "suction" || i.k === "detach");
  const titleEl = $("alerttitle"), icoEl = $("alertico");
  if (titleEl) {
    const defTitle = tone === "ok" ? "Print Complete" : tone === "info" ? "Printer Notice" : tone === "warn" ? "Print Warning" : "Print Alert";
    titleEl.textContent = title || (AL.shown.length === 1 && AL.shown[0].k === "suction" ? "Suction Cup Detected" : defTitle);
  }
  window.sgSetDlgTone(icoEl, titleEl, tone);
  $("alertbody").innerHTML = explained.map(({i, ex}) => {
    const meta = [i.t ? clock(i.t) : "just now", file ? esc(file) : "", i.layer >= 0 ? "Layer " + (i.layer + 1) : ""].filter(Boolean).join(" · ");
    const showTech = ex.tech && ex.tech !== ex.lead && ex.tech !== ex.hint;
    return `<div class="dlg-item">` +
      `<div class="dlg-lead">${esc(ex.lead)}</div>` +
      `<div class="dlg-meta">${meta}</div>` +
      (ex.hint ? `<div class="dlg-hint">${esc(ex.hint)}</div>` : "") +
      (showTech ? `<details class="dlg-tech"><summary>Technical details</summary><code>${esc(ex.tech)}</code></details>` : "") +
      `</div>`;
  }).join("");
  if ($("alertinsp")) $("alertinsp").hidden = !hasTel;
  popupRender();
  const baseTitle = window.SG_BASE_TITLE || AL.title;
  document.title = (tone === "ok" ? "✓ " : tone === "info" ? "" : "⚠ ") + baseTitle;
  if (!$("alertdlg").open) $("alertdlg").showModal();
}
if ($("alertinsp")) $("alertinsp").addEventListener("click", () => {
  if ($("alertdlg").open) $("alertdlg").close();
  if (typeof tabSet === "function") tabSet("telemetry");
});
$("alertdlg").addEventListener("close", () => {
  const ks = AL.shown.map(i => i.key).filter(k => k > 0);
  if (ks.length) { AL.seen = Math.max(AL.seen, ...ks); lsSet("sgAlertSeen", String(AL.seen)); }
  AL.shown = [];
  if (typeof liveActSync === "function") liveActSync(); else document.title = AL.title;
});

// ---------- ON / OFF cards ----------
// ON / OFF text on the left of the card header (the big status line, as in the Dynamic wait card); the settings of a card fold away when its function is off and open when it is on; a click on the
// graph or on the Settings line opens / closes them by hand (either way, not remembered: a reload follows the function again).
// A group = a function with its own part of the card (Resin heating has two: pre-heat, heating during print); the elements of a group
// carry the class given in sel; cxf = the footer, open while any group is open.
const exRow = () => { try { return featRows().flatMap(x => x.rows).find(x => x.key === "mex"); } catch (e) { return null; } };
const CXD = {
  dwcard:   {fn: [() => { const W = wait(); return !!(W && W.dw); }], sel: [".cx-none"], status: "dwstate", own: true,
             tog: () => dwToggle(), dis: () => DW.busy || !wait() || !!(L && L.tauto && L.tauto.on)},
  dlcard:   {fn: [() => !!(L && L.dl && L.dl.on)], sel: [".cx-none"], status: "dlstate", own: true,
             tog: () => { const D = L && L.dl; if (D) dlSend(dlLine(!D.on, D), "Dynamic lift " + (!D.on ? "on: the next release uses it" : "off")); },
             dis: () => { const D = L && L.dl; return !D || DLS.busy || (!D.on && !D.fix) || !!(L && L.tauto && L.tauto.on); }},
  spcard:   {fn: [() => !!(L && L.peel && L.peel.on)], sel: [".cx-none"], status: "spstate", own: true, tog: () => $("spon").click(), dis: () => $("spon").disabled || !!(L && L.tauto && L.tauto.on)},
  excard:   {fn: [() => { const E = L && L.expo; return !!(E && (E.bon || E.non)); }], status: "exstate",
             tog: () => { const r = exRow(); if (r && !r.dis) r.go(); },
             dis: () => { const r = exRow(); return !r || !!r.dis; }},
  // the status line (Pre-heating / Heating during print / On / Off, own text) is one switch for both functions: on = off for both in one command,
  // off = Heating during print on (never a pre-heat or a plate move by accident)
  heatcard: {fn: [() => { const H = heat(); return !!(H && (hasHeater(H) ? H.pre : H.mix)); }, () => { const H = heat(); return !!(H && hasHeater(H) && H.hp); }], sel: [".cx-none"],
             status: "hstate", own: true, dis: () => { const H = heat(); return !H || FEAT.busy || (!hasHeater(H) && (HT.busy || (!H.mix && (H.printing || !!H.zmove)))); },
             tog: () => { const H = heat(), W = wait(); if (!H) return;
               if (!hasHeater(H)) { $("mixgo").click(); return; }
               const any = !!(H.pre || H.hp), t = H.tprint || H.tpre || 30, z = H.zopt !== undefined ? ` ${H.zopt}` : "";
               featSend("Resin heating", [`heat 0 ${t} ${any ? 0 : 1} ${t}` + z]
                 .concat(W && W.wh !== (any ? 0 : 1) ? [waitLine(W.dw, any ? 0 : 1, W.grad, W.win, W.min, W.db, 0)] : []), any ? "Resin heating off" : "Auto-heat for prints on"); }},
  tiltcard: {fn: [() => !!(L && L.tilt && L.tilt.cust)], sel: [".cx-none"], status: "tcstate", own: true, tog: () => $("tcon").click(), dis: () => $("tcon").disabled || !!(L && L.tauto && L.tauto.on)},
};
for (const [id, c] of Object.entries(CXD)) {
  const card = $(id);
  c.card = card; c.groups = c.fn.map((f, i) => ({f, sel: (c.sel || [".cx"])[i], open: false, last: null}));
  c.bar = c.bar ? card.querySelector(c.bar) : card.querySelector(".cxbar");
  c.st = c.status ? $(c.status) : null;
  if (c.st && c.tog) {                                                       // the On / Off status line is the card's switch
    c.st.dataset.tg = "1"; c.st.setAttribute("role", "switch"); c.st.tabIndex = 0; if (!c.st.dataset.sgtip) { c.st.dataset.tipT = "Toggle Feature"; c.st.dataset.tipD = "Click to switch on / off"; }
    const go = () => { if (!c.st.dataset.dis) c.tog(); };
    c.st.addEventListener("click", go);
    c.st.addEventListener("keydown", e => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); go(); } });
  }
  const toggle = () => { const any = c.groups.some(g => g.open); c.groups.forEach(g => { g.open = !any; }); cxApply(c); };
  if (c.bar) c.bar.addEventListener("click", toggle);
  if (c.graph) { const g = card.querySelector(c.graph); g.classList.add("cxg"); g.addEventListener("click", toggle); }
}
function cxApply(c) {
  const anyOpen = c.groups.some(g => g.open), anyOn = c.groups.some(g => g.last);
  for (const g of c.groups) c.card.querySelectorAll(g.sel).forEach(e => e.classList.toggle("cxfold", !g.open));
  if (c.foot) c.card.querySelectorAll(c.foot).forEach(e => e.classList.toggle("cxfold", !anyOpen));
  if (c.st && c.tog) { c.st.setAttribute("aria-checked", String(anyOn)); c.st.dataset.dis = c.dis() ? "1" : ""; }
  if (c.bar) { c.bar.setAttribute("aria-expanded", String(anyOpen)); c.bar.lastChild.textContent = anyOpen ? "▴" : "▾"; }
  if (c.st && !c.own) { c.st.textContent = c.word ? c.word(anyOn) : anyOn ? "On" : "Off"; c.st.className = "status" + (anyOn ? " printing" : ""); }
}
function cxTick() {
  for (const c of Object.values(CXD)) {
    try {
      for (const g of c.groups) { const v = g.f(); if (v !== g.last) { g.last = v; g.open = v; } }   // switching on opens, switching off closes
      cxApply(c);
    } catch (e) {}
  }
  try {
    const r = exRow();
    if (typeof window.sgSetTip === "function") window.sgSetTip("exstate", "Manual Exposure Override", (r && r.dis) || "Overrides the print file's bottom and/or normal exposure times on the fly without re-slicing. Resets automatically when the job finishes.");
  } catch (e) {}
}
// Job logging switch (Developer card): live.json job.log; the printer's answer sets it back on the next refresh
setInterval(() => { const J = L && L.job, sw = $("jlsw"); sw.disabled = !J || J.log === undefined || !!FEAT.busy; if (J && J.log !== undefined && document.activeElement !== sw) sw.checked = !!J.log; }, 500);
$("jlsw").addEventListener("click", e => { e.preventDefault(); const J = L && L.job; if (!J || J.log === undefined) return;
  featSend("Job logging", ["joblog " + (J.log ? 0 : 1)], "Job logging " + (J.log ? "off" : "on")); });
// Dynamic wait and Dynamic lift: shown as soon as the logger data has them (the old open / close buttons are hidden)
function dwdlOpen() { try { if (!DW.open && wait()) waitOpen(true); } catch (e) {} }
setInterval(() => { dwdlOpen(); cxTick(); }, 500); dwdlOpen(); cxTick();

// ---------- theme: Auto (System) + Midnight Glass / Carbon Amber / Space Graphite / Silver Frost / Titanium Mist / Sandstone Glass ----------
const THEMES = [
  { id: "auto",        label: "Auto (System)",   tag: "Auto",  group: "System" },
  { id: "dark",        label: "Midnight Glass",  tag: "Dark",  group: "Dark"   },
  { id: "carbon",      label: "Carbon Amber",    tag: "Dark",  group: "Dark"   },
  { id: "obsidian",    label: "Space Graphite",  tag: "Dark",  group: "Dark"   },
  { id: "glass-light", label: "Silver Frost",    tag: "Light", group: "Light"  },
  { id: "silver",      label: "Titanium Mist",   tag: "Light", group: "Light"  },
  { id: "light",       label: "Sandstone Glass", tag: "Light", group: "Light"  },
];
const THEME_MQ = window.matchMedia ? window.matchMedia("(prefers-color-scheme: light)") : null;
const THEME_SVGS = {
  auto: `<svg viewBox="0 0 20 20" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><circle cx="10" cy="10" r="6.75"/><path d="M10 3.25a6.75 6.75 0 0 0 0 13.5Z" fill="currentColor" stroke="none"/></svg>`,
  dark: `<svg viewBox="0 0 20 20" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M15.8 12.1A6.2 6.2 0 0 1 7.9 4.2a6.5 6.5 0 1 0 7.9 7.9Z"/></svg>`,
  light: `<svg viewBox="0 0 20 20" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><circle cx="10" cy="10" r="3.4"/><path d="M10 2.5v1.8M10 15.7v1.8M2.5 10h1.8M15.7 10h1.8M4.7 4.7l1.3 1.3M14 14l1.3 1.3M15.3 4.7 14 6M6 14l-1.3 1.3"/></svg>`
};
function savedThemePref() {
  try {
    const s = localStorage.getItem("sgtheme");
    if (THEMES.some(x => x.id === s)) return s;
  } catch (e) {}
  const t = document.documentElement.dataset.theme;
  return THEMES.some(x => x.id === t) ? t : "dark";
}
function resolveThemeId(pref) {
  if (pref === "auto") return THEME_MQ && THEME_MQ.matches ? "glass-light" : "dark";
  return THEMES.some(x => x.id === pref) ? pref : "dark";
}
function curTheme() { return savedThemePref(); }
function themeMenuOpen(on) {
  const m = $("thememenu"), b = $("themebtn");
  if (!m || !b) return;
  m.hidden = !on;
  b.setAttribute("aria-expanded", on ? "true" : "false");
  if (on && window.sgHideTip) window.sgHideTip();
}
function themeOptHtml(t, activeId) {
  const on = t.id === activeId;
  const tag = t.id === "auto" ? (THEME_MQ && THEME_MQ.matches ? "Light" : "Dark") : t.tag;
  return `<button type="button" class="themeopt${on ? " on" : ""}" role="menuitemradio" aria-checked="${on ? "true" : "false"}" data-theme-id="${t.id}">`
    + `<span class="tswatch" data-sw="${t.id}" aria-hidden="true"></span>`
    + `<span class="themeopt-lbl">${t.label}</span><span class="themeopt-tag">${tag}</span></button>`;
}
function themeRenderMenu(activeId) {
  const m = $("thememenu");
  if (!m) return;
  const sys = THEMES.filter(t => t.group === "System").map(t => themeOptHtml(t, activeId)).join("");
  const darks = THEMES.filter(t => t.group === "Dark").map(t => themeOptHtml(t, activeId)).join("");
  const lights = THEMES.filter(t => t.group === "Light").map(t => themeOptHtml(t, activeId)).join("");
  m.innerHTML = sys + `<div class="theme-sep" role="separator"></div><div class="themegrp">Dark</div>` + darks
    + `<div class="theme-sep" role="separator"></div><div class="themegrp">Light</div>` + lights;
}
function themeSet(id, save) {
  const pref = THEMES.some(x => x.id === id) ? id : "dark";
  const effId = resolveThemeId(pref);
  const prefObj = THEMES.find(x => x.id === pref) || THEMES[1];
  const effObj = THEMES.find(x => x.id === effId) || THEMES[1];
  if (effId === "dark") delete document.documentElement.dataset.theme;
  else document.documentElement.dataset.theme = effId;
  if (save) { try { localStorage.setItem("sgtheme", pref); } catch (e) {} }
  const b = $("themebtn");
  const lbl = pref === "auto" ? `Auto (${effObj.label})` : prefObj.label;
  const tipT = `Theme: ${lbl}`, tipD = "Choose Auto (System) or one of 6 color themes (3 Dark, 3 Light). Saved in this browser.";
  b.innerHTML = pref === "auto" ? THEME_SVGS.auto : (effObj.tag === "Light" ? THEME_SVGS.light : THEME_SVGS.dark);
  b.removeAttribute("title");
  b.setAttribute("aria-label", `${tipT}. ${tipD}`);
  if (window.sgSetTip) window.sgSetTip("themebtn", tipT, tipD);
  themeRenderMenu(pref);
  themeRead(); try { drawChart(); } catch (e) {}      // the canvas does not follow the CSS by itself
  try {
    const bg = getComputedStyle(document.documentElement).getPropertyValue("--bg").trim();
    const tc = $("themecolor"), sb = $("appstatusbar");
    if (tc && bg) tc.content = bg;
    if (sb) sb.content = effObj.tag === "Light" ? "default" : "black-translucent";
  } catch (e) {}
}
if (THEME_MQ) {
  THEME_MQ.addEventListener("change", () => { if (savedThemePref() === "auto") themeSet("auto", false); });
}
$("themebtn").addEventListener("click", e => {
  e.stopPropagation();
  const m = $("thememenu");
  themeMenuOpen(m && m.hidden);
});
$("thememenu").addEventListener("click", e => {
  const btn = e.target.closest("[data-theme-id]");
  if (!btn) return;
  themeSet(btn.dataset.themeId, true);
  themeMenuOpen(false);
  $("themebtn").focus();
});
$("thememenu").addEventListener("keydown", e => {
  const items = [...$("thememenu").querySelectorAll(".themeopt")];
  const i = items.indexOf(document.activeElement);
  if (e.key === "ArrowDown") { e.preventDefault(); items[(i + 1) % items.length].focus(); }
  else if (e.key === "ArrowUp") { e.preventDefault(); items[(i - 1 + items.length) % items.length].focus(); }
  else if (e.key === "Escape") { e.preventDefault(); themeMenuOpen(false); $("themebtn").focus(); }
});
document.addEventListener("click", e => {
  const w = $("themewrap"), m = $("thememenu");
  if (m && !m.hidden && w && !w.contains(e.target)) themeMenuOpen(false);
});
document.addEventListener("keydown", e => {
  const m = $("thememenu");
  if (e.key === "Escape" && m && !m.hidden) { themeMenuOpen(false); $("themebtn").focus(); }
});
themeSet(curTheme(), false);

// ---------- PWA standalone reload button + Screen Wake Lock ----------
(function () {
  const isStandalone = !!(
    (window.matchMedia && window.matchMedia("(display-mode: standalone)").matches) ||
    window.navigator.standalone === true
  );
  const rb = $("reloadbtn");
  if (rb && isStandalone) {
    rb.hidden = false;
    rb.addEventListener("click", () => location.reload());
  }

  const wb = $("wakebtn");
  const canWake = !!(navigator && navigator.wakeLock && typeof navigator.wakeLock.request === "function");
  let wakeSentinel = null, wakeManual = false;
  function wakeShouldHold() {
    const onCal = document.body.dataset.tab === "calibration";
    const onCam = typeof CAM === "object" && CAM && !!CAM.on;
    return wakeManual || onCal || onCam;
  }
  function wakeUi() {
    if (!wb) return;
    const held = !!wakeSentinel;
    wb.classList.toggle("on", held);
    wb.setAttribute("aria-pressed", held ? "true" : "false");
    const mode = wakeManual ? "Pinned on" : (held ? "Auto (Calibration / Camera)" : "Off");
    if (window.sgSetTip) window.sgSetTip("wakebtn", `Keep Screen Awake: ${mode}`, "Prevents the screen from dimming during Bed Leveling, Force Calibration, Live Camera, or when manually pinned.");
  }
  async function wakeApply() {
    if (!canWake) return;
    if (wakeShouldHold() && document.visibilityState === "visible") {
      if (!wakeSentinel) {
        try {
          wakeSentinel = await navigator.wakeLock.request("screen");
          wakeSentinel.addEventListener("release", () => { wakeSentinel = null; wakeUi(); });
        } catch (e) { wakeSentinel = null; }
      }
    } else if (wakeSentinel) {
      try { await wakeSentinel.release(); } catch (e) {}
      wakeSentinel = null;
    }
    wakeUi();
  }
  window.wakeSyncAuto = wakeApply;
  if (canWake && wb) {
    wb.hidden = false;
    wb.addEventListener("click", () => {
      wakeManual = !wakeManual;
      wakeApply();
      toast(wakeManual ? "Screen Wake Lock pinned on" : "Screen Wake Lock set to automatic");
    });
    document.addEventListener("visibilitychange", () => { if (document.visibilityState === "visible") wakeApply(); });
    wakeApply();
  }
})();
