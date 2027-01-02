// ---------- files on the printer (the web server's directory index) ----------
const PRINT_EXT = /\.(ctb|goo|lumen)$/i, LOCAL = {src: "local", dir: "/media/mmcblk0p3/", pre: "/local/"};
const isLumenFile = f => /\.lumen(\.goo)?$/i.test(f.name);
const lumenRealName = n => n.replace(/\.lumen\.goo$/i, ".lumen");
let files = [], filesRaw = [], filesT = 0, stores = [LOCAL];
const ICON = {
  print: '<svg viewBox="0 0 24 24" fill="currentColor"><path d="M8 5v14l11-7z"/></svg>',
  dl: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M12 4v11m0 0-4-4m4 4 4-4M5 20h14"/></svg>',
  del: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M4 7h16M10 11v6m4-6v6M6 7l1 13h10l1-13M9 7V4h6v3"/></svg>'};
const fmtSize = b => b >= 1048576 ? (b / 1048576).toFixed(1) + " MB" : Math.max(1, Math.round(b / 1024)) + " KB";
const dated = f => f.mtime >= 1577836800;      // older = the clock was not set
const fmtDate = t => t < 1577836800 ? "date unknown" : new Date(t * 1000).toLocaleString([], {day: "2-digit", month: "short", hour: "2-digit", minute: "2-digit", hour12: false, timeZone: "UTC"});
const thumbUrl = f => {
  if (isLumenFile(f)) {
    const st = stores.find(s => s.src === f.src) || LOCAL;
    return `${HELPER}/api/lumen/prev?path=${encodeURIComponent(st.dir + lumenRealName(f.name))}&m=${f.mtime}`;
  }
  const i = f.name.lastIndexOf("."), stem = i > 0 ? f.name.slice(0, i) : f.name;
  return THUMBS + encodeURIComponent(`${stem}_${f.name.slice(i + 1)}.bmp`) + `?m=${f.mtime}`;
};
const fileUrl = f => stores.find(s => s.src === f.src).dir + encodeURIComponent(f.name);
const printingName = () => status && curStatus() === 1 && status.PrintInfo ? status.PrintInfo.Filename : null;
const unent = s => { const t = document.createElement("textarea"); t.innerHTML = s; return t.value; };

// index page -> [{name, mtime, size (-1 = folder)}]
async function listDir(path) {
  const r = await fetch(path, {cache: "no-store"});
  if (!r.ok) throw new Error(`HTTP ${r.status}`);
  const h = await r.text(), out = [];
  for (const m of h.matchAll(/<tr><td><a href="([^"]+)">.*?<\/a><\/td><td name=(-?\d+)>.*?<\/td><td name=(-?\d+)>/g)) {
    const name = unent(decodeURIComponent(m[1])).replace(/\/$/, "");
    if (name !== ".." && name !== ".") out.push({name, mtime: +m[2], size: +m[3]});
  }
  return out;
}

async function loadFiles() {
  filesT = Date.now();
  try {
    stores = [LOCAL];
    try {                                          // USB sticks the app mounted
      for (const d of await listDir("/media/"))
        if (d.size < 0 && d.name.startsWith("sd")) stores.push({src: "usb", dir: `/media/${d.name}/`, pre: "/usb/"});
    } catch (e) {}
    const all = [];
    for (const s of stores)
      for (const f of await listDir(s.dir))
        if (f.size >= 0 && !f.name.startsWith(".") && PRINT_EXT.test(f.name)) all.push({...f, src: s.src, ord: all.length});
    filesRaw = all;
    const lumenSet = new Set(all.filter(isLumenFile).map(f => `${f.src}:${f.name}`));
    const dedup = all.filter(f => !(/\.lumen\.goo$/i.test(f.name) && lumenSet.has(`${f.src}:${f.name.slice(0, -4)}`)));
    if (dedup.some(isLumenFile)) {
      try {
        const sr = await fetch(`${HELPER}/api/lumen/sizes`, {cache: "no-store"});
        if (sr.ok) {
          const sm = await sr.json();
          for (const f of dedup) {
            if (!isLumenFile(f)) continue;
            const st = stores.find(s => s.src === f.src) || LOCAL;
            const key = st.dir + lumenRealName(f.name);
            if (typeof sm[key] === "number" && sm[key] > 0) f.size = sm[key];
          }
        }
      } catch (e) {}
    }
    if (dedup.length) {
      try {
        const mr = await fetch(`${HELPER}/api/file_meta`, {cache: "no-store"});
        if (mr.ok) {
          const mm = await mr.json();
          for (const f of dedup) {
            const st = stores.find(s => s.src === f.src) || LOCAL;
            const key = st.dir + (isLumenFile(f) ? lumenRealName(f.name) : f.name);
            if (typeof mm[key] === "number" && mm[key] > 0) f.lh_um = mm[key];
          }
        }
      } catch (e) {}
    }
    // newest first. A file saved while the printer clock was unset has the FAT default date (1980): its date is
    // unknown, but the server lists a store in directory order (oldest first), so those files go first,
    // latest added on top, then the dated ones by time.
    files = dedup.sort((a, b) => (dated(a) !== dated(b)) ? (dated(a) ? 1 : -1) : dated(a) ? b.mtime - a.mtime : b.ord - a.ord);
    await loadProfiles(); loadResins(); renderFiles(); renderHistory();
  } catch (e) { $("finfo").textContent = "Could not read the file list: " + e.message; }
}

let fQuery = "", fSort = "new";
function renderFiles() {
  const now = printingName(), idle = status && curStatus() === 0;
  const total = files.reduce((a, f) => a + f.size, 0), usb = files.some(f => f.src === "usb");
  let info = `${files.length} file${files.length === 1 ? "" : "s"} · ${fmtSize(total)}` + (usb ? " · incl. USB stick" : "");
  const free = attrs && attrs.RemainingMemory ? attrs.RemainingMemory : 0;
  if (free) info += ` · ${(free / 1073741824).toFixed(1)} GB free`;
  $("finfo").textContent = info;
  if ($("fstore") && $("fstorebar")) {
    const localUsed = files.filter(f => f.src === "local").reduce((a, f) => a + f.size, 0);
    const cap = localUsed + free;
    $("fstore").hidden = !(free && cap > 0);
    if (free && cap > 0) {
      const pct = Math.max(2, Math.min(100, (localUsed / cap) * 100));
      $("fstorebar").style.width = pct.toFixed(1) + "%";
      $("fstorebar").classList.toggle("warn", pct >= 85);
    }
  }
  const q = fQuery.trim().toLowerCase();
  let view = files.map((f, idx) => ({f, idx}));
  if (q) view = view.filter(x => x.f.name.toLowerCase().includes(q));
  if (fSort === "name") view.sort((a, b) => a.f.name.localeCompare(b.f.name, undefined, {numeric: true, sensitivity: "base"}));
  else if (fSort === "size") view.sort((a, b) => b.f.size - a.f.size);
  const sig = JSON.stringify([view.map(x => [x.idx, x.f.name, x.f.mtime, x.f.size, x.f.lh_um || 0]), now, idle, q, fSort, PF.links, PF.list.map(p => p.name), pfOn()]);
  if (sig === renderFiles.sig) return;                 // only redraw on change (keeps clicks/thumbs)
  renderFiles.sig = sig;
  $("flist").innerHTML = view.length ? view.map(({f, idx}) => {
    const isLumen = isLumenFile(f);
    const dispName = isLumen ? lumenRealName(f.name) : f.name;
    const isNow = now && (now === f.name || (isLumen && (now === dispName || now === dispName + ".goo")));
    return `<li class="${isNow ? "now" : ""}">
      <img class="th" loading="lazy" alt="" src="${thumbUrl(f)}" onerror="this.style.visibility='hidden'">
      <div><div class="fn" data-tip-t="${esc(dispName)}">${esc(dispName)}${isLumen ? '<span class="pill" data-tip-t="LUMEN v1.0" data-tip-d="Open LUMEN print format. Streams layers on the fly via virtual RAM .goo proxy.">LUMEN</span>' : ""}${f.lh_um ? `<span class="pill lh" data-tip-t="Layer height" data-tip-d="Read from the print file header (${(f.lh_um / 1000).toFixed(3)} mm = ${f.lh_um} µm).">${f.lh_um} µm</span>` : ""}${isNow ? '<span class="pill">printing</span>' : ""}</div>
        <div class="sub">${fmtSize(f.size)} · ${fmtDate(f.mtime)}${f.src === "usb" ? " · USB" : ""}</div>
        ${(pn => pn ? `<span class="pfb">Profile · ${esc(pn)}</span>` : "")(pfOn() && profAll().some(p => p.name === PF.links[stemOf(f.name)]) ? PF.links[stemOf(f.name)] : "")}</div>
      <div class="fa">
        <button class="ib pri" data-act="print" data-i="${idx}" data-tip-t="Print" ${idle ? "" : "disabled"}>${ICON.print}</button>
        <a class="ib" href="${fileUrl(f)}" data-tip-t="Download" download="${esc(f.name)}">${ICON.dl}</a>
        <button class="ib del" data-act="del" data-i="${idx}" data-tip-t="Delete" ${isNow ? "disabled" : ""}>${ICON.del}</button>
      </div></li>`;
  }).join("") : `<li class="empty">${q ? "No print files match your search." : "No print files on the printer."}</li>`;
}
if ($("fsearch")) $("fsearch").addEventListener("input", () => { fQuery = $("fsearch").value; renderFiles(); });
if ($("fsort")) $("fsort").addEventListener("click", e => {
  const b = e.target.closest("button[data-sort]"); if (!b) return;
  fSort = b.dataset.sort;
  for (const x of $("fsort").querySelectorAll("button[data-sort]")) x.classList.toggle("on", x === b);
  renderFiles();
});

const prefix = f => stores.find(s => s.src === f.src).pre;
$("flist").addEventListener("click", async e => {
  const b = e.target.closest("button[data-act]"); if (!b) return;
  const f = files[+b.dataset.i];
  if (b.dataset.act === "del") {
    if (!await ask({title: "Delete file?", body: `<b>${esc(f.name)}</b> (${fmtSize(f.size)}) will be deleted from the printer. This cannot be undone.`,
                    ok: "Delete", danger: true})) return;
    try {
      const pi = status && status.PrintInfo;
      const piBase = pi && pi.Filename ? pi.Filename.split("/").pop() : "";
      if (curStatus() === 1 && (piBase === f.name || (isLumenFile(f) && piBase === f.name + ".goo"))) throw new Error("that file is being printed");
      await sdcpAck(259, {FileList: [prefix(f) + f.name], FolderList: []}); toast(`Deleted ${f.name}`);
    } catch (err) { toast("Delete failed: " + err.message, true); }
    loadFiles();
  } else {
    const gooMeta = await probeCalGoo(f), calMeta = gooMeta && gooMeta.kind ? gooMeta : null;
    const calBox = calMeta && calMeta.kind === "mx"
      ? `<div class="stat ok mt-2"><div class="ok-title">Multi Exposure · ${calMeta.nz} zones</div><b class="mt-1">${esc(calMeta.summary)}</b><div class="sub mt-1">Activates automatically when this print starts. Your Resin Profile is paused for the test and restored afterwards.</div></div>`
      : calMeta && calMeta.kind === "efc"
      ? `<div class="stat ok mt-2"><div class="ok-title">EFC Calibration · 6 zones</div><b class="mt-1">${esc(calMeta.summary)}</b><div class="sub mt-1">Activates automatically when this print starts and restores your previous EFC setting afterwards.</div></div>`
      : "";
    const pfs = pfOn() ? profAll() : [], stem = stemOf(f.name), cur = PF.links[stem], has = pfs.some(p => p.name === cur);
    const showRp = RP.list.length && !(calMeta && calMeta.kind === "mx");
    const noRpWarning = !showRp && !calMeta && gooMeta && gooMeta.resin
      ? `<div class="sub c-warn mt-2">Resin profile in file: ${esc(gooMeta.resin)}. No resin profile is available to select; check the resin in the vat.</div>` : "";
    const pick = !pfs.length ? "" : `<div class="pfpick"><label class="label" for="pfsel">Settings profile</label>
      <select id="pfsel" class="dfield"><option value="">Keep the settings as they are now</option>` +
      pfs.map(p => `<option value="${esc(p.name)}"${has && p.name === cur ? " selected" : ""}>${esc(p.name)}${p.name === cur ? "  (used last time for this file)" : ""}</option>`).join("") +
      `</select><div id="pfchg"></div><label class="rem" id="pfremrow"><input type="checkbox" id="pfrem"><span id="pfremtxt"></span></label></div>`;
    const pfUpd = () => {
      const v = $("pfsel").value, p = pfs.find(x => x.name === v);
      $("pfchg").innerHTML = p ? diffHtml(p.snap) : "";
      $("pfremtxt").textContent = p ? "Remember this profile for this file" : "Forget the remembered profile of this file";
      $("pfrem").checked = !!p; $("pfremrow").hidden = !p && !has;
      $("dok").textContent = p ? "Apply profile & start print" : "Start print";
    };
    if (!await ask({title: "Start print?",
        body: `<img class="dthumb" src="${thumbUrl(f)}" alt="" onerror="this.remove()"><b>${esc(f.name)}</b>${calBox}${noRpWarning}<br>The printer starts right away. Reminder:`,
        notes: ["Resin in the vat, enough for this print", "Build plate clean and mounted tight",
                "Vat clean, release film intact, lid closed"], ok: "Start print",
        init: pfs.length || showRp ? () => {
          if (pfs.length) { $("dchecks").insertAdjacentHTML("beforeend", pick); $("pfsel").addEventListener("change", pfUpd); pfUpd(); }
          if (showRp) {
            const sel = rpAct();
            $("dchecks").insertAdjacentHTML("beforeend", `<div class="pfpick"><label class="label" for="rpdsel" data-tip-t="Resin profile" data-tip-d="Defaults to the active profile. If the file names a different resin profile, check your selection and the resin in the vat.">Resin profile</label>
              <select id="rpdsel" class="dfield"><option value="">None: the exposure times of the file</option>` +
              RP.list.map(p => `<option value="${esc(p.name)}"${p.name === sel ? " selected" : ""}>${esc(p.name)}</option>`).join("") + `</select><div id="rpfilewarn" class="sub c-warn mt-2" role="status"></div></div>`);
            const updateResinWarning = () => {
              const name = gooMeta && gooMeta.resin;
              $("rpfilewarn").textContent = name && name.toLocaleLowerCase() !== $("rpdsel").value.trim().toLocaleLowerCase()
                ? `Resin profile in file: ${name}. Check the resin in the vat and your selection.` : "";
            };
            $("rpdsel").addEventListener("change", updateResinWarning); updateResinWarning();
          }
        } : null})) return;
    const prof = pfs.length ? $("pfsel").value : "", rem = pfs.length && !$("pfremrow").hidden && $("pfrem").checked;
    const rsel = showRp && $("rpdsel") ? $("rpdsel").value : null;
    try {
      if (curStatus() !== 0) throw new Error("the printer is not idle");
      if (prof) {                                          // the profile first; if it cannot be applied the print does not start
        try { await cmd(profCmd("restore", prof)); } catch (err) { throw new Error(`profile ${prof}: ${err.message}`); }
      }
      if (rsel !== null) {                                  // the resin profile first; if it cannot be applied the print does not start
        try { await cmd(rsel ? "resin " + rsel : "resin off"); } catch (err) { throw new Error(`resin profile ${rsel}: ${err.message}`); }
      }
      if (rem) { try { await helper("/api/fprof", stem + "\n" + prof); } catch (err) { toast("Profile link not saved: " + err.message, true); } }
      let printName = f.name;
      if (isLumenFile(f)) {
        const realN = lumenRealName(f.name);
        printName = realN + ".goo";
      }
      await sdcpAck(128, {Filename: prefix(f) + printName, StartLayer: 0}); toast(`Print started: ${isLumenFile(f) ? lumenRealName(f.name) : f.name}` + (prof ? ` · profile ${prof}` : ""));
      if (rem) loadProfiles();
    } catch (err) {
      if (/refused \(code /i.test(err.message) && typeof alertShow === "function") {
        alertShow([{
          key: -3, k: "start", tone: "warn", t: null,
          m: `Could not start ${f.name} right now.`,
          hint: "Make sure the printer is idle and no confirmation prompt (such as Print Complete or a warning) is waiting on the printer touchscreen.",
          d: err.message,
          layer: -1
        }], "Could Not Start Print", "warn");
      }
      toast("Start failed: " + err.message, true);
    }
  }
});
$("frefresh").addEventListener("click", loadFiles);

const stemOf = n => { const i = n.lastIndexOf("."); return i > 0 ? n.slice(0, i) : n; };

async function probeCalGoo(f) {
  if (!AUTH.tok || !f || !/\.goo$/i.test(f.name) || prefix(f) !== "/local/") return null;
  const ac = typeof AbortController === "function" ? new AbortController() : null;
  const tm = ac ? setTimeout(() => ac.abort(), 1500) : null;
  try {
    const r = await fetch(`${HELPER}/api/pfile?name=${encodeURIComponent(f.name)}&head=1`, {cache: "no-store", headers: {"X-SG-Token": AUTH.tok}, signal: ac ? ac.signal : undefined});
    if (!r.ok) return null;
    const u8 = new Uint8Array(await r.arrayBuffer());
    if (u8.length < 0x44) return null;
    const strAt = (off, max) => { let s = ""; for (let i = 0; i < max && u8[off + i]; i++) s += String.fromCharCode(u8[off + i]); return s; };
    if (strAt(0, 4) !== "V3.0" || strAt(4, 8) !== "\x07") return null;
    const magic = [7, 0, 0, 0, 68, 76, 80, 0];
    if (!magic.every((v, i) => u8[4 + i] === v)) return null;
    const s1 = strAt(0x0c, 32), s2 = strAt(0x2c, 24);
    const m = s1.match(/^CFWMX([468]) (.+)$/);
    if (m) {
      const nz = +m[1];
      const p1 = m[2].trim().split(/\s+/).map(Number), p2 = nz > 4 ? s2.trim().split(/\s+/).map(Number) : [];
      const t = p1.concat(p2);
      if (t.length !== nz || t.some(v => !(v >= 0.1 && v <= 999.9))) return null;
      let disp = t;
      if (nz === 4 && t[0] === t[2] && t[1] === t[3]) disp = [t[0], t[1]];
      else if (nz === 6 && t[0] === t[3] && t[1] === t[4] && t[2] === t[5]) disp = [t[0], t[1], t[2]];
      const lo = Math.min(...disp), hi = Math.max(...disp);
      const summary = disp.length <= 4
        ? disp.map(v => `${v.toFixed(2)} s`).join(" · ")
        : `${lo.toFixed(2)}–${hi.toFixed(2)} s`;
      return {kind: "mx", nz: disp.length, summary};
    }
    if (s1.startsWith("CFWEFC ")) {
      const cz = s1.slice(7).trim().split(/\s+/).concat(s2.trim().split(/\s+/)).map(Number);
      if (cz.length !== 6 || cz.some(v => !Number.isInteger(v) || v < 0 || v > 1000)) return null;
      return {kind: "efc", summary: cz.map(v => `${(v / 1000).toFixed(2)} mm`).join(" · ")};
    }
    if (u8.length >= 188) {
      const bytes = u8.slice(156, 188), end = bytes.indexOf(0);
      const raw = end < 0 ? bytes : bytes.slice(0, end);
      let resin = "";
      try { resin = new TextDecoder("utf-8", {fatal: true}).decode(raw).trim(); } catch (_) {}
      if (resin && !/[\x00-\x1f\x7f]/.test(resin)) return {resin};
    }
  } catch (_) {} finally { if (tm) clearTimeout(tm); }
  return null;
}

// upload straight to the printer, like the slicer: md5 of the whole file first, then 1 MB
// chunks; the printer checks the md5 and renames its temp file to the real name
// incremental MD5 (RFC 1321): the printer wants the file's md5 with every chunk, and
// crypto.subtle has no MD5 (nor works on plain-http LAN pages)
function MD5() {
  const K = new Int32Array(64), R = [7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21];
  for (let i = 0; i < 64; i++) K[i] = Math.floor(Math.abs(Math.sin(i + 1)) * 4294967296) | 0;
  const h = new Int32Array([0x67452301, 0xefcdab89 | 0, 0x98badcfe | 0, 0x10325476]);
  const blk = new Uint8Array(64), w = new Int32Array(16);
  let fill = 0, total = 0;
  function block(b, o) {
    for (let i = 0; i < 16; i++) w[i] = b[o + i * 4] | b[o + i * 4 + 1] << 8 | b[o + i * 4 + 2] << 16 | b[o + i * 4 + 3] << 24;
    let a = h[0], bb = h[1], c = h[2], d = h[3];
    for (let i = 0; i < 64; i++) {
      let f, g;
      if (i < 16) { f = (bb & c) | (~bb & d); g = i; }
      else if (i < 32) { f = (d & bb) | (~d & c); g = (5 * i + 1) & 15; }
      else if (i < 48) { f = bb ^ c ^ d; g = (3 * i + 5) & 15; }
      else { f = c ^ (bb | ~d); g = (7 * i) & 15; }
      const t = d; d = c; c = bb;
      const x = (a + f + K[i] + w[g]) | 0, s = R[(i >> 4) * 4 + (i & 3)];
      bb = (bb + (x << s | x >>> (32 - s))) | 0; a = t;
    }
    h[0] += a; h[1] += bb; h[2] += c; h[3] += d;
  }
  return {
    update(u8) {
      let i = 0; total += u8.length;
      if (fill) { while (fill < 64 && i < u8.length) blk[fill++] = u8[i++]; if (fill < 64) return; block(blk, 0); fill = 0; }
      for (; i + 64 <= u8.length; i += 64) block(u8, i);
      while (i < u8.length) blk[fill++] = u8[i++];
    },
    hex() {
      const bits = total * 8, pad = new Uint8Array(((fill < 56 ? 56 : 120) - fill) + 8);
      pad[0] = 0x80;
      const n = pad.length;
      for (let i = 0; i < 4; i++) pad[n - 8 + i] = (bits >>> (8 * i)) & 255;
      const hi = Math.floor(bits / 4294967296);
      for (let i = 0; i < 4; i++) pad[n - 4 + i] = (hi >>> (8 * i)) & 255;
      this.update(pad);
      return [...new Uint8Array(h.buffer)].map(x => x.toString(16).padStart(2, "0")).join("");
    }
  };
}

const CHUNK = 1 << 20;
const BIG_UPLOAD = 2000 * 1024 * 1024;             // stock chitu /uploadFile/upload uses 32-bit strtol() -> fails at 2048 MB; >2000 MB goes to sgcam's 64-bit /upload
let upl = null;
async function uploadPrintFile(file) {
  if (!file) return;
  if (upl) return toast("Another upload is running", true);
  if (!PRINT_EXT.test(file.name) || /[\/\\]/.test(file.name) || file.name.startsWith("."))
    return toast("Only .ctb, .goo and .lumen files can be uploaded", true);
  const isLumen = /\.lumen$/i.test(file.name);
  const useBig = isLumen || file.size > BIG_UPLOAD;
  if (useBig && !AUTH.tok) { loginAsk(); return toast(isLumen ? "Log in first to upload .lumen files" : "Log in first to upload files larger than 2 GB", true); }
  if (files.some(f => f.src === "local" && f.name === file.name) &&
      !await ask({title: "Replace file?", body: `<b>${esc(file.name)}</b> is already on the printer and will be overwritten.`, ok: "Replace", danger: true})) return;
  upl = {name: file.name, size: file.size, phase: "md5", done: 0};
  let bigUid = null;
  try {
    const m = MD5();
    for (let o = 0; o < file.size; o += CHUNK) {
      m.update(new Uint8Array(await file.slice(o, o + CHUNK).arrayBuffer()));
      upl.done = Math.min(file.size, o + CHUNK); renderUpload();
    }
    const md5 = m.hex(), uid = hex32();
    upl.phase = "send"; upl.done = 0; renderUpload();
    if (useBig) {
      bigUid = uid;
      for (let off = 0; off < file.size;) {
        const chunk = file.slice(off, off + CHUNK);
        const isLast = off + chunk.size >= file.size;
        if (isLast) { upl.phase = "check"; renderUpload(); }
        const url = `${camBase()}/upload?name=${encodeURIComponent(file.name)}&uuid=${uid}&offset=${off}&total=${file.size}&md5=${md5}`;
        let r;
        try { r = await fetch(url, {method: "POST", headers: {"X-SG-Token": AUTH.tok}, body: chunk}); }
        catch (err) { throw new Error("64-bit upload service not reachable (port 8091)"); }
        let j = {}; try { j = await r.json(); } catch (err) {}
        if (r.status === 401) { tokPut(""); AUTH.in = false; AUTH.left = 0; authUi(); loginAsk(); throw new Error("log in first"); }
        if (!r.ok || !j.ok) throw new Error(j.error || `upload failed at ${off} (HTTP ${r.status})`);
        off += chunk.size; upl.done = off; if (!isLast) renderUpload();
      }
      bigUid = null;
      if (isLumen) {
        const pr = await fetch(HELPER + "/api/lumen/proxy", {method: "POST", headers: {"X-SG-Token": AUTH.tok, "Content-Type": "text/plain"}, body: file.name});
        let pj = {}; try { pj = await pr.json(); } catch (err) {}
        if (!pr.ok || !pj.ok) throw new Error(pj.err || `LUMEN proxy failed (HTTP ${pr.status})`);
        toast(`Uploaded ${file.name} and generated printable proxy (${fmtSize(file.size)})`);
      } else {
        toast(`Uploaded ${file.name} (${fmtSize(file.size)}), verified on the printer`);
      }
    } else {
      for (let off = 0; off < file.size || file.size === 0;) {
        const chunk = file.slice(off, off + CHUNK), fd = new FormData();
        fd.append("S-File-MD5", md5); fd.append("Check", "1"); fd.append("Offset", String(off));
        fd.append("Uuid", uid); fd.append("TotalSize", String(file.size)); fd.append("File", chunk, file.name);
        const r = await fetch("/uploadFile/upload", {method: "POST", body: fd});
        let j = {}; try { j = await r.json(); } catch (err) {}
        if (!r.ok || !j.success) throw new Error(`the printer refused the chunk at ${off}: ${j.messages || j.code || r.status}`);
        off += chunk.size; upl.done = off; renderUpload();
        if (!file.size) break;
      }
      upl.phase = "check"; renderUpload();
      for (let i = 0; ; i++) {                       // wait until the checked file shows up
        if ((await listDir(LOCAL.dir)).some(f => f.name === file.name && f.size === file.size)) break;
        if (i >= 30) throw new Error("the printer did not finish the file (md5 check failed?)");
        await new Promise(r => setTimeout(r, 1000));
      }
      toast(`Uploaded ${file.name} (${fmtSize(file.size)}), checked by the printer`);
    }
  } catch (err) {
    if (bigUid && AUTH.tok) { try { await fetch(`${camBase()}/upload?abort=1&uuid=${bigUid}`, {method: "POST", headers: {"X-SG-Token": AUTH.tok}}); } catch (e2) {} }
    toast(`Upload of ${file.name} failed: ` + err.message, true);
  }
  upl = null; renderUpload(); loadFiles();
}
$("fup").addEventListener("change", e => {
  const file = e.target.files[0]; e.target.value = "";
  if (file) uploadPrintFile(file);
});
// Drag-and-drop .goo/.ctb file upload onto the Files card
(() => {
  const fc = $("filescard"), hint = $("fdrophint");
  if (!fc) return;
  let depth = 0;
  const isFileDrag = e => e.dataTransfer && e.dataTransfer.types && Array.from(e.dataTransfer.types).includes("Files");
  fc.addEventListener("dragenter", e => {
    if (!isFileDrag(e)) return;
    e.preventDefault(); depth++;
    fc.classList.add("fdrop-on");
    if (hint) hint.hidden = false;
  });
  fc.addEventListener("dragover", e => {
    if (!isFileDrag(e)) return;
    e.preventDefault();
    e.dataTransfer.dropEffect = "copy";
  });
  fc.addEventListener("dragleave", e => {
    if (!isFileDrag(e)) return;
    depth = Math.max(0, depth - 1);
    if (!depth) { fc.classList.remove("fdrop-on"); if (hint) hint.hidden = true; }
  });
  fc.addEventListener("drop", e => {
    if (!isFileDrag(e)) return;
    e.preventDefault(); depth = 0;
    fc.classList.remove("fdrop-on"); if (hint) hint.hidden = true;
    const f = e.dataTransfer.files && e.dataTransfer.files[0];
    if (f) uploadPrintFile(f);
  });
})();

function renderUpload() {
  $("upl").hidden = !upl;
  $("fuplabel").setAttribute("aria-disabled", upl ? "true" : "false");
  if (!upl) return;
  const p = upl.size ? upl.done / upl.size : 1;
  $("upltxt").textContent = upl.phase === "md5" ? `${upl.name}: checksum ${Math.round(p * 100)} %` :
    upl.phase === "send" ? `${upl.name}: writing to the printer ${Math.round(p * 100)} % (${fmtSize(upl.done)} of ${fmtSize(upl.size)})` :
    `${upl.name}: the printer is checking the file…`;
  $("uplbar").style.width = (upl.phase === "md5" ? p * 15 : upl.phase === "send" ? 15 + p * 85 : 100) + "%";
}

// print control while printing
let lastCur = null;
function pauseAction(ps) {
  if (ps === 6) return "resume";
  return [1, 2, 3, 4, 10].includes(ps) ? "pause" : "";
}
function renderPrintCtl() {
  const cur = curStatus(), ps = status && status.PrintInfo ? status.PrintInfo.Status : null;
  $("pctl").hidden = cur !== 1;
  const btn = $("ppause"), act = pauseAction(ps);
  btn.textContent = ps === 5 ? "Pausing…" : ps === 7 ? "Stopping…" : act === "resume" ? "Resume" : "Pause";
  btn.disabled = !act;
  btn.dataset.act = act;
  if (cur !== lastCur) { if (lastCur !== null) loadFiles(); lastCur = cur; }   // print started / ended
  if (Date.now() - filesT > 30000) loadFiles(); else renderFiles();
}
$("ppause").addEventListener("click", async () => {
  const act = $("ppause").dataset.act;
  try {
    if (curStatus() !== 1) throw new Error("no print running");
    if (!act || act !== pauseAction(status?.PrintInfo?.Status) || !ST.sdcp.ok || Date.now() - SD.t > 5000)
      throw new Error("Wait for the printer to confirm its status");
    await sdcpAck(act === "pause" ? 129 : 131); toast(act === "pause" ? "Pausing…" : "Resuming…");
  } catch (err) { toast(`${act} failed: ` + err.message, true); }
});
$("pstop").addEventListener("click", async () => {
  if (!await ask({title: "Stop the print?", body: `<b>${esc(printingName() || "")}</b><br>A stopped print cannot be resumed.`, ok: "Stop print", danger: true})) return;
  try {
    if (curStatus() !== 1) throw new Error("no print running");
    await sdcpAck(130); toast("Stopping…");
  } catch (err) { toast("Stop failed: " + err.message, true); }
});


// ---------- print job history (job logs of the logger in sglog/) ----------
const HIST = {rows: [], sel: new Set(), shown: 8};
const ICON_FILM = '<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><rect x="3" y="5" width="18" height="14" rx="2"/><path d="M7 5v14M17 5v14M3 12h4M17 12h4M3 8.5h4M17 8.5h4M3 15.5h4M17 15.5h4"/></svg>';
const ICON_TEL = '<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M3 18h18"/><path d="M4 14l4-5 4 3 4-7 4 4"/></svg>';
const HNAME = /^(?:(\d{4})(\d{2})(\d{2})_(\d{2})(\d{2})(\d{2})|boot\d+)_(.+)\.csv(\.gz)?$/;
const hBase = n => n.replace(/\.csv(\.gz)?$/, "");
// the job log name of a print file, as sglog.c makes it: every byte outside A-Z a-z 0-9 . - becomes "_" (no collapsing)
const hStem = n => Array.from(new TextEncoder().encode(n.replace(/\.[^.]+$/, "")), c => /[A-Za-z0-9.-]/.test(String.fromCharCode(c)) ? String.fromCharCode(c) : "_").join("");
const hDate = t => new Date(t * 1000).toLocaleString([], {day: "2-digit", month: "short", year: "numeric",
  hour: "2-digit", minute: "2-digit", hour12: false, timeZone: "UTC"});
const hRun = r => !!(L && L.job && L.job.active && L.job.csv === r.name);

async function loadHistory() {
  try {
    const dir = await listDir(SGLOG), all = dir.filter(f => f.size >= 0 && !/\.peel\.csv(\.gz)?$/.test(f.name) && HNAME.test(f.name));
    const peelf = new Set(dir.filter(f => f.size > 0 && /\.peel\.csv(\.gz)?$/.test(f.name)).map(f => f.name));
    const tlf = new Map(dir.filter(f => f.size > 0 && /\.h264$/.test(f.name)).map(f => [f.name, f.size]));
    const tld = new Map();                                   // timelapse files in the hidden folder on the files partition (name -> size)
    try { for (const f of await listDir(TLDIR)) if (f.size > 0 && /\.h264$/.test(f.name)) tld.set(f.name, f.size); } catch (e) { /* folder not there yet */ }
    const old = new Map(HIST.rows.map(r => [r.name, r]));
    HIST.rows = all.map(f => {
      const m = f.name.match(HNAME), prev = old.get(f.name), b = hBase(f.name);
      return {name: f.name, size: f.size, mtime: f.mtime, stem: m[7], peel: peelf.has(b + ".peel.csv") || peelf.has(b + ".peel.csv.gz"), tl: tld.get(b + ".h264") || tlf.get(b + ".h264") || 0, tlhid: tld.has(b + ".h264"), meta: prev && prev.size === f.size ? prev.meta : undefined,
        date: m[1] ? Date.UTC(+m[1], +m[2] - 1, +m[3], +m[4], +m[5], +m[6]) / 1000 : 0};
    }).sort((a, b) => (!!a.date !== !!b.date) ? (a.date ? 1 : -1) : a.date ? b.date - a.date : b.mtime - a.mtime);
    for (const n of [...HIST.sel]) if (!HIST.rows.some(r => r.name === n)) HIST.sel.delete(n);
    renderHistory();
    if (typeof telRefreshJobs === "function") telRefreshJobs();
  } catch (e) { $("hinfo").textContent = "Could not read the job logs: " + e.message; }
}

// layers + recording time from companion .txt summary (works for .csv.gz too) or last 3 KB of plain .csv
async function histMeta(r) {
  r.meta = null;
  try {
    if (r.name.endsWith(".gz")) {
      const tr = await fetch(SGLOG + encodeURIComponent(hBase(r.name) + ".txt"), {cache: "no-store"});
      if (tr.ok) {
        const m = (await tr.text()).match(/summary_layers=(\d+)\s+summary_secs=(\d+)/);
        if (m) r.meta = {layers: +m[1], secs: +m[2]};
      }
    } else {
      const from = Math.max(0, r.size - 3000);
      const resp = await fetch(SGLOG + encodeURIComponent(r.name), {headers: {Range: `bytes=${from}-${r.size - 1}`}, cache: "no-store"});
      if (resp.status !== 206) return;
      const rows = (await resp.text()).split("\n").slice(1).map(l => l.split(",")).filter(c => c.length > 3 && c[2] !== "" && !isNaN(+c[2]));
      const last = rows[rows.length - 1];
      if (last) r.meta = {layers: +last[2] + 1, secs: Math.round(+last[1])};
    }
  } catch (e) {}
  renderHistory();
}

function renderHistory() {
  if ($("histcard").hidden) return;
  const rows = HIST.rows, total = rows.reduce((a, r) => a + r.size, 0);
  const lg = L && L.sys && L.sys.fs ? L.sys.fs.find(x => x[0] === "logs") : null;
  $("hinfo").textContent = `${rows.length} job log${rows.length === 1 ? "" : "s"} · ${fmtSize(total)}` +
    (lg ? ` · ${fmtSize((lg[2] - lg[1]) * 1024)} free` : "") + " · newest first";
  const show = rows.slice(0, HIST.shown), selectable = rows.filter(r => !hRun(r));
  $("hlist").innerHTML = show.length ? show.map((r, i) => {
    const pf = files.find(f => hStem(f.name) === r.stem), run = hRun(r), sel = HIST.sel.has(r.name);
    const nm = pf ? stemOf(pf.name) : r.stem.replace(/_/g, " ");
    if (r.meta === undefined && !run) histMeta(r);
    const bits = [r.date ? hDate(r.date) : `<span class="hd warn">date unknown (printer clock was not set)</span>`, fmtSize(r.size)];
    if (run) bits.push(`recording${L.job.layer >= 0 ? ", layer " + (L.job.layer + 1) : ""}`);
    else if (r.meta) bits.push(`${r.meta.layers} layers`, fmtT(r.meta.secs * 1000));
    return `<li class="${sel ? "sel" : ""}${run ? " run" : ""}">
      <input type="checkbox" data-n="${esc(r.name)}" ${sel ? "checked" : ""} ${run ? "disabled" : ""} aria-label="Select log of ${esc(nm)}">
      ${pf ? `<img class="th" loading="lazy" alt="" src="${thumbUrl(pf)}" onerror="this.className='th blank';this.removeAttribute('src')">` : `<div class="th blank"></div>`}
      <div style="min-width: 0"><div class="fn" data-tip-t="${esc(r.name)}">${esc(nm)}${run ? '<span class="pill">printing</span>' : ""}</div>
        <div class="sub">${bits.join(" · ")}</div></div>
      <div class="fa"><button type="button" class="ib" data-insp="${esc(r.name)}" data-tip-t="Inspect Telemetry" data-tip-d="Inspect full print telemetry &amp; algorithms in the Telemetry tab" aria-label="Inspect ${esc(nm)}">${ICON_TEL}</button>${r.tl ? `<a class="ib" href="${(r.tlhid ? TLDIR : SGLOG) + encodeURIComponent(hBase(r.name) + ".h264")}" download="${esc(hBase(r.name) + ".h264")}" data-tip-t="Download Timelapse (${fmtSize(r.tl)})" data-tip-d="H.264 stream: convert on your PC with ffmpeg -framerate 30 -i FILE.h264 -c copy FILE.mp4" aria-label="Download the timelapse of ${esc(nm)}">${ICON_FILM}</a>` : ""}<a class="ib" href="${SGLOG + encodeURIComponent(r.name)}" download="${esc(r.name)}" data-tip-t="${run ? "Download Log (Live)" : r.name.endsWith(".gz") ? "Download Log (CSV.GZ)" : "Download Log (CSV)"}" data-tip-d="${run ? "Download what is recorded so far" : "Download this print log"}">${ICON.dl}</a></div></li>`;
  }).join("") : `<li class="empty">No job logs on the printer yet.</li>`;
  $("hmore").hidden = rows.length <= HIST.shown;
  $("hmore").textContent = `Show ${Math.min(8, rows.length - HIST.shown)} more`;
  const n = HIST.sel.size, sz = rows.filter(r => HIST.sel.has(r.name)).reduce((a, r) => a + r.size, 0);
  $("hsel").innerHTML = `<b style="font-weight: 500">${n} selected</b>` + (n ? ` <span class="sub">· ${fmtSize(sz)}</span>` : "");
  $("hdl").textContent = n ? `Download ${n}` : "Download"; $("hdl").disabled = !n;
  $("hdel").textContent = n ? `Delete ${n}` : "Delete"; $("hdel").disabled = !n;
  const ntl = rows.filter(r => HIST.sel.has(r.name) && r.tl && !hRun(r)).length;
  $("htldel").textContent = ntl ? `Delete ${ntl} timelapse${ntl === 1 ? "" : "s"}` : "Delete timelapse"; $("htldel").disabled = !ntl;
  $("hall").checked = !!selectable.length && selectable.every(r => HIST.sel.has(r.name));
}
$("hlist").addEventListener("change", e => {
  const c = e.target.closest("input[data-n]"); if (!c) return;
  c.checked ? HIST.sel.add(c.dataset.n) : HIST.sel.delete(c.dataset.n); renderHistory();
});
$("hlist").addEventListener("click", e => {
  const b = e.target.closest("button[data-insp]");
  if (b && typeof telOpenJob === "function") telOpenJob(b.dataset.insp);
});
$("hall").addEventListener("change", e => {
  for (const r of HIST.rows) if (!hRun(r)) e.target.checked ? HIST.sel.add(r.name) : HIST.sel.delete(r.name);
  renderHistory();
});
$("hmore").addEventListener("click", () => { HIST.shown += 8; renderHistory(); });
$("hrefresh").addEventListener("click", loadHistory);
// Segmented Files | History view switcher (replaces card in-place without stacking)
function hOpen(open, fromSub) {
  $("histcard").hidden = !open;
  $("filescard").classList.toggle("ex-tab-off", !!open);
  $("hopen").setAttribute("aria-expanded", open ? "true" : "false");
  for (const seg of [$("fviewseg"), $("hviewseg")]) {
    if (!seg) continue;
    for (const b of seg.querySelectorAll("button[data-fview]")) {
      const on = (b.dataset.fview === "hist") === !!open;
      b.classList.toggle("on", on);
      b.setAttribute("aria-selected", on ? "true" : "false");
    }
  }
  if (!fromSub && typeof window.filesSubSync === "function") window.filesSubSync(open ? "histcard" : "filescard");
  if (open) loadHistory();
}
for (const seg of [$("fviewseg"), $("hviewseg")]) {
  if (!seg) continue;
  seg.addEventListener("click", e => {
    const b = e.target.closest("button[data-fview]");
    if (b) hOpen(b.dataset.fview === "hist");
  });
}
$("hclose").addEventListener("click", () => hOpen(false));
$("hdl").addEventListener("click", async () => {
  for (const r of HIST.rows.filter(r => HIST.sel.has(r.name))) {
    const a = document.createElement("a"); a.href = SGLOG + encodeURIComponent(r.name); a.download = r.name;
    document.body.appendChild(a); a.click(); a.remove();
    await new Promise(res => setTimeout(res, 400));
  }
});
$("htldel").addEventListener("click", async () => {
  const sel = HIST.rows.filter(r => HIST.sel.has(r.name) && r.tl && !hRun(r)); if (!sel.length) return;
  const list = sel.slice(0, 12).map(r => `<li>${esc(r.stem.replace(/_/g, " "))} · ${r.date ? hDate(r.date) : "date unknown"} · timelapse ${fmtSize(r.tl)}</li>`).join("") +
    (sel.length > 12 ? `<li>… and ${sel.length - 12} more</li>` : "");
  if (!await ask({title: `Delete ${sel.length} timelapse${sel.length === 1 ? "" : "s"}?`,
      body: `Only the time-lapses will be deleted (${fmtSize(sel.reduce((a, r) => a + r.tl, 0))} freed in total). The job logs and print files stay. This cannot be undone.<ul style="margin: 8px 0 0; padding-left: 18px">${list}</ul>`,
      ok: `Delete ${sel.length} timelapse${sel.length === 1 ? "" : "s"}`, danger: true})) return;
  try {
    const r = await helper("/api/tldel", sel.map(x => x.name).join("\n"));
    toast(`Deleted ${r.deleted} timelapse${r.deleted === 1 ? "" : "s"}` + (r.skipped ? `, ${r.skipped} skipped` : ""));
  } catch (e) { toast("Delete failed: " + e.message, true); }
  loadHistory();
});
$("hdel").addEventListener("click", async () => {
  const sel = HIST.rows.filter(r => HIST.sel.has(r.name) && !hRun(r)); if (!sel.length) return;
  const list = sel.slice(0, 12).map(r => `<li>${esc(r.stem.replace(/_/g, " "))} · ${r.date ? hDate(r.date) : "date unknown"} · ${fmtSize(r.size)}${r.tl ? " + timelapse " + fmtSize(r.tl) : ""}</li>`).join("") +
    (sel.length > 12 ? `<li>… and ${sel.length - 12} more</li>` : "");
  if (!await ask({title: `Delete ${sel.length} job log${sel.length === 1 ? "" : "s"}?`,
      body: `These logs${sel.some(r => r.tl) ? " and their time-lapses" : ""} will be deleted from the printer (${fmtSize(sel.reduce((a, r) => a + r.size + (r.tl || 0), 0))} freed in total). This cannot be undone. The print files are not touched.<ul style="margin: 8px 0 0; padding-left: 18px">${list}</ul>`,
      ok: `Delete ${sel.length} log${sel.length === 1 ? "" : "s"}`, danger: true})) return;
  try {
    const r = await helper("/api/logdel", sel.map(x => x.name).join("\n"));
    for (const x of sel) HIST.sel.delete(x.name);
    toast(`Deleted ${r.deleted} job log${r.deleted === 1 ? "" : "s"}` + (r.skipped ? `, ${r.skipped} skipped` : ""));
  } catch (e) { toast("Delete failed: " + e.message, true); }
  loadHistory();
});
setInterval(() => { if (!document.hidden && !$("histcard").hidden) loadHistory(); }, 60000);

